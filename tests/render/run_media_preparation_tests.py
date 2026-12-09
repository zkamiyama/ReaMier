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
        encode(root, "blue", [(0, 0, 255, 255)] * 25)
        (root / "slow_normalizer.py").write_text(
            "from pathlib import Path\nimport sys,time\n"
            "cache=Path(sys.argv[2]); cache.mkdir(parents=True,exist_ok=True)\n"
            "(cache/'started').write_text('started')\ntime.sleep(30)\n",
            encoding="utf-8",
        )
        return subprocess.run([sys.argv[1], str(root), str(script), sys.executable], timeout=60).returncode


if __name__ == "__main__":
    raise SystemExit(main())
