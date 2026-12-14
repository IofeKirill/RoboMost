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
