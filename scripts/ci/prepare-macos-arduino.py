#!/usr/bin/env python3
"""Download the pinned macOS Arduino SDK and build the offline RoboMost payload."""

import argparse
from concurrent.futures import ThreadPoolExecutor
import hashlib
import json
import os
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile


ARCHITECTURES = {"arm64": "macos-arm64", "x86_64": "macos-x64"}
LOCK = Path(__file__).with_name("macos-arduino-lock.json")
ASSEMBLER = LOCK.parent.parent / "prepare_arduino_bundle.py"
INDEXES = {
    "package_index.json": "https://downloads.arduino.cc/packages/package_index.json",
    "library_index.json.gz": "https://downloads.arduino.cc/libraries/library_index.json.gz",
}
AVR_BOARDS = (
    "arduino:avr:uno",
    "arduino:avr:nano:cpu=atmega328",
    "arduino:avr:nano:cpu=atmega328old",
    "arduino:avr:mega:cpu=atmega2560",
)


def download(url, destination):
    destination.parent.mkdir(parents=True, exist_ok=True)
    subprocess.run(
        ["curl", "--fail", "--silent", "--show-error", "--location", "--retry", "3",
         "--connect-timeout", "30", "--max-time", "300", "--output", destination, url],
        check=True,
    )


def fetch_archive(cache, entry):
    destination = cache / entry["path"]
    download(entry["url"], destination)
    with destination.open("rb") as stream:
        digest = hashlib.file_digest(stream, "sha256").hexdigest()
    if destination.stat().st_size != entry["size"] or digest != entry["sha256"]:
        raise ValueError(f"Arduino archive does not match the lock: {entry['path']}")


def prepare(arch, target):
    host = ARCHITECTURES[arch]
    lock = json.loads(LOCK.read_bytes())
    files = [entry for entry in lock["files"] if entry["platform"] in ("all", host)]
    count = sum(entry["kind"] == "library" for entry in files)
    if count != lock["libraryCount"]:
        raise ValueError(f"Arduino lock has {count} libraries for {host}")

    with tempfile.TemporaryDirectory(prefix="robomost-arduino-") as temporary:
        cache = Path(temporary)
        shutil.copyfile(LOCK, cache / "DEPENDENCIES_LOCK.json")
        with ThreadPoolExecutor(max_workers=6) as pool:
            archives = [pool.submit(fetch_archive, cache, entry) for entry in files]
            # These public indexes are catalogs for the board and library managers.
            # Every archive used by the build is verified independently against LOCK.
            catalogs = [pool.submit(download, url, cache / "metadata" / name)
                        for name, url in INDEXES.items()]
            for result in archives + catalogs:
                result.result()

        subprocess.run(
            [sys.executable, ASSEMBLER, "--cache", cache, "--target", target, "--host", host],
            check=True,
        )


def check_compile(target):
    # Match the directory layout RoboMost prepares on first use. Do not write to
    # the original payload, which the app checks against its signed inventory.
    with tempfile.TemporaryDirectory(prefix="robomost-arduino-check-") as temporary:
        work = Path(temporary)
        data, user, downloads = (work / name for name in ("data", "user", "downloads"))
        shutil.copytree(target / "data", data)
        shutil.copytree(target / "user", user)
        downloads.mkdir()
        config = work / "arduino-cli.yaml"
        config.write_text(json.dumps({
            "directories": {"data": str(data), "user": str(user), "downloads": str(downloads)},
            "updater": {"enable_notification": False},
        }), encoding="utf-8")

        sketch = work / "OfflineCheck"
        sketch.mkdir()
        (sketch / "OfflineCheck.ino").write_text(
            "#include <Stepper.h>\n"
            "Stepper motor(200, 8, 9);\n"
            "void setup() { pinMode(LED_BUILTIN, OUTPUT); motor.setSpeed(10); }\n"
            "void loop() { digitalWrite(LED_BUILTIN, HIGH); motor.step(1); }\n",
            encoding="utf-8",
        )

        # Fail an attempted download instead of silently relying on it in CI.
        unavailable_proxy = "http://127.0.0.1:1"
        environment = os.environ | {
            key: unavailable_proxy for key in ("HTTP_PROXY", "HTTPS_PROXY", "http_proxy", "https_proxy")
        } | {"NO_PROXY": "", "no_proxy": ""}
        for number, board in enumerate(AVR_BOARDS):
            output = work / f"output-{number}"
            print(f"Checking offline Arduino compilation for {board}", flush=True)
            subprocess.run(
                [target / "bin/arduino-cli", "--config-file", config, "compile", "--fqbn", board,
                 "--output-dir", output, sketch],
                check=True, env=environment,
            )
            if (output / "OfflineCheck.ino.hex").stat().st_size == 0:
                raise ValueError(f"Arduino CLI produced an empty program for {board}")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--arch", required=True, choices=ARCHITECTURES)
    parser.add_argument("--target", required=True, type=Path)
    parser.add_argument("--check-compile", action="store_true", help="Verify offline AVR compilation on macOS")
    args = parser.parse_args()
    target = args.target.resolve()
    prepare(args.arch, target)
    if args.check_compile:
        check_compile(target)


if __name__ == "__main__":
    main()
