#!/usr/bin/env python3
"""Build mods/disc: the game folder with the port's own menu entries.

Every file is a link to the original in game/, except fe.rcf (the menu archive),
which is written again with these changes:

  fe_main.txt     on the main menu SETTINGS in place of INFORMATION, and QUIT;
                  and the Settings screen (called "Mods" here, since the game has
                  a "Settings" screen of its own, for the story mode's rules)
  strtable.txt    its text, in every language
  storymode.p3d   the main menu's lines moved closer together, to fit five
                  and two more positions on the Settings screen, for a tenth row
  hud, live.p3d   the START button on a plain rectangle, for other pictures of it
                  (tools/make_icons.py)
  *.p3d           the shades and cables behind the menus, which end just past a
                  4:3 screen, reach past a 21:9 one

Nothing in game/ is changed. Delete mods/ to go back to the original menus.

    python3 tools/make_mods.py
"""
import os
import shutil
import struct
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
ALIGN = 0x800

# selector, label, choices, help. The names and the order of the choices are
# what src/mods.c expects.
MODS = [
    ("ModFullscreen", "FULLSCREEN", ["OFF", "ON"],
     "Fill the whole screen."),
    ("ModWidescreen", "WIDESCREEN", ["OFF", "ON"],
     "Fill a wide screen without stretching."),
    ("ModSmooth", "SMOOTHING", ["OFF", "ON"],
     "Smooth the jagged edges of shapes."),
    ("ModResolution", "RESOLUTION",
     ["640X480", "1280X720", "1280X960", "1920X1080",
      "2560X1080", "2560X1440", "3440X1440", "3840X2160"],
     "Size of the game window and its picture."),
    ("ModFrameRate", "FRAME RATE", ["30", "60", "120", "144", "UNLIMITED"],
     "The most frames drawn each second."),
    ("ModLoading", "FAST LOADING", ["ON", "OFF"],
     "Off loads at the original speed."),
    ("ModFpsCounter", "FPS COUNTER", ["OFF", "ON"],
     "Show the frame rate in the top left corner."),
    ("ModFpsSize", "FPS SIZE", ["SMALL", "MEDIUM", "LARGE"],
     "Size of the FPS counter."),
    ("ModFpsColour", "FPS COLOUR", ["RED", "BLUE", "YELLOW", "GREEN"],
     "Colour of the FPS counter."),
    ("ModButtons", "BUTTON ICONS", ["XBOX", "PLAYSTATION"],
     "Symbols shown when using a controller."),
]
# A help text covers the first two rows to the right of the choices, so the long
# choices of RESOLUTION go below those, and without the arrow they would cover.
# rows of the Settings screen: label position, value position, arrows
ROWS = [
    ("SettingsMinoLocator", "SettingsMinoLocatorONOFF", 0),
    ("SettingsNextLocator", "SettingsNextLocatorONOFF", 1),
    ("SettingsGhostLocator", "SettingsGhostLocatorONOFF", 2),
    ("SettingsHoldLocator", "SettingsHoldLocatorONOFF", 3),
    ("SettingsInfRotLocator", "SettingsInfRotLocatorONOFF", 5),
    ("SettingsBounceLocator", "SettingsBounceLocatorONOFF", 4),
    ("SettingsRumbleLocator", "SettingsRumbleLocatorONOFF", 6),
    ("SettingsVibrationLocator", "SettingsVibrationLocatorOnOff", 7),
    ("SettingsControllerLocator", "SettingsControllerLocatorONOFF", 8),
    ("ModButtonsLocator", "ModButtonsLocatorONOFF", None),
]
# The last row's positions, which the game lacks: copies of the ninth's, lower.
NEW_MARKERS = {b"SettingsControllerLocator": b"ModButtonsLocator",
               b"SettingsControllerLocatorONOFF": b"ModButtonsLocatorONOFF"}
ROW_STEP = -0.0345
# This screen's own copies of the dark block behind the settings, made wider, and of
# the box for the help text, narrower and further right. The game's Settings screen
# keeps the originals. The new names must be as long as the old ones.
COPIES = {b"SettingsColumnBlock": b"ModSettingsColBlock", b"ColumnBlockAShape": b"ModColumnBlkShape",
          b"SettingsTextBoxShape": b"ModSettingsBoxShape_"}
