"""The installer's window. The work itself is in engine.py."""
import os
import subprocess
import sys
import threading

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import engine

import gi
gi.require_version("Gtk", "4.0")
gi.require_version("Adw", "1")
from gi.repository import Adw, Gdk, Gio, GLib, Gtk  # noqa: E402

CSS = """
.step-done { color: @success_color; }
.step-waiting { opacity: .45; }
"""


def in_thread(work, done):
    """done(result, error) back in the window's thread"""
    def run():
        try:
            result, error = work(), None
        except (engine.InstallError, engine.Cancelled) as e:
            result, error = None, e
        except Exception as e:                      # a bug: still tell the user
            result, error = None, engine.InstallError(f"Unexpected error: {e!r}", log=True)
        GLib.idle_add(lambda: done(result, error) and False)
    threading.Thread(target=run, daemon=True).start()


def pretty(path):
    home = os.path.expanduser("~")
    return "~" + path[len(home):] if path.startswith(home + "/") else path


class Window(Adw.ApplicationWindow):
    def __init__(self, app):
        super().__init__(application=app, title="Tetris Worlds Installer",
                         default_width=620, default_height=640)
        self.source = None              # a copy that passed the check
        self.check = 0                  # number of the newest check
        self.missing = []
        self.install = None
        self.playing = None
        self.dest = os.path.expanduser(os.path.join("~", "Games", engine.NAME))
        self.stack = Gtk.Stack(transition_type=Gtk.StackTransitionType.CROSSFADE)
        self.stack.add_named(self._setup_page(), "setup")
        self.stack.add_named(self._progress_page(), "progress")
        self.stack.add_named(self._done_page(), "done")
        self.stack.add_named(self._error_page(), "error")
        view = Adw.ToolbarView(content=self.stack)
        view.add_top_bar(Adw.HeaderBar())
        self.set_content(view)
        self.connect("close-request", self._closing)
        self._show_dest()
        self._look_for_missing()

    # ── Choosing ────────────────────────────────────────────────────────────

    @staticmethod
    def _button(label, clicked, *classes):
        b = Gtk.Button(label=label, valign=Gtk.Align.CENTER, css_classes=list(classes))
        b.connect("clicked", clicked)
        return b

    def _setup_page(self):
        page = Adw.PreferencesPage()

        group = Adw.PreferencesGroup(
            title="Your copy of Tetris Worlds",
            description="A disc image (.iso) of the original Xbox game, or a folder with its "
                        "files. You can also drop it on this window.")
        self.source_row = Adw.ActionRow(title="No copy chosen", subtitle_lines=6, title_lines=2,
                                        use_markup=False)
        self.source_icon = Gtk.Image(icon_name="media-optical-symbolic")
        self.source_spinner = Adw.Spinner(visible=False)
        self.source_row.add_prefix(self.source_icon)
        self.source_row.add_prefix(self.source_spinner)
        self.source_row.add_suffix(self._button("Disc Image…", self._choose_image))
        self.source_row.add_suffix(self._button("Folder…", self._choose_folder))
        group.add(self.source_row)
        page.add(group)

        group = Adw.PreferencesGroup(title="Install to")
        self.dest_row = Adw.ActionRow(subtitle_lines=6, title_lines=3, use_markup=False)
        self.dest_row.add_prefix(Gtk.Image(icon_name="folder-symbolic"))
        self.dest_row.add_suffix(self._button("Change…", self._choose_dest))
        group.add(self.dest_row)
        self.menu_row = Adw.SwitchRow(title="Add to the applications menu", active=True)
        group.add(self.menu_row)
        page.add(group)

        self.missing_group = Adw.PreferencesGroup(title="Needed first", visible=False)
        self.missing_row = Adw.ActionRow(title="Some build tools are missing", subtitle_lines=8,
                                         use_markup=False, subtitle_selectable=True)
        self.missing_row.add_prefix(Gtk.Image(icon_name="dialog-warning-symbolic",
                                              css_classes=["warning"]))
        self.missing_button = self._button("Install Them", self._install_missing)
        self.missing_row.add_suffix(self.missing_button)
        self.missing_group.add(self.missing_row)
        page.add(self.missing_group)

        group = Adw.PreferencesGroup()
        self.start_button = self._button("Install", self._start, "pill", "suggested-action")
        self.start_button.set_halign(Gtk.Align.CENTER)
        group.add(self.start_button)
        page.add(group)

        drop = Gtk.DropTarget.new(Gdk.FileList, Gdk.DragAction.COPY)
        drop.connect("drop", self._dropped)
        page.add_controller(drop)
        return page

    def _dropped(self, _target, files, _x, _y):
        paths = [f.get_path() for f in files.get_files() if f.get_path()]
        if paths:
            self.set_source(paths[0])
        return bool(paths)

    def _choose(self, title, start, method, finish, chosen, filters=None):
        dialog = Gtk.FileDialog(title=title, modal=True)
        if start and os.path.isdir(start):
            dialog.set_initial_folder(Gio.File.new_for_path(start))
        if filters:
            dialog.set_filters(filters)

        def done(d, result):
            try:
                file = getattr(d, finish)(result)
            except GLib.Error:                      # cancelled
                return
            if file and file.get_path():
                chosen(file.get_path())
        getattr(dialog, method)(self, None, done)

    def _choose_image(self, _b):
        images, everything = Gtk.FileFilter(name="Disc images"), Gtk.FileFilter(name="All files")
        for suffix in ("iso", "xiso"):
            images.add_suffix(suffix)
        everything.add_pattern("*")
        filters = Gio.ListStore.new(Gtk.FileFilter)
        filters.append(images)
        filters.append(everything)
        self._choose("Choose Your Disc Image", None, "open", "open_finish",
                     self.set_source, filters)

    def _choose_folder(self, _b):
        self._choose("Choose the Folder with the Game’s Files", None, "select_folder",
                     "select_folder_finish", self.set_source)

    def _choose_dest(self, _b):
        start = self.dest
        while not os.path.isdir(start):
            start = os.path.dirname(start)
        self._choose("Choose Where to Install", start, "select_folder", "select_folder_finish",
                     self.set_dest)

    def set_source(self, path):
        self.source = None
        self.check += 1
        number = self.check
        self._source_state("Checking…", pretty(path), busy=True)

        def done(_result, error):
            if number != self.check:                # another was chosen meanwhile
                return
            if error:
                self._source_state(os.path.basename(path), str(error),
                                   "dialog-error-symbolic", "error")
            else:
                self.source = path
                self._source_state("Tetris Worlds found", pretty(path),
                                   "object-select-symbolic", "success")
        in_thread(lambda: engine.check_source(path), done)

    def _source_state(self, title, subtitle, icon="media-optical-symbolic", style=None, busy=False):
        self.source_row.set_title(title)
        self.source_row.set_subtitle(subtitle)
        self.source_icon.set_from_icon_name(icon)
        self.source_icon.set_css_classes([style] if style else [])
        self.source_icon.set_visible(not busy)
        self.source_spinner.set_visible(busy)
        self._ready()

    def set_dest(self, path):
        self.dest = path
        self._show_dest()

    def _show_dest(self):
        self.dest_ok, updating = False, False
        try:
            path, updating = engine.destination(self.dest)
            engine.check_destination(path)
            self.dest_row.set_title(pretty(path))
            self.dest_row.set_subtitle(
                "Already installed here. It will be updated; saves and settings are kept."
                if updating else "Takes about 600 MB.")
            self.dest_ok = True
        except (engine.InstallError, OSError) as e:
            self.dest_row.set_title(pretty(self.dest))
            self.dest_row.set_subtitle(str(e))
        self.dest_row.set_css_classes([] if self.dest_ok else ["error"])
        self.start_button.set_label("Update" if updating else "Install")
        self._ready()

    def _ready(self):
        self.start_button.set_sensitive(
            bool(self.source and self.dest_ok and not self.missing and self.parts_known))

    # ── Build tools ─────────────────────────────────────────────────────────

    parts_known = False

    def _look_for_missing(self):
        in_thread(engine.missing_parts, self._show_missing)

    def _show_missing(self, missing, _error, note=""):
        self.missing, self.parts_known = missing or [], True
        command = engine.install_command(self.missing) if self.missing else None
        self.missing_group.set_visible(bool(self.missing))
        text = ", ".join(need[0] for need in self.missing) + "."
        if command:
            text += " Installing them asks for your password.\n" + " ".join(
                [os.path.basename(command[0])] + command[1:])
        else:
            text += " Install these with your system’s package manager, then start this again."
        self.missing_row.set_subtitle(note + text)
        self.missing_button.set_visible(bool(command and GLib.find_program_in_path("pkexec")))
        self.missing_button.set_sensitive(True)
        self.missing_button.set_label("Install Them")
        self._ready()

    def _install_missing(self, _b):
        command = engine.install_command(self.missing)
        self.missing_button.set_sensitive(False)
        self.missing_button.set_label("Installing…")

        def work():
            code = subprocess.run(["pkexec", *command], stdin=subprocess.DEVNULL).returncode
            return code, engine.missing_parts()

        def done(result, error):
            code, missing = result or (1, self.missing)
            self._show_missing(missing, error, "That did not work. " if code and missing else "")
        in_thread(work, done)

    # ── Installing ──────────────────────────────────────────────────────────

    def _progress_page(self):
        box = Gtk.Box(orientation=Gtk.Orientation.VERTICAL, spacing=18, valign=Gtk.Align.CENTER,
                      margin_top=24, margin_bottom=24, margin_start=24, margin_end=24)
        self.progress_title = Gtk.Label(css_classes=["title-1"])
        box.append(self.progress_title)
        steps = Gtk.ListBox(selection_mode=Gtk.SelectionMode.NONE, css_classes=["boxed-list"])
        self.steps = []
        for name in engine.STEPS:
            row = Adw.ActionRow(title=name, activatable=False)
            icon, spinner = Gtk.Image(icon_name="object-select-symbolic"), Adw.Spinner()
            icon.add_css_class("step-done")
            row.add_suffix(icon)
            row.add_suffix(spinner)
            steps.append(row)
            self.steps.append((row, icon, spinner))
        box.append(steps)
        self.bar = Gtk.ProgressBar()
        box.append(self.bar)
        self.detail = Gtk.Label(css_classes=["dim-label", "caption"], ellipsize=3)
        box.append(self.detail)
        self.cancel_button = self._button("Cancel", self._cancel, "pill")
        self.cancel_button.set_halign(Gtk.Align.CENTER)
        box.append(self.cancel_button)
        return Gtk.ScrolledWindow(hscrollbar_policy=Gtk.PolicyType.NEVER, child=Adw.Clamp(
            maximum_size=520, child=box))

    def _start(self, _b):
        try:
            self.install = engine.Install(self.source, self.dest, self.menu_row.get_active(),
                                          self._report)
        except engine.InstallError:
            self._show_dest()
            return
        self.progress_title.set_label("Updating" if self.install.updating else "Installing")
        self.cancel_button.set_sensitive(True)
        self.cancel_button.set_label("Cancel")
        self._show_progress(0, 0.0, "")
        self.stack.set_visible_child_name("progress")
        self.latest, self.queued = None, False
        in_thread(self.install.run, self._finished)

    def _report(self, *state):
        """from the installing thread, sometimes thousands of times a second"""
        self.latest = state
        if not self.queued:
            self.queued = True
            GLib.timeout_add(50, self._show_latest)

    def _show_latest(self):
        self.queued = False
        self._show_progress(*self.latest)
        return False

    def _show_progress(self, step, fraction, detail):
        for i, (row, icon, spinner) in enumerate(self.steps):
            icon.set_visible(i < step)
            spinner.set_visible(i == step)
            row.set_css_classes(["step-waiting"] if i > step else [])
        self.bar.set_fraction(fraction)
        self.detail.set_label(detail)

    def _cancel(self, _b):
        self.cancel_button.set_sensitive(False)
        self.cancel_button.set_label("Cancelling…")
        self.install.cancel()

    def _finished(self, dest, error):
        self.install = None
        if self.closing:
            self.close()
        elif isinstance(error, engine.Cancelled):
            self._show_dest()
            self.stack.set_visible_child_name("setup")
        elif error:
            self.error_page.set_description(GLib.markup_escape_text(str(error)))
            self.log_button.set_visible(error.log and os.path.exists(engine.LOG))
            self.stack.set_visible_child_name("error")
        else:
            self.installed = dest
            self.done_page.set_description(GLib.markup_escape_text(
                f"Installed in {pretty(dest)}."
                + (" You can also start it from the applications menu."
                   if self.menu_row.get_active() else "")))
            self.stack.set_visible_child_name("done")

    closing = False

    def _closing(self, _w):
        if not self.install:
            return False
        if self.closing:
            return True

        def answered(_d, answer):
            if answer == "stop":
                self.closing = True
                if self.install:
                    self._cancel(None)
                else:
                    self.close()
        updating = self.install.updating
        dialog = Adw.AlertDialog(
            heading="Stop updating?" if updating else "Stop installing?",
            body="The game stays as it was before." if updating
                 else "Nothing will be left behind in the folder you chose.")
        dialog.add_response("go-on", "Keep Going")
        dialog.add_response("stop", "Stop")
        dialog.set_response_appearance("stop", Adw.ResponseAppearance.DESTRUCTIVE)
        dialog.set_close_response("go-on")
        dialog.connect("response", answered)
        dialog.present(self)
        return True

    # ── Afterwards ──────────────────────────────────────────────────────────

    def _buttons(self, *buttons):
        box = Gtk.Box(spacing=12, halign=Gtk.Align.CENTER)
        for b in buttons:
            box.append(b)
        return box

    def _done_page(self):
        picture = Gdk.Texture.new_from_filename(os.path.join(engine.HERE, "icon.svg"))
        self.done_page = Adw.StatusPage(title="Tetris Worlds is ready", paintable=picture)
        self.play_button = self._button("Play", self._play, "pill", "suggested-action")
        self.done_page.set_child(self._buttons(
            self._button("Close", lambda _b: self.close(), "pill"), self.play_button))
        return self.done_page

    def _play(self, _b):
        try:
            subprocess.Popen(engine.play_command(self.installed), cwd=self.installed,
                             stdin=subprocess.DEVNULL, stdout=subprocess.DEVNULL,
                             stderr=subprocess.DEVNULL, start_new_session=True)
        except OSError as e:
            self.done_page.set_description(GLib.markup_escape_text(f"It did not start: {e}"))
            return
        self.close()

    def _error_page(self):
        self.error_page = Adw.StatusPage(title="That did not work",
                                         icon_name="dialog-error-symbolic")
        self.log_button = self._button("Show Log", self._show_log, "pill")
        self.error_page.set_child(self._buttons(self.log_button, self._button(
            "Back", self._back, "pill", "suggested-action")))
        return self.error_page

    def _show_log(self, _b):
        Gtk.FileLauncher.new(Gio.File.new_for_path(engine.LOG)).launch(self, None, None)

    def _back(self, _b):
        self._show_dest()
        self._look_for_missing()
        self.stack.set_visible_child_name("setup")


class App(Adw.Application):
    def __init__(self):
        super().__init__(application_id="io.github.tetrisworlds.Installer",
                         flags=Gio.ApplicationFlags.NON_UNIQUE)

    def do_activate(self):
        css = Gtk.CssProvider()
        css.load_from_string(CSS)
        Gtk.StyleContext.add_provider_for_display(
            Gdk.Display.get_default(), css, Gtk.STYLE_PROVIDER_PRIORITY_APPLICATION)
        self.window = Window(self)
        self.window.present()


if __name__ == "__main__":
    App().run([])
