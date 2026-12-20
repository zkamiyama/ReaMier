# SPDX-License-Identifier: GPL-3.0-or-later
"""Check every shipped PE, including MLT plugins loaded by filename."""
from pathlib import Path
import sys
import pefile

root = Path(sys.argv[1])
seen = set()
fail = []
for p in sorted(root.rglob("*")):
    if p.suffix.lower() not in {".dll", ".exe", ".clap"}:
        continue
    seen.add(p.name.lower())
    with pefile.PE(str(p), fast_load=True) as pe:
        pe.parse_data_directories(directories=[1, 13])
        deps = {d.dll.decode("ascii").lower() for key in
                ("DIRECTORY_ENTRY_IMPORT", "DIRECTORY_ENTRY_DELAY_IMPORT")
                for d in getattr(pe,key,[])}
        print(p.relative_to(root), "->", ", ".join(sorted(deps)))
        if {"vulkan-1.dll", "reamier_vk_loader.dll"} & deps or p.name.lower()=="vulkan-1.dll":
            fail.append(p.name)
if fail:
    raise SystemExit("Unexpected Vulkan imports or system DLL: " + ", ".join(fail))
required={"reaper_reamier.dll","mlt-7.dll","mltplacebo.dll","reamier_vk_loader.dll","reamier_lvp.dll"}
if required-seen or not any("placebo" in x and x!="mltplacebo.dll" for x in seen):
    raise SystemExit(f"Missing audited runtime: {required-seen}")
print(f"Verified {len(seen)} PE names, no loader imports")
