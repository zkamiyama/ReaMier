#!/usr/bin/env python3
"""Compare native and ReaMier timing for one positive-first-PTS Matroska fixture."""
# SPDX-License-Identifier: Unlicense
from __future__ import annotations

import argparse
from fractions import Fraction
import json
import os
from pathlib import Path
import subprocess
import sys
import wave

from run_host_tests import default_runtime, media_tool, runtime_environment, validate_runtime


def command(arguments: list[str], **kwargs) -> subprocess.CompletedProcess:
    return subprocess.run(arguments, check=True, stdout=subprocess.PIPE, stderr=subprocess.PIPE, **kwargs)


def make_fixture(directory: Path, ffmpeg: str, ffprobe: str, environment: dict[str, str],
                 audio_tail: bool = False) -> tuple[Path, dict, list]:
    directory.mkdir(parents=True, exist_ok=True)
    audio = directory / ("audio_epoch_zero_tail.wav" if audio_tail else "audio_epoch_zero.wav")
    with wave.open(str(audio), "wb") as output:
        output.setparams((1, 2, 48000, 0, "NONE", "not compressed"))
        output.writeframes(b"\x00\x10" * (96000 if audio_tail else 72000))
    colors = [[16 + index * 7, 192 - index * 3, 32 + index * 5] for index in range(30)]
    raw = b"".join(bytes((*color, 255)) * 256 for color in colors)
    output = directory / ("video_starts_at_half_second_audio_tail.mkv" if audio_tail else "video_starts_at_half_second.mkv")
    command([ffmpeg, "-v", "error", "-y", "-itsoffset", "0.5", "-f", "rawvideo",
             "-pix_fmt", "rgba", "-s", "16x16", "-framerate", "30", "-i", "pipe:0",
             "-i", str(audio), "-map", "0:v:0", "-map", "1:a:0", "-fps_mode", "passthrough",
             "-c:v", "ffv1", "-pix_fmt", "bgr0", "-c:a", "pcm_s16le", "-t", "2" if audio_tail else "1.5", str(output)],
            input=raw, env=environment)
    probe = json.loads(command([ffprobe, "-v", "error", "-show_streams", "-show_format", "-show_frames",
                               "-show_entries", "frame=media_type,pts_time,best_effort_timestamp_time,duration_time:stream=index,codec_type,codec_name,start_time,time_base:format=start_time,duration",
                               "-of", "json", str(output)], env=environment).stdout)
    video = [frame for frame in probe["frames"] if frame["media_type"] == "video"]
    audio_frames = [frame for frame in probe["frames"] if frame["media_type"] == "audio"]
    assert Fraction(probe["format"]["start_time"]) == 0, "Fixture container epoch is not zero"
    assert Fraction(audio_frames[0]["pts_time"]) == 0, "Fixture audio does not start at zero"
    assert Fraction(video[0]["pts_time"]) == Fraction(1, 2), "Fixture video does not start at 0.5s"
    assert len(video) == 30, "Fixture gained or lost video frames"
    assert Fraction(probe["format"]["duration"]) == (2 if audio_tail else Fraction(3, 2)), "Unexpected fixture duration"
    return output, probe, colors


