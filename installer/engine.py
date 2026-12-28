"""Installs Tetris Worlds from the user's own disc copy: checks it, copies the
game files, recompiles the game's program for this computer, and puts the result
where the user wants it. No window here (gui.py); progress goes to a callback.

    python3 engine.py --source <disc image or folder> --dest <folder>
"""
import argparse
import hashlib
import json
import math
import os
import re
import shutil
import signal
import subprocess
import sys
import tempfile
import threading
import time

HERE = os.path.dirname(os.path.abspath(__file__))
PAYLOAD = os.path.join(HERE, "payload")
NAME = "Tetris Worlds"
MARKER = ".tetrisworlds-install.json"
STAGING = ".tetrisworlds-installing"
PROGRAM = "tetrisworlds"
# The port replaces functions by their address, so it fits this program only.
XBE_SHA256 = "ed0f8f30a872bd340ed89c4df0c18c304874df9c7a1c3053be7d8edf4b759b36"
WORK_SPACE = 400 << 20                      # while compiling

STEPS = ["Checking your copy", "Copying the game files", "Recompiling the game",
         "Building the program", "Adding menus and button icons", "Finishing up"]
SHARE = [0.01, 0.09, 0.62, 0.22, 0.05, 0.01]            # of the progress bar


class InstallError(Exception):
    """Something the user should read. log: whether the log would explain more."""
    def __init__(self, message, log=False):
        super().__init__(message)
        self.log = log


class Cancelled(Exception):
    pass


def cache_dir():
    base = os.environ.get("XDG_CACHE_HOME") or os.path.expanduser("~/.cache")
    return os.path.join(base, "tetrisworlds-installer")


LOG = os.path.join(cache_dir(), "install.log")


# ── The user's copy ─────────────────────────────────────────────────────────

def disc_files():
    with open(os.path.join(HERE, "disc-files.txt"), encoding="utf-8") as f:
        rows = [line.rstrip("\n").split(" ", 1) for line in f if not line.startswith("#")]
    return {name: int(size) for size, name in rows}


def _xiso():
    path = os.path.join(PAYLOAD, "xboxrecomp")
    if path not in sys.path:
        sys.path.insert(0, path)
    from tools.xiso import xdvdfs
    return xdvdfs


class DiscImage:
    def __init__(self, path):
        x = _xiso()
        try:
            self.iso = x.Xiso(path)
        except (x.XisoError, OSError) as e:
            raise InstallError(self.explain(path, e))
        self.entries = {}
        try:
            for folder, e in self.iso.walk():
                self.entries[(folder + "/" + e.name).lstrip("/").lower()] = e
        except (x.XisoError, OSError, RecursionError, ValueError) as e:
            self.close()
            raise InstallError(f"This disc image is damaged: {e}")

    @staticmethod
    def explain(path, error):
        if isinstance(error, OSError):
            return f"This file cannot be read: {error.strerror or error}"
        try:
            with open(path, "rb") as f:
                head = f.read(8)
                f.seek(0x8001)
                video = f.read(5) == b"CD001"
        except OSError:
            head, video = b"", False
        if video and os.path.getsize(path) <= 0x18300000:
            return ("This disc image is incomplete. It stops before the part of the disc that "
                    "holds the game. It may be a download or copy that was cut short.")
        if head[:4] in (b"PK\3\4", b"Rar!", b"7z\xbc\xaf"):
            return "This is a compressed archive. Unpack it first, then choose the .iso inside."
        if head[:4] == b"CISO":
            return "This is a compressed image (CSO). Convert it to an .iso first."
        return "This is not an Xbox disc image."

    def size(self, name):
        e = self.entries.get(name.lower())
        return None if e is None or e.is_dir else e.size

    def chunks(self, name):
        e = self.entries[name.lower()]
        at, left = self.iso.base + e.sector * 2048, e.size
        while left:
            self.iso._f.seek(at)
            data = self.iso._f.read(min(1 << 20, left))
            if not data:
                raise InstallError(f"This disc image is incomplete: it ends inside {name}.")
            yield data
            at += len(data)
            left -= len(data)

    def close(self):
        self.iso.close()


