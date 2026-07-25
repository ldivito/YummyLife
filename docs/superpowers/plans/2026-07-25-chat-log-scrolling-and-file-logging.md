# Complete Chat Log — Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** Make the chat log complete — scrollable in-game across the whole life, and permanently written to `yumlog.txt`.

**Architecture:** Removing the 60-entry cap makes entry indices stable, so scrolling is a single `scrollPos` index (`-1` = stuck to bottom) with no offset bookkeeping. Wheel input is claimed in `HetuwMod::onScroll` while the panel is open, mirroring how `Phex` already claims it. File logging piggybacks on the three existing `ChatLog` choke points via `HetuwMod::writeLineToLogs`.

**Tech Stack:** C++ (libc++ / clang, macOS arm64), CMake. Design spec: `docs/superpowers/specs/2026-07-25-chat-log-scrolling-and-file-logging-design.md`.

## Global Constraints

- **Branch:** `chat-log-complete`. Git commands need the Bash sandbox disabled — writes to `.git` fail with "Operation not permitted" otherwise. Same for `~/ohol-yummylife`, so `build-mac.sh` needs it too.
- **Enumerator scope:** `Kind` is an unscoped enum inside `struct Entry`. All references from `ChatLog` member functions must be qualified — `Entry::SPEECH`, `Entry::MENTION`, `Entry::EVENT`. Bare `MENTION` will not compile.
- **Visible line count is 16** and must be shared between `draw()` and `scroll()` — a local `const` in `draw()` is not sufficient once `scroll()` needs the same number.
- **Scroll direction convention:** `dir == +1` is wheel-up (back in time), `dir == -1` is wheel-down. This matches `gameStep`'s mapping (`WHEELUP → 1`, `WHEELDOWN → -1`) at `hetuwmod.cpp:1633`.
- **File records use `HetuwMod::writeLineToLogs(name, data)`**, which already prefixes `unixtime | ` and is already gated on `bWriteLogs`. Join fields with `hetuwLogSeperator` (the macro, not a literal `" | "`).
- **`writeLineToLogs` and `bWriteLogs` are public** (`hetuwmod.h:420`/`:422`, governed by the `public:` at line 153) — safe to call from `yummyLife.cpp`. Do **not** add anything to `hetuwmod.h`.
- **Log the untruncated text.** The 48-character clamp in `add()`/`addEvent()` exists for panel width only. File writes must happen before it.
- **No new entries in `hetuwmod.h`.** Task 2's config setting binds directly to `YummyLife::ChatLog::bLogToFile`.

## Verification approach — read this before Task 1

This repo has **no unit test framework** (`test/templateBug/` is an unrelated compiler-bug repro; `CMakeLists.txt` has no CTest/Catch2/gtest). The code is overlay rendering and input handling inside a live OpenGL client. Each task gates on:

1. **Compile gate** — redirect output to a file and check `$?` directly:

```bash
LOG=$(mktemp); cd /Users/ldivito/dev/YummyLife-master/build && make -j8 > "$LOG" 2>&1; echo "exit: $?"; grep -c 'error:' "$LOG"; tail -3 "$LOG"
```

Do **not** pipe `make` through `grep`/`tail` and test `${PIPESTATUS[0]}` — the shell is zsh, where that expands to empty and the check silently always passes.

2. **Observation gate** — install, verify the binary actually shipped, then check in game:

```bash
cd /Users/ldivito/dev/YummyLife-master && ./build-mac.sh
shasum build/YummyLife_mac ~/ohol-yummylife/YummyLife_mac
```

Both hashes must match. Note that switching branches rewrites file mtimes and forces a full 127-object rebuild, and macOS `ld64` stamps a fresh `LC_UUID` per link — so the binary hash changes even when source does not. Always re-install and re-check after any checkout.

Unlike the previous feature, **every gate here is solo-testable**: talking to yourself fills the log with `say_self` entries, and age milestones fire at age 3.

---

## File Structure

| File | Responsibility | Change |
|---|---|---|
| `gameSource/yummyLife.h` | `ChatLog` declaration | Modify — add `scrollPos`, `bLogToFile`, `scroll()`, `resetScroll()` |
| `gameSource/yummyLife.cpp` | `ChatLog` storage, scroll logic, draw, file writes | Modify |
| `gameSource/hetuwmod.cpp` | wheel dispatch, panel toggle, config registration | Modify — 3 small edits |

No files created.

---

### Task 1: Unbounded log and wheel scrolling

