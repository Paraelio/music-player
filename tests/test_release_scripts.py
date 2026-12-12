"""Exercise the release workflow scripts without GitHub or network access."""

import os
import shutil
import subprocess
import tempfile
import unittest
from pathlib import Path
from textwrap import dedent

ROOT = Path(__file__).resolve().parents[1]
SCRIPTS = ROOT / "scripts"
GITHUB_VARIABLES = (
    "GITHUB_ENV",
    "GITHUB_OUTPUT",
    "GITHUB_STEP_SUMMARY",
    "RUNNER_TEMP",
)


class ReleaseScriptTest(unittest.TestCase):
    def setUp(self):
        temporary = tempfile.TemporaryDirectory()
        self.addCleanup(temporary.cleanup)
        self.root = Path(temporary.name)
        self.bin = self.root / "bin"
        self.bin.mkdir()
        environment = {
            key: value
            for key, value in os.environ.items()
            if key not in GITHUB_VARIABLES
        }
        environment["PATH"] = str(self.bin) + os.pathsep + os.environ["PATH"]
        environment["PYTHON"] = "python"
        self.env = environment

    def write_executable(self, name, body):
        path = self.bin / name
        path.write_text(
            "#!/usr/bin/env bash\nset -euo pipefail\n" + dedent(body)
        )
        path.chmod(0o755)
        return path

    def run_script(self, name, *arguments, env=None, cwd=None):
        return subprocess.run(
            [shutil.which("bash"), str(SCRIPTS / name), *[str(item) for item in arguments]],
            cwd=cwd or self.root,
            env={**self.env, **(env or {})},
            check=False,
            capture_output=True,
            text=True,
            timeout=60,
        )

    def write_manifest(self, **overrides):
        manifest = {
            "backend": {
                "repository": "owner/music-backend",
                "commit": "1" * 40,
            },
            "toolchain": {"qt": "6.8.3"},
            "system_packages": ["libmpv2", "xvfb"],
        }
        manifest.update(overrides)
        path = self.root / "release.lock.json"
        import json

        path.write_text(json.dumps(manifest))
        return path

    def git(self, *arguments, cwd):
        environment = {
            **self.env,
            "GIT_AUTHOR_NAME": "Release Test",
            "GIT_AUTHOR_EMAIL": "release@example.test",
            "GIT_COMMITTER_NAME": "Release Test",
            "GIT_COMMITTER_EMAIL": "release@example.test",
        }
        return subprocess.run(
            ["git", *arguments],
            cwd=cwd,
            env=environment,
            check=True,
            capture_output=True,
            text=True,
        )

    def create_repository(self):
        repo = self.root / "repository"
        repo.mkdir()
        self.git("init", "-q", "--initial-branch", "main", cwd=repo)
        (repo / "file").write_text("content\n")
        self.git("add", "file", cwd=repo)
        self.git("commit", "-q", "-m", "initial", cwd=repo)
        origin = self.root / "origin.git"
        self.git("init", "-q", "--bare", str(origin), cwd=self.root)
        self.git("remote", "add", "origin", str(origin), cwd=repo)
        self.git("push", "-q", "--set-upstream", "origin", "main", cwd=repo)
        return repo


class VerifySourceRefTest(ReleaseScriptTest):
    def test_accepts_main_and_reports_the_commit(self):
        repo = self.create_repository()
        output = self.root / "output"
        result = self.run_script(
            "verify-source-ref.sh",
            "--ref", "refs/heads/main",
            "--output", output,
            cwd=repo,
        )
        self.assertEqual(result.returncode, 0, result.stderr)
        sha = self.git("rev-parse", "HEAD", cwd=repo).stdout.strip()
        self.assertEqual(output.read_text(), f"tag=\nsha={sha}\n")

    def test_accepts_a_tag_on_main(self):
        repo = self.create_repository()
        self.git("tag", "v1.2.3", cwd=repo)
        result = self.run_script(
            "verify-source-ref.sh", "--ref", "refs/tags/v1.2.3", cwd=repo
        )
        self.assertEqual(result.returncode, 0, result.stderr)
        self.assertIn("tag=v1.2.3\n", result.stdout)

    def test_rejects_a_tag_outside_main(self):
        repo = self.create_repository()
        self.git("switch", "-q", "-c", "feature", cwd=repo)
        (repo / "file").write_text("feature\n")
        self.git("commit", "-q", "-am", "feature", cwd=repo)
        self.git("tag", "v1.2.4", cwd=repo)
        result = self.run_script(
            "verify-source-ref.sh", "--ref", "refs/tags/v1.2.4", cwd=repo
        )
        self.assertEqual(result.returncode, 1)
        self.assertIn("must point to a commit on main", result.stderr)

    def test_rejects_an_unsupported_ref(self):
        repo = self.create_repository()
        result = self.run_script(
            "verify-source-ref.sh", "--ref", "refs/heads/feature", cwd=repo
        )
        self.assertEqual(result.returncode, 1)
        self.assertIn("Run on main or a version tag", result.stderr)

    def test_uses_github_output_when_no_file_is_given(self):
        repo = self.create_repository()
        output = self.root / "github-output"
        result = self.run_script(
            "verify-source-ref.sh",
            "--ref", "refs/heads/main",
            env={"GITHUB_OUTPUT": str(output)},
            cwd=repo,
        )
        self.assertEqual(result.returncode, 0, result.stderr)
        self.assertIn("sha=", output.read_text())


