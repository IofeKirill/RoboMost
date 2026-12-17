#!/usr/bin/env python3
"""Package a Release build, Qt WebEngine and the prepared Linux Arduino SDK."""

import argparse
import hashlib
import json
import os
from pathlib import Path
import re
import runpy
import shutil
import subprocess
import sys
import tempfile

SOURCE = Path(__file__).resolve().parent.parent
WINDOWS_SUFFIXES = {".cab", ".cat", ".dll", ".exe", ".lib", ".msi", ".pyd", ".rc", ".winmd"}
PLATFORM_PLUGINS = (
    "platforms/libqxcb.so",
    "platforms/libqwayland-egl.so",
    "platforms/libqwayland-generic.so",
    "platforms/libqoffscreen.so",
)
PLUGIN_GROUPS = (
    "imageformats", "iconengines", "tls", "xcbglintegrations",
    "wayland-decoration-client", "wayland-graphics-integration-client",
    "wayland-shell-integration",
)

LAUNCHER = """#!/bin/sh
set -eu
root=$(CDPATH= cd -- "$(dirname -- "$0")" && pwd -P)
export PATH="$root/bin:$PATH"
export LD_LIBRARY_PATH="$root/qt/lib${LD_LIBRARY_PATH:+:$LD_LIBRARY_PATH}"
export QTWEBENGINEPROCESS_PATH="$root/qt/libexec/QtWebEngineProcess"
export QTWEBENGINE_RESOURCES_PATH="$root/qt/resources"
export QTWEBENGINE_LOCALES_PATH="$root/qt/translations/qtwebengine_locales"
if [ "${1-}" = --software-3d ]; then
    export LIBGL_ALWAYS_SOFTWARE=1
    export QTWEBENGINE_CHROMIUM_FLAGS="${QTWEBENGINE_CHROMIUM_FLAGS:+$QTWEBENGINE_CHROMIUM_FLAGS }--ignore-gpu-blocklist"
    shift
fi
exec "$root/RoboMost" "$@"
"""


def distribution_files(directory, names):
    """Skip build caches and Windows-only binaries in shared assets."""
    path = Path(directory)
    return {
        name for name in names
        if name == "__pycache__" or Path(name).suffix.lower() in WINDOWS_SUFFIXES
        or (path == SOURCE / "runtime/zmrobo" and name == "python")
        or (path == SOURCE / "runtime/zmrobo3d" and name == "node")
    }


def materialize(source, destination):
    """Hard-link staging files where possible, preserving executable modes."""
    source = Path(source).resolve(strict=True)
    try:
        os.link(source, destination)
    except OSError:
        shutil.copy2(source, destination)
    return destination


def copy_file(source, target):
    target.parent.mkdir(parents=True, exist_ok=True)
    materialize(source, target)


def qt_runtime(installed, qt):
    target = installed / "qt"
    process = qt / "libexec/QtWebEngineProcess"
    copy_file(process, target / "libexec/QtWebEngineProcess")
    shutil.copytree(qt / "resources", target / "resources", copy_function=materialize)
    shutil.copytree(qt / "translations/qtwebengine_locales",
                    target / "translations/qtwebengine_locales", copy_function=materialize)
    for plugin in PLATFORM_PLUGINS:
        copy_file(qt / "plugins" / plugin, target / "plugins" / plugin)
    for group in PLUGIN_GROUPS:
        shutil.copytree(qt / "plugins" / group, target / "plugins" / group,
                        copy_function=materialize)
    for module in ("QtQml", "QtQuick", "QtWebEngine", "Qt"):
        source = qt / "qml" / module
        if source.is_dir():
            shutil.copytree(source, target / "qml" / module, copy_function=materialize)
    shutil.copytree(qt / "sbom", target / "sbom", copy_function=materialize)

    env = os.environ.copy()
    env["LD_LIBRARY_PATH"] = str(qt / "lib")
    source_libraries = qt / "lib"
    dynamic = [installed / "RoboMost", installed / "robomost-avr-helper", process]
    dynamic += sorted((target / "plugins").rglob("*.so"))
    dynamic += sorted((target / "qml").rglob("*.so"))
    copied = set()
    qt_modules = re.compile(r"^\s*(lib(?:Qt6|icu)\S+)\s+=>\s+(/\S+)\s+\(")
    for binary in dynamic:
        links = subprocess.check_output(["ldd", binary], env=env, text=True)
        for line in links.splitlines():
            match = qt_modules.match(line)
            if match and match[1] not in copied:
                copy_file(source_libraries / match[1], target / "lib" / match[1])
                copied.add(match[1])
        if "not found" in links:
            raise ValueError(f"Missing system libraries for {binary.name}\n{links}")
    if "libQt6WebEngineWidgets.so.6" not in copied:
        raise ValueError("Rebuild RoboMost with Qt WebEngine Widgets")
    (installed / "qt.conf").write_text(
        "[Paths]\nPrefix=qt\nLibraries=lib\nLibraryExecutables=libexec\n"
        "Data=.\nTranslations=translations\nPlugins=plugins\nQmlImports=qml\n",
        encoding="utf-8",
    )


