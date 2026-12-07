import os
import subprocess
import sys
import tempfile
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
SCRIPT = ROOT / "scripts/retry.sh"


class RetryTest(unittest.TestCase):
    def setUp(self):
        temporary = tempfile.TemporaryDirectory()
        self.addCleanup(temporary.cleanup)
        self.root = Path(temporary.name)
        self.counter = self.root / "count"
        self.command = self.root / "flaky"
        self.command.write_text(
            "#!/bin/sh\n"
            'count=$(cat "$1" 2>/dev/null || echo 0)\n'
            "count=$((count + 1))\n"
            'echo "$count" > "$1"\n'
            'if [ "$count" -lt "$2" ]; then exit 5; fi\n'
        )
        self.command.chmod(0o755)

    def run_script(self, *arguments):
        return subprocess.run(
            [str(SCRIPT), "--attempts", "3", "--delay", "0", *arguments],
            check=False,
            capture_output=True,
            text=True,
            timeout=30,
        )

    def attempts(self):
        return int(self.counter.read_text())

    def test_succeeds_on_the_first_attempt(self):
        result = self.run_script(str(self.command), str(self.counter), "1")
        self.assertEqual(result.returncode, 0, result.stderr)
        self.assertEqual(self.attempts(), 1)

    def test_retries_until_the_command_succeeds(self):
        result = self.run_script(str(self.command), str(self.counter), "3")
        self.assertEqual(result.returncode, 0, result.stderr)
        self.assertEqual(self.attempts(), 3)
        self.assertIn("Attempt 2/3 failed with status 5", result.stderr)

    def test_reports_the_last_failure_after_the_limit(self):
        result = self.run_script(
            "--attempts", "2", str(self.command), str(self.counter), "99"
        )
        self.assertEqual(result.returncode, 5)
        self.assertEqual(self.attempts(), 2)
        self.assertIn("Command failed after 2 attempt(s)", result.stderr)

    def test_uses_the_attempt_environment_default(self):
        result = subprocess.run(
            [str(SCRIPT), "--delay", "0", str(self.command), str(self.counter), "99"],
            check=False,
            capture_output=True,
            text=True,
            timeout=30,
            env={**os.environ, "RELEASE_RETRY_ATTEMPTS": "1"},
        )
        self.assertEqual(result.returncode, 5)
        self.assertEqual(self.attempts(), 1)

    def test_times_out_a_slow_attempt(self):
        result = self.run_script(
            "--timeout", "1", sys.executable, "-c", "import time; time.sleep(5)"
        )
        self.assertEqual(result.returncode, 124)
        self.assertIn("Command failed after 3 attempt(s)", result.stderr)

    def test_rejects_a_negative_timeout(self):
        result = self.run_script("--timeout", "-1", "true")
        self.assertEqual(result.returncode, 2)
        self.assertIn("--timeout must be a non-negative integer", result.stderr)

    def test_rejects_zero_attempts(self):
        result = self.run_script("--attempts", "0", "true")
        self.assertEqual(result.returncode, 2)
        self.assertIn("--attempts must be a positive integer", result.stderr)

    def test_rejects_a_missing_command(self):
        result = subprocess.run(
            [str(SCRIPT), "--attempts", "1", "--delay", "0"],
            check=False,
            capture_output=True,
            text=True,
            timeout=30,
        )
        self.assertEqual(result.returncode, 2)
        self.assertIn("Usage:", result.stderr)


if __name__ == "__main__":
    unittest.main()
