#!/usr/bin/env python3
"""Generate exact RGBA fixtures with FFmpeg and execute the renderer tests."""
# This is free and unencumbered software released into the public domain.

from pathlib import Path
import importlib.util
import json
import shutil
import subprocess
import sys
import tempfile


def encode(root, name, colors, width=16, height=16, rate="25"):
    raw = root / f"{name}.rgba"
    raw.write_bytes(b"".join(bytes(color) * width * height for color in colors))
    subprocess.run([
        "ffmpeg", "-v", "error", "-f", "rawvideo", "-pixel_format", "rgba",
        "-video_size", f"{width}x{height}", "-framerate", rate, "-i", str(raw),
        "-c:v", "ffv1", "-threads", "1", "-pix_fmt", "bgra", str(root / f"{name}.mkv"),
    ], check=True, timeout=30)


def main():
    if len(sys.argv) not in (2, 3):
        raise SystemExit("usage: run_render_tests.py RENDER_TEST_EXECUTABLE [FIXTURE_ROOT]")
    fixture_root = Path(sys.argv[2]) if len(sys.argv) == 3 else None
    if fixture_root:
        fixture_root.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory(prefix="reamier-render-", dir=fixture_root) as directory:
        root = Path(directory)
        colors = [(255, 0, 0, 255), (0, 255, 0, 255), (0, 0, 255, 255),
                  (255, 255, 0, 255), (255, 0, 255, 255), (0, 255, 255, 255)]
        encode(root, "sequence", colors)
        encode(root, "ntsc", colors + colors[:2], rate="30000/1001")
        for name, color in [("red", colors[0]), ("blue", colors[2]), ("white", (255, 255, 255, 255)),
                            ("half-white", (255, 255, 255, 128)), ("clear", (120, 70, 20, 0))]:
            encode(root, name, [color] * 25)
        encode(root, "landscape", [colors[0]] * 25, 16, 8)
        still_raw = root / "still.rgba"
        still_raw.write_bytes(bytes((255, 0, 0, 128)) * 256)
        still = root / "still.png"
        subprocess.run([
            "ffmpeg", "-v", "error", "-f", "rawvideo", "-pixel_format", "rgba",
            "-video_size", "16x16", "-i", str(still_raw), "-frames:v", "1",
            "-c:v", "png", "-pix_fmt", "rgba", str(still),
        ], check=True, timeout=30)
        script = Path(__file__).resolve().parents[2] / "tools" / "normalize_media.py"
        spec = importlib.util.spec_from_file_location("normalize_media", script)
        normalizer = importlib.util.module_from_spec(spec)
        spec.loader.exec_module(normalizer)
        manifest_path = normalizer.normalize(still, root / "prepared", "25")
        manifest = json.loads(manifest_path.read_text(encoding="utf-8"))
        if not manifest["is_still_image"] or manifest["normalized_frame_count"] != 1:
            raise AssertionError("PNG preparation did not preserve explicit still-image semantics")
        shutil.copyfile(manifest_path.parent / manifest["output_file"], root / "still.mkv")
        shutil.copyfile(root / "red.mkv", root / "mutable.mkv")
        (root / "broken.mkv").write_bytes(b"This is not video")
        return subprocess.run([sys.argv[1], str(root)], check=False, timeout=90).returncode


if __name__ == "__main__":
    raise SystemExit(main())
