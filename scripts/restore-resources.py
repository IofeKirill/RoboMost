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
