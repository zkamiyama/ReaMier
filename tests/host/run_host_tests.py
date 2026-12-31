#!/usr/bin/env python3
"""Run explicit, opt-in REAPER integration tests using a user-supplied executable.

The resource directory persists between invocations. This runner neither obtains
REAPER nor changes its licensing/evaluation state. No GUI interaction is claimed.
"""
from __future__ import annotations

import argparse
import hashlib
import json
import os
from pathlib import Path
import shutil
import subprocess
import sys
import uuid
import wave


RUNTIME_DIRECTORIES = ("bin", "lib/mlt", "share/mlt", "licenses")
RUNTIME_MANIFEST = "dependency-manifest.json"


def default_runtime() -> Path | None:
    value = os.environ.get("REAMIER_RUNTIME_PREFIX")
    return Path(value) if value else None


def validate_runtime(runtime: Path | None, required: bool = False) -> Path | None:
    if runtime is None:
        if required:
            raise ValueError("Windows extension tests require --runtime or REAMIER_RUNTIME_PREFIX")
        return None
    runtime = runtime.resolve()
    for relative in RUNTIME_DIRECTORIES:
        if not (runtime / relative).is_dir():
            raise ValueError(f"Runtime directory is missing: {runtime / relative}")
    if not (runtime / RUNTIME_MANIFEST).is_file():
        raise ValueError(f"Runtime manifest is missing: {runtime / RUNTIME_MANIFEST}")
    return runtime


def runtime_environment(environment: dict[str, str], runtime: Path | None) -> dict[str, str]:
    environment = environment.copy()
    if runtime:
        environment["PATH"] = str(runtime / "bin") + os.pathsep + environment.get("PATH", "")
        environment["MLT_REPOSITORY"] = str(runtime / "lib/mlt")
        environment["MLT_DATA"] = str(runtime / "share/mlt")
        environment["MLT_ROOT"] = str(runtime)
    return environment


def media_tool(name: str, runtime: Path | None, explicit: Path | None = None) -> str:
    suffix = ".exe" if sys.platform == "win32" else ""
    candidate = explicit or (runtime / "bin" / (name + suffix) if runtime else None)
    if candidate:
        if not candidate.is_file():
            raise ValueError(f"Media tool is missing: {candidate}")
        return str(candidate.resolve())
    found = shutil.which(name)
    if not found:
        raise ValueError(f"{name} must be on PATH or selected with --runtime/--{name}")
    return found


def copy_artifact(source: Path, destination: Path) -> None:
    if source.is_dir():
        if destination.exists():
            shutil.rmtree(destination)
        shutil.copytree(source, destination)
    else:
        shutil.copy2(source, destination)


