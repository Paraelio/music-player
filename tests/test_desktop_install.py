import os
import shutil
import subprocess
import tempfile
import time
import unittest
from pathlib import Path


SOURCE = Path(__file__).resolve().parents[1]


@unittest.skipIf(os.getuid() == 0, "requires a regular user")
class DesktopInstallTest(unittest.TestCase):
    def setUp(self):
        temporary_dir = tempfile.TemporaryDirectory()
        self.addCleanup(temporary_dir.cleanup)
        root = Path(temporary_dir.name)
        home = root / "test home"
        self.env = {**os.environ, "HOME": str(home)}
        self.env.pop("XDG_DATA_HOME", None)
        for variable, directory in (
            ("XDG_CONFIG_HOME", "config"),
            ("XDG_STATE_HOME", "state"),
            ("XDG_CACHE_HOME", "cache"),
            ("XDG_RUNTIME_DIR", "runtime"),
        ):
            location = root / directory
            location.mkdir(mode=0o700)
            self.env[variable] = str(location)
        self.env["PARAELIO_TEST_LAUNCHED"] = str(root / "launched")
        self.data_dir = home / ".local/share"
        self.archive = root / "extracted package"
        runtime = self.archive / "bin/paraelio-runtime"
        runtime.mkdir(parents=True)
        self.installer = self.archive / "install.sh"
        shutil.copy2(SOURCE / "scripts/install-desktop.sh", self.installer)
        assets = self.archive / "share/paraelio"
        assets.mkdir(parents=True)
        for name in ("paraelio.desktop", "paraelio.png"):
            shutil.copy2(SOURCE / "assets" / name, assets / name)
        self.license_dir = self.archive / "share/licenses/paraelio"
        self.license_dir.mkdir(parents=True)
        for name in ("LICENSE", "ARTWORK.md"):
            shutil.copy2(SOURCE / name, self.license_dir / name)
        launcher = self.archive / "bin/paraelio"
        launcher.write_text('#!/bin/sh\nprintf "%s\\n" "$0" > "$PARAELIO_TEST_LAUNCHED"\n')
        launcher.chmod(0o755)
        backend = runtime / "muse-backend"
        backend.write_text("#!/bin/sh\nexit 0\n")
        backend.chmod(0o755)
        (runtime / "LICENSE").write_text("Test backend license\n")

    def run_installer(self, path, *arguments, check=True):
        return subprocess.run(
            [path, *arguments], env=self.env, capture_output=True, text=True, check=check
        )

    def test_install_and_uninstall_preserve_profile_data(self):
        self.env["XDG_DATA_HOME"] = "relative-path"
        profile_data = [
            Path(self.env["XDG_CONFIG_HOME"]) / "muse-backend/config.toml",
            Path(self.env["XDG_STATE_HOME"]) / "muse-backend/session.json",
            Path(self.env["XDG_CACHE_HOME"]) / "muse-backend/audio",
            self.data_dir / "muse-backend/history",
        ]
        for path in profile_data:
            path.parent.mkdir(parents=True)
            path.write_text("keep\n")

        self.run_installer(self.installer)
        installed = self.data_dir / "paraelio-installation"
        for binary in ("paraelio", "paraelio-runtime/paraelio-backend"):
            self.assertTrue(os.access(installed / "bin" / binary, os.X_OK))
        self.assertFalse((installed / "bin/paraelio-runtime/muse-backend").exists())
        license_path = installed / "bin/paraelio-runtime/LICENSE"
        self.assertEqual(license_path.read_text(), "Test backend license\n")
        for name in ("LICENSE", "ARTWORK.md"):
            self.assertEqual((installed / name).read_bytes(), (self.license_dir / name).read_bytes())
        desktop_entry = self.data_dir / "applications/paraelio.desktop"
        icon = self.data_dir / "icons/hicolor/scalable/apps/paraelio.png"
        self.assertEqual(desktop_entry.resolve(), installed / "paraelio.desktop")
        self.assertEqual(icon.resolve(), installed / "paraelio.png")
        self.assertEqual(icon.read_bytes(), (SOURCE / "assets/paraelio.png").read_bytes())
        entry = desktop_entry.read_text()
        self.assertIn("Name=Paraelio Music\n", entry)
        self.assertIn("Icon=paraelio\n", entry)
        self.assertIn("StartupWMClass=Paraelio\n", entry)
        self.assertIn("paraelio-installation/bin/paraelio", entry)

        self.archive.rename(self.archive.with_name("moved package"))
        self.run_installer(installed / "install.sh", "--uninstall")
        self.assertFalse(installed.exists())
        self.assertFalse(desktop_entry.is_symlink())
        self.assertFalse(icon.is_symlink())
        for path in profile_data:
            self.assertEqual(path.read_text(), "keep\n")

    @unittest.skipUnless(shutil.which("gio"), "requires GIO to launch a desktop entry")
    def test_launch_from_custom_data_home(self):
        data_dir = self.archive.parent / "data with spaces, $ and %f"
        self.env["XDG_DATA_HOME"] = str(data_dir)
        self.run_installer(self.installer)
        desktop_entry = data_dir / "applications/paraelio.desktop"
        subprocess.run(["gio", "launch", desktop_entry], env=self.env, check=True)

        launched = Path(self.env["PARAELIO_TEST_LAUNCHED"])
        deadline = time.monotonic() + 3
        while not launched.exists() and time.monotonic() < deadline:
            time.sleep(0.05)
        self.assertEqual(
            launched.read_text().strip(), str(data_dir / "paraelio-installation/bin/paraelio")
        )

    def test_existing_entry_is_preserved_if_registration_fails(self):
        desktop_entry = self.data_dir / "applications/paraelio.desktop"
        desktop_entry.parent.mkdir(parents=True)
        desktop_entry.write_text("original\n")

        result = self.run_installer(self.installer, check=False)
        self.assertNotEqual(result.returncode, 0)
        self.assertEqual(desktop_entry.read_text(), "original\n")
        self.assertFalse((self.data_dir / "paraelio-installation").exists())
        self.assertFalse((self.data_dir / "icons/hicolor/scalable/apps/paraelio.png").is_symlink())

    def test_installation_requires_license_and_artwork_notices(self):
        for name in ("LICENSE", "ARTWORK.md"):
            with self.subTest(name=name):
                path = self.license_dir / name
                path.unlink()
                result = self.run_installer(self.installer, check=False)
                self.assertNotEqual(result.returncode, 0)
                self.assertIn("extract the complete Paraelio Music archive", result.stderr)
                self.assertFalse((self.data_dir / "paraelio-installation").exists())
                shutil.copy2(SOURCE / name, path)
