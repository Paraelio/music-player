import json
import os
import subprocess
import sys
import tempfile
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
SCRIPT = ROOT / "scripts/verify_commit_checks.py"
REPOSITORY = "Paraelio/music-player"
SHA = "a" * 40


class CommitChecksTest(unittest.TestCase):
    def setUp(self):
        temporary = tempfile.TemporaryDirectory()
        self.addCleanup(temporary.cleanup)
        self.root = Path(temporary.name)
        self.runs = self.root / "runs.json"
        self.statuses = self.root / "statuses.json"
        self.gh = self.root / "gh"
        self.gh.write_text(
            "#!/bin/sh\n"
            'case "$*" in\n'
            '  *check-runs*) cat "$FAKE_CHECK_RUNS" ;;\n'
            '  *status*) cat "$FAKE_STATUS" ;;\n'
            "  *) echo 'unexpected request' >&2; exit 3 ;;\n"
            "esac\n"
        )
        self.gh.chmod(0o755)
        self.set_response([], [])
        self.env = {
            **os.environ,
            "FAKE_CHECK_RUNS": str(self.runs),
            "FAKE_STATUS": str(self.statuses),
        }

    def set_response(self, runs, statuses):
        self.runs.write_text(json.dumps([{"total_count": len(runs), "check_runs": runs}]))
        self.statuses.write_text(
            json.dumps({"state": "success", "total_count": len(statuses), "statuses": statuses})
        )

    def run_script(self, *arguments):
        return subprocess.run(
            [
                sys.executable,
                str(SCRIPT),
                "--repository",
                REPOSITORY,
                "--sha",
                SHA,
                "--gh",
                str(self.gh),
                "--wait-seconds",
                "0",
                *arguments,
            ],
            check=False,
            capture_output=True,
            text=True,
            timeout=15,
            env=self.env,
        )

    def test_accepts_a_commit_without_checks(self):
        result = self.run_script()
        self.assertEqual(result.returncode, 0, result.stderr)
        self.assertIn("no failing or pending checks", result.stdout)

    def test_accepts_successful_checks_and_statuses(self):
        self.set_response(
            [{"name": "build", "status": "completed", "conclusion": "success", "details_url": ""}],
            [{"context": "lint", "state": "success"}],
        )
        result = self.run_script()
        self.assertEqual(result.returncode, 0, result.stderr)

    def test_rejects_a_failing_check(self):
        self.set_response(
            [{"name": "build", "status": "completed", "conclusion": "failure", "details_url": ""}],
            [],
        )
        result = self.run_script()
        self.assertEqual(result.returncode, 1)
        self.assertIn("build concluded failure", result.stderr)

    def test_rejects_a_failing_status(self):
        self.set_response([], [{"context": "lint", "state": "failure"}])
        result = self.run_script()
        self.assertEqual(result.returncode, 1)
        self.assertIn("lint is failure", result.stderr)

    def test_rejects_a_pending_check_without_waiting(self):
        self.set_response(
            [{"name": "build", "status": "in_progress", "conclusion": None, "details_url": ""}],
            [],
        )
        result = self.run_script()
        self.assertEqual(result.returncode, 1)
        self.assertIn("build is in_progress", result.stderr)

    def test_ignores_the_current_workflow_run(self):
        self.set_response(
            [{
                "name": "Build and release Paraelio Music",
                "status": "in_progress",
                "conclusion": None,
                "details_url": "https://github.com/Paraelio/music-player/actions/runs/123/job/456",
            }],
            [],
        )
        result = self.run_script("--exclude-run-id", "123")
        self.assertEqual(result.returncode, 0, result.stderr)

    def test_reports_api_failures(self):
        self.gh.write_text("#!/bin/sh\necho 'HTTP 403: Resource not accessible' >&2\nexit 1\n")
        result = self.run_script()
        self.assertEqual(result.returncode, 1)
        self.assertIn("GitHub API request failed", result.stderr)


if __name__ == "__main__":
    unittest.main()
