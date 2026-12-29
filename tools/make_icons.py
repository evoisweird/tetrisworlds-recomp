#!/usr/bin/env python3
"""Draw mods/icons.bin: keyboard and PlayStation pictures for the game's buttons.

The game's own button pictures are found in fe.rcf and known by a checksum;
src/icons.c shows one of these in their place, by what the player is using.
Needs Pillow (python3-pillow).

    python3 tools/make_icons.py [folder for previews]

icons.bin, little endian: "TWIC", count; then for each picture
    checksum and size of the game's picture, style, width, height, pixels
with the pixels as the game keeps its own: bottom row first, B G R A.
"""
import io
import os
import struct
import sys

from PIL import Image, ImageDraw, ImageFont

import make_mods

XBOX, PLAYSTATION, KEYBOARD = range(3)      # as in src/icons.c
SS = 4                                      # drawn this much larger, then reduced
FONTS = ["/usr/share/fonts/open-sans/OpenSans-Bold.ttf",
         "/usr/share/fonts/liberation-sans-fonts/LiberationSans-Bold.ttf",
         "/usr/share/fonts/truetype/dejavu/DejaVuSans-Bold.ttf", "DejaVuSans-Bold.ttf",
         "C:/Windows/Fonts/segoeuib.ttf", "C:/Windows/Fonts/arialbd.ttf"]

GREEN, RED, BLUE, PINK = (70, 214, 150), (255, 84, 84), (130, 172, 255), (240, 140, 210)
SYMBOLS = {"cross": BLUE, "circle": RED, "square": PINK, "triangle": GREEN}


def font(size):
    for name in FONTS:
        try:
            return ImageFont.truetype(name, size)
        except OSError:
            pass
    return ImageFont.load_default(size)     # Pillow's own


class Canvas:
    """A transparent picture drawn on in its own pixels, SS times larger inside."""
    def __init__(self, w, h):
        self.size = w, h
        self.image = Image.new("RGBA", (w * SS, h * SS), (0, 0, 0, 0))

    def paint(self, draw_mask, fill):
        """fill: a colour, or (top, bottom) for a gradient over the mask's box"""
        mask = Image.new("L", self.image.size, 0)
        draw_mask(ImageDraw.Draw(mask))
        box = mask.getbbox()
        if not box:
            return
        if isinstance(fill[0], tuple):
            ramp = Image.linear_gradient("L").resize((box[2] - box[0], box[3] - box[1]))
            part = Image.composite(Image.new("RGB", ramp.size, fill[1]),
                                   Image.new("RGB", ramp.size, fill[0]), ramp)
        else:
            part = Image.new("RGB", (box[2] - box[0], box[3] - box[1]), fill)
        layer = Image.new("RGBA", self.image.size, (0, 0, 0, 0))
        layer.paste(part, box[:2])
        layer.putalpha(mask)
        self.image.alpha_composite(layer)

    def ellipse(self, x, y, rx, ry, fill):
        self.paint(lambda d: d.ellipse([(x - rx) * SS, (y - ry) * SS, (x + rx) * SS, (y + ry) * SS],
                                       fill=255), fill)

    def box(self, x0, y0, x1, y1, r, fill):
        self.paint(lambda d: d.rounded_rectangle([x0 * SS, y0 * SS, x1 * SS, y1 * SS], r * SS,
                                                 fill=255), fill)

    def polygon(self, points, fill):
        self.paint(lambda d: d.polygon([(x * SS, y * SS) for x, y in points], fill=255), fill)

    def line(self, points, width, fill):
        def draw(d):
            p = [(x * SS, y * SS) for x, y in points]
            d.line(p, fill=255, width=round(width * SS), joint="curve")
            for x, y in p:
                r = width * SS / 2
                d.ellipse([x - r, y - r, x + r, y + r], fill=255)
        self.paint(draw, fill)

    def ring(self, x, y, r, width, fill):
        self.paint(lambda d: d.ellipse([(x - r) * SS, (y - r) * SS, (x + r) * SS, (y + r) * SS],
                                       outline=255, width=round(width * SS)), fill)

    def text(self, x, y, text, height, max_width, fill):
        """capitals `height` high, centred on x, y"""
        f = font(200)
        box = f.getbbox(text)
        size = 200 * height * SS / (box[3] - box[1])
        size = min(size, 200 * max_width * SS / (box[2] - box[0]))
        f = font(max(1, round(size)))
        box = f.getbbox(text)
        self.paint(lambda d: d.text((x * SS - (box[0] + box[2]) / 2, y * SS - (box[1] + box[3]) / 2),
                                    text, font=f, fill=255), fill)

    def done(self, w=None, h=None):
        """reduced, with the colours of the edges kept out of the transparent part"""
        size = (w or self.size[0], h or self.size[1])
        small = self.image.convert("RGBa").resize(size, Image.LANCZOS)
        return small.convert("RGBA")


