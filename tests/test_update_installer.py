"""Exercise the Linux bundle helper with controlled release archives."""

import contextlib
import fcntl
import hashlib
import json
import os
import resource
from pathlib import Path
import shutil
import signal
import stat
import subprocess
import tarfile
import tempfile
import time
import unittest


HELPER = os.environ.get("PARAELIO_TEST_UPDATER")
LEGACY_ARCHIVE = os.environ.get("PARAELIO_LEGACY_ARCHIVE")
CANDIDATE_ARCHIVE = os.environ.get("PARAELIO_CANDIDATE_ARCHIVE")
SOURCE = Path(__file__).resolve().parents[1]


@unittest.skipUnless(HELPER and os.getuid() != 0, "requires the built Linux updater")
class UpdateInstallerTest(unittest.TestCase):
    def setUp(self):
        temp = tempfile.TemporaryDirectory()
        self.addCleanup(temp.cleanup)
        self.root = Path(temp.name)
        self.data = self.root / "data"
        self.data.mkdir()
        self.env = {
            **os.environ,
            "XDG_DATA_HOME": str(self.data),
            "XDG_CONFIG_HOME": str(self.root / "config"),
            "XDG_CACHE_HOME": str(self.root / "cache"),
            "XDG_STATE_HOME": str(self.root / "state"),
            "QT_QPA_PLATFORM": "offscreen",
            "QT_QUICK_BACKEND": "software",
            "PARAELIO_TEST_RESTART": str(self.root / "restarted"),
        }
        self.installation = self.data / "paraelio-installation"
        self.install_legacy()

    def bundle(self, root, version, *, fail_after_switch=False, break_restart=False):
        self.write(root / "bin/paraelio", (
            '#!/bin/sh\n'
            'case "${1-}" in\n'
            f'--version | --update-probe) '
            + ('case "$0" in */paraelio-installation/*) [ "$1" != --update-probe ] || exit 1;; esac; '
               if fail_after_switch else '')
            + ('case "$0" in */paraelio-installation/*) [ "$1" != --update-probe ] || chmod 0644 "$0";; esac; '
               if break_restart else '')
            + f'printf "Paraelio {version}\\n";;\n'
            '--update-result) printf "%s" "$2" > "$PARAELIO_TEST_RESTART";;\n'
            'esac\n'
        ), 0o755)
        self.write(root / "bin/paraelio-runtime/muse-backend",
                   '#!/bin/sh\nprintf "%s, version 2.1.0\\n" "${0##*/}"\n', 0o755)
        self.write(root / "bin/paraelio-runtime/LICENSE", "backend license\n")
        updater = root / "bin/paraelio-updater"
        shutil.copy2(HELPER, updater)
        self.write(root / "share/licenses/paraelio/LICENSE", "license\n")
        self.write(root / "share/licenses/paraelio/ARTWORK.md", "credits\n")
        self.write(root / "share/paraelio/paraelio.desktop", "[Desktop Entry]\n")
        self.write(root / "share/paraelio/paraelio.png", "icon\n")
        shutil.copy2(SOURCE / "scripts/install-desktop.sh", root / "install.sh")
        self.write(root / "build-info.json", json.dumps({
            "paraelio": {"version": version, "sha": "a" * 40},
            "paraelio_backend": {"version": "2.1.0", "sha": "b" * 40},
            "muse_backend": {"version": "2.1.0", "sha": "b" * 40},
        }))

    @staticmethod
    def write(path, contents, mode=0o644):
        path.parent.mkdir(parents=True, exist_ok=True)
        path.write_text(contents)
        path.chmod(mode)

    def install_legacy(self):
        legacy = self.root / "legacy"
        self.bundle(legacy, "1.3.0")
        (legacy / "bin/paraelio-updater").unlink()
        (legacy / "build-info.json").unlink()
        self.run_command(legacy / "install.sh")
        self.write(self.root / "config/muse-backend/auth.json", "preserve\n")
        self.write(self.data / "muse-backend/downloads/audio", "offline\n")

    def run_command(self, *args, check=True):
        return subprocess.run(args, env=self.env, check=check, text=True, capture_output=True, timeout=30)

    def installed_version(self):
        return self.run_command(self.installation / "bin/paraelio", "--version").stdout.strip()

    def prepare(self, candidate, version, *, corrupt_checksum=False, extra=None, check=True,
                helper=HELPER):
        stage = Path(tempfile.mkdtemp(dir=self.data, prefix=".paraelio-update-"))
        archive = stage / "download.tar.gz"
        with tarfile.open(archive, "w:gz") as package:
            package.add(candidate, arcname="paraelio-linux")
            if extra:
                package.add(extra[0], arcname=extra[1])
        digest = "0" * 64 if corrupt_checksum else hashlib.sha256(archive.read_bytes()).hexdigest()
        (stage / "download.sha256").write_text(
            f"{digest}  paraelio-{version}-linux-x86_64.tar.gz\n"
        )
        return stage, self.run_command(helper, "prepare", stage, version, check=check)

    def commit(self, stage, version, *, check=True, helper=HELPER, restart_args=()):
        parent = subprocess.Popen(["sleep", "0.1"])
        try:
            # Reap the fake launcher so the helper sees its PID disappear.
            with subprocess.Popen([helper, "commit", stage, version, str(parent.pid), *restart_args],
                                  env=self.env, text=True, stdout=subprocess.PIPE,
                                  stderr=subprocess.PIPE) as updater:
                parent.wait(timeout=3)
                stdout, stderr = updater.communicate(timeout=25)
                result = subprocess.CompletedProcess(updater.args, updater.returncode, stdout, stderr)
                if check:
                    result.check_returncode()
                return result
        finally:
            with contextlib.suppress(ProcessLookupError):
                parent.kill()

    def launch_parent(self):
        app = self.installation / "bin/paraelio"
        self.write(app, (
            '#!/bin/sh\n'
            'case "${1-}" in\n'
            '--version) printf "Paraelio 1.3.0\\n";;\n'
            'sleep) trap "exit 0" TERM; while :; do sleep 1; done;;\n'
            'esac\n'
        ), 0o755)
        return subprocess.Popen([str(app), "sleep"])

    def uninstall(self, parent, *, check=True):
        with subprocess.Popen([HELPER, "uninstall", str(parent.pid)], env=self.env,
                              text=True, stdout=subprocess.PIPE,
                              stderr=subprocess.PIPE) as updater:
            time.sleep(.3)
            parent.terminate()
            parent.wait(timeout=3)
            stdout, stderr = updater.communicate(timeout=30)
            result = subprocess.CompletedProcess(updater.args, updater.returncode, stdout, stderr)
            if check:
                result.check_returncode()
            return result

    def test_uninstall_removes_managed_files_and_preserves_user_data(self):
        profile = {
            self.root / "config/muse-backend/settings.json": '{"mpris": {"enabled": true}}\n',
            self.root / "state/muse-backend/session.json": "session\n",
            self.root / "cache/muse-backend/audio/track.bin": "audio\n",
            self.data / "muse-backend/playlists/library.json": '{"playlists": []}\n',
            self.root / "config/paraelio/settings.ini": "[appearance]\nusePywal=true\n",
        }
        for path, contents in profile.items():
            self.write(path, contents)

        result = self.uninstall(self.launch_parent())
        self.assertIn("Uninstalled", result.stdout)
        self.assertFalse(self.installation.exists())
        self.assertFalse((self.data / "applications/paraelio.desktop").exists())
        self.assertFalse((self.data / "icons/hicolor/scalable/apps/paraelio.png").exists())
        for path, contents in profile.items():
            self.assertEqual(path.read_text(), contents)
        self.assertEqual((self.root / "config/muse-backend/auth.json").read_text(), "preserve\n")
        self.assertEqual((self.data / "muse-backend/downloads/audio").read_text(), "offline\n")
        self.assertFalse((self.root / "restarted").exists())

    def test_uninstall_rejects_a_running_instance(self):
        lock = self.data / "paraelio-installation.lock"
        with lock.open("w") as handle:
            fcntl.flock(handle, fcntl.LOCK_SH | fcntl.LOCK_NB)
            result = self.uninstall(self.launch_parent(), check=False)
        self.assertNotEqual(result.returncode, 0)
        self.assertIn("close Paraelio Music", result.stderr)
        self.assertTrue((self.installation / "bin/paraelio").exists())

    def test_uninstall_rejects_invalid_installation(self):
        (self.installation / "paraelio.desktop").unlink()
        with subprocess.Popen(["sleep", "5"]) as parent:
            result = subprocess.run([HELPER, "uninstall", str(parent.pid)], env=self.env,
                                    capture_output=True, text=True, timeout=10)
        self.assertNotEqual(result.returncode, 0)
        self.assertIn("cannot be uninstalled", result.stderr)
        self.assertTrue((self.installation / "bin/paraelio").exists())

    def test_uninstall_rejects_an_unrelated_requester(self):
        with subprocess.Popen(["sleep", "5"]) as parent:
            result = subprocess.run([HELPER, "uninstall", str(parent.pid)], env=self.env,
                                    capture_output=True, text=True, timeout=10)
        self.assertNotEqual(result.returncode, 0)
        self.assertIn("could not be verified", result.stderr)
        self.assertTrue((self.installation / "bin/paraelio").exists())

    def test_reinstall_after_uninstall_preserves_personal_data(self):
        self.uninstall(self.launch_parent())
        self.assertFalse(self.installation.exists())

        fresh = self.root / "fresh"
        self.bundle(fresh, "1.4.0")
        self.run_command(fresh / "install.sh")
        self.assertEqual(self.installed_version(), "Paraelio 1.4.0")
        self.assertEqual((self.root / "config/muse-backend/auth.json").read_text(), "preserve\n")
        self.assertEqual((self.data / "muse-backend/downloads/audio").read_text(), "offline\n")

    def test_migration_and_update_preserve_launcher_and_user_data(self):
        candidate = self.root / "new"
        self.bundle(candidate, "1.4.0")
        self.run_command(candidate / "install.sh", "--update")
        self.assertEqual(self.installed_version(), "Paraelio 1.4.0")

        next_release = self.root / "next"
        self.bundle(next_release, "1.4.1")
        stage, _ = self.prepare(next_release, "1.4.1")
        self.commit(stage, "1.4.1")
        self.assertEqual(self.installed_version(), "Paraelio 1.4.1")
        runtime = self.installation / "bin/paraelio-runtime"
        self.assertFalse((runtime / "muse-backend").exists())
        self.assertEqual(self.run_command(runtime / "paraelio-backend", "--version").stdout.strip(),
                         "paraelio-backend, version 2.1.0")
        self.assertEqual((self.root / "restarted").read_text(), "success")
        self.assertEqual((self.root / "config/muse-backend/auth.json").read_text(), "preserve\n")
        self.assertEqual((self.data / "muse-backend/downloads/audio").read_text(), "offline\n")
        self.assertEqual((self.data / "applications/paraelio.desktop").resolve(),
                         self.installation / "paraelio.desktop")
        self.assertEqual((self.data / "icons/hicolor/scalable/apps/paraelio.png").resolve(),
                         self.installation / "paraelio.png")
        self.assertFalse(stage.exists())

    def test_manual_recovery_from_1_5_3_preserves_data_and_supports_repeat(self):
        recovery = self.root / "recovery"
        self.env["XDG_DATA_HOME"] = str(recovery)
        self.data = recovery
        self.installation = recovery / "paraelio-installation"

        legacy = self.root / "legacy-1.5.3"
        self.bundle(legacy, "1.5.3")
        (legacy / "bin/paraelio-updater").unlink()
        (legacy / "build-info.json").unlink()
        self.run_command(legacy / "install.sh")
        self.assertEqual(self.installed_version(), "Paraelio 1.5.3")

        profile = {
            self.root / "config/muse-backend/auth.json": "auth\n",
            self.root / "config/muse-backend/settings.json": '{"mpris": {"enabled": true}}\n',
            self.root / "state/muse-backend/session.json": "session\n",
            self.root / "cache/muse-backend/audio/track.bin": "audio\n",
            self.data / "muse-backend/downloads/track.ogg": "download\n",
            self.data / "muse-backend/playlists/library.json": '{"playlists": []}\n',
            self.root / "config/paraelio/settings.ini": "[appearance]\nusePywal=true\n",
        }
        for path, contents in profile.items():
            self.write(path, contents)

        candidate = self.root / "new-1.6.0"
        self.bundle(candidate, "1.6.0")
        self.run_command(candidate / "install.sh", "--update")
        self.assertEqual(self.installed_version(), "Paraelio 1.6.0")
        self.assertEqual((self.data / "applications/paraelio.desktop").resolve(),
                         self.installation / "paraelio.desktop")
        self.assertEqual((self.data / "icons/hicolor/scalable/apps/paraelio.png").resolve(),
                         self.installation / "paraelio.png")
        self.assertEqual(len(list((self.data / "applications").glob("paraelio.desktop"))), 1)
        self.assertEqual(len(list((self.data / "icons/hicolor/scalable/apps").glob("paraelio.png"))), 1)
        self.assertEqual(list(self.data.glob(".paraelio-update-*")), [])

        failed = self.root / "new-1.6.1-fail"
        self.bundle(failed, "1.6.1", fail_after_switch=True)
        result = self.run_command(failed / "install.sh", "--update", check=False)
        self.assertNotEqual(result.returncode, 0)
        self.assertEqual(self.installed_version(), "Paraelio 1.6.0")

        for version in ("1.6.1", "1.6.2"):
            release = self.root / f"new-{version}"
            self.bundle(release, version)
            self.run_command(release / "install.sh", "--update")
            self.assertEqual(self.installed_version(), f"Paraelio {version}")

        for path, contents in profile.items():
            self.assertEqual(path.read_text(), contents)
        self.assertEqual(len(list((self.data / "applications").glob("paraelio.desktop"))), 1)
        self.assertEqual(len(list((self.data / "icons/hicolor/scalable/apps").glob("paraelio.png"))), 1)
        self.assertEqual(list(self.data.glob(".paraelio-update-*")), [])

    @unittest.skipUnless(LEGACY_ARCHIVE, "requires the published legacy archive")
    def test_published_legacy_artifact_upgrades_in_place(self):
        published = self.root / "published-1.6.10"
        published.mkdir()
        with tarfile.open(LEGACY_ARCHIVE) as archive:
            archive.extractall(published, filter="data")
        legacy = published / "paraelio-linux"

        reported = self.run_command(legacy / "bin/paraelio", "--version").stdout.strip()
        probed = self.run_command(legacy / "bin/paraelio", "--update-probe").stdout.strip()
        self.assertEqual(reported, "Paraelio 1.6.10")
        self.assertEqual(probed, reported)

        recovery = self.root / "published-data"
        self.env["XDG_DATA_HOME"] = str(recovery)
        self.data = recovery
        self.installation = recovery / "paraelio-installation"
        self.run_command(legacy / "install.sh")
        self.assertEqual(self.installed_version(), "Paraelio 1.6.10")

        profile = {
            self.root / "config/muse-backend/auth.json": "auth\n",
            self.root / "config/muse-backend/account.json": '{"account": "account"}\n',
            self.root / "config/muse-backend/stream_cookies.txt": "cookies\n",
            self.root / "config/muse-backend/config.toml": "[mpris]\nenabled = true\n",
            self.root / "config/muse-backend/session.json": "session\n",
            self.root / "config/muse-backend/history.db": "history\n",
            self.root / "cache/muse-backend/audio/track.bin": "audio\n",
            self.data / "muse-backend/downloads/track.ogg": "download\n",
            self.root / "config/paraelio/settings.ini": "[appearance]\nusePywal=true\n",
        }
        for path, contents in profile.items():
            self.write(path, contents)

        # Run the actual updater shipped in v1.6.10. It requires the legacy
        # archive filename, metadata and version output before committing.
        helper = self.installation / "bin/paraelio-updater"
        if CANDIDATE_ARCHIVE:
            archive_path = Path(CANDIDATE_ARCHIVE)
            version = archive_path.name.removeprefix("paraelio-").removesuffix("-linux-x86_64.tar.gz")
            stage = Path(tempfile.mkdtemp(dir=self.data, prefix=".paraelio-update-"))
            shutil.copyfile(archive_path, stage / "download.tar.gz")
            shutil.copyfile(Path(f"{archive_path}.sha256"), stage / "download.sha256")
            self.run_command(helper, "prepare", stage, version)
        else:
            version = "1.6.11"
            candidate = self.root / "published-upgrade"
            self.bundle(candidate, version)
            stage, _ = self.prepare(candidate, version, helper=helper)

        # The updater atomically exchanges the root, including its own executable.
        # Exit the restarted application immediately; other checks exercise playback.
        self.commit(stage, version, helper=helper, restart_args=("--version",))
        self.assertEqual(self.installed_version(), f"Paraelio {version}")
        runtime = self.installation / "bin/paraelio-runtime"
        self.assertTrue((runtime / "muse-backend").is_file())
        self.assertFalse((runtime / "paraelio-backend").exists())
        for path, contents in profile.items():
            self.assertEqual(path.read_text(), contents)
        self.assertEqual(len(list((self.data / "applications").glob("paraelio.desktop"))), 1)
        self.assertEqual(len(list((self.data / "icons/hicolor/scalable/apps").glob("paraelio.png"))), 1)
        self.assertEqual(list(self.data.glob(".paraelio-update-*")), [])
        self.run_command(self.installation / "install.sh", "--uninstall")
        self.assertFalse(self.installation.exists())
        for path, contents in profile.items():
            self.assertEqual(path.read_text(), contents)

    def test_update_under_symlinked_data_directory(self):
        storage = self.root / "storage"
        storage.mkdir()
        linked = self.root / "linked-data"
        linked.symlink_to(storage, target_is_directory=True)
        self.env["XDG_DATA_HOME"] = str(linked)
        self.data = linked
        self.installation = linked / "paraelio-installation"

        initial = self.root / "initial"
        self.bundle(initial, "1.4.3")
        self.run_command(initial / "install.sh")

        migrated = self.root / "migrated"
        self.bundle(migrated, "1.4.4")
        self.run_command(migrated / "install.sh", "--update")
        self.assertEqual(self.installed_version(), "Paraelio 1.4.4")

        candidate = self.root / "new"
        self.bundle(candidate, "1.4.5")
        stage, _ = self.prepare(candidate, "1.4.5")
        self.commit(stage, "1.4.5")
        self.assertEqual(self.installed_version(), "Paraelio 1.4.5")
        self.assertEqual((self.root / "restarted").read_text(), "success")
        self.assertEqual((self.data / "applications/paraelio.desktop").resolve(),
                         self.installation.resolve() / "paraelio.desktop")
        self.assertEqual((self.data / "icons/hicolor/scalable/apps/paraelio.png").resolve(),
                         self.installation.resolve() / "paraelio.png")
        self.assertFalse(stage.exists())

    def test_detects_running_bundle_under_symlinked_parent(self):
        storage = self.root / "storage"
        storage.mkdir()
        linked = self.root / "linked-data"
        linked.symlink_to(storage, target_is_directory=True)
        self.env["XDG_DATA_HOME"] = str(linked)
        self.data = linked
        self.installation = linked / "paraelio-installation"

        initial = self.root / "initial"
        self.bundle(initial, "1.4.3")
        self.run_command(initial / "install.sh")

        candidate = self.root / "new"
        self.bundle(candidate, "1.4.4")
        stage, _ = self.prepare(candidate, "1.4.4")

        sleep = shutil.which("sleep")
        self.assertTrue(sleep)
        shutil.copy2(sleep, self.installation / "bin/paraelio")
        process = subprocess.Popen([str(self.installation / "bin/paraelio"), "30"])
        try:
            expected = (self.installation / "bin/paraelio").resolve()
            deadline = time.monotonic() + 3
            while time.monotonic() < deadline:
                try:
                    if Path(os.readlink(f"/proc/{process.pid}/exe")) == expected:
                        break
                except OSError:
                    pass
                time.sleep(0.02)
            else:
                self.fail("the test process did not start")

            result = self.commit(stage, "1.4.4", check=False)
            self.assertNotEqual(result.returncode, 0)
            self.assertIn("Close all Paraelio Music windows", result.stderr)
        finally:
            process.kill()
            process.wait(timeout=3)

    def test_rejects_symlinked_installation_root(self):
        real = self.root / "real-installation"
        self.bundle(real, "1.4.3")
        shutil.rmtree(self.installation)
        self.installation.symlink_to(real, target_is_directory=True)

        candidate = self.root / "new"
        self.bundle(candidate, "1.4.4")
        _, result = self.prepare(candidate, "1.4.4", check=False)
        self.assertNotEqual(result.returncode, 0)
        self.assertIn("cannot be updated", result.stderr)

    def test_rollback_after_failed_installed_startup(self):
        candidate = self.root / "new"
        self.bundle(candidate, "1.4.0", fail_after_switch=True)
        stage, _ = self.prepare(candidate, "1.4.0")
        self.assertNotEqual(self.commit(stage, "1.4.0", check=False).returncode, 0)
        self.assertEqual(self.installed_version(), "Paraelio 1.3.0")
        self.assertEqual((self.root / "restarted").read_text(), "rollback")

    def test_restart_failure_after_successful_update_is_recorded(self):
        candidate = self.root / "new"
        self.bundle(candidate, "1.4.1", break_restart=True)
        stage, _ = self.prepare(candidate, "1.4.1")
        result = self.commit(stage, "1.4.1", check=False)
        self.assertEqual(result.returncode, 0)
        installed = json.loads((self.installation / "build-info.json").read_text())
        self.assertEqual(installed["paraelio"]["version"], "1.4.1")
        self.assertFalse((self.root / "restarted").exists())
        marker = self.root / "state/paraelio/relaunch-failure"
        self.assertEqual(marker.read_text().strip(), "update-success-restart")
        self.assertIn("could not be relaunched", result.stderr)

    def test_restart_failure_after_transaction_error_is_recorded(self):
        candidate = self.root / "new"
        self.bundle(candidate, "1.4.0")
        stage, _ = self.prepare(candidate, "1.4.0")
        (self.installation / "bin/paraelio").chmod(0o644)
        lock = self.data / "paraelio-installation.lock"
        with lock.open("w") as handle:
            fcntl.flock(handle, fcntl.LOCK_SH | fcntl.LOCK_NB)
            result = self.commit(stage, "1.4.0", check=False)
        self.assertNotEqual(result.returncode, 0)
        marker = self.root / "state/paraelio/relaunch-failure"
        self.assertEqual(marker.read_text().strip(), "update-failure-restart")

    def test_only_backend_probe_uses_private_extraction_cache(self):
        candidate = self.root / "new"
        self.bundle(candidate, "1.4.1")
        blocked = self.root / "blocked-tmp"
        blocked.touch()
        self.env["TMPDIR"] = self.env["PARAELIO_TEST_BLOCKED_TMP"] = str(blocked)
        cache = self.root / "cache/paraelio/backend-tmp"
        self.env["PARAELIO_TEST_EXTRACTION_CACHE"] = str(cache)
        app = candidate / "bin/paraelio"
        self.write(app, app.read_text().replace(
            "#!/bin/sh\n", '#!/bin/sh\n[ "$TMPDIR" = "$PARAELIO_TEST_BLOCKED_TMP" ] || exit 1\n'
        ), 0o755)
        self.write(candidate / "bin/paraelio-runtime/muse-backend", (
            '#!/bin/sh\n'
            '[ "$TMPDIR" = "$PARAELIO_TEST_EXTRACTION_CACHE" ] || exit 1\n'
            '[ "$XDG_CACHE_HOME" != "${TMPDIR%/paraelio/backend-tmp}" ] || exit 1\n'
            'test -w "$TMPDIR" || exit 1\n'
            'printf "%s, version 2.1.0\\n" "${0##*/}"\n'
        ), 0o755)

        self.prepare(candidate, "1.4.1")
        self.assertEqual(stat.S_IMODE(cache.stat().st_mode), 0o700)
        cache.rmdir()
        cache.symlink_to(self.root, target_is_directory=True)
        _, result = self.prepare(candidate, "1.4.1", check=False)
        self.assertEqual(result.returncode, 2)
        self.assertIn("cache for extracting", result.stderr)
        self.assertEqual(self.installed_version(), "Paraelio 1.3.0")

    def test_rejects_checksum_paths_links_and_metadata(self):
        candidate = self.root / "new"
        self.bundle(candidate, "1.4.0")
        _, result = self.prepare(candidate, "1.4.0", corrupt_checksum=True, check=False)
        self.assertIn("checksum", result.stderr)
        unexpected = self.root / "unexpected"
        unexpected.write_text("outside")
        _, result = self.prepare(candidate, "1.4.0", extra=(unexpected, "../outside"), check=False)
        self.assertIn("unexpected path", result.stderr)
        link = self.root / "link"
        link.symlink_to(unexpected)
        _, result = self.prepare(candidate, "1.4.0", extra=(link, "paraelio-linux/link"), check=False)
        self.assertIn("contains a link", result.stderr)
        _, result = self.prepare(candidate, "1.5.0", check=False)
        self.assertIn("build information", result.stderr)
        self.assertEqual(self.installed_version(), "Paraelio 1.3.0")

    def test_rejects_malformed_archive(self):
        candidate = self.root / "new"
        self.bundle(candidate, "1.4.0")
        stage = Path(tempfile.mkdtemp(dir=self.data, prefix=".paraelio-update-"))
        archive = stage / "download.tar.gz"
        archive.write_bytes(b"not a gzip archive")
        digest = hashlib.sha256(archive.read_bytes()).hexdigest()
        (stage / "download.sha256").write_text(
            f"{digest}  paraelio-1.4.0-linux-x86_64.tar.gz\n"
        )
        result = self.run_command(HELPER, "prepare", stage, "1.4.0", check=False)
        self.assertNotEqual(result.returncode, 0)
        self.assertIn("release archive", result.stderr)
        self.assertEqual(self.installed_version(), "Paraelio 1.3.0")

    def test_rejects_occupied_runtime_lock(self):
        candidate = self.root / "new"
        self.bundle(candidate, "1.4.0")
        stage, _ = self.prepare(candidate, "1.4.0")
        lock = self.data / "paraelio-installation.lock"
        with lock.open("w") as handle:
            fcntl.flock(handle, fcntl.LOCK_SH | fcntl.LOCK_NB)
            result = self.commit(stage, "1.4.0", check=False)
        self.assertNotEqual(result.returncode, 0)
        self.assertEqual(self.installed_version(), "Paraelio 1.3.0")

    def test_interrupted_wait_leaves_the_previous_bundle_runnable(self):
        candidate = self.root / "new"
        self.bundle(candidate, "1.4.0")
        stage, _ = self.prepare(candidate, "1.4.0")
        with subprocess.Popen(["sleep", "10"]) as launcher:
            try:
                with subprocess.Popen([HELPER, "commit", stage, "1.4.0", str(launcher.pid)],
                                      env=self.env) as updater:
                    time.sleep(.1)
                    updater.terminate()
                    updater.wait(timeout=3)
            finally:
                launcher.terminate()
        self.assertEqual(self.installed_version(), "Paraelio 1.3.0")

    def test_staging_write_failure_preserves_existing_installation(self):
        candidate = self.root / "new"
        self.bundle(candidate, "1.4.0")
        stage, _ = self.prepare(candidate, "1.4.0")
        shutil.rmtree(stage / "bundle")

        def limit_writes():
            signal.signal(signal.SIGXFSZ, signal.SIG_IGN)
            resource.setrlimit(resource.RLIMIT_FSIZE, (1024, 1024))

        result = subprocess.run([HELPER, "prepare", stage, "1.4.0"], env=self.env,
                                capture_output=True, text=True, timeout=15, preexec_fn=limit_writes)
        self.assertNotEqual(result.returncode, 0)
        self.assertIn("release file", result.stderr)
        self.assertEqual(self.installed_version(), "Paraelio 1.3.0")
