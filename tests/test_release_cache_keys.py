import json
import re
import subprocess
import sys
import tempfile
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
SCRIPT = ROOT / "scripts/release_cache_keys.py"
HASH_RE = re.compile(r"^[0-9a-f]{32}$")
MANIFEST = {
    "toolchain": {"python": "3.12.16", "qt": "6.8.3", "aqtinstall": "3.3.0"},
    "runner": {"label": "ubuntu-24.04", "image": "20261129.29.1"},
    "system_packages": ["libmpv2", "xvfb"],
}


class ReleaseCacheKeysTest(unittest.TestCase):
    def setUp(self):
        temporary = tempfile.TemporaryDirectory()
        self.addCleanup(temporary.cleanup)
        self.root = Path(temporary.name)
        (self.root / "release").mkdir()
        self.manifest_path = self.root / "release.lock.json"
        self.toolchain_lock = self.root / "release/toolchain-requirements.txt"
        self.backend_lock = self.root / "release/backend-requirements.txt"
        self.write_manifest(MANIFEST)
        self.toolchain_lock.write_text("aqtinstall==3.3.0\n")
        self.backend_lock.write_text("pytest==9.2.0\n")

    def write_manifest(self, manifest):
        self.manifest_path.write_text(json.dumps(manifest))

    def run_script(self, *arguments):
        return subprocess.run(
            [
                sys.executable,
                str(SCRIPT),
                "--repo",
                str(self.root),
                "--platform",
                "Linux",
                "--architecture",
                "X64",
                *arguments,
            ],
            check=False,
            capture_output=True,
            text=True,
            timeout=30,
        )

    def keys(self):
        result = self.run_script()
        self.assertEqual(result.returncode, 0, result.stderr)
        keys = {}
        for line in result.stdout.splitlines():
            name, _, value = line.partition("=")
            keys[name] = value
        return keys

    def test_emits_versioned_keys(self):
        keys = self.keys()
        self.assertEqual(set(keys), {"qt", "pip", "ccache", "apt"})
        self.assertTrue(keys["qt"].startswith("qt-Linux-X64-20261129.29.1-v1-6.8.3-3.3.0-linux-desktop-gcc_64-base-"))
        self.assertTrue(keys["pip"].startswith("pip-Linux-X64-20261129.29.1-v1-py3.12.16-"))
        self.assertEqual(keys["ccache"], "ccache-Linux-X64-20261129.29.1-v1-qt6.8.3")
        self.assertTrue(keys["apt"].startswith("apt-Linux-X64-20261129.29.1-v1-"))
        for name in ("qt", "pip", "apt"):
            self.assertRegex(keys[name].rsplit("-", 1)[-1], HASH_RE)
        self.assertEqual(len(set(keys.values())), 4)

    def test_toolchain_change_only_invalidates_qt_and_pip(self):
        before = self.keys()
        self.toolchain_lock.write_text("aqtinstall==3.3.1\n")
        after = self.keys()
        self.assertNotEqual(before["qt"], after["qt"])
        self.assertNotEqual(before["pip"], after["pip"])
        self.assertEqual(before["ccache"], after["ccache"])

    def test_backend_lock_change_only_invalidates_pip(self):
        before = self.keys()
        self.backend_lock.write_text("pytest==9.2.1\n")
        after = self.keys()
        self.assertNotEqual(before["pip"], after["pip"])
        self.assertEqual(before["qt"], after["qt"])
        self.assertEqual(before["ccache"], after["ccache"])

    def test_qt_version_change_invalidates_qt_and_ccache(self):
        before = self.keys()
        manifest = json.loads(json.dumps(MANIFEST))
        manifest["toolchain"]["qt"] = "6.8.4"
        self.write_manifest(manifest)
        after = self.keys()
        self.assertNotEqual(before["qt"], after["qt"])
        self.assertNotEqual(before["ccache"], after["ccache"])
        self.assertEqual(before["pip"], after["pip"])

    def test_manifest_change_beyond_the_toolchain_keeps_the_compiler_cache(self):
        before = self.keys()
        manifest = json.loads(json.dumps(MANIFEST))
        manifest["backend"] = {"commit": "0" * 40}
        self.write_manifest(manifest)
        after = self.keys()
        self.assertEqual(before, after)

    def test_system_package_change_invalidates_only_the_apt_cache(self):
        before = self.keys()
        manifest = json.loads(json.dumps(MANIFEST))
        manifest["system_packages"] = ["libmpv2", "xvfb", "ccache"]
        self.write_manifest(manifest)
        after = self.keys()
        self.assertNotEqual(before["apt"], after["apt"])
        self.assertEqual(before["qt"], after["qt"])
        self.assertEqual(before["pip"], after["pip"])
        self.assertEqual(before["ccache"], after["ccache"])

    def test_system_package_order_does_not_change_the_apt_cache(self):
        before = self.keys()
        manifest = json.loads(json.dumps(MANIFEST))
        manifest["system_packages"].reverse()
        self.write_manifest(manifest)
        self.assertEqual(before, self.keys())

    def test_rejects_a_manifest_without_system_packages(self):
        self.write_manifest(
            {
                "toolchain": MANIFEST["toolchain"],
                "runner": MANIFEST["runner"],
                "system_packages": [],
            }
        )
        result = self.run_script()
        self.assertEqual(result.returncode, 1)
        self.assertIn("system_packages", result.stderr)

    def test_rejects_an_unsafe_platform(self):
        result = self.run_script("--platform", "Linux; rm -rf /")
        self.assertEqual(result.returncode, 2)
        self.assertIn("invalid", result.stderr)

    def test_rejects_a_missing_manifest(self):
        self.manifest_path.unlink()
        result = self.run_script()
        self.assertEqual(result.returncode, 1)
        self.assertIn("reading", result.stderr)

    def test_rejects_a_manifest_without_a_toolchain(self):
        self.write_manifest({"runner": {"label": "ubuntu-24.04", "image": "20261129.29.1"}})
        result = self.run_script()
        self.assertEqual(result.returncode, 1)
        self.assertIn("no toolchain object", result.stderr)

    def test_rejects_a_manifest_without_a_runner_image(self):
        self.write_manifest(
            {
                "toolchain": MANIFEST["toolchain"],
                "runner": {"label": "ubuntu-24.04"},
            }
        )
        result = self.run_script()
        self.assertEqual(result.returncode, 1)
        self.assertIn("runner.image", result.stderr)


if __name__ == "__main__":
    unittest.main()