def stage_runtime(source: Path | None, destination: Path) -> Path | None:
    if source is None:
        return None
    destination = destination.resolve()
    if source.resolve() == destination:
        return destination
    for relative in RUNTIME_DIRECTORIES:
        target = destination / relative
        target.parent.mkdir(parents=True, exist_ok=True)
        copy_artifact(source / relative, target)
    shutil.copy2(source / RUNTIME_MANIFEST, destination / RUNTIME_MANIFEST)
    return destination


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--reaper", type=Path, required=True)
    parser.add_argument("--bridge", type=Path, required=True)
    parser.add_argument("--extension", type=Path)
    parser.add_argument("--runtime", type=Path, default=default_runtime(),
                        help="MLT/FFmpeg prefix; defaults to REAMIER_RUNTIME_PREFIX. Required for Windows extension tests.")
    parser.add_argument("--script", type=Path, default=Path(__file__).with_name("parameter_identity.lua"))
    parser.add_argument("--work-dir", type=Path, default=Path("build/host-tests"))
    parser.add_argument("--timeout", type=float, default=120)
    args = parser.parse_args()
    for label, path in (("REAPER", args.reaper), ("bridge", args.bridge),
                        ("extension", args.extension), ("script", args.script)):
        if path is not None and not path.exists():
            parser.error(f"{label} path does not exist: {path}")
    if args.timeout <= 0:
        parser.error("--timeout must be positive")
    try:
        args.runtime = validate_runtime(args.runtime, required=sys.platform == "win32" and args.extension is not None)
    except ValueError as error:
        parser.error(str(error))

    repository = Path(__file__).resolve().parents[2]
    work = args.work_dir.resolve()
    resources = work / "resources"
    clap_dir = resources / "UserPlugins/FX"
    plugins = resources / "UserPlugins"
    effects = resources / "Effects/ReaMier"
    for directory in (clap_dir, plugins / "ReaMier", effects):
        directory.mkdir(parents=True, exist_ok=True)
    ini = resources / "reaper.ini"
    # Create only once. Never replace an existing user's configuration or any
    # REAPER-generated evaluation/registration data on a subsequent invocation.
    if not ini.exists():
        audio = "linux_audio_mode=2\n" if sys.platform.startswith("linux") else ""
        ini.write_text("[REAPER]\n" + audio + "lastproject=\n", encoding="utf-8")
    copy_artifact(args.bridge.resolve(), clap_dir / args.bridge.name)
    if args.extension:
        copy_artifact(args.extension.resolve(), plugins / args.extension.name)
    installed_runtime = stage_runtime(args.runtime, plugins / "ReaMier/runtime")
    shutil.copy2(repository / "tools/normalize_media.py", plugins / "ReaMier/normalize_media.py")
    for script in ("project_panel.lua", "inline_editor.lua", "ui_theme_tokens.lua", "workspace.lua", "effect_panel_scale.lua"):
        shutil.copy2(repository / "tools" / script, plugins / "ReaMier" / script)
    for effect in (repository / "tools/jsfx").glob("*.jsfx"):
        shutil.copy2(effect, effects / effect.name)

    run_id = uuid.uuid4().hex
    run_dir = work / "runs" / run_id
    run_dir.mkdir(parents=True)
    report_path = run_dir / (args.script.stem + ".json")
    project_path = run_dir / "parameter_identity.rpp"
    audio_path = run_dir / "fixture.wav"
    with wave.open(str(audio_path), "wb") as audio:
        audio.setnchannels(1)
        audio.setsampwidth(2)
        audio.setframerate(48000)
        audio.writeframes(b"\x00\x10" * (48000 * 4))
    environment = runtime_environment(os.environ, installed_runtime)
    environment.pop("CLAP_PATH", None)
    environment["REAMIER_TEST_RUN_ID"] = run_id
    environment["REAMIER_TEST_REPORT"] = str(report_path)
    environment["REAMIER_TEST_PROJECT"] = str(project_path)
    environment["REAMIER_TEST_AUDIO"] = str(audio_path)
    environment["REAMIER_TEST_REQUIRE_EXTENSION"] = "1" if args.extension else "0"
    command = [str(args.reaper.resolve()), "-newinst", "-new", "-nosplash", "-ignoreerrors",
               "-cfgfile", str(ini), str(args.script.resolve())]
    metadata = {"run_id": run_id, "command": command, "resources": str(resources),
                "bridge_sha256": hashlib.sha256(args.bridge.read_bytes()).hexdigest() if args.bridge.is_file() else None,
                "extension_sha256": hashlib.sha256(args.extension.read_bytes()).hexdigest() if args.extension and args.extension.is_file() else None,
                "bridge": str(args.bridge.resolve()),
                "extension": str(args.extension.resolve()) if args.extension else None,
                "runtime_source": str(args.runtime) if args.runtime else None,
                "runtime_installed": str(installed_runtime) if installed_runtime else None,
                "runtime_manifest_sha256": hashlib.sha256((installed_runtime / RUNTIME_MANIFEST).read_bytes()).hexdigest()
                    if installed_runtime else None,
                "clap_discovery": "UserPlugins/FX; CLAP_PATH unset",
                "ui_interaction_verified": False}
    exit_code = None
    timed_out = False
    with (run_dir / "reaper.log").open("wb") as log:
        process = subprocess.Popen(command, env=environment, stdout=log, stderr=subprocess.STDOUT)
        try:
            exit_code = process.wait(timeout=args.timeout)
        except subprocess.TimeoutExpired:
            timed_out = True
            process.terminate()
            try:
                process.wait(timeout=5)
            except subprocess.TimeoutExpired:
                process.kill()
                process.wait(timeout=5)
    metadata.update(exit_code=exit_code, timed_out=timed_out)
    report = None
    if report_path.exists():
        try:
            report = json.loads(report_path.read_text(encoding="utf-8"))
        except (OSError, json.JSONDecodeError) as error:
            metadata["report_error"] = str(error)
    valid_report = isinstance(report, dict) and report.get("run_id") == run_id
    passed = not timed_out and exit_code == 0 and valid_report and report.get("passed") is True
    metadata["passed"] = bool(passed)
    metadata["report"] = report if valid_report else None
    (run_dir / "result.json").write_text(json.dumps(metadata, indent=2) + "\n", encoding="utf-8")
    print(json.dumps({"passed": bool(passed), "run_id": run_id,
                      "result": str(run_dir / "result.json"), "exit_code": exit_code,
                      "timed_out": timed_out}, indent=2))
    if not passed and valid_report:
        print(report.get("error", "REAPER process did not exit successfully"), file=sys.stderr)
    if not passed and not valid_report:
        print(f"No valid report for this run; inspect {run_dir / 'reaper.log'}", file=sys.stderr)
    return 0 if passed else 1


if __name__ == "__main__":
    raise SystemExit(main())
