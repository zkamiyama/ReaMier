#!/usr/bin/env python3
"""Run explicit, opt-in REAPER integration tests using a user-supplied executable.

The resource directory persists between invocations. This runner neither obtains
REAPER nor changes its licensing/evaluation state. No GUI interaction is claimed.
"""
# SPDX-License-Identifier: Unlicense
from __future__ import annotations

import argparse
import json
import os
from pathlib import Path
import shutil
import subprocess
import sys
import uuid
import wave


def copy_artifact(source: Path, destination: Path) -> None:
    if source.is_dir():
        if destination.exists():
            shutil.rmtree(destination)
        shutil.copytree(source, destination)
    else:
        shutil.copy2(source, destination)


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--reaper", type=Path, required=True)
    parser.add_argument("--bridge", type=Path, required=True)
    parser.add_argument("--extension", type=Path)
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
    shutil.copy2(repository / "tools/normalize_media.py", plugins / "ReaMier/normalize_media.py")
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
    environment = os.environ.copy()
    environment.pop("CLAP_PATH", None)
    environment["REAMIER_TEST_RUN_ID"] = run_id
    environment["REAMIER_TEST_REPORT"] = str(report_path)
    environment["REAMIER_TEST_PROJECT"] = str(project_path)
    environment["REAMIER_TEST_AUDIO"] = str(audio_path)
    environment["REAMIER_TEST_REQUIRE_EXTENSION"] = "1" if args.extension else "0"
    command = [str(args.reaper.resolve()), "-newinst", "-new", "-nosplash", "-ignoreerrors",
               "-cfgfile", str(ini), str(args.script.resolve())]
    metadata = {"run_id": run_id, "command": command, "resources": str(resources),
                "bridge": str(args.bridge.resolve()),
                "extension": str(args.extension.resolve()) if args.extension else None,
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
