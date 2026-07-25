# Ping history in the chat log — design

Date: 2026-07-25
Status: approved, not yet implemented

## Problem

Attention pings (`YummyLife::Pings`) are transient: a chime, a screen flash,
and for some of them a label that fades. If you are looking away, mid-craft, or
the flash lands while another overlay is up, the event is gone with no way to
recover it. There is no record of *what* pinged you.

The chat log (`I` key, `YummyLife::ChatLog`) already keeps the last 60 nearby
speech lines. It is the natural place to look for "what did I just miss".

## Goal

Every ping leaves a trace in the chat log, so pressing `I` reconstructs both the
conversation and the events of the life.

Target rendering:

```
CHAT LOG
  EVE: WHERE IS THE BERRY BUSH
> PIPPA: LEANDRO COME HERE
  YOU: COMING
! 12 YOUR BABY WAS BORN
  PIPPA: TAKE THE BASKET
! 14 AGE 14 - YOU ARE FERTILE NOW
! 23 YOU WERE CURSED
```

## Key observation

At `LivingLifePage.cpp:21345` and `:21350`, `ChatLog::add()` and
`Pings::onPlayerSays()` are invoked back-to-back on the same speech event.

When speech mentions our name, the triggering line is therefore **already in the
log** — it is the entry appended one instruction earlier. A name-mention ping
does not need speech text plumbed into `Pings`, nor a duplicate line logged. It
only needs to mark the entry that was just added.

This collapses the expensive half of the feature. Only the four non-speech pings
(baby born, cursed, age milestone, family alert) need entries of their own.

## Decisions

1. **Scope: all pings.** Name mentions highlight the speech line that caused
   them; the rest become their own event lines.
2. **Merged into the chat log, not a separate view.** Forced by the observation
   above — highlighting a speech line only makes sense in-place — and it gives
   chronology across speech and events for free.
3. **Suppression: log through cooldowns, respect config toggles.** Cooldowns
   exist to stop audio spam, so a suppressed chime still records. A disabled
   ping type (`ping_on_baby=0`) logs nothing, because the toggle means "I do not
   care about this". Master `bEnabled=false` disables everything.
   **Exception: curses** — see Risks below.
4. **Age stamps on event lines only.** Events carry the age at which they
   happened; speech stays at full width. `HetuwMod::ourAge` is public
   (`hetuwmod.h:362`) and available at every ping site.
5. **No new config setting.** The five existing per-ping toggles already gate
   every event line; a `chatlog_show_pings` knob would be a second way to
   express the same intent.

## Data model

`YummyLife::ChatLog::Entry` (`yummyLife.h:144`) gains three fields:

```cpp
struct Entry {
    enum Kind { SPEECH, MENTION, EVENT };
    Kind  kind = SPEECH;
    std::string name;      // unused for EVENT
    std::string text;
    int   age = 0;         // EVENT only
    float color[3];        // EVENT only
};
```

Colour is stored per entry rather than derived from an event-type enum at draw
time, because the colour is already in hand at every call site and storing it
avoids a second enum that would have to be kept in sync with the ping palette.

The 60-entry ring buffer is unchanged.

## Public API

Two additions to `ChatLog`:

```cpp
static void addEvent( const char* text, float r, float g, float b );
static void markLastAsMention();
```

`addEvent` stamps `HetuwMod::ourAge`, truncates like `add()` does, and pushes an
`EVENT` entry.

`markLastAsMention` promotes the most recent entry from `SPEECH` to `MENTION`.

### The guard

`ChatLog::add()` early-returns on empty text and on speech that is only trailing
map metadata (`yummyLife.cpp:204`, `:221`). If it bailed, marking
`entries.back()` would decorate an unrelated older line — a highlight would
appear on someone else's sentence.

`add()` therefore sets a file-static `lastAddAppended` recording whether it
actually pushed. `markLastAsMention()` is a no-op unless that flag is true.
`newLife()` resets it to false alongside clearing entries.

## Wiring

Four one-line insertions, all within `yummyLife.cpp`. No new call sites in
`LivingLifePage.cpp` or `hetuwmod.cpp`.

| Function | Line | Insertion | Placement | Rationale |
|---|---|---|---|---|
| `Pings::onPlayerSays` | 341 | `ChatLog::markLastAsMention()` | after `bOnNameMention` check, **before** cooldown | repeat mentions within 5s are separate events worth seeing |
| `Pings::onBabyBorn` | 368 | `addEvent("YOUR BABY WAS BORN", 1, .5, .8)` | after toggle check, **before** cooldown | twins are two real births |
| `Pings::cursePing` | 332 | `addEvent("YOU WERE CURSED", 1, .1, .1)` | **after** cooldown | dedups the two detection paths |
| `Pings::labelPing` | 386 | `addEvent(msg, r, g, b)` | in body | covers age milestones *and* family alerts at once |

Note that speech which *is* a successful curse naming us never reaches the
mention path: `onPlayerSays` calls `cursePing()` and returns early
(`yummyLife.cpp:345`). Such an event yields a `YOU WERE CURSED` event line and
no mention highlight, which is correct — the event line is the stronger record.

The `labelPing` row is why this stays small. `agePing` and `familyAlert` both
delegate to `labelPing`, which already receives exactly the message string and
colour an event line needs, and whose callers have already applied their toggle
checks.

## Colours

Event lines reuse the existing flash palette, so a log line is tinted the same
colour as the flash that was shown:

| Event | RGB | Source |
|---|---|---|
| name mention | `1, 0.9, 0.2` | `onPlayerSays` flash |
| baby born | `1, 0.5, 0.8` | `onBabyBorn` flash |
| cursed | `1, 0.1, 0.1` | `cursePing` flash |
| age milestone | `0.3, 0.6, 1` | `agePing` flash |
| family alert | `1, 0.3, 0.1` | `familyAlert` flash |

## Drawing

`ChatLog::draw()` (`yummyLife.cpp:228`) branches on `kind`:

- `SPEECH` — `"  %s: %s"`, current colours
- `MENTION` — `"> %s: %s"` in mention yellow
- `EVENT` — `"! %d %s"` (age, text) in the entry's colour

Visible lines increase from 14 to 16 (`yummyLife.cpp:243`), since events now
compete with speech for the window. Everything else in `draw()` — the QoL text
scale, `drawLeftTextWithBckgr`, the panel anchor — is unchanged.

## Out of scope

- A separate ping-only view or filter.
- Timestamps on speech lines.
- Persisting the log across lives (`newLife()` continues to clear it).
- Logging pings that fire while the master toggle is off.

## Risks

**Curse double-logging.** `cursePingCooldown` (`yummyLife.cpp:290`) is not
anti-spam like the others; its comment states it exists because "the speech and
CU paths can both fire" for a single curse. It is deduplication of one real
event detected twice. Logging before that check would produce two
`YOU WERE CURSED` lines per curse. This is the one place decision 3 is
deliberately inverted, and the wiring table reflects it.

**Mis-anchored mention highlight.** Addressed by the `lastAddAppended` guard
above. Worth an explicit in-game check with speech that carries map metadata.

## Verification

No test harness exists in this repo, so verification is a build plus in-game
observation:

1. `cd build && make -j8` — full output, not grep-filtered (piping through
   `grep` masks the exit code and has previously hidden a failure).
2. Reinstall via `build-mac.sh`, confirm the binary actually changed with
   `shasum` — a stale binary was once installed after an apparently clean build.
3. In game: reach age 3 (milestone event line), have another player say your
   first name (mention highlight on their line), and confirm `I` shows both in
   order with the age stamp on the event only.
