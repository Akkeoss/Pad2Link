#!/usr/bin/env python3
"""Generate Pad2Link's own line drawing of the Switch 2 Pro Controller, seen from the front.

Run in WSL/Linux from anywhere:
    python3 tools/controller/build_controller_svg.py [--preview FILE.png]
Outputs assets/controller/s2pro_front.svg. --preview also renders it as a PNG (needs
rsvg-convert). Needs Pillow and the Ubuntu font
(fonts-ubuntu) for the emblem's letters. The generated files are committed: building Pad2Link
never needs this script.

Style of Steam's controller screens (thin grey lines on a dark blue-black, rings around the
sticks, the shoulder buttons along the top), drawn by us: Steam's Pro Controller screen was the
reference for the style, the positions were measured on the product's front photo (C button,
the face plate, the outline). No image is copied: every curve is built here from measured points.
The buttons that cannot be seen from the front (ZL, ZR, GL, GR) are shown by the UI next to it.

Units are millimetres. The UI reads the files with nanosvg, which has no text and no
CSS: letters are stroked paths and every style is a presentation attribute. Element ids:
  body                       the outline; panel: the face plate
  btn_<name>                 a button: a b x y minus plus capture home c l r
  btn_<name>.glyph           the symbol on it
  dpad, dpad_<dir>           the cross outline, and one shape per direction (up down left right)
  dpad_<dir>.glyph           the arrow on a direction
  stick_l, stick_r           the stick caps (they move); stick_<s>.glyph: the cap's inner ring;
                             stick_<s>.well, stick_<s>.rim: the rings around them
  emblem                     our mark in the centre of the front, where the real controller has
                             its maker's logo (not reproduced): Pad2Link's pictogram, 2, PRO CONTROLLER
"""
from __future__ import annotations

import argparse
import pathlib
import shutil
import subprocess
import sys
import tempfile

ROOT = pathlib.Path(__file__).resolve().parents[2]
OUT = ROOT / "assets" / "controller"

WIDTH, HEIGHT = 148.0, 106.0  # mm (the drawing's box; the controller measures 148 x 105)
CX = WIDTH / 2

# Colours of the default (dark) theme, like Steam's controller screen: the outline, the buttons
# and the emblem stand out in a light colour, the face plate and the outer rings stay grey.
BRIGHT = "#E2E6EA"      # the outline, the buttons, the sticks, the emblem
LINE = "#67707B"        # the face plate, the rings around the sticks and in HOME
BACKGROUND = "#0D131B"  # inside the drawing (the page's colour)
LIT = "#3A7BD5"         # (UI) a pressed button

# The front was laid out on a 1000-unit wide grid (the controller's width); MM converts.
MM = WIDTH / 1000.0


def u(x: float, y: float) -> tuple[float, float]:
    """Grid units to millimetres."""
    return (x * MM, y * MM)


def f(v: float) -> str:
    return f"{v:.2f}".rstrip("0").rstrip(".")


def pts(points) -> str:
    return " ".join(f"{f(x)},{f(y)}" for x, y in points)


# --- curves --------------------------------------------------------------------------------------
def catmull(points, closed: bool) -> str:
    """A smooth path through `points` (Catmull-Rom curve as cubic Beziers)."""
    n = len(points)
    d = [f"M{f(points[0][0])} {f(points[0][1])}"]
    last = n if closed else n - 1
    for i in range(last):
        p0 = points[i - 1] if (closed or i > 0) else points[i]
        p1, p2 = points[i], points[(i + 1) % n]
        p3 = points[(i + 2) % n] if (closed or i + 2 < n) else p2
        c1 = (p1[0] + (p2[0] - p0[0]) / 6, p1[1] + (p2[1] - p0[1]) / 6)
        c2 = (p2[0] - (p3[0] - p1[0]) / 6, p2[1] - (p3[1] - p1[1]) / 6)
        d.append(f"C{f(c1[0])} {f(c1[1])} {f(c2[0])} {f(c2[1])} {f(p2[0])} {f(p2[1])}")
    if closed:
        d.append("Z")
    return " ".join(d)


