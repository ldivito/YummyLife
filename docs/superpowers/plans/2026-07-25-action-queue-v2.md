# Player Action Queue (revision 2) — Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** Queue mouse clicks that the client currently discards while an action awaits acknowledgment, and replay them once it lands.

**Architecture:** Revision 1 queued protocol messages and failed — its capture branch was unreachable. Revision 2 captures at `LivingLifePage.cpp:25791`, the line that actually throws the click away, stores a *click snapshot*, and replays it through `pointerDown`/`pointerUp` using the same synthetic-click pattern the road auto-run already uses. Replay re-derives the action, target, container slot and adjacency flags against a current map.

**Tech Stack:** C++ (libc++ / clang, macOS arm64), CMake. Design spec: `docs/superpowers/specs/2026-07-25-action-queue-design.md` (revision 2 — read its "why revision 1 failed" section).

## Global Constraints

- **Branch:** continue on `action-queue`. Git and `build-mac.sh` need the Bash sandbox disabled — writes to `.git` and `~/ohol-yummylife` fail otherwise.
- **The queue never calls `sendToServerSocket`.** Replay goes through `pointerDown`, which reaches the pre-existing send path. Pacing, acknowledgment and the timeout ladder are inherited.
- **Never recompute `modClick` during replay.** It is derived from live input state (`mEKeyDown`, `isLastMouseButtonRight()`), so a queued right-click would replay as a left-click. Use the snapshot.
- **Synthetic clicks are never queued.** When `isAutoClick` or `mForceGroundClick` is set the click is the mod's own (road auto-run, `hetuwClickMove`), not the player's intent.
- **Player-targeted clicks are never queued.** Detected by scanning `gameObjects` for a player at the clicked cell — there is no protocol string to test at this point, and `pointerDown`'s hit detection runs below the capture site.
- **The predicate applies to action entries only.** Move entries (empty target cell) must skip it, or they are discarded as invalid every time.
- **Predicate is exactly two conditions** for action entries: held object still equals `actorID`, and `getTrans(heldID, currentTargetID)` non-null. No identity matching, no expected-result check — multi-stage work changes the target every hit.
- clangd diagnostics in this repo are pure noise (no include paths). Only `make` output counts.

## Verification approach — read before Task 1

No unit test framework exists. Each task gates on a compile check plus in-game observation.

**Compile gate** — the shell is zsh, where a `${PIPESTATUS[0]}` guard expands to empty and always passes:

```bash
LOG=$(mktemp); cd /Users/ldivito/dev/YummyLife-master/build && make -j8 > "$LOG" 2>&1; echo "exit: $?"; grep -c 'error:' "$LOG"; tail -3 "$LOG"
```

**Install gate:**

```bash
cd /Users/ldivito/dev/YummyLife-master && ./build-mac.sh
shasum build/YummyLife_mac ~/ohol-yummylife/YummyLife_mac
```

Both hashes must match.

**The gate revision 1 failed** is Task 3's: three rapid chops must all land, and the console must stop printing `Skipping click, action pending` for queueable clicks. Revision 1 passed every other test trivially because the queue was always empty. Task 2 has an earlier gate that catches the same class of failure sooner — the pips must appear.

---

## File Structure

| File | Responsibility | Change |
|---|---|---|
| `gameSource/yummyLife.h` | `ActionQueue` declaration | Modify (Tasks 1, 4) |
| `gameSource/yummyLife.cpp` | queue storage, draw | Modify (Tasks 1, 4) |
| `gameSource/LivingLifePage.h` | replay flags, player-at-cell helper | Modify (Tasks 2, 3) |
| `gameSource/LivingLifePage.cpp` | remove dead code, capture, replay | Modify (Tasks 1–3) |
| `gameSource/hetuwmod.cpp` | config comments | Modify (Task 4) |

---

### Task 1: Reshape to click snapshots and remove the dead code

Revision 1's capture block, drain block and `actionThisClick` flag are all unreachable or obsolete. Remove them and change `Entry` to hold a click. After this task the build behaves exactly as it did after the `hetuwStageAction` refactor — the queue exists but nothing fills it.

