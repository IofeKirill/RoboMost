#!/usr/bin/env python3
"""Assemble the RoboMost alpha installer from the app and verified components."""
import argparse
import hashlib
import json
import os
import shutil
import stat
import subprocess
from pathlib import Path, PurePosixPath
from urllib.parse import quote, urlsplit
from zipfile import ZIP_DEFLATED, ZipFile

ROOT = Path(__file__).resolve().parent.parent
QT_PLUGINS = {"platforms", "imageformats", "iconengines", "styles", "tls", "translations", "networkinformation"}
WEBVIEW2_BOOTSTRAPPER_SHA256 = "fc2972da71d43e0c57b8d85a5cb9b200ed221f723cf43052d08ca722eb0bb22e"
WEBVIEW2_STANDALONE_SHA256 = "47bc51387aff95c1275ce38cfbbb5fbab99b43b33214049877bbcdbcc7a970d5"
VERSION = "0.4.5-alpha"
BETA_VERSION = "0.8.1 Beta"
INSTALLER_REVISION = 19
SELECTION_SCHEMA = 2
SELECTION_BITS = {
    "sim3d": 8, "ev3": 16, "nxt": 32, "spike": 64, "e6": 128, "m6": 256,
    "e7": 512, "uno": 1024, "aquarobots": 2048, "nano": 4096, "mega": 8192, "vex": 16384, "roboforma": 32768,
}
SELECTION_ALL = sum(SELECTION_BITS.values())
LEGO = sum(SELECTION_BITS[controller] for controller in ("ev3", "nxt", "spike"))
ZMROBO = sum(SELECTION_BITS[controller] for controller in ("e6", "m6", "e7"))
ARDUINO = sum(SELECTION_BITS[controller] for controller in ("uno", "nano", "mega"))
SIM3D = SELECTION_BITS["sim3d"]
AQUA = SELECTION_BITS["aquarobots"]
VEX = SELECTION_BITS["vex"]
SPATIAL = SIM3D | AQUA
FORMA = SELECTION_BITS["roboforma"]
USES_WEBVIEW2 = LEGO | ZMROBO | SPATIAL | VEX | FORMA

# A payload is selected by any of its first mask and all of its second mask.
# The water workspace brings everything its three simulated robots need.
MODULES = {
    "ev3": (SELECTION_BITS["ev3"], 0),
    "nxt": (SELECTION_BITS["nxt"], 0),
    "spike": (SELECTION_BITS["spike"], 0),
    "vex": (VEX, 0),
    "roboforma": (FORMA, 0),
    "native": (SELECTION_BITS["ev3"] | SELECTION_BITS["nxt"] | ZMROBO | AQUA | VEX, 0),
    "e6_c": (ZMROBO | AQUA, 0),
    "python": (SELECTION_BITS["ev3"] | SELECTION_BITS["spike"] | ZMROBO | AQUA | VEX, 0),
    "zmrobo": (ZMROBO | AQUA, 0),
    "arduino": (ARDUINO | AQUA, 0),
    "node": (SELECTION_BITS["uno"] | SPATIAL, 0),
    "spatial": (SPATIAL, 0),
    "aquarobots": (AQUA, 0),
    "models_vex": (VEX, SIM3D),
    **{f"models_{controller}": (SELECTION_BITS[controller], SIM3D)
       for controller in ("ev3", "nxt", "spike", "e6", "m6", "e7", "uno")},
}
MODEL_DIRECTORIES = {
    "uno": ("arduino-uno",),
    "e6": ("car", "e6-buttons", "klann-e6", "maze-bumper", "maze-central", "maze-sonars", "mecanum", "mecanum-camera",
           "relay-gripper", "robot-e6", "robot-e6-sonar", "robot1", "robot2", "slalom", "travel-e6", "big-travel-e6", "walker"),
    "e7": ("robot-e7",),
}


def module_selected(module, selection):
    if module == "core":
        return True
    any_of, required = MODULES[module]
    return bool(selection & any_of) and (selection & required) == required


