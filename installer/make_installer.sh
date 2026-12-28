#!/usr/bin/env bash
# Pack the installer into one file: dist/TetrisWorldsInstaller.run
# It holds the port's source and the recompiler, and nothing from the game.
set -euo pipefail
root=$(cd "$(dirname "$0")/.." && pwd)
tmp=$(mktemp -d); trap 'rm -rf "$tmp"' EXIT
top=$tmp/tetrisworlds-installer; pay=$top/payload
mkdir -p "$pay"/{src,tools,python,licenses} "$root/dist"
cp "$root"/installer/{engine.py,gui.py,start.sh,icon.svg,disc-files.txt} "$top"
chmod +x "$top/start.sh"
cp "$root/CMakeLists.txt" "$pay"
cp "$root"/src/*.[ch] "$pay/src"
cp "$root"/tools/*.py "$pay/tools"
# The toolkit: only what building and recompiling use
(cd "$root/xboxrecomp" && { git ls-files; git ls-files -o --exclude-standard; } | sort -u |
    grep -E '^(src|include|tools|templates/runtime|LICENSES)/|^(CMakeLists.txt|LICENSE|NOTICE)$' |
    grep -vE '/test_[^/]*\.py$|\.xbe$|^tools/(conformance|capture)/' |
    while IFS= read -r f; do if [ -f "$f" ]; then printf '%s\n' "$f"; fi; done |
    tar cf - -T -) | (mkdir "$pay/xboxrecomp" && tar xf - -C "$pay/xboxrecomp")
site=$(echo "$root"/.venv/lib/python3*/site-packages)
cp -r "$site/capstone" "$pay/python"
rm -rf "$pay/python/capstone/include"
cp "$root/LICENSE" "$pay/licenses/tetrisworlds-recomp.txt"
cp "$pay/xboxrecomp/LICENSE" "$pay/licenses/xboxrecomp.txt"
cp "$pay/xboxrecomp/NOTICE" "$pay/licenses/xboxrecomp-NOTICE.txt"
cp "$pay/xboxrecomp/LICENSES/LGPL-2.1.txt" "$pay/licenses"
cp "$site"/capstone-*.dist-info/LICENSE.TXT "$pay/licenses/capstone.txt"
find "$top" -name __pycache__ -prune -exec rm -rf {} +
if find "$top" -type f | grep -iE '\.(xbe|iso|xiso|rcf|p3d|bik)$|/gen/|/output/'; then
    echo "make_installer: game data in the package" >&2; exit 1
fi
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