def catmull_segments(points) -> list[str]:
    """The cubic segments of an open Catmull-Rom curve through `points` (no moveto)."""
    out = []
    n = len(points)
    for i in range(n - 1):
        p0 = points[i - 1] if i > 0 else points[i]
        p1, p2 = points[i], points[i + 1]
        p3 = points[i + 2] if i + 2 < n else p2
        c1 = (p1[0] + (p2[0] - p0[0]) / 6, p1[1] + (p2[1] - p0[1]) / 6)
        c2 = (p2[0] - (p3[0] - p1[0]) / 6, p2[1] - (p3[1] - p1[1]) / 6)
        out.append(f"C{f(c1[0])} {f(c1[1])} {f(c2[0])} {f(c2[1])} {f(p2[0])} {f(p2[1])}")
    return out


def crescent(upper, lower) -> str:
    """A closed shape between two curves sharing their ends (pointed tips): `upper` from A to B,
    `lower` from B back to A."""
    return " ".join([f"M{f(upper[0][0])} {f(upper[0][1])}", *catmull_segments(upper), *catmull_segments(lower), "Z"])


def mirror(points):
    return [(WIDTH - x, y) for x, y in points]



# --- stroke font (height 1, origin top-left), for letters on buttons ---------------------------
# Commands: ("M", x, y), ("L", x, y), ("A", r, large, sweep, x, y).
FONT = {
    "A": (0.80, [("M", 0, 1), ("L", 0.4, 0), ("L", 0.8, 1), ("M", 0.15, 0.62), ("L", 0.65, 0.62)]),
    # The top bowl narrower than the bottom one, joined a little above the middle (as type does).
    "B": (0.64, [("M", 0, 1), ("L", 0, 0), ("L", 0.30, 0), ("A", 0.23, 0, 1, 0.30, 0.46), ("L", 0, 0.46),
                 ("M", 0.30, 0.46), ("L", 0.34, 0.46), ("A", 0.27, 0, 1, 0.34, 1), ("L", 0, 1)]),
    "X": (0.74, [("M", 0, 0), ("L", 0.74, 1), ("M", 0.74, 0), ("L", 0, 1)]),
    "Y": (0.78, [("M", 0, 0), ("L", 0.39, 0.5), ("L", 0.78, 0), ("M", 0.39, 0.5), ("L", 0.39, 1)]),
    "C": (0.72, [("M", 0.72, 0.18), ("A", 0.5, 1, 0, 0.72, 0.82)]),
}
LETTER_GAP = 0.24


def text_path(text: str, centre: tuple[float, float], height: float) -> str:
    """The letters of `text` as one path, centred on `centre`, `height` mm tall."""
    width = sum(FONT[c][0] for c in text) + LETTER_GAP * (len(text) - 1)
    x0 = centre[0] - width * height / 2
    y0 = centre[1] - height / 2
    out = []
    pen = 0.0
    for c in text:
        w, cmds = FONT[c]
        for cmd in cmds:
            if cmd[0] in "ML":
                out.append(f"{cmd[0]}{f(x0 + (pen + cmd[1]) * height)} {f(y0 + cmd[2] * height)}")
            else:
                _, r, large, sweep, x, y = cmd
                out.append(f"A{f(r * height)} {f(r * height)} 0 {large} {sweep} "
                           f"{f(x0 + (pen + x) * height)} {f(y0 + y * height)}")
        pen += w + LETTER_GAP
    return " ".join(out)


# --- SVG elements ----------------------------------------------------------------------------------
OUTLINE, THICK, MEDIUM, THIN, HAIR = 1.0, 0.62, 0.42, 0.3, 0.17  # stroke widths, mm


def line(width: float, colour: str = BRIGHT) -> str:
    return f'fill="none" stroke="{colour}" stroke-width="{f(width)}" stroke-linecap="round" stroke-linejoin="round"'


def shape(width: float) -> str:
    """A button or a body: filled with the background, so that the UI can light it up."""
    return f'fill="{BACKGROUND}" stroke="{BRIGHT}" stroke-width="{f(width)}" stroke-linejoin="round"'


