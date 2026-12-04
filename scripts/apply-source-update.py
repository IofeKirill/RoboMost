#!/usr/bin/env python3
"""Apply an unpacked RoboMost source overlay without overwriting local edits.

Run the copy next to UPDATE_FILES.json and RoboMost/ in the update archive.
Only exact files with expected base SHA-256 are replaced or removed.
"""
import argparse
import hashlib
import json
import os
from pathlib import Path, PurePosixPath
import stat
import tempfile

SOURCE_FOLDERS = {"src", "runtime", "resources", "docs", "scripts", "tests"}
SOURCE_TOP_FILES = {
    ".clang-format", ".gitignore", "CMakeLists.txt", "README.md", "SOURCE_MANIFEST.json",
    "THIRD_PARTY_NOTICES.md", "RoboMost-LICENSE.txt", "LICENSE", "LICENSE.md", "LICENSE.txt", "COPYING",
    "blocks-zmrobo-dark.png",
}


def sha(path):
    with path.open("rb") as stream:
        return hashlib.file_digest(stream, "sha256").hexdigest() if hasattr(hashlib, "file_digest") else hashlib.sha256(stream.read()).hexdigest()


def safe_relative(value):
    if not isinstance(value, str) or not value or "\\" in value or ":" in value:
        raise ValueError("Unsafe source path: " + repr(value))
    path = PurePosixPath(value)
    if path.is_absolute() or str(path) != value or any(p in (".", "..", "") for p in value.split("/")):
        raise ValueError("Unsafe source path: " + value)
    if (len(path.parts) == 1 and value not in SOURCE_TOP_FILES) or (len(path.parts) > 1 and path.parts[0] not in SOURCE_FOLDERS):
        raise ValueError("Path is outside the distributable source folders: " + value)
    return path


def owned_path(root, relative):
    """Reject links at every level, including dangling links and junctions."""
    path = root
    for component in safe_relative(relative).parts:
        path = path / component
        if path.is_symlink() or (hasattr(path, "is_junction") and path.is_junction()):
            raise ValueError("Linked source path is preserved: " + relative)
        if path.exists() and path.resolve() != path.absolute():
            raise ValueError("Source path escapes its directory: " + relative)
    return path


def digest_record(entry, field="sha256"):
    value = entry.get(field)
    if not isinstance(value, str) or len(value) != 64 or any(c not in "0123456789abcdef" for c in value):
        raise ValueError("Invalid SHA-256 for " + repr(entry.get("path")))
    return value


def validate_package(package):
    manifest_path = package / "UPDATE_FILES.json"
    if manifest_path.is_symlink():
        raise ValueError("The update manifest must be a regular file")
    manifest = json.loads(manifest_path.read_text(encoding="utf-8"))
    if manifest.get("format") != "robomost-source-update" or manifest.get("schemaVersion") != 1:
        raise ValueError("Unknown source update format")
    files, removals = manifest["files"], manifest["removals"]
    seen = set()
    payload = package / "RoboMost"
    if not payload.is_dir() or payload.is_symlink():
        raise ValueError("The unpacked update must have a regular RoboMost folder")
    for entry in files + removals:
        relative = entry["path"]
        safe_relative(relative)
        if relative in seen:
            raise ValueError("Duplicate update path: " + relative)
        seen.add(relative)
        digest_record(entry)
        if not isinstance(entry.get("size"), int) or entry["size"] < 0:
            raise ValueError("Invalid source size: " + relative)
    if sorted(e["path"] for e in files) != sorted(manifest["changed"]) or sorted(e["path"] for e in removals) != sorted(manifest["removed"]):
        raise ValueError("Source change/removal lists disagree")
    # Validate every payload before changing even one destination file.
    for entry in files:
        previous = entry.get("previousSha256")
        if previous is not None:
            digest_record(entry, "previousSha256")
        source = owned_path(payload, entry["path"])
        if not source.is_file() or source.stat().st_size != entry["size"] or sha(source) != entry["sha256"]:
            raise ValueError("Update payload checksum mismatch: " + entry["path"])
    return manifest, payload


