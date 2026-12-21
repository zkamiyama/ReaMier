#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""Split verified dependency sources from a disposable, staged runtime tree."""
from __future__ import annotations

import argparse
import hashlib
import json
import re
import shutil
from pathlib import Path
from zipfile import ZIP_DEFLATED, ZipFile

from dependency_sources import verify_bundle

RELEASES = "https://github.com/zkamiyama/ReaMier/releases"
RUNTIME = "UserPlugins/ReaMier/runtime"
RUNTIME_MANIFEST = f"{RUNTIME}/dependency-manifest.json"
SOURCE_GUIDE = "DISTRIBUTION-SOURCES.md"
INVENTORY = "distribution-source-manifest.json"
COMMON_SOURCES = frozenset({
    "licenses/Slang/include/slang-cpp-prelude.h",
    "licenses/LZ4/lz4.c", "licenses/LZ4/lz4.h", "licenses/WDL/swell.h",
})
WINDOWS_EXTRA = frozenset({
    f"{RUNTIME}/vulkan/Vulkan-Headers.tar.gz",
    f"{RUNTIME}/vulkan/Vulkan-Loader.tar.gz",
    f"{RUNTIME}/licenses/libplacebo-source.tar.gz",
    "DependencySources/README.txt",
    "DependencySources/source-manifest.json",
    "DependencySources/mlt-source.tar.gz",
    "DependencySources/vcpkg-source.tar.gz",
    "DependencySources/mesa-26.3.2.tar.gz",
})
WINDOWS_CONTEXT = frozenset({RUNTIME_MANIFEST, f"{RUNTIME}/vulkan/revisions.json", f"{RUNTIME}/lavapipe/ORIGIN.txt"})
ARCHIVES = (".tar", ".tar.gz", ".tar.xz", ".tar.bz2", ".tar.zst", ".tgz", ".txz", ".tbz2", ".zip", ".7z")


def source_asset(platform: str) -> str:
    return f"ReaMier-{platform}-x64-dependency-sources.zip"


def source_path(name: str) -> bool:
    return name in COMMON_SOURCES or name in WINDOWS_EXTRA or name.startswith("DependencySources/")


def names(platform: str) -> frozenset[str]:
    return COMMON_SOURCES | (WINDOWS_EXTRA if platform == "windows" else frozenset())


def digest(stream) -> tuple[int, str]:
    size = 0
    sha = hashlib.sha256()
    while chunk := stream.read(1024 * 1024):
        size += len(chunk)
        sha.update(chunk)
    return size, sha.hexdigest()


def file_digest(path: Path) -> tuple[int, str]:
    with path.open("rb") as stream:
        return digest(stream)


def package_files(package: Path) -> dict[str, Path]:
    return {p.relative_to(package).as_posix(): p for p in package.rglob("*") if p.is_file()}


def guide_text(platform: str, tag: str, commit: str) -> str:
    prefix = f"{RELEASES}/download/{tag}"
    return (
        f"# ReaMier {tag} corresponding source\n\n"
        f"Build commit: `{commit}`. The source downloads are separate from the runtime.\n\n"
        f"- [ReaMier source including build and installation recipes]({prefix}/ReaMier-source.tar.gz)\n"
        f"- [Bundled dependency sources and recipes ({platform} x64)]({prefix}/{source_asset(platform)})\n"
        f"- [SHA-256 for all release downloads]({prefix}/SHA256SUMS.txt)\n"
        f"- [Matching GitHub release]({RELEASES}/tag/{tag})\n\n"
        "The sources are offered on the same release page at no additional charge.\n"
        "See THIRD_PARTY_NOTICES.md and the shipped license texts for notices.\n"
        "Do not use the repository snapshot alone to rebuild packaged dependencies.\n"
    )


def validate_identity(tag: str, commit: str) -> None:
    if not re.fullmatch(r"v\d+\.\d+\.\d+(?:-[0-9A-Za-z]+(?:[.-][0-9A-Za-z]+)*)?", tag, re.ASCII) or not re.fullmatch(r"[0-9a-f]{40}", commit):
        raise ValueError("Expected a versioned release tag and full commit SHA")