def supplement_zmrobo_arm(staged, full):
    """Fill the two omissions in the compact Linux 1.0.1 toolchain from its matching full GCC."""
    def query(root, *flags):
        return subprocess.check_output([str(root/'bin/arm-none-eabi-gcc'),*flags],
                                       text=True,timeout=15).strip()
    if any(query(staged, flag)!=query(full, flag) for flag in ('-dumpmachine','-dumpfullversion')):
        raise ValueError('The compact and full GNU Arm toolchains must match.')
    if sha256_file(staged/'bin/arm-none-eabi-gcc') != sha256_file(full/'bin/arm-none-eabi-gcc'):
        raise ValueError('Use the exact original Linux GNU Arm compiler distribution.')
    for root in (staged,full):
        if query(root,'-dumpmachine')!='arm-none-eabi':
            raise ValueError('An ARM bare-metal compiler is required.')
    driver = Path(query(full,'-print-prog-name=cc1plus')).resolve()
    rel = driver.relative_to(full)
    if not driver.is_file() or not os.access(driver,os.X_OK):
        raise ValueError('Full compiler must include cc1plus')
    target = staged/rel
    target.parent.mkdir(parents=True,exist_ok=True)
    shutil.copy2(driver,target)
    flags = ['-mcpu=cortex-m7','-mthumb','-mfpu=fpv5-d16','-mfloat-abi=hard']
    # Preserve the multilib paths selected by the actual GCC version.
    for archive in ('libgcc.a','libc_nano.a'):
        source = Path(query(full,*flags,'-print-file-name='+archive)).resolve()
        relative = source.parent.relative_to(full)
        if not source.is_file() or 'thumb' not in relative.parts:
            raise ValueError('Missing Cortex-M7 archive '+archive)
        shutil.copytree(source.parent,staged/relative,dirs_exist_ok=True,copy_function=materialize)


def sha256_file(path):
    with path.open('rb') as stream:
        return hashlib.file_digest(stream,'sha256').digest()


def verify_zmrobo_arm(installed):
    """Compile and link from the files that will actually ship, without a host fallback."""
    tools = installed / 'toolchains/e6/bin'
    builder = installed / 'runtime/zmrobo/e6c/builder.py'
    env = {k: v for k,v in os.environ.items() if k not in
           ('GCC_EXEC_PREFIX','COMPILER_PATH','LIBRARY_PATH','C_INCLUDE_PATH','CPATH','CPLUS_INCLUDE_PATH')}
    env.update(ROBOMOST_E6_ARM_BIN=str(tools), PATH=str(tools))
    failures = []
    with tempfile.TemporaryDirectory(prefix='robomost-linux-arm-') as name:
        for board in ('E6','M6','E7'):
            for language in ('c','cpp'):
                example = Path(name) / (board + '.' + language)
                image = example.with_suffix('.' + language + '.bin')
                example.write_text('#define _TASK_1_ 1\n#include "zmrobo.h"\n'
                                   'void task1(void) { SetMotor(1, 10); SetMotorStop(1); }\n',
                                   encoding='utf-8')
                p = subprocess.run([sys.executable,'-I','-B',str(builder),'brick',str(example),
                                    str(image),'--board',board,'--language',language],env=env,
                                   capture_output=True,encoding='utf-8',timeout=120)
                if p.returncode or not image.is_file() or image.stat().st_size < 8:
                    failures.append(f'{board} {language}: {p.stderr.strip()[:360]}')
    if failures:
        raise ValueError('Incomplete Linux ZMROBO compiler. Check cc1plus and both Cortex-M4/M7 '
                         'multilib directories.\n' + '\n'.join(failures))


def stage(args, installed):
    for binary in ("RoboMost", "robomost-avr-helper"):
        copy_file(args.build / binary, installed / binary)
    qt_runtime(installed, args.qt)
    for tree in ("resources", "runtime", "docs", "licenses", "third_party/simavr"):
        shutil.copytree(SOURCE / tree, installed / tree, ignore=distribution_files,
                        copy_function=materialize)
    if args.e6_toolchain:
        if not (args.e6_toolchain / "bin/arm-none-eabi-gcc").is_file():
            raise ValueError("--e6-toolchain must contain the Linux ARM GCC")
        shutil.copytree(args.e6_toolchain, installed / "toolchains/e6", copy_function=materialize)
        if getattr(args, "e6_complete", None):
            supplement_zmrobo_arm(installed / "toolchains/e6", args.e6_complete)
        verify_zmrobo_arm(installed)
    copy_file(SOURCE / "THIRD_PARTY_NOTICES.md", installed / "THIRD_PARTY_NOTICES.md")
    shutil.copytree(args.qt_licenses, installed / "licenses/qt", copy_function=materialize)
    copy_file(args.node / "bin/node", installed / "bin/node")
    copy_file(args.node / "LICENSE", installed / "licenses/node/LICENSE.txt")
    python = installed / "runtime/zmrobo/python"
    shutil.copytree(SOURCE / "runtime/zmrobo/python/licenses", python / "licenses",
                    copy_function=materialize)
    for entry in (SOURCE / "runtime/zmrobo/python/site-packages").iterdir():
        if entry.name.startswith(("serial", "pyserial-", "bleak", "typing_extensions")):
            target = python / "site-packages" / entry.name
            if entry.is_dir():
                shutil.copytree(entry, target, ignore=distribution_files, copy_function=materialize)
            else:
                copy_file(entry, target)
    shutil.copytree(args.python_packages, python / "site-packages", dirs_exist_ok=True,
                    ignore=distribution_files, copy_function=materialize)
    sdk_manifest = json.loads((args.arduino_sdk / "ROBOMOST_BUNDLED_SDK.json").read_bytes())
    if sdk_manifest["platform"] != "linux-x64":
        raise ValueError("Use prepare_arduino_bundle.py --host linux-x64")
    shutil.copytree(args.arduino_sdk, installed / "arduino-sdk", copy_function=materialize)
    launcher = installed / "robomost"
    launcher.write_text(LAUNCHER, encoding="utf-8")
    launcher.chmod(0o755)


