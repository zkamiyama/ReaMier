#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""Software oracle and explicit D3D11VA-to-CPU comparison for a known fixture."""
import argparse
import base64
from fractions import Fraction
import json
from pathlib import Path
import re
import subprocess
import sys
import tempfile


def run(executable, args):
    result = subprocess.run([str(executable), *args], capture_output=True, text=True, timeout=30)
    if result.returncode:
        raise RuntimeError(f"FFmpeg exit {result.returncode}: {result.stderr.strip()[-1500:]}")
    return result.stdout


def framehash(executable, source, start, adapter):
    inp = [] if adapter is None else [
        "-init_hw_device", f"d3d11va=decode:{adapter}",
        "-hwaccel", "d3d11va", "-hwaccel_device", "decode",
        "-hwaccel_output_format", "d3d11",
    ]
    # hwdownload MUST consume hardware frames or the run fails, not a CPU retry.
    vf = "format=nv12" if adapter is None else "hwdownload,format=nv12"
    output = run(executable, [
        "-nostdin", "-v", "error", "-xerror", "-copyts", *inp,
        "-ss", start, "-i", str(source), "-map", "0:v:0", "-an", "-sn", "-dn",
        "-vf", vf, "-enc_time_base", "1:15360", "-fps_mode", "passthrough",
        "-c:v", "rawvideo", "-threads:v", "1", "-pix_fmt", "nv12",
        "-f", "framehash", "-hash", "sha256", "-",
    ])
    base = re.search(r"(?m)^#tb\s+0:\s*([0-9]+/[0-9]+)$", output)
    if not base or Fraction(base[1]) != Fraction(1, 15360):
        raise RuntimeError("Unexpected decoded output time base")
    matches = []
    for line in output.splitlines():
        if not line or line.startswith("#"):
            continue
        tok = [s.strip() for s in line.split(",")]
        if len(tok) != 6 or tok[0] != "0" or not re.fullmatch("[0-9a-f]{64}", tok[5]):
            raise RuntimeError("Unexpected framehash row")
        _, pts, duration, size = map(int, tok[1:5])
        matches.append((pts, duration, size, tok[5]))
    return matches


def main():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument("--ffmpeg", required=True, type=Path, help="Exact runtime executable")
    p.add_argument("--adapter", type=int, help="Explicit Windows DXGI ordinal; otherwise software only")
    p.add_argument("--expect-build-9-1", action="store_true")
    opts = p.parse_args()
    ffmpeg = opts.ffmpeg.resolve(strict=True)
    if opts.adapter is not None and (sys.platform != "win32" or not 0 <= opts.adapter <= 31):
        p.error("--adapter requires Windows and an explicit DXGI ordinal in 0..31")
    version = run(ffmpeg, ["-version"]).splitlines()[0]
    if (opts.adapter is not None or opts.expect_build_9_1) and not re.match(
        r"^ffmpeg version (?:n)?9\.1(?:[.\s-]|$)", version
    ):
        raise RuntimeError(f"Run the pinned FFmpeg 9.1 build: {version}")
    methods = run(ffmpeg, ["-hide_banner", "-hwaccels"]).splitlines()
    if opts.adapter is not None and "d3d11va" not in methods:
        raise RuntimeError("This FFmpeg build does not list D3D11VA")
    fixture = json.loads(Path(__file__).with_name("original_fixture_media.json").read_text())
    with tempfile.TemporaryDirectory(prefix="reamier-d3d11va-reference-") as d:
        source = Path(d, "opaque-reference.mp4")
        source.write_bytes(base64.b64decode(fixture["distant.mp4"], validate=True))
        reference = framehash(ffmpeg, source, "0", None)
        seek = framehash(ffmpeg, source, "0.5", None)
        expected = [(i * 512, 512, 96 * 64 * 3 // 2) for i in range(280)]
        if [row[:3] for row in reference] != expected or len({row[-1] for row in reference}) < 2:
            raise RuntimeError("Software oracle is not the expected 280 ordered, nonconstant NV12 frames")
        if seek != reference[15:]:
            raise RuntimeError("Software seek disagrees with exact reference PTS and pixels")
        print(f"Software verified: 280 sequential + 265 after seek; {version}; "
              f"D3D11VA listed={('d3d11va' in methods)}")
        if opts.adapter is None:
            print("Hardware decode/import/sampling NOT TESTED.")
            return
        for start, want in [("0", reference), ("0.5", seek)]:
            actual = framehash(ffmpeg, source, start, opts.adapter)
            if actual != want:
                first = next((a[0] for a, b in zip(actual, want) if a != b), "missing/extra")
                raise RuntimeError(f"D3D11VA download reference mismatch at PTS {first}; no candidate admission")
        print("D3D11VA to CPU verified on this adapter/fixture: 280 + 265 frames; exact PTS and NV12 SHA-256.")
        print("Includes CPU transfer; D3D11-to-Vulkan local copy/import/ownership/sampling NOT TESTED.")


if __name__ == "__main__":
    try:
        main()
    except (RuntimeError, OSError, ValueError, subprocess.TimeoutExpired) as exc:
        print(exc, file=sys.stderr)
        raise SystemExit(1)