class Folder:
    def __init__(self, path):
        self.files = {}
        folders = {os.path.dirname(name).lower() for name in disc_files()}
        try:
            self._list(path, "", folders)
        except OSError as e:
            raise InstallError(f"This folder cannot be read: {e.strerror}")

    def _list(self, path, inside, folders):
        for entry in os.scandir(path):
            name = inside + entry.name.lower()
            if entry.is_file():
                self.files[name] = entry.path
            elif entry.is_dir() and any(f == name or f.startswith(name + "/") for f in folders):
                self._list(entry.path, name + "/", folders)

    def size(self, name):
        path = self.files.get(name.lower())
        return None if path is None else os.path.getsize(path)

    def chunks(self, name):
        with open(self.files[name.lower()], "rb") as f:
            while data := f.read(1 << 20):
                yield data

    def close(self):
        pass


def open_source(path):
    """The user's copy, checked. Raises InstallError if it will not do."""
    if not os.path.exists(path):
        raise InstallError("This file or folder does not exist.")
    if os.path.isfile(path) and os.path.basename(path).lower() == "default.xbe":
        path = os.path.dirname(os.path.abspath(path))
    source = Folder(path) if os.path.isdir(path) else DiscImage(path)
    try:
        if source.size("default.xbe") is None:
            raise InstallError("There is no Xbox game here: default.xbe is missing."
                               if isinstance(source, Folder)
                               else "This disc image holds no default.xbe, the game's program.")
        digest = hashlib.sha256()
        for data in source.chunks("default.xbe"):
            digest.update(data)
        if digest.hexdigest() != XBE_SHA256:
            if source.size("fe.rcf") is None:
                raise InstallError("This is a different Xbox game, not Tetris Worlds.")
            raise InstallError("This is another version of Tetris Worlds, or a modified one. The "
                               "installer needs the original North American “Online Enabled” disc.")
        bad = [name for name, size in disc_files().items() if source.size(name) != size]
        if bad:
            raise InstallError(f"This copy is incomplete or damaged: {len(bad)} of its files are "
                               f"missing or have the wrong size, such as {bad[0]}.")
    except OSError as e:
        source.close()
        raise InstallError(f"This copy cannot be read: {e.strerror or e}")
    except BaseException:
        source.close()
        raise
    return source


def check_source(path):
    open_source(path).close()


# ── Where to install ────────────────────────────────────────────────────────

def is_install(path):
    return os.path.isfile(os.path.join(path, MARKER))


def destination(chosen):
    try:
        return _destination(chosen)
    except OSError as e:
        raise InstallError(f"{chosen} cannot be used: {e.strerror or e}")


def _destination(chosen):
    """(folder to install in, whether that updates an earlier install). A folder
    with other things in it gets a folder of the game's own inside it."""
    path = os.path.abspath(os.path.expanduser(chosen))
    for _ in range(2):
        if is_install(path):
            return path, True
        if not os.path.lexists(path) or (os.path.isdir(path) and
                                         not set(os.listdir(path)) - {STAGING}):
            return path, False
        if not os.path.isdir(path):
            raise InstallError(f"{path} is a file, not a folder.")
        path = os.path.join(path, NAME)
    raise InstallError(f"{os.path.dirname(path)} already holds other files. Choose another folder.")


def _existing(path):
    while not os.path.isdir(path):
        if os.path.lexists(path):
            raise InstallError(f"{path} is a file, not a folder.")
        path = os.path.dirname(path)
    return path


def check_destination(path):
    base = _existing(path)
    if not os.access(base, os.W_OK | os.X_OK):
        raise InstallError(f"You may not write to {base}. Choose another folder.")
    need = sum(disc_files().values()) + (64 << 20)
    os.makedirs(cache_dir(), exist_ok=True)
    places = [(base, need), (cache_dir(), WORK_SPACE)]
    if os.stat(base).st_dev == os.stat(cache_dir()).st_dev:
        places = [(base, need + WORK_SPACE)]
    for place, size in places:
        if shutil.disk_usage(place).free < size:
            raise InstallError(f"There is not enough free space in {place}: "
                               f"{size / (1 << 30):.1f} GB is needed.")


# ── What this computer needs for compiling ──────────────────────────────────

def _runs(*argv, text=None):
    try:
        return subprocess.run(argv, input=text, text=True, stdout=subprocess.DEVNULL,
                              stderr=subprocess.DEVNULL).returncode == 0
    except OSError:
        return False


def _has_pillow():
    return _runs(sys.executable, "-s", "-c", "import PIL.Image, PIL.ImageFont, PIL.features as f;"
                 "assert f.check('freetype2')")


