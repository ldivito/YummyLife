# Ping History in Chat Log — Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** Make every attention ping leave a trace in the chat log — name mentions highlight the speech line that caused them, other pings become age-stamped event lines.

**Architecture:** `ChatLog::Entry` gains a `kind` discriminator (`SPEECH` / `MENTION` / `EVENT`) plus an age stamp and colour used only by events. `ChatLog` gains two entry points, `addEvent()` and `markLastAsMention()`. `Pings` calls them from four existing functions. No new files, no changes outside `gameSource/yummyLife.{h,cpp}`.

**Tech Stack:** C++ (libc++ / clang, macOS arm64), CMake. Rendering via `HetuwMod::drawLeftTextWithBckgr`. Design spec: `docs/superpowers/specs/2026-07-25-ping-history-chat-log-design.md`.

## Global Constraints

- **No new config setting.** The five existing per-ping toggles gate every event line.
- **No changes to `hetuwmod.h`/`hetuwmod.cpp` or `LivingLifePage.cpp`.** All four insertions are inside `yummyLife.cpp`. This deliberately avoids the public/private-section trap in `hetuwmod.h` that has caused build failures before.
- **The 60-entry ring buffer is unchanged.** Only the visible-line count changes (14 → 16).
- **Enumerator scope:** `Kind` is an unscoped enum inside `struct Entry`, so all references from `ChatLog` member functions must be qualified — `Entry::SPEECH`, `Entry::MENTION`, `Entry::EVENT`. Bare `MENTION` will not compile.
- **Colours are fixed by the spec** and must match the existing flash palette exactly: mention `1, 0.9, 0.2` · baby `1, 0.5, 0.8` · curse `1, 0.1, 0.1` · age `0.3, 0.6, 1` · family `1, 0.3, 0.1`.
- **Text truncation** in `addEvent` matches `add()`: over 48 chars → first 46 + `".."`.

## Verification approach — read this before Task 1

This repo has **no unit test framework**. `test/templateBug/` is an unrelated compiler-bug reproduction, and `CMakeLists.txt` has no `enable_testing`/CTest/Catch2/gtest. The code under change is overlay rendering inside a live OpenGL game client, coupled to `HetuwMod`, `LiveObject`, font handles and GL state; standing up a harness for it would be a far larger project than this feature and is explicitly out of scope.

So the standard TDD cycle is replaced by a two-gate cycle per task:

1. **Compile gate** — `cd build && make -j8`, read the full output. Do **not** pipe through `grep`: it masks the exit code and has previously hidden a real failure.
2. **Observation gate** — a scripted in-game check with an exact expected result.

Honest limitation on the observation gate: OHOL is a live multiplayer game, so some triggers cannot be summoned on demand. Task 1's trigger (age 3) occurs about two minutes into every life and is reliably solo-testable. Task 2 requires another player to say your name and Task 3 requires a birth or a curse — neither can be forced solo, and **running a second client instance is not an option** (it races on the cache and has corrupted state before). Those two tasks therefore ship on the compile gate plus code inspection, with the observation gate completed opportunistically in a later life. Each task states which case it is. Do not claim a task is verified until its stated gate has actually run.

**Install/verify loop used by every observation gate:**

```bash
cd /Users/ldivito/dev/YummyLife-master
cd build && make -j8          # read the whole output
cd .. && ./build-mac.sh
shasum build/YummyLife_mac ~/ohol-yummylife/YummyLife_mac
```

The two hashes must match. A stale binary was installed once after an apparently clean build; comparing hashes is what catches it.

**Git:** work on branch `mac-qol`. Git commands in this environment need the Bash sandbox disabled — writes to `.git` fail with "Operation not permitted" otherwise.

---

## File Structure

| File | Responsibility | Change |
|---|---|---|
| `gameSource/yummyLife.h` | `ChatLog` class declaration — `Entry` shape and public API | Modify (lines 142–155) |
| `gameSource/yummyLife.cpp` | `ChatLog` storage/draw, `Pings` trigger logic | Modify (lines 200–259, 332–405) |

No files created. No other files touched.

---

### Task 1: Event lines

Adds the `kind`/`age`/`color` fields, the `addEvent` entry point, event rendering, and the single `labelPing` insertion that covers both age milestones and family alerts.

**Files:**
- Modify: `gameSource/yummyLife.h:142-155`
- Modify: `gameSource/yummyLife.cpp:203-226` (`add`), `:228-255` (`draw`), `:386-392` (`labelPing`)