**Files:**
- Modify: `gameSource/yummyLife.h` — `ActionQueue`
- Modify: `gameSource/yummyLife.cpp` — storage and accessors
- Modify: `gameSource/LivingLifePage.cpp` — delete the old capture and drain

**Interfaces:**
- Produces: `ActionQueue::enqueue(float, float, char, int, int, int, char)` and `ActionQueue::frontEntry(float*, float*, char*, int*, int*, int*, char*)` — used by Tasks 2 and 3.

- [ ] **Step 1: Replace `Entry` and the enqueue/frontEntry signatures in `gameSource/yummyLife.h`**

```cpp
        class ActionQueue {
            struct Entry {
                double time;      // enqueue time, for the staleness cap
                float  clickX;    // absolute world units, as passed to pointerDown
                float  clickY;
                char   modClick;  // snapshotted; never recomputed at replay
                int    actorID;   // object held when the click was made
                int    targetX;   // derived cell, for the predicate only
                int    targetY;
                char   isMove;    // empty target cell: skip the predicate
            };
            static std::vector<Entry> entries;

            public:
                static bool bEnabled;
                static int maxItems;    // config: action_queue_max_items
                static int maxAge;      // config: action_queue_max_age, seconds

                static void enqueue(float clickX, float clickY, char modClick,
                        int actorID, int targetX, int targetY, char isMove);
                static bool frontEntry(float* outClickX, float* outClickY,
                        char* outModClick, int* outActorID,
                        int* outTargetX, int* outTargetY, char* outIsMove);
                static void popFront();
                static void expire(double now, double maxAge);
                static void clear();
                static unsigned size();
                static void draw();
        };
```

`isMove` is load-bearing: the predicate rejects any entry whose target cell is empty, which is exactly what a queued movement click looks like. Without this flag every queued move is discarded.

- [ ] **Step 2: Update `enqueue` and `frontEntry` in `gameSource/yummyLife.cpp`**

Replace the existing bodies:

```cpp
void YummyLife::ActionQueue::enqueue(float clickX, float clickY, char modClick,
        int actorID, int targetX, int targetY, char isMove) {
    if (!bEnabled) return;
    if (maxItems > 0 && (int)entries.size() >= maxItems) return;

    Entry e;
    e.time = game_getCurrentTime();
    e.clickX = clickX;
    e.clickY = clickY;
    e.modClick = modClick;
    e.actorID = actorID;
    e.targetX = targetX;
    e.targetY = targetY;
    e.isMove = isMove;
    entries.push_back(e);
}

bool YummyLife::ActionQueue::frontEntry(float* outClickX, float* outClickY,
        char* outModClick, int* outActorID,
        int* outTargetX, int* outTargetY, char* outIsMove) {
    if (entries.empty()) return false;
    const Entry &e = entries.front();
    *outClickX = e.clickX;
    *outClickY = e.clickY;
    *outModClick = e.modClick;
    *outActorID = e.actorID;
    *outTargetX = e.targetX;
    *outTargetY = e.targetY;
    *outIsMove = e.isMove;
    return true;
}
```

`popFront`, `expire`, `clear`, `size` and `draw` are unchanged.

- [ ] **Step 3: Delete revision 1's capture block in `gameSource/LivingLifePage.cpp`**

At the click site (search for `YummyLife::ActionQueue::enqueue` — around `:27176`), remove the `queueable` computation and the if/else, restoring the plain call Task 1 of the previous plan left:

```cpp
                char *queuedMessage =
                    autoSprintf( "%s %d %d%s#", action,
                                 sendX( clickDestX ),
                                 sendY( clickDestY ), extra );

                hetuwStageAction( queuedMessage, clickDestX, clickDestY );

                delete [] queuedMessage;
```

- [ ] **Step 4: Delete revision 1's drain block**

Search for `YummyLife::ActionQueue::frontEntry` in `step()` (around `:23965`) and remove the whole `if( YummyLife::ActionQueue::size() > 0 && ...) { ... }` block. The `if( nextActionMessageToSend != NULL` block that follows it stays.

- [ ] **Step 5: Delete the `actionThisClick` flag and the movement clear**

