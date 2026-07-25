# Complete chat log: scrolling + file logging — design

Date: 2026-07-25
Status: approved, not yet implemented

Builds on `2026-07-25-ping-history-chat-log-design.md`, which added ping history
to the chat log. This makes that log *complete*: readable in full while playing,
and permanent on disk.

## Problem

The chat log (`I` key, `YummyLife::ChatLog`) keeps at most 60 entries and
renders only the last 16. Everything older is unreachable — there is no way to
scroll — and the whole list is discarded on rebirth. A busy town easily produces
more than 60 lines in a few minutes, so in exactly the situation where you most
want history, the log is already truncating it.

## Goal

Two capabilities:

1. **Scroll** the in-game log to read the entire current life.
2. **Persist** every speech line and ping to `yumlog.txt`, so the record
   survives death and closing the client.

## Existing infrastructure

Neither half needs new plumbing.

**File logging already exists.** `hetuwmod.h:8` defines `yumlog.txt`;
`HetuwMod::writeLineToLogs(name, data)` (`hetuwmod.cpp:1436`) appends
`unixtime | name | data`, joined with `hetuwLogSeperator` (`" | "`). It is on by
default (`bWriteLogs = true`) and already records births, deaths, coords, player
names and leaderboard names — just not speech. Both `writeLineToLogs` and
`bWriteLogs` sit in `hetuwmod.h`'s public section (governed by the `public:` at
line 153), so calling them from `yummyLife.cpp` does not hit the private-section
trap that has broken builds here before.

**Scroll dispatch already exists.** `HetuwMod::onScroll(int dir)`
(`hetuwmod.cpp:1617`) receives wheel events from `gameStep`'s mouse buffer and
routes them to zoom — but only after `Phex::onScroll(dir)` gets first refusal
and may consume them. An open panel claiming the wheel is therefore an
established pattern with a working example.

## Decisions

1. **Unbounded in-memory log, per life.** The 60-entry cap is removed. A life
   ends by age 60 (~60 minutes), so the list is naturally bounded; at roughly
   100 bytes per entry even a 2,000-line life is ~200 KB. The log still clears
   on rebirth — the file is the permanent record.
2. **Wheel scrolls the log while it is open**, mirroring the Phex pattern.
   Zoom is unavailable until the log is closed with `I`. Chosen over
   hover-detection (needs the panel rectangle in the input handler, which
   `draw()` currently derives on the fly) and over dedicated keys (less
   discoverable).
3. **Chat-log scroll is checked *after* `Phex::onScroll`,** preserving Phex's
   existing precedence when both panels are open.
4. **Separate `log_chat` setting, default on**, gated additionally by the
   existing `hetuw_log`. Chat is far higher volume than the existing records —
   hundreds of lines per life against a handful — so it needs its own switch.
5. **No category field on ping records.** Adding `baby`/`curse`/`age` would mean
   changing `addEvent`'s signature and all four call sites, and the message text
   already identifies the event.
6. **Mentions log as a `ping` record, not a second `say`.** `add()` writes the
   speech line an instant earlier; re-logging its text would duplicate every
   mention.

## Part A — scrolling

### Why unbounded storage and scrolling are one decision

With the 60-entry ring, `entries.erase(entries.begin())` shifts every index. A
scrolled-up view would silently drift as new messages arrived, requiring
offset-fixup logic on every insert. Removing eviction makes indices stable, so
"top visible line = index N" stays correct with no bookkeeping at all.

### State

One new static on `ChatLog`:

```cpp
static int scrollPos;   // -1 = stuck to bottom; >= 0 = index of top visible line
```

### Behaviour

`static void scroll(int dir);` — `dir` matches `onScroll`'s convention
(`+1` = wheel up, `-1` = wheel down).

- **Wheel up while stuck (`scrollPos == -1`):** anchor to the window currently
  on screen — `scrollPos = max(0, (int)entries.size() - (int)maxLines)` — then
  apply the same decrement as below. Both steps clamp at 0, so this is a no-op
  on a log shorter than `maxLines` rather than falling through to `-1`.
- **Wheel up while scrolled:** `scrollPos = max(0, scrollPos - 1)`.
- **Wheel down:** `scrollPos++`. If `scrollPos + maxLines >= entries.size()`,
  set `scrollPos = -1` to re-stick to the bottom.
- Reset to `-1` in `newLife()`, and whenever the log is toggled open
  (`hetuwmod.cpp:3799`), so reopening always shows the newest lines.

Removing eviction is what makes a scrolled-up view stay anchored on the same
messages as new ones arrive.

### Input

In `HetuwMod::onScroll`, immediately after the Phex check:

