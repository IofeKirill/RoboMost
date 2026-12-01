"""Focused safety and idempotency checks for the source-overlay updater."""
import hashlib
import importlib.util
import json
from pathlib import Path
import tempfile
import unittest

SPEC = importlib.util.spec_from_file_location("source_update", Path(__file__).resolve().parents[1] / "scripts/apply-source-update.py")
UPDATE = importlib.util.module_from_spec(SPEC)
SPEC.loader.exec_module(UPDATE)
digest = lambda data: hashlib.sha256(data).hexdigest()


class SourceUpdateTests(unittest.TestCase):
    def setUp(self):
        self.temporary = tempfile.TemporaryDirectory()
        self.addCleanup(self.temporary.cleanup)
        self.root = Path(self.temporary.name)
        self.package, self.destination = self.root / "overlay", self.root / "sources"
        self.package.mkdir(); self.destination.mkdir()
        self.write(self.destination / "CMakeLists.txt", b"project(EV3Studio VERSION 0.8.0 LANGUAGES CXX)\n")
        self.write(self.destination / "SOURCE_MANIFEST.json", b'{"version":"0.8.0"}\n')
        self.manifest = dict(format="robomost-source-update", schemaVersion=1, baseVersion="0.8.0", version="0.9.0", files=[], removals=[], changed=[], removed=[])

    @staticmethod
    def write(path, data):
        path.parent.mkdir(parents=True, exist_ok=True)
        path.write_bytes(data)

    def change(self, path, old, new):
        if old is not None:
            self.write(self.destination / path, old)
        self.write(self.package / "RoboMost" / path, new)
        self.manifest["files"].append(dict(path=path, size=len(new), sha256=digest(new), previousSha256=digest(old) if old is not None else None))
        self.manifest["changed"].append(path)

    def remove(self, path, old):
        self.write(self.destination / path, old)
        self.manifest["removals"].append(dict(path=path, size=len(old), sha256=digest(old)))
        self.manifest["removed"].append(path)

    def apply(self, check=False):
        (self.package / "RoboMost").mkdir(exist_ok=True)
        (self.package / "UPDATE_FILES.json").write_text(json.dumps(self.manifest))
        return UPDATE.apply_update(self.package, self.destination, check)

    def test_updates_removals_and_repeat(self):
        self.change("src/known.cpp", b"old", b"new")
        self.change("src/new.cpp", None, b"new file")
        self.remove("resources/blocks/zmrobo-platforms.js", b"known old H file")
        self.write(self.destination / "my-project.cpp", b"user")
        report = self.apply()
        self.assertEqual(len(report["updated"]), 2)
        self.assertEqual(report["removed"], ["resources/blocks/zmrobo-platforms.js"])
        self.assertEqual((self.destination / "src/known.cpp").read_bytes(), b"new")
        self.assertTrue((self.destination / "resources/blocks").is_dir())
        self.assertEqual((self.destination / "my-project.cpp").read_bytes(), b"user")
        self.assertEqual(len(self.apply()["unchanged"]), 3)

    def test_modified_and_unrecognized_files_survive(self):
        self.change("src/edited.cpp", b"old", b"new")
        self.change("docs/new.md", None, b"shipped")
        self.remove("resources/zmrobo/examples/h_01_motors.py", b"old")
        self.write(self.destination / "src/edited.cpp", b"my changes")
        self.write(self.destination / "docs/new.md", b"my unrelated guide")
        self.write(self.destination / "resources/zmrobo/examples/h_01_motors.py", b"my H example")
        report = self.apply()
        self.assertEqual(len(report["preserved"]), 3)
        self.assertEqual((self.destination / "src/edited.cpp").read_bytes(), b"my changes")
        self.assertEqual((self.destination / "docs/new.md").read_bytes(), b"my unrelated guide")
        self.assertEqual((self.destination / "resources/zmrobo/examples/h_01_motors.py").read_bytes(), b"my H example")

    def test_dry_run_changes_nothing(self):
        self.change("src/known.cpp", b"old", b"new")
        self.remove("resources/old.py", b"old")
        report = self.apply(True)
        self.assertTrue(report["checkOnly"])
        self.assertEqual(report["updated"], ["src/known.cpp"])
        self.assertEqual((self.destination / "src/known.cpp").read_bytes(), b"old")
        self.assertTrue((self.destination / "resources/old.py").exists())

    def test_all_payload_hashes_validate_before_mutation(self):
        self.change("src/first.cpp", b"old", b"new")
        self.change("src/second.cpp", b"old", b"new")
        self.write(self.package / "RoboMost/src/second.cpp", b"corrupt")
        with self.assertRaisesRegex(ValueError, "checksum"):
            self.apply()
        self.assertEqual((self.destination / "src/first.cpp").read_bytes(), b"old")

    def test_unsafe_and_non_source_paths_refused(self):
        for path in ("../outside.cpp", "/tmp/outside.cpp", "src/../outside.cpp", "src//file.cpp", "src/./file.cpp", "src\\file.cpp", "C:/file.cpp", "toolchains/file.cpp", "my-project.cpp"):
            with self.subTest(path=path), self.assertRaises(ValueError):
                UPDATE.safe_relative(path)

    @unittest.skipUnless(hasattr(Path, "symlink_to"), "symlink unavailable")
    def test_file_and_parent_links_preserve_outside_files(self):
        self.change("src/linked.cpp", None, b"new")
        self.change("docs/linked.md", None, b"new")
        outside = self.root / "outside"; outside.mkdir()
        self.write(outside / "linked.cpp", b"outside cpp")
        self.write(outside / "linked.md", b"outside md")
        (self.destination / "src").mkdir()
        (self.destination / "src/linked.cpp").symlink_to(outside / "linked.cpp")
        (self.destination / "docs").symlink_to(outside, target_is_directory=True)
        report = self.apply()
        self.assertEqual(len(report["preserved"]), 2)
        self.assertEqual((outside / "linked.cpp").read_bytes(), b"outside cpp")
        self.assertEqual((outside / "linked.md").read_bytes(), b"outside md")

    def test_duplicate_records_refused(self):
        self.change("src/file.cpp", b"old", b"new")
        self.manifest["files"].append(self.manifest["files"][0])
        with self.assertRaisesRegex(ValueError, "Duplicate"):
            self.apply()
        self.assertEqual((self.destination / "src/file.cpp").read_bytes(), b"old")

    def test_wrong_baseline_refused(self):
        self.change("src/file.cpp", b"old", b"new")
        self.write(self.destination / "SOURCE_MANIFEST.json", b'{"version":"0.7.0"}')
        with self.assertRaisesRegex(ValueError, "requires"):
            self.apply()

    def test_version_labels_can_restart_without_changing_baseline_guards(self):
        self.manifest["baseVersion"], self.manifest["version"] = "0.9.0", "0.2.1"
        old_manifest, new_manifest = b'{"version":"0.9.0"}\n', b'{"version":"0.2.1"}\n'
        self.change("SOURCE_MANIFEST.json", old_manifest, new_manifest)
        self.change("src/known.cpp", b"old", b"new")
        self.remove("resources/examples/01_First_Movement.cpp", b"old ready program")
        report = self.apply()
        self.assertFalse(report["preserved"] or report["failed"])
        self.assertEqual(json.loads((self.destination / "SOURCE_MANIFEST.json").read_text())["version"], "0.2.1")
        self.assertFalse((self.destination / "resources/examples/01_First_Movement.cpp").exists())
        self.assertEqual(len(self.apply()["unchanged"]), 3)

    def test_source_manifest_updated_last_and_preserved_on_conflict(self):
        self.change("SOURCE_MANIFEST.json", b'{"version":"0.8.0"}\n', b'{"version":"0.9.0"}\n')
        self.remove("resources/old.py", b"old")
        self.write(self.destination / "resources/old.py", b"user changes")
        report = self.apply()
        self.assertEqual(len(report["preserved"]), 2)
        self.assertEqual(json.loads((self.destination / "SOURCE_MANIFEST.json").read_text())["version"], "0.8.0")


if __name__ == "__main__":
    unittest.main()
