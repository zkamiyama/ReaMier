# SPDX-License-Identifier: GPL-3.0-or-later
"""Run the native project tab and toolbar checks in an isolated Windows REAPER."""
import argparse
import base64
import os
from pathlib import Path
import shutil
import subprocess
import tempfile

from viewer_disk_reaper import Windows


def test(package, exe, root):
    windows = Windows()
    for name in ("UserPlugins", "Data", "Effects"):
        shutil.copytree(package / name, root / name)
    (root / "reaper.ini").write_text("[reaper]\nverchk=0\naudiocfgopen=0\n[audioconfig]\nmode=2\n")
    old = b"[Floating toolbar 1]\r\ntitle=Original\r\nitem_0=40026 Save project\r\n"
    menu = root / "reaper-menu.ini"
    menu.write_bytes(old)
    helper = root / "UserPlugins/ReaMier/reamier_toolbar.exe"
    subprocess.run([helper], cwd=root, timeout=20, check=True)
    if not menu.read_bytes().startswith(old) or b"[Floating toolbar 2]" not in menu.read_bytes():
        raise RuntimeError("expected a new toolbar after the existing one")
    (root / "still.png").write_bytes(base64.b64decode(
        "iVBORw0KGgoAAAANSUhEUgAAAEAAAAAkCAIAAAC2bqvFAAAAOklEQVR42u3PQQkAAAgEsAtmN7PZzAw+"
        "hcEKLD31WgQEBAQEBAQEBAQEBAQEBAQEBAQEBAQEBAQEbhaOPVzE8WFmcAAAAABJRU5ErkJggg=="))
    script = Path(__file__).resolve().with_suffix(".lua")
    env = dict(os.environ, REAMIER_TABS_TEST_ROOT=str(root), REAMIER_RENDERER="cpu")
    args = [exe, "-newinst", "-new", "-nosplash", "-ignoreerrors", "-cfgfile", root / "reaper.ini", script]
    proc = subprocess.Popen(args, cwd=root, env=env)
    try:
        windows.observe(proc, root, "native tabs")
    finally:
        if proc.poll() is None:
            proc.kill()
            proc.wait(timeout=10)
        progress = root / "progress.txt"
        if progress.exists():
            print(progress.read_text(encoding="utf-8").strip(), flush=True)
    if proc.returncode or not (root / "success.txt").is_file():
        raise RuntimeError(f"test incomplete, exit {proc.returncode}")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("package", type=Path, help="staged directory containing UserPlugins, Data and Effects")
    parser.add_argument("reaper", type=Path, help="path to extracted reaper.exe")
    args = parser.parse_args()
    if os.name != "nt" or not (args.package / "UserPlugins/reaper_reamier.dll").is_file():
        parser.error("requires Windows and a staged ReaMier package")
    with tempfile.TemporaryDirectory(prefix="ReaMier-Tabs-") as tmp:
        test(args.package.resolve(), args.reaper.resolve(strict=True), Path(tmp).resolve())