# what, how to tell, and its package for dnf / zypper / apt / pacman
NEEDS = [
    ("C compiler", lambda: _runs("gcc", "--version"), "gcc", "gcc", "gcc libc6-dev", "gcc"),
    ("CMake", lambda: _runs("cmake", "--version"), "cmake", "cmake", "cmake", "cmake"),
    ("Ninja", lambda: _runs("ninja", "--version"), "ninja-build", "ninja", "ninja-build", "ninja"),
    ("pkg-config", lambda: _runs("pkg-config", "--version"),
     "pkgconf-pkg-config", "pkgconf-pkg-config", "pkg-config", "pkgconf"),
    ("SDL 2", lambda: _runs("pkg-config", "--exists", "sdl2"),
     "pkgconfig(sdl2)", "pkgconfig(sdl2)", "libsdl2-dev", "sdl2-compat"),
    ("libepoxy", lambda: _runs("pkg-config", "--exists", "epoxy"),
     "pkgconfig(epoxy)", "pkgconfig(epoxy)", "libepoxy-dev", "libepoxy"),
    ("OpenSSL", lambda: _runs("pkg-config", "--exists", "libcrypto"),
     "pkgconfig(libcrypto)", "pkgconfig(libcrypto)", "libssl-dev", "openssl"),
    ("OpenGL headers", lambda: _runs("gcc", "-E", "-", text="#include <GL/glcorearb.h>\n"),
     "pkgconfig(gl)", "Mesa-libGL-devel", "libgl-dev", "libglvnd"),
    ("Pillow", _has_pillow, "python3-pillow", "python3-Pillow", "python3-pil", "python-pillow"),
]


def missing_parts():
    return [need for need in NEEDS if not need[1]()]


def install_command(missing):
    """The command that installs them, to be run as administrator, or None."""
    if os.path.exists("/run/ostree-booted"):
        return None                         # the system is an image: dnf cannot
    for at, tool, argv in ((2, "dnf", ["install", "-y"]),
                           (3, "zypper", ["--non-interactive", "install"]),
                           (4, "apt-get", ["install", "-y"]),
                           (5, "pacman", ["-S", "--needed", "--noconfirm"])):
        if shutil.which(tool):
            return [shutil.which(tool), *argv, *(p for need in missing for p in need[at].split())]
    return None


def check_computer():
    if os.uname().machine != "x86_64":
        raise InstallError("This port runs on 64-bit Intel and AMD processors only.")
    missing = missing_parts()
    if missing:
        raise InstallError("Some parts needed for building are missing: "
                           + ", ".join(need[0] for need in missing) + ".")


# ── Installing ──────────────────────────────────────────────────────────────

