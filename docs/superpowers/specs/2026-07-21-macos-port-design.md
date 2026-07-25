# YummyLife native macOS build — design

Date: 2026-07-21
Status: approved

## Goal

Make the YummyLife OHOL mod build and run natively on the user's Mac
(Apple Silicon, macOS 26). Personal build only — no distributable .app,
no code signing.

## Background

- Steam OHOL is Windows-only; official Mac builds died at Catalina.
- Upstream code still fully supports macOS: `#ifdef __mac__` branches in
  `minorGems/game/platforms/SDL/gameSDL.cpp`, `Makefile.MacOSX`
  (which reuses the *Linux* platform sources + `-DBSD -D__mac__`), and
  `minorGems/game/platforms/SDL/mac/SDLMain.m`.
- The skps2010/OneLife fork proves the approach on modern Apple Silicon:
  `brew install sdl12-compat`, build natively, assemble a game folder by
  cloning `jasonrohrer/OneLifeData7` at the latest `OneLife_v*` tag and
  symlinking the data dirs next to the binary.
- Steam owners get platform-independent credentials (email + account key)
  via the official steamGate webpage; the key works with any client build.

## Design

### 1. Build system — `CMakeLists.txt`

Split platform handling into `WIN32` / `APPLE` / else-Linux. APPLE branch:

- Same source lists as Linux (POSIX minorGems files: `linux/` + `unix/`).
- Defines: `-D__mac__ -DBSD -DGL_SILENCE_DEPRECATION`
  (not `-DLINUX`).
- Links: sdl12-compat's SDL 1.2 library (Homebrew, found via
  `find_package(SDL)` / `sdl-config` under `/opt/homebrew`),
  `OpenGL.framework`, Homebrew `openssl@3`
  (keg-only → set `OPENSSL_ROOT_DIR=/opt/homebrew/opt/openssl@3`).
- Target `YummyLife_mac`, native arm64, keep `-O0` (upstream says higher
  optimization causes crashes).
- Resolve at build time: whether `mac/SDLMain.m` + Cocoa framework are
  needed under sdl12-compat (add only if link fails on `SDL_main`/`main`).

### 2. Game folder assembly — `build-mac.sh`

Script that fabricates a fresh install at `~/ohol-yummylife/`:

- Shallow-clone `jasonrohrer/OneLifeData7` at latest `OneLife_v*` tag;
  symlink `animations categories ground music objects sounds sprites
  transitions dataVersionNumber.txt` into the game folder.
- Copy `gameSource/graphics`, `gameSource/languages`,
  `gameSource/settings`, `language.txt` from this repo, plus the built
  `YummyLife_mac` binary.
- Idempotent: re-run to update data tag and refresh binary.

### 3. Login (manual, documented)

User retrieves email + account key from their Steam purchase via the
official steamGate webpage, enters them once on the login screen.

### 4. Prerequisites

`brew install cmake sdl12-compat` (openssl@3 already installed).

## Success criteria

- Native arm64 binary builds cleanly.
- Game launches, shows title/login screen.
- Connects to an official server with the user's key.
- YummyLife features work (H help overlay).

## Risks

- sdl12-compat quirks (fullscreen, keyboard mapping) — known workarounds
  exist; skps2010 ships on the same stack.
- OpenSSL 3 API mismatches in `cpp-httplib` usage — fixable locally.
- `.fcz` caches: delete if data-load crashes occur.
