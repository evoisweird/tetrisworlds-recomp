#!/usr/bin/env bash
# A folder with the Windows version, ready to copy to a Windows PC. It holds your
# copy of the game, so it is for your own use: do not pass it on.
#   tools/make_windows_folder.sh <new folder>
set -euo pipefail
root=$(cd "$(dirname "$0")/.." && pwd); out=${1:?usage: make_windows_folder.sh <new folder>}
dll=/usr/x86_64-w64-mingw32/sys-root/mingw/bin
[ ! -e "$out" ] || { echo "$out already exists" >&2; exit 1; }
mkdir -p "$out/mods"
cp "$root/build-win/tetrisworlds.exe" "$dll"/{SDL2,SDL3,libwinpthread-1}.dll "$out"
x86_64-w64-mingw32-strip "$out/tetrisworlds.exe"
# Windows has no links to speak of, so game/ gets the changed menus itself
cp -r "$root/game" "$out/game"
cp "$root/mods/disc/fe.rcf" "$out/game/fe.rcf"
cp "$root/mods/icons.bin" "$out/mods"
mkdir "$out/licenses"
for p in mingw64-SDL3 mingw64-sdl2-compat mingw64-winpthreads; do
    if [ -d "/usr/share/licenses/$p" ]; then cp -r "/usr/share/licenses/$p" "$out/licenses/${p#mingw64-}"; fi
done
cp "$root/LICENSE" "$out/licenses/tetrisworlds-recomp.txt"
cp "$root/xboxrecomp/LICENSE" "$out/licenses/xboxrecomp.txt"
cp "$root/xboxrecomp/NOTICE" "$out/licenses/xboxrecomp-NOTICE.txt"
cp "$root/xboxrecomp/LICENSES/LGPL-2.1.txt" "$out/licenses"
du -sh "$out"