Remove the `bool actionThisClick = false;` declaration, both `actionThisClick = true;` assignments, and the `if( mustMove && ! actionThisClick ) { YummyLife::ActionQueue::clear(); }` block — restore that block's original first statement. Cancellation now happens at capture time instead.

- [ ] **Step 6: Compile gate**

```bash
LOG=$(mktemp); cd /Users/ldivito/dev/YummyLife-master/build && make -j8 > "$LOG" 2>&1; echo "exit: $?"; grep -c 'error:' "$LOG"; tail -3 "$LOG"
```

Expected: exit `0`, `0` errors. Then `grep -n "ActionQueue::" gameSource/LivingLifePage.cpp` should return **nothing** — every reference in that file is now gone.

- [ ] **Step 7: Observation gate — behaviour unchanged**

Install, confirm hashes, play briefly: clicking, using tools and walking behave exactly as before. Nothing queues; no pips.

- [ ] **Step 8: Commit**

```bash
cd /Users/ldivito/dev/YummyLife-master
git add gameSource/yummyLife.h gameSource/yummyLife.cpp gameSource/LivingLifePage.cpp
git commit -m "Reshape the action queue to hold click snapshots

Revision 1 queued protocol messages captured where the pending slot was
occupied; that branch was unreachable. Entry now holds a click, and the
dead capture and drain are removed. Nothing fills the queue yet."
```

---

### Task 2: Capture at the discard point

**Files:**
- Modify: `gameSource/LivingLifePage.h` — declare the player-at-cell helper
- Modify: `gameSource/LivingLifePage.cpp` — the helper, and the capture at `:25791`

**Interfaces:**
- Consumes: `ActionQueue::{enqueue, clear}` from Task 1.
- Produces: `bool LivingLifePage::hetuwPlayerAtCell( int inCellX, int inCellY )`.

- [ ] **Step 1: Declare the helper in `gameSource/LivingLifePage.h`**

Beside the other `hetuw*` accessors (near `hetuwGetContained`):

```cpp
		// YummyLife: is a visible player standing on this cell?
		bool hetuwPlayerAtCell( int inCellX, int inCellY );
```

- [ ] **Step 2: Define the helper in `gameSource/LivingLifePage.cpp`**

Place it beside `hetuwStageAction`. Confirm how `gameObjects` is declared before writing the loop — match the iteration style already used in this file:

```cpp
bool LivingLifePage::hetuwPlayerAtCell( int inCellX, int inCellY ) {
	for( int i=0; i<gameObjects.size(); i++ ) {
		LiveObject *o = gameObjects.getElement( i );

		if( o == NULL || o->outOfRange || o->hide ) continue;

		if( lrint( o->currentPos.x ) == inCellX &&
			lrint( o->currentPos.y ) == inCellY ) {
			return true;
			}
		}
	return false;
	}
```

The `outOfRange`/`hide` filter matches what `hetuwmod.cpp:3147` and `:5975` already use.

- [ ] **Step 3: Capture at the discard point**

Replace the body of the `if( playerActionPending )` block at `:25791`:

```cpp
    if( playerActionPending ) {

        // YummyLife: the client is about to throw this click away. Queue it
        // and replay it once the pending action is acknowledged.
        //
        // Synthetic clicks (road auto-run, hetuwClickMove) are the mod's own,
        // not the player's intent, so they are never queued. Clicks on a
        // player are never queued either: the predicate checks mMap, which
        // holds objects and not people, so such an entry would have no
        // validity check at all.
        if( YummyLife::ActionQueue::bEnabled &&
            ! mReplayingQueuedClick &&
            ! isAutoClick &&
            ! mForceGroundClick ) {

            int cellX = lrintf( inX / CELL_D );
            int cellY = lrintf( inY / CELL_D );

            if( ! hetuwPlayerAtCell( cellX, cellY ) ) {

                int mapX = cellX - mMapOffsetX + mMapD / 2;
                int mapY = cellY - mMapOffsetY + mMapD / 2;

                int targetID = 0;
                if( mapY >= 0 && mapY < mMapD &&
                    mapX >= 0 && mapX < mMapD ) {
                    targetID = mMap[ mapY * mMapD + mapX ];
                    }

                char isMove = ( targetID <= 0 );

                if( isMove ) {
                    // clicking bare ground means abandoning what was queued
                    YummyLife::ActionQueue::clear();
                    }

                LiveObject *us = getOurLiveObject();

                YummyLife::ActionQueue::enqueue(
                    inX, inY, modClick,
                    us != NULL ? us->holdingID : 0,
                    cellX, cellY, isMove );
                }
            }

        printf( "Skipping click, action pending\n" );

        // block further actions until update received to confirm last
        // action
        return;
        }
```

