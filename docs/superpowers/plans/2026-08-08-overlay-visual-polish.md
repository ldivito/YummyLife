# Overlay Visual Polish (Vanilla Paper Style) Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** Restyle every YummyLife overlay to the base game's hand-drawn paper-and-pencil UI (existing sprites + pencil/handwriting fonts) and fix scattered/overlapping positions.

**Architecture:** One new `YummyLife::Paper` subsystem owns the paper sprites and draws cards/sheets/strips with an automatic procedural fallback. Each overlay is then retrofitted: hover info onto cursor-offset paper cards, HUD readouts docked onto/next to the vanilla panel, pings onto a hint-sheet strip sliding from the top edge, kin tree and chat log onto large note-paper sheets.

**Tech Stack:** C++ (OHOL client), minorGems `drawSprite`/`drawRect`/`setDrawColor`, game fonts `pencilFont`/`handwritingFont`, sprites `notePaper.tga` (512×256) and `hintSheet1.tga` (1024×128) already shipped with the game.

**Spec:** `docs/superpowers/specs/2026-08-08-overlay-visual-polish-design.md`

## Global Constraints

- Branch: `overlay-polish` (based on `action-queue-cellfix`). Zero new art assets. No setting is renamed or removed.
- Build: `cd build && make -j8 > "$TMPDIR/build.log" 2>&1; echo $?` — the echoed exit code is the ONLY pass signal (zsh: `${PIPESTATUS[0]}` silently passes; never pipe make to grep). On failure read `$TMPDIR/build.log`.
- There is no unit-test framework; each task's cycle is: edit → compile clean → commit. Visual verification is batched in Task 9 (user playtests).
- Overlay drawing works in world units where one tile = `CELL_D` = 128; screen-edge positions are `lastScreenViewCenter ± viewWidth/2` (unscaled) with margins `* HetuwMod::guiScale` (see existing overlays). Sizes written as if pixels render invisibly small.
- `drawRect(center, halfW, halfH)` takes HALF-extents. `drawSprite(handle, center, zoom)` scales uniformly. Always `setDrawColor(1,1,1,1)` before `drawSprite` (color multiplies the texture; so do font tints).
- clangd diagnostics in this repo are noise (no include paths) — only `make` output counts.
- git writes need the Bash sandbox disabled ("Operation not permitted" otherwise).
- First build after a branch switch is a full ~127-object rebuild (mtime gotcha) — expected, not a problem.
- Line-number references are to the state at branch point `c1f399e9`; re-grep if drift.

## Ink palette (used by every task)

Muted tones that sit next to pencil art; semantic meaning preserved. Defined once in Task 1 as `YummyLife::Paper` constants:

| Name | RGB | Replaces |
|---|---|---|
| `INK` | 0.13, 0.11, 0.09 | white `1,1,1` body text |
| `INK_FADED` | 0.42, 0.38, 0.33 | gray `0.7,0.7,0.7` |
| `INK_RED` | 0.55, 0.14, 0.12 | neon red `1,0.3,0.2` / `1,0.2,0.2` |
| `INK_GREEN` | 0.20, 0.42, 0.16 | neon green `0.2,1,0.2` / `0.3,1,0.3` |
| `INK_BLUE` | 0.20, 0.33, 0.55 | `0.3,0.6,1` / `0.4,0.7,1` |
| `INK_ORANGE` | 0.72, 0.42, 0.10 | `1,0.6,0.2` / `1,0.9,0.3` |
| `INK_PURPLE` | 0.48, 0.18, 0.50 | craving magenta `1,0.3,1` |

Rule of thumb applied throughout: text ON paper uses ink colors; the ping flash and in-world effects keep their brighter colors (they are light, not ink).

---

### Task 1: `YummyLife::Paper` kit + pencil font helpers

**Files:**
- Modify: `gameSource/yummyLife.h` (add `class Paper` inside `class YummyLife`, near `class Pings` ~line 208)
- Modify: `gameSource/yummyLife.cpp` (implementation + static definitions, near the Pings section ~line 356)
- Modify: `gameSource/LivingLifePage.h:601-603` (add pencil variants beside the handwriting helpers)
- Modify: `gameSource/LivingLifePage.cpp:~130` (implementations beside `hetuwDrawScaledHandwritingFont`)

**Interfaces:**
- Consumes: `loadSprite(const char*, char)` / `drawSprite` / `drawRect` / `setDrawColor` (already used in yummyLife.cpp gallery code ~line 807); `pencilFont` (already `extern Font*` in LivingLifePage.cpp:96); `Font::hetuwGet/SetScaleFactor`.
- Produces (later tasks rely on these exact names):
  - `static void YummyLife::Paper::drawCard(doublePair center, float contentW, float contentH)`
  - `static void YummyLife::Paper::drawSheet(doublePair center, float contentW, float contentH)`
  - `static doublePair YummyLife::Paper::drawTopStrip(float slide, float contentW)` — returns the text anchor
  - `static const float Paper::INK[3]` … `INK_PURPLE[3]` (as tabled above)
  - `void LivingLifePage::hetuwDrawScaledPencilFont(const char* str, doublePair drawPos, double customScale, TextAlignment align = alignLeft)`
  - `double LivingLifePage::hetuwMeasureScaledPencilFont(const char* str, double customScale)`
  - `double LivingLifePage::hetuwGetScaledPencilFontHeight(double customScale)`