def solid() -> str:
    return f'fill="{BRIGHT}"'


def circle(id_: str, c, r: float, attrs: str) -> str:
    return f'<circle id="{id_}" cx="{f(c[0])}" cy="{f(c[1])}" r="{f(r)}" {attrs}/>'


def rrect(id_: str, c, w: float, h: float, r: float, attrs: str, angle: float = 0.0) -> str:
    rot = f' transform="rotate({f(angle)} {f(c[0])} {f(c[1])})"' if angle else ""
    return (f'<rect id="{id_}" x="{f(c[0] - w / 2)}" y="{f(c[1] - h / 2)}" width="{f(w)}" height="{f(h)}" '
            f'rx="{f(r)}" {attrs}{rot}/>')


def path(id_: str, d: str, attrs: str) -> str:
    return f'<path id="{id_}" d="{d}" {attrs}/>'


FRAME = 0.6  # mm around the drawing's box: the outline reaches the box, its stroke must not be cut
assert FRAME >= OUTLINE / 2


def svg(width: float, height: float, title: str, body: list[str]) -> str:
    w, h = width + 2 * FRAME, height + 2 * FRAME
    return "\n".join([
        f'<svg xmlns="http://www.w3.org/2000/svg" viewBox="{f(-FRAME)} {f(-FRAME)} {f(w)} {f(h)}" '
        f'width="{f(w)}mm" height="{f(h)}mm">',
        f"  <title>{title}</title>",
        *("  " + item for item in body),
        "</svg>",
        "",
    ])


# --- front ----------------------------------------------------------------------------------------
# Measured on the controller seen from the front, in grid units (1000 = its width). Left half of
# the outline from the top centre round the left grip to the centre of the arch between the
# grips; the right half is its mirror image.
OUTLINE_LEFT = [
    (500, 13), (420, 14), (360, 15), (348, 14),                        # top edge
    (330, 8), (310, 2), (290, 0.5), (270, 2), (250, 4.5), (230, 7.5),  # over the L button
    (210, 11), (190, 17), (170, 25), (150, 38), (130, 54), (115, 72), (106, 88),
    (97, 100), (84, 120), (77, 140), (71, 160), (66, 180), (62, 200),  # side
    (53, 240), (45, 280), (38, 320), (31, 360), (24, 400), (17, 440), (11, 480), (5, 520),
    (1, 560), (0.5, 590), (3, 625), (10, 652), (24, 677), (45, 697),   # round end of the grip
    (72, 710), (100, 714), (125, 708), (150, 688),
    (170, 664), (186, 640), (206, 600), (226, 560), (243, 530),        # inner edge of the grip
    (255, 513), (268, 506), (300, 505), (400, 505), (500, 505),        # arch
]
L_BUTTON_UPPER = OUTLINE_LEFT[3:17]     # the L button follows the outline...
L_BUTTON_LOWER = [(106, 88), (125, 74), (150, 60), (178, 49), (210, 39), (245, 31), (280, 25),
                  (315, 19), (348, 14)]  # ...down to this edge
# The face plate: from the outline at the L button's lower end, down the side and round to the
# bottom (a U, open at the top like the real one: under L and R, and between them, the edge is the
# outline alone). It starts at the inner edge of the outline's stroke, not over it (0.7 mm from
# the outline's centre line, more than half the outline plus half the plate's line).
PANEL_LEFT = [(104.4, 99), (100, 130), (96, 170), (96, 205), (101, 250), (112, 296),
              (125, 340), (142, 379), (160, 405), (178, 426), (207, 455), (230, 468), (252, 474),
              (300, 477), (400, 477), (500, 477)]

