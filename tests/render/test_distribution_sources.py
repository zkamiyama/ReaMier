# SPDX-License-Identifier: GPL-3.0-or-later
import json
from pathlib import Path
import sys
import tempfile
import unittest
from unittest.mock import patch
from zipfile import ZipFile

sys.path.insert(0, str(Path(__file__).resolve().parents[2] / "tools"))
import distribution_sources as sources

TAG = "v12.34.56"
COMMIT = "f" * 40
PRESERVED = {
    "LICENSE": b"ReaMier license",
    "licenses/LZ4/LICENSE": b"LZ4 notice",
    "UserPlugins/ReaMier/normalize_media.py": b"runtime Python",
    "UserPlugins/ReaMier/effect_controls.lua": b"runtime Lua",
    "Effects/ReaMier/opacity_v1.jsfx": b"runtime JSFX",
    "UserPlugins/reaper_reamier.dll": b"runtime DLL",
}


class DistributionTests(unittest.TestCase):
    def setUp(self):
        self.tmp = tempfile.TemporaryDirectory()
        self.addCleanup(self.tmp.cleanup)
        self.package = Path(self.tmp.name) / "package"
        self.output = Path(self.tmp.name) / "output"

    def fixture(self, platform):
        values = PRESERVED | {
            name: name.encode() for name in sources.names(platform)
        }
        if platform == "windows":
            values |= {name: name.encode() for name in sources.WINDOWS_CONTEXT}
            values["DependencySources/downloads/pinned-dist.tar.xz"] = b"exact pinned source"
        for name, content in values.items():
            self.write(name, content)
        return values

    def write(self, name, content):
        file = self.package / name
        file.parent.mkdir(parents=True, exist_ok=True)
        file.write_bytes(content)

    def test_runtime_and_source_are_byte_exact_partitions(self):
        for platform in ("linux", "windows"):
            with self.subTest(platform=platform), patch.object(sources, "verify_bundle") as verify:
                self.package = Path(self.tmp.name) / platform
                original = self.fixture(platform)
                asset = sources.split(self.package, self.output, platform, TAG, COMMIT)
                self.assertEqual(verify.call_count, int(platform == "windows"))
                runtime = {
                    name: path.read_bytes()
                    for name, path in sources.package_files(self.package).items()
                }
                guide = runtime.pop(sources.SOURCE_GUIDE)
                self.assertIn(f"/download/{TAG}/{asset.name}".encode(), guide)
                self.assertEqual(runtime, {n: b for n, b in original.items() if not sources.source_path(n)})
                self.assertFalse((self.package / "DependencySources").exists())
                with ZipFile(asset) as bundle:
                    expected = {n: b for n, b in original.items() if sources.source_path(n) or n in sources.WINDOWS_CONTEXT}
                    record = json.loads(bundle.read(sources.INVENTORY))
                    self.assertEqual(set(record["files"]), set(expected))
                    self.assertEqual({name: bundle.read(name) for name in record["files"]}, expected)
                sources.verify_split(self.package, asset, platform, TAG, COMMIT)
                with self.assertRaisesRegex(ValueError, "not identify"):
                    sources.verify_split(self.package, asset, platform, "v1.2.3", COMMIT)
                if platform == "windows":
                    self.write(sources.RUNTIME_MANIFEST, b"not this build")
                    with self.assertRaisesRegex(ValueError, "do not match"):
                        sources.verify_split(self.package, asset, platform, TAG, COMMIT)

    def test_missing_or_unexpected_source_fails_before_mutation(self):
        self.fixture("linux")
        (self.package / "licenses/LZ4/lz4.c").unlink()
        with self.assertRaisesRegex(ValueError, "Missing exact dependency"):
            sources.split(self.package, self.output, "linux", TAG, COMMIT)
        self.write("licenses/LZ4/lz4.c", b"source")
        self.write("UserPlugins/ReaMier/runtime/stray.tar.zst", b"source")
        with self.assertRaisesRegex(ValueError, "Unclassified archive"):
            sources.split(self.package, self.output, "linux", TAG, COMMIT)
        self.assertEqual((self.package / "licenses/LZ4/lz4.c").read_bytes(), b"source")
        self.assertFalse(self.output.exists())

    def test_repack_rejects_modified_source_even_if_the_zip_is_intact(self):
        self.fixture("linux")
        asset = sources.split(self.package, self.output, "linux", TAG, COMMIT)
        with ZipFile(asset) as bundle:
            values = {name: bundle.read(name) for name in bundle.namelist()}
        values["licenses/LZ4/lz4.c"] += b"tampered"
        with ZipFile(asset, "w") as bundle:
            for name, value in values.items():
                bundle.writestr(name, value)
        with self.assertRaisesRegex(ValueError, "differs from staging"):
            sources.verify_split(self.package, asset, "linux", TAG, COMMIT)

    def test_prerelease_source_links_keep_the_exact_tag(self):
        self.fixture("linux")
        tag = TAG + "-rc.1"
        asset = sources.split(self.package, self.output, "linux", tag, COMMIT)
        guide = (self.package / sources.SOURCE_GUIDE).read_text()
        self.assertIn(f"/download/{tag}/{asset.name}", guide)
        with self.assertRaisesRegex(ValueError, "not identify"):
            sources.verify_split(self.package, asset, "linux", TAG, COMMIT)

    def test_source_output_cannot_be_inside_runtime(self):
        self.fixture("linux")
        with self.assertRaisesRegex(ValueError, "outside"):
            sources.split(self.package, self.package / "sources", "linux", TAG, COMMIT)


if __name__ == "__main__":
    unittest.main()
