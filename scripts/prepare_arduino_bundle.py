#!/usr/bin/env python3
"""Build a relocatable RoboMost Arduino payload from the verified offline cache.

This developer-side script does not execute the target CLI and never downloads.
The application prepares its writable user profile itself, without Python.
"""
from __future__ import annotations

import argparse
import gzip
import hashlib
import json
import re
import shutil
import stat
import tarfile
import tempfile
import zipfile
from pathlib import Path, PurePosixPath


def sha256(path: Path) -> str:
    with path.open("rb") as stream:
        return hashlib.file_digest(stream, "sha256").hexdigest()


def safe_archive_name(name: str) -> None:
    parts = PurePosixPath(name.replace("\\", "/"))
    if parts.is_absolute() or ".." in parts.parts or ":" in name:
        raise ValueError(f"Unsafe archive path: {name}")


def extract(archive: Path, target: Path) -> None:
    target.parent.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory(prefix=".extract-", dir=target.parent) as temporary:
        temporary_path = Path(temporary)
        if zipfile.is_zipfile(archive):
            with zipfile.ZipFile(archive) as compressed:
                for member in compressed.infolist():
                    safe_archive_name(member.filename)
                    if stat.S_ISLNK(member.external_attr >> 16):
                        raise ValueError("Unexpected archive symlink")
                    destination = temporary_path / member.filename
                    if member.is_dir():
                        destination.mkdir(parents=True, exist_ok=True)
                    else:
                        destination.parent.mkdir(parents=True, exist_ok=True)
                        with compressed.open(member) as source, destination.open("wb") as output:
                            shutil.copyfileobj(source, output)
                        if member.external_attr >> 16 & 0o111:
                            destination.chmod(destination.stat().st_mode | 0o111)
        else:
            if not hasattr(tarfile, "data_filter"):
                raise RuntimeError("Use Python 3.12+ or updated Python 3.11 with tarfile.data_filter")
            with tarfile.open(archive) as compressed:
                for member in compressed.getmembers():
                    safe_archive_name(member.name)
                compressed.extractall(temporary_path, filter="data")
        members = list(temporary_path.iterdir())
        source = members[0] if len(members) == 1 and members[0].is_dir() else temporary_path
        shutil.copytree(source, target, dirs_exist_ok=True, symlinks=False)


def build(cache: Path, target: Path, host: str) -> dict:
    lock_path = cache / "DEPENDENCIES_LOCK.json"
    lock = json.loads(lock_path.read_text(encoding="utf-8"))
    if not lock.get("allDownloadsVerified") or lock.get("failures"):
        raise ValueError("The offline dependency cache is incomplete")
    if target.exists() and any(target.iterdir()):
        raise ValueError("Choose an empty target directory")
    target.mkdir(parents=True, exist_ok=True)
    used_archives = []
    omitted_library_directories = {
        "examples", "example", "extras", "docs", "doc", "tests", "test", ".git", ".github",
        ".vscode", "ci", "cookbook", "docker", "agents", "wiki", "images", "screenshots",
        "planner simulation",
    }
    for record in lock["files"]:
        if record["platform"] not in ("all", host):
            continue
        archive = cache / record["path"]
        if archive.stat().st_size != record["size"] or sha256(archive) != record["sha256"]:
            raise ValueError(f"Dependency cache integrity failure: {record['path']}")
        kind = record["kind"]
        if kind == "cli":
            destination = target / "bin"
        elif kind == "library":
            folder = re.sub(r"[^A-Za-z0-9_.-]", "_", record["name"])
            destination = target / "user/libraries" / folder
        else:
            destination = target / "data" / record["installSubdir"]
        extract(archive, destination)
        if kind == "library":
            # Keep the complete build sources, properties, licenses and notices.
            # Upstream examples remain in the original offline cache; they are
            # not shipped as RoboMost lessons or needed for ordinary compilation.
            for directory in tuple(destination.iterdir()):
                if directory.is_dir() and directory.name.lower() in omitted_library_directories:
                    shutil.rmtree(directory)
        used_archives.append({key: record[key] for key in ("kind", "name", "version", "path", "sha256")})
    data = target / "data"
    shutil.copy2(cache / "metadata/package_index.json", data / "package_index.json")
    (data / "library_index.json").write_bytes(gzip.decompress((cache / "metadata/library_index.json.gz").read_bytes()))
    executable = target / "bin" / ("arduino-cli.exe" if host == "windows-x64" else "arduino-cli")
    if not executable.is_file():
        raise ValueError("CLI is missing after extraction")
    if host != "windows-x64":
        executable.chmod(executable.stat().st_mode | 0o111)
    files = []
    for path in sorted(target.rglob("*")):
        if path.is_symlink():
            raise ValueError(f"Unexpected final symlink: {path}")
        if path.is_file():
            files.append({"path": path.relative_to(target).as_posix(), "size": path.stat().st_size,
                          "sha256": sha256(path), "executable": bool(path.stat().st_mode & 0o111)})
    bundle_id = hashlib.sha256(json.dumps({"platform": host, "files": files}, sort_keys=True).encode()).hexdigest()
    manifest = {
        "format": "robomost-bundled-arduino-sdk", "schemaVersion": 1, "platform": host,
        "bundleId": bundle_id, "lockSha256": sha256(lock_path), "cliVersion": lock["cliVersion"],
        "avrCoreVersion": lock["avrCoreVersion"], "libraryCount": lock["libraryCount"],
        "files": files, "sourceArchives": used_archives,
        "runtime": "RoboMost generates relocatable configuration and verifies an owned writable cache on first use. No Python is required on the target computer.",
    }
    (target / "ROBOMOST_BUNDLED_SDK.json").write_text(json.dumps(manifest, ensure_ascii=False, indent=2) + "\n", encoding="utf-8")
    print(json.dumps({"status": "prepared", "host": host, "target": str(target.resolve()),
                      "bundleId": bundle_id, "libraries": lock["libraryCount"], "files": len(files),
                      "sizeBytes": sum(row["size"] for row in files)}, indent=2))
    return manifest


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--cache", required=True, type=Path)
    parser.add_argument("--target", required=True, type=Path)
    parser.add_argument("--host", required=True,
                        choices=("windows-x64", "linux-x64", "macos-arm64", "macos-x64"))
    arguments = parser.parse_args()
    build(arguments.cache.resolve(), arguments.target.resolve(), arguments.host)