**Interfaces:**
- Consumes: `HetuwMod::ourAge` (`hetuwmod.h:362`, public, already included by `yummyLife.cpp`); `HetuwMod::drawLeftTextWithBckgr(doublePair, const char*, float, float, float)` returning the next line's `doublePair`.
- Produces: `YummyLife::ChatLog::addEvent(const char* text, float r, float g, float b)` — used by Task 3. `Entry::Kind` with values `Entry::SPEECH`, `Entry::MENTION`, `Entry::EVENT` — `MENTION` is declared here but not produced until Task 2.

- [ ] **Step 1: Replace the `ChatLog` declaration in `gameSource/yummyLife.h`**

Replace lines 142–155 with:

```cpp
        // Chat scrollback: history of recent nearby speech and attention-ping
        // events, toggled with a key
        class ChatLog {
            struct Entry {
                enum Kind { SPEECH, MENTION, EVENT };
                Kind kind;
                std::string name;   // unused for EVENT
                std::string text;
                int age;            // EVENT only
                float color[3];     // EVENT only
            };
            static std::vector<Entry> entries;

            public:
                static bool bShow;
                static void add(const char* speakerName, const char* text, bool isSelf);
                // age-stamped ping event line
                static void addEvent(const char* text, float r, float g, float b);
                static void draw();     // call from livingLifeDraw when bShow
                static void newLife();
        };
```

- [ ] **Step 2: Set `kind` on speech entries in `gameSource/yummyLife.cpp`**

In `ChatLog::add`, immediately after `Entry e;` (line 206), add one line so the new field is never left uninitialised:

```cpp
    Entry e;
    e.kind = Entry::SPEECH;
```

- [ ] **Step 3: Add `addEvent` to `gameSource/yummyLife.cpp`**

Insert after `ChatLog::add` ends (after line 226, before `ChatLog::draw`):

```cpp
void YummyLife::ChatLog::addEvent(const char* text, float r, float g, float b) {
    if (text == NULL || text[0] == '\0') return;

    Entry e;
    e.kind = Entry::EVENT;
    e.text = text;
    if (e.text.size() > 48) e.text = e.text.substr(0, 46) + "..";
    e.age = (int)HetuwMod::ourAge;
    e.color[0] = r;
    e.color[1] = g;
    e.color[2] = b;

    entries.push_back(e);
    if (entries.size() > 60) entries.erase(entries.begin());
}
```

- [ ] **Step 4: Render event lines in `ChatLog::draw`**

Replace the body of the `else` branch in `draw` (lines 242–253) with:

```cpp
    } else {
        const unsigned maxLines = 16;
        unsigned start = entries.size() > maxLines ? entries.size() - maxLines : 0;
        char line[128];
        for (unsigned i=start; i<entries.size(); i++) {
            const Entry &e = entries[i];
            if (e.kind == Entry::EVENT) {
                snprintf(line, sizeof(line), "! %d %s", e.age, e.text.c_str());
                drawPos = HetuwMod::drawLeftTextWithBckgr(drawPos, line,
                        e.color[0], e.color[1], e.color[2]);
            } else {
                snprintf(line, sizeof(line), "  %s: %s",
                        e.name.c_str(), e.text.c_str());
                bool self = e.name == "YOU";
                drawPos = HetuwMod::drawLeftTextWithBckgr(drawPos, line,
                        1, self ? 0.9 : 1, self ? 0.4 : 1);
            }
        }
    }
```

Note the two leading spaces on speech lines: they align speech under the `! ` and `> ` prefixes so the columns line up.

- [ ] **Step 5: Log from `labelPing`**

`labelPing` (line 386) is the shared path for both `agePing` and `familyAlert`, and both callers have already applied their own toggle checks. Add one line:

```cpp
void YummyLife::Pings::labelPing(const char* msg, bool curseSound,
        float r, float g, float b) {
    snprintf(milestoneMsg, sizeof(milestoneMsg), "%s", msg);
    milestoneMsgTime = game_getCurrentTime();
    ChatLog::addEvent(msg, r, g, b);
    playChime(curseSound);
    flash(r, g, b);
}
```

- [ ] **Step 6: Compile gate**

Run:

```bash
cd /Users/ldivito/dev/YummyLife-master/build && make -j8
```

Expected: builds to completion, `YummyLife_mac` relinked, no errors. Read the entire output — do not pipe through `grep`.

If it fails with `use of undeclared identifier 'SPEECH'` or `'EVENT'`, an enumerator reference is missing its `Entry::` qualifier (see Global Constraints).

- [ ] **Step 7: Observation gate — solo-testable**

```bash
cd /Users/ldivito/dev/YummyLife-master && ./build-mac.sh
shasum build/YummyLife_mac ~/ohol-yummylife/YummyLife_mac
```

Confirm the two hashes match, then launch the game, play a life to age 3 (about two minutes), and press `I`.

Expected: a line reading `! 3 AGE 3 - YOU CAN CARRY THINGS NOW` in blue, positioned in the log at the point where the milestone fired, with speech lines indented two spaces to match.

