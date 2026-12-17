#!/usr/bin/env python3
"""Assemble the common RoboMost release payload as a native macOS application and DMG."""

import argparse
import hashlib
import json
import os
from pathlib import Path, PurePosixPath
import platform
import plistlib
import shutil
import subprocess
import sys
import tempfile


SOURCE = Path(__file__).resolve().parent.parent
ARCHITECTURES = {"arm64": "macos-arm64", "x86_64": "macos-x64"}
WINDOWS = {".dll", ".exe", ".lib", ".pyd", ".rc", ".cat", ".winmd", ".msi", ".cab"}
MACHO_MAGIC = {bytes.fromhex(raw) for raw in (
    "feedface", "cefaedfe", "feedfacf", "cffaedfe", "cafebabe", "bebafeca", "cafebabf", "bfbafeca",
)}


def command(*arguments, **options):
    return subprocess.check_output([str(arg) for arg in arguments], text=True, **options).strip()


def copy_file(source, target):
    target.parent.mkdir(parents=True, exist_ok=True)
    shutil.copy2(source, target)


def caches(directory, names):
    return {name for name in names if name == "__pycache__" or name.endswith((".pyc", ".pyo"))}


def shared_assets(directory, names):
    path = Path(directory)
    ignored = caches(directory, names)
    ignored.update(name for name in names if Path(name).suffix.lower() in WINDOWS)
    if path == SOURCE / "runtime/zmrobo":
        ignored.add("python")
    if path == SOURCE / "runtime/zmrobo3d":
        ignored.add("node")
    if path == SOURCE / "runtime/spike/compiler":
        ignored.update(name for name in names if (path / name).is_dir() and name != "common")
    return ignored


def require_arch(binary, arch):
    if not binary.is_file() or not os.access(binary, os.X_OK) or arch not in command("lipo", "-archs", binary).split():
        raise ValueError(f"Expected an executable for {arch}: {binary}")


def version_minimum(binary, arch):
    building = False
    for line in command("otool", "-arch", arch, "-l", binary).splitlines():
        pair = line.split()
        if len(pair) != 2:
            continue
        key, value = pair
        if key == "cmd":
            building = value in ("LC_BUILD_VERSION", "LC_VERSION_MIN_MACOSX")
        if building and key in ("minos", "version"):
            return tuple(map(int, value.split(".")))
    raise ValueError(f"No macOS deployment target recorded in {binary}")


def file_digest(path):
    with path.open("rb") as stream:
        return hashlib.file_digest(stream, "sha256").hexdigest()


def arduino_inventory(root, host):
    metadata = root / "ROBOMOST_BUNDLED_SDK.json"
    manifest = json.loads(metadata.read_bytes())
    if (manifest["format"], manifest["schemaVersion"], manifest["platform"]) != (
        "robomost-bundled-arduino-sdk", 1, host
    ):
        raise ValueError(f"Arduino SDK architecture does not match {host}")
    expected = {}
    for entry in manifest["files"]:
        relative = PurePosixPath(entry["path"])
        if not relative.parts or str(relative) != entry["path"] or relative.is_absolute() or ".." in relative.parts:
            raise ValueError(f"Invalid Arduino SDK asset path: {relative}")
        if entry["path"].casefold() in expected:
            raise ValueError(f"Duplicate Arduino SDK asset path: {relative}")
        expected[entry["path"].casefold()] = entry
    for path in root.rglob("*"):
        if path.is_symlink():
            raise ValueError(f"Arduino SDK file is a symlink: {path}")
        if path.is_dir() or path == metadata:
            continue
        entry = expected.pop(path.relative_to(root).as_posix().casefold(), None)
        if entry is None or path.stat().st_size != entry["size"] or file_digest(path) != entry["sha256"]:
            raise ValueError(f"Arduino SDK integrity failure: {path}")
    if expected:
        raise ValueError(f"Missing Arduino SDK asset: {next(iter(expected))}")
    return manifest


def seal_arduino_inventory(root, manifest):
    # codesign modifies Mach-O bytes. Preserve archive provenance and describe the
    # installed files that RoboMost will verify on first use.
    for entry in manifest["files"]:
        path = root / entry["path"]
        entry.update(size=path.stat().st_size, sha256=file_digest(path))
    identity = json.dumps({"platform": manifest["platform"], "files": manifest["files"]}, sort_keys=True)
    manifest["bundleId"] = hashlib.sha256(identity.encode()).hexdigest()
    (root / "ROBOMOST_BUNDLED_SDK.json").write_text(
        json.dumps(manifest, ensure_ascii=False, indent=2) + "\n", encoding="utf-8",
    )


