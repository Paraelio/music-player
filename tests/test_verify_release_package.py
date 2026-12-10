import importlib.util
import json
import shutil
import subprocess
import sys
import tarfile
import tempfile
import unittest
from pathlib import Path
from unittest import mock

ROOT = Path(__file__).resolve().parents[1]
SCRIPT = ROOT / "scripts/verify_release_package.py"
VERSION = "1.6.4"


def load_verifier():
    spec = importlib.util.spec_from_file_location("verify_release_package", SCRIPT)
    module = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(module)
    return module


VERIFIER = load_verifier()


class ReleasePackageTest(unittest.TestCase):
    def setUp(self):
        temporary = tempfile.TemporaryDirectory()
        self.addCleanup(temporary.cleanup)
        self.root = Path(temporary.name)
        (self.root / "CMakeLists.txt").write_text(
            "project(Paraelio VERSION 1.6.4 LANGUAGES CXX)\n"
        )
        self.archive = self.make_archive()

    def build_info(self):
        return {
            "paraelio": {"sha": "a" * 40, "version": VERSION},
            "paraelio_backend": {"sha": "b" * 40, "version": "1.4.2"},
            "muse_backend": {"sha": "b" * 40, "version": "1.4.2"},
            "release_lock": {"schema_version": 1, "backend": {"commit": "b" * 40}},
            "build_environment": {
                "runner_image": "20261129.29.1",
                "runner_os": "ubuntu24",
                "system_packages": {"libmpv2": "1.0"},
            },
        }

    def make_archive(self, *, info=None, members=None, name=None):
        staging = self.root / "staging/paraelio-linux"
        shutil.rmtree(staging.parent, ignore_errors=True)
        if members is None:
            members = {
                "install.sh": ("#!/bin/sh\n", 0o755),
                "build-info.json": (
                    json.dumps(self.build_info() if info is None else info, separators=(",", ":")),
                    0o644,
                ),
                "bin/paraelio": ("#!/bin/sh\n", 0o755),
                "bin/paraelio-updater": ("#!/bin/sh\n", 0o755),
                "bin/paraelio-runtime/muse-backend": ("#!/bin/sh\n", 0o755),
                "bin/paraelio-runtime/LICENSE": ("backend\n", 0o644),
                "share/licenses/paraelio/LICENSE": ("license\n", 0o644),
                "share/licenses/paraelio/ARTWORK.md": ("credits\n", 0o644),
                "share/paraelio/paraelio.desktop": ("[Desktop Entry]\n", 0o644),
                "share/paraelio/paraelio.png": ("icon\n", 0o644),
            }
        for relative, (contents, mode) in members.items():
            path = staging / relative
            path.parent.mkdir(parents=True, exist_ok=True)
            path.write_text(contents)
            path.chmod(mode)
        archive = self.root / (name or f"paraelio-{VERSION}-linux-x86_64.tar.gz")
        with tarfile.open(archive, "w:gz") as package:
            package.add(staging.parent / "paraelio-linux", arcname="paraelio-linux")
        (Path(f"{archive}.sha256")).write_text(
            f"{VERIFIER.sha256(archive)}  {archive.name}\n"
        )
        return archive

    def run_script(self, archive=None, *arguments):
        extract = self.root / "extract"
        return subprocess.run(
            [
                sys.executable,
                str(SCRIPT),
                "--archive",
                str(archive or self.archive),
                "--repo",
                str(self.root),
                "--extract-dir",
                str(extract),
                "--skip-runtime",
                *arguments,
            ],
            check=False,
            capture_output=True,
            text=True,
            timeout=30,
        )

    def test_accepts_a_valid_package(self):
        result = self.run_script()
        self.assertEqual(result.returncode, 0, result.stderr)
        self.assertIn("Paraelio 1.6.4", result.stdout)

    def test_rejects_an_unexpected_archive_name(self):
        archive = self.make_archive(name="paraelio-1.6.4-linux-arm64.tar.gz")
        result = self.run_script(archive)
        self.assertEqual(result.returncode, 1)
        self.assertIn("unexpected release archive name", result.stderr)

    def test_rejects_a_checksum_mismatch(self):
        Path(f"{self.archive}.sha256").write_text(f"{'0' * 64}  {self.archive.name}\n")
        result = self.run_script()
        self.assertEqual(result.returncode, 1)
        self.assertIn("archive SHA-256 is", result.stderr)

    def test_rejects_inconsistent_legacy_backend_metadata(self):
        info = self.build_info()
        info["muse_backend"]["version"] = "1.4.1"
        result = self.run_script(self.make_archive(info=info))
        self.assertEqual(result.returncode, 1)
        self.assertIn("incompatible legacy backend metadata", result.stderr)

    def test_rejects_a_missing_member(self):
        members = {
            "install.sh": ("#!/bin/sh\n", 0o755),
            "build-info.json": (json.dumps(self.build_info()), 0o644),
            "bin/paraelio": ("#!/bin/sh\n", 0o755),
        }
        archive = self.make_archive(members=members)
        result = self.run_script(archive)
        self.assertEqual(result.returncode, 1)
        self.assertIn("archive is missing", result.stderr)

    def test_rejects_a_version_mismatch(self):
        archive = self.make_archive(
            info={**self.build_info(), "paraelio": {"sha": "a" * 40, "version": "1.6.3"}}
        )
        result = self.run_script(archive)
        self.assertEqual(result.returncode, 1)
        self.assertIn("expected 1.6.4", result.stderr)

    def test_rejects_an_oversized_build_info(self):
        archive = self.make_archive(info={"padding": "x" * 4096})
        result = self.run_script(archive)
        self.assertEqual(result.returncode, 1)
        self.assertIn("exceeds 4096 bytes", result.stderr)

    def test_rejects_a_backend_sha_mismatch(self):
        info = self.build_info()
        info["release_lock"]["backend"]["commit"] = "c" * 40
        archive = self.make_archive(info=info)
        result = self.run_script(archive)
        self.assertEqual(result.returncode, 1)
        self.assertIn("does not match release_lock.backend.commit", result.stderr)

    def test_rejects_a_member_outside_the_package(self):
        archive = self.root / f"paraelio-{VERSION}-linux-x86_64.tar.gz"
        outside = self.root / "outside"
        outside.write_text("outside\n")
        with tarfile.open(archive, "w:gz") as package:
            package.add(self.root / "staging/paraelio-linux", arcname="paraelio-linux")
            package.add(outside, arcname="../outside")
        Path(f"{archive}.sha256").write_text(f"{VERIFIER.sha256(archive)}  {archive.name}\n")
        result = self.run_script(archive)
        self.assertEqual(result.returncode, 1)
        self.assertIn("escapes the package", result.stderr)

    def test_rejects_a_runtime_path_from_the_build_workspace(self):
        with mock.patch.dict(
            "os.environ",
            {"LD_LIBRARY_PATH": str(self.root / "build/lib")},
            clear=False,
        ):
            with self.assertRaises(VERIFIER.VerificationError) as context:
                VERIFIER.validate_runtime_environment(self.root)
        self.assertIn("inherits the build workspace", str(context.exception))

    def test_parses_runtime_search_paths_independently_of_the_locale(self):
        output = (
            " 0x000000000000001d (RUNPATH)            "
            "Bibliotheks-Runpath: [$ORIGIN:$ORIGIN/../lib]\n"
        )
        self.assertEqual(
            VERIFIER.runtime_search_paths(output),
            ["$ORIGIN:$ORIGIN/../lib"],
        )


if __name__ == "__main__":
    unittest.main()
