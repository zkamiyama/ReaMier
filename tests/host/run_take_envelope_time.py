#!/usr/bin/env python3
"""Compare native Take-FX rendered PCM against independent envelope-time candidates.

This is an opt-in test with an explicitly supplied REAPER executable. The common
host runner retains a separate persistent configuration and licensing state.
"""
# SPDX-License-Identifier: Unlicense
from __future__ import annotations

import argparse
import array
import json
import math
import os
from pathlib import Path
import shutil
import statistics
import subprocess
import sys


def checked(command: list[str]) -> bytes:
    return subprocess.run(command, check=True, stdout=subprocess.PIPE, stderr=subprocess.PIPE).stdout


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--reaper", type=Path, required=True)
    parser.add_argument("--bridge", type=Path, required=True)
    parser.add_argument("--extension", type=Path)
    parser.add_argument("--work-dir", type=Path, default=Path("build/take-envelope-time"))
    parser.add_argument("--timeout", type=float, default=120)
    parser.add_argument("--expect-copy", choices=("default", "on", "off"), default="default")
    parser.add_argument("--reopen-after-split", action="store_true",
                        help="Compare a fresh project reload after native split to isolate processing caches")
    parser.add_argument("--block-probe", action="store_true", help="Use the direct slider1 PCM probe without interpolation")
    parser.add_argument("--require-native-split-pcm", action="store_true",
                        help="Also fail on native post-split PCM discontinuity; retained as an independent host diagnostic")
    args = parser.parse_args()
    ffmpeg, ffprobe = shutil.which("ffmpeg"), shutil.which("ffprobe")
    if not ffmpeg or not ffprobe:
        parser.error("ffmpeg and ffprobe are required to inspect native rendered PCM")
    environment = os.environ.copy()
    environment["REAMIER_TEST_TAKE_FX_COPY"] = args.expect_copy
    environment["REAMIER_TEST_REOPEN_SPLIT"] = "1" if args.reopen_after_split else "0"
    environment["REAMIER_TEST_BLOCK_PROBE"] = "1" if args.block_probe else "0"
    runner = Path(__file__).with_name("run_host_tests.py")
    command = [sys.executable, str(runner), "--reaper", str(args.reaper), "--bridge", str(args.bridge),
               "--work-dir", str(args.work_dir), "--timeout", str(args.timeout),
               "--script", str(Path(__file__).with_name("take_envelope_time.lua"))]
    if args.extension:
        command += ["--extension", str(args.extension)]
    process = subprocess.run(command, env=environment, stdout=subprocess.PIPE, stderr=subprocess.PIPE, text=True)
    if process.stderr:
        print(process.stderr, file=sys.stderr, end="")
    try:
        runner_summary = json.loads(process.stdout)
        result_path = Path(runner_summary["result"])
        result = json.loads(result_path.read_text(encoding="utf-8"))
    except (ValueError, KeyError, OSError) as error:
        print(process.stdout, end="")
        print(f"No valid host result: {error}", file=sys.stderr)
        return 1

    report = result.get("report") or {}
    failures: list[str] = []
    if process.returncode:
        failures.append("Native REAPER scenario runner failed")
    comparisons = []
    errors: dict[str, list[float]] = {}
    unsplit_errors: dict[str, list[float]] = {}
    by_case = {}
    for case in report.get("cases", []):
        outputs = [Path(path) for path in case.get("targets", "").split(";") if path]
        output = next((path for path in outputs if path.exists()), None)
        if output is None:
            failures.append(case["name"] + ": native WAV output is missing")
            continue
        try:
            probe = json.loads(checked([ffprobe, "-v", "error", "-show_streams", "-of", "json", str(output)]))
            stream = next(value for value in probe["streams"] if value["codec_type"] == "audio")
            sample_rate, channels = int(stream["sample_rate"]), int(stream["channels"])
            samples = array.array("f")
            samples.frombytes(checked([ffmpeg, "-v", "error", "-i", str(output),
                                      "-map", "0:a:0", "-c:a", "pcm_f32le", "-f", "f32le", "pipe:1"]))
            if sys.byteorder != "little":
                samples.byteswap()
            if sample_rate != 48000 or channels != 2:
                raise ValueError("native PCM sample rate/channel count changed")
            measured = []
            for point in case["probes"]:
                index = round((point["project_time"] - case["render_start"]) * sample_rate)
                if index < 2 or (index + 2) * channels >= len(samples):
                    raise ValueError("probe falls outside the rendered PCM extent")
                amplitude = statistics.median(samples[(index + delta) * channels] for delta in range(-2, 3))
                candidates = point.get("predictions") or {}
                candidate_errors = {name: abs(amplitude - expected) for name, expected in candidates.items()}
                for name, value in candidate_errors.items():
                    errors.setdefault(name, []).append(value)
                    if case["phase"] == "before":
                        unsplit_errors.setdefault(name, []).append(value)
                measured.append({**point, "sample_index": index, "native_amplitude": amplitude,
                                 "absolute_errors": candidate_errors})
            entry = {"name": case["name"], "output": str(output), "rate": case["rate"],
                     "source_offset": case["original_source_offset"], "phase": case["phase"],
                     "takes": case["takes"], "sample_rate": sample_rate, "channels": channels,
                     "sample_frames": len(samples) // channels, "probes": measured}
            comparisons.append(entry)
            by_case[case["name"]] = entry
        except (subprocess.CalledProcessError, KeyError, StopIteration, ValueError) as error:
            failures.append(case["name"] + ": " + str(error))

    def score(values_by_name: dict[str, list[float]]) -> dict:
        return {name: {"maximum_error": max(values), "rms_error": math.sqrt(sum(v * v for v in values) / len(values)),
                       "comparisons": len(values)} for name, values in values_by_name.items() if values}

    scores = score(unsplit_errors)
    expected = scores.get("scaled_local")
    tolerance = .025  # Also admits one 512-sample native processing block at rate 2.
    if not expected or expected["maximum_error"] > tolerance:
        failures.append("(project_time - item_start) * take_rate did not match unsplit native PCM")
    winner = min(scores, key=lambda name: scores[name]["rms_error"]) if scores else None
    if winner != "scaled_local":
        failures.append("A different envelope-time candidate matched the native output better")
    split_errors = []
    if args.expect_copy != "off":
        for name, after in by_case.items():
            if not name.endswith("_after"):
                continue
            before = by_case.get(name[:-6] + "_before")
            if before is None:
                continue
            maximum = max(abs(a["native_amplitude"] - b["native_amplitude"])
                          for a, b in zip(after["probes"], before["probes"]))
            api_maximum = max(abs(a["predictions"]["scaled_local"] - b["predictions"]["scaled_local"])
                              for a, b in zip(after["probes"], before["probes"]))
            split_errors.append({"case": name[:-6], "maximum_native_amplitude_error": maximum,
                                 "maximum_api_envelope_error": api_maximum})
            if api_maximum > 1e-7:
                failures.append(name + ": native split changed the API envelope evaluation")
            if maximum > tolerance and args.require_native_split_pcm:
                failures.append(name + ": native post-split PCM differed from its native envelope API")
    if len(comparisons) != 12:
        failures.append("Not all 12 native renders were verified")
    final = {"passed": not failures, "run_id": result["run_id"], "reaper_version": report.get("reaper_version"),
             "host_result": str(result_path), "formula": "(project_time - item_start) * take_rate",
             "source_offset_added": False, "time_candidate_scores": scores, "best_candidate": winner,
             "time_candidate_score_scope": "36 unsplit native PCM probes across three rates and two source offsets",
             "all_probe_time_candidate_scores": score(errors),
             "tolerance": tolerance, "comparisons": comparisons, "native_split_comparisons": split_errors,
             "native_split_pcm_verified": len(split_errors) == 6 and all(
                 entry["maximum_native_amplitude_error"] <= tolerance for entry in split_errors),
             "require_native_split_pcm": args.require_native_split_pcm,
             "failures": failures, "ui_interaction_verified": False,
             "take_fx_copy_preference": args.expect_copy,
             "reopen_after_split": args.reopen_after_split, "probe_mode": "block" if args.block_probe else "sample_accurate"}
    destination = result_path.parent / "take_envelope_pcm.json"
    destination.write_text(json.dumps(final, indent=2) + "\n", encoding="utf-8")
    print(json.dumps({"passed": final["passed"], "result": str(destination),
                      "scores": scores, "failures": failures}, indent=2))
    return 0 if final["passed"] else 1


if __name__ == "__main__":
    raise SystemExit(main())
