# Overlay Visual Polish — Vanilla Paper Style

**Date:** 2026-08-08
**Status:** Approved
**Goal:** Restyle every YummyLife overlay to the base game's hand-drawn
paper-and-pencil UI language, and fix scattered/overlapping positions, so each
feature is presentable as an upstream PR.

## Motivation

The vanilla game has an implicit UI language: *information appears on paper*.
Crafting hints slide in on `hintSheet1-4.tga`, notes and maps render on
`notePaper.tga`, "printed" text uses `pencilFont`, faded text uses
`pencilErasedFont` (0.75 extra fade). Our overlays inherited the hetuw style
instead — flat 75%-black rectangles (`drawLeftTextWithBckgr`) with the geometric
`customFont` and neon RGB colors — which reads as "mod UI" next to the game's
art. All required assets already ship with the game; this work adds **zero new
art files**.

User-reported position problems: readouts feel scattered (not visually related
to the vanilla HUD) and overlays can overlap things (hover tooltips covering
the hovered tile, bottom-strip collisions with minitech).

## Scope

All four overlay groups:

1. **HUD readouts** — temperature readout, food assistant, baby feed timers
2. **Hover info** — container peek, uses-remaining
3. **Panels** — kin tree, scrollable chat log
4. **Alerts & badges** — ping labels, curse badges, AFK auto-reply indicator

Chosen approach: **full vanilla style via existing sprites (Approach A), with a
built-in procedural fallback (Approach C)** for any panel the fixed-size sprites
can't serve gracefully.

## Architecture

### Branch and files

Work happens on `overlay-polish` (off `action-queue-cellfix`, which already
contains `getBottomHudClearance()` and its minitech consumer — basing off
`master` would fork that code and guarantee a merge conflict). Changes stay inside mod files
(`yummyLife.cpp/h`, `hetuwmod.cpp/h`) and existing YummyLife call sites; no new
vanilla file is touched, keeping later PR carving clean.

### New subsystem: `YummyLife::Paper` (yummyLife.cpp)

Follows the convention that new subsystems are `YummyLife::X` classes.

- **Owns its sprites.** `Paper::init()` calls `loadSprite("notePaper.tga")` and
  `loadSprite("hintSheet1.tga")` directly rather than reaching into
  `LivingLifePage` private members. Duplicate texture cost is negligible;
  decoupling is worth it. Null handles → procedural fallback path.
- **`Paper::drawCard(pos, contentW, contentH)`** — small paper card sized to
  content: `notePaper.tga` (512×256) scaled to fit with a scale clamp. If the
  content aspect would stretch the sprite past the clamp, it silently falls
  back to a parchment-tinted procedural panel with a thin ink border. Same API
  either way; callers never know which path drew.
- **`Paper::drawSheet(...)`** — large-panel variant (kin tree, chat log):
  notePaper at/near full scale, vanilla-style edge bleed off-screen allowed.
- **Text helpers** wrapping `pencilFont` (static labels) and `handwritingFont`
  (dynamic values — vanilla's printed-vs-written distinction), both honoring
  `HetuwMod::getQolTextScale()`.
- **Ink palette** — named constants replacing neon RGB: ink-black, faded-gray,
  berry-red, leaf-green, sky-blue, ember-orange. Semantic color meanings are
  preserved (good/bad/warning), saturation lowered to sit next to pencil art.

### Bottom-strip clearance registry

`getBottomHudClearance()` generalizes into a small registry: each element
docked to the bottom HUD strip (temperature readout, food assistant line,
action-queue pips, minitech guide) reports the height it occupies; consumers
query the total. Removes per-feature special cases and prevents stacking
collisions.

## Per-overlay treatment

| Overlay | Graphics | Position |
|---|---|---|
| Temperature readout | pencilFont, ink palette | Inked **onto** the guiPanel strip beside the temp meter (was: floating above; drop its special clearance code) |
| Food assistant | one pencil line, ink colors, keeps `+N / (N WASTED) / YUM / MEH / CRAVED +N` semantics | Docked tight above the hunger boxes |
| Baby feed timers | handwriting font, ink palette | unchanged (in-world above babies) |
| Container peek | `Paper::drawCard`, pencil list | Offset up-right from cursor so the hovered tile stays visible; flips up-left near the right screen edge |
| Uses-remaining | small `Paper::drawCard` tag | same cursor-offset rule |
| Kin tree | `Paper::drawSheet`, pencilFont | unchanged anchor |
| Chat log | `Paper::drawSheet`; speech in handwritingFont (it *is* speech), system lines (births/curses/milestones) in pencilFont | unchanged anchor |
| Ping labels | mini hint-sheet strip that **slides in from the top edge**, mirroring vanilla's crafting-hint slide animation | top edge (was: static label) |
| Curse badges | handwriting font `XN`, berry-red ink | unchanged (above heads) |
| AFK auto-reply indicator | pencil font tag, ink palette | unchanged |

## Ordering and PR hygiene

The chat log restyle goes **last, in isolated commits**: upstream now ships its
own (improved) chat log, ours is the extended scrollable variant, and isolating
the restyle prevents entangling other PRs if upstream's version diverges
further.

## Error handling

- Missing/unloadable sprite files → `Paper` falls back to procedural parchment
  (no crash, no blank overlays).
- All existing feature toggles keep working; restyle changes no setting names.
- Per-life state resets stay in `initOnBirth()` (existing convention).

## Testing

- Build with `build-mac.sh`; verify install by `shasum` (known stale-binary
  gotcha; zsh `PIPESTATUS` gotcha — use `make -j8 > file 2>&1; echo $?`).
- In-game screenshot review per overlay; user playtests states that need live
  triggers (cursed player, craving, dying family, ping slide-in).
- Overlap checks: hover cards near screen edges, minitech open alongside
  bottom-strip readouts, action queue active while eating.