def model_module(name):
    _, _, directory, *tail = name.split("/")
    file = tail[-1] if tail else directory
    if directory == "lego-ev3":
        if file == "nxt-standard.glb":
            return "models_nxt"
        if file == "spike-standard.glb":
            return "models_spike"
        if tail and tail[0] == "licenses":
            return "spatial"
        return "models_ev3"
    if directory == "robot-previews":
        if file.startswith("vex-"):
            return "models_vex"
        if file.startswith("aqua-"):
            return "aquarobots"
        for controller in ("ev3", "nxt", "spike", "e7"):
            if file.startswith(controller):
                return f"models_{controller}"
        if file == "arduino-uno.png":
            return "models_uno"
        # All other previews are land ZMROBO models, including the camera variants below.
        directory = file
        if not directory.startswith("camera-"):
            return "models_e6"
    for controller in ("e6", "m6", "e7"):
        if directory.startswith(f"camera-{controller}-"):
            return f"models_{controller}"
    for controller, directories in MODEL_DIRECTORIES.items():
        if directory in directories:
            return f"models_{controller}"
    return "spatial"


def module_for(name):
    if name.startswith("resources/roboforma/"):
        return "roboforma"
    if name.startswith(("runtime/vex/", "resources/vex/", "resources/blocks/vex",
                        "resources/presentations/vex/")) or name == "docs/ROBOMOST_VEX_IQ_RU.md":
        return "vex"
    if name.startswith("resources/simulator3d/vex-iq/"):
        return "models_vex"
    if name.startswith(("toolchains/e6/", "runtime/zmrobo/e6c/", "resources/zmrobo/e6-c/")):
        return "e6_c"
    if name.startswith(("toolchains/ev3/", "runtime/vendor/", "runtime/ev3-python/", "resources/examples/",
                        "resources/brick-examples/", "resources/projects/")):
        return "ev3"
    if name.startswith(("toolchains/", "tools/", "runtime/brick/", "runtime/desktop-prebuilt/")) or (
            name.startswith("runtime/") and name.count("/") == 1 and name.endswith((".cpp", ".h"))):
        return "native"
    for controller in ("nxt", "spike"):
        if name.startswith((f"runtime/{controller}/", f"resources/{controller}/")):
            return controller
    if name.startswith("runtime/zmrobo/python/") or name in {
            "runtime/zmrobo/check_program.py", "runtime/zmrobo/simulator/error_help.py"}:
        return "python"
    if name.startswith(("runtime/zmrobo/", "resources/zmrobo/")):
        return "zmrobo"
    if name.startswith(("arduino-sdk/", "resources/arduino/", "third_party/simavr/", "avr-helper-source/")) or name in {
        "robomost-avr-helper.exe", "robomost-avr-helper", "src/arduino/avr_helper.cpp", "cmake/Simavr.cmake",
    }:
        return "arduino"
    if name.startswith("runtime/zmrobo3d/node/") or name in {
        "runtime/zmrobo3d/arduino-robot-host.cjs",
        "runtime/zmrobo3d/simulator3d/arduino-uno.cjs",
        "runtime/zmrobo3d/simulator3d/media/physics.cjs",
        "resources/simulator3d/field-dirt.js",
        "bin/node",
    }:
        return "node"
    if name.startswith("resources/simulator3d/"):
        return model_module(name)
    if name.startswith("runtime/zmrobo3d/"):
        return "spatial"
    if name == "docs/ROBOMOST_AQUAROBOTS_RU.md":
        return "aquarobots"
    return "core"


def digest(path):
    with path.open("rb") as stream:
        return hashlib.file_digest(stream, "sha256").hexdigest()


def read_json(path):
    return json.loads(path.read_text(encoding="utf-8-sig"))