STICK_L, STICK_R = (231, 216), (621, 360)
STICK_RINGS = (86, 66)           # thin rings around the stick
STICK_CAP, STICK_INNER = 58, 43  # the cap and its inner ring
DPAD = (355, 358)
DPAD_ARM, DPAD_HALF, DPAD_CORNER = 72, 23, 9
ABXY = (760.5, 216)
ABXY_DX, ABXY_DY, ABXY_R = 80.5, 69.5, 37
MINUS, PLUS, SMALL_R = (381, 139), (621.5, 139), 21
CAPTURE, SQUARE, SQUARE_R = (440, 217.5), 40, 8
HOME, HOME_R, HOME_INNER = (562.5, 217), 26, 19
C_BUTTON, C_SQUARE = (500, 433), 38
LOGO_BOX = (501, 55, 134)        # centre x, top, width (grid units)


def outline_path() -> str:
    left = [u(*p) for p in OUTLINE_LEFT]
    right = mirror(left[1:-1])[::-1]  # back up the right half (without the shared centre points)
    return catmull(left + right, closed=True)


def front() -> str:
    e = [path("body", outline_path(), shape(OUTLINE))]
    panel = [u(*p) for p in PANEL_LEFT]
    e.append(path("panel", catmull(panel + mirror(panel[:-1])[::-1], closed=False), line(THIN, LINE)))
    # L and R along the top corners.
    upper, lower = [u(*p) for p in L_BUTTON_UPPER], [u(*p) for p in L_BUTTON_LOWER]
    e.append(path("btn_l", crescent(upper, lower), shape(MEDIUM)))
    e.append(path("btn_r", crescent(mirror(upper), mirror(lower)), shape(MEDIUM)))
    e.append(emblem())
    # Sticks: two thin rings, the cap, its inner ring.
    for name, c in (("stick_l", STICK_L), ("stick_r", STICK_R)):
        mm = u(*c)
        e.append(circle(f"{name}.rim", mm, STICK_RINGS[0] * MM, line(HAIR, LINE)))
        e.append(circle(f"{name}.well", mm, STICK_RINGS[1] * MM, line(THIN)))
        e.append(circle(name, mm, STICK_CAP * MM, shape(THICK)))
        e.append(circle(f"{name}.glyph", mm, STICK_INNER * MM, line(HAIR)))
    # D-pad: one fill per direction, the cross outline, the arrows.
    x, y = u(*DPAD)
    a, h, r = DPAD_ARM * MM, DPAD_HALF * MM, DPAD_CORNER * MM
    # One shape per direction: its arm only, from the centre square to the rounded tip.
    arms = {
        "up": f"M{f(x - h)} {f(y - h)} L{f(x - h)} {f(y - a + r)} Q{f(x - h)} {f(y - a)} {f(x - h + r)} {f(y - a)} "
              f"L{f(x + h - r)} {f(y - a)} Q{f(x + h)} {f(y - a)} {f(x + h)} {f(y - a + r)} L{f(x + h)} {f(y - h)} Z",
        "down": f"M{f(x - h)} {f(y + h)} L{f(x - h)} {f(y + a - r)} Q{f(x - h)} {f(y + a)} {f(x - h + r)} {f(y + a)} "
                f"L{f(x + h - r)} {f(y + a)} Q{f(x + h)} {f(y + a)} {f(x + h)} {f(y + a - r)} L{f(x + h)} {f(y + h)} Z",
        "left": f"M{f(x - h)} {f(y - h)} L{f(x - a + r)} {f(y - h)} Q{f(x - a)} {f(y - h)} {f(x - a)} {f(y - h + r)} "
                f"L{f(x - a)} {f(y + h - r)} Q{f(x - a)} {f(y + h)} {f(x - a + r)} {f(y + h)} L{f(x - h)} {f(y + h)} Z",
        "right": f"M{f(x + h)} {f(y - h)} L{f(x + a - r)} {f(y - h)} Q{f(x + a)} {f(y - h)} {f(x + a)} {f(y - h + r)} "
                 f"L{f(x + a)} {f(y + h - r)} Q{f(x + a)} {f(y + h)} {f(x + a - r)} {f(y + h)} L{f(x + h)} {f(y + h)} Z",
    }
    for name, d in arms.items():
        e.append(path(f"dpad_{name}", d, f'fill="{BACKGROUND}"'))
    cross = (f"M{f(x - h)} {f(y - a + r)} Q{f(x - h)} {f(y - a)} {f(x - h + r)} {f(y - a)} "
             f"L{f(x + h - r)} {f(y - a)} Q{f(x + h)} {f(y - a)} {f(x + h)} {f(y - a + r)} L{f(x + h)} {f(y - h)} "
             f"L{f(x + a - r)} {f(y - h)} Q{f(x + a)} {f(y - h)} {f(x + a)} {f(y - h + r)} "
             f"L{f(x + a)} {f(y + h - r)} Q{f(x + a)} {f(y + h)} {f(x + a - r)} {f(y + h)} L{f(x + h)} {f(y + h)} "
             f"L{f(x + h)} {f(y + a - r)} Q{f(x + h)} {f(y + a)} {f(x + h - r)} {f(y + a)} "
             f"L{f(x - h + r)} {f(y + a)} Q{f(x - h)} {f(y + a)} {f(x - h)} {f(y + a - r)} L{f(x - h)} {f(y + h)} "
             f"L{f(x - a + r)} {f(y + h)} Q{f(x - a)} {f(y + h)} {f(x - a)} {f(y + h - r)} "
             f"L{f(x - a)} {f(y - h + r)} Q{f(x - a)} {f(y - h)} {f(x - a + r)} {f(y - h)} L{f(x - h)} {f(y - h)} Z")
    e.append(path("dpad", cross, line(MEDIUM)))
    tip, size = a - 16 * MM, 7 * MM
    arrows = {
        "up": [(x, y - tip - size), (x - size, y - tip + size * 0.5), (x + size, y - tip + size * 0.5)],
        "down": [(x, y + tip + size), (x - size, y + tip - size * 0.5), (x + size, y + tip - size * 0.5)],
        "left": [(x - tip - size, y), (x - tip + size * 0.5, y - size), (x - tip + size * 0.5, y + size)],
        "right": [(x + tip + size, y), (x + tip - size * 0.5, y - size), (x + tip - size * 0.5, y + size)],
    }
    for name, tri in arrows.items():
        e.append(f'<polygon id="dpad_{name}.glyph" points="{pts(tri)}" {solid()}/>')
    # A/B/X/Y.
    for name, (dx, dy) in (("x", (0, -ABXY_DY)), ("a", (ABXY_DX, 0)), ("b", (0, ABXY_DY)), ("y", (-ABXY_DX, 0))):
        c = u(ABXY[0] + dx, ABXY[1] + dy)
        e.append(circle(f"btn_{name}", c, ABXY_R * MM, shape(MEDIUM)))
        e.append(path(f"btn_{name}.glyph", text_path(name.upper(), c, 3.3), line(THIN)))
    # - and +.
    m, p = u(*MINUS), u(*PLUS)
    s = 1.75
    e.append(circle("btn_minus", m, SMALL_R * MM, shape(THIN)))
    e.append(path("btn_minus.glyph", f"M{f(m[0] - s)} {f(m[1])} L{f(m[0] + s)} {f(m[1])}", line(0.55)))
    e.append(circle("btn_plus", p, SMALL_R * MM, shape(THIN)))
    e.append(path("btn_plus.glyph", f"M{f(p[0] - s)} {f(p[1])} L{f(p[0] + s)} {f(p[1])} "
                                    f"M{f(p[0])} {f(p[1] - s)} L{f(p[0])} {f(p[1] + s)}", line(0.55)))
    # Capture (square, a round mark) and HOME (round, a house).
    c = u(*CAPTURE)
    e.append(rrect("btn_capture", c, SQUARE * MM, SQUARE * MM, SQUARE_R * MM, shape(THIN)))
    e.append(circle("btn_capture.glyph", c, 13.5 * MM, line(HAIR)))
    hx, hy = u(*HOME)
    e.append(circle("btn_home", (hx, hy), HOME_R * MM, shape(THIN)))
    e.append(circle("btn_home.ring", (hx, hy), HOME_INNER * MM, line(HAIR, LINE)))
    e.append(path("btn_home.glyph", f"M{f(hx - 1.45)} {f(hy - 0.05)} L{f(hx)} {f(hy - 1.35)} L{f(hx + 1.45)} {f(hy - 0.05)} "
                                    f"L{f(hx + 0.95)} {f(hy - 0.05)} L{f(hx + 0.95)} {f(hy + 1.2)} L{f(hx - 0.95)} {f(hy + 1.2)} "
                                    f"L{f(hx - 0.95)} {f(hy - 0.05)} Z", solid()))
    e.append(rrect("btn_home.door", (hx, hy + 0.65), 0.6, 0.8, 0.1, f'fill="{BACKGROUND}"'))
    # C (GameChat), new on the Switch 2 Pro Controller: centred under the D-pad and the stick.
    c = u(*C_BUTTON)
    e.append(rrect("btn_c", c, C_SQUARE * MM, C_SQUARE * MM, SQUARE_R * MM, shape(THIN)))
    e.append(path("btn_c.glyph", text_path("C", c, 2.6), line(THIN)))
    return svg(WIDTH, HEIGHT, "Switch 2 Pro Controller, front (Pad2Link drawing)", e)


