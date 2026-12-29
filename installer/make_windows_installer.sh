#!/usr/bin/env bash
# Pack the Windows installer into one file: dist/TetrisWorldsInstaller.exe
# It holds the port's source, the recompiler, and a compiler and Python to run
# them with, and nothing from the game. Made on Linux, like the Windows version
# (README.md, "Building for Windows"); also needs 7z, bsdtar and unzip.
set -euo pipefail
root=$(cd "$(dirname "$0")/.." && pwd)
. "$root/installer/payload.sh"
parts=${XDG_CACHE_HOME:-$HOME/.cache}/tetrisworlds-windows-parts
mingw=/usr/x86_64-w64-mingw32/sys-root/mingw
tmp=$(mktemp -d); trap 'rm -rf "$tmp"' EXIT
top=$tmp/top; pay=$top/payload; kit=$top/kit; py=$tmp/python
mkdir -p "$parts" "$root/dist" "$top" "$py/Lib/site-packages"

# What is brought along, as its makers publish it
kit_version=2.12.1
fetch() {   # <name> <sha256> <address>
    [ -f "$parts/$1" ] || { curl -fL --progress-bar -o "$parts/$1.new" "$3"; mv "$parts/$1.new" "$parts/$1"; }
    echo "$2  $parts/$1" | sha256sum -c --quiet
}
fetch w64devkit.7z.exe 4b83a2d99084cd47a63d7845cfcf6cb21423a2b941ef59f7b17d152d82e3333a \
    https://github.com/skeeto/w64devkit/releases/download/v$kit_version/w64devkit-x64-$kit_version.7z.exe
fetch python.zip 52b9775fe08eb7344068fb2ea161482cd78fdccbbe921603271cd60aaaec5964 \
    https://www.python.org/ftp/python/3.14.11/python-3.14.11-embed-amd64.zip
wheel() { curl -fsS "https://pypi.org/pypi/$1/json" | grep -oE "https://[^\"]*/$2" | head -1; }
[ -f "$parts/pillow.whl" ] || pillow=$(wheel pillow/13.0.0 pillow-13.0.0-cp314-cp314-win_amd64.whl)
[ -f "$parts/capstone.whl" ] || capstone=$(wheel capstone/5.0.9 capstone-5.0.9-py3-none-win_amd64.whl)
fetch pillow.whl f7cbb7a64e7ec664775195e4f81923bc8a93d9451b963f844e59118f63147a7a "${pillow-}"
fetch capstone.whl 732cedbbb56d42e723f14d7af6387f1454194a820b4b96b56d1e53f865ef85d0 "${capstone-}"

cp "$root"/installer/{engine.py,icon.svg,disc-files.txt} "$root/installer/windows/engine_windows.py" "$top"
make_payload "$pay"
mkdir "$pay/src/windows"
x86_64-w64-mingw32-windres -I "$root/src/windows" "$root/src/windows/tetrisworlds.rc" "$pay/src/windows/tetrisworlds.o"
# src/d3d/CMakeLists.txt names it on Windows; it is not built
mkdir "$pay/xboxrecomp/tests"; cp -r "$root/xboxrecomp/tests/d3d8_smoke" "$pay/xboxrecomp/tests"

# The compiler: C for 64-bit Windows only, and the libraries CMakeLists.txt links
7z x -y -o"$tmp" "$parts/w64devkit.7z.exe" >/dev/null
dev=$tmp/w64devkit; triplet=x86_64-w64-mingw32
gcc=$(cd "$dev/lib/gcc/$triplet" && echo *)
mkdir -p "$kit"/{bin,share,lib/gcc/$triplet/"$gcc",libexec/gcc/$triplet/"$gcc"}
for p in gcc as ld ar ranlib windres cmake ninja; do cp "$dev/bin/$p.exe" "$kit/bin"; done
cp "$dev/libexec/gcc/$triplet/$gcc"/{cc1,collect2}.exe "$kit/libexec/gcc/$triplet/$gcc"
cp -r "$dev/lib/gcc/$triplet/$gcc"/{include,include-fixed,crtbegin.o,crtend.o,libgcc.a} "$kit/lib/gcc/$triplet/$gcc"
cp -r "$dev/lib/ldscripts" "$kit/lib"
cp "$dev"/lib/{crt2,crt2u,crtbegin,crtend}.o "$kit/lib"
for l in mingw32 mingwex moldname msvcrt pthread winpthread m kernel32 advapi32 bcrypt comdlg32 \
         d3d11 d3dcompiler dxgi dxguid gdi32 mf mfplat mfreadwrite mfuuid ole32 oleaut32 \
         shell32 user32 uuid winmm winspool xaudio2_8; do
    cp "$dev/lib/lib$l.a" "$kit/lib"
