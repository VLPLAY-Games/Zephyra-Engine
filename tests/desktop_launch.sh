#!/bin/bash
# Exercise unpacked Linux archives in an isolated XDG library on an X11 display.
set -euo pipefail
export LC_ALL=C
(( $# > 0 ))
root=$(mktemp -d)
export XDG_DATA_HOME="$root/data" XDG_CONFIG_HOME="$root/config" XDG_CACHE_HOME="$root/cache"
export LP_NUM_THREADS=2
pid=
exe=
cleanup() {
    if [[ -n $pid && $(readlink "/proc/$pid/exe" || :) == "$exe" ]]; then
        kill -KILL "$pid" 2>/dev/null || :
    fi
    rm -rf -- "$root"
}
trap cleanup EXIT
for zip in "$@"; do
    dir="$root/Installed application $RANDOM"
    unzip -q "$zip" -d "$dir"
    entry=$(bash "$dir/install-desktop.sh" | tail -1)
    desktop-file-validate "$entry"
    app=$(basename "$entry" .desktop)
    exe="$dir/$app"
    grep -Fx "StartupWMClass=$app" "$entry"
    gio launch "$entry"
    pid=
    for i in {1..100}; do
        for candidate in $(pgrep -x "$app" || :); do
            p="/proc/$candidate/exe"
            if [[ $(readlink "$p" 2>/dev/null || :) == "$exe" ]]; then
                pid=${p%/exe}
                pid=${pid##*/}
                break
            fi
        done
        [[ -n $pid ]] && break
        sleep 0.1
    done
    [[ -n $pid ]]
    found=false
    for i in {1..100}; do
        for win in $(xwininfo -root -tree | awk -v app="\"$app\"" 'index($0,app) {print $1}'); do
            if xprop -id "$win" _NET_WM_PID | grep -qx "_NET_WM_PID(CARDINAL) = $pid" &&
               xprop -id "$win" -notype _NET_WM_ICON >"$root/icon" &&
               grep -q 'Icon (' "$root/icon"; then
                found=true
                break 2
            fi
        done
        sleep 0.1
    done
    "$found"
    echo "Verified $app window and icon"
    [[ $(readlink "/proc/$pid/exe") == "$exe" ]]
    kill -TERM "$pid"
    sleep 0.5
    if [[ $(readlink "/proc/$pid/exe" || :) == "$exe" ]]; then kill -KILL "$pid"; fi
    pid=
done