def decode(output: Path, ffmpeg: str, ffprobe: str, environment: dict[str, str], colors: list) -> list[dict]:
    probe = json.loads(command([ffprobe, "-v", "error", "-select_streams", "v:0", "-show_frames",
                               "-show_entries", "frame=best_effort_timestamp_time", "-of", "json", str(output)],
                              env=environment).stdout)
    pixels = command([ffmpeg, "-v", "error", "-i", str(output), "-vf",
                      "format=rgb24,crop=1:1:floor(iw/2):floor(ih/2)", "-fps_mode", "passthrough",
                      "-pix_fmt", "rgb24", "-f", "rawvideo", "pipe:1"], env=environment).stdout
    assert len(pixels) == len(probe["frames"]) * 3, "Decoded pixels and frame timestamps disagree"
    palette = [[0, 0, 0], *colors]
    result = []
    for index, frame in enumerate(probe["frames"]):
        pixel = list(pixels[index * 3:index * 3 + 3])
        errors = [max(abs(a - b) for a, b in zip(pixel, color)) for color in palette]
        nearest = min(range(len(errors)), key=errors.__getitem__)
        result.append({"output_frame": index, "time": frame["best_effort_timestamp_time"], "rgb": pixel,
                       "source_frame": nearest - 1, "palette_error": errors[nearest]})
    return result


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--reaper", type=Path, required=True)
    parser.add_argument("--bridge", type=Path, required=True)
    parser.add_argument("--extension", type=Path, required=True)
    parser.add_argument("--runtime", type=Path, default=default_runtime())
    parser.add_argument("--ffmpeg", type=Path)
    parser.add_argument("--ffprobe", type=Path)
    parser.add_argument("--work-dir", type=Path, default=Path("build/host-tests"))
    parser.add_argument("--timeout", type=float, default=120)
    parser.add_argument("--audio-tail", action="store_true", help="Keep video ending at 1.5s, but extend audio and render to 2s")
    args = parser.parse_args()
    try:
        args.runtime = validate_runtime(args.runtime, required=sys.platform == "win32")
        ffmpeg, ffprobe = media_tool("ffmpeg", args.runtime, args.ffmpeg), media_tool("ffprobe", args.runtime, args.ffprobe)
    except ValueError as error:
        parser.error(str(error))
    environment = runtime_environment(os.environ, args.runtime)
    fixture, source_probe, colors = make_fixture(args.work_dir.resolve() / "fixtures-time-origin", ffmpeg, ffprobe,
                                                environment, args.audio_tail)
    environment["REAMIER_TIME_ORIGIN_FIXTURE"] = str(fixture)
    environment["REAMIER_TIME_ORIGIN_DURATION"] = "2" if args.audio_tail else "1.5"
    runtime_arguments = ["--runtime", str(args.runtime)] if args.runtime else []
    runner = Path(__file__).with_name("run_host_tests.py")
    script = Path(__file__).with_name("video_time_origin.lua")
    process = subprocess.run([sys.executable, str(runner), "--reaper", str(args.reaper), "--bridge", str(args.bridge),
                              "--extension", str(args.extension), "--work-dir", str(args.work_dir),
                              "--timeout", str(args.timeout), "--script", str(script), *runtime_arguments],
                             env=environment, capture_output=True, text=True)
    print(process.stdout, end="")
    if process.stderr:
        print(process.stderr, file=sys.stderr, end="")
    summary = json.loads(process.stdout)
    result_path = Path(summary["result"])
    result = json.loads(result_path.read_text())
    failures = [] if process.returncode == 0 else ["REAPER scenario runner failed"]
    observations = {}
    for case in (result.get("report") or {}).get("cases", []):
        output = next((Path(path) for path in case["targets"].split(";") if Path(path).is_file()), None)
        if output is None:
            failures.append(case["name"] + ": native output is missing")
        else:
            observations[case["name"]] = decode(output, ffmpeg, ffprobe, environment, colors)
    if len(observations) != 3:
        failures.append("Not all three output sequences were observed")
    comparisons = {}
    if "native_sound" in observations:
        native = observations["native_sound"]
        for name, frames in observations.items():
            matches = len(frames) == len(native) and all(a["time"] == b["time"] and a["source_frame"] == b["source_frame"]
                                                       for a, b in zip(native, frames))
            differences = [{"output_frame": i, "time": a["time"], "native_source_frame": a["source_frame"],
                            "compared_source_frame": b["source_frame"]} for i, (a, b) in enumerate(zip(native, frames))
                           if a["time"] != b["time"] or a["source_frame"] != b["source_frame"]]
            comparisons[name] = {"same_timing_as_native": matches, "frames": len(frames), "differences": differences,
                                 "maximum_palette_error": max((frame["palette_error"] for frame in frames), default=0)}
            if comparisons[name]["maximum_palette_error"] > 3:
                failures.append(name + ": decoded color does not identify a fixture frame within tolerance")
            if len(frames) != (60 if args.audio_tail else 45):
                failures.append(name + ": unexpected output frame count")
            if not matches:
                failures.append(name + ": source-frame timing differs from native Sound")
    final = {"passed": not failures, "run_id": result["run_id"], "host_result": str(result_path),
             "fixture": str(fixture), "fixture_probe": source_probe, "source_colors": colors,
             "audio_tail": args.audio_tail,
             "observations": observations, "comparisons": comparisons, "black_source_frame_id": -1,
             "failures": failures, "ui_interaction_verified": False}
    destination = result_path.parent / "video_time_origin_pixels.json"
    destination.write_text(json.dumps(final, indent=2) + "\n")
    print(json.dumps({"passed": final["passed"], "result": str(destination), "failures": failures}, indent=2))
    return 0 if final["passed"] else 1


if __name__ == "__main__":
    raise SystemExit(main())
