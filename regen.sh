#!/usr/bin/env bash
# Regenerate src/recomp/gen from game/default.xbe.
set -euo pipefail
root=$(cd "$(dirname "$0")" && pwd)
xbe="$root/game/default.xbe"; py="$root/.venv/bin/python"
cd "$root/xboxrecomp"
"$py" -m tools.xbe_parser "$xbe" --json "$root/game/default_analysis.json" > /dev/null
"$py" -m tools.disasm "$xbe" "$@"
"$py" -m tools.func_id "$xbe"
"$py" -m tools.abi_analysis "$xbe" > /dev/null
"$py" -m tools.recomp "$xbe" --all --split 250 --gen-dir "$root/src/recomp/gen"
cp "$root/xboxrecomp/templates/runtime/recomp_types.h" "$root/src/recomp/gen/"