def component(archive, stage, include):
    names = set()
    with ZipFile(archive) as bundle:
        for item in bundle.infolist():
            if item.is_dir() or not include(item.filename):
                continue
            name = PurePosixPath(item.filename)
            if name.is_absolute() or ".." in name.parts or any(c in item.filename for c in '\\:"$'):
                raise ValueError(f"Unsafe package path: {item.filename}")
            if stat.S_ISLNK(item.external_attr >> 16) or item.filename in names:
                raise ValueError(f"Unexpected package entry: {item.filename}")
            names.add(item.filename)
            destination = stage.joinpath(*name.parts)
            destination.parent.mkdir(parents=True, exist_ok=True)
            with bundle.open(item) as source, destination.open("wb") as output:
                shutil.copyfileobj(source, output)


def verify_records(directory, manifest):
    records = read_json(directory / manifest)["files"]
    for record in records:
        file = directory / record["path"]
        if file.stat().st_size != record["size"] or digest(file) != record["sha256"]:
            raise ValueError(f"Invalid component file: {file}")


def normalize_ev3_headers(stage):
    # The original ARM sysroot has Linux Netfilter headers whose names differ
    # only by case. The Windows directory can hold only one of each pair.
    manifest_file = stage / "toolchains/manifest.json"
    manifest = read_json(manifest_file)
    names = {record["path"] for record in manifest["files"]}
    required = {name for target in ("desktop", "ev3", "tools") for name in manifest[target]["required"]}
    removed = set()
    for name in sorted(names):
        path = PurePosixPath(name)
        lower = path.with_name(path.name.lower()).as_posix()
        if name == lower or lower not in names:
            continue
        if not name.startswith("toolchains/ev3/arm-linux-gnueabi/include/linux/netfilter") or name in required:
            raise ValueError(f"Case collision in required Windows payload: {name}")
        (stage / name).unlink()
        removed.add(name)
    if removed:
        manifest["files"] = [record for record in manifest["files"] if record["path"] not in removed]
        manifest_file.write_text(json.dumps(manifest, ensure_ascii=False, indent=2) + "\n", encoding="utf-8")


def stage_installation(args):
    stage = args.work / "payload"
    stage.mkdir(parents=True)
    if any(stage.iterdir()):
        raise ValueError("Choose a fresh packaging work directory")
    component(args.windows_base, stage, lambda name:
              name.split("/")[0] in {"toolchains", "tools", "licenses", *QT_PLUGINS}
              or ("/" not in name and name.lower().endswith(".dll")))
    verify_records(stage, "toolchains/manifest.json")
    normalize_ev3_headers(stage)
    component(args.arduino_bundle, stage, lambda name:
              name.startswith(("arduino-sdk/", "third_party/simavr/", "avr-helper-source/",
                               "src/arduino/avr_helper.cpp", "cmake/Simavr.cmake")))
    verify_records(stage / "arduino-sdk", "ROBOMOST_BUNDLED_SDK.json")
    if args.web_runtime:
        component(args.web_runtime, stage, lambda name: name.startswith(("web-runtime/", "licenses/")))
        verify_records(stage / "web-runtime", "robomost-runtime-manifest.json")

    policy = read_json(ROOT / "scripts/distribution-files.json")
    excluded = set(policy["excludedFiles"])
    directories = tuple(path + "/" for path in policy["excludedDirectories"])
    for folder in ("resources", "runtime", "docs"):
        for path in (ROOT / folder).rglob("*"):
            name = path.relative_to(ROOT).as_posix()
            if not path.is_file() or path.suffix == ".pyc" or "__pycache__" in path.parts:
                continue
            if name in excluded or name.startswith(directories) or name.startswith(("docs/validation/", "runtime/spike/compiler/linux-x64/")):
                continue
            output = stage / name
            output.parent.mkdir(parents=True, exist_ok=True)
            shutil.copy2(path, output)

    for name in ("RoboMost.exe", "robomost-avr-helper.exe"):
        shutil.copy2(args.build / name, stage / name)
    if args.qt_tls_backend:
        (stage / "tls").mkdir(exist_ok=True)
        shutil.copy2(args.qt_tls_backend, stage / "tls/qschannelbackend.dll")
    if not (stage / "tls/qschannelbackend.dll").is_file():
        raise ValueError("Provide qschannelbackend.dll from the same x64 Qt distribution with --qt-tls-backend for HTTPS feedback")
    loader = ROOT / "resources/blocks/native/WebView2Loader.dll"
    expected = read_json(ROOT / "src/blocks/vendor/webview2/SOURCE.json")["loaderSha256"]
    if digest(loader) != expected:
        raise ValueError("The bundled WebView2 SDK loader does not match its manifest")
    shutil.copy2(loader, stage / loader.name)
    shutil.copy2(ROOT / "THIRD_PARTY_NOTICES.md", stage)
    shutil.copy2(ROOT / "docs/TEST_ALPHA_RU.txt", stage)
    return stage


