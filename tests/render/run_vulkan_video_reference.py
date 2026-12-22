#!/usr/bin/env python3
"""Explicit FFmpeg Vulkan/D3D11VA admission and deterministic decoded-frame witness."""
import argparse
import base64
import contextlib
import hashlib
import json
import os
from pathlib import Path
import subprocess
import sys
import tempfile
import time

FIXTURE_SHA = "744cde53bb63f0d994e3822eb33bcc0fb3520a0901753066fe9354447e153200"
FRAME_BYTES = 96 * 64 * 3 // 2


@contextlib.contextmanager
def media_path(data):
    if hasattr(os, "memfd_create") and Path("/proc/self/fd").is_dir():
        with os.fdopen(os.memfd_create("distant.mp4"), "wb") as stream:
            stream.write(data)
            stream.flush()
            yield f"/proc/self/fd/{stream.fileno()}", {"pass_fds": (stream.fileno(),)}
    else:
        with tempfile.TemporaryDirectory(prefix="reamier-hw-video-") as directory:
            media = Path(directory) / "distant.mp4"
            media.write_bytes(data)
            yield str(media), {}


def sha(data):
    return hashlib.sha256(data).hexdigest()


def decode(binary, media, fd_args, device, ordinal, seek, transfer):
    args = [str(binary), "-hide_banner", "-nostdin", "-loglevel", "error"]
    if device == "cpu":
        args += ["-hwaccel", "none"]
    else:
        surface = "vulkan" if device == "vulkan" else "d3d11"
        args += ["-init_hw_device", f"{device}=decode:{ordinal}",
                 "-hwaccel", device, "-hwaccel_device", "decode",
                 "-hwaccel_output_format", surface]
    if seek:
        args += ["-ss", "0.5"]
    filters = "format=nv12" if device == "cpu" else f"hwdownload,format={transfer},format=nv12"
    args += ["-copyts", "-i", media, "-map", "0:v:0", "-an", "-sn",
             "-vf", filters, "-fps_mode", "passthrough", "-enc_time_base", "1/15360",
             "-threads:v", "1", "-c:v", "rawvideo", "-pix_fmt", "nv12",
             "-f", "framehash", "-hash", "sha256", "-"]
    started = time.perf_counter()
    out = subprocess.run(args, capture_output=True, text=True, encoding="utf-8",
                         errors="replace", timeout=120, **fd_args)
    elapsed = time.perf_counter() - started
    if out.returncode:
        raise ValueError(f"FFmpeg exit {out.returncode}: {out.stderr.strip()}")
    rows = []
    timebase = []
    for line in out.stdout.splitlines():
        if line.startswith("#tb "):
            timebase.append(line.rsplit(None, 1)[-1])
        if not line or line.startswith("#"):
            continue
        stream, dts, pts, duration, size, digest = (item.strip() for item in line.split(","))
        if int(stream) != 0 or int(size) != FRAME_BYTES or len(digest) != 64:
            raise ValueError(f"unexpected framehash row: {line}")
        rows.append((int(dts), int(pts), int(duration), int(size), digest))
    expected_count = 265 if seek else 280
    if timebase != ["1/15360"] or len(rows) != expected_count:
        raise ValueError(f"unexpected frame count/timebase: {len(rows)}/{timebase}")
    start = 7680 if seek else 0
    if any(row[:3] != (start+i*512, start+i*512, 512) for i, row in enumerate(rows)):
        raise ValueError(f"unexpected frame timestamps/duration in {'seek' if seek else 'linear'}")
    return rows, round(elapsed, 6)


