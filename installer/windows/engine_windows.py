"""engine.py on Windows, with the compiler and Python that come in the installer.
setup.c starts it and reads what it prints, one line of UTF-8 for each event:

    P <step> <fraction> <detail>        progress
    N <name of a step>                  the steps, first of all
    D <folder>                          done, installed there
    E <0 or 1: does the log help> <message>
    C                                   cancelled

    engine_windows.py check <source>                D is the source, if it will do
    engine_windows.py where <folder>                U or D <folder>: update or new
    engine_windows.py install <source> <folder>     "cancel" on stdin stops it
"""
import ctypes
import os
import re
import shutil
import signal
import subprocess
import sys
import threading
from ctypes import wintypes

import _winapi

os.environ["XDG_CACHE_HOME"] = os.environ["LOCALAPPDATA"]     # for engine.cache_dir
signal.SIGKILL = signal.SIGTERM                               # engine names both
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import engine  # noqa: E402
from engine import InstallError, PAYLOAD, PROGRAM  # noqa: E402

KIT = os.path.join(engine.HERE, "kit")
SDL = os.path.join(engine.HERE, "sdl2")
kernel32 = ctypes.WinDLL("kernel32", use_last_error=True)
kernel32.CreateJobObjectW.restype = wintypes.HANDLE
kernel32.AssignProcessToJobObject.argtypes = wintypes.HANDLE, wintypes.HANDLE
kernel32.TerminateJobObject.argtypes = wintypes.HANDLE, wintypes.UINT
kernel32.CloseHandle.argtypes = wintypes.HANDLE,


def link_folder(target, link, **_):
    """in place of os.symlink, which needs administrator rights here"""
    _winapi.CreateJunction(os.path.abspath(target), link)


os.symlink = link_folder
engine.check_computer = lambda: None                    # all of it is brought along
engine.play_command = lambda dest: [os.path.join(dest, PROGRAM + ".exe")]


def is_install(path, marked=engine.is_install):
    """also what the uninstaller leaves, so that a new install finds its saves"""
    return marked(path) or (os.path.isdir(path) and
                            {"saves", "mods.ini"} >= set(os.listdir(path)) - {engine.STAGING} != set())


has_marker, engine.is_install = engine.is_install, is_install


class Popen(subprocess.Popen):
    """In a job of its own, so that stopping it stops what it started."""
    def __init__(self, *args, **kw):
        super().__init__(*args, **{**kw, "encoding": "utf-8"})
        self.job = kernel32.CreateJobObjectW(None, None)
        kernel32.AssignProcessToJobObject(self.job, int(self._handle))


def free_memory():
    class Status(ctypes.Structure):
        _fields_ = [("length", wintypes.DWORD), ("load", wintypes.DWORD),
                    *((n, ctypes.c_uint64) for n in ("total", "free", "total_page", "free_page",
                                                     "total_virtual", "free_virtual", "extended"))]
    status = Status(length=ctypes.sizeof(Status))
    kernel32.GlobalMemoryStatusEx(ctypes.byref(status))
    return status.free or 1 << 32


class Install(engine.Install):
    def _kill(self, _sig):
        kernel32.TerminateJobObject(self.process.job, 1)

    def _compile(self, work):
        build = os.path.join(work, "build")
        tools = os.path.join(KIT, "bin")

        def path(*parts):
            return os.path.join(*parts).replace("\\", "/")
        env = dict(os.environ, PATH=tools + os.pathsep + os.environ.get("PATH", ""))
        for name in ("CC", "CFLAGS", "LDFLAGS", "CPATH", "C_INCLUDE_PATH", "LIBRARY_PATH",
                     "GCC_EXEC_PREFIX", "COMPILER_PATH", "CMAKE_GENERATOR", "CMAKE_TOOLCHAIN_FILE"):
            env.pop(name, None)                 # of another compiler on this computer
        self._run([os.path.join(tools, "cmake.exe"), "-S", work, "-B", build, "-G", "Ninja",
                   "-DCMAKE_MAKE_PROGRAM=" + path(tools, "ninja.exe"),
                   "-DCMAKE_C_COMPILER=" + path(tools, "gcc.exe"),
                   "-DCMAKE_RC_COMPILER=" + path(tools, "windres.exe"),
                   "-DCMAKE_EXE_LINKER_FLAGS=-static -s",
                   "-DSDL2_DIR=" + path(SDL)], work, env=env)
        jobs = max(1, min(os.cpu_count() or 1, free_memory() // (700 << 20)))
        counted = [0, 1]

        def line(text):
            if m := re.match(r"\[(\d+)/(\d+)\]", text):
                counted[:] = int(m[1]), int(m[2])

        self._run([os.path.join(tools, "ninja.exe"), "-C", build, f"-j{jobs}", PROGRAM], work,
                  line=line, env=env,
                  tick=lambda t: self._progress(counted[0] / counted[1],
                                                f"Part {counted[0]} of {counted[1]}"
                                                if counted[0] else ""))
        shutil.copy2(os.path.join(build, PROGRAM + ".exe"), self.stage)
        for name in ("SDL2.dll", "SDL3.dll"):
            shutil.copy2(os.path.join(SDL, name), self.stage)

    def _add_mods(self, work):
        super()._add_mods(work)
        # mods/disc is game/ with other menus, made of links on Linux
        disc = os.path.join(self.stage, "mods", "disc")
        os.replace(os.path.join(disc, "fe.rcf"), os.path.join(self.stage, "game", "fe.rcf"))
        shutil.rmtree(disc)

    def _run(self, argv, cwd, **kw):
        if os.path.basename(argv[-1]) == "make_mods.py":
            # its links are to files, which no junction can be; they are not needed
            script = argv.pop()
            argv += ["-c", "import os, runpy, sys; os.symlink = lambda *a: None;"
                     "runpy.run_path(sys.argv[1], run_name='__main__')", script]
        super()._run(argv, cwd, **kw)

    def _finish(self):
        # A program that runs cannot be replaced: say so before anything is moved.
        there = os.path.join(self.dest, PROGRAM + ".exe")
        if os.path.exists(there):
            try:
                os.rename(there, there + ".old")
                os.rename(there + ".old", there)
                with open(there, "r+b"):
                    pass
            except OSError:
                raise InstallError("Tetris Worlds is running. Close it, then try again.")
        super()._finish()


def say(kind, *words):
    print(kind, *(str(w).replace("\n", " ") for w in words), flush=True)


def install(source, dest):
    for name in engine.STEPS:
        say("N", name)
    work = Install(source, dest, menu_entry=False,
                   report=lambda step, part, detail: say("P", step, f"{part:.4f}", detail))

    def listen():
        for text in sys.stdin:
            if text.strip() == "cancel":
                break
        work.cancel()                           # told to, or the window is gone
    threading.Thread(target=listen, daemon=True).start()
    return "D", work.run()


def where(dest):
    path, _ = engine.destination(dest)
    engine.check_destination(path)
    return "U" if has_marker(path) else "D", path


def check(source):
    engine.check_source(source)
    return "D", source


def main():
    sys.stdout.reconfigure(encoding="utf-8", errors="replace")
    engine.subprocess.Popen = Popen
    try:
        say(*{"check": check, "where": where, "install": install}[sys.argv[1]](*sys.argv[2:]))
    except engine.Cancelled:
        say("C")
    except InstallError as e:
        say("E", int(e.log), e)
    except Exception as e:                      # a bug: still tell the user
        say("E", 1, f"Unexpected error: {e!r}")


if __name__ == "__main__":
    main()
    sys.stdout.flush()
    os._exit(0)                                 # the thread may sit in a read of stdin