done
cp -r "$dev"/share/cmake-* "$kit/share"
cp -r "$dev/include" "$kit"
rm -rf "$kit/include/c++"; find "$kit" -name '*.idl' -delete

# SDL, from the MinGW packages
mkdir -p "$top/sdl2"
cp "$mingw"/bin/{SDL2,SDL3}.dll "$mingw/lib/libSDL2.dll.a" "$root/installer/windows/SDL2Config.cmake" "$top/sdl2"
cp -r "$mingw/include/SDL2" "$top/sdl2/include"

# Python, with what the tools use of it
unzip -q "$parts/python.zip" -d "$py"
rm "$py"/{python314._pth,python.cat,libcrypto-3.dll,libssl-3.dll,_ssl.pyd,_hashlib.pyd,sqlite3.dll,_sqlite3.pyd}
for w in pillow capstone; do unzip -q "$parts/$w.whl" -d "$py/Lib/site-packages"; done
rm -f "$py"/Lib/site-packages/PIL/_{avif,webp,imagingcms,imagingtk}*.pyd
rm -rf "$py/Lib/site-packages/capstone/include"

licenses=$top/tool-licenses; mkdir "$licenses"
cp "$py/LICENSE.txt" "$licenses/Python.txt"
cp "$py"/Lib/site-packages/capstone-*.dist-info/licenses/LICENSE.TXT "$licenses/capstone.txt" 2>/dev/null ||
    cp "$py"/Lib/site-packages/capstone-*.dist-info/LICENSE.TXT "$licenses/capstone.txt"
cp "$py"/Lib/site-packages/pillow-*.dist-info/licenses/LICENSE "$licenses/Pillow.txt"
cp "$dev/COPYING.MinGW-w64-runtime.txt" "$pay/licenses/MinGW-w64-runtime.txt"
cp /usr/share/licenses/mingw64-SDL3/* "$pay/licenses/" && (cd "$pay/licenses" && mv LICENSE.txt SDL3.txt)
cp /usr/share/licenses/mingw64-sdl2-compat/LICENSE.txt "$pay/licenses/sdl2-compat.txt"
cp "$dev/COPYING.MinGW-w64-runtime.txt" "$licenses"
cp /usr/share/licenses/gcc/COPYING3 "$licenses/GPL-3.txt"
cat > "$licenses/w64devkit.txt" <<X
kit/ is part of w64devkit $kit_version, unchanged: GCC and GNU Binutils (GNU General Public
License 3, GPL-3.txt), CMake (BSD license), Ninja (Apache License 2.0) and the MinGW-w64 runtime.
Their source: https://github.com/skeeto/w64devkit/releases/tag/v$kit_version (source.tar)
X
find "$tmp" -name __pycache__ -prune -exec rm -rf {} +
no_game_data "$top"
if [ -n "${KEEP:-}" ]; then rm -rf "$KEEP"; mkdir -p "$KEEP"; cp -r "$top" "$py" "$KEEP"; du -sh "$KEEP"/* "$KEEP"/top/*; fi

# The window, and everything after it (read_trailer and unpack in setup.c)
x86_64-w64-mingw32-windres -I "$root/installer/windows" "$root/installer/windows/setup.rc" "$tmp/setup.o"
x86_64-w64-mingw32-gcc -std=gnu11 -Os -Wall -Wextra -s -municode -mwindows -static \
    "$root/installer/windows/setup.c" "$tmp/setup.o" -o "$tmp/setup.exe" \
    -lcomctl32 -lole32 -luuid -lshell32 -lshlwapi -ladvapi32 -lgdi32
tar cf - -C "$tmp" --owner=0 --group=0 --sort=name top | xz -T0 -9 > "$tmp/rest.tar.xz"
out=$root/dist/TetrisWorldsInstaller.exe
python3 - "$tmp" "$out.new" <<'X'
import os, struct, sys
tmp, out = sys.argv[1:]
files = sorted(os.path.relpath(os.path.join(d, n), tmp) for d, _, names in os.walk(tmp + "/python") for n in names)
with open(out, "wb") as f:
    def add(name):
        with open(os.path.join(tmp, name), "rb") as part:
            return f.write(part.read())
    start = add("setup.exe")
    for name in files:
        f.write(struct.pack("<IQ", len(name.encode()), os.path.getsize(os.path.join(tmp, name))) + name.encode())
        add(name)
    archive = add("rest.tar.xz")
    f.write(struct.pack("<8sQQQ", b"TWSETUP1", start, len(files), archive))
X
mv "$out.new" "$out"
ls -lh "$out"