class Install:
    """report(step, fraction of the whole, detail) is called from run()'s thread."""
    def __init__(self, source, dest, menu_entry=True, report=lambda *a: None):
        self.source_path, self.report, self.menu_entry = source, report, menu_entry
        self.dest, self.updating = destination(dest)
        self.stage = os.path.join(self.dest, STAGING)
        self.step, self.shown = 0, 0.0
        self.process, self.stopped = None, threading.Event()
        self.lock = threading.Lock()

    def cancel(self):
        """from any thread"""
        self.stopped.set()
        with self.lock:
            if self.process:
                self._kill(signal.SIGTERM)

    def _kill(self, sig):
        try:
            os.killpg(self.process.pid, sig)
        except ProcessLookupError:
            pass

    def _check(self):
        if self.stopped.is_set():
            raise Cancelled()

    def _progress(self, part, detail=""):
        self._check()
        part = min(max(part, 0.0), 1.0)
        self.shown = max(self.shown, sum(SHARE[:self.step]) + SHARE[self.step] * part)
        self.report(self.step, self.shown, detail)

    def _begin(self, step):
        self.step = step
        print(f"\n===== {STEPS[step]}", file=self.log, flush=True)
        self._progress(0)

    def _run(self, argv, cwd, line=None, tick=None, env=None):
        """line(text) for every line it prints; tick(seconds) a few times a second"""
        print("$ " + " ".join(argv), file=self.log, flush=True)
        with self.lock:
            self._check()
            self.process = subprocess.Popen(
                argv, cwd=cwd, env=env, stdin=subprocess.DEVNULL, stdout=subprocess.PIPE,
                stderr=subprocess.STDOUT, text=True, errors="replace", start_new_session=True)
        process, done = self.process, threading.Event()

        def read():
            for text in process.stdout:
                self.log.write(text)
                if line:
                    line(text)
            done.set()

        reader = threading.Thread(target=read, daemon=True)
        reader.start()
        start = time.monotonic()
        try:
            while not done.wait(0.2):
                self._check()
                if tick:
                    tick(time.monotonic() - start)
            code = process.wait()
        except BaseException:
            self._kill(signal.SIGTERM)
            try:
                process.wait(3)
            except subprocess.TimeoutExpired:
                self._kill(signal.SIGKILL)
                process.wait()
            raise
        finally:
            reader.join(2)
            with self.lock:
                self.process = None
        self.log.flush()
        self._check()
        if code:
            raise InstallError(f"{STEPS[self.step]} failed.", log=True)

    # The steps

    def _copy_game(self, source):
        files, done = disc_files(), 0
        total = sum(files.values())
        for name, size in files.items():
            path = os.path.join(self.stage, "game", *name.split("/"))
            os.makedirs(os.path.dirname(path), exist_ok=True)
            with open(path, "wb") as out:
                for data in source.chunks(name):
                    out.write(data)
                    done += len(data)
                    self._progress(done / total, name)

    def _recompile(self, work):
        """The toolkit's five tools, from the game's program to C."""
        tools = os.path.join(work, "xboxrecomp")
        generated = os.path.join(work, "src", "recomp", "gen")
        os.makedirs(os.path.join(work, "xbe"))      # the tools write beside it
        xbe = shutil.copy(os.path.join(self.stage, "game", "default.xbe"),
                          os.path.join(work, "xbe"))
        env = dict(os.environ, PYTHONPATH=os.path.join(PAYLOAD, "python"), PYTHONUTF8="1")
        os.makedirs(generated)
        shutil.copy(os.path.join(tools, "templates", "runtime", "recomp_types.h"), generated)
        # seconds: how long each takes on a fast computer, for the progress bar
        for (seconds, detail, tool, *args) in (
                (0.3, "Reading the program", "xbe_parser", xbe, "--json", os.path.join(work, "xbe", "default_analysis.json")),
                (35, "Finding its functions", "disasm", xbe),
                (2, "Recognising library code", "func_id", xbe),
                (1, "Working out how functions are called", "abi_analysis", xbe),
                (28, "Translating to C", "recomp", xbe, "--all", "--split", "250",
                 "--gen-dir", generated)):
            before = self._done
            def tick(t):
                self._progress((before + seconds * (1 - math.exp(-1.6 * t / seconds))) / 66.3, detail)
            self._run([sys.executable, "-s", "-B", "-m", "tools." + tool, *args], tools,
                      tick=tick, env=env)
            self._done += seconds
            self._progress(self._done / 66.3, detail)

    def _compile(self, work):
        build = os.path.join(work, "build")
        self._run(["cmake", "-S", work, "-B", build, "-G", "Ninja"], work)
        jobs = os.cpu_count() or 1
        try:                                # a compiler takes up to 600 MB
            with open("/proc/meminfo") as f:
                free = int(re.search(r"MemAvailable:\s*(\d+)", f.read())[1]) >> 10
            jobs = max(1, min(jobs, free // 700))
        except (OSError, TypeError):
            pass

        def line(text):
            if m := re.match(r"\[(\d+)/(\d+)\]", text):
                counted[:] = int(m[1]), int(m[2])

        counted = [0, 1]
        self._run(["ninja", "-C", build, f"-j{jobs}", PROGRAM], work, line=line,
                  tick=lambda t: self._progress(counted[0] / counted[1],
                                                f"Part {counted[0]} of {counted[1]}"
                                                if counted[0] else ""))
        shutil.copy2(os.path.join(build, PROGRAM), self.stage)

    def _add_mods(self, work):
        python = [sys.executable, "-s", "-B"]
        self._run([*python, os.path.join(work, "tools", "make_icons.py")], work)
        self._progress(0.7)
        self._run([*python, os.path.join(work, "tools", "make_mods.py")], work)
        shutil.move(os.path.join(work, "mods"), os.path.join(self.stage, "mods"))

    def _finish(self):
        shutil.copy(os.path.join(HERE, "icon.svg"), self.stage)
        shutil.copytree(os.path.join(PAYLOAD, "licenses"), os.path.join(self.stage, "licenses"))
        with open(os.path.join(self.stage, MARKER), "w") as f:
            json.dump({"name": NAME, "version": 1, "installed": time.strftime("%Y-%m-%d")}, f)
        self._check()
        # From here on it is only renaming: no more cancelling. saves/ and mods.ini
        # are the player's and are never among these.
        old = os.path.join(self.stage, "replaced")
        os.mkdir(old)
        for name in sorted(set(os.listdir(self.stage)) - {"replaced"}):
            here = os.path.join(self.dest, name)
            if os.path.lexists(here):
                os.rename(here, os.path.join(old, name))
            os.rename(os.path.join(self.stage, name), here)
        shutil.rmtree(self.stage, ignore_errors=True)
        if self.menu_entry:
            write_menu_entry(self.dest)

    def run(self):
        os.makedirs(cache_dir(), exist_ok=True)
        self._done = 0
        work, made, source = None, [], None
        with open(LOG, "w", encoding="utf-8") as self.log:
            try:
                self._begin(0)
                check_computer()
                source = open_source(self.source_path)
                check_destination(self.dest)
                path = self.dest
                while not os.path.isdir(path):      # folders to take away again
                    made.append(path)
                    path = os.path.dirname(path)
                shutil.rmtree(self.stage, ignore_errors=True)
                os.makedirs(self.stage)
                work = tempfile.mkdtemp(prefix="build-", dir=cache_dir())
                self._begin(1)
                self._copy_game(source)
                for name in ("CMakeLists.txt", "src", "tools", "xboxrecomp"):
                    here = os.path.join(PAYLOAD, name)
                    (shutil.copytree if os.path.isdir(here) else shutil.copy)(
                        here, os.path.join(work, name))
                os.symlink(os.path.join(self.stage, "game"), os.path.join(work, "game"))
                for step, do in ((2, self._recompile), (3, self._compile), (4, self._add_mods)):
                    self._begin(step)
                    do(work)
                self._begin(5)
                self._finish()
                self.shown = 1.0
                self.report(5, 1.0, "")
                print("\nInstalled in " + self.dest, file=self.log)
            except BaseException as e:
                print(f"\n{type(e).__name__}: {e}", file=self.log)
                shutil.rmtree(self.stage, ignore_errors=True)
                for path in made:
                    try:
                        os.rmdir(path)
                    except OSError:
                        break
                if isinstance(e, OSError):
                    raise InstallError(f"{STEPS[self.step]} failed: {e.strerror or e}", log=True)
                raise
            finally:
                if source:
                    source.close()
                if work:
                    shutil.rmtree(work, ignore_errors=True)
        return self.dest


def play_command(dest):
    return [os.path.join(dest, PROGRAM), os.path.join(dest, "game")]


def write_menu_entry(dest):
    def quoted(text):                       # both rules of the desktop entry format
        text = re.sub(r'(["`$\\])', r"\\\1", text).replace("%", "%%")
        return '"' + text.replace("\\", "\\\\") + '"'

    def plain(text):
        return text.replace("\\", "\\\\")

    command = play_command(dest)
    if "%" in command[0]:                   # GLib looks for the program without undoing %%
        command.insert(0, "env")
    base = os.environ.get("XDG_DATA_HOME") or os.path.expanduser("~/.local/share")
    folder = os.path.join(base, "applications")
    os.makedirs(folder, exist_ok=True)
    with open(os.path.join(folder, PROGRAM + ".desktop"), "w", encoding="utf-8") as f:
        f.write("[Desktop Entry]\nType=Application\n"
                f"Name={NAME}\nComment=Recompiled for Linux from your own copy\n"
                f"Exec={' '.join(map(quoted, command))}\n"
                f"Path={plain(dest)}\nIcon={plain(os.path.join(dest, 'icon.svg'))}\n"
                f"Terminal=false\nCategories=Game;BlocksGame;\nStartupWMClass={PROGRAM}\n")
    if shutil.which("update-desktop-database"):
        _runs("update-desktop-database", folder)


def main():
    p = argparse.ArgumentParser(description="Install Tetris Worlds from your own copy.")
    p.add_argument("--source", required=True, help="disc image (.iso) or folder with its files")
    p.add_argument("--dest", required=True, help="folder to install in")
    p.add_argument("--no-menu-entry", action="store_true")
    a = p.parse_args()
    last = [None]

    def report(step, fraction, detail):
        now = step, int(fraction * 20)
        if now != last[0]:
            last[0] = now
            print(f"{fraction * 100:3.0f}%  {STEPS[step]}  {detail}", flush=True)

    try:
        dest = Install(a.source, a.dest, not a.no_menu_entry, report).run()
    except (InstallError, Cancelled, KeyboardInterrupt) as e:
        text = str(e) if isinstance(e, InstallError) else "Cancelled."
        sys.exit(text + (f"\nSee {LOG}" if getattr(e, "log", False) else ""))
    print(f"Installed in {dest}")


if __name__ == "__main__":
    main()