class ValidateBackendCommitTest(ReleaseScriptTest):
    def setUp(self):
        super().setUp()
        self.manifest = self.write_manifest()
        self.write_executable(
            "gh",
            """\
            case $2 in
                repos/owner/music-backend)
                    printf 'owner/music-backend\\t%s\\n' "${FAKE_GH_VISIBILITY:-public}"
                    ;;
                repos/owner/music-backend/compare/*...main?per_page=1)
                    printf '%s\\n' "${FAKE_GH_SHA}"
                    ;;
                *) exit 2 ;;
            esac
            """,
        )

    def test_reports_the_validated_commit(self):
        output = self.root / "output"
        result = self.run_script(
            "validate-backend-commit.sh",
            "--manifest", self.manifest,
            "--output", output,
            env={"FAKE_GH_SHA": "1" * 40},
        )
        self.assertEqual(result.returncode, 0, result.stderr)
        self.assertEqual(output.read_text(), f"repository=owner/music-backend\ncommit={'1' * 40}\n")

    def test_rejects_a_private_backend_repository(self):
        result = self.run_script(
            "validate-backend-commit.sh",
            "--manifest", self.manifest,
            env={"FAKE_GH_SHA": "1" * 40, "FAKE_GH_VISIBILITY": "private"},
        )
        self.assertEqual(result.returncode, 1)
        self.assertIn("Expected the public Paraelio Backend repository", result.stderr)

    def test_rejects_a_commit_off_main(self):
        result = self.run_script(
            "validate-backend-commit.sh",
            "--manifest", self.manifest,
            env={"FAKE_GH_SHA": "2" * 40},
        )
        self.assertEqual(result.returncode, 1)
        self.assertIn("is not on owner/music-backend main", result.stderr)

    def test_rejects_an_invalid_commit(self):
        manifest = self.write_manifest(
            backend={"repository": "owner/music-backend", "commit": "main"}
        )
        result = self.run_script(
            "validate-backend-commit.sh", "--manifest", manifest
        )
        self.assertEqual(result.returncode, 1)
        self.assertIn("Invalid backend commit", result.stderr)


class InstallReleaseDependenciesTest(ReleaseScriptTest):
    def setUp(self):
        super().setUp()
        self.manifest = self.write_manifest()
        self.apt_log = self.root / "apt.log"
        self.write_executable("sudo", 'exec "$@"\n')
        self.write_executable(
            "apt-get",
            """\
            printf '%s\\n' "$*" >> "$FAKE_APT_LOG"
            for argument in "$@"; do
                case $argument in
                    Dir::Cache::archives=*)
                        archives=${argument#Dir::Cache::archives=}
                        ;;
                esac
            done
            if [[ " $* " == *" install "* ]]; then
                printf 'package' > "${archives}example.deb"
            fi
            """,
        )

    def test_refreshes_indexes_and_reuses_the_archive_directory(self):
        archives = self.root / "archives"
        result = self.run_script(
            "install-release-dependencies.sh",
            "--manifest", self.manifest,
            "--archives", archives,
            env={"FAKE_APT_LOG": str(self.apt_log)},
        )
        self.assertEqual(result.returncode, 0, result.stderr)
        calls = self.apt_log.read_text()
        self.assertIn("update", calls)
        self.assertIn("install --yes libmpv2 xvfb", calls)
        self.assertEqual((archives / "example.deb").read_text(), "package")
        self.assertFalse((archives / "partial").exists())

    def test_rejects_a_manifest_without_packages(self):
        manifest = self.write_manifest(system_packages=[])
        result = self.run_script(
            "install-release-dependencies.sh", "--manifest", manifest
        )
        self.assertEqual(result.returncode, 1)
        self.assertIn("does not list any system packages", result.stderr)


