import importlib.util
import json
import subprocess
import sys
import tempfile
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
SCRIPT = ROOT / "scripts/validate_release_inputs.py"
HASH = "0" * 64


def load_validator():
    spec = importlib.util.spec_from_file_location("validate_release_inputs", SCRIPT)
    module = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(module)
    return module


VALIDATOR = load_validator()


class ReleaseInputsTest(unittest.TestCase):
    def setUp(self):
        temporary = tempfile.TemporaryDirectory()
        self.addCleanup(temporary.cleanup)
        self.root = Path(temporary.name)
        (self.root / "release").mkdir()
        (self.root / "CMakeLists.txt").write_text(
            "project(Paraelio VERSION 1.6.4 LANGUAGES CXX)\n"
        )
        (self.root / "CHANGELOG.md").write_text(
            "# Changelog\n\n## [1.6.4]\n\n### Added\n\n- Example change.\n"
        )
        (self.root / "release/toolchain-requirements.txt").write_text(
            f"aqtinstall==3.3.0 \\\n    --hash=sha256:{HASH}\n"
        )
        (self.root / "release/backend-requirements.txt").write_text(
            f"pytest==8.4.2 \\\n    --hash=sha256:{HASH}\n"
        )
        self.write_manifest()

    def manifest(self):
        return {
            "schema_version": 1,
            "repository": "Paraelio/music-player",
            "target": "linux-x86_64",
            "backend": {
                "repository": "Paraelio/paraelio-backend",
                "commit": "2c53e9cace74d18cd4583fe5d7d857bf1315e9ab",
            },
            "toolchain": {
                "python": "3.12.16",
                "qt": "6.8.3",
                "aqtinstall": "3.3.0",
                "cmake": "3.31.6",
                "ninja": "1.13.2",
                "gcc": "13.3.0",
                "tar": "1.35",
                "jq": "1.7.1",
            },
            "runner": {
                "label": "ubuntu-24.04",
                "image": "20261129.29.1",
                "os": "Ubuntu 24.04.5 LTS",
            },
            "python_locks": {
                "toolchain": "release/toolchain-requirements.txt",
                "backend": "release/backend-requirements.txt",
            },
            "verification": {"legacy_version": "1.5.3"},
            "system_packages": ["libmpv2", "xvfb"],
        }

    def write_manifest(self, data=None):
        (self.root / "release.lock.json").write_text(
            json.dumps(self.manifest() if data is None else data, indent=2) + "\n"
        )

    def run_script(self, *arguments):
        return subprocess.run(
            [sys.executable, str(SCRIPT), "--repo", str(self.root), *arguments],
            check=False,
            capture_output=True,
            text=True,
            timeout=10,
        )

    def test_accepts_pinned_inputs_with_matching_tag(self):
        result = self.run_script("--tag", "v1.6.4")
        self.assertEqual(result.returncode, 0, result.stderr)
        self.assertIn("Paraelio 1.6.4", result.stdout)

    def test_accepts_pinned_inputs_without_tag(self):
        result = self.run_script()
        self.assertEqual(result.returncode, 0, result.stderr)

    def test_rejects_a_mutable_backend_reference(self):
        manifest = self.manifest()
        manifest["backend"]["commit"] = "refs/heads/main"
        self.write_manifest(manifest)
        result = self.run_script()
        self.assertEqual(result.returncode, 1)
        self.assertIn("immutable 40-character commit SHA", result.stderr)

    def test_rejects_a_tag_that_does_not_match_the_application_version(self):
        result = self.run_script("--tag", "v1.6.5")
        self.assertEqual(result.returncode, 1)
        self.assertIn("does not match Paraelio version 1.6.4", result.stderr)

    def test_rejects_an_invalid_verification_version(self):
        manifest = self.manifest()
        manifest["verification"]["legacy_version"] = "1.5"
        self.write_manifest(manifest)
        result = self.run_script()
        self.assertEqual(result.returncode, 1)
        self.assertIn("verification.legacy_version must be a MAJOR.MINOR.PATCH version", result.stderr)

    def test_rejects_a_missing_changelog_section(self):
        (self.root / "CHANGELOG.md").write_text(
            "# Changelog\n\n## [1.6.3]\n\n- Older change.\n"
        )
        result = self.run_script()
        self.assertEqual(result.returncode, 1)
        self.assertIn("has no ## [1.6.4] section", result.stderr)

    def test_rejects_an_empty_changelog_section(self):
        (self.root / "CHANGELOG.md").write_text(
            "# Changelog\n\n## [1.6.4]\n\n## [1.6.3]\n\n- Older change.\n"
        )
        result = self.run_script()
        self.assertEqual(result.returncode, 1)
        self.assertIn("has an empty ## [1.6.4] section", result.stderr)

    def test_rejects_an_unhashed_requirement(self):
        (self.root / "release/backend-requirements.txt").write_text("pytest==8.4.2\n")
        result = self.run_script()
        self.assertEqual(result.returncode, 1)
        self.assertIn("unhashed requirement", result.stderr)

    def test_rejects_an_unpinned_requirement(self):
        (self.root / "release/backend-requirements.txt").write_text(
            f"pytest>=8 \\\n    --hash=sha256:{HASH}\n"
        )
        result = self.run_script()
        self.assertEqual(result.returncode, 1)
        self.assertIn("unpinned requirement", result.stderr)

    def test_rejects_unknown_manifest_fields(self):
        manifest = self.manifest()
        manifest["backend_ref"] = "main"
        self.write_manifest(manifest)
        result = self.run_script()
        self.assertEqual(result.returncode, 1)
        self.assertIn("unknown keys: backend_ref", result.stderr)

    def test_rejects_a_lock_path_outside_the_repository(self):
        manifest = self.manifest()
        manifest["python_locks"]["backend"] = "../outside.txt"
        self.write_manifest(manifest)
        result = self.run_script()
        self.assertEqual(result.returncode, 1)
        self.assertIn("escapes the repository", result.stderr)

    def test_runtime_requires_the_pinned_python_version(self):
        manifest = self.manifest()
        manifest["toolchain"]["python"] = "3.12.0"
        with self.assertRaises(VALIDATOR.ValidationError):
            VALIDATOR.validate_runtime(manifest)


if __name__ == "__main__":
    unittest.main()