def require_relative_links(root):
    for path in root.rglob("*"):
        if path.is_symlink() and (path.readlink().is_absolute() or not path.resolve(strict=True).is_relative_to(root)):
            raise ValueError(f"Runtime symlink leaves its payload: {path}")


def stage(args, application, arch):
    original = args.build / "RoboMost.app/Contents"
    contents = application / "Contents"
    resources = contents / "Resources"
    copy_file(original / "Info.plist", contents / "Info.plist")
    for name in ("RoboMost", "robomost-avr-helper"):
        copy_file(original / "MacOS" / name, contents / "MacOS" / name)
    for directory in ("resources", "runtime", "docs", "licenses", "third_party/simavr"):
        shutil.copytree(SOURCE / directory, resources / directory, ignore=shared_assets)
    if args.without_roboforma:
        shutil.rmtree(resources / "resources/roboforma")
    copy_file(SOURCE / "THIRD_PARTY_NOTICES.md", resources / "THIRD_PARTY_NOTICES.md")
    copy_file(SOURCE / "RoboMost-LICENSE.txt", resources / "RoboMost-LICENSE.txt")
    shutil.copytree(args.qt_licenses, resources / "licenses/qt")
    copy_file(args.node / "LICENSE", resources / "licenses/node/LICENSE.txt")
    copy_file(args.node / "bin/node", contents / "Helpers/node")
    require_relative_links(args.python)
    shutil.copytree(args.python, resources / "python", symlinks=True, ignore=caches)
    shutil.copytree(args.python_packages, resources / "runtime/zmrobo/python/site-packages", ignore=caches)
    spike = resources / "runtime/spike/compiler" / ARCHITECTURES[arch]
    shutil.copytree(args.spike_compilers, spike, ignore=caches)
    if args.arduino_sdk:
        shutil.copytree(args.arduino_sdk, resources / "arduino-sdk")
    if args.toolchains:
        require_relative_links(args.toolchains)
        shutil.copytree(args.toolchains, resources / "toolchains", symlinks=True, ignore=shared_assets)

    main = contents / "MacOS/RoboMost"
    helper = contents / "MacOS/robomost-avr-helper"
    node = contents / "Helpers/node"
    python = resources / "python/bin/python3"
    cli = resources / "arduino-sdk/bin/arduino-cli" if args.arduino_sdk else None
    compilers = [spike / f"mpy_cross_v{version}/mpy-cross" for version in (5, 6)]
    executables = [main, helper, node, python, *compilers]
    if cli:
        executables.append(cli)
    for binary in executables:
        require_arch(binary, arch)
    minimum = max(version_minimum(binary, arch) for binary in executables)
    with (contents / "Info.plist").open("rb") as stream:
        info = plistlib.load(stream)
    iconset = application.parent.parent / "RoboMost.iconset"
    iconset.mkdir()
    for points in (16, 32, 128, 256, 512):
        for factor in (1, 2):
            pixels = str(points * factor)
            suffix = "@2x" if factor == 2 else ""
            out = iconset / f"icon_{points}x{points}{suffix}.png"
            command("sips", "-z", pixels, pixels, SOURCE / "resources/icons/robomost.png", "--out", out)
    command("iconutil", "-c", "icns", iconset, "-o", resources / "RoboMost.icns")
    info["CFBundleIconFile"] = "RoboMost.icns"
    if info["CFBundleExecutable"] != main.name:
        raise ValueError("Unexpected CMake application bundle")
    info["LSMinimumSystemVersion"] = ".".join(map(str, minimum))
    with (contents / "Info.plist").open("wb") as stream:
        plistlib.dump(info, stream)
    print(f"Bundle minimum from primary executable metadata: macOS {info['LSMinimumSystemVersion']}", flush=True)
    return main, helper, node, python, cli


def custom_binaries(resources):
    for directory in (
        "python", "runtime/zmrobo/python/site-packages", "runtime/spike/compiler", "arduino-sdk", "toolchains",
    ):
        for path in (resources / directory).rglob("*"):
            if path.is_file() and not path.is_symlink():
                with path.open("rb") as stream:
                    if stream.read(4) in MACHO_MAGIC:
                        yield path