class InstallQtTest(ReleaseScriptTest):
    def setUp(self):
        super().setUp()
        self.manifest = self.write_manifest()
        self.log = self.root / "calls.log"
        self.write_executable(
            "python",
            """\
            printf 'python %s\\n' "$*" >> "$FAKE_CALL_LOG"
            """,
        )
        self.write_executable(
            "aqt",
            """\
            printf 'aqt %s\\n' "$*" >> "$FAKE_CALL_LOG"
            """,
        )
        self.write_executable(
            "retry",
            """\
            while [[ $# -gt 0 ]]; do
                case $1 in
                    --attempts|--delay|--timeout) shift 2 ;;
                    --) shift; break ;;
                    -*) echo "unexpected option: $1" >&2; exit 2 ;;
                    *) break ;;
                esac
            done
            exec "$@"
            """,
        )

    def test_installs_the_pinned_qt_version(self):
        output = self.root / "qt"
        result = self.run_script(
            "install-qt.sh",
            "--manifest", self.manifest,
            "--output", output,
            "--retry-script", self.bin / "retry",
            env={"FAKE_CALL_LOG": str(self.log)},
        )
        self.assertEqual(result.returncode, 0, result.stderr)
        calls = self.log.read_text()
        self.assertIn("release/toolchain-requirements.txt", calls)
        self.assertIn(
            f"aqt install-qt linux desktop 6.8.3 linux_gcc_64 --outputdir {output}",
            calls,
        )


class ConfigureQtTest(ReleaseScriptTest):
    def setUp(self):
        super().setUp()
        self.manifest = self.write_manifest()
        self.root_dir = self.root / "qt"
        qmake = self.root_dir / "6.8.3/gcc_64/bin/qmake"
        qmake.parent.mkdir(parents=True)
        qmake.write_text("#!/bin/sh\n")
        qmake.chmod(0o755)

    def configure(self, mode, *arguments, env=None):
        return self.run_script(
            "configure-qt.sh",
            "--mode", mode,
            "--manifest", self.manifest,
            "--root", self.root_dir,
            *arguments,
            env=env,
        )

    def test_build_mode_exports_the_sdk_paths(self):
        result = self.configure("build")
        self.assertEqual(result.returncode, 0, result.stderr)
        prefix = self.root_dir / "6.8.3/gcc_64"
        self.assertEqual(
            result.stdout,
            f"CMAKE_PREFIX_PATH={prefix}\n"
            f"LD_LIBRARY_PATH={prefix}/lib\n"
            f"QT_PLUGIN_PATH={prefix}/plugins\n"
            f"QML_IMPORT_PATH={prefix}/qml\n",
        )

    def test_runtime_mode_does_not_export_the_sdk(self):
        result = self.configure("runtime")
        self.assertEqual(result.returncode, 0, result.stderr)
        self.assertNotIn("CMAKE_PREFIX_PATH", result.stdout)
        self.assertIn("LD_LIBRARY_PATH", result.stdout)

    def test_appends_to_the_environment_file(self):
        environment = self.root / "environment"
        result = self.configure("runtime", "--env-file", environment)
        self.assertEqual(result.returncode, 0, result.stderr)
        self.assertIn("QT_PLUGIN_PATH", environment.read_text())

    def test_rejects_an_incomplete_installation(self):
        (self.root_dir / "6.8.3/gcc_64/bin/qmake").unlink()
        result = self.configure("build")
        self.assertEqual(result.returncode, 1)
        self.assertIn("Qt SDK is incomplete", result.stderr)


class CheckQtXcbTest(ReleaseScriptTest):
    def setUp(self):
        super().setUp()
        self.plugin = self.root / "plugins/platforms/libqxcb.so"
        self.plugin.parent.mkdir(parents=True)
        self.plugin.write_bytes(b"\x7fELF")
        self.write_executable(
            "ldd",
            """\
            printf '%s\\n' "${FAKE_LDD_OUTPUT}"
            """,
        )

    def test_accepts_a_plugin_with_resolved_dependencies(self):
        result = self.run_script(
            "check-qt-xcb.sh",
            "--plugin", self.plugin,
            env={"FAKE_LDD_OUTPUT": "libxcb.so.1 => /usr/lib/libxcb.so.1"},
        )
        self.assertEqual(result.returncode, 0, result.stderr)

    def test_rejects_unresolved_dependencies(self):
        result = self.run_script(
            "check-qt-xcb.sh",
            "--plugin", self.plugin,
            env={"FAKE_LDD_OUTPUT": "libmissing.so => not found"},
        )
        self.assertEqual(result.returncode, 1)
        self.assertIn("unresolved runtime dependencies", result.stderr)

    def test_rejects_a_missing_plugin(self):
        result = self.run_script(
            "check-qt-xcb.sh", "--plugin", self.root / "missing.so"
        )
        self.assertEqual(result.returncode, 1)
        self.assertIn("was not found", result.stderr)


