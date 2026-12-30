#!/usr/bin/env python3
from copy import deepcopy
import hashlib
import re
from pathlib import Path
import tempfile
import unittest
import sys

sys.path.insert(0, str(Path(__file__).resolve().parents[2] / "tools"))
from verify_release_draft import ASSETS, verify


class ReleasePacketTest(unittest.TestCase):
    def test_current_release_points_to_matching_sources(self):
        root = Path(__file__).resolve().parents[2]
        version = re.search(r"project\(ReaMier VERSION ([0-9.]+) ", (root / "CMakeLists.txt").read_text())[1]
        notes = (root / "docs/release-notes.md").read_text(encoding="utf-8")
        for asset in ("ReaMier-windows-x64.zip", "ReaMier-source.tar.gz"):
            self.assertIn(f"https://github.com/zkamiyama/ReaMier/releases/download/v{version}/{asset})", notes)
        self.assertIn("DependencySources/README.txt", notes)

    def test_draft_is_verified_before_publication(self):
        with tempfile.TemporaryDirectory() as root:
            packet = Path(root)
            tag, target = "v0.26.0", "1" * 40
            url = f"https://github.com/zkamiyama/ReaMier/releases/download/{tag}/"
            body = (f"[Windows ZIP]({url}ReaMier-windows-x64.zip) DependencySources/README.txt "
                    f"[ReaMier]({url}ReaMier-source.tar.gz)")
            draft = {"tag_name": tag, "draft": True, "prerelease": False, "body": body,
                     "target_commitish": target, "assets": []}
            for name in sorted(ASSETS):
                payload = name.encode()
                (packet / name).write_bytes(payload)
                draft["assets"].append({"name": name, "state": "uploaded",
                                        "size": len(payload),
                                        "digest": "sha256:" + hashlib.sha256(payload).hexdigest()})
            verify(draft, packet, tag, target)
            for invalid in (None, "", body.replace(tag, "v0.25.0"), body.replace("DependencySources/", ""),
                            body.replace(".tar.gz", ".txt"), body.replace("x64.zip", "x64.zip.bak")):
                with self.subTest(body=invalid), self.assertRaises(ValueError):
                    verify({**draft, "body": invalid}, packet, tag, target)
            for key, value in [("tag_name", "v0.25.0"), ("target_commitish", "main"),
                               ("draft", False), ("prerelease", True)]:
                with self.subTest(key=key), self.assertRaises(ValueError):
                    verify({**draft, key: value}, packet, tag, target)
            for key, value in [("size", 0), ("digest", None), ("digest", "sha256:" + "0" * 64),
                               ("state", "new"), ("name", "other.zip")]:
                invalid = deepcopy(draft)
                invalid["assets"][0][key] = value
                with self.subTest(key=key), self.assertRaises(ValueError):
                    verify(invalid, packet, tag, target)
            with self.assertRaises(ValueError):
                verify({**draft, "assets": draft["assets"][:-1]}, packet, tag, target)
            with self.assertRaises(ValueError):
                verify({**draft, "assets": draft["assets"][1:] + draft["assets"][1:2]},
                       packet, tag, target)
            (packet / "ReaMier-windows-x64-setup.exe").write_bytes(b"changed")
            with self.assertRaises(ValueError):
                verify(draft, packet, tag, target)


if __name__ == "__main__":
    unittest.main()
