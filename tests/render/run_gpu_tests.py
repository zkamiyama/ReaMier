#!/usr/bin/env python3
"""Run shader parity tests and distinguish hardware, software GL, and CPU fallback."""
import argparse
import json
import os
from pathlib import Path
import subprocess
import tempfile

from run_render_tests import encode


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("executable", type=Path)
    parser.add_argument("--device", choices=("optional", "software", "hardware"), default="optional")
    parser.add_argument("--diagnostics", type=Path)
    args = parser.parse_args()
    with tempfile.TemporaryDirectory(prefix="reamier-gpu-") as directory:
        root = Path(directory)
        colors = [(255, 0, 0, 255), (0, 255, 0, 255), (0, 0, 255, 255),
                  (255, 255, 0, 255), (255, 0, 255, 255), (0, 255, 255, 255)]
        for name, color in [("red", colors[0]), ("blue", colors[2]), ("half-red", (255, 0, 0, 128)),
                            ("half-blue", (0, 0, 255, 128)), ("clear", (120, 70, 20, 0))]:
            encode(root, name, [color] * 25)
        encode(root, "sequence", colors + [colors[0]] * 19)
        pattern = root / "pattern.rgba"
        pattern.write_bytes(bytes(component for y in range(9) for x in range(13)
                                  for component in ((x * 37) % 256, (y * 53) % 256, ((x + y) * 29) % 256,
                                                    (x * 19 + y * 41) % 256)) * 25)
        subprocess.run(["ffmpeg", "-v", "error", "-f", "rawvideo", "-pixel_format", "rgba",
                        "-video_size", "13x9", "-framerate", "25", "-i", str(pattern),
                        "-c:v", "ffv1", "-threads", "1", "-pix_fmt", "bgra", str(root / "pattern.mkv")],
                       check=True, timeout=30)
        diagnostics = args.diagnostics.resolve() if args.diagnostics else root / "diagnostics.json"
        diagnostics.parent.mkdir(parents=True, exist_ok=True)
        result = subprocess.run([str(args.executable.resolve()), str(root), args.device, str(diagnostics)], timeout=120,
                                env={**os.environ, "REAMIER_KERNEL_CACHE": str(root / "kernels")})
        if diagnostics.is_file():
            data = json.loads(diagnostics.read_text(encoding="utf-8"))
            print(json.dumps(data, indent=2))
        return result.returncode


if __name__ == "__main__":
    raise SystemExit(main())