class TestQtTest(ReleaseScriptTest):
    def setUp(self):
        super().setUp()
        self.log = self.root / "calls.log"
        self.tests_json = self.root / "tests.json"
        self.write_executable(
            "cmake",
            """\
            printf 'cmake %s\\n' "$*" >> "$FAKE_CALL_LOG"
            """,
        )
        self.write_executable(
            "ctest",
            """\
            printf 'ctest %s\\n' "$*" >> "$FAKE_CALL_LOG"
            for argument in "$@"; do
                if [[ $argument == --show-only=json-v1 ]]; then
                    cat "$FAKE_CTEST_JSON"
                    exit 0
                fi
            done
            exit "${FAKE_CTEST_EXIT:-0}"
            """,
        )
        self.write_tests([])

    def write_tests(self, tests):
        import json

        self.tests_json.write_text(json.dumps({"tests": tests}))

    def run_test_qt(self, *arguments, env=None):
        return self.run_script(
            "test-qt.sh",
            *arguments,
            env={
                "FAKE_CALL_LOG": str(self.log),
                "FAKE_CTEST_JSON": str(self.tests_json),
                **(env or {}),
            },
        )

    def test_configures_builds_and_runs_every_registered_test(self):
        self.write_tests([{"name": "one"}, {"name": "two"}])
        build = self.root / "build"
        result = self.run_test_qt(
            "--build-dir", build,
            "--parallel", "3",
        )
        self.assertEqual(result.returncode, 0, result.stderr)
        calls = self.log.read_text().splitlines()
        self.assertIn(
            f"cmake -S {ROOT} -B {build} -G Ninja "
            "-DBUILD_TESTING=ON -DCMAKE_BUILD_TYPE=Debug",
            calls,
        )
        self.assertIn(f"cmake --build {build} --parallel 3", calls)
        self.assertIn(
            f"ctest --test-dir {build} --output-on-failure --no-tests=error",
            calls,
        )
        self.assertIn("Running 2 registered CTest cases.", result.stdout)

    def test_rejects_an_empty_test_suite(self):
        result = self.run_test_qt("--build-dir", self.root / "build")
        self.assertEqual(result.returncode, 1)
        self.assertIn("No CTest tests were discovered", result.stderr)

    def test_rejects_disabled_tests(self):
        self.write_tests([
            {"name": "one"},
            {"name": "two", "properties": [{"name": "DISABLED", "value": True}]},
        ])
        result = self.run_test_qt("--build-dir", self.root / "build")
        self.assertEqual(result.returncode, 1)
        self.assertIn("Disabled CTest tests are not allowed", result.stderr)
        self.assertIn("two", result.stderr)

    def test_propagates_a_test_failure(self):
        self.write_tests([{"name": "one"}])
        result = self.run_test_qt(
            "--build-dir", self.root / "build",
            env={"FAKE_CTEST_EXIT": "1"},
        )
        self.assertEqual(result.returncode, 1)


class ConfigureCcacheTest(ReleaseScriptTest):
    def setUp(self):
        super().setUp()
        self.log = self.root / "ccache.log"
        self.write_executable(
            "ccache",
            """\
            printf '%s\\n' "$*" >> "$FAKE_CCACHE_LOG"
            case $1 in
                --version) echo "ccache version 4.10"; exit 0 ;;
                -*) exit 0 ;;
            esac
            exec "$@"
            """,
        )
        self.write_executable(
            "gcc",
            """\
            output=
            while [[ $# -gt 0 ]]; do
                if [[ $1 == -o ]]; then output=$2; shift 2; else shift; fi
            done
            printf '#!/bin/sh\\nprintf "ccache-ok\\\\n"\\n' > "$output"
            chmod +x "$output"
            """,
        )

    def test_configures_and_probes_the_cache(self):
        result = self.run_script(
            "configure-ccache.sh", env={"FAKE_CCACHE_LOG": str(self.log)}
        )
        self.assertEqual(result.returncode, 0, result.stderr)
        calls = self.log.read_text()
        self.assertIn("--max-size=500M", calls)
        self.assertIn("--set-config=compression=true", calls)
        self.assertIn("--set-config=compiler_check=content", calls)
        self.assertIn("--zero-stats", calls)
        self.assertIn("-O2", calls)