HELP_MARKER = b"SettingsTextBox", b"ModSettingsHelp"
BLOCK_WIDER = 0.112
HELP_X, HELP_WIDTH = 0.226, 0.21
# Main menu lines from top to bottom, by position marker. The game keeps the
# last but never uses it.
MENU_LINES = [b"StoryModeLocator", b"ArcadeModeLocator", b"InformationLocator",
              b"OptionsLocator", b"MainMenuLocator"]
MENU_X, MENU_TOP, MENU_STEP, MENU_Z = -0.008, -0.083, -0.0325, -0.006


def replace_once(text, old, new):
    if text.count(old) != 1:
        sys.exit(f"make_mods: expected exactly one {old!r}: is this the same game version?")
    return text.replace(old, new)


def mods_screen():
    out = ['AddScreen "Mods"', "{", '    camera "example1_camera"',
           '    AddLocators "Settings_locators"', '    AddLightGroup "example1_sgroot"',
           '    AddPoseAnimation "LargeBackdrop"', '    AddPoseAnimation "SettingsArrows"',
           '    AddPoseAnimation "ModSettingsColBlock"',
           '    AddTextureAnimation "pure3dSimpleShader5"',
           '    OnTransitionInStart function "HideArrows" "SettingsArrows" '
           + " ".join(f'"{i}"' for i in range(9)),
           '    OnTransitionInEnd animation "pure3dSimpleShader5" 0 240']
    out += [f'    OnTransitionInStart function "UpdateLanguageSelection" "{m[0]}"' for m in MODS]
    out += ['    AddLabel "SettingsSettingsLocator"', "    {", "        text Settings 1",
            "        TextSize 20", "    }"]
    for (name, _, choices, _), (pos, value_pos, arrows) in zip(MODS, ROWS):
        n = len(choices)
        steps = sorted({(a, b) for a in range(n) for b in ((a + 1) % n, (a - 1) % n)})
        out += [f'    AddTextSelector "{pos}" "wrap"', "    {", f'        name "{name}"',
                f"        text {name}Label 1", "        TextSize 14", "        halign left",
                f'        TextSelection "{value_pos}" '
                + " ".join(f"{name}Choice{i}" for i in range(n)),
                f'        OnHighlight function "ShowMenu" "{name}Help"',
                f'        OnHighlightOff function "HideMenu" "{name}Help"']
        if max(map(len, choices)) <= 3:
            out += [f'        OnHighlight function "ShowArrows" "SettingsArrows" "{arrows}"',
                    f'        OnHighlightOff function "HideArrows" "SettingsArrows" "{arrows}"']
        out += [f'        OnSelectionChange Single {a} {b} function "ChangeLocale" "{name}"'
                for a, b in steps]
        out += ["    }"]
    for name, *_ in MODS:
        out += [f'    AddMenu "{name}Help" "hide"', "    {",
                '        AddLocators "Settings_locators"',
                '        AddTextWindow "ModSettingsHelp" "inactive"', "        {",
                "            colour 190 190 0", f"            text {name}HelpText 1",
                "            TextSize 14", "            halign left", "        }", "    }"]
    out += ['    AddLabel "SettingsBackLocator"', "    {", "        text Back 1",
            "        halign left", "    }", "}", ""]
    return "\r\n".join(out)


def patch_script(data):
    text = data.decode("latin1")
    start = text.index('AddScreen "MainMenu"')
    end = text.index('    AddLabel "SelectLocator"', start)
    menu = text[start:end]
    menu = replace_once(menu, "text Information 1", "text Settings 1")
    menu = replace_once(menu, 'gotoscreen "Information"', 'gotoscreen "Mods"')
    menu += "\r\n".join(['    AddTextButton "MainMenuLocator"', "    {", "        text Quit 1",
                         "        TextSize 16", "        colour 192 192 192",
                         '        OnSelect function "ChangeLocale" "ModQuit"', "    }", "", ""])
    return (text[:start] + mods_screen() + "\r\n" + menu + text[end:]).encode("latin1")


def patch_strings(data):
    rows = []
    for name, label, choices, help_text in MODS:
        rows += [(name + "Label", label), (name + "HelpText", help_text)]
        rows += [(f"{name}Choice{i}", c) for i, c in enumerate(choices)]
    return data + "".join(f"{k}\t{v}\r\n" for k, v in rows).encode("utf-16-le")


