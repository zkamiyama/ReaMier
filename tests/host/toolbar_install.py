#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""Exercise actual Windows/Linux helper against disposable profiles only."""
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile
import unittest

HELPER = Path(sys.argv.pop(1))
PRESET = Path(sys.argv.pop(1))


class InstallToolbar(unittest.TestCase):
    def setUp(self):
        temp = tempfile.TemporaryDirectory(prefix="ReaMier test 日本語 ")
        self.addCleanup(temp.cleanup)
        self.root = Path(temp.name)
        plugin = self.root / "UserPlugins/ReaMier"
        (plugin / "toolbar").mkdir(parents=True)
        self.exe = shutil.copy2(HELPER, plugin / HELPER.name)
        shutil.copy2(PRESET, plugin / "toolbar/ReaMier.ReaperMenu")
        self.ini = self.root / "reaper.ini"
        self.ini.write_bytes(b"[reaper]\r\nunchanged=1\r\n")
        self.menu = self.root / "reaper-menu.ini"

    def install(self, success=True):
        result = subprocess.run([self.exe], capture_output=True, timeout=10)
        self.assertEqual(result.returncode == 0, success, result.stdout + result.stderr)
        if self.ini.exists():
            self.assertEqual(self.ini.read_bytes(), b"[reaper]\r\nunchanged=1\r\n")

    def test_new_profile(self):
        self.install()
        self.assertEqual(self.menu.read_text(), PRESET.read_text())

    def test_first_unused_and_repeat(self):
        prior = (b"[Main toolbar]\r\nitem_0=40001 \x82\xa0\r\n[FLOATING TOOLBAR 1]\r\n"
                 b"item_0=40002 Existing\r\n[Floating toolbar 3]\r\nitem_0=40003 Other")
        self.menu.write_bytes(prior)
        self.install()
        result = self.menu.read_bytes()
        self.assertTrue(result.startswith(prior))
        self.assertEqual(result[len(prior):].decode().strip().splitlines(),
                         PRESET.read_text().replace("toolbar 1]", "toolbar 2]").splitlines())
        altered = result.replace(b"_REAMIER_AUDIO", b"_OTHER_COMMAND")
        self.menu.write_bytes(altered)
        self.install()
        self.assertEqual(self.menu.read_bytes(), altered)

    def test_last_slot_and_no_space(self):
        used = b"".join(f"[Floating toolbar {n}]\nitem_0=40001 Used\n".encode()
                        for n in range(1, 32))
        self.menu.write_bytes(used)
        self.install()
        self.assertIn(b"[Floating toolbar 32]", self.menu.read_bytes())
        full = used + b"[Floating toolbar 32]\nitem_0=40001 Used\n"
        self.menu.write_bytes(full)
        self.install(False)
        self.assertEqual(self.menu.read_bytes(), full)

    def test_title_or_command_alone_does_not_claim_a_user_toolbar(self):
        prior = (b"[Floating toolbar 1]\ntitle=ReaMier\nitem_0=40001 User entry\n"
                 b"[Floating toolbar 2]\ntitle=My tools\nitem_0=_REAMIER_VIDEO Video\n")
        self.menu.write_bytes(prior)
        self.install()
        self.assertTrue(self.menu.read_bytes().startswith(prior))
        self.assertIn(b"[Floating toolbar 3]", self.menu.read_bytes()[len(prior):])

    def test_unknown_format_and_invalid_profile(self):
        for prior in (b"\xff\xfe[\x00M\x00", b"[Floating toolbar 1\nitem_0=40001 Used\n",
                      b"[Floating toolbar 2]\n[Floating toolbar 2]\n",
                      b"[Floating toolbar 33]\n", b"[Floating toolbar 0]\n"):
            self.menu.write_bytes(prior)
            self.install(False)
            self.assertEqual(self.menu.read_bytes(), prior)
        self.ini.unlink()
        self.menu.unlink()
        self.install(False)
        self.assertFalse(self.menu.exists())


if __name__ == "__main__":
    unittest.main()
