#!/usr/bin/env python3
"""Generate an exact blue video and run the native Bezier/dense editing pipeline."""
# SPDX-License-Identifier: Unlicense
from __future__ import annotations

import argparse
import os
from pathlib import Path
import subprocess
import sys
import uuid

from run_host_tests import default_runtime, media_tool, runtime_environment, validate_runtime


def create_blue_fixture(root: Path, ffmpeg: str, environment: dict[str, str]) -> Path:
    root.mkdir(parents=True)
    raw = root / "blue.rgba"
    raw.write_bytes(bytes((0, 0, 255, 255)) * 16 * 16 * 60)
    video = root / "blue.mkv"
    subprocess.run([ffmpeg, "-v", "error", "-f", "rawvideo", "-pixel_format", "rgba", "-video_size", "16x16",
                    "-framerate", "30", "-i", str(raw), "-c:v", "ffv1", "-threads", "1", "-pix_fmt", "bgra", str(video)],
                   check=True, timeout=30, env=environment)
    return video


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--reaper", type=Path, required=True)
    parser.add_argument("--bridge", type=Path, required=True)
    parser.add_argument("--extension", type=Path, required=True)
    parser.add_argument("--runtime", type=Path, default=default_runtime())
    parser.add_argument("--work-dir", type=Path, default=Path("build/renderer-pipeline-tests"))
    parser.add_argument("--timeout", type=float, default=120)
    parser.add_argument("--copy-mode", choices=("on", "off"), default="off",
                        help="Native split-copy preference for this test only; defaults to off")
    parser.add_argument("--gpu-software", action="store_true",
                        default=os.environ.get("REAMIER_PIPELINE_GPU") == "1",
                        help="Require software OpenGL in REAPER and verify CPU/GPU switching; also enabled by REAMIER_PIPELINE_GPU=1")
    args = parser.parse_args()
    if args.timeout <= 0:
        parser.error("--timeout must be positive")
    try:
        runtime = validate_runtime(args.runtime, required=sys.platform == "win32")
        ffmpeg = media_tool("ffmpeg", runtime)
    except ValueError as error:
        parser.error(str(error))
    environment = runtime_environment(os.environ, runtime)
    fixture = create_blue_fixture(args.work_dir.resolve() / "fixtures-pipeline" / uuid.uuid4().hex, ffmpeg, environment)
    environment["REAMIER_PIPELINE_VIDEO"] = str(fixture)
    environment["REAMIER_PIPELINE_COPY_OFF"] = "1" if args.copy_mode == "off" else "0"
    environment["REAMIER_PIPELINE_BEZIER"] = "1"
    environment["REAMIER_PIPELINE_DENSE"] = "1"
    if args.gpu_software:
        environment.update(REAMIER_PIPELINE_GPU="1", REAMIER_RENDERER="gpu",
                           REAMIER_GPU_ALLOW_SOFTWARE="1", LIBGL_ALWAYS_SOFTWARE="true",
                           EGL_PLATFORM="surfaceless", GALLIUM_DRIVER="llvmpipe")
    command = [sys.executable, str(Path(__file__).with_name("run_host_tests.py")), "--reaper", str(args.reaper),
               "--bridge", str(args.bridge), "--extension", str(args.extension), "--work-dir", str(args.work_dir),
               "--script", str(Path(__file__).with_name("renderer_pipeline.lua")), "--timeout", str(args.timeout)]
    if runtime:
        command += ["--runtime", str(runtime)]
    return subprocess.run(command, env=environment).returncode


if __name__ == "__main__":
    raise SystemExit(main())