def patch_markers(data):
    data = bytearray(data)
    for line, name in enumerate(MENU_LINES):
        done = 0
        at = data.find(name)
        while at >= 0:
            chunk, header = struct.unpack_from("<II", data, at - 13)
            if chunk == 0x4501:             # a locator: ends in a 4x4 matrix
                struct.pack_into("<3f", data, at - 13 + header - 16,
                                 MENU_X, MENU_TOP + line * MENU_STEP, MENU_Z)
                done += 1
            at = data.find(name, at + 1)
        if done != 1:
            sys.exit(f"make_mods: menu marker {name} found {done} times: same game version?")
    return bytes(data)


def find_group(data, wanted):
    """The top-level chunk of this kind for the Settings screen's markers."""
    at = 12
    while at < len(data):
        kind, header, total = struct.unpack_from("<III", data, at)
        if kind == wanted and data[at + 13:at + 13 + data[at + 12]].rstrip(b"\0") == b"Settings_locators":
            return at, header, total
        at += total
    sys.exit("make_mods: no Settings_locators: same game version?")


def add_markers(data):
    """Copy markers of the Settings screen within their group, under new names. A
    second list names a shape for each of them, by its number in the group."""
    at, header, total = find_group(data, 0x4500)
    group, new, child, number = bytearray(data[at:at + total]), b"", header, 0
    shapes = []
    while child < total:
        kind, head, size = struct.unpack_from("<III", group, child)
        length = group[child + 12]
        name = bytes(group[child + 13:child + 13 + length]).rstrip(b"\0")
        if name in NEW_MARKERS:
            copy = bytearray(group[child:child + size])
            copy[13:13 + length] = NEW_MARKERS[name].ljust(length, b"\0")
            y = struct.unpack_from("<f", copy, head - 12)[0]
            struct.pack_into("<f", copy, head - 12, y + ROW_STEP)
            new += copy
            shapes.append(None)
        elif name == HELP_MARKER[0]:
            copy = bytearray(group[child:child + size])
            copy[13:13 + length] = HELP_MARKER[1].ljust(length, b"\0")
            struct.pack_into("<f", copy, head - 16, HELP_X)
            new += copy
            shapes.append(b"SettingsTextBoxShape")
        number += kind == 0x4501
        child += size
    numbers = range(number, number + len(shapes))
    struct.pack_into("<I", group, header - 4, number + len(numbers))
    struct.pack_into("<I", group, 8, total + len(new))
    data = data[:at] + group + new + data[at + total:]

    at, header, total = find_group(data, 0x4512)
    group, child = bytearray(data[at:at + total]), header
    while struct.unpack_from("<I", group, child)[0] != 0x4514:
        child += struct.unpack_from("<I", group, child + 8)[0]
    _, head, size = struct.unpack_from("<III", group, child)
    first, length = child + head, struct.unpack_from("<I", group, child + head + 8)[0]
    new = b""
    for number, shape in zip(numbers, shapes):
        copy = bytearray(group[first:first + length])
        if shape:
            named = group.index(shape, child) - 13
            copy = group[named:named + struct.unpack_from("<I", group, named + 8)[0]]
            copy = bytearray(copy.replace(shape, COPIES[shape]))
        struct.pack_into("<I", copy, struct.unpack_from("<I", copy, 4)[0] - 4, number)
        new += copy
    count = struct.unpack_from("<I", group, child + 12)[0]
    struct.pack_into("<I", group, child + 12, count + len(numbers))
    struct.pack_into("<I", group, child + 8, size + len(new))
    group[child + size:child + size] = new
    struct.pack_into("<I", group, 8, total + len(new))
    data = bytearray(data[:at] + group + data[at + total:])
    struct.pack_into("<I", data, 8, len(data))
    return bytes(data)


def copy_backing(data):
    """Everything in COPIES again under its new name, right after the original."""
    out, at = bytearray(data[:12]), 12
    while at < len(data):
        total = struct.unpack_from("<I", data, at + 8)[0]
        chunk = data[at:at + total]
        out += chunk
        at += total
        if struct.unpack_from("<I", chunk)[0] == 0x4500 and b"Settings_locators" in chunk[:40]:
            continue
        if any(old in chunk for old in COPIES) and b"Settings_locators" not in chunk:
            for old, new in COPIES.items():
                chunk = chunk.replace(old, new)
            chunk = bytearray(chunk)
            if struct.unpack_from("<I", chunk)[0] == 0x10000:
                resize_backing(chunk)
            out += chunk
    struct.pack_into("<I", out, 8, len(out))
    return bytes(out)


