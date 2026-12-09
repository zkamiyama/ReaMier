#!/usr/bin/env python3
"""Verify CLI discovery and honest native-source capabilities in actual REAPER.

The native decoder remains REAPER-owned. Fixture CLI FFmpeg and REAPER's loaded
codec libraries are separate dependencies. This does not verify a Windows GUI.
"""
# SPDX-License-Identifier: Unlicense
from __future__ import annotations

import argparse
import contextlib
import json
import os
from pathlib import Path
import subprocess
import sys
import wave

from run_host_tests import default_runtime, media_tool, runtime_environment, validate_runtime


def fixtures(directory: Path, ffmpeg: str, environment: dict[str, str]) -> tuple[Path, Path]:
    directory.mkdir(parents=True, exist_ok=True)
    audio = directory / "tone.wav"
    with wave.open(str(audio), "wb") as output:
        output.setparams((1, 2, 48000, 0, "NONE", "not compressed"))
        output.writeframes(b"\x00\x10" * 96000)
    video = directory / "native-video.mkv"
    subprocess.run([ffmpeg, "-v", "error", "-y", "-f", "rawvideo", "-pix_fmt", "rgba", "-s", "16x16",
                    "-framerate", "30", "-i", "pipe:0", "-i", str(audio), "-map", "0:v:0", "-map", "1:a:0",
                    "-c:v", "ffv1", "-pix_fmt", "bgr0", "-c:a", "pcm_s16le", "-af", "asetnsamples=n=480:p=0",
                    str(video)], input=bytes((0, 0, 255, 255)) * 256 * 60,
                   check=True, env=environment, capture_output=True)
    image = directory / "native-image.png"
    subprocess.run([ffmpeg, "-v", "error", "-y", "-i", str(video), "-frames:v", "1", "-an",
                    "-c:v", "png", str(image)], check=True, env=environment, capture_output=True)
    return video, image


@contextlib.contextmanager
def reaper_directory_pair(resources: Path, ffmpeg: str, ffprobe: str):
    # POSIX symlinks preserve each CLI's installed dependent-library resolution.
    # Windows CI verifies directory priority with mocks; real Windows runs use
    # the runtime pair in place, without copying its DLL graph into UserPlugins.
    installed = []
    try:
        if sys.platform != "win32":
            directory = resources / "UserPlugins"
            directory.mkdir(parents=True, exist_ok=True)
            for name, target in (("ffmpeg", ffmpeg), ("ffprobe", ffprobe)):
                destination = directory / name
                if destination.exists() or destination.is_symlink():
                    raise RuntimeError(f"Refusing to replace a pre-existing test-resource tool: {destination}")
                destination.symlink_to(Path(target).resolve())
                installed.append(destination)
        yield sys.platform != "win32"
    finally:
        for path in installed:
            path.unlink(missing_ok=True)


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
    args = parser.parse_args()
    try:
        args.runtime = validate_runtime(args.runtime, required=sys.platform == "win32")
        ffmpeg = media_tool("ffmpeg", args.runtime, args.ffmpeg)
        ffprobe = media_tool("ffprobe", args.runtime, args.ffprobe)
    except ValueError as error:
        parser.error(str(error))
    environment = runtime_environment(os.environ, args.runtime)
    environment.pop("REAMIER_FFMPEG", None)
    environment.pop("REAMIER_FFPROBE", None)
    work = args.work_dir.resolve()
    video, image = fixtures(work / "fixtures-decoder", ffmpeg, environment)
    environment["REAMIER_DECODER_VIDEO"] = str(video)
    environment["REAMIER_DECODER_IMAGE"] = str(image)
    runner = Path(__file__).with_name("run_host_tests.py")
    script = Path(__file__).with_name("decoder_capabilities.lua")
    runtime_args = ["--runtime", str(args.runtime)] if args.runtime else []
    results, failures = [], []
    for scenario in ("available", "invalid_explicit_override"):
        child = environment.copy()
        child["REAMIER_DECODER_EXPECT_TOOLS"] = "1" if scenario == "available" else "0"
        if scenario != "available":
            child["REAMIER_FFMPEG"] = str(work / "intentionally-missing-ffmpeg")
            child["REAMIER_FFPROBE"] = str(work / "intentionally-missing-ffprobe")
        with reaper_directory_pair(work / "resources", ffmpeg, ffprobe) as directory_priority_checked:
            process = subprocess.run([sys.executable, str(runner), "--reaper", str(args.reaper), "--bridge", str(args.bridge),
                                      "--extension", str(args.extension), "--work-dir", str(work), "--timeout", str(args.timeout),
                                      "--script", str(script), *runtime_args], env=child, capture_output=True, text=True)
        if process.stderr:
            print(process.stderr, file=sys.stderr, end="")
        summary = json.loads(process.stdout)
        result_path = Path(summary["result"])
        result = json.loads(result_path.read_text())
        report = result.get("report") or {}
        capabilities = report.get("capabilities", {})
        cli = capabilities.get("ffmpeg_cli", {})
        checks = {
            "runner_passed": process.returncode == 0 and result.get("passed") is True,
            "cli_availability": cli.get("available") == (scenario == "available"),
            "native_independent_decode_not_claimed": capabilities.get("native_arbitrary_time_video_decode") is False,
            "native_video_opened": report.get("native_video", {}).get("available") is True,
            "native_image_opened": report.get("native_image", {}).get("available") is True,
            "missing_source_reported": report.get("native_missing", {}).get("available") is False,
            "no_project_input_claim": report.get("native_video", {}).get("arbitrary_time_video_decode") is False,
        }
        if scenario == "available" and directory_priority_checked:
            checks["reaper_directory_cli_preferred"] = cli.get("source") == "REAPER directory CLI"
        if scenario != "available":
            checks["explicit_override_error"] = bool(cli.get("error")) and "explicit" in cli["error"].lower()
            checks["preparation_error_matches_selection"] = report.get("video_prepare_error") == cli.get("error")
        failures.extend(scenario + ": " + name for name, passed in checks.items() if not passed)
        results.append({"scenario": scenario, "run_id": result["run_id"], "host_result": str(result_path),
                        "checks": checks, "lua_checks": len(report.get("checks", []))})
    final = {"passed": not failures, "runs": results, "failures": failures,
             "windows_native_run": sys.platform == "win32", "ui_interaction_verified": False}
    destination = Path(results[-1]["host_result"]).parent / "decoder_capabilities_results.json"
    destination.write_text(json.dumps(final, indent=2) + "\n")
    print(json.dumps({"passed": final["passed"], "result": str(destination), "runs": results, "failures": failures}, indent=2))
    return 0 if final["passed"] else 1


if __name__ == "__main__":
    raise SystemExit(main())