- [ ] **Step 1: Pencil font helpers in LivingLifePage**

Mirror the three handwriting helpers (LivingLifePage.cpp ~line 130, header 601-603) exactly, substituting `pencilFont`:

```cpp
void LivingLifePage::hetuwDrawScaledPencilFont(const char* str, doublePair drawPos, double customScale, TextAlignment align ) {
	double scale = pencilFont->hetuwGetScaleFactor();
	pencilFont->hetuwSetScaleFactor(scale * customScale);
	pencilFont->drawString( str, drawPos, align );
	pencilFont->hetuwSetScaleFactor(scale);
}

double LivingLifePage::hetuwMeasureScaledPencilFont(const char* str, double customScale) {
	double scale = pencilFont->hetuwGetScaleFactor();
	pencilFont->hetuwSetScaleFactor(scale * customScale);
	double r = pencilFont->measureString( str );
	pencilFont->hetuwSetScaleFactor(scale);
	return r;
}
```

For `hetuwGetScaledPencilFontHeight`, copy the body of `hetuwGetScaledHandwritingFontHeight` (find it near the others) with `pencilFont`. Header declarations go directly under line 603, same signature shape.

- [ ] **Step 2: Declare `Paper` in yummyLife.h**

Inside `class YummyLife` (public section, next to `class Pings`):

```cpp
        // Vanilla paper-style UI kit: draws overlay backgrounds using the
        // game's own notePaper/hintSheet art, with a procedural parchment
        // fallback when a sprite can't stretch to the content gracefully.
        class Paper {
            static SpriteHandle notePaperSprite;   // 512x256
            static SpriteHandle hintSheetSprite;   // 1024x128
            static bool triedLoad;

            static void init();  // lazy; safe to call every frame
            static void parchmentRect(doublePair center, float halfW, float halfH);

            public:
                static const float INK[3];
                static const float INK_FADED[3];
                static const float INK_RED[3];
                static const float INK_GREEN[3];
                static const float INK_BLUE[3];
                static const float INK_ORANGE[3];
                static const float INK_PURPLE[3];

                // paper card centred on pos, sized to hold contentW x contentH
                // world units of text; draw it BEFORE the text
                static void drawCard(doublePair center, float contentW, float contentH);
                // large-panel variant (kin tree, chat log): bigger zoom clamp
                static void drawSheet(doublePair center, float contentW, float contentH);
                // hint-sheet strip sliding down from the top screen edge;
                // slide 0 = hidden above edge, 1 = fully slid in.
                // Returns the centre position to draw the strip's text at.
                static doublePair drawTopStrip(float slide, float contentW);
                static void cleanUp();
        };
```

`SpriteHandle` is already visible in yummyLife.h scope (gallery code uses it; if not, it comes via `minorGems/game/gameGraphics.h` which yummyLife.cpp includes — put only pointers in the header the same way the gallery sprite does; check how `galleryImageSprite` is declared and match it).

- [ ] **Step 3: Implement in yummyLife.cpp**

New section after the Pings section:

```cpp
// ---------------------------------------------------------------------------
// YummyLife::Paper — vanilla paper-style overlay backgrounds
// ---------------------------------------------------------------------------

SpriteHandle YummyLife::Paper::notePaperSprite = NULL;
SpriteHandle YummyLife::Paper::hintSheetSprite = NULL;
bool YummyLife::Paper::triedLoad = false;

const float YummyLife::Paper::INK[3]        = { 0.13, 0.11, 0.09 };
const float YummyLife::Paper::INK_FADED[3]  = { 0.42, 0.38, 0.33 };
const float YummyLife::Paper::INK_RED[3]    = { 0.55, 0.14, 0.12 };
const float YummyLife::Paper::INK_GREEN[3]  = { 0.20, 0.42, 0.16 };
const float YummyLife::Paper::INK_BLUE[3]   = { 0.20, 0.33, 0.55 };
const float YummyLife::Paper::INK_ORANGE[3] = { 0.72, 0.42, 0.10 };
const float YummyLife::Paper::INK_PURPLE[3] = { 0.48, 0.18, 0.50 };

void YummyLife::Paper::init() {
    if (triedLoad) return;
    triedLoad = true;
    notePaperSprite = loadSprite( "notePaper.tga", false );
    hintSheetSprite = loadSprite( "hintSheet1.tga", false );
}

void YummyLife::Paper::cleanUp() {
    if (notePaperSprite != NULL) { freeSprite(notePaperSprite); notePaperSprite = NULL; }
    if (hintSheetSprite != NULL) { freeSprite(hintSheetSprite); hintSheetSprite = NULL; }
    triedLoad = false;
}

// parchment-tinted rect with a thin ink border: the C-fallback
void YummyLife::Paper::parchmentRect(doublePair center, float halfW, float halfH) {
    setDrawColor( 0.93, 0.89, 0.78, 0.96 );
    drawRect( center, halfW, halfH );
    setDrawColor( 0.36, 0.30, 0.24, 1 );
    float t = 2;
    doublePair p = center;
    p.y = center.y + halfH; drawRect( p, halfW, t );
    p.y = center.y - halfH; drawRect( p, halfW, t );
    p = center;
    p.x = center.x + halfW; drawRect( p, t, halfH );
    p.x = center.x - halfW; drawRect( p, t, halfH );
}

void YummyLife::Paper::drawCard(doublePair center, float contentW, float contentH) {
    init();
    // torn edges make the outer ~90x60 of notePaper unusable for text
    float zoom = (contentW + 90) / 512.0f;
    float zoomH = (contentH + 60) / 256.0f;
    if (zoomH > zoom) zoom = zoomH;
    if (zoom < 0.15f) zoom = 0.15f;
    if (notePaperSprite != NULL && zoom <= 2.0f) {
        setDrawColor( 1, 1, 1, 1 );
        drawSprite( notePaperSprite, center, zoom );
    } else {
        parchmentRect( center, contentW/2 + 14, contentH/2 + 10 );
    }
}

void YummyLife::Paper::drawSheet(doublePair center, float contentW, float contentH) {
    init();
    float zoom = (contentW + 90) / 512.0f;
    float zoomH = (contentH + 60) / 256.0f;
    if (zoomH > zoom) zoom = zoomH;
    if (notePaperSprite != NULL && zoom <= 4.0f) {
        setDrawColor( 1, 1, 1, 1 );
        drawSprite( notePaperSprite, center, zoom );
    } else {
        parchmentRect( center, contentW/2 + 20, contentH/2 + 14 );
    }
}

doublePair YummyLife::Paper::drawTopStrip(float slide, float contentW) {
    init();
    float zoom = (contentW + 160) / 1024.0f;
    if (zoom < 0.45f) zoom = 0.45f;
    float stripH = 128 * zoom;
    // vanilla-style: the sheet hangs from the top edge, sliding down until
    // ~70% of it is visible
    float visible = stripH * 0.7f * slide;
    doublePair pos = lastScreenViewCenter;
    pos.y += HetuwMod::viewHeight/2 + stripH/2 - visible;
    if (hintSheetSprite != NULL) {
        setDrawColor( 1, 1, 1, 1 );
        drawSprite( hintSheetSprite, pos, zoom );
    } else {
        doublePair fpos = pos;
        parchmentRect( fpos, contentW/2 + 40, stripH/2 );
    }
    doublePair textPos = pos;
    textPos.y -= stripH/2 - visible * 0.55f; // centre of the visible part
    textPos.y += stripH/2 - visible;         // == topEdge - visible*0.45
    return textPos;
}
```

Note the last two lines simplify to `textPos.y = topEdge - visible*0.45` — write it that way if clearer:

```cpp
    doublePair textPos = pos;
    textPos.x = lastScreenViewCenter.x;
    textPos.y = lastScreenViewCenter.y + HetuwMod::viewHeight/2 - visible * 0.45f;
    return textPos;
```

Use this second form. Wire `Paper::cleanUp()` right next to the existing `Pings::cleanUpSounds()` call site (grep `cleanUpSounds` for it).

- [ ] **Step 4: Build**

Run: `cd build && make -j8 > "$TMPDIR/build.log" 2>&1; echo $?`
Expected: `0`. Unused-function warnings for Paper are fine at this stage.

- [ ] **Step 5: Commit**

```bash
git add gameSource/yummyLife.h gameSource/yummyLife.cpp gameSource/LivingLifePage.h gameSource/LivingLifePage.cpp
git commit -m "Add YummyLife::Paper vanilla-style UI kit and pencil font helpers"
```

---

### Task 2: Hover info on paper cards (container peek + uses-remaining)

**Files:**
- Modify: `gameSource/hetuwmod.cpp` — `drawContainerPeek()` (~5841) and `drawUsesRemaining()` (~5888)

**Interfaces:**
- Consumes: `Paper::drawCard`, `Paper::INK*`, `hetuwDrawScaledPencilFont`, `hetuwMeasureScaledPencilFont`, `hetuwGetScaledPencilFontHeight` (Task 1). hetuwmod.cpp already includes `yummyLife.h` (it calls `YummyLife::ChatLog::add`) — verify with grep, add the include if missing. Refer to the kit as `YummyLife::Paper::…`.
- Produces: a reusable positioning rule other tooltips can copy (documented in code comment).

- [ ] **Step 1: Rewrite `drawContainerPeek` body — two passes (measure, then draw)**

Keep everything up to and including the `counts` building loop, then replace the drawing half:

