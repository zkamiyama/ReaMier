#!/usr/bin/env python3
"""Exercise the packaged private DLL loader in isolated native Windows children."""
# SPDX-License-Identifier: Unlicense

import importlib.util
import json
import os
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile


def main():
    if os.name != "nt":
        raise SystemExit("Private DLL loading must be tested on native Windows")
    if len(sys.argv) != 4 or not sys.argv[2]:
        raise SystemExit("usage: run_windows_runtime_tests.py TEST_EXECUTABLE MLT_PREFIX INCOMPATIBLE_DLL")
    executable = Path(sys.argv[1]).resolve()
    prefix = Path(sys.argv[2]).resolve()
    incompatible_dll = Path(sys.argv[3]).resolve()
    script = Path(__file__).resolve().parents[2] / "tools" / "normalize_media.py"
    spec = importlib.util.spec_from_file_location("normalize_media", script)
    normalizer = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(normalizer)
    ffmpeg = str(prefix / "bin" / "ffmpeg.exe")
    ffprobe = str(prefix / "bin" / "ffprobe.exe")
    with tempfile.TemporaryDirectory(prefix="reamier-private-runtime-") as directory:
        root = Path(directory)
        raw = root / "source.rgba"
        raw.write_bytes(bytes((255, 0, 0, 255)) * 256 + bytes((0, 0, 255, 128)) * 256)
        source = root / "source.mkv"
        subprocess.run([
            ffmpeg, "-v", "error", "-f", "rawvideo", "-pixel_format", "rgba",
            "-video_size", "16x16", "-framerate", "25", "-i", str(raw),
            "-c:v", "ffv1", "-threads", "1", "-pix_fmt", "bgra", str(source),
        ], check=True, timeout=30)
        manifest_path = normalizer.normalize(source, root / "prepared", "25/1", ffmpeg=ffmpeg, ffprobe=ffprobe)
        manifest = json.loads(manifest_path.read_text(encoding="utf-8"))
        fixture = manifest_path.parent / manifest["output_file"]

        # Mirror UserPlugins/<extension> plus UserPlugins/ReaMier/runtime. The
        # copied test module discovers its prefix with the production helper.
        plugins = root / "UserPlugins"
        runtime = plugins / "ReaMier" / "runtime"
        runtime.mkdir(parents=True)
        for relative in ("bin", "lib/mlt", "share/mlt"):
            shutil.copytree(prefix / relative, runtime / relative)
        child = plugins / executable.name
        shutil.copy2(executable, child)
        environment = os.environ.copy()
        # Only Windows system directories remain. Neither build-tree nor
        # packaged MLT, FFmpeg or module directories can be found through PATH.
        windows = Path(os.environ["SystemRoot"])
        environment["PATH"] = os.pathsep.join((str(windows / "System32"), str(windows)))
        environment.pop("MLT_REPOSITORY", None)
        environment.pop("MLT_DATA", None)
        for mode in ("decode", "conflict", "host-loaded", "host-directory", "ffmpeg-incompatible"):
            # Each child starts with a fresh loaded-module list.
            host_directory = root / "host-ffmpeg"
            if host_directory.exists():
                shutil.rmtree(host_directory)
            subprocess.run([str(child), mode, str(fixture), str(incompatible_dll)], env=environment, cwd=root,
                           check=True, timeout=60)
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
