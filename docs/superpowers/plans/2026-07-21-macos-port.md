# YummyLife macOS Port Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** Build YummyLife natively for Apple Silicon macOS and assemble a runnable game folder at `~/ohol-yummylife/`.

**Architecture:** Add an `APPLE` branch to the existing CMake build that compiles the same POSIX sources as the Linux build with `-D__mac__ -DBSD` (activating upstream's existing Mac code paths), linked against Homebrew sdl12-compat, `OpenGL.framework`, and Homebrew OpenSSL. A separate script fabricates the game folder from `jasonrohrer/OneLifeData7` (latest release tag) plus client assets from `gameSource/`.

**Tech Stack:** CMake ≥3.13, AppleClang, sdl12-compat (SDL 1.2 API over SDL2/SDL3), OpenSSL 3 (Homebrew), OpenGL.framework.

## Global Constraints

- Keep `-O0` in `CLIENT_COMPILE_OPTIONS` (upstream comment: higher optimization causes OHOL crashes). Do not change compile options for other platforms.
- Do NOT define `LINUX` on macOS — `gameSDL.cpp`/`diffBundleClient.cpp` use `#ifdef LINUX` / `#elif defined(__mac__)` chains; defining both would take wrong branches.
- The working directory is NOT a git repository (extracted snapshot). All "commit" steps are skipped. Do not `git init` without asking the user.
- Homebrew prefix is `/opt/homebrew` (Apple Silicon). openssl@3 is keg-only at `/opt/homebrew/opt/openssl@3`.
- macOS include layout facts already verified: `glInclude.h` uses `<OpenGL/gl.h>` under `__mac__`; `gameSDL.cpp` under `__mac__` includes `<SDL.h>`/`<SDL_main.h>` directly (NOT `<SDL/SDL.h>`), so `.../include/SDL` must be on the include path.

---

### Task 1: Install build prerequisites

**Files:** none (system packages)

**Interfaces:**
- Produces: working `cmake` on PATH; sdl12-compat at `/opt/homebrew/opt/sdl12-compat` (lib `libSDL-1.2.0.dylib`, headers in `include/SDL/`).

- [ ] **Step 1: Install packages**

Run: `brew install cmake sdl12-compat`
Expected: both install (sdl12-compat pulls `sdl2-compat` as dependency). Already-installed `openssl@3` is untouched.

- [ ] **Step 2: Verify layout**

Run: `cmake --version && ls /opt/homebrew/opt/sdl12-compat/lib /opt/homebrew/opt/sdl12-compat/include/SDL | head -20`
Expected: cmake ≥3.13; `libSDL-1.2.0.dylib` in lib; `SDL.h`, `SDL_main.h` in include/SDL.

---

### Task 2: Add APPLE branch to CMakeLists.txt and build

**Files:**
- Modify: `CMakeLists.txt:176-215` (the `if(WIN32)`/`else()` platform section only)

**Interfaces:**
- Consumes: sdl12-compat + openssl paths from Task 1.
- Produces: `build/YummyLife_mac` — native arm64 executable. Task 3 copies it by this exact name.

- [ ] **Step 1: Verify current build fails on macOS (baseline)**

Run: `mkdir -p build && cd build && cmake .. 2>&1 | tail -5`
Expected: FAIL or misconfigure — the `else()` branch defines `-DLINUX` and looks for SDL/GLU the Linux way. (If configure happens to pass, the later compile would still take Linux `#ifdef` branches; proceed regardless.)

- [ ] **Step 2: Restructure the platform section**

Replace the `else()` branch structure in `CMakeLists.txt` so it reads `if(WIN32) ... elseif(APPLE) ... else() ... endif()`. The WIN32 and Linux branches keep their existing contents verbatim. New APPLE branch:

```cmake
elseif(APPLE)
    add_definitions(-D__mac__ -DBSD -DGL_SILENCE_DEPRECATION -DCPPHTTPLIB_OPENSSL_SUPPORT)

    add_executable(YummyLife_mac ${CLIENT_SOURCE_FILES} ${MINORGEMS_SOURCE_FILES})
    target_compile_options(YummyLife_mac PRIVATE ${CLIENT_COMPILE_OPTIONS})

    # SDL 1.2 API via Homebrew sdl12-compat. gameSDL.cpp includes <SDL.h>
    # directly under __mac__, so the SDL subdirectory itself goes on the
    # include path too.
    set(SDL12_PREFIX "/opt/homebrew/opt/sdl12-compat")
    find_library(SDL12_LIBRARY NAMES SDL-1.2.0 SDL PATHS "${SDL12_PREFIX}/lib" REQUIRED)
    target_include_directories(YummyLife_mac PRIVATE
        "${SDL12_PREFIX}/include" "${SDL12_PREFIX}/include/SDL")
    target_link_libraries(YummyLife_mac ${SDL12_LIBRARY})

    set(OPENSSL_ROOT_DIR "/opt/homebrew/opt/openssl@3")
    find_package(OpenSSL REQUIRED)
    target_link_libraries(YummyLife_mac OpenSSL::SSL OpenSSL::Crypto)

    target_link_libraries(YummyLife_mac "-framework OpenGL" "-framework Cocoa")
```

Note: `MINORGEMS_PLATFORM_SOURCE_FILES` selection higher in the file (`if(WIN32)/else()`) is already correct for macOS — the else() POSIX list is exactly what Jason's `Makefile.MacOSX` used (`PLATFORM_PATH = linux`, unix time/directory). Leave it alone.

- [ ] **Step 3: Configure and build**

Run: `cd build && cmake .. && make -j8 2>&1 | tail -20`
Expected: PASS → `YummyLife_mac` produced. Warnings are fine; errors are not.

Known-likely failures and their fixes (apply only the one that matches, re-run make):
- `duplicate symbol _main` or `undefined _SDL_main`: sdl12-compat's `SDL_main.h` macro interaction — add `minorGems/game/platforms/SDL/mac/SDLMain.m` to the APPLE `add_executable` sources (Cocoa already linked).
- `'SDL/SDL.h' file not found` from some other minorGems file: that file lacks the `__mac__` include switch — the `${SDL12_PREFIX}/include` entry (which contains the `SDL/` dir) already covers it; if the error persists, the file is including `<SDL/SDL.h>` while headers are at `include/SDL/SDL.h` — this IS covered; investigate the actual path in the error before changing anything.
- OpenSSL deprecation errors (not warnings): add `-Wno-deprecated-declarations` to APPLE branch only via `target_compile_options`.

- [ ] **Step 4: Verify architecture and linkage**

Run: `file build/YummyLife_mac && otool -L build/YummyLife_mac | head -10`
Expected: `Mach-O 64-bit executable arm64`; links show `libSDL-1.2.0.dylib`, `libssl.3.dylib`, `libcrypto.3.dylib`, `OpenGL.framework`.

---

### Task 3: Game folder assembly script

**Files:**
- Create: `build-mac.sh` (repo root, `chmod +x`)

**Interfaces:**
- Consumes: `build/YummyLife_mac` from Task 2.
- Produces: runnable game folder `~/ohol-yummylife/` containing the binary, OneLifeData7 symlinks, and client assets.

- [ ] **Step 1: Write the script**

```bash
#!/bin/bash
# Assemble a runnable YummyLife game folder for macOS.
# Idempotent: re-run to update data to the latest release tag and
# refresh the binary.
set -euo pipefail

REPO_DIR="$(cd "$(dirname "$0")" && pwd)"
GAME_DIR="${1:-$HOME/ohol-yummylife}"
DATA_DIR="$GAME_DIR/OneLifeData7"

mkdir -p "$GAME_DIR"

if [ ! -d "$DATA_DIR/.git" ]; then
    git clone https://github.com/jasonrohrer/OneLifeData7.git "$DATA_DIR"
fi

cd "$DATA_DIR"
git fetch --tags
git checkout .
latestTag=$(git for-each-ref --sort=-creatordate \
    --format '%(refname:short)' --count=1 refs/tags/OneLife_v*)
git checkout -q "$latestTag"
echo "OneLifeData7 at $latestTag"
rm -f ./*/cache.fcz

cd "$GAME_DIR"
for d in animations categories ground music objects sounds sprites \
         transitions dataVersionNumber.txt; do
    ln -sfn "OneLifeData7/$d" "$d"
done

# client-side assets from the repo (copy, not symlink: the game writes
# into settings/)
cp -R "$REPO_DIR/gameSource/graphics" "$GAME_DIR/"
cp -R "$REPO_DIR/gameSource/languages" "$GAME_DIR/"
cp "$REPO_DIR/gameSource/language.txt" "$GAME_DIR/"
if [ ! -d "$GAME_DIR/settings" ]; then
    cp -R "$REPO_DIR/gameSource/settings" "$GAME_DIR/"
fi

cp "$REPO_DIR/build/YummyLife_mac" "$GAME_DIR/"

echo "Game folder ready: $GAME_DIR"
echo "Run:  cd $GAME_DIR && ./YummyLife_mac"
```

Note the settings/ guard: settings are copied only on first run so re-running never clobbers the user's login or tweaked settings. `ln -sfn` makes symlinking idempotent.

- [ ] **Step 2: Run it**

Run: `./build-mac.sh`
Expected: clone (~1–2 GB, takes a while), `OneLifeData7 at OneLife_vNNN`, `Game folder ready: /Users/ldivito/ohol-yummylife`.

- [ ] **Step 3: Verify folder**

Run: `ls -l ~/ohol-yummylife | head -25 && readlink ~/ohol-yummylife/objects && ls ~/ohol-yummylife/objects | head -3`
Expected: symlinks resolve into `OneLifeData7/`, `graphics/ languages/ settings/` present, `YummyLife_mac` executable present.

---

### Task 4: First launch and login

**Files:** none (runtime verification; `~/ohol-yummylife/settings/*.ini` get written by the game)

**Interfaces:**
- Consumes: game folder from Task 3.
- Produces: verified running game; documented login steps for the user.

- [ ] **Step 1: Smoke-launch the game**

Run: `cd ~/ohol-yummylife && ./YummyLife_mac 2>&1 | head -40` (let it open a window; quit after title screen appears)
Expected: window opens, loading pages run (first run builds `.fcz` caches from the data — takes minutes), title/login screen appears. Failure modes:
- Instant abort with "Cannot find game data" → a symlink/asset from Task 3 is missing; recheck Task 3 Step 3.
- Crash during sprite/sound load → delete `*.fcz` (`find ~/ohol-yummylife -name '*.fcz' -delete`) and retry.
- Black window / no keyboard input → sdl12-compat issue; try `SDL12COMPAT_OPENGL_SCALING=0 ./YummyLife_mac` and windowed mode via `settings/fullscreen.ini` = 0.

- [ ] **Step 2: User step — retrieve account credentials (cannot be done by the agent)**

Document for the user: since you own OHOL on Steam, open the game's Steam page link to the account portal — from a browser: `https://onehouronelife.com/ticketServer/server.php` flow is for direct buyers; Steam buyers use the **steamGate** page: log in through Steam at `http://onehouronelife.com/steamGate/server.php?action=show_account` (linked as "get your account key" from the OHOL site/FAQ). It returns your **email + account key**. Enter these on the YummyLife login screen once; they're saved to `settings/email.ini` / `settings/accountKey.ini`.

- [ ] **Step 3: Verify success criteria**

User (or agent, once credentials are entered) confirms: login accepted, connects to an official server, character spawns, `H` opens the YummyLife help overlay.
