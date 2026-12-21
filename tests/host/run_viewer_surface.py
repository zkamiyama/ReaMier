#!/usr/bin/env python3
"""Use real H.264 MP4 preparation in the native X11 Viewer surface test."""

import json
import os
from pathlib import Path
import subprocess
import sys
import tempfile


def main():
    xvfb, viewer_test = sys.argv[1:]
    normalizer = Path(__file__).resolve().parents[2] / "tools" / "normalize_media.py"
    with tempfile.TemporaryDirectory(prefix="reamier-viewer-") as temp:
        root = Path(temp)
        raw = root / "frames.rgba"
        raw.write_bytes((bytes((255, 0, 0, 255)) * 32 * 18 * 12)
                        + (bytes((0, 255, 0, 255)) * 32 * 18 * 12))
        source = root / "viewer.mp4"
        subprocess.run(["ffmpeg", "-v", "error", "-f", "rawvideo", "-pixel_format", "rgba",
                        "-video_size", "32x18", "-framerate", "24", "-i", str(raw),
                        "-c:v", "libx264", "-threads", "1", "-pix_fmt", "yuv420p", str(source)],
                       check=True, timeout=20)
        env = dict(os.environ, REAMIER_HWACCEL="none")
        prepared = subprocess.check_output([sys.executable, str(normalizer), str(source),
                                            str(root / "cache"), "--fps", "24", "--json"],
                                           env=env, timeout=30)
        derivative = Path(json.loads(prepared)["manifest_path"]).parent / "media.mkv"
        subprocess.run([xvfb, "-a", viewer_test, str(derivative)], check=True, timeout=60)


if __name__ == "__main__":
    main()