```cpp
	// collect lines first so the card can be sized before drawing
	float ts = guiScale * getQolTextScale();
	std::vector<std::string> lines;
	std::vector<const float*> lineColors;
	char line[96];
	const unsigned maxLines = 10;
	for (unsigned k=0; k<counts.size() && k<maxLines; k++) {
		ObjectRecord *o = getObject(counts[k].first);
		if (o == NULL || o->description == NULL) continue;
		char descr[64];
		objGetDescrWithoutHashtag(o->description, descr, sizeof(descr));
		char upper[64];
		strToUpper(descr, upper, sizeof(upper));
		snprintf(line, sizeof(line), "%d X %s", counts[k].second, upper);
		lines.push_back(line);
		lineColors.push_back(YummyLife::Paper::INK);
	}
	if (counts.size() > maxLines) {
		snprintf(line, sizeof(line), "+%d MORE", (int)(counts.size() - maxLines));
		lines.push_back(line);
		lineColors.push_back(YummyLife::Paper::INK_FADED);
	}
	if (lines.empty()) return;

	float lineH = livingLifePage->hetuwGetScaledPencilFontHeight(ts) * 1.15f;
	float maxW = 0;
	for (unsigned k=0; k<lines.size(); k++) {
		float w = livingLifePage->hetuwMeasureScaledPencilFont(lines[k].c_str(), ts);
		if (w > maxW) maxW = w;
	}
	float cardW = maxW, cardH = lines.size() * lineH;

	// up-right of the cursor so the hovered tile stays visible; flip to
	// up-left near the right screen edge (copy this rule for new tooltips)
	doublePair cardCenter;
	cardCenter.x = mouseX + 30*guiScale + cardW/2;
	float rightLimit = lastScreenViewCenter.x + viewWidth/2 - 20*guiScale;
	if (cardCenter.x + cardW/2 + 45 > rightLimit)
		cardCenter.x = mouseX - 30*guiScale - cardW/2;
	cardCenter.y = mouseY + 40*guiScale + cardH/2;

	YummyLife::Paper::drawCard(cardCenter, cardW, cardH);
	doublePair drawPos;
	drawPos.x = cardCenter.x - cardW/2;
	drawPos.y = cardCenter.y + cardH/2 - lineH/2;
	for (unsigned k=0; k<lines.size(); k++) {
		const float *c = lineColors[k];
		setDrawColor( c[0], c[1], c[2], 1 );
		livingLifePage->hetuwDrawScaledPencilFont(lines[k].c_str(), drawPos, ts);
		drawPos.y -= lineH;
	}
```

Delete the old `customFont` scale save/restore and the `drawLeftTextWithBckgr` calls in this function (the pencil helpers manage their own scale). Note `ts` here is `guiScale * getQolTextScale()` — the old code applied guiScale via the font scale factor; keep that product.

- [ ] **Step 2: Rewrite `drawUsesRemaining` tail the same way**

After `snprintf(sBuf, ... "%d/%d USES" ...)`, replace the drawing:

```cpp
	float ts = guiScale * getQolTextScale();
	float w = livingLifePage->hetuwMeasureScaledPencilFont(sBuf, ts);
	float h = livingLifePage->hetuwGetScaledPencilFontHeight(ts);

	doublePair cardCenter;
	cardCenter.x = mouseX + 30*guiScale + w/2;
	float rightLimit = lastScreenViewCenter.x + viewWidth/2 - 20*guiScale;
	if (cardCenter.x + w/2 + 45 > rightLimit)
		cardCenter.x = mouseX - 30*guiScale - w/2;
	cardCenter.y = mouseY + 40*guiScale + h/2;

	YummyLife::Paper::drawCard(cardCenter, w, h);
	float ratio = remaining / (float)total;
	const float *c;
	if (ratio > 0.5) c = YummyLife::Paper::INK_GREEN;
	else if (remaining > 1) c = YummyLife::Paper::INK_ORANGE;
	else c = YummyLife::Paper::INK_RED;
	setDrawColor( c[0], c[1], c[2], 1 );
	doublePair textPos = cardCenter;
	livingLifePage->hetuwDrawScaledPencilFont(sBuf, textPos, ts, alignCenter);
```

Both hover features now share one visual position rule, so they can never both be on screen at once fighting each other (container peek and uses-remaining trigger on different tile contents; if a tile ever triggers both, uses-remaining sits at the same spot — acceptable, the card drawn second wins; do NOT build a stacking system, YAGNI).

- [ ] **Step 3: Build** — same command, expect `0`.

- [ ] **Step 4: Commit**

```bash
git add gameSource/hetuwmod.cpp
git commit -m "Draw hover info (container peek, uses left) on vanilla paper cards"
```

---

### Task 3: Temperature readout inked onto the gui panel

**Files:**
- Modify: `gameSource/hetuwmod.cpp` — `drawTempReadout()` (~5819), the `tempReadoutRise`/`getBottomHudClearance` block (~5800-5816)

**Interfaces:**
- Consumes: `hetuwDrawScaledPencilFont` (Task 1), existing constants `hudPanelHeight`, `tempArrowAboveBottom`, `panelOffsetY`.
- Produces: `getBottomHudClearance()` keeps its exact signature (`float HetuwMod::getBottomHudClearance()`) — minitech.cpp calls it at lines 997/1026/1053 and must not change.