def component_paths(installed, rules):
    # Keep the choice of shared payloads in one place across both installers.
    module_for = rules["module_for"]
    modules = rules["MODULES"]
    for path in sorted(installed.rglob("*")):
        if not path.is_file():
            continue
        name = path.relative_to(installed).as_posix()
        if name in {"bin/node","resources/desktop-update.cjs","licenses/node/LICENSE.txt"}:
            continue  # Manual update verification is available with every component selection.
        module = module_for(name)
        if module == "core":
            continue
        if any(character in name for character in "\r\n|"):
            raise ValueError(f"Unexpected component path: {name!r}")
        any_of, required = modules[module]
        yield f"{any_of}|{required}|./{name}"


def pack(args, installed, work):
    payload = work / "payload.tar.xz"
    if args.legacy_manifest is not None:
        copy_file(args.legacy_manifest, installed / ".robomost-legacy-files")
    subprocess.run([
        "tar", "--hard-dereference", "-I", "xz -T4 -3", "-cf", payload, "-C", installed, ".",
    ], check=True)
    with payload.open("rb") as stream:
        checksum = hashlib.file_digest(stream, "sha256").hexdigest()
    rules = runpy.run_path(str(SOURCE / "scripts/package-alpha.py"))
    header = (SOURCE / "scripts/RoboMostLinuxInstaller.sh").read_text(encoding="utf-8")
    messages = (SOURCE / "scripts/installer-translations.sh").read_text(encoding="utf-8")
    header = header.replace("@INSTALL_MESSAGES@\n", messages)
    numeric_version, _, channel = args.version.partition("-")
    beta = channel == "beta"
    app_name = ("RoboMost Beta" if beta else "RoboMost Alpha") if channel else "RoboMost"
    if not channel:
        header = header.replace('"RoboMostAlpha $version"', '"RoboMost $version"')
    reported_version = f"{numeric_version} Beta" if beta else args.version
    header = header.replace("@VERSION@", reported_version).replace("@PAYLOAD_HASH@", checksum)
    header = header.replace("@APP_NAME@", app_name)
    header = header.replace("@ALL_COMPONENTS@", str(rules["SELECTION_ALL"]))
    paths = "".join(path + "\n" for path in component_paths(installed, rules))
    header = header.replace("@COMPONENT_FILES@\n", paths)
    header = header.replace("@PAYLOAD_LINE@", str(header.count("\n") + 1))
    output = work / args.output.name
    with output.open("wb") as stream, payload.open("rb") as archive:
        stream.write(header.encode("utf-8"))
        shutil.copyfileobj(archive, stream)
    output.chmod(0o755)
    output.replace(args.output)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    for name in ("build", "qt", "qt-licenses", "node", "python-packages", "arduino-sdk", "output"):
        parser.add_argument(f"--{name}", required=True, type=lambda text: Path(text).resolve())
    parser.add_argument("--e6-toolchain", type=lambda path: Path(path).resolve(),
                        help="Staged GNU Arm Embedded Toolchain for Linux")
    parser.add_argument("--e6-complete", type=lambda path: Path(path).resolve(),
                        help="Matching full Linux Arm GCC to supplement a compact --e6-toolchain")
    parser.add_argument("--legacy-manifest", type=Path,
                        help="File ownership manifest for an earlier release")
    parser.add_argument("--version", required=True)
    args = parser.parse_args()
    if args.e6_complete and not args.e6_toolchain:
        parser.error("--e6-complete requires --e6-toolchain")
    if not re.fullmatch(r"\d+\.\d+\.\d+(?:-(?:alpha(?:\.\d+)?|beta))?", args.version):
        parser.error("Expected a version such as 1.0.0, 0.4.5-alpha or 0.5.0-beta")
    args.output.parent.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory(prefix=".package-linux-", dir=args.output.parent) as work:
        directory = Path(work)
        installed = directory / "stage"
        stage(args, installed)
        pack(args, installed, directory)
    print(f"{args.output} ({args.output.stat().st_size} bytes)")


if __name__ == "__main__":
    main()