**Files:**
- Modify: `gameSource/yummyLife.h` — `ChatLog` class
- Modify: `gameSource/yummyLife.cpp:200-294` — statics, `add`, `addEvent`, `draw`, `newLife`
- Modify: `gameSource/hetuwmod.cpp:1617` (`onScroll`), `:3799` (`I` toggle)

**Interfaces:**
- Consumes: `HetuwMod::drawLeftTextWithBckgr(doublePair, const char*, float, float, float)` returning the next line position; `Phex::onScroll(int)` returning whether it consumed the event.
- Produces: `YummyLife::ChatLog::scroll(int dir)` and `YummyLife::ChatLog::resetScroll()`, both public. Task 2 does not use either.

- [ ] **Step 1: Declare scroll state and methods in `gameSource/yummyLife.h`**

In the `ChatLog` class, add the private member below `lastAddAppended`:

```cpp
            static bool lastAddAppended;
            static int scrollPos;   // -1 = stuck to bottom; >= 0 = index of top visible line
```

and add to the public section, below `markLastAsMention()`:

```cpp
                // wheel scrolling while the panel is open; dir +1 = up (back
                // in time), -1 = down
                static void scroll(int dir);
                // snap back to the newest lines
                static void resetScroll();
```

- [ ] **Step 2: Define the shared line count and the new static in `gameSource/yummyLife.cpp`**

Replace the `ChatLog` statics block (currently three lines starting `std::vector<YummyLife::ChatLog::Entry>`) with:

```cpp
// visible lines in the panel; shared by draw() and scroll()
static const int chatLogMaxLines = 16;

std::vector<YummyLife::ChatLog::Entry> YummyLife::ChatLog::entries;
bool YummyLife::ChatLog::bShow = false;
bool YummyLife::ChatLog::lastAddAppended = false;
int YummyLife::ChatLog::scrollPos = -1;
```

- [ ] **Step 3: Remove both eviction lines**

In `ChatLog::add`, delete the line:

```cpp
    if (entries.size() > 60) entries.erase(entries.begin());
```

In `ChatLog::addEvent`, delete the identical line. Both `push_back` calls stay.

This is what makes indices stable, which is what makes `scrollPos` work without fixups. The log still clears on rebirth via `newLife()`.

- [ ] **Step 4: Add `scroll` and `resetScroll`**

Insert after `markLastAsMention`:

```cpp
void YummyLife::ChatLog::scroll(int dir) {
    int size = (int)entries.size();
    if (size <= chatLogMaxLines) return;    // nothing to scroll

    if (dir > 0) {
        // wheel up = back in time
        if (scrollPos < 0) scrollPos = size - chatLogMaxLines;
        scrollPos--;
        if (scrollPos < 0) scrollPos = 0;
    } else {
        // wheel down = forward in time
        if (scrollPos < 0) return;          // already at the bottom
        scrollPos++;
        if (scrollPos + chatLogMaxLines >= size) scrollPos = -1;   // re-stick
    }
}

void YummyLife::ChatLog::resetScroll() {
    scrollPos = -1;
}
```

- [ ] **Step 5: Window the draw and add the position header**

Replace the whole `if (entries.empty()) { ... } else { ... }` block in `ChatLog::draw` — note the header moves *inside* both branches, because only the non-empty branch knows the range:

```cpp
    if (entries.empty()) {
        drawPos = HetuwMod::drawLeftTextWithBckgr(drawPos, "CHAT LOG", 1, 1, 0.4);
        HetuwMod::drawLeftTextWithBckgr(drawPos, "(NOTHING SAID YET)", 0.7, 0.7, 0.7);
    } else {
        int size = (int)entries.size();
        // clamp defensively: a stale scrollPos must never index out of range
        int start = scrollPos;
        if (start < 0 || start > size - chatLogMaxLines) {
            start = size > chatLogMaxLines ? size - chatLogMaxLines : 0;
        }
        if (start < 0) start = 0;
        int end = start + chatLogMaxLines;
        if (end > size) end = size;

        char header[64];
        snprintf(header, sizeof(header), "CHAT LOG [%d-%d of %d]",
                start + 1, end, size);
        drawPos = HetuwMod::drawLeftTextWithBckgr(drawPos, header, 1, 1, 0.4);

        char line[128];
        for (int i=start; i<end; i++) {
            const Entry &e = entries[i];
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
                snprintf(line, sizeof(line), "  %s: %s",
                        e.name.c_str(), e.text.c_str());
                bool self = e.name == "YOU";
                drawPos = HetuwMod::drawLeftTextWithBckgr(drawPos, line,
                        1, self ? 0.9 : 1, self ? 0.4 : 1);
            }
        }
    }
```

