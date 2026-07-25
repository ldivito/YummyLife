# Player Action Queue — Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** Let mouse-driven actions queue up instead of being lost, so multi-step work no longer has to be hand-timed against network round-trips.

**Architecture:** The client already owns the entire single-action lifecycle — a one-slot pending action, a send gate, 0.166s pacing, an in-flight flag and a timeout ladder. The queue never speaks to the server; it only feeds that slot. Task 1 extracts the existing staging code into a helper so clicked and queued actions stage identically; Task 2 adds the queue; Task 3 adds cancellation and display; Task 4 adds config.

**Tech Stack:** C++ (libc++ / clang, macOS arm64), CMake. Design spec: `docs/superpowers/specs/2026-07-25-action-queue-design.md`.

## Global Constraints

- **Branch:** create and work on `action-queue`. Git commands and `build-mac.sh` need the Bash sandbox disabled — writes to `.git` and `~/ohol-yummylife` fail with "Operation not permitted" otherwise.
- **The queue must never call `sendToServerSocket`.** It writes only through the staging helper from Task 1. All pacing, acknowledgment and timeout handling stay with the existing client code.
- **The drain yields, never overwrites.** If `nextActionMessageToSend != NULL`, the drain does nothing this frame. The mod's own `hetuwSetNextActionMessage` (`LivingLifePage.cpp:3053`) also writes that slot for features like auto-road-run; the queue must cooperate with it.
- **Never queue player-targeted actions, `BABY ` above all.** `LivingLifePage.cpp:23964` deliberately exempts `BABY ` from delay reduction because juggling babies faster annoys real players and can cause client desync.
- **Predicate is two conditions:** held object still equals the recorded `actorID`, **and** `getTrans(heldID, currentTargetID)` is non-null. Do not add an expected-result-ID check — the spec documents why it breaks multi-stage work.
- **Every letter a–z is already bound** in this mod. The clear key default is `,`.
- clangd diagnostics in this repo are pure noise (no include paths). Only `make` output counts.

## Verification approach — read before Task 1

No unit test framework exists (`CMakeLists.txt` has no CTest/Catch2/gtest). Each task gates on a compile check plus in-game observation.

**Compile gate** — the shell is zsh, where a `${PIPESTATUS[0]}` guard expands to empty and always passes. Use:

```bash
LOG=$(mktemp); cd /Users/ldivito/dev/YummyLife-master/build && make -j8 > "$LOG" 2>&1; echo "exit: $?"; grep -c 'error:' "$LOG"; tail -3 "$LOG"
```

**Install gate:**

```bash
cd /Users/ldivito/dev/YummyLife-master && ./build-mac.sh
shasum build/YummyLife_mac ~/ohol-yummylife/YummyLife_mac
```

Both hashes must match. Switching branches rewrites mtimes and forces a full rebuild, and macOS `ld64` restamps `LC_UUID`, so the hash changes even when source does not — always reinstall after a checkout.

All observation gates are solo-testable.

---

## File Structure

| File | Responsibility | Change |
|---|---|---|
| `gameSource/LivingLifePage.h` | declare the staging helper | Modify (Task 1) |
| `gameSource/LivingLifePage.cpp` | staging helper, capture, drain, movement-clear | Modify (Tasks 1–3) |
| `gameSource/yummyLife.h` | declare `YummyLife::ActionQueue` | Modify (Tasks 2–4) |
| `gameSource/yummyLife.cpp` | queue storage and draw | Modify (Tasks 2–4) |
| `gameSource/hetuwmod.h` | declare the clear-key static | Modify (Task 3) |
| `gameSource/hetuwmod.cpp` | config registrations, clear key, help line | Modify (Tasks 3–4) |

---

### Task 1: Extract the action staging helper (pure refactor)

Behaviour must be identical after this task. Its only purpose is to give Task 2's drain a way to stage an action exactly as a click does — including the road-speed tweak, which is easy to miss.

**Files:**
- Modify: `gameSource/LivingLifePage.h` — add a private method declaration
- Modify: `gameSource/LivingLifePage.cpp:27086-27117` — extract, then call

**Interfaces:**
- Produces: `void LivingLifePage::hetuwStageAction( const char *inMessage, int inClickDestX, int inClickDestY )` — used by Task 2's drain.

- [ ] **Step 1: Declare the helper in `gameSource/LivingLifePage.h`**

Add beside the other `hetuw*` accessors (near `hetuwGetContained` at line 614):

