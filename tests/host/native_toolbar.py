#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""Validate the same native toolbar preset and PNG strips that CMake installs."""
import configparser
from pathlib import Path
import re
import struct
import sys
import unittest
import zlib

ROOT = Path(__file__).resolve().parents[2]
PACKAGE = Path(sys.argv.pop(1)) if len(sys.argv) == 2 else ROOT
PRESET = Path("UserPlugins/ReaMier/toolbar/ReaMier.ReaperMenu")
ACTIONS = ("AUDIO", "VIDEO", "LAYOUT", "VIEWER", "RAM_PREVIEW", "DOCK_VIEWER",
           "LOCK_VIEWER", "CREATE_VIDEO_TRACK", "TABS", "APPLY_COMPOSITION")
# User-saved menus can still refer to the old command and its artwork.
COMPATIBLE = ACTIONS + ("COMPOSITING",)


class NativeToolbar(unittest.TestCase):
    def test_importable_preset(self):
        menu = configparser.ConfigParser(interpolation=None)
        menu.read_string((PACKAGE / PRESET).read_text(encoding="ascii"))
        self.assertEqual(menu.sections(), ["Floating toolbar 1"])
        section = menu["Floating toolbar 1"]
        self.assertEqual(section["title"], "ReaMier")
        actions, separators = [], []
        keys = {"title"}
        for i in range(len([k for k in section if k.startswith("item_")])):
            key = f"item_{i}"
            keys.add(key)
            if section[key] == "-1":
                separators.append(len(actions))
                continue
            command, label = section[key].split(" ", 1)
            self.assertTrue(command.startswith("_REAMIER_") and label.strip())
            action = command[len("_REAMIER_"):]
            actions.append(action)
            keys.add(f"icon_{i}")
            self.assertEqual(section[f"icon_{i}"], f"toolbar_reamier_{action.lower()}.png")
        self.assertEqual(set(section), keys)
        self.assertEqual(separators, [3, 7])  # workspace | Viewer | composition
        self.assertEqual(tuple(actions), ACTIONS)

    def test_default_width(self):
        # Default 7.0 theme, REAPER 7.86 Windows, 100% scaling: 341 px client.
        preset = (PACKAGE / PRESET).read_text(encoding="ascii")
        widths = [15 if v == "-1" else 30 for v in re.findall(r"^item_\d+=(.*)$", preset, re.M)]
        self.assertLessEqual(sum(widths), 341, "last icon clipped in a new floating toolbar")

    def test_registered_commands(self):
        source = (ROOT / "src/host/host.cpp").read_text(encoding="utf-8")
        registered = set(re.findall(r'"REAMIER_([A-Z_]+)"', source))
        self.assertEqual(set(COMPATIBLE) - registered, set())

    def test_native_png_strips(self):
        # Compare icon states and silhouettes independently of the SVG renderer.
        for scale, tile in (("", 30), ("150", 45), ("200", 60)):
            silhouettes = set()
            for name in COMPATIBLE:
                path = PACKAGE / "Data/toolbar_icons" / scale / f"toolbar_reamier_{name.lower()}.png"
                png = path.read_bytes()
                self.assertEqual(png[:8], b"\x89PNG\r\n\x1a\n")
                self.assertEqual(struct.unpack(">IIBB", png[16:26]), (3*tile, tile, 8, 6))
                offset, payload = 8, b""
                while offset < len(png):
                    length, tag = struct.unpack_from(">I4s", png, offset)
                    end = offset + 8 + length
                    self.assertEqual(zlib.crc32(png[offset+4:end]), struct.unpack_from(">I", png, end)[0])
                    if tag == b"IDAT":
                        payload += png[offset+8:end]
                    offset = end + 4
                self.assertEqual(tag, b"IEND")
                pixels = zlib.decompress(payload)
                stride = 1 + tile*12
                self.assertEqual(len(pixels), tile*stride)
                self.assertEqual(pixels[::stride], bytes(tile))  # filter 0
                states = [b"".join(pixels[y+1+i:y+1+i+tile*4] for y in range(0, len(pixels), stride))
                          for i in range(0, tile*12, tile*4)]
                self.assertEqual(len(set(states)), 3)
                for state in states:
                    alpha = state[3::4]
                    self.assertIn(0, alpha)
                    self.assertIn(255, alpha)
                    self.assertGreater(len(set(alpha)), 2)
                silhouettes.add(states[0][3::4])
            self.assertEqual(len(silhouettes), len(COMPATIBLE))


if __name__ == "__main__":
    unittest.main()