class ReportCcacheTest(ReleaseScriptTest):
    def test_writes_the_summary(self):
        summary = self.root / "summary"
        self.write_executable(
            "ccache",
            """\
            echo "Hits: 37 / 40"
            """,
        )
        result = self.run_script(
            "report-ccache.sh", env={"GITHUB_STEP_SUMMARY": str(summary)}
        )
        self.assertEqual(result.returncode, 0, result.stderr)
        self.assertIn("Hits: 37 / 40", result.stdout)
        self.assertIn("### Compiler cache", summary.read_text())

    def test_succeeds_without_ccache(self):
        result = self.run_script(
            "report-ccache.sh",
            env={"PATH": str(self.bin)},
        )
        self.assertEqual(result.returncode, 0, result.stderr)
        self.assertIn("not installed", result.stdout)


class BuildBackendTest(ReleaseScriptTest):
    def setUp(self):
        super().setUp()
        self.backend = self.root / "music-backend"
        self.backend.mkdir()
        self.requirements = self.root / "backend-requirements.txt"
        self.requirements.write_text("pytest==9.2.0\n")
        self.log = self.root / "calls.log"
        self.write_executable(
            "python",
            """\
            printf '%s\\n' "$*" >> "$FAKE_CALL_LOG"
            if [[ ${FAKE_FAIL_BUILD:-0} == 1 && $* == *build_binary.py ]]; then
                exit 1
            fi
            """,
        )
        self.write_executable(
            "retry",
            """\
            while [[ $# -gt 0 ]]; do
                case $1 in
                    --attempts|--delay|--timeout) shift 2 ;;
                    --) shift; break ;;
                    -*) echo "unexpected option: $1" >&2; exit 2 ;;
                    *) break ;;
                esac
            done
            exec "$@"
            """,
        )

    def build(self, **env):
        return self.run_script(
            "build-backend.sh",
            "--backend", self.backend,
            "--requirements", self.requirements,
            "--retry-script", self.bin / "retry",
            "--log", self.root / "build.log",
            env={"FAKE_CALL_LOG": str(self.log), **env},
        )

    def test_installs_dependencies_and_builds_the_binary(self):
        result = self.build()
        self.assertEqual(result.returncode, 0, result.stderr)
        calls = self.log.read_text().splitlines()
        self.assertEqual(
            calls,
            [
                f"-m pip install --require-hashes -r {self.requirements}",
                "-m pip install --no-cache-dir --no-build-isolation --no-deps .[binary,dev]",
                "scripts/build_binary.py",
            ],
        )

    def test_reports_a_failed_build_without_printing_its_log(self):
        result = self.build(FAKE_FAIL_BUILD="1")
        self.assertEqual(result.returncode, 1)
        self.assertIn("Paraelio Backend build failed", result.stderr)
        self.assertIn("build.log", result.stderr)


class VerifyRemoteTagTest(ReleaseScriptTest):
    def setUp(self):
        super().setUp()
        self.repo = self.create_repository()
        self.sha = self.git("rev-parse", "HEAD", cwd=self.repo).stdout.strip()

    def verify(self, *arguments):
        return self.run_script(
            "verify-remote-tag.sh",
            "--repository", "owner/repository",
            "--remote", self.repo,
            *arguments,
        )

    def test_accepts_a_lightweight_tag(self):
        self.git("tag", "v1.2.3", cwd=self.repo)
        result = self.verify("--tag", "v1.2.3", "--sha", self.sha)
        self.assertEqual(result.returncode, 0, result.stderr)

    def test_accepts_an_annotated_tag(self):
        self.git("tag", "-a", "v1.2.3", "-m", "release", cwd=self.repo)
        result = self.verify("--tag", "v1.2.3", "--sha", self.sha)
        self.assertEqual(result.returncode, 0, result.stderr)

    def test_rejects_a_moved_tag(self):
        self.git("tag", "v1.2.3", cwd=self.repo)
        result = self.verify("--tag", "v1.2.3", "--sha", "2" * 40)
        self.assertEqual(result.returncode, 1)
        self.assertIn("changed after the build", result.stderr)

    def test_rejects_an_invalid_tag(self):
        result = self.verify("--tag", "1.2.3", "--sha", self.sha)
        self.assertEqual(result.returncode, 2)
        self.assertIn("Invalid release tag", result.stderr)


if __name__ == "__main__":
    unittest.main()
