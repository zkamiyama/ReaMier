#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""Build the native REAPER toolbar from bundled artwork, without an image library."""
from pathlib import Path
import re
import shutil
import struct
import sys
import zlib

from generate_viewer_icons import geometry, mask

ART = Path(__file__).resolve().parents[1] / "assets/ui"
PRESET = ART / "toolbar/ReaMier.ReaperMenu"
SHARED = {"lock_viewer": "lock", "viewer": "display"}
SCALES = (("", 30), ("150", 45), ("200", 60))


def chunk(tag, data):
    return struct.pack(">I", len(data)) + tag + data + struct.pack(">I", zlib.crc32(tag + data))


def strip(lines, size):
    # REAPER samples a horizontal strip: idle, hover, pressed. Preserve the
    # native button background. Shadow edges keep strokes legible on light skins.
    extent = size * 2 // 3
    left = (size - extent) // 2
    alpha = mask(lines, extent)
    radius = size // 30
    colors = ((176, 186, 191), (243, 248, 251), (71, 223, 191))

    def coverage(x, y):
        if 0 <= x < extent and 0 <= y < extent:
            return alpha[y*extent+x]
        return 0

    # Light buttons need a dark keyline. Composite under the stroke, keeping
    # both the center of the stroke and the transparent background intact.
    pixels = bytearray()
    for y in range(-left, size-left):
        pixels.append(0)  # unfiltered scanline
        for state, rgb in enumerate(colors):
            for x in range(-left, size-left):
                a = coverage(x, y)
                if state == 2 and 0 <= x < extent and extent+1 <= y < extent+1+radius:
                    a = 255  # active indicator independent of hue
                rim = max(coverage(x+radius, y), coverage(x-radius, y),
                          coverage(x, y+radius), coverage(x, y-radius)) * (255-a) // 450
                total = a + rim
                for channel in rgb:
                    pixels.append((channel*a + 22*rim) // total if total else 0)
                pixels.append(total)
    ihdr = struct.pack(">IIBBBBB", 3*size, size, 8, 6, 0, 0, 0)
    return (b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", ihdr) +
            chunk(b"IDAT", zlib.compress(bytes(pixels), 9)) + chunk(b"IEND", b""))


def generate(package):
    folder = package / "UserPlugins/ReaMier/toolbar"
    folder.mkdir(parents=True, exist_ok=True)
    shutil.copyfile(PRESET, folder / PRESET.name)
    names = re.findall(r"^icon_\d+=toolbar_reamier_([a-z_]+)\.png$", PRESET.read_text("ascii"), re.M)
    # Older user menus can still reference the Compositing alias for Video.
    # Preserve their icon at every scale without adding it to new toolbars.
    for name in [*names, "compositing"]:
        svg = ART / "icons" / (SHARED[name]+".svg") if name in SHARED else ART / "toolbar" / (name+".svg")
        lines = geometry(svg)
        for scale, size in SCALES:
            dest = package / "Data/toolbar_icons" / scale
            dest.mkdir(parents=True, exist_ok=True)
            (dest / f"toolbar_reamier_{name}.png").write_bytes(strip(lines, size))


if __name__ == "__main__":
    generate(Path(sys.argv[1]))
