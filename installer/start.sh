#!/bin/sh
# Opens the installer. With --source and --dest it installs without a window.
here=$(cd "$(dirname "$0")" && pwd)
export PYTHONDONTWRITEBYTECODE=1
say() {
    echo "$1" >&2
    if command -v zenity >/dev/null; then zenity --error --title="Tetris Worlds Installer" --text="$1" 2>/dev/null
    elif command -v kdialog >/dev/null; then kdialog --title "Tetris Worlds Installer" --error "$1"
    fi
    exit 1
}
command -v python3 >/dev/null || say "Python 3 is needed. Install it with your package manager."
[ $# -gt 0 ] && exec python3 "$here/engine.py" "$@"
python3 -c 'import gi
gi.require_version("Gtk", "4.0"); gi.require_version("Adw", "1")
from gi.repository import Adw
Adw.Spinner, Adw.AlertDialog' 2>/dev/null || say "The installer window needs GTK 4, libadwaita 1.6 or newer and PyGObject.
Fedora: sudo dnf install python3-gobject gtk4 libadwaita
Debian/Ubuntu: sudo apt install python3-gi gir1.2-gtk-4.0 gir1.2-adw-1
Arch: sudo pacman -S python-gobject gtk4 libadwaita"
exec python3 "$here/gui.py"