Note `mReplayingQueuedClick` is referenced here but introduced in Task 3. Declare it in `LivingLifePage.h` now as `char mReplayingQueuedClick;`, initialise it to `false` in the constructor beside `mForceGroundClick`, and leave it otherwise unused this task — that keeps this task compiling on its own.

- [ ] **Step 4: Compile gate**

```bash
LOG=$(mktemp); cd /Users/ldivito/dev/YummyLife-master/build && make -j8 > "$LOG" 2>&1; echo "exit: $?"; grep -c 'error:' "$LOG"; tail -3 "$LOG"
```

Expected: exit `0`, `0` errors.

- [ ] **Step 5: Observation gate — the queue must actually fill**

This is the gate revision 1 lacked. Install, confirm hashes, then with an axe click a tree three times rapidly.

Expected: **a pip row appears** (2+ entries). The chops still do not all land — replay arrives in Task 3 — but the pips prove capture works. If no pips appear, capture is not reached and Task 3 must not be started.

Also confirm: clicking bare ground while pips are showing makes them vanish (the queue cleared), and clicking a *player* repeatedly adds no pips.

- [ ] **Step 6: Commit**

```bash
cd /Users/ldivito/dev/YummyLife-master
git add gameSource/LivingLifePage.h gameSource/LivingLifePage.cpp
git commit -m "Capture discarded clicks into the action queue

pointerDown throws every click away while an action is pending; that is
exactly the window worth capturing. Snapshots the click there. Synthetic
and player-targeted clicks are excluded, and a bare-ground click clears
the queue before queueing the move."
```

---

### Task 3: Replay

**Files:**
- Modify: `gameSource/LivingLifePage.h` — `mReplayModClick`
- Modify: `gameSource/LivingLifePage.cpp` — replay guards and the replay block

**Interfaces:**
- Consumes: `ActionQueue::{size, expire, frontEntry, popFront}`; `getTrans` (`transitionBank.h:108`, already included).

- [ ] **Step 1: Add the mod-click snapshot member to `gameSource/LivingLifePage.h`**

Beside `mReplayingQueuedClick`:

```cpp
        char mReplayModClick;
```

Initialise to `false` in the constructor.

- [ ] **Step 2: Suppress the UI handlers during replay**

At the top of `pointerDown` (`:25736`, `:25740`), add the flag to the existing guards so minitech and HetuwMod do not re-consume a click they already declined:

```cpp
    if (!mForceGroundClick && !mReplayingQueuedClick &&
        !isLastMouseButtonRight() &&
        minitech::livingLifePageMouseDown( inX, inY )) return;
	
	if (!mForceGroundClick && !mReplayingQueuedClick &&
		HetuwMod::livingLifePageMouseDown( inX, inY ))
		return;
```

- [ ] **Step 3: Use the snapshotted `modClick`**

At `:25766`, replace the derivation:

```cpp
    char modClick = false;

    if( mReplayingQueuedClick ) {
        modClick = mReplayModClick;
        }
    else if( ( mEKeyDown && mEKeyEnabled ) ||
             ( isLastMouseButtonRight() && !mForceGroundClick ) ) { // hetuw mod && !mForceGroundClick
        modClick = true;
        }
```

- [ ] **Step 4: Add the replay block in `step()`**