- [ ] **Step 8: Commit**

```bash
cd /Users/ldivito/dev/YummyLife-master
git add gameSource/yummyLife.h gameSource/yummyLife.cpp
git commit -m "Log age milestones and family alerts in the chat log

ChatLog::Entry gains a kind discriminator plus an age stamp and colour
used only by events. labelPing is the single insertion point covering
both agePing and familyAlert."
```

---

### Task 2: Mention highlighting

Marks the speech line that triggered a name-mention ping. Depends on the fact that `ChatLog::add()` and `Pings::onPlayerSays()` fire back-to-back on the same speech event (`LivingLifePage.cpp:21345` and `:21350`).

**Files:**
- Modify: `gameSource/yummyLife.h` — `ChatLog` class (as rewritten in Task 1)
- Modify: `gameSource/yummyLife.cpp` — `ChatLog` statics, `add`, `draw`, `newLife`, `Pings::onPlayerSays:341`

**Interfaces:**
- Consumes: `Entry::MENTION` and the `draw` structure from Task 1.
- Produces: `YummyLife::ChatLog::markLastAsMention()` — no further consumers.

- [ ] **Step 1: Declare the new member and guard flag in `gameSource/yummyLife.h`**

In the `ChatLog` class, add the private flag directly below `static std::vector<Entry> entries;`:

```cpp
            static std::vector<Entry> entries;
            static bool lastAddAppended;
```

and add to the public section, below `addEvent`:

```cpp
                // promote the entry add() just appended to a mention
                static void markLastAsMention();
```

- [ ] **Step 2: Define the flag in `gameSource/yummyLife.cpp`**

Beside the other `ChatLog` statics (line 200–201):

```cpp
bool YummyLife::ChatLog::lastAddAppended = false;
```

- [ ] **Step 3: Maintain the flag in `ChatLog::add`**

`add()` early-returns on empty text and on speech that is only trailing map metadata. Without this flag, `markLastAsMention()` would decorate an unrelated older line.

Set it false at the very top of `add`, before the first early return:

```cpp
void YummyLife::ChatLog::add(const char* speakerName, const char* text, bool isSelf) {
    lastAddAppended = false;
    if (text == NULL || text[0] == '\0') return;
```

and true immediately after the `push_back`:

```cpp
    entries.push_back(e);
    lastAddAppended = true;
    if (entries.size() > 60) entries.erase(entries.begin());
```

Also clear it at the end of `addEvent` (written in Task 1), so the flag can only ever refer to a speech entry:

```cpp
    entries.push_back(e);
    if (entries.size() > 60) entries.erase(entries.begin());
    lastAddAppended = false;
}
```

No ping can currently interleave between `add()` and `markLastAsMention()` — they run back-to-back in the same message handler — so this changes no behaviour today. It exists so that a future caller cannot turn an event line into a mention.

- [ ] **Step 4: Add `markLastAsMention`**

Insert directly after `addEvent`:

```cpp
void YummyLife::ChatLog::markLastAsMention() {
    if (!lastAddAppended || entries.empty()) return;
    entries.back().kind = Entry::MENTION;
}
```

- [ ] **Step 5: Reset the flag in `ChatLog::newLife`**

```cpp
void YummyLife::ChatLog::newLife() {
    entries.clear();
    lastAddAppended = false;
}
```

- [ ] **Step 6: Render mention lines in `ChatLog::draw`**

Add a branch between the `EVENT` and speech cases written in Task 1:

```cpp
            if (e.kind == Entry::EVENT) {
                snprintf(line, sizeof(line), "! %d %s", e.age, e.text.c_str());
                drawPos = HetuwMod::drawLeftTextWithBckgr(drawPos, line,
                        e.color[0], e.color[1], e.color[2]);
            } else if (e.kind == Entry::MENTION) {
                snprintf(line, sizeof(line), "> %s: %s",
                        e.name.c_str(), e.text.c_str());
                drawPos = HetuwMod::drawLeftTextWithBckgr(drawPos, line,
                        1, 0.9, 0.2);
            } else {
```

- [ ] **Step 7: Mark the entry from `Pings::onPlayerSays`**

The call goes after the `bOnNameMention` toggle check but **before** the cooldown check, so that repeat mentions inside the 5-second window are all recorded. Around line 360:

```cpp
    if (!bOnNameMention) return;
    ChatLog::markLastAsMention();
    double now = game_getCurrentTime();
    if (now - lastNamePingTime < namePingCooldown) return;
```

- [ ] **Step 8: Compile gate**

Run:

```bash
cd /Users/ldivito/dev/YummyLife-master/build && make -j8
```

Expected: builds to completion, no errors. Read the entire output.

- [ ] **Step 9: Inspection gate, then opportunistic observation**