```cpp
if (YummyLife::ChatLog::bShow) {
    YummyLife::ChatLog::scroll(dir);
    return;
}
```

The `return` is what prevents zoom from firing as well.

### Header

The panel title gains a position indicator, so you can tell where you are:

```
CHAT LOG [42-58 of 213]
```

Numbers are 1-based and inclusive. When stuck to the bottom it reads as the
final window, e.g. `[198-213 of 213]`. With fewer entries than `maxLines` the
range simply covers everything.

## Part B — file logging

### Insertion points

The same three choke points the ping-history feature used, which is why this
stays small:

| Function | Record |
|---|---|
| `ChatLog::add()` | `say \| <name> \| <text>`, or `say_self \| YOU \| <text>` for our own speech |
| `ChatLog::addEvent()` | `ping \| <age> \| <text>` |
| `ChatLog::markLastAsMention()` | `ping \| <age> \| MENTIONED BY <name>` |

Example file content (the leading integer and separators come from
`writeLineToLogs`):

```
1753440012 | say | PIPPA | LEANDRO COME HERE
1753440015 | say_self | YOU | COMING
1753440089 | ping | 12 | YOUR BABY WAS BORN
1753440102 | ping | 12 | MENTIONED BY PIPPA
```

### Log the untruncated text

`add()` truncates to 48 characters and `addEvent()` likewise — both for
*display*. The file has no width constraint and "complete" means complete, so
the write must happen **before** truncation. Getting this wrong would silently
clip every long sentence on disk, which is precisely what this feature exists to
prevent.

For `add()` this also means writing after the `*map` metadata strip and the
empty-text check, but before the length clamp — metadata is noise, an empty line
is not a message, but a long sentence is real content.

### Gating

New public static `YummyLife::ChatLog::bLogToFile`, registered as `log_chat`
(default `1`) in the `initSettings` YummyLife block (`hetuwmod.cpp`, alongside
`show_baby_feed_timers` around line 1020). `writeLineToLogs` already early-
returns on `bWriteLogs`, so `hetuw_log=0` remains the master off-switch:

| `hetuw_log` | `log_chat` | Result |
|---|---|---|
| 1 | 1 | births, deaths, coords, chat, pings |
| 1 | 0 | births, deaths, coords only |
| 0 | either | nothing written |

## Files touched

| File | Change |
|---|---|
| `gameSource/yummyLife.h` | `ChatLog`: add `scrollPos`, `bLogToFile`, `scroll()` |
| `gameSource/yummyLife.cpp` | `add`, `addEvent`, `markLastAsMention`, `draw`, `newLife`; drop both eviction lines |
| `gameSource/hetuwmod.cpp` | two lines: `onScroll` (~1617), `initSettings` (~1020); plus scroll reset in the `I` toggle (~3799) |

Unlike the ping-history change, this does touch `hetuwmod.cpp` — but only in
three known-safe places, and it adds nothing to `hetuwmod.h`.

## Out of scope

- Search or filtering within the log.
- Carrying the in-memory log across lives.
- Rotating or size-capping `yumlog.txt`.
- A scrollbar or drag handle; the position indicator in the header covers
  orientation.

## Risks

**Wheel capture surprises the player.** With the log open, zoom silently stops
working. Mitigated by the position indicator making it obvious the panel is
interactive, and by `I` being a single keypress away. This is the accepted cost
of decision 2.

**Unbounded growth if a life somehow does not end.** The list is cleared only on
rebirth. A hung client holding a socket open indefinitely would grow it without
limit. At ~100 bytes an entry this needs hundreds of thousands of lines to
matter, and the client has other problems by then; accepted without a cap.

**`yumlog.txt` growth.** Append-only across all sessions, now gaining a few
hundred lines per life. Text, so still small in absolute terms, and `log_chat=0`
turns it off. Rotation is explicitly out of scope.

## Verification

No test harness exists in this repo, so each task gates on a compile plus
in-game observation:

1. `cd build && make -j8` with output redirected to a file and `$?` checked —
   the shell is zsh, where a `${PIPESTATUS[0]}` guard expands to empty and
   always passes.
2. Reinstall via `build-mac.sh`; confirm `shasum build/YummyLife_mac
   ~/ohol-yummylife/YummyLife_mac` matches.
3. In game: talk enough to exceed 16 lines, press `I`, wheel up and confirm
   older lines appear and the header range tracks; wheel down to the bottom and
   confirm it re-sticks; close and confirm the wheel zooms again.
4. On disk: `tail ~/ohol-yummylife/yumlog.txt` and confirm `say` / `say_self` /
   `ping` records appear with full untruncated text.

Unlike the ping-history work, all of this is solo-testable — talking to yourself
produces `say_self` lines and fills the log.