def symbol(c, name, x, y, r, width):
    colour = SYMBOLS[name]
    if name == "cross":
        k = r * 0.74
        c.line([(x - k, y - k), (x + k, y + k)], width, colour)
        c.line([(x + k, y - k), (x - k, y + k)], width, colour)
    elif name == "circle":
        c.ring(x, y, r * 0.95 + width / 2, width, colour)
    elif name == "square":
        k = r * 0.78
        c.line([(x - k, y - k), (x + k, y - k), (x + k, y + k), (x - k, y + k), (x - k, y - k)],
               width, colour)
    else:
        top, side, low = y - r * 1.02, r * 0.98, y + r * 0.68
        c.line([(x, top), (x + side, low), (x - side, low), (x, top)], width, colour)


def ball(c, x, y, r):
    c.ellipse(x, y, r, r, ((120, 124, 136), (12, 12, 16)))
    c.ellipse(x, y, r * 0.93, r * 0.93, ((74, 77, 88), (30, 31, 37)))


def key(c, x0, y0, x1, y1, text=None, arrow=None):
    """a key cap; its top is a little smaller than its base, and higher"""
    h, w = y1 - y0, x1 - x0
    edge = min(w, h) * 0.09
    r = min(w, h) * 0.2
    c.box(x0, y0, x1, y1, r, ((150, 153, 163), (66, 68, 76)))
    top = (x0 + edge, y0 + edge * 0.6, x1 - edge, y1 - edge * 2)
    c.box(*top, r * 0.8, ((250, 250, 252), (206, 208, 216)))
    x, y = (top[0] + top[2]) / 2, (top[1] + top[3]) / 2
    if text:
        c.text(x, y, text, (top[3] - top[1]) * 0.6, (top[2] - top[0]) * 0.84, (24, 24, 32))
    if arrow:
        k = (top[2] - top[0]) * 0.29
        dx, dy = arrow
        c.polygon([(x + dx * k, y + dy * k),
                   (x - dx * k * 0.8 + dy * k, y - dy * k * 0.8 + dx * k),
                   (x - dx * k * 0.8 - dy * k, y - dy * k * 0.8 - dx * k)], (24, 24, 32))


# The game's round buttons fill this much of their square picture.
def round_button(name):
    c = Canvas(128, 128)
    ball(c, 66, 62, 51)
    symbol(c, name, 66, 63 if name != "triangle" else 65, 25, 9.5)
    return c.done()


def key_button(letter):
    c = Canvas(128, 128)
    key(c, 15, 11, 117, 113, letter)
    return c.done()


# START: only the box (105, 24) to (403, 241) of a 512 x 256 picture is shown.
def start_key():
    c = Canvas(512, 256)
    key(c, 107, 78, 401, 239, "ENTER")
    return c.done()


def start_playstation():
    c = Canvas(512, 256)
    c.text(254, 58, "START", 56, 280, (214, 216, 224))
    c.box(134, 116, 374, 234, 59, ((120, 124, 136), (12, 12, 16)))
    c.box(141, 123, 367, 227, 52, ((74, 77, 88), (30, 31, 37)))
    c.polygon([(222, 142), (222, 208), (300, 175)], (214, 216, 224))
    return c.done()


