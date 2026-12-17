#!/usr/bin/env python3
"""Collect and verify the exact source archives for the Windows runtime."""
# SPDX-License-Identifier: Unlicense
from __future__ import annotations

import argparse
import hashlib
import json
import os
from pathlib import Path
import re
import shutil
import subprocess
import tarfile
import tempfile

PORTS = frozenset({"dirent", "dlfcn-win32", "ffmpeg", "libiconv", "pthreads", "zlib", "opencolorio", "openexr", "imath", "expat", "minizip-ng", "pystring", "yaml-cpp", "libdeflate", "openjph", "zstd", "glslang"})
RECIPES = (
    "tools/build_mlt_windows.ps1", "tools/build_placebo.ps1", "tools/dependency_sources.py",
    "cmake/mlt-runtime/vcpkg.json", "cmake/mlt-runtime/triplets/reamier-x64-windows.cmake",
    "cmake/color/vcpkg.json", "cmake/mlt-runtime/triplets/reamier-static.cmake",
)
MANIFEST = "source-manifest.json"


def digest(path: Path, algorithm: str = "sha256") -> str:
    value = hashlib.new(algorithm)
    with path.open("rb") as stream:
        for chunk in iter(lambda: stream.read(1024 * 1024), b""):
            value.update(chunk)
    return value.hexdigest()


def read_json(path: Path) -> dict:
    return json.loads(path.read_text(encoding="utf-8-sig"))


def checked_run(argv: list[str], **options) -> None:
    subprocess.run(argv, check=True, timeout=900, **options)


def revision(repository: Path) -> str:
    dirty = subprocess.check_output(
        ["git", "-C", str(repository), "status", "--porcelain", "--untracked-files=no"], text=True)
    if dirty.strip():
        raise ValueError(f"Dependency source checkout is modified: {repository}")
    return subprocess.check_output(["git", "-C", str(repository), "rev-parse", "HEAD"], text=True).strip()


def source_spec(port: str, metadata: bytes, portfile: bytes, sourceforge_helper: bytes) -> dict:
    """Read the three download forms used by the pinned ports, failing closed."""
    info = json.loads(metadata)
    version = info.get("version", info.get("version-semver", info.get("version-string")))
    if info.get("name") != port or not isinstance(version, str):
        raise ValueError(f"Unsupported version metadata for {port}")
    text = portfile.decode("utf-8").replace("${VERSION}", version)
    match = re.search(r"vcpkg_(from_github|from_sourceforge|download_distfile)\((.*?)\n\)", text, re.S)
    if not match:
        raise ValueError(f"Unsupported source recipe for {port}")
    method, body = match.groups()

    def field(name: str, default: str | None = None) -> str:
        found = re.search(r"(?m)^\s*" + name + r'\s+(?:"([^"\r\n]+)"|([^\s)]+))', body)
        if found:
            return found.group(1) or found.group(2)
        if default is not None:
            return default
        raise ValueError(f"Missing {name} in {port}'s source recipe")

    sha512 = field("SHA512").lower()
    if not re.fullmatch(r"[0-9a-f]{128}", sha512):
        raise ValueError(f"The source recipe for {port} lacks an exact SHA512")
    if method == "from_github":
        repo, ref = field("REPO"), field("REF")
        if port=="expat" and ref=="${REF}":
            ref="R_"+version.replace(".","_")
        if not re.fullmatch(r"[A-Za-z0-9_.-]+/[A-Za-z0-9_.-]+", repo) or "${" in ref:
            raise ValueError(f"Unsupported GitHub reference for {port}")
        filename = f"{repo.replace('/', '-')}-{ref.replace('/', '_-')}.tar.gz"
        urls = [f"https://github.com/{repo}/archive/{ref}.tar.gz"]
    elif method == "from_sourceforge":
        repo, ref, filename = field("REPO"), field("REF", ""), field("FILENAME")
        suffix = f"{ref}/{filename}" if ref else filename
        url = f"https://sourceforge.net/projects/{repo}/files/{suffix}/download"
        mirrors = re.search(r"set\(sourceforge_mirrors(.*?)\)", sourceforge_helper.decode("utf-8"), re.S)
        if not mirrors:
            raise ValueError("Pinned SourceForge mirror recipe is unavailable")
        names = re.sub(r"#[^\r\n]*", "", mirrors.group(1)).split()
        urls = [url] + [f"{url}?use_mirror={name}" for name in names]
    else:
        filename = field("FILENAME")
        urls_section = re.search(r"\bURLS\s+(.*?)\n\s*(?:FILENAME|SHA512)\b", body, re.S)
        urls = re.findall(r'"(https://[^"\s]+)"', urls_section.group(1)) if urls_section else []
    if not re.fullmatch(r"[A-Za-z0-9_.-]+", filename) or not urls or any("${" in url for url in urls):
        raise ValueError(f"Unresolved source archive recipe for {port}")
    return {"port": port, "version": version, "port_version": info.get("port-version", 0),
            "file": f"downloads/{filename}", "upstream_sha512": sha512, "urls": urls,
            "portfile_sha256": hashlib.sha256(portfile).hexdigest(),
            "port_metadata_sha256": hashlib.sha256(metadata).hexdigest()}


