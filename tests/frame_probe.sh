#!/usr/bin/env bash
# Run from the repository root with a built Linux probe and an OpenGL display.
set -eu
probe=$(realpath "${1:-build/frame_probe}")
work=$(mktemp -d)
trap 'rm -rf -- "$work"' EXIT
mkdir -p "$work/Assets/Scenes"
ln -s "$PWD/examples" "$work/examples"
export HOME="$work" XDG_DATA_HOME="$work/data" XDG_CONFIG_HOME="$work/config"
cd "$work"
printf 'ZPROJECT 1\nproduct "FrameProbe"\nstartscene "Assets/Scenes/Main.zscene"\nwindow 1280 720\nvsync 0\nfpscap 0\n' >game.zproject
scene=Assets/Scenes/Main.zscene
for test in empty2d sprites empty3d forest; do
    case $test in
        empty2d) sed '/^entity 1 /,$d' examples/sprite2d/Demo.zscene >"$scene" ;;
        sprites) cp examples/sprite2d/Demo.zscene "$scene" ;;
        empty3d) sed '/^entity 0 /,/^entity 4 /{ /^entity 4 /!d; }' examples/scene_optimization/Forest.zscene >"$scene" ;;
        forest) cp examples/scene_optimization/Forest.zscene "$scene" ;;
    esac
    echo "$test"
    timeout 150 "$probe" >"$work/result"
    grep '^FRAME_PROBE ' "$work/result"
done