# --- emblem: our own mark where the real controller carries its maker's logo ---------------------------
# Pad2Link's pictogram (the D-pad and the four buttons of the app icon) and a "2", over "PRO" and
# "CONTROLLER". The letters are drawn with the Ubuntu font (Ubuntu Font Licence) and traced into
# paths here, since nanosvg has no text. Emblem units: 1000 x 894, placed in LOGO_BOX.
EMBLEM_W, EMBLEM_H = 1000, 894
UBUNTU_BOLD = pathlib.Path("/usr/share/fonts/truetype/ubuntu/Ubuntu-B.ttf")
UBUNTU_MEDIUM = pathlib.Path("/usr/share/fonts/truetype/ubuntu/Ubuntu-M.ttf")
# assets/branding/pad2link-mono.svg (viewBox 28 28 200 200): two rounded bars and four dots.
PICTOGRAM_BARS = [(75, 110, 34, 108), (38, 147, 108, 34)]  # x, y, width, height; corner radius 8
PICTOGRAM_DOTS = [(170, 56), (138, 88), (202, 88), (170, 120)]  # radius 18
PICTOGRAM_BOX = (10, 0, 540)  # left, top, size in emblem units

# Marching squares: the edge pairs of each cell case (corners tl tr br bl as bits 3..0), the
# edge midpoints, and for each pair a corner on a known side, to orient it.
PAIRS = {1: [("L", "B")], 2: [("B", "R")], 3: [("L", "R")], 4: [("T", "R")], 5: [("T", "R"), ("L", "B")],
         6: [("T", "B")], 7: [("T", "L")], 8: [("T", "L")], 9: [("T", "B")], 10: [("T", "L"), ("R", "B")],
         11: [("T", "R")], 12: [("L", "R")], 13: [("R", "B")], 14: [("L", "B")]}
