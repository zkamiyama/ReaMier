# SPDX-License-Identifier: GPL-3.0-or-later
"""Exercise the packaged extension across real, isolated REAPER processes on Windows."""
import argparse
import base64
import ctypes as c
from ctypes import wintypes as w
import json
import os
from pathlib import Path
import shutil
import subprocess
import tempfile
import time


class Windows:
    """Only inspect windows of our own process. Never accept unknown dialogs."""

    def __init__(self):
        self.user = u = c.WinDLL("user32")
        self.gdi = c.WinDLL("gdi32")
        self.callback = c.WINFUNCTYPE(w.BOOL, w.HWND, w.LPARAM)
        u.EnumWindows.argtypes = [self.callback, w.LPARAM]
        u.EnumChildWindows.argtypes = [w.HWND, self.callback, w.LPARAM]
        u.GetWindowThreadProcessId.argtypes = [w.HWND, c.POINTER(w.DWORD)]
        u.IsWindowVisible.argtypes = [w.HWND]
        u.GetClassNameW.argtypes = [w.HWND, w.LPWSTR, c.c_int]
        u.SendMessageTimeoutW.argtypes = [w.HWND, w.UINT, w.WPARAM, w.LPARAM, w.UINT, w.UINT,
                                          c.POINTER(c.c_size_t)]
        u.PostMessageW.argtypes = [w.HWND, w.UINT, w.WPARAM, w.LPARAM]
        u.GetDlgItem.argtypes = [w.HWND, c.c_int]
        u.GetDlgItem.restype = w.HWND
        u.SetWindowPos.argtypes = [w.HWND, w.HWND, c.c_int, c.c_int, c.c_int, c.c_int, w.UINT]
        u.GetClientRect.argtypes = [w.HWND, c.POINTER(w.RECT)]
        u.GetDC.argtypes = [w.HWND]
        u.GetDC.restype = w.HDC
        u.ReleaseDC.argtypes = [w.HWND, w.HDC]
        self.gdi.GetPixel.argtypes = [w.HDC, c.c_int, c.c_int]
        self.gdi.GetPixel.restype = w.COLORREF
        u.SetProcessDPIAware()

    def owned(self, pid, parent=None):
        handles = []

        @self.callback
        def collect(hwnd, _):
            owner = w.DWORD()
            self.user.GetWindowThreadProcessId(hwnd, c.byref(owner))
            if owner.value == pid and self.user.IsWindowVisible(hwnd):
                handles.append(hwnd)
            return True

        if parent:
            self.user.EnumChildWindows(parent, collect, 0)
        else:
            self.user.EnumWindows(collect, 0)
        return handles

    def text(self, hwnd):
        value = c.create_unicode_buffer(512)
        # WM_GETTEXT with a timeout for controls in the child process.
        self.user.SendMessageTimeoutW(hwnd, 13, len(value), c.addressof(value), 2, 100, None)
        return value.value

    def purple_dashes(self, main):
        ruler = self.user.GetDlgItem(main, 1005)
        rect = w.RECT()
        if not ruler or not self.user.GetClientRect(ruler, c.byref(rect)) or rect.bottom < 4:
            return False
        dc = self.user.GetDC(ruler)
        if not dc:
            return False
        try:
            line = [self.gdi.GetPixel(dc, x, rect.bottom - 1) == 0xff9bcb
                    for x in range(min(64, rect.right))]
            return sum(a and not b for a, b in zip(line, line[1:])) >= 2
        finally:
            self.user.ReleaseDC(ruler, dc)

    def observe(self, process, root, phase):
        end = time.monotonic() + 65
        dashes = moved = answered = False
        while process.poll() is None:
            if (root / "failure.txt").exists():
                raise RuntimeError((root / "failure.txt").read_text(encoding="utf-8"))
            windows = self.owned(process.pid)
            if time.monotonic() >= end:
                raise TimeoutError(f"{phase} timed out, windows {[self.text(h) for h in windows]}")
            for hwnd in windows:
                kind = c.create_unicode_buffer(128)
                self.user.GetClassNameW(hwnd, kind, len(kind))
                if kind.value == "#32770" and not answered:
                    children = self.owned(process.pid, hwnd)
                    no = self.user.GetDlgItem(hwnd, 7)  # IDNO
                    if no in children and any(self.text(h).startswith("You have not yet selected an audio device")
                                              for h in children):
                        answered = self.user.PostMessageW(no, 0xf5, 0, 0)  # BM_CLICK
                if kind.value == "ReaMierNativeViewer" and not moved:
                    # Leave the ruler visible without resizing the cached CPU canvas.
                    moved = self.user.SetWindowPos(hwnd, None, 60, 400, 0, 0, 0x15)
                if kind.value == "REAPERwnd" and not dashes:
                    dashes = self.purple_dashes(hwnd)
            time.sleep(0.15)
        return dashes


