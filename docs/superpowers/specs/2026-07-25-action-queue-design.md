# Player action queue — design

Date: 2026-07-25
Status: approved, not yet implemented

Implements the design sketched by YumLife's maintainer in
[selb/YumLife#49, "Player action queueing"](https://github.com/selb/YumLife/issues/49),
adapted to this fork and narrowed to mouse-driven actions.

## Problem

The client holds exactly **one** pending action. `nextActionMessageToSend`
(`LivingLifePage.cpp:3006`) is a single slot: an action is written to it, held
until the player has stopped moving and is adjacent to the target, then sent.
A second click while an action is in flight either overwrites the first or is
discarded.

The consequence is that multi-step work — crafting, chopping, hoeing — has to be
hand-timed against network round-trips. Every click must land after the previous
one resolves, and clicks that arrive early are silently lost.

The mod's current mitigation is `reduce_delay`, which shortens the inter-action
delay by up to 50% and carries the config comment *"Higher values may cause
server disconnects."* That trades responsiveness for protocol risk. A queue gets
most of the same responsiveness without touching the rate limit at all.

Selb states the goal directly: *"Rather than (ab)using `nextActionMessageToSend`
as a single-action queue, let's make an actual action queue."*

## What already exists

This is the load-bearing fact of the design, and it decides how risky the
feature is.

The client already implements the complete single-action lifecycle:

| Mechanism | Location | What it does |
|---|---|---|
| Pending slot | `LivingLifePage.cpp:3006` | holds one action message |
| Send gate | `:23921` | fires only once stopped moving *and* grid-adjacent to the target (or explicitly flagged not-adjacent) |
| Pacing | `:23961-23981` | hard `delay = 0.166s`, scaled by `HetuwMod::delayReduction`; also requires `!inMotion` and client position == server position |
| In-flight flag | `:23937` sets, `:20007`/`:20018`/`:20507`/`:21160` clear | tracks server acknowledgment |
| Timeout ladder | `:15120-15205` | 5s → send `PING`; 10s with `PONG` back → declare a real bug, file a report, clear state, resync position; 5s with no server traffic for 10s → declare the connection broken |

**The queue therefore never speaks to the server.** It only decides what to hand
to a slot that already exists, and every action still passes through the same
gate, the same in-flight flag, and the same timeout ladder as today. Acknowledgment
and failure recovery are not part of this work — they are already written and
shipping.

Rate limiting is likewise inherited: the 0.166s pacing sits *below* where the
queue drains, so the queue cannot outrun it.

## Decisions

1. **Mouse clicks only.** World clicks (use / pick up / drop against a target
   cell) feed the queue. Keyboard actions — `key_eat`, `key_baby`,
   `key_backpack`, `key_pocket` — continue to fire immediately. Smallest input
   surface, one predicate family, and it covers the crafting and fieldwork cases
   that motivate the feature.
2. **Transition-valid predicate**, not identity matching. See below.
3. **Two escapes:** a plain movement click clears the queue, and a dedicated key
   clears it in place.
4. **Default on.** The queue is inert unless the player clicks faster than the
   server answers; with zero or one action in flight it changes nothing.
5. **Player-targeted actions are never queued** — see Exclusions.

## Architecture

`YummyLife::ActionQueue`, declared in `yummyLife.h` and defined in
`yummyLife.cpp`, following the convention that newer subsystems live there
(`Pings`, `ChatLog`).

Two touch points in `LivingLifePage.cpp`:

- **Capture** — a world click that would have written the pending slot enqueues
  instead.
- **Drain** — immediately before the existing pending-action check at `:23921`:
  expire stale entries, discard entries whose predicate now fails, then pop one
  into `nextActionMessageToSend`.

### Entry

```cpp
struct Entry {
    double      time;        // enqueue time, for the staleness cap
    std::string message;     // protocol string, e.g. "USE 412 -89"
    int         targetX;     // absolute world coords
    int         targetY;
    int         actorID;     // object held at enqueue time
};
```

### Predicate — two conditions

At drain time an entry survives only if **both** hold:

1. The currently-held object ID still equals `actorID`.
2. `getTrans(heldID, currentTargetID)` returns non-null
   (`transitionBank.h:108`; `LivingLifePage.cpp` already includes the header).

Condition 2 is what makes the feature work at all. The intuitive predicate —
"discard unless the target cell still holds the object I clicked" — breaks the
headline use case, because multi-stage work *changes the target every hit*:
tree → trunk → stump. Under identity matching, the first chop succeeds and every
queued repeat is discarded as stale. Asking instead "does my held item still have
a valid interaction with whatever is there now?" keeps the repeats and discards
only when the object is gone or replaced by something unrelated.

Condition 1 exists because the protocol message does not name the tool — the
server applies whatever is in the player's hand. Queue "use axe on tree", swap to
a bowl mid-drain, and without this check the bowl is applied instead.

### Limits

- **Age:** 3 seconds since the oldest entry.
- **Count:** 8 entries.

Both are Selb's initial guesses and both are configurable. They do different
jobs: the age cap stops lag from banking a long tail of stale intentions; the
count cap stops a backlog from making the player unresponsive while it drains.

### Cancellation

- A plain movement click clears the queue — the player has visibly changed their
  mind, and this also covers panic movement (fleeing an animal).
- `key_clear_action_queue`, default `,`, clears in place without moving.

`,` rather than a letter because **every letter a–z is already bound** in this
mod; that is why the kin tree uses `.` and Phex uses `#`. `,` is free and sits
beside the kin-tree key.

### Visualization

Shown only at 2+ queued entries, as a short row of pips near the player rather
than a text panel — it must be readable without taking the eyes off the work.
Scales with `HetuwMod::getQolTextScale()` like the other overlays. Selb suggests
"something like a stamina bar"; pips are the same idea at a smaller footprint.

### Config

| Key | Default | Meaning |
|---|---|---|
| `enable_action_queue` | `1` | master switch |
| `action_queue_max_items` | `8` | count cap |
| `action_queue_max_age` | `3` | seconds since oldest entry |
| `key_clear_action_queue` | `,` | clear in place |

Registered in the `initSettings` YummyLife block in `hetuwmod.cpp`.

## Integration risk: the mod is already a second writer

`LivingLifePage::hetuwSetNextActionMessage(msg, x, y)` (`:3053`) is a
**mod-added** injector that writes the pending slot directly and sets
`playerActionTargetNotAdjacent = true`. It is how features such as auto-road-run
act on remote targets, and `stopAutoRoadRun` is consulted near the send gate at
`:23627`.

So the pending slot already has a writer other than the click path. A queue that
assumes sole ownership will fight those features.

**Resolution:** the drain step yields when the slot is already occupied rather
than overwriting it. This is the correct behaviour regardless — an action already
staged has passed its own checks — and it makes the queue cooperative with any
current or future injector.

## Exclusions

- **Player-targeted actions, `BABY ` pickups above all.** The pacing code at
  `:23964` deliberately does *not* apply delay reduction to `BABY ` messages,
  with a comment that juggling babies faster annoys real players and can cause a
  client-side desync. Queueing them pushes in exactly the direction that comment
  warns against.
- Keyboard-initiated actions.
- Auto-repeat, macro recording, or any action the player did not click.
- Pathfinding to remote targets.

## Files touched

| File | Change |
|---|---|
| `gameSource/yummyLife.h` | declare `YummyLife::ActionQueue` |
| `gameSource/yummyLife.cpp` | queue storage, enqueue, drain, predicate, draw |
| `gameSource/LivingLifePage.cpp` | capture at the click path; drain before `:23921`; clear on movement click |
| `gameSource/hetuwmod.cpp` | four config registrations; clear-key handling |

## Risks

**Predicate precision — accepted, with the tighter alternative rejected.**
`getTrans` reports that *a* transition exists, not that it is the one intended.
A tool with two valid interactions against the same target could perform the
wrong one.

The obvious tightening — record the expected result ID at enqueue and require the
transition still produce it — was considered and **rejected**, because it fails
the same way identity matching does. Queue three chops against a tree: all three
are enqueued while the cell still holds `tree`, so all three record the expected
result `trunk`. By the time entry 2 drains, the cell holds `trunk` and
`getTrans(axe, trunk)` produces `stump` — which does not match the recorded
expectation, so entry 2 is discarded. The stricter predicate reintroduces exactly
the multi-stage failure that condition 2 exists to avoid.

Conditions 1 and 2 as specified are therefore final. The residual imprecision —
a tool with two valid interactions on one target — is accepted, and is bounded by
the fact that the player clicked that target with that tool moments earlier.

**Queue drains into a changed world.** Even a correct predicate only checks the
instant before sending. A fast-moving town can invalidate an action between the
check and the server applying it. This is unavoidable and already true of
single actions; the queue widens the window rather than creating it.

**Interaction with `reduce_delay`.** Players running a high delay reduction *and*
a full queue push closer to the disconnect boundary than either alone. The queue
does not bypass pacing, so this is a risk of compounding, not of correctness.

## Verification

No test harness exists in this repo, so verification is a compile gate plus
in-game observation:

1. `make -j8` with output redirected and `$?` checked — the shell is zsh, where a
   `${PIPESTATUS[0]}` guard expands to empty and always passes.
2. Reinstall via `build-mac.sh`; confirm `shasum` matches on both copies.
3. In game, all solo-testable:
   - Click a tree three times rapidly with an axe: all three chops land, the pip
     row appears at 2+, and it drains to empty.
   - Queue chops, then have the target vanish (chop it to nothing): the surplus
     entries are discarded rather than applied to bare ground.
   - Queue chops, then swap held item: remaining entries are discarded.
   - Queue chops, then click distant ground: queue clears and the player simply
     walks.
   - Queue chops, then press `,`: queue clears without moving.
   - Confirm babies cannot be queued — rapid clicks on a baby behave as today.
   - Set `enable_action_queue=0`: behaviour is identical to before the change.
