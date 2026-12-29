#!/usr/bin/env bash
# Pack the installer into one file: dist/TetrisWorldsInstaller.run
# It holds the port's source and the recompiler, and nothing from the game.
set -euo pipefail
root=$(cd "$(dirname "$0")/.." && pwd)
. "$root/installer/payload.sh"
tmp=$(mktemp -d); trap 'rm -rf "$tmp"' EXIT
top=$tmp/tetrisworlds-installer; pay=$top/payload
mkdir -p "$pay/python" "$root/dist"
cp "$root"/installer/{engine.py,gui.py,start.sh,icon.svg,disc-files.txt} "$top"
chmod +x "$top/start.sh"
make_payload "$pay"
site=$(echo "$root"/.venv/lib/python3*/site-packages)
cp -r "$site/capstone" "$pay/python"
rm -rf "$pay/python/capstone/include"
cp "$site"/capstone-*.dist-info/LICENSE.TXT "$pay/licenses/capstone.txt"
find "$top" -name __pycache__ -prune -exec rm -rf {} +
no_game_data "$top"
out=$root/dist/TetrisWorldsInstaller.run
cat > "$out.new" <<'X'
#!/bin/sh
# Tetris Worlds installer. Unpacks itself to a temporary folder and starts.
dir=$(mktemp -d "${TMPDIR:-/tmp}/tetrisworlds-installer.XXXXXX") || exit 1
trap 'rm -rf "$dir"' EXIT
trap 'exit 130' INT TERM HUP
tail -n +11 "$0" | tar xzf - -C "$dir" || { echo "This installer is damaged." >&2; exit 1; }
"$dir/tetrisworlds-installer/start.sh" "$@"
exit $?
# ---- archive ----

X
[ "$(wc -l < "$out.new")" = 10 ]
tar czf - -C "$tmp" --owner=0 --group=0 tetrisworlds-installer >> "$out.new"
chmod +x "$out.new"; mv "$out.new" "$out"
ls -lh "$out"
