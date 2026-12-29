# SPDX-License-Identifier: GPL-3.0-or-later
"""Generate a verified VFR, long-GOP, B-frame original for the native Viewer."""
import json
from pathlib import Path
import subprocess
import sys
import tempfile


with tempfile.TemporaryDirectory(prefix="reamier-ram-preview-") as folder:
    target = Path(folder) / "original.mp4"
    # An interior pixel identifies the source sample. Keep the palette
    # independent of output ordinals, seek order and timestamp gaps.
    raw = b"".join(bytes((20 + i, 30 + (i * 73) % 200, 40 + (i * 13) % 200)) * (96 * 64)
                   for i in range(140))
    subprocess.run(["ffmpeg", "-v", "error", "-f", "rawvideo", "-pixel_format", "rgb24",
                    "-video_size", "96x64", "-framerate", "30", "-i", "pipe:0",
                    "-vf", r"setpts=N+3*gte(N\,5)+2*gte(N\,9)", "-fps_mode", "vfr",
                    "-c:v", "libx264", "-crf", "12", "-bf", "3", "-g", "120",
                    "-x264-params", "scenecut=0:b-adapt=0", "-threads", "1",
                    "-pix_fmt", "yuv420p", "-video_track_timescale", "90000",
                    "-colorspace", "bt709", "-color_primaries", "bt709", "-color_trc", "bt709",
                    str(target)], input=raw, check=True, timeout=30)
    frames = json.loads(subprocess.check_output([
        "ffprobe", "-v", "error", "-select_streams", "v:0", "-show_entries",
        "frame=pts,key_frame,pict_type", "-of", "json", str(target)], timeout=30))["frames"]
    assert [f["pts"] for f in frames[:128]] == [3000 * (i + 3 * (i >= 5) + 2 * (i >= 9)) for i in range(128)]
    assert [i for i, f in enumerate(frames) if f["key_frame"]] == [0, 120]
    assert any(f["pict_type"] == "B" for f in frames)
    subprocess.run([sys.argv[1], "--preview", str(target)], check=True, timeout=90)
    assert list(target.parent.iterdir()) == [target], "Viewer modified the source directory"
