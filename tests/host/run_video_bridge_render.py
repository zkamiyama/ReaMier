#!/usr/bin/env python3
"""Opt-in native REAPER video output test using a user-supplied installation.

Fixture creation and inspection use the selected CLI FFmpeg/ffprobe. REAPER's
--sink ffmpeg encoder is provided by REAPER itself and is a separate dependency.
"""
# SPDX-License-Identifier: Unlicense
from __future__ import annotations

import argparse
import hashlib
import json
import os
from pathlib import Path
import subprocess
import sys

from run_host_tests import default_runtime, media_tool, runtime_environment, validate_runtime


def command(args: list[str], **kwargs) -> subprocess.CompletedProcess:
    return subprocess.run(args, check=True, stdout=subprocess.PIPE, stderr=subprocess.PIPE, **kwargs)


def fixtures(directory: Path, ffmpeg: str, environment: dict[str, str]) -> None:
    directory.mkdir(parents=True, exist_ok=True)
    for name, rgba in (("blue", (0, 0, 255, 255)), ("red", (255, 0, 0, 255)),
                       ("green", (0, 255, 0, 255))):
        frame = bytes(rgba) * (16 * 16)
        command([ffmpeg, "-v", "error", "-y", "-f", "rawvideo", "-pix_fmt", "rgba",
                 "-s", "16x16", "-framerate", "30", "-i", "pipe:0", "-frames:v", "60",
                 "-c:v", "ffv1", "-pix_fmt", "bgr0", str(directory / f"{name}.mkv")], input=frame * 60, env=environment)
        command([ffmpeg, "-v", "error", "-y", "-f", "rawvideo", "-pix_fmt", "rgba",
                 "-s", "16x16", "-i", "pipe:0", "-frames:v", "1", "-c:v", "png",
                 str(directory / f"{name}.png")], input=frame, env=environment)


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--reaper", type=Path, required=True)
    parser.add_argument("--bridge", type=Path, required=True)
    parser.add_argument("--extension", type=Path, required=True)
    parser.add_argument("--runtime", type=Path, default=default_runtime())
    parser.add_argument("--ffmpeg", type=Path, help="CLI fixture tool; overrides runtime/bin/ffmpeg")
    parser.add_argument("--ffprobe", type=Path, help="CLI inspection tool; overrides runtime/bin/ffprobe")
    parser.add_argument("--work-dir", type=Path, default=Path("build/host-tests"))
    parser.add_argument("--timeout", type=float, default=120)
    parser.add_argument("--sink", choices=("gif", "ffmpeg"), default="gif")
    args = parser.parse_args()
    try:
        args.runtime = validate_runtime(args.runtime, required=sys.platform == "win32")
        ffmpeg, ffprobe = media_tool("ffmpeg", args.runtime, args.ffmpeg), media_tool("ffprobe", args.runtime, args.ffprobe)
    except ValueError as error:
        parser.error(str(error))
    environment = runtime_environment(os.environ, args.runtime)
    fixture_dir = args.work_dir.resolve() / "fixtures-video"
    fixtures(fixture_dir, ffmpeg, environment)
    environment["REAMIER_VIDEO_FIXTURES"] = str(fixture_dir)
    environment["REAMIER_NATIVE_SINK"] = args.sink
    runner = Path(__file__).with_name("run_host_tests.py")
    script = Path(__file__).with_name("video_bridge_render.lua")
    runtime_arguments = ["--runtime", str(args.runtime)] if args.runtime else []
    process = subprocess.run([sys.executable, str(runner), "--reaper", str(args.reaper),
                              "--bridge", str(args.bridge), "--extension", str(args.extension),
                              "--work-dir", str(args.work_dir), "--timeout", str(args.timeout),
                              "--script", str(script), *runtime_arguments], env=environment, capture_output=True, text=True)
    print(process.stdout, end="")
    if process.stderr:
        print(process.stderr, file=sys.stderr, end="")
    try:
        runner_result = json.loads(process.stdout)
        result_path = Path(runner_result["result"])
        result = json.loads(result_path.read_text())
    except (ValueError, KeyError, OSError) as error:
        print(f"Runner did not produce a valid result: {error}", file=sys.stderr)
        return 1
    report = result.get("report") or {}
    pixel_results = []
    failures = []
    decoded_outputs = {}
    if process.returncode != 0:
        failures.append("REAPER scenario runner failed")
    for case in report.get("cases", []):
        targets = [Path(path) for path in case.get("targets", "").split(";") if path]
        output = next((path for path in targets if path.exists()), None)
        if output is None:
            failures.append(case["name"] + ": native rendered output is missing")
            continue
        decoded_outputs[case["name"]] = output
        try:
            probe = json.loads(command([ffprobe, "-v", "error", "-show_streams", "-show_format",
                                        "-of", "json", str(output)], env=environment).stdout)
            video = next(stream for stream in probe["streams"] if stream["codec_type"] == "video")
            pixels = command([ffmpeg, "-v", "error", "-i", str(output), "-vf",
                              "format=rgb24,crop=1:1:floor(iw/2):floor(ih/2)",
                              "-fps_mode", "passthrough", "-pix_fmt", "rgb24",
                              "-f", "rawvideo", "pipe:1"], env=environment).stdout
            expected = case["expected_rgb"]
            observed = [list(pixels[i:i + 3]) for i in range(0, len(pixels), 3)]
            errors = [max(abs(pixel[c] - expected[c]) for c in range(3)) for pixel in observed]
            valid = bool(observed) and len(pixels) % 3 == 0 and max(errors) <= 2
            pixel_results.append({"case": case["name"], "output": str(output), "expected": expected,
                                  "first": observed[0] if observed else None,
                                  "last": observed[-1] if observed else None,
                                  "decoded_frames": len(observed), "maximum_channel_error": max(errors) if errors else None,
                                  "codec": video.get("codec_name"), "width": video.get("width"),
                                  "height": video.get("height"), "passed": valid, "ffprobe": probe})
            if not valid:
                failures.append(case["name"] + ": pixels do not match expected composite")
        except (subprocess.CalledProcessError, KeyError, StopIteration, ValueError) as error:
            failures.append(case["name"] + ": " + str(error))
    if len(pixel_results) != 9:
        failures.append("Not all nine native video cases were verified")
    baseline_comparison = None
    control_comparison = None
    native_cases = ("native_stack_baseline", "native_stack_control", "native_stack_transparent")
    if all(name in decoded_outputs for name in native_cases):
        try:
            decoded = {}
            for name in native_cases:
                decoded[name] = command([ffmpeg, "-v", "error", "-i", str(decoded_outputs[name]),
                                         "-frames:v", "1", "-pix_fmt", "rgb24", "-f", "rawvideo", "pipe:1"], env=environment).stdout
            def compare(name: str) -> dict:
                baseline, actual = decoded["native_stack_baseline"], decoded[name]
                return {"identical": bool(baseline) and baseline == actual,
                        "baseline_sha256": hashlib.sha256(baseline).hexdigest(),
                        "compared_sha256": hashlib.sha256(actual).hexdigest(),
                        "decoded_bytes": [len(baseline), len(actual)],
                        "maximum_channel_error": max((abs(a - b) for a, b in zip(baseline, actual)), default=0)}
            control_comparison = compare("native_stack_control")
            baseline_comparison = compare("native_stack_transparent")
            if not control_comparison["identical"]:
                failures.append("Native-only control changed between renders; the fixture is unstable")
            if not baseline_comparison["identical"]:
                failures.append("Transparent Master bridge changed the native composite's decoded full frame")
        except subprocess.CalledProcessError as error:
            failures.append("Cannot decode the native baseline/control: " + str(error))
    final = {"passed": not failures, "run_id": result["run_id"], "host_result": str(result_path),
             "fixture_tools": {"ffmpeg": ffmpeg, "ffprobe": ffprobe,
                               "ffmpeg_version": command([ffmpeg, "-version"], env=environment).stdout.decode(errors="replace").splitlines()[0]},
             "native_encoder": "REAPER-selected sink; separate from the fixture CLI FFmpeg",
             "pixel_results": pixel_results, "native_baseline_comparison": baseline_comparison,
             "native_control_comparison": control_comparison,
             "failures": failures, "ui_interaction_verified": False}
    destination = result_path.parent / "native_video_pixels.json"
    destination.write_text(json.dumps(final, indent=2) + "\n")
    print(json.dumps({"passed": final["passed"], "result": str(destination), "failures": failures}, indent=2))
    return 0 if final["passed"] else 1


if __name__ == "__main__":
    raise SystemExit(main())
