#!/bin/sh
# Copyright 2026 Fusion3DS Project
# Licensed under GPLv3 or any later version
# Refer to the LICENSE.txt file included.

# make.sh <launcher_themes folder> [work folder]: makes the pictures, the tile and the ten theme.json files.
# Two threads, about 25 minutes of processor time in strips; strips that exist in the work folder are kept, so it can be stopped and started again.
set -e
here=$(cd "$(dirname "$0")" && pwd); out=$1; work=${2:-/tmp/fusion-colours}
mkdir -p "$out/colours" "$work"
clang++ -O3 -march=native -ffast-math -std=c++17 "$here/scenes.cpp" -o "$work/scenes" -lpthread
for kind in details home; do for pass in 1 2; do for i in 0 1 2 3 4 5 6 7; do
    [ $kind = home ] && n=32 || n=64      # samples per pixel and pass
    f=$work/$kind-$pass-$i.raw
    [ -f "$f" ] || { "$work/scenes" $kind 2560 $n "$f.part" $((i * 180)) $((i * 180 + 180)) "$pass" && mv "$f.part" "$f"; }
done; done; done
python3 "$here/finish.py" home "$work" 2560 "$out/colours/home.jpg"
python3 "$here/finish.py" details "$work" 2560 "$out/colours/details.jpg"
python3 "$here/tile.py" "$out/colours/tile.png"
python3 "$here/themes.py" "$out"
python3 "$here/check.py" "$out"
