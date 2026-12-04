#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""USB command adapter for the RoboMost NXT setup dialog on macOS."""

import argparse
import contextlib
import ctypes
from pathlib import Path
import re
import shutil
import subprocess
import sys
import tempfile
import time


TOOLS = Path(__file__).resolve().parent
sys.path.insert(0, str(TOOLS / "python-packages"))

import nxt.backend.usb
import nxt.error
import usb.backend.libusb1
import usb.core
import usb.util


NXT_USB = (0x0694, 0x0002)
SAMBA_USB = (0x03EB, 0x6124)
USB_LIBRARY = TOOLS / "libusb-1.0.dylib"
FILE_NAME = re.compile(r"[A-Za-z0-9_.-]{1,19}")


def get_backend():
    backend = usb.backend.libusb1.get_backend(find_library=lambda _: str(USB_LIBRARY))
    if backend is None:
        raise ValueError("Could not load the bundled USB library")
    return backend


def devices(backend, identity):
    vendor, product = identity
    return list(usb.core.find(find_all=True, backend=backend, idVendor=vendor, idProduct=product))


def usb_address(device):
    return f"usb:{device.bus}:{device.address}"


def selected_device(connected, address):
    matching = [device for device in connected if address in ("usb", usb_address(device))]
    if len(matching) != 1:
        raise ValueError("Select one NXT by its USB address or connect a single NXT")
    return matching[0]


def file_name(value):
    if not FILE_NAME.fullmatch(value) or value in {".", ".."}:
        raise ValueError("NXT file names must contain 1–19 ASCII letters, digits, dots, underscores or hyphens")
    return value


def upload_to_brick(brick, name):
    name = file_name(name)
    source = Path(name)
    limit = 262144 if source.suffix.lower() == ".rxe" else 60000
    if source.stat().st_size > limit:
        raise ValueError(f"{name} exceeds the NXT limit of {limit} bytes")
    data = source.read_bytes()
    previous = None
    try:
        target = brick.open_file(name, "wb", len(data))
    except nxt.error.FileExistsError:
        with brick.open_file(name, "rb") as backup:
            previous = backup.read()
        brick.file_delete(name)
        try:
            target = brick.open_file(name, "wb", len(data))
        except (OSError, nxt.error.ProtocolError):
            restore_file(brick, name, previous)
            raise
    try:
        with target:
            target.write(data)
    except (OSError, nxt.error.ProtocolError):
        restore_file(brick, name, previous)
        raise
    print(f"Uploaded {name} ({len(data)} bytes)")


def restore_file(brick, name, previous):
    try:
        with contextlib.suppress(nxt.error.FileNotFoundError):
            brick.file_delete(name)
        if previous is not None:
            with brick.open_file(name, "wb", len(previous)) as target:
                target.write(previous)
    except (OSError, nxt.error.ProtocolError) as error:
        print(f"NXT transfer recovery failed for {name}: {error}", file=sys.stderr)


def download_from_brick(brick, pattern):
    for name, size in list(brick.find_files(pattern)):
        name = file_name(name)
        with tempfile.NamedTemporaryFile(dir=".", delete=False) as target:
            temporary = Path(target.name)
            try:
                with brick.open_file(name, "rb") as source:
                    shutil.copyfileobj(source, target)
                if target.tell() != size:
                    raise ValueError(f"Incomplete transfer of {name}")
                target.close()
                temporary.replace(name)
            finally:
                temporary.unlink(missing_ok=True)
        print(f"Saved {name} ({size} bytes)")


def flash(backend, regular, address, name):
    image = Path(file_name(name))
    if image.suffix != ".rfw" or image.stat().st_size != 262144:
        raise ValueError("Expected a 256 KiB NXT firmware image")
    bootloaders = devices(backend, SAMBA_USB)
    if len(regular) + len(bootloaders) != 1:
        raise ValueError("Leave exactly one NXT connected before updating firmware")
    selected_device(regular or bootloaders, address)
    arguments = [str(TOOLS / "fwflash"), "-b" if bootloaders else "-y", str(image)]
    subprocess.run(arguments, check=True, timeout=150)
    for _ in range(30):
        if devices(backend, NXT_USB):
            return
        time.sleep(0.5)
    raise ValueError("The updated NXT did not return to normal USB mode")


def handle_command(brick, operation, value):
    if operation == "-versions":
        protocol, firmware = brick.get_firmware_version()
        print(f"Protocol: {protocol[0]}.{protocol[1]:02d}")
        print(f"Firmware: {firmware[0]}.{firmware[1]:02d}")
    elif operation == "-deviceinfo":
        name, address, _, free = brick.get_device_info()
        print(f"NXT: {name}\nBluetooth address: {address}\nFree flash: {free} bytes")
    elif operation == "-battery":
        print(f"Battery: {brick.get_battery_level()} mV")
    elif operation == "-listfiles":
        for name, size in brick.find_files(value):
            print(f"{name}  {size} bytes")
    elif operation == "-upload":
        download_from_brick(brick, value)
    elif operation == "-download":
        upload_to_brick(brick, value)
    elif operation == "-run":
        brick.start_program(file_name(value))
        print(f"Started {value}")
    elif operation == "-stop":
        with contextlib.suppress(nxt.error.NoActiveProgramError):
            brick.stop_program()
        print("NXT program stopped")
    else:
        raise ValueError(f"Unknown USB operation: {operation}")


def main(argv):
    if argv == ["--self-test"]:
        # A cloud runner may have no USB service. Verify the bundled library
        # and Python imports without requiring a physical controller.
        ctypes.CDLL(str(USB_LIBRARY)).libusb_init
        return
    parser = argparse.ArgumentParser(description=__doc__, prefix_chars="/")
    parser.add_argument("/COM", default="usb")
    parser.add_argument("command")
    args = parser.parse_args(argv)
    operation, _, value = args.command.partition("=")
    backend = get_backend()
    regular = devices(backend, NXT_USB)

    if operation == "-listbricks":
        bootloaders = devices(backend, SAMBA_USB)
        for connected, description in ((regular, "NXT"), (bootloaders, "NXT firmware recovery")):
            for device in connected:
                print(f"{usb_address(device)}  {description}")
        if not regular and not bootloaders:
            print("No NXT connected by USB")
        return
    if operation == "-firmware":
        flash(backend, regular, args.COM, value)
        return

    device = selected_device(regular, args.COM)
    device.default_timeout = 5000
    try:
        with nxt.backend.usb.USBSock(device).connect() as brick:
            handle_command(brick, operation, value)
    finally:
        usb.util.dispose_resources(device)


if __name__ == "__main__":
    try:
        main(sys.argv[1:])
    except (OSError, ValueError, nxt.error.ProtocolError, subprocess.SubprocessError) as error:
        print(f"Error: {error}", file=sys.stderr)
        sys.exit(1)
