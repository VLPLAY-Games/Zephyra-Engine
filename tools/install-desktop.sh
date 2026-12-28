#!/bin/sh
# Run beside the extracted application. No system-wide changes.
set -eu
root=$(CDPATH='' cd -P -- "$(dirname -- "$0")" && pwd)
case "$root" in
    *'"'*|*'%'*|*'$'*|*'\'*|*'`'*|*[[:cntrl:]]*) echo "Unsupported character in the desktop entry path." >&2; exit 1 ;;
esac
if [ -x "$root/zephyra_editor" ]; then
    name="Zephyra Engine"
    app=zephyra_editor
    icon=assets/icons/zephyra-256.png
elif [ -x "$root/zephyra-hub" ]; then
    name="Zephyra Hub"
    app=zephyra-hub
    icon=icon.png
else
    echo "Extract the full archive alongside this script and check executable permissions." >&2
    exit 1
fi
test -r "$root/$icon"
dir="${XDG_DATA_HOME:-"$HOME/.local/share"}/applications"
mkdir -p "$dir"
file=$(mktemp "$dir/zephyra-XXXXXX.desktop")
trap 'rm -f "$file"' EXIT
cat >"$file" <<ENTRY
[Desktop Entry]
Type=Application
Name=$name
Exec="$root/$app"
Icon=$root/$icon
StartupWMClass=$app
Categories=Development;
Terminal=false
ENTRY
if command -v desktop-file-validate >/dev/null; then
    desktop-file-validate "$file"
fi
chmod 644 "$file"
mv -f "$file" "$dir/$app.desktop"
printf '%s\n' "$dir/$app.desktop"