Immediately before the `if( nextActionMessageToSend != NULL` block (where revision 1's drain was removed in Task 1):

```cpp
    // YummyLife: replay one queued click once the previous action has been
    // acknowledged. Replay goes through pointerDown so the action, target,
    // container slot and adjacency flags are all re-derived against the
    // current map -- the queue itself never sends anything.
    if( YummyLife::ActionQueue::size() > 0 &&
        ! playerActionPending &&
        nextActionMessageToSend == NULL &&
        ! mReplayingQueuedClick &&
        ourLiveObject != NULL ) {

        YummyLife::ActionQueue::expire( game_getCurrentTime(),
                                        YummyLife::ActionQueue::maxAge );

        float qX, qY;
        char qMod, qIsMove;
        int qActor, qTX, qTY;

        while( YummyLife::ActionQueue::frontEntry( &qX, &qY, &qMod, &qActor,
                                                   &qTX, &qTY, &qIsMove ) ) {

            if( ! qIsMove ) {
                // action entries only: a queued move has no target to check

                if( ourLiveObject->holdingID != qActor ) {
                    // we swapped tools; this click no longer means what we meant
                    YummyLife::ActionQueue::popFront();
                    continue;
                    }

                int mapX = qTX - mMapOffsetX + mMapD / 2;
                int mapY = qTY - mMapOffsetY + mMapD / 2;

                int targetID = 0;
                if( mapY >= 0 && mapY < mMapD &&
                    mapX >= 0 && mapX < mMapD ) {
                    targetID = mMap[ mapY * mMapD + mapX ];
                    }

                if( targetID <= 0 ||
                    getTrans( ourLiveObject->holdingID, targetID ) == NULL ) {
                    // without this, a vanished target would replay as a click
                    // on bare ground, i.e. a walk onto that tile
                    YummyLife::ActionQueue::popFront();
                    continue;
                    }
                }

            float savedX = lastMouseX;
            float savedY = lastMouseY;

            mReplayingQueuedClick = true;
            mReplayModClick = qMod;

            pointerDown( qX, qY );
            pointerUp( qX, qY );

            mReplayingQueuedClick = false;

            lastMouseX = savedX;
            lastMouseY = savedY;

            YummyLife::ActionQueue::popFront();
            break;
            }
        }
```

This mirrors the road auto-run at `:23820` and `hetuwClickMove` at `:25646`, including saving and restoring `lastMouseX`/`lastMouseY`.

- [ ] **Step 5: Compile gate**

```bash
LOG=$(mktemp); cd /Users/ldivito/dev/YummyLife-master/build && make -j8 > "$LOG" 2>&1; echo "exit: $?"; grep -c 'error:' "$LOG"; tail -3 "$LOG"
```

Expected: exit `0`, `0` errors. Confirm `ourLiveObject` is in scope at the replay point; if not, use `getOurLiveObject()`.

- [ ] **Step 6: Observation gate — the gate revision 1 failed**

Install, confirm hashes, then in game:

1. **Three rapid chops on a tree — all three land.** Pips appear then drain to nothing. This is the headline test.
2. Console: `Skipping click, action pending` stops appearing for queueable clicks.
3. Queue chops, then let the target vanish — surplus entries are discarded, and you do **not** walk onto the empty tile.
4. Queue chops, then swap held item — remaining entries are discarded.
5. Queue chops, then click distant bare ground — queue clears and you walk there.
6. Queue chops, then press `,` — queue clears without moving.
7. Two rapid slot-uses on a `+useOnContained` container — the second acts on the item aimed at.
8. Start a road auto-run with a queue pending — the queue is not wiped by the auto-clicks.
9. A right-click (mod-click) queued behind another action replays as a mod-click, not a plain click.

- [ ] **Step 7: Commit**

```bash
cd /Users/ldivito/dev/YummyLife-master
git add gameSource/LivingLifePage.h gameSource/LivingLifePage.cpp
git commit -m "Replay queued clicks through pointerDown

Follows the road auto-run's existing synthetic-click pattern. Replaying
the click rather than a stored message means the action, target,
container slot and adjacency flags are re-derived against a current map."
```

---

### Task 4: Config comments and parked minors

**Files:**
- Modify: `gameSource/hetuwmod.cpp` — config comments
- Modify: `gameSource/yummyLife.cpp` — pip centring

- [ ] **Step 1: Document the sentinel meanings**

`action_queue_max_items <= 0` means *unlimited*; `action_queue_max_age <= 0` means *effectively disabled*. Same value, opposite meanings, and the generated config is the only documentation a player sees. Update both `postComment` strings:

```cpp
	yumConfig::registerSetting("action_queue_max_items", YummyLife::ActionQueue::maxItems, {postComment: " // most actions held at once; 0 or less = unlimited"});
	yumConfig::registerSetting("action_queue_max_age", YummyLife::ActionQueue::maxAge, {postComment: " // seconds before a queued action goes stale; 0 or less disables the queue"});
```

- [ ] **Step 2: Make the pips legible — size them in world units and clear the player sprite**

`drawRect` works in **world units, where a tile is `CELL_D = 128`** (`groundSprites.h:6`). The current dimensions were written as if they were pixels — `pipW = 10 * guiScale * ts` is about **7 units, ~5% of a tile** — so the pips render as a few faint semi-transparent pixels, 90 units below screen centre where the player's own sprite sits. Every other overlay in this file positions with offsets of 40–300 units; these are single digits.

Diagnostic evidence: across two instrumented sessions the queue reached depth 2–5 on hundreds of frames, so the 2-pip threshold was being met constantly and the pips were drawing the whole time — just too small to see.

Raise the dimensions roughly fivefold, so a pip is about a fifth of a tile:

```cpp
    double pipW = 34 * guiScale * ts;
    double pipH = 18 * guiScale * ts;
    double gap  = 14 * guiScale * ts;
```

and move the row clear of the sprite, about a tile below the player's feet: change the `pos.y` offset from `90 * guiScale` to `130 * guiScale`.

- [ ] **Step 2b: Centre the pips on the player, not the view**

`draw()` uses `lastScreenViewCenter`, which detaches from the player under fix-camera. Derive the player's position the way `hetuwmod.cpp:3156` does (`player->currentPos.x * CELL_D`), falling back to the view centre rather than skipping the draw:

```cpp
    doublePair pos;
    LiveObject *us = HetuwMod::ourLiveObject;
    if (us != NULL) {
        pos.x = us->currentPos.x * CELL_D;
        pos.y = us->currentPos.y * CELL_D;
    } else {
        pos = lastScreenViewCenter;
    }
    pos.x -= totalW / 2 - pipW / 2;
    pos.y -= 90 * guiScale;
```

replacing the existing two lines that seed `pos` from `lastScreenViewCenter`. Confirm `CELL_D` is visible in `yummyLife.cpp`; if not, include the header that defines it rather than hardcoding the value.

- [ ] **Step 3: Compile gate**

```bash
LOG=$(mktemp); cd /Users/ldivito/dev/YummyLife-master/build && make -j8 > "$LOG" 2>&1; echo "exit: $?"; grep -c 'error:' "$LOG"; tail -3 "$LOG"
```

Expected: exit `0`, `0` errors.

- [ ] **Step 4: Observation gate**

Install, confirm hashes. Delete `~/ohol-yummylife/yummylife.cfg` so it regenerates, launch once, confirm the two comments read as above. Then:

1. `action_queue_max_age=0` — the queue is disabled (nothing ever replays), matching the comment.
2. `action_queue_max_items=2` — no more than 2 pips ever appear.
3. `enable_action_queue=0` — behaviour identical to before the branch.
4. Toggle fix-camera with a queue showing — the pips stay with the player.

- [ ] **Step 5: Commit**

```bash
cd /Users/ldivito/dev/YummyLife-master
git add gameSource/hetuwmod.cpp gameSource/yummyLife.cpp
git commit -m "Document action queue sentinels; centre pips on the player

0-or-less means unlimited for max_items but disabled for max_age; the
generated config is the only place a player sees that. Pips followed the
view centre, which detaches from the player under fix-camera."
```

---

## Post-implementation

Add the action queue to the feature list in `docs/superpowers/specs/2026-07-23-food-assistant-attention-pings-design.md`, noting it implements selb/YumLife#49 narrowed to mouse-driven actions.