```cpp
		// YummyLife: stage an action into the pending slot exactly as a
		// world click does (road-speed tweak included)
		void hetuwStageAction( const char *inMessage,
		                       int inClickDestX, int inClickDestY );
```

- [ ] **Step 2: Define the helper in `gameSource/LivingLifePage.cpp`**

Place it immediately after `hetuwSetNextActionMessage` (which ends around line 3075), so the two slot-writers sit together:

```cpp
void LivingLifePage::hetuwStageAction( const char *inMessage,
                                       int inClickDestX, int inClickDestY ) {
	LiveObject *ourLiveObject = getOurLiveObject();
	if( ourLiveObject == NULL ) return;

	if( nextActionMessageToSend != NULL ) {
		delete [] nextActionMessageToSend;
		nextActionMessageToSend = NULL;
		}

	nextActionMessageToSend = stringDuplicate( inMessage );

	int trueClickDestX = inClickDestX;
	int trueClickDestY = inClickDestY;

	int mapX = inClickDestX - mMapOffsetX + mMapD / 2;
	int mapY = inClickDestY - mMapOffsetY + mMapD / 2;

	if( mapY >= 0 && mapY < mMapD &&
		mapX >= 0 && mapX < mMapD ) {

		int mapI = mapY * mMapD + mapX;

		if( mMapMoveSpeeds[ mapI ] > 0 ) {
			trueClickDestX =
				lrint( inClickDestX + mMapMoveOffsets[mapI].x );
			trueClickDestY =
				lrint( inClickDestY + mMapMoveOffsets[mapI].y );
			}
		}

	ourLiveObject->actionTargetX = inClickDestX;
	ourLiveObject->actionTargetY = inClickDestY;

	ourLiveObject->actionTargetTweakX = trueClickDestX - inClickDestX;
	ourLiveObject->actionTargetTweakY = trueClickDestY - inClickDestY;

	playerActionTargetX = inClickDestX;
	playerActionTargetY = inClickDestY;
	}
```

Note the `mapX`/`mapY` derivation: the click site had them as locals, and the helper recomputes them from world coordinates using the same relation the hover code uses at `LivingLifePage.cpp:5412` (`worldX = cellX + mMapOffsetX - mMapD/2`, inverted).

- [ ] **Step 3: Call the helper from the capture site**

Replace the block at `:27086-27117` — from `nextActionMessageToSend = autoSprintf(...)` down to and including `playerActionTargetY = clickDestY;` — with:

```cpp
                char *queuedMessage =
                    autoSprintf( "%s %d %d%s#", action,
                                 sendX( clickDestX ),
                                 sendY( clickDestY ), extra );

                hetuwStageAction( queuedMessage, clickDestX, clickDestY );

                delete [] queuedMessage;
```

Do not remove the `delete [] extra;` that follows the block, and do not change the enclosing `if( send ) { ... }`.

- [ ] **Step 4: Compile gate**

```bash
LOG=$(mktemp); cd /Users/ldivito/dev/YummyLife-master/build && make -j8 > "$LOG" 2>&1; echo "exit: $?"; grep -c 'error:' "$LOG"; tail -3 "$LOG"
```

Expected: exit `0`, `0` errors, `[100%] Built target YummyLife_mac`.

- [ ] **Step 5: Observation gate — behaviour must be UNCHANGED**

Install, confirm hashes match, then play and confirm nothing is different: click to use tools, pick things up, drop them, and specifically **walk and act on a road** (the tweak path). Any behavioural difference here is a refactor bug, not a feature.

- [ ] **Step 6: Commit**

```bash
cd /Users/ldivito/dev/YummyLife-master
git add gameSource/LivingLifePage.h gameSource/LivingLifePage.cpp
git commit -m "Extract action staging into hetuwStageAction

Pure refactor. The click path set the pending slot, the action target,
and the road-speed tweak inline; a queue needs to stage actions the same
way, so both paths now share one helper."
```

---

### Task 2: The queue — storage, capture, drain, predicate

**Files:**
- Modify: `gameSource/yummyLife.h` — declare `ActionQueue`
- Modify: `gameSource/yummyLife.cpp` — storage and accessors
- Modify: `gameSource/LivingLifePage.cpp` — enqueue at the capture site, drain before `:23921`

**Interfaces:**
- Consumes: `LivingLifePage::hetuwStageAction` from Task 1; `getTrans(int, int)` (`transitionBank.h:108`, already included by `LivingLifePage.cpp`).
- Produces: `YummyLife::ActionQueue::{enqueue, frontEntry, popFront, expire, clear, size}`. Task 3 adds `draw()`; Task 4 replaces the constants with config.