MIDPOINT = {"T": (0.5, 0.0), "R": (1.0, 0.5), "B": (0.5, 1.0), "L": (0.0, 0.5)}
CORNER = {"tl": (0, 0), "tr": (1, 0), "br": (1, 1), "bl": (0, 1)}
TEST_CORNER = {"TL": "tl", "LT": "tl", "TR": "tr", "RT": "tr", "RB": "br", "BR": "br", "LB": "bl", "BL": "bl",
               "LR": "tl", "RL": "tl", "TB": "tl", "BT": "tl"}


def emblem_letters(k: int):
    """The emblem's letters, black on transparent, `k` pixels per emblem unit."""
    from PIL import Image, ImageDraw, ImageFont

    for font_file in (UBUNTU_BOLD, UBUNTU_MEDIUM):
        if not font_file.exists():
            raise SystemExit(f"error: {font_file} not found (the emblem's letters use the Ubuntu font: fonts-ubuntu)")
    w = EMBLEM_W * k
    image = Image.new("RGBA", (w, EMBLEM_H * k), (0, 0, 0, 0))
    draw = ImageDraw.Draw(image)
    black = (0, 0, 0, 255)

    def letters(text: str, top: float, font_file: pathlib.Path, width: float, spacing: float, bold: int = 0) -> None:
        """`text` centred and letter-spaced, scaled to `width` emblem units."""
        size = 200
        for _ in range(30):
            font = ImageFont.truetype(str(font_file), size)
            total = sum(draw.textlength(c, font=font) for c in text) + size * spacing * (len(text) - 1)
            size = max(1, int(size * width * k / total))
        font = ImageFont.truetype(str(font_file), size)
        widths = [draw.textlength(c, font=font) for c in text]
        x = (w - (sum(widths) + size * spacing * (len(text) - 1))) / 2
        ascent = font.getbbox("PROCNTLE")[1]
        for c, cw in zip(text, widths):
            draw.text((x, top * k - ascent), c, fill=black, font=font, stroke_width=bold * k, stroke_fill=black)
            x += cw + size * spacing

    height = 480 * k  # the "2", heavier than the font's bold
    font = ImageFont.truetype(str(UBUNTU_BOLD), int(height * 1.37))
    box = font.getbbox("2")
    draw.text((600 * k - box[0], 25 * k - box[1]), "2", fill=black, font=font,
              stroke_width=int(height * 0.055), stroke_fill=black)
    letters("PRO", 560, UBUNTU_BOLD, 500, 0.45, bold=3)  # readable at the window's size
    letters("CONTROLLER", 752, UBUNTU_BOLD, 990, 0.04, bold=3)
    return image