def run(windows, exe, root, phase):
    for name in ("progress.txt", "result.json", "failure.txt"):
        (root / name).unlink(missing_ok=True)
    env = dict(os.environ, REAMIER_DISK_TEST_ROOT=str(root), REAMIER_DISK_TEST_PHASE=phase,
               REAMIER_RENDERER="cpu", REAMIER_VIEWER_IDLE_CACHE="1")
    args = [exe, "-newinst", "-new", "-nosplash", "-ignoreerrors", "-cfgfile",
            root / "reaper.ini", Path(__file__).resolve().with_suffix(".lua")]
    print(f"REAPER {phase}", flush=True)
    proc = subprocess.Popen(args, cwd=root, env=env)
    try:
        dashes = windows.observe(proc, root, phase)
    finally:
        if proc.poll() is None:
            proc.kill()
            proc.wait(timeout=10)
        if (root / "progress.txt").is_file():
            print((root / "progress.txt").read_text(encoding="utf-8").strip(), flush=True)
    if proc.returncode != 0 or not (root / "result.json").is_file():
        raise RuntimeError(f"{phase} stopped before completing, exit {proc.returncode}")
    result = json.loads((root / "result.json").read_text(encoding="utf-8"))
    if phase != "setup":
        writes, hits = result["viewer_disk_writes"], result["viewer_disk_hits"]
        print(f"{phase} writes={writes} hits={hits} purple_dashes={dashes}", flush=True)
        custom = phase == "custom"
        expected = (3 if custom else 6) << 30
        if (result["viewer_disk_auto"] == custom or result["configured_backend"] != "cpu"
                or result["viewer_disk_limit"] != expected or result["disk_budget"] != 0):
            raise RuntimeError(f"unexpected Viewer configuration: {result}")
        if not (hits > 0 if phase == "warm" else hits == 0 and writes > 0):
            raise RuntimeError(f"unexpected {phase} disk counters")
    return dashes


def test(args, root):
    windows = Windows()
    shutil.copytree(args.plugins, root / "UserPlugins")
    (root / "reaper.ini").write_text("[reaper]\nverchk=0\naudiocfgopen=0\n[audioconfig]\nmode=2\n")
    (root / "reaper-extstate.ini").write_text("[ReaMier]\nperformance=Auto,Auto,1,1,1024\n")
    # 64x36 RGB PNG. No media or codecs from the normal profile are needed.
    (root / "still.png").write_bytes(base64.b64decode(
        "iVBORw0KGgoAAAANSUhEUgAAAEAAAAAkCAIAAAC2bqvFAAAAOklEQVR42u3PQQkAAAgEsAtmN7PZzAw+"
        "hcEKLD31WgQEBAQEBAQEBAQEBAQEBAQEBAQEBAQEBAQEbhaOPVzE8WFmcAAAAABJRU5ErkJggg=="))
    cache = root / "ReaMier" / "ViewerCache"
    cache.parent.mkdir()
    (cache.parent / "viewer-cache-mib.txt").write_text("6144", encoding="ascii")
    run(windows, args.reaper, root, "setup")
    run(windows, args.reaper, root, "cold")
    cold = set(cache.glob("rmv1-*.rgba"))
    if not cold:
        raise RuntimeError("cold run did not publish a cache file")
    visible = run(windows, args.reaper, root, "warm")
    run(windows, args.reaper, root, "edited")
    if not set(cache.glob("rmv1-*.rgba")) - cold:
        raise RuntimeError("edit reused the original display identity")
    # Delete just the test records from the original render between processes.
    for file in cold:
        file.unlink()
    run(windows, args.reaper, root, "missing")
    if not any(file.is_file() for file in cold):
        raise RuntimeError("deleted display cache was not rebuilt")
    # Only edit the isolated profile with REAPER stopped. An identical project
    # in a different cache must miss without removing the first folder's frames.
    alternate = root / "second, cache"
    (root / "reaper-extstate.ini").write_text(
        f"[ReaMier]\nperformance=Auto,3GiB,1,1,1024\nviewer_cache_parent={alternate}\n", encoding="utf-8")
    run(windows, args.reaper, root, "custom")
    if not set((alternate / "ViewerCache").glob("rmv1-*.rgba")) or not any(file.is_file() for file in cold):
        raise RuntimeError("custom folder was ignored or prior cache removed")
    if args.require_ruler and not visible:
        raise RuntimeError("no purple dashes observed on the native time ruler")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("plugins", type=Path, help="staged UserPlugins directory")
    parser.add_argument("reaper", type=Path, help="path to extracted reaper.exe")
    parser.add_argument("--require-ruler", action="store_true", help="require visible Win32 desktop pixels")
    args = parser.parse_args()
    args.reaper = args.reaper.resolve(strict=True)
    if os.name != "nt" or not (args.plugins / "reaper_reamier.dll").is_file():
        parser.error("requires Windows and the staged ReaMier DLL")
    with tempfile.TemporaryDirectory(prefix="ReaMier-Disk-") as tmp:
        test(args, Path(tmp).resolve())