- [ ] **Step 1: Declare `ActionQueue` in `gameSource/yummyLife.h`**

Add after the `ChatLog` class:

```cpp
        // Queued mouse-driven actions, drained into the client's one-slot
        // pending action. Never talks to the server.
        class ActionQueue {
            struct Entry {
                double time;
                std::string message;
                int targetX;
                int targetY;
                int actorID;
            };
            static std::vector<Entry> entries;

            public:
                static bool bEnabled;
                static void enqueue(const char* message, int targetX, int targetY,
                        int actorID);
                // false when empty; otherwise fills the out params from the head
                static bool frontEntry(std::string* outMessage, int* outTargetX,
                        int* outTargetY, int* outActorID);
                static void popFront();
                // drop head entries older than maxAge seconds
                static void expire(double now, double maxAge);
                static void clear();
                static unsigned size();
        };
```

- [ ] **Step 2: Define storage and accessors in `gameSource/yummyLife.cpp`**

Add at the end of the file, before the decay-timer section:

```cpp
// ---------------------------------------------------------------------------
// YummyLife::ActionQueue — queued mouse actions, drained into the client's
// one-slot pending action. Never sends to the server itself.
// ---------------------------------------------------------------------------

std::vector<YummyLife::ActionQueue::Entry> YummyLife::ActionQueue::entries;
bool YummyLife::ActionQueue::bEnabled = true;

static const unsigned actionQueueMaxItems = 8;

void YummyLife::ActionQueue::enqueue(const char* message, int targetX,
        int targetY, int actorID) {
    if (!bEnabled || message == NULL) return;
    if (entries.size() >= actionQueueMaxItems) return;

    Entry e;
    e.time = game_getCurrentTime();
    e.message = message;
    e.targetX = targetX;
    e.targetY = targetY;
    e.actorID = actorID;
    entries.push_back(e);
}

bool YummyLife::ActionQueue::frontEntry(std::string* outMessage, int* outTargetX,
        int* outTargetY, int* outActorID) {
    if (entries.empty()) return false;
    const Entry &e = entries.front();
    *outMessage = e.message;
    *outTargetX = e.targetX;
    *outTargetY = e.targetY;
    *outActorID = e.actorID;
    return true;
}

void YummyLife::ActionQueue::popFront() {
    if (!entries.empty()) entries.erase(entries.begin());
}

void YummyLife::ActionQueue::expire(double now, double maxAge) {
    while (!entries.empty() && now - entries.front().time > maxAge) {
        entries.erase(entries.begin());
    }
}

void YummyLife::ActionQueue::clear() {
    entries.clear();
}

unsigned YummyLife::ActionQueue::size() {
    return (unsigned)entries.size();
}
```

- [ ] **Step 3: Enqueue at the capture site in `gameSource/LivingLifePage.cpp`**

Replace the three lines Task 1 left at the capture site with a fast path plus an enqueue path. When nothing is in flight and the queue is empty, stage directly — behaviour is then identical to today and the queue costs nothing:

```cpp
                char *queuedMessage =
                    autoSprintf( "%s %d %d%s#", action,
                                 sendX( clickDestX ),
                                 sendY( clickDestY ), extra );

                // never queue player-targeted actions; BABY in particular
                // is deliberately exempt from delay reduction because
                // faster juggling annoys real players and can desync
                bool queueable =
                    YummyLife::ActionQueue::bEnabled &&
                    strncmp( queuedMessage, "BABY ", 5 ) != 0;

                if( queueable &&
                    ( nextActionMessageToSend != NULL ||
                      YummyLife::ActionQueue::size() > 0 ) ) {

                    YummyLife::ActionQueue::enqueue(
                        queuedMessage, clickDestX, clickDestY,
                        ourLiveObject->holdingID );
                    }
                else {
                    hetuwStageAction( queuedMessage, clickDestX, clickDestY );
                    }

                delete [] queuedMessage;
```

- [ ] **Step 4: Drain before the pending-action check**

Immediately before the `if( nextActionMessageToSend != NULL` block at `:23921`, add:

```cpp
    // YummyLife: feed the pending slot from the action queue. Yields when the
    // slot is occupied -- the mod's own hetuwSetNextActionMessage also writes
    // it (auto-road-run), and an already-staged action has passed its checks.
    if( YummyLife::ActionQueue::size() > 0 &&
        nextActionMessageToSend == NULL &&
        ourLiveObject != NULL ) {

        YummyLife::ActionQueue::expire( game_getCurrentTime(), 3.0 );

        std::string qMsg;
        int qX, qY, qActor;

        while( YummyLife::ActionQueue::frontEntry( &qMsg, &qX, &qY,
                                                   &qActor ) ) {

            if( ourLiveObject->holdingID != qActor ) {
                // we swapped tools; this action no longer means what we meant
                YummyLife::ActionQueue::popFront();
                continue;
                }

            int mapX = qX - mMapOffsetX + mMapD / 2;
            int mapY = qY - mMapOffsetY + mMapD / 2;

            int targetID = 0;
            if( mapY >= 0 && mapY < mMapD &&
                mapX >= 0 && mapX < mMapD ) {
                targetID = mMap[ mapY * mMapD + mapX ];
                }

            if( targetID <= 0 ||
                getTrans( ourLiveObject->holdingID, targetID ) == NULL ) {
                // whatever is there now has no interaction with what we hold
                YummyLife::ActionQueue::popFront();
                continue;
                }

            hetuwStageAction( qMsg.c_str(), qX, qY );
            YummyLife::ActionQueue::popFront();
            break;
            }
        }
```

Note the predicate is deliberately transition-validity, not identity: multi-stage work changes the target every hit (tree → trunk → stump), so identity matching would discard every repeat.

- [ ] **Step 5: Compile gate**

```bash
LOG=$(mktemp); cd /Users/ldivito/dev/YummyLife-master/build && make -j8 > "$LOG" 2>&1; echo "exit: $?"; grep -c 'error:' "$LOG"; tail -3 "$LOG"
```

Expected: exit `0`, `0` errors. If `ourLiveObject` is undeclared at the drain point, use `getOurLiveObject()` — confirm which is in scope at `:23921` rather than assuming.

- [ ] **Step 6: Observation gate**

Install, confirm hashes, then in game:

1. With an axe, click a tree three times rapidly — **all three chops land**. Before this change the surplus clicks were lost.
2. Queue chops, then let the target disappear (chop it away) — surplus entries are discarded, not applied to bare ground.
3. Queue chops, then swap held item mid-drain — remaining entries are discarded.
4. Click a baby repeatedly — behaviour is exactly as before, nothing queues.
5. Walk and act on a road — unchanged from Task 1.

- [ ] **Step 7: Commit**

```bash
cd /Users/ldivito/dev/YummyLife-master
git add gameSource/yummyLife.h gameSource/yummyLife.cpp gameSource/LivingLifePage.cpp
git commit -m "Add a player action queue

Clicks that arrive while an action is in flight are queued instead of
lost. The queue never sends -- it feeds the existing pending slot, so
pacing, acknowledgment and the timeout ladder are inherited. Entries are
discarded when the held item changed or the target no longer has any
valid transition with it."
```

---

### Task 3: Cancellation and the pip display

**Files:**
- Modify: `gameSource/yummyLife.h` / `.cpp` — add `draw()`
- Modify: `gameSource/LivingLifePage.cpp` — clear on movement click
- Modify: `gameSource/hetuwmod.cpp` — clear key, draw call

**Interfaces:**
- Consumes: `ActionQueue::{clear, size}` from Task 2; `HetuwMod::drawLeftTextWithBckgr`, `HetuwMod::getQolTextScale()`.
- Produces: `ActionQueue::draw()`; `HetuwMod::charKey_ClearActionQueue`.

- [ ] **Step 1: Declare `draw()` in `gameSource/yummyLife.h`**

Add to `ActionQueue`'s public section:

```cpp
                static void draw();     // pip row, shown at 2+ queued
```

- [ ] **Step 2: Implement `draw()` in `gameSource/yummyLife.cpp`**

Shown only at 2+ entries so a single queued action never adds clutter. Pips rather than text, per the spec — this has to be readable without taking your eyes off the work.

**`drawRect(doublePair inCenter, double inHorizontalRadius, double inVerticalRadius)`** (`minorGems/game/drawUtils.h:16`) takes **radii, not width and height** — pass half-extents or the pips come out double size.

