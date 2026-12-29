# Tetris Worlds Recompiled
DISCLAMER! This was entirely made using Claude Code.

The original Xbox version of Tetris Worlds as a native **Linux** and **Windows** program. The game's own
code is translated to C ahead of time and compiled, using the
[xboxrecomp](https://github.com/sp00nznet/xboxrecomp) toolkit. It is not an emulator.

You must provide your own XISO or extracted ISO to recompile the game. 

**It must be the "Online Enabled" version of the game**

## What this adds

- Drawing on the graphics card, at up to 3840x2160
- Widescreen, including 21:9
- Frame rate cap of 30, 60, 120, 144 or Unlimited
- FPS Counter
- Keyboard play, with button icons for keyboard, Xbox and PlayStation controllers that
  follow what you are using
- Faster loading
- SETTINGS and QUIT on the main menu, and no "Would you like to join Xbox Live" question at the start

## Install on Linux

You need a 64-bit PC running Linux with OpenGL 3.3, and the North American "Online Enabled"
version of the game as a disc image (`.iso`) or a folder with its files. The installer
checks this and says so if it cannot use your copy.

1. Download `TetrisWorldsInstaller.run` from the Releases page.
2. Right-click it and choose **Run as a Program**, or:
   ```
   chmod +x TetrisWorldsInstaller.run
   ./TetrisWorldsInstaller.run
   ```
3. Choose your copy and where to install, and press **Install**. It takes a few minutes.

The installer's window needs GTK 4, libadwaita 1.6 or newer and PyGObject. It offers to
install the build tools it needs if any are missing. It can also run without a window:
`./TetrisWorldsInstaller.run --source <iso or folder> --dest <folder>`.

Tested on Fedora 45 with an NVIDIA 4070 SUPER. Other distributions are untested.

## Install on Windows

Just double click the .exe and install from there. The Windows version is built on Linux, see
[below](#building-for-windows). Tested in a Windows 11 virtual machine and in Wine; not yet on
a Windows PC, and controllers are untested.

You need 64-bit Windows 10 or 11, a graphics card with OpenGL 3.3, and the same version of the
game as above. The installer brings everything it needs, does not ask for administrator rights,
and takes a few minutes and about 600 MB. Windows may warn that it does not know the publisher,
since the installer is not signed: choose "More info", then "Run anyway".

To remove the game, use Windows' Settings, under Apps. Saves and settings stay in its folder.

## Controls

| Keyboard | Controller |
|---|---|
| Arrow keys | D-pad |
| Z, X, C, V | A, B, X, Y |
| Enter, Backspace | Start, Back |
| Q, E | White, Black |
| 1, 3 | Left and right trigger |
| W A S D, I J K L | Left and right stick |

In the menus Z selects and X goes back. The screens show the buttons for what you are using.

## Building from source

Needed: gcc, CMake, Ninja, pkg-config, git, Python 3 with Pillow, and the development files
of SDL2, libepoxy, OpenSSL and OpenGL. On Fedora:

```
sudo dnf install gcc cmake ninja-build pkgconf-pkg-config git python3-pillow \
    'pkgconfig(sdl2)' 'pkgconfig(epoxy)' 'pkgconfig(libcrypto)' 'pkgconfig(gl)'
```

Then:

```
./setup.sh                              # fetch the toolkit and apply patches/
(cd xboxrecomp && python3 -m tools.xiso unpack /path/to/your.iso -o ../game)
./regen.sh                              # translate the game to C: about a minute
cmake -B build -G Ninja && ninja -C build
python3 tools/make_icons.py
python3 tools/make_mods.py
build/tetrisworlds
```

### Building for Windows

This cross-compiles on Linux. First follow the steps above. Also needed is MinGW-w64 with SDL2;
on Fedora: `sudo dnf install mingw64-gcc mingw64-sdl2-compat`. Then:

```
cmake -B build-win -G Ninja \
    -DCMAKE_TOOLCHAIN_FILE=$PWD/xboxrecomp/cmake/mingw-w64-x86_64.cmake \
    -DMINGW_SYSROOT=/usr/x86_64-w64-mingw32/sys-root/mingw
ninja -C build-win
tools/make_windows_folder.sh dist/TetrisWorlds-Windows
```

Copy the folder to a PC with 64-bit Windows 10 or 11 and open `tetrisworlds.exe`. The folder
contains your copy of the game, so keep it to yourself. Settings and saves are kept in it, and
messages go to `tetrisworlds.log`.

### Files

`installer/make_installer.sh` packs the Linux installer into `dist/`, and
`installer/make_windows_installer.sh` the Windows one, together with the compiler
([w64devkit](https://github.com/skeeto/w64devkit)) and Python it downloads for it. The files in
`installer/` do not run on their own.

| | |
|---|---|
| `src/` | the program around the game: startup, settings, button icons |
| `tools/` | makes the changed menus and the button pictures from your copy |
| `patches/` | changes to xboxrecomp |
| `installer/` | the installer |

## License

MIT, see [LICENSE](LICENSE). Changes in `patches/` to files that carry another license are
under that file's license. None of this covers the game itself.

## Credits

- [xboxrecomp](https://github.com/sp00nznet/xboxrecomp) by sp00nz and contributors (MIT; parts
  from [xemu](https://github.com/xemu-project/xemu), LGPL-2.1-or-later). `src/main.c` and
  `src/recomp_manual.c` started from its templates. Patches 0001 to 0004 are based on its pull
  requests #427, #414, #442 and #511.
- [capstone](https://www.capstone-engine.org/) (BSD)

This is an unofficial fan project, not affiliated with or endorsed by the owners of Tetris or
the makers of the original game. Tetris is a trademark of its owner.