The existing `drawPos = HetuwMod::drawLeftTextWithBckgr(drawPos, "CHAT LOG", 1, 1, 0.4);` line that sat *above* the `if` is removed — it is now inside both branches.

- [ ] **Step 6: Reset scroll on rebirth**

```cpp
void YummyLife::ChatLog::newLife() {
    entries.clear();
    lastAddAppended = false;
    scrollPos = -1;
}
```

- [ ] **Step 7: Claim the wheel in `gameSource/hetuwmod.cpp`**

In `HetuwMod::onScroll` (~line 1617), insert **after** the Phex check — Phex is itself a scrollable panel and keeps its existing precedence:

```cpp
void HetuwMod::onScroll(int dir) {
	if (Phex::onScroll(dir)) return;

	if (YummyLife::ChatLog::bShow) {
		YummyLife::ChatLog::scroll(dir);
		return;
	}

	if (dir == -1)
		zoomIncrease();
	else
		zoomDecrease();

	return;
}
```

The `return` is what stops zoom from also firing.

- [ ] **Step 8: Snap to newest when the panel is opened**

At the `I` toggle (~line 3799):

```cpp
	if (!commandKey && isCharKey(inASCII, charKey_ShowChatLog)) {
		YummyLife::ChatLog::bShow = !YummyLife::ChatLog::bShow;
		if (YummyLife::ChatLog::bShow) YummyLife::ChatLog::resetScroll();
		return true;
	}
```

- [ ] **Step 9: Compile gate**

```bash
LOG=$(mktemp); cd /Users/ldivito/dev/YummyLife-master/build && make -j8 > "$LOG" 2>&1; echo "exit: $?"; grep -c 'error:' "$LOG"; tail -3 "$LOG"
```

Expected: exit `0`, error count `0`, `[100%] Built target YummyLife_mac`.

If it fails with `use of undeclared identifier 'chatLogMaxLines'`, Step 2's constant was placed below `draw()` instead of above the statics.

- [ ] **Step 10: Observation gate — solo-testable**

```bash
cd /Users/ldivito/dev/YummyLife-master && ./build-mac.sh
shasum build/YummyLife_mac ~/ohol-yummylife/YummyLife_mac
```

Hashes must match. Then in game: say enough lines to exceed 16 (talking to yourself is enough), press `I`, and confirm:

1. Header reads `CHAT LOG [N-M of T]` with `T` growing past 60 as you keep talking.
2. Wheel up shows older lines and the range decreases; wheel down returns and, at the bottom, re-sticks so new speech keeps appearing.
3. Wheel does **not** zoom while the log is open, and zooms normally once `I` closes it.
4. Closing and reopening with `I` shows the newest lines, not where you left off.

- [ ] **Step 11: Commit**

```bash
cd /Users/ldivito/dev/YummyLife-master
git add gameSource/yummyLife.h gameSource/yummyLife.cpp gameSource/hetuwmod.cpp
git commit -m "Make the chat log unbounded and scrollable

Dropping the 60-entry eviction keeps indices stable, so scroll position
is a single index with no fixups as new lines arrive. The wheel is
claimed while the panel is open, after Phex's existing first refusal."
```

---

### Task 2: Write speech and pings to yumlog.txt

**Files:**
- Modify: `gameSource/yummyLife.h` — `ChatLog` class
- Modify: `gameSource/yummyLife.cpp` — statics, `add`, `addEvent`, `markLastAsMention`
- Modify: `gameSource/hetuwmod.cpp` — `initSettings` YummyLife block (~line 1020)

**Interfaces:**
- Consumes: `HetuwMod::writeLineToLogs(std::string name, std::string str)` (`hetuwmod.h:422`, public) which writes `unixtime | name | str` to `yumlog.txt` and early-returns when `bWriteLogs` is false; `hetuwLogSeperator` (macro, `" | "`); `HetuwMod::ourAge` (`hetuwmod.h:362`, public).
- Produces: `YummyLife::ChatLog::bLogToFile`, public, bound to config key `log_chat`.

- [ ] **Step 1: Declare the toggle in `gameSource/yummyLife.h`**

Add to `ChatLog`'s public section, below `bShow`:

```cpp
                static bool bLogToFile;
```

- [ ] **Step 2: Define it in `gameSource/yummyLife.cpp`**

Beside the other `ChatLog` statics:

```cpp
bool YummyLife::ChatLog::bLogToFile = true;
```

