# Design: Food Pip Assistant + Attention Pings

Date: 2026-07-23
Status: approved features from QoL brainstorm (user picked #7 and #9); design assumptions noted inline.

## Feature 1: Food Pip Assistant

Community request: YumLife issue #45. When the player holds an edible object, show
how many hunger pips it would restore and how many would overflow (be wasted).

### Behavior

- Active only while `ourLiveObject->holdingID > 0` and the held object's
  `foodValue > 0`.
- Displays a single line of handwriting-font text above the hunger bar
  (bottom-center of screen), e.g.:
  - `+6 PIPS  YUM` (fills 6, extends yum streak)
  - `+4 PIPS (3 WASTED)  MEH` (only 4 of 7 fit; not yummy)
- Pips restored = `min(foodValue, foodCapacity - foodStore)`;
  wasted = `foodValue - (foodCapacity - foodStore)` when positive.
- `YUM`/`MEH` tag from `HetuwMod::isYummy(holdingID)` (green/gray). If the food
  matches `currentCravingFoodID`, show `CRAVED +N` using the craving bonus from
  the CR message (currently discarded by the mod; we capture it).
- Known limitation (documented in config comment): the server does not send a
  forward-looking food-scale factor, so the prediction uses the authored
  `foodValue`. Server-side generational scaling, if active, is not reflected;
  the number is exact in the common case.

### Implementation

- `hetuwmod.h/.cpp`: `static bool bDrawFoodAssistant` (default true), config key
  `show_food_assistant`, `drawFoodAssistant()` called from `livingLifeDraw()`.
- `onCravingReport(int foodID)` gains a `bonus` parameter; call site in
  `LivingLifePage.cpp` CR parsing passes the already-parsed `bonus`.

## Feature 2: Attention Pings

New feature (no upstream issue). Sound + brief screen flash when something needs
the player's attention. Three events:

1. **Name mention** — another player's speech contains the local player's first
   name as a whole word (speech and names are both all-caps server-side).
   5-second cooldown to avoid spam. Yellow flash + tutorial chime.
2. **Baby born to you** — the server announces your newborn via the `*baby` map
   metadata in your own speech line; hook the existing
   `HetuwMod::addPersonHomeLocation` seam (before its config early-return so the
   ping works even with `add_baby_coords_to_list=0`). Pink flash + tutorial chime.
3. **You were cursed** — in `HetuwMod::onCurseUpdate`, when the local player's
   `curseLevel` increases. Red flash + curse chime. Tracks previous level per
   life; reset on rebirth.

### Implementation

- New `YummyLife::Pings` namespace in `yummyLife.h/.cpp`:
  - `onPlayerSays(LiveObject *speaker)` (called from PS handler after
    `currentSpeech` is set, mirroring the Phex hook), `onBabyBorn()`,
    `onCursed()`, `draw()` (flash overlay, called from
    `YummyLife::livingLifeDraw`, which runs after HetuwMod's draw), `newLife()`
    reset.
  - Flash: full-screen `drawRect` at `hetuwGetLastScreenViewCenter()`, alpha
    starts ~0.35 and decays over ~0.7 s (pattern: `drawHungerWarning`).
  - Sound: `loadSoundSprite("otherSounds", ...)` + `playSoundSprite(handle,
    0.25 * getSoundEffectsLoudness())` (pattern: `YummyLife::takingScreenshot`).
- Config keys (registered with the other YummyLife settings):
  `enable_attention_pings` (master, default on), `ping_on_name_mention`,
  `ping_on_baby_born`, `ping_on_cursed` (all default on), `ping_flash_screen`
  (default on; sound-only when off).

## Batch 2 (same day): hybrid names + six more QoL features

- **Hybrid name display** — `init_show_names=hybrid` (4th mode, N key cycles):
  first name for family (relationName != NULL), full name for others.
- **Age milestone alerts** (`ping_on_age_milestone`) — Pings extension; chime +
  blue flash + 4 s on-screen label at ages 3 (carry), 14/40 (female fertility),
  55 (elder). Edge-triggered on age crossing, silent on first reading of a life.
- **Craving auto-search** (`craving_auto_search`) — on CR message, auto-adds the
  craved food's description to the object-search list (removing the previous
  auto entry); cleared on rebirth. Entry behaves like a manual search (click to
  dismiss).
- **Temperature readout** (`show_temperature_readout`) — `NN% LABEL`
  (FREEZING/COLD/PERFECT/HOT/BURNING, colored) centered one line above the
  vanilla temp meter.
- **Chat scrollback** (`key_show_chatlog`, default `I`) — last 16 of up to 60
  speech lines, fed from the PS handler (self lines stripped of `*map`
  metadata), first-name prefixes, cleared on rebirth. Extended 2026-07-25 to
  carry ping history: speech that mentions us is highlighted in place, and
  non-speech pings become age-stamped `!` event lines coloured to match their
  flash. See `2026-07-25-ping-history-chat-log-design.md`. Further extended
  2026-07-25: the panel is mouse-wheel scrollable through full history with a
  `CHAT LOG [N-M of T]` header, and every speech line and ping (including
  mentions) is written in full to `yumlog.txt` before the 48-char display
  clamp, gated by `log_chat` (default on) on top of the `hetuw_log` master
  switch.
- **Container peek** (`show_container_peek`) — hovering a tile whose container
  has contents lists aggregated counts next to the cursor (top-level +
  sub-contained, via new `LivingLifePage::hetuwGetContained`); capped at 10
  lines + "+N MORE".
- **Kin tree** (`key_show_kintree`, default `.`) — indented tree of living
  genetic family linked by `lineage[0]` (direct mother); roots are members
  whose mother is not living/known; names colored with the existing relation
  colors; capped at 28 lines.

## Batch 3 (same day): five more

- **Uses-remaining display** (`show_uses_remaining`) — hovering a multi-use
  object shows "N/M USES" near the cursor, colored by remaining ratio. Reads
  `thisUseDummyIndex + 1` on use-dummies / `numUses` on full objects.
- **Family survival warning** (`ping_on_family_dying`) — every ~2 s counts
  living fertile women (age 14–40) sharing our `lineageEveID`; on a drop to 1
  or 0 fires an urgent labelPing ("YOU ARE THE LAST FERTILE WOMAN" / "<NAME> IS
  YOUR LAST FERTILE WOMAN" / "NO FERTILE WOMEN LEFT"). Silent for solo Eves and
  on the first reading of a life.
- **Last words** — death messages append the victim's final `currentSpeech`
  (capped 64 chars) to the hover description.
- **Curse badges** (`show_curse_badges`) — persistent red `XN` badge above
  cursed players' name tags whenever names are shown.
- **AFK auto-reply** (`afk_auto_reply`) — while `/AFK` is active, a name
  mention triggers an automatic "IM AFK, BACK SOON" say, rate-limited to one
  per 30 s, sent through the mod's chat-delay buffer.

## Batch 4: text scale + baby feed timers

- **`qol_text_scale`** (default 7 = 70%) — scales the text of all overlays
  added in these batches (family tree, chat log, container peek, uses tag,
  food assistant, temp readout, curse badges, alert labels at 1.4×). Clamped
  0.3–2.0 at read time via `getQolTextScale()`.
- **Baby feed timers** (`show_baby_feed_timers`) — the server hides other
  players' hunger, but feeding is observable: `justAte` in PUs, nursing while
  held by a fertile (14–40) woman, and birth = full. A colored `NNs`
  seconds-since-fed tag is drawn under every nearby baby (<5) not currently
  carried: green <20 s, yellow 20–40 s, red beyond. Per-baby map cleared on
  rebirth and when the child turns 5.

## Batch 5: chat log completion + action queue

- **Chat scrollback and file logging** — the chat log is unbounded and
  scrollable, and speech and pings are written to `yumlog.txt` under `log_chat`.
- **Player action queue** (`enable_action_queue`, `action_queue_max_items`,
  `action_queue_max_age`, `key_clear_action_queue` = `,`) — clicks that the
  client would discard while an action awaits server ack are snapshotted and
  replayed through `pointerDown` once it lands, so rapid same-tool repeats
  (chopping, hoeing) stop being thrown away. It never sends to the server, so
  pacing and the timeout ladder are unchanged. A pip row under the player shows
  queue depth once 2+ are held. Full design in
  `2026-07-25-action-queue-design.md`.

## Testing

No unit-test harness exists for client HUD code; verification is a clean
incremental build of `YummyLife_mac` plus code-review of the message-parsing
edge cases (NULL names, Eve with no name, speech containing map metadata).
