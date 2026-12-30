#!/usr/bin/env python3
"""Opt-in REAPER audio isolation test, with audible FFV1/PCM A/V fixtures."""
from __future__ import annotations

import argparse
import array
import hashlib
import json
import math
import os
from pathlib import Path
import struct
import subprocess
import sys
import wave

from run_host_tests import default_runtime, media_tool, runtime_environment, validate_runtime


def command(arguments: list[str], **kwargs) -> subprocess.CompletedProcess:
    return subprocess.run(arguments, check=True, stdout=subprocess.PIPE, stderr=subprocess.PIPE, **kwargs)


def fixture(directory: Path, ffmpeg: str, environment: dict[str, str]) -> Path:
    directory.mkdir(parents=True, exist_ok=True)
    tone = directory / "stereo_tone.wav"
    with wave.open(str(tone), "wb") as output:
        output.setparams((2, 2, 48000, 0, "NONE", "not compressed"))
        output.writeframes(b"".join(struct.pack("<hh", round(6000 * math.sin(2 * math.pi * 440 * i / 48000)),
                                               round(4000 * math.sin(2 * math.pi * 660 * i / 48000)))
                                    for i in range(96000)))
    output = directory / "blue_with_pcm_audio.mkv"
    frame = bytes((0, 0, 255, 255)) * (16 * 16)
    command([ffmpeg, "-v", "error", "-y", "-f", "rawvideo", "-pix_fmt", "rgba", "-s", "16x16",
             "-framerate", "30", "-i", "pipe:0", "-i", str(tone), "-frames:v", "60",
             "-c:v", "ffv1", "-pix_fmt", "bgr0", "-c:a", "pcm_s16le", "-shortest", str(output)],
            input=frame * 60, env=environment)
    return output


def samples(data: bytes) -> array.array:
    values = array.array("d")
    values.frombytes(data)
    if sys.byteorder != "little":
        values.byteswap()
    return values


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
    args = parser.parse_args()
    try:
        args.runtime = validate_runtime(args.runtime, required=sys.platform == "win32")
        ffmpeg, ffprobe = media_tool("ffmpeg", args.runtime, args.ffmpeg), media_tool("ffprobe", args.runtime, args.ffprobe)
    except ValueError as error:
        parser.error(str(error))
    environment = runtime_environment(os.environ, args.runtime)
    media = fixture(args.work_dir.resolve() / "fixtures-audio", ffmpeg, environment)
    media_probe = json.loads(command([ffprobe, "-v", "error", "-show_streams", "-of", "json", str(media)], env=environment).stdout)
    environment["REAMIER_AV_FIXTURE"] = str(media)
    runner = Path(__file__).with_name("run_host_tests.py")
    script = Path(__file__).with_name("audio_isolation.lua")
    runtime_arguments = ["--runtime", str(args.runtime)] if args.runtime else []
    process = subprocess.run([sys.executable, str(runner), "--reaper", str(args.reaper),
                              "--bridge", str(args.bridge), "--extension", str(args.extension),
                              "--work-dir", str(args.work_dir), "--timeout", str(args.timeout),
                              "--script", str(script), *runtime_arguments], env=environment, capture_output=True, text=True)
    print(process.stdout, end="")
    if process.stderr:
        print(process.stderr, file=sys.stderr, end="")
    try:
        summary = json.loads(process.stdout)
        result_path = Path(summary["result"])
        result = json.loads(result_path.read_text())
    except (ValueError, KeyError, OSError) as error:
        print(f"Runner did not produce a valid result: {error}", file=sys.stderr)
        return 1
    failures, comparisons = [], []
    report = result.get("report") or {}
    if process.returncode:
        failures.append("REAPER scenario runner failed")
    decoded = {}
    for case in report.get("cases", []):
        output = next((Path(path) for path in case.get("targets", "").split(";") if Path(path).is_file()), None)
        if output is None:
            failures.append(case["name"] + ": WAV output is missing")
            continue
        try:
            probe = json.loads(command([ffprobe, "-v", "error", "-show_streams", "-of", "json", str(output)], env=environment).stdout)
            audio = next(stream for stream in probe["streams"] if stream["codec_type"] == "audio")
            data = command([ffmpeg, "-v", "error", "-i", str(output), "-map", "0:a:0",
                            "-acodec", "pcm_f64le", "-f", "f64le", "pipe:1"], env=environment).stdout
            decoded[case["name"]] = data
            values = samples(data)
            peaks = [max((abs(value) for value in values[channel::2]), default=0) for channel in range(2)]
            valid = audio.get("channels") == 2 and audio.get("sample_rate") == "48000" and len(values) == 96000
            if case["name"] == "sound_baseline":
                valid = valid and all(peak > .05 for peak in peaks)
            comparisons.append({"case": case["name"], "output": str(output), "pcm_sha256": hashlib.sha256(data).hexdigest(),
                                "samples_per_channel": len(values) // 2, "channel_peaks": peaks,
                                "format_valid": valid, "ffprobe": probe})
            if not valid:
                failures.append(case["name"] + ": wrong PCM format/length or silent baseline")
        except (subprocess.CalledProcessError, ValueError, KeyError, StopIteration) as error:
            failures.append(case["name"] + ": " + str(error))
    baseline = decoded.get("sound_baseline", b"")
    baseline_values = samples(baseline)
    for comparison in comparisons:
        data = decoded[comparison["case"]]
        comparison["identical_to_sound_baseline"] = bool(baseline) and data == baseline
        comparison["maximum_sample_error"] = max((abs(a - b) for a, b in zip(baseline_values, samples(data))), default=0)
        if not comparison["identical_to_sound_baseline"]:
            failures.append(comparison["case"] + ": Video changed the Sound mix PCM")
    if len(comparisons) != 7 or set(decoded) != {
        "sound_baseline", "sound_repeat", "video_original_added", "receive_pre_fx_send_repaired",
        "independent_video_solo", "composition_active", "composition_pinned"
    }:
        failures.append("Not all seven native audio renders were verified")
    final = {"passed": not failures, "run_id": result["run_id"], "host_result": str(result_path),
             "fixture_tools": {"ffmpeg": ffmpeg, "ffprobe": ffprobe,
                               "ffmpeg_version": command([ffmpeg, "-version"], env=environment).stdout.decode(errors="replace").splitlines()[0]},
             "fixture": str(media), "fixture_ffprobe": media_probe, "comparisons": comparisons,
             "failures": failures, "ui_interaction_verified": False}
    destination = result_path.parent / "audio_isolation_pcm.json"
    destination.write_text(json.dumps(final, indent=2) + "\n")
    print(json.dumps({"passed": final["passed"], "result": str(destination), "failures": failures}, indent=2))
    return 0 if final["passed"] else 1


if __name__ == "__main__":
    raise SystemExit(main())