def resize_backing(mesh):
    """mesh: a chunk with one rectangle"""
    def moved(x, low, high):
        if COPIES[b"ColumnBlockAShape"] in mesh:
            return x + BLOCK_WIDER if x > (low + high) / 2 else x
        return x * HELP_WIDTH / (high - low)

    def walk(at, end):
        nonlocal places
        while at + 12 <= end:
            kind, header, total = struct.unpack_from("<III", mesh, at)
            if kind == 0x10003:                         # the corners of its bounds
                places += [at + 12, at + 24]
            elif kind == 0x10012:
                places += range(at + 24, at + 24 + struct.unpack_from("<I", mesh, at + 20)[0], 24)
            else:
                walk(at + header, at + total)
            at += total

    places = []
    walk(struct.unpack_from("<I", mesh, 4)[0], len(mesh))
    xs = [struct.unpack_from("<f", mesh, p)[0] for p in places]
    for p, x in zip(places, xs):
        struct.pack_into("<f", mesh, p, moved(x, min(xs), max(xs)))


def flatten_start(data):
    """The START button is drawn on a shape cut out around it. Make that a
    rectangle, and its material see-through."""
    data = bytearray(data)
    found, done = set(), []

    def name_at(at):
        return bytes(data[at + 1:at + 1 + data[at]]).split(b"\0")[0]

    def walk(at, end, shader, mesh):
        while at + 12 <= end:
            kind, header, total = struct.unpack_from("<III", data, at)
            if header < 12 or total < header:
                return
            if kind == 0x11000:
                shader = name_at(at + 12)
            elif kind == 0x11002 and data[at + 12:at + 16] == b"TEX\0" and b"start4" in name_at(at + 16):
                found.add(shader)
            elif kind == 0x11003 and data[at + 12:at + 16] == b"BLMD" and shader in found:
                struct.pack_into("<I", data, at + 16, 1)
            elif kind == 0x10002:
                mesh = name_at(at + 16) in found
            elif kind == 0x10012 and mesh:
                size = struct.unpack_from("<I", data, at + 20)[0]
                rows = [struct.unpack_from("<3fI2f", data, at + 24 + i) for i in range(0, size, 24)]
                x0, x1 = min(r[0] for r in rows), max(r[0] for r in rows)
                y0, y1 = min(r[1] for r in rows), max(r[1] for r in rows)
                u0, u1 = min(r[4] for r in rows), max(r[4] for r in rows)
                v0, v1 = min(r[5] for r in rows), max(r[5] for r in rows)
                for i, (x, y, u, v) in enumerate(((x0, y0, u0, v0), (x1, y0, u1, v0),
                                                  (x1, y1, u1, v1), (x0, y1, u0, v1))):
                    struct.pack_into("<3fI2f", data, at + 24 + 24 * i, x, y, rows[0][2], rows[0][3], u, v)
                done.append(rows)
            elif kind == 0x10013 and mesh:
                size = struct.unpack_from("<I", data, at + 20)[0]
                a, b, c = (done[-1][i] for i in struct.unpack_from("<3H", data, at + 24))
                left = (b[0] - a[0]) * (c[1] - a[1]) - (c[0] - a[0]) * (b[1] - a[1]) > 0
                quad = (0, 1, 2, 0, 2, 3) if left else (0, 2, 1, 0, 3, 2)
                struct.pack_into(f"<{size // 2}H", data, at + 24, *quad, *[0] * (size // 2 - 6))
            walk(at + header, at + total, shader, mesh)
            at += total

    walk(12, len(data), b"", False)
    return bytes(data)


# The shades that darken what is behind a menu: black, across the whole screen.
SHADES = ("BackdropTShape1", "BackdropShape5", "LBackdropShape5", "GreenBackShape5",
          "PlaneDarkShape")
# The cables that hold a panel, by the side they leave the screen on.
CABLES = {"polySurfaceShape1": 1, "polySurfaceShape2": 1}
for _name, _side in (("10", -1), ("11", -1), ("51", -1), ("13", 1), ("14", 1), ("52", 1)):
    for _kind in ("BackdropShape", "LBackdropShape", "GreenBackShape"):
        CABLES[_kind + _name] = _side


def widen_models(data):
    """Move the outer ends of the shades and cables one screen further out."""
    data = bytearray(data)

    def name_at(at):
        return data[at + 1:at + 1 + data[at]].split(b"\0")[0].decode("latin-1")

    def ends(at, count, side):
        """at: vertices of 24 bytes that begin with x, y, z"""
        xs = [struct.unpack_from("<f", data, at + 24 * i)[0] for i in range(count)]
        edge = max(x * side for x in xs)
        for i, x in enumerate(xs):
            if x * side > edge - 0.003:
                struct.pack_into("<f", data, at + 24 * i, x + side)

    def walk(at, end, mesh, count):
        while at + 12 <= end:
            kind, header, total = struct.unpack_from("<III", data, at)
            if header < 12 or total < header:
                return
            if kind in (0x10000, 0x10001):
                mesh = name_at(at + 12)
            elif kind == 0x10002:       # name of the shader, two words, vertices
                count = struct.unpack_from("<I", data, at + 17 + data[at + 16] + 8)[0]
            elif kind == 0x10012 and mesh in SHADES + tuple(CABLES):
                if struct.unpack_from("<I", data, at + 20)[0] == count * 24:
                    for side in (-1, 1) if mesh in SHADES else (CABLES[mesh],):
                        ends(at + 24, count, side)
            walk(at + header, at + total, mesh, count)
            at += total

    walk(12, len(data), "", 0)
    return bytes(data)


def archive_index(data):
    """name, place of the entry in the table, offset and length of every file"""
    table = struct.unpack_from("<I", data, 0x24)[0]
    count, names = struct.unpack_from("<II", data, table)
    entries = [struct.unpack_from("<III", data, table + 16 + 12 * i) for i in range(count)]
    at = names + 8
    for i in sorted(range(count), key=lambda i: entries[i][1]):     # names are in file order
        size = struct.unpack_from("<I", data, at)[0]
        name = data[at + 4:at + 4 + size].rstrip(b"\0").decode("latin1").lower()
        at += 4 + size + 4
        yield name, table + 16 + 12 * i, entries[i][1], entries[i][2]


def archive_files(data):
    for name, _, offset, length in archive_index(data):
        yield name, data[offset:offset + length]


def patch_archive(data):
    out, patched, count = bytearray(data), 0, 0
    for name, entry, offset, length in archive_index(data):
        count += 1
        body = data[offset:offset + length]
        if name.endswith("fe_main.txt"):
            body = patch_script(body)
        elif name.endswith("strtable.txt"):
            body = patch_strings(body)
        elif name.endswith(".p3d"):
            body = widen_models(body)
            if name.endswith("storymode.p3d"):
                body = copy_backing(add_markers(patch_markers(body)))
            if name.endswith(("hud.p3d", "live.p3d")):
                body = flatten_start(body)
            if body == data[offset:offset + length]:
                continue
        else:
            continue
        out += bytes(-len(out) % ALIGN)     # the new copy goes at the end
        struct.pack_into("<II", out, entry + 4, len(out), len(body))
        out += body
        patched += 1
    out += bytes(-len(out) % ALIGN)
    print(f"make_mods: {patched} of {count} files in fe.rcf changed")
    return bytes(out)


def main():
    game = os.path.join(ROOT, "game")
    new, disc = os.path.join(ROOT, "mods", "disc.new"), os.path.join(ROOT, "mods", "disc")
    with open(os.path.join(game, "fe.rcf"), "rb") as f:
        archive = patch_archive(f.read())
    shutil.rmtree(new, ignore_errors=True)
    os.makedirs(new)
    for name in os.listdir(game):
        if name.lower() != "fe.rcf":
            os.symlink(os.path.join("..", "..", "game", name), os.path.join(new, name))
    with open(os.path.join(new, "fe.rcf"), "wb") as f:
        f.write(archive)
    shutil.rmtree(disc, ignore_errors=True)
    os.rename(new, disc)
    print("make_mods: wrote mods/disc")


if __name__ == "__main__":
    main()