def start_xbox(own):
    """The game's own: its black surround, cut off by the shape it was drawn on,
    has to be transparent now that it is drawn on a rectangle."""
    own = own.convert("RGB")
    marked = own.convert("L").point(lambda v: 255 if v > 40 else 0).convert("L")
    for corner in ((0, 0), (own.width - 1, 0), (0, own.height - 1), (own.width - 1, own.height - 1)):
        ImageDraw.floodfill(marked, corner, 128)
    alpha = marked.point(lambda v: 0 if v == 128 else 255)
    size = own.width * 8, own.height * 8
    out = own.resize(size, Image.BICUBIC).convert("RGBA")
    out.putalpha(alpha.resize(size, Image.BICUBIC))
    return out


# The controller pictures. The screen squeezes them: a square picture is shown
# 1.28 times as wide as it is high. The lines on top of them lead to these places,
# here in a picture 1024 x 800.
STICK, PAD, START = (216, 261), (360, 440), (178, 426)
TOP, RIGHT, LEFT, BOTTOM = (794, 172), (868, 250), (718, 250), (794, 330)
TRIGGERS = 332, 700


def curve(points, steps=12):
    """a closed smooth line through the points"""
    out, n = [], len(points)
    for i in range(n):
        p0, p1, p2, p3 = (points[(i + k - 1) % n] for k in range(4))
        for s in range(steps):
            t = s / steps
            out.append(tuple(0.5 * (2 * b + (c - a) * t + (2 * a - 5 * b + 4 * c - d) * t * t
                                    + (3 * b - a - 3 * c + d) * t ** 3)
                             for a, b, c, d in zip(p0, p1, p2, p3)))
    return out


def playstation_pad():
    c = Canvas(1024, 800)
    mid = 508
    left = [(400, 66), (290, 62), (170, 70), (100, 130), (58, 260), (24, 430), (10, 610),
            (34, 742), (104, 784), (176, 730), (240, 610), (310, 556), (410, 540)]
    outline = curve(left + [(2 * mid - x, y) for x, y in reversed(left)])
    for x in TRIGGERS:
        c.box(x - 84, 12, x + 84, 110, 30, ((96, 98, 108), (40, 41, 48)))
    c.polygon(outline, ((104, 107, 118), (34, 35, 41)))
    inner = [(mid + (x - mid) * 0.985, 400 + (y - 400) * 0.98) for x, y in outline]
    c.polygon(inner, ((66, 68, 77), (28, 29, 34)))
    c.box(mid - 118, 78, mid + 118, 226, 18, ((98, 101, 112), (62, 64, 73)))
    c.box(mid - 114, 82, mid + 114, 222, 15, ((46, 47, 55), (38, 39, 46)))
    x, y = STICK
    for dx, dy in ((0, -1), (0, 1), (-1, 0), (1, 0)):
        def at(along, across):
            return x + dx * along + dy * across, y + dy * along + dx * across
        c.polygon([at(14, 0), at(36, 24), at(80, 24), at(80, -24), at(36, -24)], (128, 131, 143))
        c.polygon([at(20, 0), at(39, 19), at(75, 19), at(75, -19), at(39, -19)], (22, 22, 27))
    for x, y in (PAD, (2 * mid - PAD[0], PAD[1])):
        c.ellipse(x, y, 82, 82, (20, 20, 25))
        c.ellipse(x, y, 70, 70, ((112, 115, 127), (30, 31, 37)))
        c.ellipse(x, y, 56, 56, ((44, 45, 53), (62, 64, 73)))
    x, y = START
    c.box(x - 32, y - 20, x + 32, y + 20, 20, (128, 131, 143))
    c.box(x - 28, y - 16, x + 28, y + 16, 16, (22, 22, 27))
    c.polygon([(x - 8, y - 10), (x - 8, y + 10), (x + 12, y)], (214, 216, 224))
    for (x, y), name in ((TOP, "triangle"), (RIGHT, "circle"), (LEFT, "square"), (BOTTOM, "cross")):
        ball(c, x, y, 38)
        symbol(c, name, x, y + (2 if name == "triangle" else 0), 17, 7)
    return c