def prepare_installer(args, stage):
    version = "2.0.2" if args.stable else BETA_VERSION if args.private_beta else VERSION
    sources = {path.relative_to(stage).as_posix(): path for path in stage.rglob("*") if path.is_file()}
    license_file = ROOT / "RoboMost-LICENSE.txt"
    sources[license_file.name] = license_file
    reset = {"distribution-manifest.json", "robomostalpha.install.ini", "robomostbeta.install.ini", "uninstall.exe"}
    if args.stable:
        reset.update({"test_alpha_ru.txt","docs/test_alpha_ru.txt","docs/robomost_0.8.0_beta_changes_ru.md"})
    files = sorted(name for name in sources if name.casefold() not in reset and not name.startswith("$PLUGINSDIR/"))
    if any(any(c in name for c in '\\:"$') for name in files):
        raise ValueError("A payload name cannot be written as a literal Windows installer path")
    if len({name.casefold() for name in files}) != len(files):
        raise ValueError("More than one payload file resolves to the same Windows path")
    base_url = args.component_base_url
    if base_url:
        url = urlsplit(base_url)
        if url.scheme != "https" or not url.hostname or url.username or url.password or url.query or url.fragment:
            raise ValueError("Component base URL must be an HTTPS directory URL")
        base_url = base_url.rstrip("/") + "/"
    payload = args.work / "modules"
    payload.mkdir()
    groups = {"core": []}
    groups.update({module: [] for module in MODULES})
    for name in files:
        source = sources[name]
        module = module_for(name)
        groups[module].append({"path": name, "size": source.stat().st_size,
                               "sha256": digest(source), "module": module})
        if args.stable or module == "core" or not base_url:
            target = payload / module / name
            target.parent.mkdir(parents=True, exist_ok=True)
            try:
                os.link(source, target)
            except OSError:
                shutil.copy2(source, target)

    definitions = args.work / "Components.nsh"
    includes = [f"!define SELECTION_{name.upper()} {bit}" for name, bit in SELECTION_BITS.items()]
    includes += [f"!define SELECTION_{name} {bit}" for name, bit in {
        "ALL": SELECTION_ALL, "SCHEMA": SELECTION_SCHEMA, "LEGO": LEGO, "ZMROBO": ZMROBO,
        "ARDUINO": ARDUINO, "SPATIAL": SPATIAL, "WEBVIEW2": USES_WEBVIEW2,
    }.items()]
    packages = {}
    package_dir = args.output.parent / "components"
    for module, (any_of, required) in MODULES.items():
        records = groups[module]
        if not records:
            raise ValueError(f"Missing the {module} installation component")
        size_kib = (sum(file["size"] for file in records) + 1023) // 1024
        includes.append(f"!define COMPONENT_SIZE_{module} {size_kib}")
        includes.append(f"!define COMPONENT_ANY_{module} {any_of}")
        includes.append(f"!define COMPONENT_REQUIRED_{module} {required}")
        if base_url:
            package_dir.mkdir(parents=True, exist_ok=True)
            archive = package_dir / f"robomost-{version}-{module}.zip"
            with ZipFile(archive, "w", compression=ZIP_DEFLATED, compresslevel=5) as output:
                for file in records:
                    output.write(sources[file["path"]], file["path"])
            packages[module] = {"url": base_url + quote(archive.name), "sha256": digest(archive)}
            print(f"{archive} ({archive.stat().st_size} bytes)", flush=True)
    definitions.write_text("\n".join(includes) + "\n", encoding="utf-8")
    plan = args.work / "ComponentPlan.json"
    plan.write_text(json.dumps({
        "schema": 1 if args.stable else 0, "version": version, "installerRevision": INSTALLER_REVISION, "platform": "windows-x86_64",
        "selectionMask": SELECTION_ALL, "modules": {module: any_of for module, (any_of, _) in MODULES.items()},
        "requires": {module: required for module, (_, required) in MODULES.items() if required}, "packages": packages,
        "files": sorted((record for group in groups.values() for record in group), key=lambda file: file["path"]),
    }, ensure_ascii=False, separators=(",", ":")), encoding="utf-8")

    files.append("distribution-manifest.json")
    directories = sorted({parent.as_posix() for name in files for parent in PurePosixPath(name).parents
                          if parent.name}, key=lambda name: (-name.count("/"), name))
    remove_list = args.work / "UninstallFiles.nsh"
    lines = [f'Delete "$INSTDIR\\{name.replace("/", chr(92))}"' for name in files]
    lines += [f'RMDir "$INSTDIR\\{name.replace("/", chr(92))}"' for name in directories]
    remove_list.write_text("\n".join(lines) + "\n", encoding="utf-8")
    args.output.parent.mkdir(parents=True, exist_ok=True)
    temporary = args.work / "tmp"
    temporary.mkdir(exist_ok=True)
    browser_options = []
    if args.web_standalone:
        if digest(args.web_standalone) != WEBVIEW2_STANDALONE_SHA256:
            raise ValueError("The Microsoft WebView2 standalone installer does not match the selected download")
        browser_options.extend([f"-DWEBVIEW2_SETUP={args.web_standalone}", "-DWEBVIEW2_OFFLINE"])
    elif args.web_bootstrapper:
        if digest(args.web_bootstrapper) != WEBVIEW2_BOOTSTRAPPER_SHA256:
            raise ValueError("The Microsoft WebView2 bootstrapper does not match the selected download")
        browser_options.append(f"-DWEBVIEW2_SETUP={args.web_bootstrapper}")
    elif (stage / "web-runtime/robomost-runtime-manifest.json").is_file():
        verify_records(stage / "web-runtime", "robomost-runtime-manifest.json")
        browser_options.append("-DWEBVIEW2_FIXED")
    subprocess.run([args.makensis, "-V3", "-INPUTCHARSET", "UTF8", *browser_options,
        f"-DINSTALLER_FILE={args.output}", f"-DPAYLOAD_DIR={payload}",
        f"-DAPP_ICON={ROOT / 'resources/icons/robomost.ico'}", f"-DUNINSTALL_FILES={remove_list}",
        f"-DCOMPONENT_DEFINITIONS={definitions}", f"-DCOMPONENT_PLAN={plan}",
        f"-DCOMPONENT_SCRIPT={ROOT / 'scripts/install-components.ps1'}",
        f"-DDESKTOP_RUNTIME_SCRIPT={ROOT / 'scripts/prepare-desktop-runtime.ps1'}",
        *(["-DONLINE_COMPONENTS"] if base_url else []),
        *(["-DSTABLE_RELEASE"] if args.stable else []),
        *(["-DPRIVATE_BETA"] if args.private_beta else []),
        str(ROOT / "scripts/RoboMostAlpha.nsi")],
        check=True, env={**os.environ, "TMPDIR": str(temporary)})
    print(f"{args.output} ({args.output.stat().st_size} bytes)\nSHA-256 {digest(args.output)}", flush=True)