- [ ] **Step 1: Move the readout inside the panel**

The panel art is 60 units tall measured from the view bottom; the temp arrow sits at bottom+41 (`tempArrowAboveBottom`). Draw the readout inside the panel, just above the arrow row, in pencil with ink colors. Replace `drawTempReadout`:

```cpp
// YummyLife: numeric temperature + label, inked onto the vanilla gui panel
// just above the temp arrow (tune tempReadoutAboveBottom in playtest)
static const float tempReadoutAboveBottom = 54;

void HetuwMod::drawTempReadout() {
	float heat = ourLiveObject->heat;
	if (heat < 0) return;
	int pct = (int)(heat * 100 + 0.5f);
	const char *label;
	const float *c;
	if (heat < 0.15) { label = "FREEZING"; c = YummyLife::Paper::INK_BLUE; }
	else if (heat < 0.45) { label = "COLD"; c = YummyLife::Paper::INK_BLUE; }
	else if (heat <= 0.55) { label = "PERFECT"; c = YummyLife::Paper::INK_GREEN; }
	else if (heat <= 0.85) { label = "HOT"; c = YummyLife::Paper::INK_ORANGE; }
	else { label = "BURNING"; c = YummyLife::Paper::INK_RED; }

	char sBuf[32];
	snprintf(sBuf, sizeof(sBuf), "%d%% %s", pct, label);
	doublePair drawPos = lastScreenViewCenter;
	drawPos.x += 546;
	drawPos.y -= 360 + panelOffsetY - tempReadoutAboveBottom;
	setDrawColor( c[0], c[1], c[2], 1 );
	livingLifePage->hetuwDrawScaledPencilFont( sBuf, drawPos, guiScale * getQolTextScale(), alignCenter );
}
```