def inventory(path: Path, relative: str) -> dict:
    return {"file": relative, "size": path.stat().st_size, "sha256": digest(path)}


def verify_file(bundle: Path, item: dict, expected: str) -> Path:
    if item.get("file") != expected:
        raise ValueError(f"Unexpected source inventory path: {item.get('file')}")
    path = bundle / expected
    if not path.is_file() or path.stat().st_size <= 0 or path.stat().st_size != item.get("size"):
        raise ValueError(f"Missing or incomplete source archive: {expected}")
    if digest(path) != item.get("sha256"):
        raise ValueError(f"Source inventory SHA256 mismatch: {expected}")
    return path


def verify_bundle(bundle: Path, runtime_manifest: Path, require_binding: bool = True) -> dict:
    record, runtime = read_json(bundle / MANIFEST), read_json(runtime_manifest)
    if record.get("schema_version") != 1:
        raise ValueError("Unsupported corresponding-source manifest")
    if require_binding and runtime.get("source_manifest_sha256") != digest(bundle / MANIFEST):
        raise ValueError("Runtime manifest does not bind this corresponding-source inventory")
    repos = record.get("repositories", [])
    if len(repos) != 2 or {item.get("name") for item in repos} != {"mlt", "vcpkg"}:
        raise ValueError("Both MLT and vcpkg source repositories are required")
    for item in repos:
        name = item["name"]
        path = verify_file(bundle, item, f"{name}-source.tar.gz")
        expected_revision = runtime.get(f"{name}_revision")
        with tarfile.open(path, "r:gz") as archive:
            if item.get("revision") != expected_revision or archive.pax_headers.get("comment") != expected_revision:
                raise ValueError(f"{name} source archive does not match the runtime's pinned commit")
    archives = record.get("archives", [])
    if len(archives) != len(PORTS) or {item.get("port") for item in archives} != PORTS:
        raise ValueError("Source inventory must match all pinned runtime and color ports")
    helper_name = "scripts/cmake/vcpkg_download_sourceforge.cmake"
    wanted = {helper_name} | {f"ports/{port}/{name}" for port in PORTS for name in ("vcpkg.json", "portfile.cmake")}
    contents = {}
    # A single forward pass avoids repeatedly decompressing the entire vcpkg
    # archive for individual recipe reads. Nothing is extracted to disk.
    with tarfile.open(bundle / "vcpkg-source.tar.gz", "r|gz") as archive:
        for entry in archive:
            if entry.name in wanted:
                stream = archive.extractfile(entry)
                if stream is None:
                    raise ValueError(f"Missing pinned source recipe: {entry.name}")
                contents[entry.name] = stream.read()
                if contents.keys() == wanted:
                    break
    if contents.keys() != wanted:
        raise ValueError("The vcpkg archive is missing required pinned port recipes")
    for item in archives:
        port = item["port"]
        spec = source_spec(port, contents[f"ports/{port}/vcpkg.json"], contents[f"ports/{port}/portfile.cmake"], contents[helper_name])
        if any(item.get(key) != value for key, value in spec.items()):
            raise ValueError(f"Source inventory disagrees with the included pinned port: {port}")
        path = verify_file(bundle, item, spec["file"])
        if digest(path, "sha512") != spec["upstream_sha512"]:
            raise ValueError(f"Upstream source SHA512 mismatch: {port}")
    present = {path.name for path in (bundle / "downloads").iterdir()}
    if present != {Path(item["file"]).name for item in archives}:
        raise ValueError("The source downloads directory contains missing or unlisted files")
    recipes = record.get("build_recipes", [])
    if len(recipes) != len(RECIPES) or {item.get("file") for item in recipes} != {f"recipe/{name}" for name in RECIPES}:
        raise ValueError("The corresponding-source build recipes are incomplete")
    for item in recipes:
        verify_file(bundle, item, item["file"])
    return record


