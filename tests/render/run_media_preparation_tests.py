#!/usr/bin/env python3
# SPDX-License-Identifier: Unlicense
from pathlib import Path
import subprocess
import sys
import tempfile
import wave

from run_render_tests import encode


def main():
    if len(sys.argv) != 2:
        raise SystemExit("usage: run_media_preparation_tests.py TEST_EXECUTABLE")
    script = Path(__file__).resolve().parents[2] / "tools" / "normalize_media.py"
    with tempfile.TemporaryDirectory(prefix="reamier-preparation-") as directory:
        root = Path(directory)
        encode(root, "red", [(255, 0, 0, 255)] * 25)
        encode(root, "blue", [(0, 0, 255, 255)] * 25)
        # The packaged FFmpeg intentionally has no avdevice/lavfi input. Keep
        # this finite audio fixture independent of optional capture devices.
        silence = root / "silence.wav"
        with wave.open(str(silence), "wb") as audio:
            audio.setnchannels(1)
            audio.setsampwidth(2)
            audio.setframerate(48000)
            audio.writeframes(bytes(48000 * 2 * 2))
        subprocess.run(["ffmpeg", "-v", "error", "-itsoffset", "0.5", "-i", str(root / "red.mkv"),
                        "-i", str(silence), "-map", "0:v:0", "-map", "1:a:0",
                        "-c:v", "copy", "-c:a", "pcm_s16le", "-t", "2", str(root / "audio-tail.mkv")],
                       check=True, timeout=30)
        subprocess.run(["ffmpeg", "-v", "error", "-i", str(root / "red.mkv"),
                        "-frames:v", "1", "-c:v", "png", "-pix_fmt", "rgba", str(root / "still.png")],
                       check=True, timeout=30)
        (root / "slow_normalizer.py").write_text(
            "from pathlib import Path\nimport sys,time\n"
            "cache=Path(sys.argv[2]); cache.mkdir(parents=True,exist_ok=True)\n"
            "(cache/'started').write_text('started')\ntime.sleep(30)\n",
            encoding="utf-8",
        )
        return subprocess.run([sys.argv[1], str(root), str(script), sys.executable], timeout=60).returncode


if __name__ == "__main__":
    raise SystemExit(main())
