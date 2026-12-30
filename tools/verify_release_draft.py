#!/usr/bin/env python3
"""Reject an incomplete or different GitHub draft before publishing it."""
import hashlib
import json
import os
from pathlib import Path
import sys

ASSETS = {
    "ReaMier-linux-x64.zip", "ReaMier-windows-x64.zip",
    "ReaMier-windows-x64-setup.exe", "ReaMier-source.tar.gz", "SHA256SUMS.txt",
}


def verify(draft, packet, tag, target=None):
    if (draft.get("tag_name") != tag or draft.get("draft") is not True
            or (target is not None and (draft.get("target_commitish") != target
                                        or draft.get("prerelease") is not False))):
        raise ValueError("Wrong draft tag or target")
    # The installer points users to these same-release downloads. Reject stale
    # directions even if the draft contains the correct bytes.
    body = draft.get("body") or ""
    base = f"https://github.com/zkamiyama/ReaMier/releases/download/{tag}/"
    if ("DependencySources/README.txt" not in body or
            any(f"]({base}{name})" not in body for name in
                ("ReaMier-windows-x64.zip", "ReaMier-source.tar.gz"))):
        raise ValueError("Missing or mismatched corresponding-source links")
    assets = draft.get("assets", [])
    if (len(assets) != len(ASSETS) or {a["name"] for a in assets} != ASSETS
            or {f.name for f in packet.iterdir()} != ASSETS):
        raise ValueError("Release asset names are incomplete or unexpected")
    for a in assets:
        name = a["name"]
        path = packet / name
        size = path.stat().st_size
        with path.open("rb") as f:
            digest = "sha256:" + hashlib.file_digest(f, "sha256").hexdigest()
        if (a.get("state") != "uploaded" or a.get("size") != size or size <= 0
                or a.get("digest") != digest):
            raise ValueError(f"Uploaded asset did not verify: {name}")
        if name.endswith("setup.exe") and size > 1024**3:
            raise ValueError("Installer exceeds the Windows updater limit")
    print(f"Verified all {len(ASSETS)} uploaded assets")


if __name__ == "__main__":
    try:
        target = os.environ["GITHUB_SHA"] if os.environ["GITHUB_REF"] == "refs/heads/main" else None
        verify(json.loads(Path(sys.argv[1]).read_text()), Path(sys.argv[2]),
               os.environ["RELEASE_TAG"], target)
    except (ValueError, OSError) as e:
        raise SystemExit(str(e))
