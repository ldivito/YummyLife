# Player action queue — design

Date: 2026-07-25
Status: **revision 2**, implemented and merged to `master` 2026-07-25, plus a
follow-up fix for click-cell resolution (see "Which cell a click is about")

Implements the idea sketched by YumLife's maintainer in
[selb/YumLife#49, "Player action queueing"](https://github.com/selb/YumLife/issues/49),
adapted to this fork and narrowed to mouse-driven actions.

## Revision history — why revision 1 failed

Revision 1 queued *protocol messages*, capturing them at the click site in
`pointerDown` when the pending-action slot was occupied. It was implemented in
full on branch `action-queue` and **did not work at all**: the enqueue branch was
unreachable. Two independent causes, both verified in source:

1. **`LivingLifePage.cpp:25791`** — `pointerDown` returns early whenever
   `playerActionPending` is set. That flag is raised the moment an action is
   sent and cleared only on server acknowledgment, so during precisely the window
   the feature existed to capture, clicks never reached the capture site ~1,400
   lines downstream.
2. **`LivingLifePage.cpp:26376`** — the pending slot is cleared unconditionally,
   at function-body depth, *before* the capture site. So the capture guard's
   `nextActionMessageToSend != NULL` was always false, and its second disjunct
   `ActionQueue::size() > 0` could never bootstrap.

The root error was in this document, not the implementation: it modelled the
client's "busy" state as *the pending slot being occupied*, when the real busy
state is `playerActionPending`. The slot is freed the instant a message is sent,
so it is non-NULL only while walking to the target or during the 0.166s pacing
delay — never while awaiting the acknowledgment, which is the dominant busy state.

Revision 2 captures at the point where the client actually discards the click.

## Problem

While an action is awaiting server acknowledgment, `pointerDown` discards every
click (`:25791`, `printf( "Skipping click, action pending\n" )`). Multi-step work
— crafting, chopping, hoeing — therefore has to be hand-timed against network
round-trips, and clicks that arrive early are lost silently. Movement clicks are
discarded in that window too, so the player cannot even begin walking.

The mod's existing mitigation is `reduce_delay`, which shortens the inter-action
delay by up to 50% and warns *"Higher values may cause server disconnects."* That
trades responsiveness for protocol risk. A queue gets the responsiveness without
touching the rate limit.

## What already exists

**The client owns the whole single-action lifecycle.** A one-slot pending action
(`:3006`), a send gate requiring the player to have stopped moving and be
grid-adjacent (`:23921`), 0.166s pacing scaled by `HetuwMod::delayReduction`
(`:23961-23981`), the `playerActionPending` flag, and a timeout ladder
(`:15120-15205`: 5s → `PING`; 10s with `PONG` → declare a bug and resync; 5s with
no server traffic for 10s → connection broken). **None of this is rebuilt.**

**Synthetic click replay is an established pattern in this codebase.** The road
auto-run at `:23820` already calls `pointerDown` from `step()` with world
coordinates:

```cpp
mForceGroundClick = true;
isAutoClick = true;
pointerDown( nextStep.x * CELL_D, nextStep.y * CELL_D );
isAutoClick = false;
pointerUp( nextStep.x * CELL_D, nextStep.y * CELL_D );
mForceGroundClick = false;
```

`hetuwClickMove` (`:25646`) does the same and additionally saves and restores
`lastMouseX`/`lastMouseY` around the call. `mForceGroundClick` already suppresses
the minitech and HetuwMod mouse handlers at the top of `pointerDown`
(`:25736`, `:25740`); `isAutoClick` exists specifically to stop Phex re-consuming
a synthetic click.

**Click coordinates are absolute world units.** `clickDestX = lrintf( inX / CELL_D )`
(`:24796`) applies no camera offset, so a snapshotted click still targets the
same tile after the view has moved. This is what makes replay viable.

**`modClick` is computed before the discard point.** `:25766-25770` derives it
from `mEKeyDown && mEKeyEnabled` or `isLastMouseButtonRight() && !mForceGroundClick`,
above the early return at `:25791`. It is therefore available to snapshot — but
it is derived from *live* input state, so a replay must be fed the stored value
rather than recomputing it, or a queued right-click replays as a left-click.

## Decisions

1. **Queue clicks, not messages.** A queue entry is a snapshot of a click. Replay
   re-runs `pointerDown`, which re-derives the action, the target, the slot index
   and the adjacency flags against the world as it is at replay time.
2. **Capture at `:25791`**, the line that currently discards the click.
3. **All clicks are captured, but a click on an empty cell clears the queue
   first**, then queues the move. This preserves "click away to abandon" and
   makes movement responsive during the pending window.
4. **The predicate is retained** and evaluated immediately before replay.
5. **One replay per acknowledgment**, which falls out of the code rather than
   being chosen: `pointerDown` early-returns while `playerActionPending`, so a
   replay can only land once the previous action resolves.
6. **Player-targeted actions are still never queued.** `BABY ` and `UBABY `.

## Architecture

`YummyLife::ActionQueue` in `yummyLife.{h,cpp}`. Two touch points in
`LivingLifePage.cpp`: capture at `:25791`, replay from `step()`.

### Entry

```cpp
struct Entry {
    double time;        // enqueue time, for the staleness cap
    float  clickX;      // absolute world units, as passed to pointerDown
    float  clickY;
    char   modClick;    // snapshotted; must not be recomputed at replay
    int    actorID;     // object held when the click was made
    int    targetX;     // derived cell, for the predicate only
    int    targetY;
};
```

No protocol message is stored. Revision 1's `message` field and the
build-the-string-at-capture path are gone.

### Capture

At `:25791`, replacing the bare `return`:

- If the queue is disabled, return as today.
- Read the target cell from `mMap` using the same world-to-map arithmetic used
  elsewhere in the file (`mapX = worldX - mMapOffsetX + mMapD / 2`).
- If that cell is empty, call `ActionQueue::clear()` first — the player is
  walking away from whatever they had queued.
- Enqueue the snapshot, then return.

**Player-targeted exclusion needs a different mechanism than revision 1 used.**
There is no protocol string to `strncmp` against here — none has been built yet —
and `pointerDown`'s own hit detection (`p.hitPlayer`, `hitSlotIndex`, …) happens
*below* the capture point, so it is not available either.

It is therefore applied by scanning for a player at the clicked cell: iterate
`gameObjects`, skipping any with `outOfRange` or `hide` set (the same filter
`hetuwmod.cpp:3147` and `:5975` already use), and compare each one's rounded
`currentPos` against the clicked cell. If a player occupies it, do not queue.

This exclusion is still wanted under click-replay even though the original
rationale has weakened. Revision 1 excluded `BABY `/`UBABY ` because faster
juggling annoys real players and can desync; replay fires at most one action per
acknowledgment, so it is no faster than ordinary clicking. The reason it remains
is different and stronger: **players move, and the predicate cannot see them.**
The predicate is checked against `mMap`, which holds objects, not people — so a
queued click on a person has no validity check at all, and would replay against
whatever occupies that cell when its turn comes. Worse, one such path
(`KILL`) sends to the server directly, outside the pending gate.

### Which cell a click is about

The cell a click *rounds to* is not the cell `pointerDown` *acts on*.
`checkForPointerHit` starts from the same `lrintf( inX / CELL_D )`, then remaps
onto the base tile of whatever tall sprite the click actually landed in —
searching several cells around the raw cell, people included — and `pointerDown`
takes its `clickDest` from that remapped cell. Sprites are drawn upward from
their base, so a click on a tree canopy, a wall, or an adult's head rounds to an
**empty** cell one or two above the real target.

The queue cannot call `checkForPointerHit` to resolve this: that function
rewrites `mCurMouseOverCell`/`mLastClickCell` and pushes onto the hover-fade
trail, so a second call per click would corrupt mouse-over rendering. The queue
therefore **widens instead of resolving**, asymmetrically, because the two false
positives cost different things:

- **Players** — generous band (x ±1, y −3..+2, matching `checkForPointerHit`'s
  own reach). A false positive only means the click is not queued, which is the
  pre-queue behaviour anyway.
- **Objects** — the cell and the two below it. A false positive here means a
  genuine bare-ground click stops clearing the queue, so this one stays tight.

Because the move/action split is a *guess* made from a widened test, no entry may
reach replay having passed no check at all: the held-item check runs for **every**
entry, moves included. It needs no cell to be correct.

### Replay

From `step()`, when `! playerActionPending && nextActionMessageToSend == NULL`:

1. Expire entries older than the configured age.
2. Discard entries from the head whose predicate fails.
3. Replay the head entry, following the established pattern:

```cpp
    float savedX = lastMouseX;
    float savedY = lastMouseY;
    mReplayingQueuedClick = true;
    mReplayModClick = e.modClick;
    pointerDown( e.clickX, e.clickY );
    pointerUp( e.clickX, e.clickY );
    mReplayingQueuedClick = false;
    lastMouseX = savedX;
    lastMouseY = savedY;
```

4. Pop the entry only after the replay returns.

`mReplayingQueuedClick` joins `mForceGroundClick` in the guards at `:25736` and
`:25740` so the minitech and HetuwMod handlers do not re-consume a click they
already declined, and is checked at `:25766` so `modClick` comes from the
snapshot. Unlike `mForceGroundClick` it must **not** force a ground click — the
whole point is to replay an action against an object.

The replay must also not re-enter the capture path: `pointerDown` reaching
`:25791` while `mReplayingQueuedClick` is set should return without enqueueing.
In practice `playerActionPending` is false at replay time so the branch is not
reached, but the guard makes that independent of timing.

### Predicate

Evaluated immediately before replay, against the map as it is at that moment.
An action entry is discarded if any of:

1. The currently-held object ID no longer equals the entry's `actorID` — the
   player swapped tools, so the click means something different now.
2. The target cell is empty (`targetID <= 0`).
3. A player now occupies the target cell (`hetuwPlayerAtCell`) — `mMap` holds
   objects, not people, so without this an entry could resolve onto a person.

Move entries skip the predicate entirely; their target cell is empty by
definition.

**The predicate does not test whether a transition exists**, and an earlier draft
of this document was wrong to require it. `getTrans(heldID, targetID)` non-null
looks like the natural "is this action still valid" test, but `pointerDown`
reaches `send = true` down several paths *defined by the absence* of a
transition: container access at `LivingLifePage.cpp:27130` has
`getTrans( 0, destID ) == NULL` as an entry condition, plain pickup is handled
server-side, and `+useOnContained` slot use targets the contained item while the
predicate would test the container. Requiring a transition therefore silently
discarded picking things up and taking from containers — two of the most
repeat-clicked actions in the game.

The predicate's actual job is narrower: **stop a queued action from silently
replaying as a walk** when its target has vanished. Condition 2 is exactly that,
and it does not duplicate `pointerDown`'s action-selection rules, which would
drift out of sync with them.

Accepted cost: if a *different* object appears on the target cell within the
staleness window, the queued click acts on it. Bounded by the fact that the
player deliberately clicked that cell seconds earlier.

The predicate must also never be identity matching against the originally-clicked
object, nor require the transition to still produce an originally-expected
result. Multi-stage work changes the target every hit (tree → trunk → stump), so
any test anchored to a specific object identity discards every repeat.

## Cancellation

- **Click an empty cell** — clears the queue at capture time (decision 3).
- **`key_clear_action_queue`, default `,`** — clears in place. `,` rather than a
  letter because every letter a–z is already bound; this is why the kin tree uses
  `.` and Phex uses `#`.
- **Per-life reset** — `ActionQueue::clear()` from `HetuwMod::initOnBirth()`,
  alongside the existing `ChatLog::newLife()` and `Pings::newLife()`.
- **Auto-generated clicks must not clear the queue.** The road auto-run
  (`:23820`), `hetuwClickMove` (`:25646`) and the continuous-movement auto-clicks
  set `mForceGroundClick`/`isAutoClick` and produce empty-cell clicks. Without a
  guard these would wipe a queue the player never asked to abandon, so the
  empty-cell clear must skip when either flag is set.

## Display

A pip row near the player, shown only at 2+ queued entries, using
`drawRect(doublePair inCenter, double inHorizontalRadius, double inVerticalRadius)`
(`minorGems/game/drawUtils.h:16` — **radii, not width and height**). Scales with
`HetuwMod::getQolTextScale()`. Carried over unchanged from revision 1.

## Config

| Key | Default | Meaning |
|---|---|---|
| `enable_action_queue` | `1` | master switch |
| `action_queue_max_items` | `8` | count cap; `<= 0` means unlimited |
| `action_queue_max_age` | `3` | seconds since oldest entry; `<= 0` effectively disables the queue |

Plus `key_clear_action_queue` (default `,`) beside the other `key_*` settings.
The two sentinel meanings are opposite for the same value and must be stated in
the generated config comments — the generated file is the only documentation a
player sees.

## What revision 2 fixes from revision 1's review

| Revision 1 finding | Status |
|---|---|
| Enqueue branch unreachable (Critical) | resolved — capture moves to the actual discard point |
| Stale `playerActionTargetNotAdjacent` could send an action from out of range | resolved — `pointerDown` sets it per click |
| Predicate read a pre-action map, so it approximated identity matching | resolved — replay is post-acknowledgment |
| Container slot index baked into the message and never revalidated | resolved — `pointerDown` re-derives `hitSlotIndex` |
| Keyboard injectors could clobber a staged-but-unsent entry | reduced — an entry becomes a real click with the same exposure as any click |
| Auto-generated clicks wiped the queue | addressed by the auto-click guard above |

## Retained from the abandoned branch

`LivingLifePage::hetuwStageAction` (commit `7a167582`) is clean, reviewed, and
independently useful. The replay path does not need it, but nothing is gained by
reverting it.

## Out of scope

- Keyboard-initiated actions.
- Auto-repeat, macro recording, or any action the player did not click.
- Pathfinding to remote targets.
- Queueing while dead, in vog mode, or before the first server messages arrive —
  `pointerDown` returns above the capture point in all three cases.

## Risks

**Replaying a 1,400-line function.** `pointerDown` has many side effects. The
mitigation is that the codebase already does this from `step()` in two places, and
the guards that make it safe (`mForceGroundClick`, `isAutoClick`) already exist.
The new flag follows the same shape. The risk is real but bounded and precedented.

**Re-entrancy.** Replay calls `pointerDown` from `step()`. Nothing in the replay
path may itself trigger a replay. The `mReplayingQueuedClick` guard at the capture
point covers this.

**A queued click means something different on arrival.** Even with the predicate,
the world can change between the check and the server applying the action. This is
unavoidable and already true of single clicks; the queue widens the window.

**Compounding with `reduce_delay`.** A full queue plus a high delay reduction sits
closer to the disconnect boundary than either alone. The queue does not bypass
pacing, so this is compounding, not a correctness issue.

## Verification

No test harness exists in this repo. Each task gates on a compile check plus
in-game observation. Build with output redirected and `$?` checked — the shell is
zsh, where a `${PIPESTATUS[0]}` guard expands to empty and always passes. Reinstall
via `build-mac.sh` and confirm `shasum` matches on both copies.

In game, in this order — **item 1 is the gate revision 1 failed**:

1. **The queue fills at all.** Three rapid chops on a tree: all three land, and a
   2-pip row is visible. Revision 1 passed every other test trivially because
   the queue was always empty. (`Skipping click, action pending` still prints on
   every captured click — the `printf` is unconditional — so it is not a signal
   either way. Pips are the signal.)
   **1a. Click high, then low.** Three rapid chops aimed at the **top of the
   canopy**, then three at the **base of the trunk**. Both must produce the same
   pip count. Unequal counts mean the click-cell widening is too tight.
2. Queue chops, then let the target vanish — surplus entries are discarded, not
   replayed as a walk onto the empty tile.
3. Queue chops, then swap held item — remaining entries are discarded.
4. Queue chops, then click distant empty ground — queue clears, you walk.
5. Queue chops, then click a distant *tree* — queue is kept and the new click is
   added.
6. Queue chops, then press `,` — queue clears without moving.
7. Click a baby repeatedly — nothing queues, behaviour as before. **Then repeat
   against a standing adult, clicking the head/hat.** A baby's sprite is short
   enough that the raw cell and the resolved cell coincide, so the baby case
   passes regardless; the adult's head is the one that tests the exclusion.
8. **Container slot:** two rapid slot-uses on a `+useOnContained` container
   (knife on bread on a table) — the second acts on the item aimed at, not on
   whatever shifted into that index.
9. **Auto-road-run:** queue chops, then start a road run — the queue survives.
10. **Long-distance USE:** perform a ranged use, then immediately queue two chops
    — they are not fired from out of range.
11. **Container inserts:** queue two "put item in basket" clicks. With the
    transition test removed from the predicate these should now queue and replay
    **normally** — the earlier prediction that they would be discarded described
    a draft predicate that no longer exists. Confirm which actually happens.
12. `enable_action_queue=0` — behaviour identical to before the branch.
13. `action_queue_max_age=0` — confirm it disables the queue rather than removing
    the age limit, and that the config comment says so.
14. **Hold-to-walk across the ack window.** Press and hold to start a long walk,
    click an action target mid-walk so it queues, and keep holding. Walking is
    uninterrupted, the queued entry replays as an action rather than a walk, and
    hold-to-walk still responds after release and re-press. This is the only
    coverage of the `mouseDown`/`mouseDownFrames` save-and-restore, which is the
    most delicate code in the feature.
15. **Die with a full queue.** Queue 3+ actions, then die immediately. Nothing
    replays on the death screen, and the queue is empty at the start of the next
    life.