def compare(label, expected, actual):
    if expected != actual:
        reason = next((f"first difference at frame {i}: {a} != {b}"
                       for i, (a, b) in enumerate(zip(expected, actual)) if a != b), "row count")
        raise ValueError(f"{label}: {reason}")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--ffmpeg", required=True, type=Path, help="absolute path to the tested FFmpeg")
    parser.add_argument("--fixture", type=Path, default=Path(__file__).with_name("original_fixture_media.json"))
    parser.add_argument("--vulkan-adapter", type=int)
    parser.add_argument("--d3d-adapter", type=int)
    parser.add_argument("--vulkan-transfer", choices=["nv12", "yuv420p"], default="nv12")
    parser.add_argument("--repeat", type=int, default=1)
    parser.add_argument("--expect-ffmpeg-9-1", action="store_true")
    opts = parser.parse_args()
    if (not opts.ffmpeg.is_absolute() or not 1 <= opts.repeat <= 20
            or any(n is not None and n < 0 for n in [opts.vulkan_adapter, opts.d3d_adapter])):
        parser.error("use an absolute binary path, repeat 1..20 and nonnegative adapter ordinals")
    version = subprocess.run([str(opts.ffmpeg), "-version"], capture_output=True, text=True,
                             encoding="utf-8", errors="replace", check=True, timeout=15).stdout
    first = version.splitlines()[0]
    if opts.expect_ffmpeg_9_1 and not first.startswith(("ffmpeg version 9.1 ", "ffmpeg version 9.1.")):
        raise ValueError(f"expected candidate based on FFmpeg 9.1, got {first}")
    clip = base64.b64decode(json.loads(opts.fixture.read_text())["distant.mp4"], validate=True)
    if sha(clip) != FIXTURE_SHA:
        raise ValueError("fixture checksum mismatch")
    report = {"ffmpeg": first, "ffmpeg_sha256": sha(opts.ffmpeg.read_bytes()),
              "ffmpeg_configuration": next((line for line in version.splitlines()
                                            if line.startswith("configuration:")), None),
              "fixture_sha256": FIXTURE_SHA,
              "wall_seconds_includes_process_creation_and_hwdownload_not_viewer_benchmark": True,
              "routes": {}}
    failed = False
    with media_path(clip) as (media, fd_args):
        linear, linear_s = decode(opts.ffmpeg, media, fd_args, "cpu", None, False, "nv12")
        seek, seek_s = decode(opts.ffmpeg, media, fd_args, "cpu", None, True, "nv12")
        compare("CPU seek is sequential suffix", linear[15:], seek)
        report["routes"]["cpu"] = {
            "status": "match", "counts": [len(linear), len(seek)],
            "ordered_row_sha256": [sha(json.dumps(rows, separators=(",", ":")).encode())
                                   for rows in [linear, seek]],
            "one_shot_wall_seconds": [linear_s, seek_s],
        }
        for route, ordinal, transfer in (("vulkan", opts.vulkan_adapter, opts.vulkan_transfer),
                                         ("d3d11va", opts.d3d_adapter, "nv12")):
            if ordinal is None:
                report["routes"][route] = {"status": "not-tested"}
                continue
            report["routes"][route] = result = {"adapter_ordinal": ordinal, "transfer": transfer,
                                                "completed_matching_runs": []}
            if route == "d3d11va" and os.name != "nt":
                result.update(status="not-tested", reason="requires Windows")
                failed = True
                continue
            for rep in range(opts.repeat):
                try:
                    dlinear, a = decode(opts.ffmpeg, media, fd_args, route, ordinal, False, transfer)
                    dseek, b = decode(opts.ffmpeg, media, fd_args, route, ordinal, True, transfer)
                    compare("sequential hardware parity", linear, dlinear)
                    compare("seek hardware parity", seek, dseek)
                except (ValueError, subprocess.TimeoutExpired) as error:
                    result.update(status="hardware-not-admitted", error=str(error), attempt=rep+1)
                    failed = True
                    break
                result["completed_matching_runs"].append({"counts": [len(dlinear), len(dseek)],
                                                          "wall_seconds": [a, b]})
            else:
                result["status"] = "match"
    print(json.dumps(report, indent=2))
    return 2 if failed else 0


if __name__ == "__main__":
    try:
        sys.exit(main())
    except (ValueError, KeyError, OSError, subprocess.SubprocessError) as error:
        print(f"reference failed: {error}", file=sys.stderr)
        sys.exit(1)