def trace(image, origin: tuple[float, float], scale: float) -> str:
    """Path data of the dark parts of `image` (black on transparent), placed at `origin` with
    `scale` mm per pixel. Marching squares on the anti-aliased image, then Douglas-Peucker."""
    w, h = image.size
    px = image.load()

    def ink(x: int, y: int) -> float:  # 1 = ink, 0 = background
        if x < 0 or y < 0 or x >= w or y >= h:
            return 0.0
        r, g, b, a = px[x, y]
        return (a / 255.0) * (1.0 - (r + g + b) / 765.0)

    values = [[ink(x, y) for x in range(-1, w + 1)] for y in range(-1, h + 1)]
    level = 0.5

    def edge_point(x0, y0, x1, y1):
        v0, v1 = values[y0][x0], values[y1][x1]
        t = 0.5 if v0 == v1 else (level - v0) / (v1 - v0)
        return (x0 + (x1 - x0) * t - 1, y0 + (y1 - y0) * t - 1)

    # Segments per cell, keyed by edge ids so that they chain exactly.
    segments: dict = {}
    for y in range(h + 1):
        for x in range(w + 1):
            tl, tr = values[y][x] > level, values[y][x + 1] > level
            br, bl = values[y + 1][x + 1] > level, values[y + 1][x] > level
            case = (tl << 3) | (tr << 2) | (br << 1) | bl
            if case in (0, 15):
                continue
            edges = {"T": ("h", x, y), "R": ("v", x + 1, y), "B": ("h", x, y + 1), "L": ("v", x, y)}
            inked = {"tl": tl, "tr": tr, "br": br, "bl": bl}
            for a, b in PAIRS[case]:
                # Oriented so that the ink is always on the same side of the walk.
                (ax, ay), (bx, by) = MIDPOINT[a], MIDPOINT[b]
                corner = TEST_CORNER[a + b]
                kx, ky = CORNER[corner]
                side = (bx - ax) * (ky - ay) - (by - ay) * (kx - ax)
                if inked[corner] != (side > 0):
                    a, b = b, a
                segments[edges[a]] = edges[b]

    def point(edge):
        kind, x, y = edge
        return edge_point(x, y, x + 1, y) if kind == "h" else edge_point(x, y, x, y + 1)

    def simplify(points, epsilon):
        if len(points) < 3:
            return points
        (x0, y0), (x1, y1) = points[0], points[-1]
        dx, dy = x1 - x0, y1 - y0
        norm = (dx * dx + dy * dy) ** 0.5 or 1e-9
        index, best = 0, 0.0
        for i in range(1, len(points) - 1):
            d = abs(dy * (points[i][0] - x0) - dx * (points[i][1] - y0)) / norm
            if d > best:
                index, best = i, d
        if best <= epsilon:
            return [points[0], points[-1]]
        return simplify(points[: index + 1], epsilon)[:-1] + simplify(points[index:], epsilon)

    ox, oy = origin
    d = []
    while segments:
        start, nxt = segments.popitem()
        loop = [point(start)]
        while nxt != start and nxt in segments:
            loop.append(point(nxt))
            nxt = segments.pop(nxt)
        if len(loop) < 4:
            continue
        # A closed loop has equal ends: simplified as two halves, split at its farthest point.
        far = max(range(len(loop)), key=lambda i: (loop[i][0] - loop[0][0]) ** 2 + (loop[i][1] - loop[0][1]) ** 2)
        loop = simplify(loop[: far + 1], 0.6)[:-1] + simplify(loop[far:] + [loop[0]], 0.6)[:-1]
        d.append("M" + " L".join(f"{f(ox + x * scale)} {f(oy + y * scale)}" for x, y in loop) + " Z")
    return " ".join(d)