def sign_and_verify(args, application, binaries, manifest, work):
    main, helper, node, python, cli = binaries
    sign_flag = f"-sign-for-notarization={args.sign_identity}" if args.sign_identity else "-codesign=-"
    command(args.qt / "bin/macdeployqt", application, f"-executable={helper}", "-no-strip", sign_flag)
    frameworks = application / "Contents/Frameworks"
    if not (frameworks / "QtWebEngineCore.framework").is_dir() or not list(frameworks.rglob("QtWebEngineProcess")):
        raise ValueError("The Qt kit did not deploy the Qt WebEngine process")
    resources = application / "Contents/Resources"
    if args.sign_identity:
        signing = ("codesign", "--force", "--sign", args.sign_identity, "--options", "runtime", "--timestamp")
        for binary in custom_binaries(resources):
            command(*signing, binary)
        entitlements = work / "node-entitlements.plist"
        with entitlements.open("wb") as stream:
            plistlib.dump({"com.apple.security.cs.allow-jit": True}, stream)
        command(*signing, "--entitlements", entitlements, node)

    if manifest:
        seal_arduino_inventory(resources / "arduino-sdk", manifest)
    # The final outer signature includes any resource and standalone helper changes.
    if args.sign_identity:
        command(*signing, application)
    else:
        command("codesign", "--force", "--sign", "-", application)
    command("codesign", "--verify", "--deep", "--strict", application)
    env = {**os.environ, "QT_QPA_PLATFORM": "offscreen"}
    result = command(main, "--version", env=env)
    with (application / "Contents/Info.plist").open("rb") as stream:
        version = plistlib.load(stream)["CFBundleShortVersionString"]
    if f"RoboMost {version}" != result:
        raise ValueError(f"Expected RoboMost {version}, got {result!r}")
    command(main, "--check-installation", env=env)
    print(f"Verified {result}, {platform.machine()}", flush=True)
    command(node, "--version")
    packages = resources / "runtime/zmrobo/python/site-packages"
    command(python, "-I", "-B", "-c",
            "import sys; sys.path.insert(0, sys.argv[1]); import bleak, serial, CoreBluetooth", packages)
    if cli:
        command(cli, "version")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    for name in ("build", "qt", "qt-licenses", "node", "python", "python-packages", "spike-compilers", "output"):
        parser.add_argument(f"--{name}", required=True, type=lambda path: Path(path).resolve())
    arduino = parser.add_mutually_exclusive_group(required=True)
    arduino.add_argument("--arduino-sdk", type=lambda path: Path(path).resolve())
    arduino.add_argument("--preview-without-arduino-sdk", action="store_true")
    parser.add_argument("--toolchains", type=lambda path: Path(path).resolve())
    parser.add_argument("--without-roboforma", action="store_true", help="Build a smaller app without Robot Designer")
    parser.add_argument("--sign-identity")
    parser.add_argument("--notary-profile")
    args = parser.parse_args()
    arch = platform.machine()
    if sys.platform != "darwin" or arch not in ARCHITECTURES:
        parser.error("Run on macOS with Xcode Command Line Tools and native Qt for the target CPU")
    if args.output.suffix != ".dmg":
        parser.error("Output must end in .dmg")
    if bool(args.sign_identity) != bool(args.notary_profile):
        parser.error("Set both --sign-identity and --notary-profile for public distribution")
    if args.preview_without_arduino_sdk and args.sign_identity:
        parser.error("Preview packaging is for testing without a bundled Arduino SDK")
    manifest = arduino_inventory(args.arduino_sdk, ARCHITECTURES[arch]) if args.arduino_sdk else None
    args.output.parent.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory(prefix=".package-macos-", dir=args.output.parent) as temporary:
        work = Path(temporary)
        volume = work / "volume"
        application = volume / "RoboMost.app"
        binaries = stage(args, application, arch)
        sign_and_verify(args, application, binaries, manifest, work)
        (volume / "Applications").symlink_to("/Applications")
        image = work / args.output.name
        command("hdiutil", "create", "-srcfolder", volume, "-volname", "RoboMost", "-format", "UDZO", image)
        if args.sign_identity:
            command("codesign", "--sign", args.sign_identity, "--timestamp", image)
            command("xcrun", "notarytool", "submit", image, "--keychain-profile", args.notary_profile, "--wait")
            command("xcrun", "stapler", "staple", image)
            command("xcrun", "stapler", "validate", image)
        command("hdiutil", "verify", image)
        image.replace(args.output)
    print(f"{args.output} ({args.output.stat().st_size} bytes)")


if __name__ == "__main__":
    try:
        main()
    except (OSError, ValueError, KeyError, subprocess.CalledProcessError) as error:
        raise SystemExit(str(error)) from None
