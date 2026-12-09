#!/usr/bin/env python3
"""Run native extracted-WAV provenance, source timing, and Sound restoration tests."""
# SPDX-License-Identifier: Unlicense
from __future__ import annotations

import argparse
import hashlib
import json
import os
from pathlib import Path
import subprocess
import sys
import uuid
import wave

from run_host_tests import default_runtime, media_tool, runtime_environment, validate_runtime


def sha256(path: Path) -> str:
    return hashlib.sha256(path.read_bytes()).hexdigest()


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--reaper", type=Path, required=True)
    parser.add_argument("--bridge", type=Path, required=True)
    parser.add_argument("--extension", type=Path, required=True)
    parser.add_argument("--runtime", type=Path, default=default_runtime())
    parser.add_argument("--work-dir", type=Path, default=Path("build/video-reference-tests"))
    parser.add_argument("--timeout", type=float, default=120)
    args = parser.parse_args()
    try:
        runtime = validate_runtime(args.runtime, required=sys.platform == "win32")
        ffmpeg, ffprobe = media_tool("ffmpeg", runtime), media_tool("ffprobe", runtime)
    except ValueError as error:
        parser.error(str(error))
    environment = runtime_environment(os.environ, runtime)
    fixtures = args.work_dir.resolve() / "fixtures-reference" / uuid.uuid4().hex
    fixtures.mkdir(parents=True)
    raw = fixtures / "reference.rgba"
    colors = [(255, 0, 0, 255)] * 30 + [(0, 255, 0, 255)] * 30 + [(0, 0, 255, 255)] * 30
    raw.write_bytes(b"".join(bytes(color) * 16 * 16 for color in colors))
    original_audio = fixtures / "original_audio.wav"
    with wave.open(str(original_audio), "wb") as audio:
        audio.setnchannels(2)
        audio.setsampwidth(2)
        audio.setframerate(48000)
        audio.writeframes(b"\x00\x10\x00\x10" * (48000 * 3))
    video = fixtures / "original_video.mkv"
    subprocess.run([ffmpeg, "-v", "error", "-f", "rawvideo", "-pixel_format", "rgba", "-video_size", "16x16",
                    "-framerate", "30", "-i", str(raw), "-i", str(original_audio), "-c:v", "ffv1", "-threads", "1",
                    "-pix_fmt", "bgra", "-c:a", "pcm_s16le", "-shortest", str(video)],
                   check=True, timeout=30, env=environment)
    extracted = fixtures / "extracted_at_video_second_1.wav"
    subprocess.run([ffmpeg, "-v", "error", "-i", str(video), "-map", "0:a:0", "-vn",
                    "-af", "atrim=start_sample=48000,asetpts=PTS-STARTPTS",
                    "-c:a", "pcm_s16le", str(extracted)], check=True, timeout=30, env=environment)
    media = json.loads(subprocess.check_output([ffprobe, "-v", "error", "-show_streams", "-show_format", "-of", "json",
                                               str(extracted)], env=environment))
    if [stream["codec_type"] for stream in media["streams"]] != ["audio"] or abs(float(media["format"]["duration"]) - 2) > 1 / 48000:
        raise AssertionError("The extracted fixture must contain only two seconds of native WAV audio")
    originals = {str(path): sha256(path) for path in (video, extracted)}
    environment["REAMIER_REFERENCE_VIDEO"] = str(video)
    environment["REAMIER_REFERENCE_AUDIO"] = str(extracted)
    command = [sys.executable, str(Path(__file__).with_name("run_host_tests.py")), "--reaper", str(args.reaper),
               "--bridge", str(args.bridge), "--extension", str(args.extension), "--work-dir", str(args.work_dir),
               "--script", str(Path(__file__).with_name("video_reference.lua")), "--timeout", str(args.timeout)]
    if runtime:
        command += ["--runtime", str(runtime)]
    process = subprocess.run(command, env=environment, stdout=subprocess.PIPE, stderr=subprocess.PIPE, text=True)
    if process.stderr:
        print(process.stderr, file=sys.stderr, end="")
    try:
        summary = json.loads(process.stdout)
        result_path = Path(summary["result"])
        result = json.loads(result_path.read_text(encoding="utf-8"))
    except (ValueError, KeyError, OSError):
        print(process.stdout, end="")
        return 1
    originals_preserved = all(sha256(Path(path)) == value for path, value in originals.items())
    final = {"passed": process.returncode == 0 and bool(result.get("passed")) and originals_preserved,
             "run_id": result["run_id"], "native_result": str(result_path), "source_origin": 1,
             "audio_only_extraction_verified": True, "originals_preserved": originals_preserved,
             "original_sha256": originals, "ui_interaction_verified": False, "file_picker_verified": False,
             "report": result.get("report")}
    destination = result_path.parent / "video_reference_result.json"
    destination.write_text(json.dumps(final, indent=2) + "\n", encoding="utf-8")
    print(json.dumps({"passed": final["passed"], "run_id": final["run_id"], "result": str(destination)}, indent=2))
    return 0 if final["passed"] else 1


if __name__ == "__main__":
    raise SystemExit(main())