def apply_update(package, destination, check_only=False):
    package = Path(package).absolute()
    destination = Path(destination).absolute()
    if destination.is_symlink() or not destination.is_dir():
        raise ValueError("Choose the existing regular RoboMost source folder")
    destination = destination.resolve()
    manifest, payload = validate_package(package)
    cmake = owned_path(destination, "CMakeLists.txt")
    source_manifest = owned_path(destination, "SOURCE_MANIFEST.json")
    if not cmake.is_file() or "project(EV3Studio" not in cmake.read_text(encoding="utf-8-sig"):
        raise ValueError("The destination is not a RoboMost source project")
    current = json.loads(source_manifest.read_text(encoding="utf-8"))
    if current.get("version") not in (manifest["baseVersion"], manifest["version"]):
        raise ValueError("This overlay requires sources " + manifest["baseVersion"] + "; use the full source archive for other versions")
    report = {"version": manifest["version"], "checkOnly": check_only,
              "updated": [], "removed": [], "unchanged": [], "preserved": [], "failed": []}
    phases = (("updated", [e for e in manifest["files"] if e["path"] != "SOURCE_MANIFEST.json"]),
              ("removed", manifest["removals"]),
              ("updated", [e for e in manifest["files"] if e["path"] == "SOURCE_MANIFEST.json"]))
    for action, entries in phases:
        for entry in entries:
            relative = entry["path"]
            try:
                target = owned_path(destination, relative)
                if target.exists() and not target.is_file():
                    raise ValueError("Expected a regular source file")
                current_hash = sha(target) if target.exists() else None
                if action == "updated":
                    if current_hash == entry["sha256"]:
                        report["unchanged"].append(relative)
                        continue
                    if current_hash is not None and current_hash != entry.get("previousSha256"):
                        report["preserved"].append({"path": relative, "reason": "local changes or an unrecognized file"})
                        continue
                    if relative == "SOURCE_MANIFEST.json" and (report["preserved"] or report["failed"]):
                        report["preserved"].append({"path": relative, "reason": "resolve the preserved files before updating the source manifest"})
                        continue
                    if not check_only:
                        target.parent.mkdir(parents=True, exist_ok=True)
                        source = owned_path(payload, relative)
                        descriptor, temporary = tempfile.mkstemp(prefix=".robomost-source-update-", dir=target.parent)
                        try:
                            with os.fdopen(descriptor, "wb") as stream:
                                stream.write(source.read_bytes())
                            os.chmod(temporary, stat.S_IMODE(target.stat().st_mode if target.exists() else source.stat().st_mode))
                            # Recheck the destination immediately before replacement.
                            checked = owned_path(destination, relative)
                            if (sha(checked) if checked.exists() else None) != current_hash:
                                raise ValueError("Source changed while applying the update")
                            os.replace(temporary, checked)
                        finally:
                            if os.path.exists(temporary):
                                os.unlink(temporary)
                else:
                    if current_hash is None:
                        report["unchanged"].append(relative)
                        continue
                    if current_hash != entry["sha256"]:
                        report["preserved"].append({"path": relative, "reason": "modified obsolete source"})
                        continue
                    if not check_only:
                        checked = owned_path(destination, relative)
                        if sha(checked) != current_hash:
                            raise ValueError("Source changed while applying the update")
                        checked.unlink()
                report[action].append(relative)
            except ValueError as error:
                report["preserved"].append({"path": relative, "reason": str(error)})
            except OSError as error:
                report["failed"].append({"path": relative, "reason": str(error)})
    return report


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("source_folder", type=Path, help="Existing RoboMost source folder matching UPDATE_FILES.json baseVersion")
    parser.add_argument("--check", action="store_true", help="Check the update without changing any file")
    arguments = parser.parse_args()
    try:
        report = apply_update(Path(__file__).resolve().parent, arguments.source_folder, arguments.check)
    except (ValueError, KeyError, OSError, json.JSONDecodeError) as error:
        parser.exit(1, "Source update refused: " + str(error) + "\n")
    print(json.dumps(report, ensure_ascii=False, indent=2))
    return 2 if report["preserved"] or report["failed"] else 0


if __name__ == "__main__":
    raise SystemExit(main())