def emblem() -> str:
    """The emblem as one group (its shapes inherit the id "emblem")."""
    cx, top_y, width = LOGO_BOX
    scale = width * MM / EMBLEM_W  # mm per emblem unit
    ox, oy = cx * MM - EMBLEM_W * scale / 2, top_y * MM
    left, top_, size = PICTOGRAM_BOX
    k_icon = size / 200 * scale  # mm per icon unit

    def icon(x: float, y: float) -> tuple[float, float]:
        return (ox + (left + (x - 28) * size / 200) * scale, oy + (top_ + (y - 28) * size / 200) * scale)

    parts = []
    for x, y, w, h in PICTOGRAM_BARS:
        px_, py_ = icon(x, y)
        parts.append(f'<rect x="{f(px_)}" y="{f(py_)}" width="{f(w * k_icon)}" height="{f(h * k_icon)}" rx="{f(8 * k_icon)}"/>')
    for x, y in PICTOGRAM_DOTS:
        px_, py_ = icon(x, y)
        parts.append(f'<circle cx="{f(px_)}" cy="{f(py_)}" r="{f(18 * k_icon)}"/>')
    k = 2
    parts.append(f'<path fill-rule="evenodd" d="{trace(emblem_letters(k), (ox, oy), scale / k)}"/>')
    return f'<g id="emblem" fill="{BRIGHT}">' + "".join(parts) + "</g>"


# --- preview -----------------------------------------------------------------------------------------
def preview(svg_file: pathlib.Path, out: pathlib.Path, px_per_mm: float = 7.0) -> None:
    """The drawing as a PNG on the page's background."""
    from PIL import Image

    with tempfile.TemporaryDirectory() as tmp:
        png = pathlib.Path(tmp) / "front.png"
        subprocess.run(["rsvg-convert", "-z", str(px_per_mm / (96 / 25.4)), "-o", str(png), str(svg_file)], check=True)
        image = Image.open(png).convert("RGBA")
    margin = 40
    canvas = Image.new("RGB", (image.width + 2 * margin, image.height + 2 * margin), BACKGROUND)
    canvas.paste(image, (margin, margin), image)
    canvas.save(out)


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("--preview", type=pathlib.Path, help="also render the drawing as a PNG")
    args = parser.parse_args()
    OUT.mkdir(parents=True, exist_ok=True)
    out = OUT / "s2pro_front.svg"
    out.write_text(front(), encoding="utf-8")
    print(out.relative_to(ROOT))
    if args.preview:
        if shutil.which("rsvg-convert") is None:
            print("error: rsvg-convert not found (librsvg2-bin)", file=sys.stderr)
            return 1
        preview(out, args.preview)
        print(args.preview)
    return 0


if __name__ == "__main__":
    sys.exit(main())