```cpp
void YummyLife::ActionQueue::draw() {
    if (entries.size() < 2) return;

    float guiScale = HetuwMod::guiScale;
    float ts = HetuwMod::getQolTextScale();

    double pipW = 10 * guiScale * ts;
    double pipH = 6 * guiScale * ts;
    double gap  = 5 * guiScale * ts;

    unsigned n = (unsigned)entries.size();
    double totalW = n * pipW + (n - 1) * gap;

    // centred under the player
    doublePair pos = lastScreenViewCenter;
    pos.x -= totalW / 2 - pipW / 2;
    pos.y -= 90 * guiScale;

    for (unsigned i = 0; i < n; i++) {
        // head of the queue brightest, the rest dimmer
        setDrawColor(0.6, 0.9, 1, i == 0 ? 0.9 : 0.45);
        drawRect(pos, pipW / 2, pipH / 2);
        pos.x += pipW + gap;
    }
}
```

- [ ] **Step 3: Draw it from `livingLifeDraw` in `gameSource/yummyLife.cpp`**

Beside the existing `ChatLog::draw(); Pings::draw();` calls:

```cpp
    ChatLog::draw();
    Pings::draw();
    ActionQueue::draw();
```

- [ ] **Step 4: Clear the queue on a movement click in `gameSource/LivingLifePage.cpp`**

**`mustMove` does not mean "the player asked to move."** It is set true both by a plain click on empty ground (`:26647`, `destID == 0`) *and* by clicking a non-adjacent object when a path is found (`:26899`, alongside `canExecute = true`). The second is the queue's core use case. Since the enqueue runs earlier in the same `pointerDown` call, clearing on `mustMove` alone would enqueue an action and then immediately wipe the whole queue, so only already-adjacent targets would ever queue.

Clear only when the click did **not** act. Declare a flag in a scope enclosing both the `if( canExecute && ! killMode )` block and the `if( mustMove )` block — verify the actual scope in source, they are siblings inside `pointerDown`:

```cpp
    bool actionThisClick = false;
```

Set it `true` on both paths of the queueable decision — the `enqueue` branch and the `hetuwStageAction` branch. Then, as the first statement of the `mustMove` block:

```cpp
    if( mustMove ) {
        // YummyLife: a move that does not also act means the player
        // changed their mind
        if( ! actionThisClick ) {
            YummyLife::ActionQueue::clear();
            }
```

Resulting behaviour:

| Click | Acted? | Queue |
|---|---|---|
| empty ground | no | cleared |
| fleeing an animal | no | cleared |
| far tree (walk + act) | yes | kept, entry added |
| adjacent tree | yes | kept, entry added |

This still covers panic movement — fleeing drops the queue automatically.

- [ ] **Step 5: Add the clear key in `gameSource/hetuwmod.cpp`**

Declare beside the other key statics in `hetuwmod.h` (public section, near `charKey_ShowKinTree`):

```cpp
	static unsigned char charKey_ClearActionQueue;
```

Define beside the others (near `hetuwmod.cpp:105`) — `,` because every letter a–z is already bound:

```cpp
unsigned char HetuwMod::charKey_ClearActionQueue = ',';
```

Handle it beside the chat-log toggle (~`:3799`):

```cpp
	if (!commandKey && isCharKey(inASCII, charKey_ClearActionQueue)) {
		YummyLife::ActionQueue::clear();
		return true;
	}
```

- [ ] **Step 6: Compile gate**

```bash
LOG=$(mktemp); cd /Users/ldivito/dev/YummyLife-master/build && make -j8 > "$LOG" 2>&1; echo "exit: $?"; grep -c 'error:' "$LOG"; tail -3 "$LOG"
```

Expected: exit `0`, `0` errors.

- [ ] **Step 7: Observation gate**

Install, confirm hashes, then in game:

1. Queue 3+ chops — a row of pips appears under the player, the leftmost brighter than the rest, and shrinks as they drain; nothing appears for a single action.
2. Queue chops, then click distant **empty ground** — queue clears and you simply walk.
3. Queue chops, then click a **distant tree** (a target you must walk to) — the queue is **kept** and the new action is added. This is the case the `mustMove` conflation broke; verify it explicitly.
4. Queue chops, then press `,` — queue clears without moving.

- [ ] **Step 8: Commit**

```bash
cd /Users/ldivito/dev/YummyLife-master
git add gameSource/yummyLife.h gameSource/yummyLife.cpp gameSource/LivingLifePage.cpp gameSource/hetuwmod.h gameSource/hetuwmod.cpp
git commit -m "Add action queue cancellation and display

A plain movement click clears the queue -- including panic movement --
and a dedicated key clears it in place. The count is shown at 2+ queued."
```

---

### Task 4: Config plumbing

