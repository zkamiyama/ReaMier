#!/usr/bin/env python3
# SPDX-License-Identifier: Unlicense
from pathlib import Path
import subprocess
import sys
import tempfile

from run_render_tests import encode


def main():
    if len(sys.argv) != 2:
        raise SystemExit("usage: run_media_preparation_tests.py TEST_EXECUTABLE")
    script = Path(__file__).resolve().parents[2] / "tools" / "normalize_media.py"
    with tempfile.TemporaryDirectory(prefix="reamier-preparation-") as directory:
        root = Path(directory)
        encode(root, "red", [(255, 0, 0, 255)] * 25)
        return subprocess.run([sys.argv[1], str(root), str(script), sys.executable], timeout=60).returncode


if __name__ == "__main__":
    raise SystemExit(main())
