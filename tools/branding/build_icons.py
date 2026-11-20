#!/usr/bin/env python3
"""Generate the Pad2Link icons and images from the SVG sources in assets/branding/.

Run in WSL/Linux from anywhere: python3 tools/branding/build_icons.py
Needs rsvg-convert (librsvg2-bin). The social preview uses the "URW Gothic" font
(fonts-urw-base35) and falls back to a generic sans-serif without it.
The generated files are committed, so building Pad2Link never needs this script.

Outputs, all under assets/branding/:
  app.ico                         16-256 px, embedded in the executables (.rc)
  tray/tray-<state>-<theme>.ico   16-48 px, <theme> "dark" = white glyph for a dark taskbar,
                                  "light" = dark glyph for a light taskbar
  png/pad2link-<size>.png         README and documentation
  png/social-preview.png          1280x640 GitHub social preview
"""
from __future__ import annotations

import pathlib
import shutil
import struct
import subprocess
import sys

ROOT = pathlib.Path(__file__).resolve().parents[2]
BRAND = ROOT / "assets" / "branding"

APP_ICON_SIZES = [16, 20, 24, 32, 40, 48, 64, 96, 128, 256]
TRAY_ICON_SIZES = [16, 20, 24, 32, 40, 48]  # 100 % to 300 % display scaling
TRAY_STATES = ["usb", "bluetooth", "battery-low", "disconnected"]
TRAY_THEMES = {"dark": "#FFFFFF", "light": "#1B1B1B"}
PNG_SIZES = [128, 256, 512]

INK = "#1C1633"


def render(svg: str, width: int, height: int | None = None) -> bytes:
    """Rasterise SVG text to PNG bytes with rsvg-convert."""
    result = subprocess.run(
        ["rsvg-convert", "-w", str(width), "-h", str(height or width), "-f", "png"],
        input=svg.encode("utf-8"), capture_output=True, check=True)
    return result.stdout


def with_color(svg: str, color: str) -> str:
    """Resolve currentColor by setting the root color attribute."""
    return svg.replace("<svg ", f'<svg color="{color}" ', 1)


def write_ico(path: pathlib.Path, images: list[tuple[int, bytes]]) -> None:
    """Write a .ico whose entries are PNG images (supported since Windows Vista)."""
    header = struct.pack("<HHH", 0, 1, len(images))
    offset = len(header) + 16 * len(images)
    entries, payload = b"", b""
    for size, png in images:
        dim = 0 if size >= 256 else size  # 0 means 256 in the directory entry
        entries += struct.pack("<BBBBHHII", dim, dim, 0, 0, 1, 32, len(png), offset + len(payload))
        payload += png
    path.write_bytes(header + entries + payload)


def social_preview(master: str) -> str:
    """1280x640 card: the tile on the left, the name and a one-line description on the right."""
    inner = master[master.index(">", master.index("<svg")) + 1 : master.rindex("</svg>")]
    return f"""<svg xmlns="http://www.w3.org/2000/svg" width="1280" height="640" viewBox="0 0 1280 640">
  <defs>
    <linearGradient id="bg" x1="0" y1="0" x2="1" y2="1">
      <stop offset="0" stop-color="#2A2150"/><stop offset="1" stop-color="{INK}"/>
    </linearGradient>
  </defs>
  <rect width="1280" height="640" fill="url(#bg)"/>
  <svg x="120" y="160" width="320" height="320" viewBox="0 0 256 256">{inner}</svg>
  <g font-family="URW Gothic, Ubuntu Sans, DejaVu Sans, sans-serif">
    <text x="520" y="318" font-size="132" font-weight="600" fill="#FFFFFF">Pad2Link</text>
    <text x="524" y="392" font-size="38" fill="#FFCB45">Switch 2 Pro Controller on Windows</text>
    <text x="524" y="446" font-size="30" fill="#B9B2D9">Bluetooth and USB · open source</text>
  </g>
</svg>"""


def main() -> int:
    if shutil.which("rsvg-convert") is None:
        print("rsvg-convert not found: sudo apt install librsvg2-bin", file=sys.stderr)
        return 1

    master = (BRAND / "pad2link.svg").read_text(encoding="utf-8")
    write_ico(BRAND / "app.ico", [(s, render(master, s)) for s in APP_ICON_SIZES])
    print("app.ico")

    for state in TRAY_STATES:
        source = (BRAND / "tray" / f"{state}.svg").read_text(encoding="utf-8")
        for theme, color in TRAY_THEMES.items():
            svg = with_color(source, color)
            out = BRAND / "tray" / f"tray-{state}-{theme}.ico"
            write_ico(out, [(s, render(svg, s)) for s in TRAY_ICON_SIZES])
            print(out.relative_to(BRAND))

    png_dir = BRAND / "png"
    png_dir.mkdir(exist_ok=True)
    for size in PNG_SIZES:
        (png_dir / f"pad2link-{size}.png").write_bytes(render(master, size))
        print(f"png/pad2link-{size}.png")
    (png_dir / "social-preview.png").write_bytes(render(social_preview(master), 1280, 640))
    print("png/social-preview.png")
    return 0


if __name__ == "__main__":
    sys.exit(main())
