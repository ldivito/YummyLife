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
         transitions contentSettings overlays dataVersionNumber.txt; do
    ln -sfn "OneLifeData7/$d" "$d"
done

# client-side assets from the repo (copy, not symlink: the game writes
# into settings/)
cp -R "$REPO_DIR/gameSource/graphics" "$GAME_DIR/"
cp -R "$REPO_DIR/gameSource/languages" "$GAME_DIR/"
cp "$REPO_DIR/gameSource/language.txt" "$GAME_DIR/"
cp -R "$REPO_DIR/gameSource/otherSounds" "$GAME_DIR/"
cp "$REPO_DIR/gameSource/reverbImpulseResponse.aiff" \
   "$REPO_DIR/gameSource/eqImpulseResponse.aiff" \
   "$REPO_DIR/gameSource/us_english_60.txt" \
   "$REPO_DIR/gameSource/wordList.txt" "$GAME_DIR/"
if [ ! -d "$GAME_DIR/settings" ]; then
    cp -R "$REPO_DIR/gameSource/settings" "$GAME_DIR/"
fi

# remove first: overwriting a running Mach-O in place corrupts the
# running instance; unlink+copy is safe
rm -f "$GAME_DIR/YummyLife_mac"
cp "$REPO_DIR/build/YummyLife_mac" "$GAME_DIR/"

echo "Game folder ready: $GAME_DIR"
echo "Run:  cd $GAME_DIR && ./YummyLife_mac"
