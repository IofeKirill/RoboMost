"""Build VEX IQ projects and transfer IQ2 programs through the VEX toolchain."""
import argparse
import json
import os
from pathlib import Path
import re
import shutil
import subprocess
import sys
import tempfile

HERE = Path(__file__).resolve().parent
USB_VENDOR = 0x2888
IQ2_BRAIN = 0x0200
IQ2_CONTROLLER = 0x0210


class ConnectionError(Exception):
    def __init__(self, reason, devices=()):
        self.reason = reason
        self.devices = devices


def report(**event):
    print("ROBOMOST_VEX:" + json.dumps(event), flush=True)


def installed_resources():
    if os.name == "nt":
        local = os.environ.get("LOCALAPPDATA")
        roots = [Path(local) / "Programs"] if local else []
        roots.extend(Path(os.environ[key]) for key in ("ProgramFiles", "ProgramFiles(x86)")
                     if os.environ.get(key))
        for root in roots:
            yield root / "VEXcode IQ" / "resources"


def find_sdk(override, platform):
    sdk = "vexiq" if platform == "IQ1" else "vexiq2"
    candidates = [override, HERE / "sdk", *(r / "sdk" for r in installed_resources())]
    for path in candidates:
        if path and (path / sdk / "lscript.ld").is_file():
            return path.resolve()
    raise FileNotFoundError(f"VEX SDK ({platform})")


def find_tool(root, name, platform=None):
    suffix = ".exe" if os.name == "nt" else ""
    roots = [root, HERE / "tools", *(r / "toolchain" for r in installed_resources())]
    for folder in filter(None, roots):
        folders = [folder, folder / "bin"]
        if platform:
            platform_dirs = (folder / platform / "win32", folder / platform, folder)
            component = "clang" if name == "clang" else "gcc"
            folders.extend(p / component / "bin" for p in platform_dirs)
        for directory in folders:
            path = directory / (name + suffix)
            if path.is_file():
                return str(path)
    path = shutil.which(name)
    if path:
        return path
    raise FileNotFoundError(name)


def run(tool, args):
    subprocess.run([tool, *map(str, args)], check=True)


def compiler_environment(clang):
    env = os.environ.copy()
    if sys.platform.startswith("linux") and Path(clang).parent == HERE / "tools/bin":
        key = "LD_LIBRARY_PATH"
        env[key] = os.pathsep.join(filter(None, (str(HERE / "tools/lib"), env.get(key))))
    return env


def build(platform, sdk_root, tools, source, output, slot, include_directory=None):
    iq1 = platform == "IQ1"
    sdk = sdk_root / ("vexiq" if iq1 else "vexiq2")
    gcc_version = "4.9.3" if iq1 else "7.3.1"
    cpp = sdk / "gcc/include/c++" / gcc_version
    headers = sorted((sdk / "clang").glob("*/include"))
    if not headers or not cpp.is_dir() or not (sdk / "lscript.ld").is_file():
        raise FileNotFoundError(f"VEX SDK ({platform}): {sdk}")
    clang = find_tool(tools, "clang", sdk.name)
    linker = find_tool(tools, "arm-none-eabi-ld", sdk.name)
    objcopy = find_tool(tools, "arm-none-eabi-objcopy", sdk.name)
    includes = [include_directory or source.parent, sdk / "include", headers[-1], cpp,
                cpp / "arm-none-eabi" / "armv7e-m" if iq1 else cpp / "arm-none-eabi",
                sdk / "gcc/include"]
    output.parent.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory(prefix="vex-iq-", dir=output.parent) as temp:
        temp = Path(temp)
        # Projects can supply their own vex.h alongside the program.
        (temp / "vex.h").write_text(
            '#pragma once\n#include <stdio.h>\n#include <stdlib.h>\n'
            '#include <string.h>\n#include <math.h>\n'
            f'#include "{"iq_cpp.h" if iq1 else "iq2_cpp.h"}"\n', encoding="utf-8")
        obj = temp / "program.o"
        elf = temp / "program.elf"
        binary = temp / "program.bin"
        flags = [
            "-x", "c++", "-target", "thumbv7-none-eabi", "-mthumb", "-mcpu=cortex-m4",
            "-mfpu=fpv4-sp-d16", "-mfloat-abi=hard", "-fshort-enums", "-Os",
            "-std=gnu++11", "-Werror=return-type", "-Wno-unknown-attributes",
            "-fno-rtti", "-fno-exceptions", "-fno-threadsafe-statics",
            "-ffunction-sections", "-fdata-sections", "-U__INT32_TYPE__", "-U__UINT32_TYPE__",
            "-D__INT32_TYPE__=long", "-D__UINT32_TYPE__=unsigned long",
            "-DVexIQ" if iq1 else "-DVexIQ2",
            *([f'-DIQNAME="{output.stem}"'] if iq1 else []),
            *(f"-I{path}" for path in [*includes, temp]), "-c", source, "-o", obj,
        ]
        subprocess.run([clang, *map(str, flags)], env=compiler_environment(clang), check=True)
        config = []
        if iq1:
            config = ["--defsym", f"_iqProgramConfig={hex(0x1B000001 | (slot << 16))}",
                      "--defsym", f"_iqProgramAddress={hex(0x20000 + (slot - 1) * 0x8000)}"]
        launch = "-lviqrt" if iq1 else "-lviq2rt"
        run(linker, [
            "-nostdlib", *config, "-T", sdk / "lscript.ld", "--gc-section",
            f"-L{sdk}", f"-L{sdk / 'gcc/libs'}", "-o", elf, obj, "--start-group",
            launch, "-lc_nano", "-lstdc++_nano", "-lm", "-lgcc", "--end-group",
        ])
        run(objcopy, ["-O", "binary", elf, binary])
        if not binary.stat().st_size:
            raise ValueError("Empty VEX IQ binary")
        if iq1 and binary.stat().st_size > 32 * 1024:
            raise ValueError("Program exceeds the 32 KiB VEX IQ1 slot")
        os.replace(binary, output)