- [ ] **Step 3: Log speech, before truncation**

In `ChatLog::add`, insert between the empty-text check and the length clamp. Placement matters: after the `*map` strip (metadata is noise) and after the empty check (an empty line is not a message), but before the clamp (a long sentence is real content that the file must keep whole).

```cpp
    if (e.text.empty()) return;
    if (bLogToFile) {
        HetuwMod::writeLineToLogs(isSelf ? "say_self" : "say",
                e.name + hetuwLogSeperator + e.text);
    }
    if (e.text.size() > 48) e.text = e.text.substr(0, 46) + "..";
```

- [ ] **Step 4: Log ping events, before truncation**

In `ChatLog::addEvent`, move the `e.age` assignment above the clamp so the log line can use it, and insert the write:

```cpp
    Entry e;
    e.kind = Entry::EVENT;
    e.text = text;
    e.age = (int)HetuwMod::ourAge;
    if (bLogToFile) {
        HetuwMod::writeLineToLogs("ping",
                std::to_string(e.age) + hetuwLogSeperator + e.text);
    }
    if (e.text.size() > 48) e.text = e.text.substr(0, 46) + "..";
    e.color[0] = r;
```

The `e.age = (int)HetuwMod::ourAge;` line that previously sat below the clamp is removed — it has moved up.

- [ ] **Step 5: Log mentions as a ping record**

The speech line is already written by `add()` an instant earlier, so this records the fact of the mention rather than repeating its text:

```cpp
void YummyLife::ChatLog::markLastAsMention() {
    if (!lastAddAppended || entries.empty()) return;
    entries.back().kind = Entry::MENTION;
    if (bLogToFile) {
        HetuwMod::writeLineToLogs("ping",
                std::to_string((int)HetuwMod::ourAge) + hetuwLogSeperator +
                "MENTIONED BY " + entries.back().name);
    }
}
```

- [ ] **Step 6: Register the config setting in `gameSource/hetuwmod.cpp`**

In the `initSettings` YummyLife block, directly after the `show_baby_feed_timers` line (~1020):

```cpp
	yumConfig::registerSetting("log_chat", YummyLife::ChatLog::bLogToFile, {postComment: " // write speech and pings to " hetuwLogFileName});
```

The trailing `hetuwLogFileName` is a macro that concatenates with the preceding string literal — the same pattern the `hetuw_log` registration uses at line 1062.

- [ ] **Step 7: Compile gate**

```bash
LOG=$(mktemp); cd /Users/ldivito/dev/YummyLife-master/build && make -j8 > "$LOG" 2>&1; echo "exit: $?"; grep -c 'error:' "$LOG"; tail -3 "$LOG"
```

Expected: exit `0`, error count `0`, `[100%] Built target YummyLife_mac`.

If `std::to_string` is undeclared, add `#include <string>` to `yummyLife.cpp` — `yummyLife.h` includes it, so this is unlikely.

- [ ] **Step 8: Observation gate — solo-testable**

```bash
cd /Users/ldivito/dev/YummyLife-master && ./build-mac.sh
shasum build/YummyLife_mac ~/ohol-yummylife/YummyLife_mac
```

Hashes must match. Play a life, say a few things including **one sentence longer than 48 characters**, reach age 3, then:

```bash
tail -20 ~/ohol-yummylife/yumlog.txt
```

Expected records, `|`-separated after the unix timestamp:

```
1753440015 | say_self | YOU | COMING
1753440089 | ping | 3 | AGE 3 - YOU CAN CARRY THINGS NOW
```

Confirm specifically that **the long sentence appears in full, with no `..` suffix** — that is the whole point of writing before truncation, and the in-panel copy will still show it clipped.

Then set `log_chat=0` in `~/ohol-yummylife/yummylife.cfg`, restart, talk, and confirm no new `say` lines appear while births/deaths still do.

- [ ] **Step 9: Commit**

```bash
cd /Users/ldivito/dev/YummyLife-master
git add gameSource/yummyLife.h gameSource/yummyLife.cpp gameSource/hetuwmod.cpp
git commit -m "Write speech and pings to yumlog.txt

Reuses the existing writeLineToLogs record format via the same three
ChatLog choke points. Writes happen before the 48-char display clamp so
the file keeps full text, and are gated by a new log_chat setting on top
of the existing hetuw_log master switch."
```

---

## Post-implementation

Add the two features to the feature list in `docs/superpowers/specs/2026-07-23-food-assistant-attention-pings-design.md`'s chat-scrollback entry.