def collect(vcpkg: Path, mlt: Path, output: Path, runtime_manifest: Path,
            command: Path, download_cache: Path) -> None:
    vcpkg, mlt, output = vcpkg.resolve(), mlt.resolve(), output.resolve()
    download_cache = download_cache.resolve()
    runtime = read_json(runtime_manifest)
    repos = {"vcpkg": vcpkg.resolve(), "mlt": mlt.resolve()}
    for name, root in repos.items():
        if revision(root) != runtime.get(f"{name}_revision"):
            raise ValueError(f"{name} checkout does not match the runtime manifest")
    # Read committed bytes: core.autocrlf may change checkout bytes on Windows,
    # whereas git archive preserves the repository's exact content.
    def committed(name: str) -> bytes:
        return subprocess.check_output(["git", "-C", str(vcpkg), "show", f"{runtime['vcpkg_revision']}:{name}"])
    helper = committed("scripts/cmake/vcpkg_download_sourceforge.cmake")
    specs = [source_spec(port, committed(f"ports/{port}/vcpkg.json"),
                         committed(f"ports/{port}/portfile.cmake"), helper) for port in sorted(PORTS)]
    output.parent.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory(prefix=f"{output.name}.incomplete-", dir=output.parent) as temporary:
        stage = Path(temporary)
        (stage / "downloads").mkdir()
        archives = []
        for spec in specs:
            destination = stage / spec["file"]
            filename = destination.name
            candidates = (output / spec["file"], download_cache / filename)
            reused = next((path for path in candidates if path.is_file()
                           and digest(path, "sha512") == spec["upstream_sha512"]), None)
            if reused:
                shutil.copyfile(reused, destination)
            else:
                # The pinned vcpkg download helper calls this same interface.
                # It runs even when install restored every binary from cache.
                checked_run([str(command.resolve()), "x-download", filename,
                             f"--vcpkg-root={vcpkg.resolve()}", f"--sha512={spec['upstream_sha512']}",
                             *[f"--url={url}" for url in spec["urls"]]], cwd=destination.parent)
            if digest(destination, "sha512") != spec["upstream_sha512"]:
                raise ValueError(f"Downloaded source archive has the wrong SHA512: {spec['port']}")
            archives.append({**spec, **inventory(destination, spec["file"])})
        repository_archives = []
        for name, root in repos.items():
            filename = f"{name}-source.tar.gz"
            checked_run(["git", "-C", str(root), "archive", "--format=tar.gz",
                         f"--output={stage / filename}", runtime[f"{name}_revision"]])
            repository_archives.append({"name": name, "revision": runtime[f"{name}_revision"],
                                        **inventory(stage / filename, filename)})
        recipe_inventory = []
        project = Path(__file__).resolve().parents[1]
        for name in RECIPES:
            destination = stage / "recipe" / name
            destination.parent.mkdir(parents=True, exist_ok=True)
            shutil.copyfile(project / name, destination)
            recipe_inventory.append(inventory(destination, f"recipe/{name}"))
        record = {"schema_version": 1, "repositories": repository_archives,
                  "archives": archives, "build_recipes": recipe_inventory}
        (stage / MANIFEST).write_text(json.dumps(record, indent=2, sort_keys=True) + "\n", encoding="utf-8")
        verify_bundle(stage, runtime_manifest, require_binding=False)
        # Publish only the selected source files. Never replace an unrelated
        # directory or let an interrupted copy resemble a complete bundle.
        backup = None
        if output.exists():
            if not (output / MANIFEST).is_file():
                raise ValueError(f"Refusing to replace an unmanaged source directory: {output}")
            backup = Path(tempfile.mkdtemp(prefix=f"{output.name}.previous-", dir=output.parent))
            backup.rmdir()
            os.replace(output, backup)
        try:
            os.replace(stage, output)
        except BaseException:
            if backup:
                os.replace(backup, output)
            raise
        if backup:
            shutil.rmtree(backup)
    print(f"Verified all {len(PORTS)} pinned runtime source archives in {output}")


def main() -> None:
    parser = argparse.ArgumentParser(description=__doc__)
    commands = parser.add_subparsers(dest="action", required=True)
    gather = commands.add_parser("collect")
    for option in ("vcpkg-root", "mlt-root", "bundle", "runtime-manifest", "vcpkg-command", "download-cache"):
        gather.add_argument(f"--{option}", type=Path, required=True)
    check = commands.add_parser("verify")
    check.add_argument("--bundle", type=Path, required=True)
    check.add_argument("--runtime-manifest", type=Path, required=True)
    args = parser.parse_args()
    try:
        if args.action == "collect":
            collect(args.vcpkg_root, args.mlt_root, args.bundle, args.runtime_manifest,
                    args.vcpkg_command, args.download_cache)
        else:
            verify_bundle(args.bundle, args.runtime_manifest)
            print("Corresponding-source inventory and all pinned archive hashes verified")
    except (ValueError, OSError, subprocess.SubprocessError, tarfile.TarError, KeyError) as error:
        raise SystemExit(f"Corresponding-source verification failed: {error}") from error


if __name__ == "__main__":
    main()