(FREEZING and COLD share `INK_BLUE` — the old two-blues distinction doesn't survive desaturation; the number carries the difference.)

- [ ] **Step 2: Collapse the clearance special-case**

With the readout inside the panel it no longer eats vertical space, so `getBottomHudClearance` reduces to the panel itself. Replace its body (keep the function — minitech depends on it — and keep the explanatory comment above it, updated):

```cpp
// YummyLife: everything we dock to the bottom strip now lives INSIDE the
// vanilla 60-unit panel art, so the strip minitech anchors to starts right
// above the panel. If a future feature docks ABOVE the panel, its height
// must be added here (this function is the bottom-strip clearance registry).
float HetuwMod::getBottomHudClearance() {
	return hudPanelHeight;
}
```

Delete the now-unused `tempReadoutRise` constant. Keep `hudPanelHeight` and `tempArrowAboveBottom` (the comment block still explains the geometry; `tempArrowAboveBottom` may go if nothing else references it — grep first).

- [ ] **Step 3: Build** — expect `0`. Then **Commit**:

```bash
git add gameSource/hetuwmod.cpp
git commit -m "Ink the temperature readout onto the gui panel in pencil"
```

---

### Task 4: Food assistant in ink, docked above the hunger boxes

**Files:**
- Modify: `gameSource/hetuwmod.cpp` — `drawFoodAssistant()` (~5736)

**Interfaces:**
- Consumes: `hetuwDrawScaledPencilFont`/`hetuwMeasureScaledPencilFont` (Task 1), `Paper::INK*`. Position anchor is unchanged (already docked at the hunger boxes); only the fonts/colors change, plus a small backing card for readability over terrain.

- [ ] **Step 1: Restyle the line**

The line sits above the hunger boxes over open world, so dark ink needs paper behind it. Measure the three segments first, draw one card, then the segments. Replace the body after the `yummy`/`craved` computation:

```cpp
	float ts = guiScale * getQolTextScale();
	char seg1[16], seg2[32], seg3[24];
	snprintf(seg1, sizeof(seg1), "+%d", fill);
	seg2[0] = '\0';
	if (wasted > 0) snprintf(seg2, sizeof(seg2), " (%d WASTED)", wasted);
	if (craved) snprintf(seg3, sizeof(seg3), " CRAVED +%d", currentCravingBonus);
	else if (yummy) snprintf(seg3, sizeof(seg3), " YUM");
	else snprintf(seg3, sizeof(seg3), " MEH");

	float w1 = livingLifePage->hetuwMeasureScaledPencilFont(seg1, ts);
	float w2 = seg2[0] ? livingLifePage->hetuwMeasureScaledPencilFont(seg2, ts) : 0;
	float w3 = livingLifePage->hetuwMeasureScaledPencilFont(seg3, ts);
	float lineH = livingLifePage->hetuwGetScaledPencilFontHeight(ts);

	doublePair drawPos = lastScreenViewCenter;
	drawPos.x -= 590;
	drawPos.y -= 334 + panelOffsetY;
	drawPos.y += 46;

	doublePair cardCenter = drawPos;
	cardCenter.x += (w1 + w2 + w3) / 2;
	YummyLife::Paper::drawCard(cardCenter, w1 + w2 + w3, lineH);

	const float *c1 = fill > 0 ? YummyLife::Paper::INK_GREEN : YummyLife::Paper::INK_RED;
	setDrawColor( c1[0], c1[1], c1[2], 1 );
	livingLifePage->hetuwDrawScaledPencilFont(seg1, drawPos, ts);
	drawPos.x += w1;
	if (seg2[0]) {
		setDrawColor( YummyLife::Paper::INK_RED[0], YummyLife::Paper::INK_RED[1], YummyLife::Paper::INK_RED[2], 1 );
		livingLifePage->hetuwDrawScaledPencilFont(seg2, drawPos, ts);
		drawPos.x += w2;
	}
	const float *c3;
	if (craved) c3 = YummyLife::Paper::INK_PURPLE;
	else if (yummy) c3 = YummyLife::Paper::INK_GREEN;
	else c3 = YummyLife::Paper::INK_FADED;
	setDrawColor( c3[0], c3[1], c3[2], 1 );
	livingLifePage->hetuwDrawScaledPencilFont(seg3, drawPos, ts);
```

(The old per-segment `12*guiScale*ts` gaps are replaced by leading spaces inside the segments — simpler and measured for free.)

- [ ] **Step 2: Build** — expect `0`. **Commit:**

```bash
git add gameSource/hetuwmod.cpp
git commit -m "Restyle the food assistant as an ink line on a paper card"
```

---

### Task 5: Small in-world tags — curse badges, baby feed timers, AFK banner

**Files:**
- Modify: `gameSource/hetuwmod.cpp` — curse badge block (~3213, inside the name-drawing code) and `drawBabyFeedTimers()` (~6008)
- Modify: `gameSource/yummyLife.cpp` — AFK banner block in `livingLifeDraw()` (~133)

**Interfaces:**
- Consumes: `Paper::drawCard`, `Paper::INK*`, handwriting helpers (these are in-world "written" tags → handwriting font, per the spec's printed-vs-written rule).

- [ ] **Step 1: Curse badge → tiny paper tag**

In the block at ~3213, replace the black `drawRect` + neon red with:

```cpp
	if (bShowCurseBadges && iDrawNames > 0 && player->curseLevel > 0) {
		float ts = getQolTextScale();
		char cBuf[16];
		snprintf(cBuf, sizeof(cBuf), "X%d", player->curseLevel);
		doublePair cPos = playerNamePos;
		cPos.y += 26;
		float cWidth = livingLifePage->hetuwMeasureScaledHandwritingFont( cBuf, ts );
		YummyLife::Paper::drawCard( cPos, cWidth + 8*ts, 26*ts );
		setDrawColor( YummyLife::Paper::INK_RED[0], YummyLife::Paper::INK_RED[1], YummyLife::Paper::INK_RED[2], 1 );
		livingLifePage->hetuwDrawScaledHandwritingFont( cBuf, cPos, ts, alignCenter );
	}
```

- [ ] **Step 2: Baby feed timer → same tag treatment**

In `drawBabyFeedTimers`, replace the `setDrawColor(0,0,0,0.7); drawRect(...)` + neon colors:

```cpp
		float w = livingLifePage->hetuwMeasureScaledHandwritingFont( sBuf, ts );
		YummyLife::Paper::drawCard( pos, w + 8*ts, 26*ts );
		const float *c;
		if (secs < 20) c = YummyLife::Paper::INK_GREEN;
		else if (secs < 40) c = YummyLife::Paper::INK_ORANGE;
		else c = YummyLife::Paper::INK_RED;
		setDrawColor( c[0], c[1], c[2], 1 );
		livingLifePage->hetuwDrawScaledHandwritingFont( sBuf, pos, ts, alignCenter );
```

- [ ] **Step 3: AFK banner → pencil on a card**

In `YummyLife::livingLifeDraw()` the AFK block draws big customFont text (read the full block first — it continues past line 140 building `afkDurationStr`). Keep the string building; replace only the font/draw calls: measure with `HetuwMod::livingLifePage->hetuwMeasureScaledPencilFont(str, HetuwMod::guiScale * 1.4)`, draw a `Paper::drawCard` behind, draw with `hetuwDrawScaledPencilFont` in `Paper::INK_FADED`, and delete the customFont scale juggling. Keep the existing position.

- [ ] **Step 4: Build** — expect `0`. **Commit:**

```bash
git add gameSource/hetuwmod.cpp gameSource/yummyLife.cpp
git commit -m "Put curse badges, baby timers and AFK banner on paper tags"
```

---

### Task 6: Ping labels slide in on a hint-sheet strip

**Files:**
- Modify: `gameSource/yummyLife.h` — `class Pings` (~208): add `static float milestoneColor[3];`
- Modify: `gameSource/yummyLife.cpp` — `labelPing` (~489), `Pings::draw` (~542), `Pings::newLife` (~530), static defs (~369)

**Interfaces:**
- Consumes: `Paper::drawTopStrip(slide, contentW)` → text anchor (Task 1), pencil helpers.
- Produces: no interface change — `labelPing(msg, curseSound, r, g, b)` signature stays; callers (`agePing`, `familyAlert`, and any in hetuwmod.cpp — grep `labelPing`) are untouched.

- [ ] **Step 1: Store the ping color**

Add `float YummyLife::Pings::milestoneColor[3] = {0.13, 0.11, 0.09};` to the static defs, `static float milestoneColor[3];` to the header, and in `labelPing` before `playChime`:

```cpp
    // ink-ized: the strip text is written, so darken toward ink
    milestoneColor[0] = r * 0.55f;
    milestoneColor[1] = g * 0.55f;
    milestoneColor[2] = b * 0.55f;
```

Reset in `newLife()` is unnecessary (message expiry handles it) — do not add one.

- [ ] **Step 2: Replace the label block in `Pings::draw`**

The flash block stays byte-identical (flash is light, not ink). Replace the `milestoneMsgTime` block:

```cpp
    // ping label on a hint-sheet strip sliding from the top edge, vanilla
    // crafting-hint style: 0.35s in, hold, 0.35s out, 4s total
    if (milestoneMsgTime > 0) {
        double t = game_getCurrentTime() - milestoneMsgTime;
        if (t > 4.0) {
            milestoneMsgTime = 0;
        } else {
            float slide = 1;
            if (t < 0.35) slide = t / 0.35;
            else if (t > 3.65) slide = (4.0 - t) / 0.35;
            float ts = HetuwMod::guiScale * 1.2f * HetuwMod::getQolTextScale();
            float textW = HetuwMod::livingLifePage->hetuwMeasureScaledPencilFont(milestoneMsg, ts);
            doublePair textPos = Paper::drawTopStrip(slide, textW);
            setDrawColor( milestoneColor[0], milestoneColor[1], milestoneColor[2], slide );
            HetuwMod::livingLifePage->hetuwDrawScaledPencilFont(milestoneMsg, textPos, ts, alignCenter);
        }
    }
```

`HetuwMod::livingLifePage` must be publicly reachable from yummyLife.cpp — grep `livingLifePage` in hetuwmod.h; it is a static member. If it's in a private section, add an accessor to the PUBLIC section of hetuwmod.h (remember the repo gotcha: the section near `drawHungerWarning` is private; put anything new near `drawLeftTextWithBckgr`/`getQolTextScale`).

- [ ] **Step 3: Build** — expect `0`. **Commit:**

```bash
git add gameSource/yummyLife.h gameSource/yummyLife.cpp gameSource/hetuwmod.h
git commit -m "Slide ping labels in on a vanilla hint-sheet strip"
```

---

### Task 7: Kin tree on a note-paper sheet

**Files:**
- Modify: `gameSource/hetuwmod.cpp` — `drawKinTree()` (~6038)

**Interfaces:**
- Consumes: `Paper::drawSheet`, pencil helpers, `Paper::INK*`. Existing traversal logic (roots/stack/depth) is kept verbatim — only measurement + drawing changes.

- [ ] **Step 1: Restructure to measure-then-draw**

Convert the walk to build `std::vector<std::string> lines`, `std::vector<int> depths`, and `std::vector<const float*> colors` first (same traversal, same `maxLines` 28, same name/age formatting), mapping colors: header `INK` (not yellow — headers are printed titles), `(YOU)` line `INK_GREEN`, others via `getRelationNameColor` darkened `*0.55f` into a local `float dark[3]` copied per line (store a `std::vector<std::array<float,3>>` or three parallel float vectors — simplest: `std::vector<float>` triplets). Then:

```cpp
	float ts = guiScale * getQolTextScale();
	float lineH = livingLifePage->hetuwGetScaledPencilFontHeight(ts) * 1.15f;
	float maxW = 0;
	for (unsigned k=0; k<lines.size(); k++) {
		float w = depths[k] * 24 * ts + livingLifePage->hetuwMeasureScaledPencilFont(lines[k].c_str(), ts);
		if (w > maxW) maxW = w;
	}
	float sheetH = lines.size() * lineH;

	doublePair basePos = lastScreenViewCenter;
	basePos.x -= viewWidth/2 - 40*guiScale;
	basePos.y += viewHeight/2 - 160*guiScale;

	doublePair sheetCenter = basePos;
	sheetCenter.x += maxW/2;
	sheetCenter.y -= sheetH/2 - lineH/2;
	YummyLife::Paper::drawSheet(sheetCenter, maxW, sheetH);

	doublePair linePos = basePos;
	for (unsigned k=0; k<lines.size(); k++) {
		setDrawColor( colors[k*3], colors[k*3+1], colors[k*3+2], 1 );
		doublePair p = linePos;
		p.x += depths[k] * 24 * ts;
		livingLifePage->hetuwDrawScaledPencilFont(lines[k].c_str(), p, ts);
		linePos.y -= lineH;
	}
```

The "FAMILY TREE" header becomes `lines[0]` with depth 0. Note the old code multiplied indent by `guiScale * ts` where ts already included nothing; the new `ts` includes guiScale, so indent is `depth * 24 * ts` — same net value. Remove the customFont scale save/restore.

- [ ] **Step 2: Build** — expect `0`. **Commit:**

```bash
git add gameSource/hetuwmod.cpp
git commit -m "Draw the kin tree on a note-paper sheet in pencil"
```

---

### Task 8: Chat log on a note-paper sheet (isolated — keep this commit clean)

Upstream ships its own chat log; ours is the extended scrollable variant. This task touches ONLY `ChatLog::draw` so the restyle stays a single clean commit that can be dropped or redone if upstream's version diverges.

**Files:**
- Modify: `gameSource/yummyLife.cpp` — `ChatLog::draw()` (~295)

**Interfaces:**
- Consumes: `Paper::drawSheet`, pencil + handwriting helpers, `Paper::INK*`. Entry building, scrolling, clamping, `chatLogMaxLines` all stay untouched.

- [ ] **Step 1: Restyle `ChatLog::draw`**

Same measure-then-draw restructure as Task 7. Build the visible lines (header + entries `start..end`, or the two empty-state lines) into vectors of (text, color, font) where font is an enum `{PENCIL, HANDWRITING}`:

- header + `! …` EVENT lines + `(NOTHING SAID YET)` → PENCIL; header color `INK`, events darkened `e.color * 0.55f`, empty-state `INK_FADED`
- speech lines (`NAME: text`) → HANDWRITING (speech is written by hand); MENTION lines `INK_ORANGE`, own lines (`YOU`) `INK_BLUE`, others `INK`

Measure each with the matching measure helper (`hetuwMeasureScaledPencilFont` / `hetuwMeasureScaledHandwritingFont`, `ts = HetuwMod::guiScale * HetuwMod::getQolTextScale()`), lineH from the pencil height `* 1.15f`, then `Paper::drawSheet` behind the block at the existing anchor (`x -= viewWidth/2 - 40*guiScale`, `y += viewHeight/2 - 300*guiScale`, sheet centered on the measured bbox exactly as in Task 7), then draw each line with its font helper and color. Remove the customFont scale save/restore.

- [ ] **Step 2: Build** — expect `0`. **Commit:**

```bash
git add gameSource/yummyLife.cpp
git commit -m "Draw the chat log on a note-paper sheet"
```

---

### Task 9: Full build, install, and playtest checklist

**Files:** none (verification only). Requires the user.

- [ ] **Step 1: Rebuild and install**

Run `./build-mac.sh` (writes to `~/ohol-yummylife`; needs sandbox disabled). Verify the installed binary actually changed: `shasum build/OneLife ~/ohol-yummylife/OneLife*` (stale-binary gotcha — hashes must match each other and differ from the pre-build hash).

- [ ] **Step 2: Playtest checklist (user drives; screenshot each)**

1. Hover a container → paper card up-right of cursor, pencil list; near the right screen edge → card flips left.
2. Hover a multi-use object → uses card, green/orange/red ink by remaining.
3. Temperature readout sits INSIDE the bottom panel next to the temp meter, not floating; open minitech → no overlap with the panel strip. Tune `tempReadoutAboveBottom` (Task 3) if it collides with the meter art.
4. Hold food → ink line on a small card above the hunger boxes; trigger YUM, MEH, WASTED, and a craving.
5. Trigger a ping (age milestone is easiest: be born, wait to age 3) → hint-sheet strip slides down from the top, holds ~3s, slides out; flash unchanged.
6. Curse badge on a cursed player and a baby's feed timer → tiny paper tags, handwriting.
7. `/AFK` → banner on a card in faded ink.
8. `.` key → kin tree on a note-paper sheet. `I` key → chat log on a sheet; speech in handwriting, events in pencil; scroll still works; mention highlight is orange ink.
9. General: nothing unreadable at `qol_text_scale` 0.5 and 1.0 (`fine-tune sizes if the paper cards balloon at 1.0`).

- [ ] **Step 3: Fix rounds**

Positional/size tuning discovered in playtest is applied as small follow-up commits on `overlay-polish` (`git commit -m "Tune <overlay> after playtest"`). Anything behavioral (wrong data, crashes) gets the systematic-debugging skill, not a quick patch.

---

## Self-review notes (already applied)

- Spec coverage: HUD readouts (T3, T4, baby timers T5), hover info (T2), panels (T7, T8), alerts/badges (T5, T6), Paper kit + palette (T1), clearance (T3), chat-log isolation (T8 header), testing (T9). The spec's "clearance registry" lands as the documented single function in T3 — the registry generalization collapsed once the temp readout moved inside the panel, which satisfies the registry's purpose (no bottom-strip collisions); the function comment records the contract for future dockers.
- Type consistency: all draw helpers take `(const char*, doublePair, double, TextAlignment)`; Paper methods match between header (Task 1 Step 2) and impl (Step 3); `ts` always means the final font scale multiplier including guiScale except in T5's world-space tags (which follow the existing badge code's convention of bare `getQolTextScale()`).
- No placeholders: every step carries real code or an exact mirror instruction with source location.