This trigger cannot be forced solo — it needs another player to say your first name, and a second client instance must not be started. Before committing, confirm by reading the code that:

1. `markLastAsMention` sits after `if (!bOnNameMention) return;` and before the `namePingCooldown` comparison.
2. Curse-flagged speech still returns early at line ~345 and so never reaches it — a curse yields an event line, not a highlight. This is intended.
3. Every `return` path in `add()` before the `push_back` leaves `lastAddAppended` false.

Then install and confirm hashes match:

```bash
cd /Users/ldivito/dev/YummyLife-master && ./build-mac.sh
shasum build/YummyLife_mac ~/ohol-yummylife/YummyLife_mac
```

Expected once the situation arises in a live game: the speech line reading your name renders as `> PIPPA: LEANDRO COME HERE` in yellow, and no other line changes appearance. Record the result when observed; do not describe this task as observation-verified before then.

- [ ] **Step 10: Commit**

```bash
cd /Users/ldivito/dev/YummyLife-master
git add gameSource/yummyLife.h gameSource/yummyLife.cpp
git commit -m "Highlight chat lines that mention us

onPlayerSays runs immediately after ChatLog::add on the same speech
event, so a mention only needs to mark the entry just appended. The
lastAddAppended guard keeps that from decorating an older line when
add() early-returned on empty or metadata-only speech."
```

---

### Task 3: Baby and curse events

Two `addEvent` calls whose placement relative to their cooldowns differs, deliberately.

**Files:**
- Modify: `gameSource/yummyLife.cpp:332-339` (`cursePing`), `:368-375` (`onBabyBorn`)

**Interfaces:**
- Consumes: `ChatLog::addEvent(const char*, float, float, float)` from Task 1.
- Produces: nothing consumed elsewhere.

- [ ] **Step 1: Log births before the cooldown check**

`babyPingCooldown` is anti-spam for audio; twins are two genuinely distinct births and should both appear. Place the call after the toggle check, before the cooldown:

```cpp
void YummyLife::Pings::onBabyBorn() {
    if (!bEnabled || !bOnBabyBorn) return;
    ChatLog::addEvent("YOUR BABY WAS BORN", 1, 0.5, 0.8);
    double now = game_getCurrentTime();
    if (now - lastBabyPingTime < babyPingCooldown) return;
    lastBabyPingTime = now;
    playChime(false);
    flash(1, 0.5, 0.8);
}
```

- [ ] **Step 2: Log curses after the cooldown check**

This is the one place the "log through cooldowns" rule is inverted, and it is not a typo. `cursePingCooldown` is not anti-spam: its comment at line 290 states it exists because "the speech and CU paths can both fire" — it deduplicates a single curse detected twice. Logging before it would produce two `YOU WERE CURSED` lines per curse. Place the call after the cooldown check:

```cpp
void YummyLife::Pings::cursePing() {
    if (!bEnabled || !bOnCursed) return;
    double now = game_getCurrentTime();
    if (now - lastCursePingTime < cursePingCooldown) return;
    lastCursePingTime = now;
    ChatLog::addEvent("YOU WERE CURSED", 1, 0.1, 0.1);
    playChime(true);
    flash(1, 0.1, 0.1);
}
```

- [ ] **Step 3: Compile gate**

Run:

```bash
cd /Users/ldivito/dev/YummyLife-master/build && make -j8
```

Expected: builds to completion, no errors. Read the entire output.

- [ ] **Step 4: Inspection gate, then opportunistic observation**

Neither trigger can be forced solo. Before committing, confirm by reading the code that the birth call is **above** `if (now - lastBabyPingTime ...)` and the curse call is **below** `lastCursePingTime = now;`. Getting these two the same way round is the single most likely defect in this task.

Then install and confirm hashes match:

```bash
cd /Users/ldivito/dev/YummyLife-master && ./build-mac.sh
shasum build/YummyLife_mac ~/ohol-yummylife/YummyLife_mac
```

Expected once observed in a live game: a birth adds one pink `! <age> YOUR BABY WAS BORN` line; a curse adds exactly **one** red `! <age> YOU WERE CURSED` line even though two detection paths fire.

- [ ] **Step 5: Commit**

```bash
cd /Users/ldivito/dev/YummyLife-master
git add gameSource/yummyLife.cpp
git commit -m "Log births and curses in the chat log

Births log before their cooldown (twins are two real events); curses
log after theirs, because cursePingCooldown deduplicates one curse
seen on both the speech and CU paths rather than limiting spam."
```

---

## Post-implementation

Once all three tasks are committed, update `docs/superpowers/specs/2026-07-23-food-assistant-attention-pings-design.md`'s feature list to mention ping history, and drop "ping history in chat log" from the proposal backlog.