def verify_split(package: Path, archive: Path, platform: str, tag: str, commit: str) -> int:
    validate_identity(tag, commit)
    files = package_files(package)
    stray = [name for name in files if source_path(name) or name.lower().endswith(ARCHIVES)]
    if stray or (package / "DependencySources").exists():
        raise ValueError(f"Dependency source still in the runtime: {stray}")
    guide = guide_text(platform, tag, commit).encode()
    if (package / SOURCE_GUIDE).read_bytes() != guide:
        raise ValueError("Source directions do not identify this exact release")
    if archive.name != source_asset(platform):
        raise ValueError("Dependency asset has an unexpected name")
    context = WINDOWS_CONTEXT if platform == "windows" else frozenset()
    with ZipFile(archive) as source:
        members = [x.filename for x in source.infolist()]
        payload = set(members) - {INVENTORY, SOURCE_GUIDE}
        if len(set(members)) != len(members) or not (names(platform) | context) <= payload:
            raise ValueError("Dependency asset has missing or duplicate archive members")
        if any(not source_path(name) and name not in context for name in payload):
            raise ValueError("Non-source runtime file found in the source asset")
        if source.read(SOURCE_GUIDE) != guide:
            raise ValueError("Dependency asset has mismatched source directions")
        record = json.loads(source.read(INVENTORY))
        if (record.get("platform"), record.get("tag"), record.get("commit")) != (platform, tag, commit):
            raise ValueError("Dependency asset does not match the tested commit")
        listed = record.get("files", {})
        if set(listed) != payload:
            raise ValueError("Unlisted or missing matching dependency sources")
        for name in sorted(payload):
            with source.open(name) as stream:
                size, sha = digest(stream)  # also validates CRC
            if not size or {"size": size, "sha256": sha} != listed[name]:
                raise ValueError(f"Dependency asset content differs from staging: {name}")
            if name in context and file_digest(files[name]) != (size, sha):
                raise ValueError(f"Runtime provenance and source asset do not match: {name}")
    return len(payload)


def split(package: Path, output: Path, platform: str, tag: str, commit: str) -> Path:
    validate_identity(tag, commit)
    package = package.resolve(strict=True)
    output = output.resolve()
    if output.is_relative_to(package):
        raise ValueError("Source asset must be staged outside the runtime package")
    files = package_files(package)
    moved = {n for n in files if source_path(n)}
    context = WINDOWS_CONTEXT if platform == "windows" else frozenset()
    required = names(platform) | context
    if not required <= files.keys():
        raise ValueError(f"Missing exact dependency sources or provenance: {sorted(required-files.keys())}")
    unexpected = [n for n in files if n not in moved and n.lower().endswith(ARCHIVES)]
    if unexpected or (platform == "linux" and moved != COMMON_SOURCES):
        raise ValueError(f"Unclassified archive or unexpected platform files: {unexpected}")
    if platform == "windows":
        # Verify the build's MLT/FFmpeg/static-color recipe pins and their exact
        # source bytes before detaching them from the tested development tree.
        verify_bundle(package / "DependencySources", package / RUNTIME_MANIFEST)

    output.mkdir(parents=True, exist_ok=True)
    asset = output / source_asset(platform)
    guide = guide_text(platform, tag, commit).encode()
    inventory = {"platform": platform, "tag": tag, "commit": commit, "files": {}}
    with ZipFile(asset, "x", compression=ZIP_DEFLATED, compresslevel=6) as bundled:
        bundled.writestr(SOURCE_GUIDE, guide)
        for name in sorted(moved | context):
            size, sha = file_digest(files[name])
            inventory["files"][name] = {"size": size, "sha256": sha}
            bundled.write(files[name], name)
        bundled.writestr(INVENTORY, json.dumps(inventory, indent=2, sort_keys=True) + "\n")

    # Fail closed before removing any sources from the disposable staging tree.
    with ZipFile(asset) as bundled:
        for name in sorted(moved | context):
            with bundled.open(name) as stream:
                size, sha = digest(stream)
            if not size or inventory["files"][name] != {"size": size, "sha256": sha}:
                raise ValueError(f"Could not recover exact source bytes: {name}")
    for name in moved:
        if not name.startswith("DependencySources/"):
            files[name].unlink()
    if platform == "windows":
        shutil.rmtree(package / "DependencySources")
    (package / SOURCE_GUIDE).write_bytes(guide)
    verify_split(package, asset, platform, tag, commit)
    return asset


def main() -> None:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--package", type=Path, required=True)
    parser.add_argument("--output", type=Path, required=True)
    parser.add_argument("--platform", choices=("linux", "windows"), required=True)
    parser.add_argument("--commit", required=True)
    parser.add_argument("--tag", help="Exact release tag for a tagged build; defaults to the project version")
    args = parser.parse_args()
    root = Path(__file__).resolve().parents[1]
    project_version = re.search(r"^project\(ReaMier VERSION (\d+\.\d+\.\d+) LANGUAGES ", (root / "CMakeLists.txt").read_text(), re.M)
    if not project_version:
        raise SystemExit("Missing ReaMier project version")
    try:
        version = f"v{project_version[1]}"
        tag = args.tag or version
        if tag.split("-", 1)[0] != version:
            raise ValueError(f"Release tag {tag} differs from CMake project version {version}")
        path = split(args.package, args.output, args.platform, tag, args.commit)
    except (OSError, ValueError) as error:
        raise SystemExit(f"Dependency sources could not be separated: {error}") from error
    print(f"Verified separate dependency source archive: {path} | {path.stat().st_size:,} bytes")


if __name__ == "__main__":
    main()