def keyboard_pad():
    c = Canvas(1024, 800)

    def cap(x, y, text=None, arrow=None, w=68, h=68):
        key(c, x - w / 2, y - h / 2, x + w / 2, y + h / 2, text, arrow)

    for x, text in zip(TRIGGERS, "13"):
        cap(x, 50, text, w=76, h=76)
    x, y = STICK
    cap(x, y - 36, "W")
    for i, text in enumerate("ASD"):
        cap(x + (i - 1) * 72, y + 36, text)
    x, y = PAD
    cap(x, y - 36, arrow=(0, -1))
    for i, arrow in enumerate(((-1, 0), (0, 1), (1, 0))):
        cap(x + (i - 1) * 72, y + 36, arrow=arrow)
    cap(142, 426, "ENTER", w=136)
    for (x, y), text in ((TOP, "V"), (RIGHT, "X"), (LEFT, "C"), (BOTTOM, "Z")):
        cap(x, y, text, w=72, h=72)
    return c


def small(pad):
    """The other screens' controller is the same with a margin, 256 x 256."""
    out = Image.new("RGBA", (512, 512), (0, 0, 0, 0))
    part = pad.done(426, 426)
    out.paste(part, (43, 42))
    return out


def checksum(image):
    v = 2166136261                          # FNV-1a, over the bytes B G R A
    for b in image.transpose(Image.FLIP_TOP_BOTTOM).tobytes("raw", "BGRA"):
        v = (v ^ b) * 16777619 & 0xFFFFFFFF
    return v


def game_pictures():
    """name: picture, of every image in the menu archive"""
    out = {}

    def walk(data, at, end):
        while at + 12 <= end:
            kind, header, total = struct.unpack_from("<III", data, at)
            if header < 12 or total < header:
                return
            if kind == 0x19000:
                name = data[at + 13:at + 13 + data[at + 12]].split(b"\0")[0].decode("latin1")
                png = data.find(b"\x89PNG", at, at + total)
                if png > 0:
                    out[name] = data[png:at + total]
            else:
                walk(data, at + header, at + total)
            at += total

    with open(os.path.join(make_mods.ROOT, "game", "fe.rcf"), "rb") as f:
        for name, body in make_mods.archive_files(f.read()):
            if name.endswith(".p3d"):
                walk(body, 12, len(body))
    return out


def main():
    game = {name: Image.open(io.BytesIO(png)).convert("RGBA")
            for name, png in game_pictures().items()
            if name in ("Abutton.tga", "Bbutton.tga", "Xbutton.tga", "Ybutton.tga", "start4.bmp",
                        "Controller3.tga", "controllersmall.tga")}
    pads = {PLAYSTATION: playstation_pad(), KEYBOARD: keyboard_pad()}
    made = [("start4.bmp", XBOX, start_xbox(game["start4.bmp"])),
            ("start4.bmp", PLAYSTATION, start_playstation()), ("start4.bmp", KEYBOARD, start_key())]
    for name, shape, letter in (("Abutton.tga", "cross", "Z"), ("Bbutton.tga", "circle", "X"),
                                ("Xbutton.tga", "square", "C"), ("Ybutton.tga", "triangle", "V")):
        made += [(name, PLAYSTATION, round_button(shape)), (name, KEYBOARD, key_button(letter))]
    for style, pad in pads.items():
        made += [("Controller3.tga", style, pad.done(1024, 1024)),
                 ("controllersmall.tga", style, small(pad))]
    path = os.path.join(make_mods.ROOT, "mods", "icons.bin")
    os.makedirs(os.path.dirname(path), exist_ok=True)
    with open(path + ".new", "wb") as f:
        f.write(struct.pack("<4sI", b"TWIC", len(made)))
        for name, style, image in made:
            own = game[name]
            f.write(struct.pack("<6I", checksum(own), own.width, own.height, style, *image.size))
            f.write(image.transpose(Image.FLIP_TOP_BOTTOM).tobytes("raw", "BGRA"))
            if len(sys.argv) > 1:
                image.save(os.path.join(sys.argv[1], f"{name.split('.')[0]}-{style}.png"))
    os.replace(path + ".new", path)
    print(f"make_icons: wrote {len(made)} pictures to mods/icons.bin")


main()
