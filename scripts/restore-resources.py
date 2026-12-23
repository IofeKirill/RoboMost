"""Install the project's versioned art, slides and test fixtures in a fresh checkout."""
import hashlib
import json
from pathlib import Path
from zipfile import ZipFile

root = Path(__file__).resolve().parents[1]
manifest = json.loads((root / "assets/manifest.json").read_bytes())
for name, entry in manifest.items():
    source = root / "assets" / name
    if hashlib.sha256(source.read_bytes()).hexdigest() != entry["sha256"]:
        raise ValueError(f"Incorrect resource archive: {name}")
    with ZipFile(source) as files:
        if sorted(files.namelist()) != sorted(entry["files"]):
            raise ValueError(f"Unexpected files: {name}")
        for relative in entry["files"]:
            target = root / relative
            if (not relative.startswith(("resources/", "tests/fixtures/"))
                    or not target.resolve().is_relative_to(root)
                    or target.suffix not in (".fbx", ".jpg", ".png", ".sb3", ".robomost")):
                raise ValueError(f"Invalid asset path: {relative}")
            data = files.read(relative)
            if not target.is_file() or target.read_bytes() != data:
                target.parent.mkdir(parents=True, exist_ok=True)
                target.write_bytes(data)
print("Installed", sum(len(e["files"]) for e in manifest.values()), "resource files")
directory = root / "resources/i18n"
tables = {lang: json.loads((directory / f"{lang}.json").read_bytes())["messages"]
          for lang in ("be", "en", "kk", "zh-Hans")}
(directory / "web-catalog.js").write_text(
    "window.RoboMostTranslations = " + json.dumps(tables, sort_keys=True) + ";\n", encoding="utf-8")

# Restore the optional RoboForma CAD and mesh libraries from the versioned parts.
import io
import re
chunks = [(root / "assets/roboforma" / f"pack.{i:03d}").read_bytes() for i in range(32)]
payload = b"".join(chunks)
if hashlib.sha256(payload).hexdigest() != "1e5f84fa392682f516c052f9afd73f1339385fffa40369139626acf6f633b2ce":
    raise ValueError("Invalid RoboForma library")
with ZipFile(io.BytesIO(payload)) as library:
    if len(set(library.namelist())) != 522:
        raise ValueError("Incomplete RoboForma library")
    for item in library.namelist():
        if not re.fullmatch(r"resources/roboforma/(cad|lib/geo)/[0-9]+\.js", item):
            raise ValueError(item)
        target = root / item
        target.parent.mkdir(parents=True, exist_ok=True)
        target.write_bytes(library.read(item))
print("Restored 522 RoboForma part libraries")

added = root / "assets/education-200.zip"
if hashlib.sha256(added.read_bytes()).hexdigest() != "377cf5d176c6202bc35ad43ba65ad4dca7a0cb820ff073d4161c87706af46fcd":
    raise ValueError("Invalid RoboForma education package")
with ZipFile(added) as package:
    for name in package.namelist():
        if not re.fullmatch(r"resources/(images/zm_robot_e7\.png|roboforma/lib/geo/04[0-9]\.js)", name):
            raise ValueError(name)
        (root / name).write_bytes(package.read(name))
print("Restored RoboForma education kits and E7 artwork")


stock=b"".join((root/"assets/stock201"/f"pack.{n:03d}").read_bytes() for n in range(34))
if hashlib.sha256(stock).hexdigest()!="5b1229d2176468838b09836536f396a8e0c96ff50925fc2d6d8645585c8002d6":
    raise ValueError("Invalid RoboForma stock models")
with ZipFile(io.BytesIO(stock)) as lib:
    for name in lib.namelist():
        if not re.fullmatch(r"resources/roboforma/lib/stock(?:/[A-Za-z0-9-]+)?\.js",name):
            raise ValueError(name)
        for target in [root/name,root/"browser/Web"/name[10:]]:
            target.parent.mkdir(exist_ok=True,parents=True)
            target.write_bytes(lib.read(name))

# Restore shared desktop files first. The client-specific modules live in browser/Web.
import shutil
web = root / "browser/Web"
for name in json.loads((root / "browser/shared-resources.json").read_bytes()):
    source = root / "resources" / name
    target = web / name
    if not source.resolve().is_relative_to(root / "resources") or not target.resolve().is_relative_to(web):
        raise ValueError(name)
    target.parent.mkdir(parents=True, exist_ok=True)
    shutil.copyfile(source, target)
import os
import sys
import base64
import tarfile
import struct
import zlib
import urllib.request
from zipfile import ZIP_DEFLATED

if "--web" in sys.argv:
    (web / "python").mkdir(parents=True, exist_ok=True)
    (web / "art").mkdir(exist_ok=True)
    for n in ["zm_robot_e6.png","zm_robot_e6_standard.png","zm_robot_e7.png","zm_robot_m6.png"]:
        shutil.copyfile(root / "resources/images" / n, web / "art" / n)
    tgz = os.environ.get("ROBOMOST_PYODIDE_TGZ")
    if tgz:
        data = Path(tgz).read_bytes()
    else:
        with urllib.request.urlopen("https://registry.npmjs.org/pyodide/-/pyodide-0.27.7.tgz",timeout=120) as r:
            data = r.read(32*1024*1024)
    if base64.b64encode(hashlib.sha512(data).digest()).decode() != "RUSVJlhQdfWfgO9hVHCiXoG+nVZQRS5D9FzgpLJ/VcgGBLSAKoPL8kTiOikxbHQm1kRISeWUBdulEgO26qpSRA==":
        raise ValueError("Invalid Pyodide 0.27.7 distribution")
    with tarfile.open(fileobj=io.BytesIO(data),mode="r:gz") as tg:
        for name in ("pyodide.js","pyodide.asm.js","pyodide.asm.wasm","pyodide-lock.json","python_stdlib.zip","package.json"):
            (web / "python" / name).write_bytes(tg.extractfile("package/"+name).read())
    sources = root / "runtime/zmrobo3d/simulator"
    with ZipFile(web / "python/runtime.zip","w",ZIP_DEFLATED) as z:
        for name in json.loads((root / "browser/runtime-sources.json").read_text()):
            source = sources / name
            if name == "ZMROBO-LICENSE.md":
                source = sources.parent / name
            if name == "vex.py":
                source = root / "runtime/vex/vex.py"
            if name in ("scan_frames.py","control_scan.py"):
                source = root / "runtime/zmrobo/simulator" / name
            if not source.resolve().is_relative_to(root / "runtime"):
                raise ValueError(name)
            z.write(source,name)
    for p in (root / "browser/Examples").glob("*.robomost.json"):
        raw = p.read_bytes()
        header = b"ROBOMST\n" + struct.pack(">IQ",1,len(raw)) + hashlib.sha256(raw).digest()
        p.with_suffix("").write_bytes(header + struct.pack(">I",len(raw)) + zlib.compress(raw))
    print("Restored RoboMost Web")