def main():
    cli = argparse.ArgumentParser(description=__doc__)
    for opt in ("work", "output"):
        cli.add_argument(f"--{opt}", type=lambda path: Path(path).resolve(), required=True)
    for opt in ("build", "windows-base", "arduino-bundle"):
        cli.add_argument(f"--{opt}", type=lambda path: Path(path).resolve())
    cli.add_argument("--payload", type=lambda path: Path(path).resolve(),
                     help="Use a complete pre-staged Windows app with Qt, toolchains and the Arduino SDK")
    browser = cli.add_mutually_exclusive_group()
    browser.add_argument("--web-runtime", type=lambda path: Path(path).resolve())
    browser.add_argument("--web-bootstrapper", type=lambda path: Path(path).resolve())
    browser.add_argument("--web-standalone", type=lambda path: Path(path).resolve())
    cli.add_argument("--e6-toolchain", type=lambda path: Path(path).resolve(),
                     help="Staged GNU Arm Embedded Toolchain for Windows")
    cli.add_argument("--qt-tls-backend", type=lambda path: Path(path).resolve())
    cli.add_argument("--component-base-url", help="Build a smaller setup that downloads selected ZIPs from this HTTPS directory")
    cli.add_argument("--private-beta", action="store_true", help="Build the RoboMost beta setup")
    cli.add_argument("--makensis", default="makensis")
    cli.add_argument("--stable", action="store_true", help="Package the key-pinned Windows build")
    cli.add_argument("--stable-build", type=lambda p: Path(p).resolve())
    args = cli.parse_args()
    if args.payload:
        if any((args.build, args.windows_base, args.arduino_bundle, args.qt_tls_backend, args.web_runtime)):
            cli.error("--payload is an alternative to assembling the Windows inputs")
        stage = args.payload
        if not all((stage / name).is_file() for name in (
            "RoboMost.exe", "Qt6Core.dll", "platforms/qwindows.dll", "tls/qschannelbackend.dll",
            "toolchains/manifest.json", "arduino-sdk/ROBOMOST_BUNDLED_SDK.json",
        )):
            cli.error("--payload must contain the complete Windows application")
        verify_records(stage, "toolchains/manifest.json")
        verify_records(stage / "arduino-sdk", "ROBOMOST_BUNDLED_SDK.json")
        args.work.mkdir(parents=True, exist_ok=True)
    else:
        if not all((args.build, args.windows_base, args.arduino_bundle)):
            cli.error("pass --payload, or --build, --windows-base and --arduino-bundle together")
        print("Assembling the Windows payload", flush=True)
        stage = stage_installation(args)
    if args.e6_toolchain:
        if not (args.e6_toolchain / "bin/arm-none-eabi-gcc.exe").is_file():
            cli.error("--e6-toolchain must contain the Windows ARM GCC")
        shutil.copytree(args.e6_toolchain, stage / "toolchains/e6", dirs_exist_ok=True)
    if args.stable:
        build = args.stable_build or args.build
        if args.private_beta or not build or not (build / 'robomost-stable.ready').is_file():
            cli.error('Stable packaging requires a completed robomost_stable build with the owner public key')
        if digest(stage/'RoboMost.exe') != digest(build/'RoboMost.exe'):
            cli.error('The supplied executable does not match the stable build')
        # Keep the 2.0.1 launcher byte-identical across in-place updates.
        # It runs from the install directory until its worker exits.
        for helper in ('RoboMostUpdate.exe','RoboMostMaintenance.exe'):
            src = build / helper
            if helper == 'RoboMostMaintenance.exe':
                expected = '99c952fc7eeb63783cfbe46712e255b79efb3ee72a8c473f05a2d01a0a3e30a8'
                if not src.is_file() or digest(src) != expected:
                    src = ROOT / 'scripts' / 'compat-201' / helper
                if not src.is_file() or digest(src) != expected:
                    cli.error('Original 2.0.1 RoboMostMaintenance.exe required for stable packaging')
            if not (stage/helper).exists() or not (stage/helper).samefile(src):
                shutil.copyfile(src,stage/helper)
        (stage/'licenses').mkdir(exist_ok=True)
        if not (stage/'licenses/libsodium.txt').exists() or not (stage/'licenses/libsodium.txt').samefile(ROOT/'licenses/libsodium.txt'):
            shutil.copyfile(ROOT/'licenses/libsodium.txt',stage/'licenses/libsodium.txt')
    print("Compiling the installer", flush=True)
    prepare_installer(args, stage)


if __name__ == "__main__":
    main()
