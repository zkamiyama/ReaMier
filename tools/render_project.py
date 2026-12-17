# SPDX-License-Identifier: GPL-3.0-or-later
"""Render one RPP using its saved settings, without replacing existing output."""
import argparse
import os
from pathlib import Path
import subprocess
import tempfile


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("project", type=Path)
    parser.add_argument("output", type=Path, help="Expected single RENDER_TARGETS path")
    parser.add_argument("--reaper", default="reaper")
    parser.add_argument("--timeout", type=int, default=3600)
    parser.add_argument("--backend", choices=["auto", "software", "gpu", "cpu"], default="auto")
    args = parser.parse_args()
    project = args.project.resolve(strict=True)
    output = args.output.absolute()
    if project.suffix.lower() != ".rpp" or not project.is_file():
        parser.error("Expected an existing RPP")
    if os.path.lexists(output) or ";" in str(output):
        parser.error("Choose one new output matching the RPP render settings")
    with tempfile.TemporaryDirectory(prefix="reamier-") as directory:
        status = Path(directory) / "result"
        env = dict(os.environ, REAMIER_CLI_RPP=str(project), REAMIER_CLI_OUTPUT=str(output),
                   REAMIER_CLI_STATUS=str(status), REAMIER_RENDERER=args.backend)
        subprocess.run([args.reaper, "-newinst", "-nosplash", str(project),
                        str(Path(__file__).resolve().with_suffix(".lua"))],
                       env=env, check=True, timeout=args.timeout)
        if not status.is_file():
            raise SystemExit("REAPER exited without executing the render script")
        report = status.read_text(encoding="utf-8")
        if report != "OK":
            raise SystemExit(report or "REAPER preparation failed")
        if not output.is_file() or output.stat().st_size == 0:
            raise SystemExit("REAPER did not write a nonempty output")


if __name__ == "__main__":
    main()