def usb_connections():
    bundled_serial = HERE.parent / "zmrobo/python/site-packages"
    sys.path.append(str(bundled_serial))
    try:
        from serial.tools.list_ports import comports
        ports = comports()
    except (ImportError, OSError):
        return []
    return [port for port in ports if port.vid == USB_VENDOR and port.pid in (IQ2_BRAIN, IQ2_CONTROLLER)]


def probe_port(executable, port, radio=None):
    try:
        info = subprocess.run([executable, "--json", *([port] if port else [])],
                              capture_output=True, encoding="utf-8", errors="replace",
                              timeout=7, check=False)
    except subprocess.TimeoutExpired:
        return None
    for line in (info.stdout, info.stderr):
        start = line.find("{")
        if start < 0:
            continue
        try:
            response, _ = json.JSONDecoder().raw_decode(line[start:])
        except ValueError:
            continue
        if not isinstance(response, dict):
            continue
        identity = response.get("iq2") or response.get("IQ2")
        if not isinstance(identity, dict):
            continue
        brain = identity.get("brain")
        if isinstance(brain, dict) and brain:
            return {"port": port, "name": str(brain.get("name") or "VEX IQ 2"),
                    "radio": bool(identity.get("controller")) if radio is None else radio}
    return None


def discover(executable, serial="", radio=False):
    attached = usb_connections()
    if serial:
        pid = next((port.pid for port in attached if port.device == serial), None)
        tether = True if radio else pid == IQ2_CONTROLLER if pid is not None else None
        device = probe_port(executable, serial, tether)
        if device:
            return device
        raise ConnectionError("disconnected")

    physical = {}
    for port in attached:
        location = re.sub(r":\d+(?:\.\d+)?$", "", port.location or "")
        key = (port.pid, location or port.serial_number or port.device)
        physical.setdefault(key, []).append(port)

    def interface_priority(port):
        label = f"{port.interface or ''} {port.description or ''}".lower()
        if "communication" in label:
            return 0
        if "user" in label:
            return 2
        return 1

    devices = []
    for ports in physical.values():
        for port in sorted(ports, key=interface_priority):
            device = probe_port(executable, port.device, port.pid == IQ2_CONTROLLER)
            if device:
                devices.append(device)
                break
    if not physical:
        # vexcom can find the communications port itself on supported systems.
        device = probe_port(executable, "", True if radio else None)
        if device:
            return device
    if len(devices) == 1:
        return devices[0]
    if devices:
        raise ConnectionError("choose", devices)
    raise ConnectionError("pair" if any(pid == IQ2_CONTROLLER for pid, _ in physical) else "disconnected")


def upload(executable, device, slot, program):
    args = [executable, "--slot", str(slot), "--write", str(program), "--progress"]
    if device["radio"]:
        args += ["--chan", "1"]
    if device["port"]:
        args.append(device["port"])
    subprocess.run(args, timeout=100, check=True)


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--controller", choices=("IQ1", "IQ2"), required=True)
    parser.add_argument("--language", choices=("cpp", "python"), default="cpp")
    parser.add_argument("--source", type=Path)
    parser.add_argument("--include-directory", type=Path)
    parser.add_argument("--output", type=Path)
    parser.add_argument("--sdk", type=Path)
    parser.add_argument("--tools", type=Path)
    parser.add_argument("--slot", type=int, default=1)
    parser.add_argument("--upload", action="store_true")
    parser.add_argument("--probe", action="store_true")
    parser.add_argument("--vexcom", type=Path)
    parser.add_argument("--serial", default="")
    parser.add_argument("--controller-radio", action="store_true")
    args = parser.parse_args()
    if not 1 <= args.slot <= (4 if args.controller == "IQ1" else 8):
        parser.error("Slot is outside this controller's range")
    if (args.upload or args.probe) and args.controller != "IQ2":
        parser.error("VEX IQ1 uses a different uploader")
    if args.serial.startswith("-") or "\0" in args.serial:
        parser.error("Incorrect serial port")
    device = None
    if args.upload or args.probe:
        try:
            executable = str(args.vexcom.resolve()) if args.vexcom else find_tool(None, "vexcom")
            device = discover(executable, args.serial, args.controller_radio)
        except ConnectionError as error:
            report(error=error.reason, devices=error.devices)
            return 1
        except OSError as error:
            print(error, file=sys.stderr)
            report(error="uploader")
            return 1
        report(device=device)
    if args.probe:
        return 0
    if not args.source:
        parser.error("--source is required to build or upload")
    if args.language == "python":
        if args.controller != "IQ2":
            parser.error("Python requires IQ2")
        compile(args.source.read_bytes(), str(args.source), "exec")
    elif not args.output:
        parser.error("C++ requires --output")
    else:
        build(args.controller, find_sdk(args.sdk, args.controller), args.tools, args.source.resolve(),
              args.output.resolve(), args.slot, args.include_directory)
    if args.upload:
        try:
            upload(executable, device, args.slot, (args.source if args.language == "python" else args.output).resolve())
        except (OSError, subprocess.SubprocessError):
            report(error="transfer")
            return 1
    return 0


if __name__ == "__main__":
    try:
        sys.exit(main())
    except subprocess.CalledProcessError as error:
        tool = Path(error.cmd[0]).name
        print(f"{tool}: exit code {error.returncode}", file=sys.stderr)
        sys.exit(1)
    except (OSError, ValueError, SyntaxError) as error:
        print(error, file=sys.stderr)
        sys.exit(1)