**Files:**
- Modify: `gameSource/yummyLife.h` / `.cpp` — expose the limits as settable statics
- Modify: `gameSource/LivingLifePage.cpp` — use the configured age
- Modify: `gameSource/hetuwmod.cpp` — four registrations

**Interfaces:**
- Consumes: `ActionQueue::bEnabled` from Task 2; `charKey_ClearActionQueue` from Task 3.
- Produces: `ActionQueue::maxItems`, `ActionQueue::maxAge` as public statics bound to config.

- [ ] **Step 1: Replace the file-scope constant with public statics**

In `gameSource/yummyLife.h`, add to `ActionQueue`'s public section:

```cpp
                static int maxItems;    // config: action_queue_max_items
                static int maxAge;      // config: action_queue_max_age, seconds
```

In `gameSource/yummyLife.cpp`, delete `static const unsigned actionQueueMaxItems = 8;` and define:

```cpp
int YummyLife::ActionQueue::maxItems = 8;
int YummyLife::ActionQueue::maxAge = 3;
```

Then change the guard in `enqueue` from `actionQueueMaxItems` to:

```cpp
    if (maxItems > 0 && (int)entries.size() >= maxItems) return;
```

- [ ] **Step 2: Use the configured age at the drain**

In `gameSource/LivingLifePage.cpp`, change the expire call:

```cpp
        YummyLife::ActionQueue::expire( game_getCurrentTime(),
                                        YummyLife::ActionQueue::maxAge );
```

- [ ] **Step 3: Register the four settings in `gameSource/hetuwmod.cpp`**

In the `initSettings` YummyLife block, after the `log_chat` line:

```cpp
	yumConfig::registerSetting("enable_action_queue", YummyLife::ActionQueue::bEnabled, {postComment: " // queue mouse actions instead of dropping ones sent while another is in flight"});
	yumConfig::registerSetting("action_queue_max_items", YummyLife::ActionQueue::maxItems, {postComment: " // most actions held at once"});
	yumConfig::registerSetting("action_queue_max_age", YummyLife::ActionQueue::maxAge, {postComment: " // seconds before a queued action is considered stale"});
```

and register the key beside the other `key_*` settings (~`:899`):

```cpp
	yumConfig::registerSetting("key_clear_action_queue", charKey_ClearActionQueue);
```

- [ ] **Step 4: Add the help-screen line**

Directly after the chat-log entry's `drawPos.y -= lineHeight;` (~`:5547`), matching the four-line pattern the neighbouring entries use:

```cpp
	if (YummyLife::ActionQueue::size() > 0) setHelpColorSpecial();
	else setHelpColorNormal();
	snprintf(str, sizeof(str), "%c CLEAR ACTION QUEUE", toupper(charKey_ClearActionQueue));
	livingLifePage->hetuwDrawScaledHandwritingFont( str, drawPos, guiScale );
	drawPos.y -= lineHeight;
```

The `setHelpColorSpecial()` call highlights the line while a queue is live, which is how the neighbours signal an active state.

- [ ] **Step 5: Compile gate**

```bash
LOG=$(mktemp); cd /Users/ldivito/dev/YummyLife-master/build && make -j8 > "$LOG" 2>&1; echo "exit: $?"; grep -c 'error:' "$LOG"; tail -3 "$LOG"
```

Expected: exit `0`, `0` errors.

- [ ] **Step 6: Observation gate**

Install, confirm hashes. Delete `~/ohol-yummylife/yummylife.cfg` so it regenerates, launch once, then confirm the four new keys appear with defaults `1`, `8`, `3`, `,`. Then:

1. Set `enable_action_queue=0`, restart — rapid clicks behave exactly as before this branch.
2. Set `action_queue_max_items=2`, restart — no more than 2 actions ever queue.
3. Press `H` and confirm the clear-queue line appears in the help overlay.

- [ ] **Step 7: Commit**

```bash
cd /Users/ldivito/dev/YummyLife-master
git add gameSource/yummyLife.h gameSource/yummyLife.cpp gameSource/LivingLifePage.cpp gameSource/hetuwmod.cpp
git commit -m "Make the action queue configurable

enable_action_queue, action_queue_max_items, action_queue_max_age and
key_clear_action_queue, plus a help-screen entry."
```

---

## Post-implementation

Add the action queue to the feature list in `docs/superpowers/specs/2026-07-23-food-assistant-attention-pings-design.md`, and note in the repo that this implements selb/YumLife#49 narrowed to mouse-driven actions.
