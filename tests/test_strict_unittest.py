import subprocess
import sys
import tempfile
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
SCRIPT = ROOT / "tests/strict_unittest.py"


class StrictUnittestTest(unittest.TestCase):
    def setUp(self):
        temporary = tempfile.TemporaryDirectory()
        self.addCleanup(temporary.cleanup)
        self.root = Path(temporary.name)

    def run_suite(self, source, pattern="test_sample.py"):
        (self.root / pattern).write_text(source)
        return subprocess.run(
            [
                sys.executable,
                str(SCRIPT),
                "--start-directory",
                str(self.root),
                "--pattern",
                pattern,
                "--verbosity",
                "0",
            ],
            check=False,
            capture_output=True,
            text=True,
            timeout=30,
        )

    def test_accepts_a_suite_without_skips(self):
        result = self.run_suite(
            "import unittest\n"
            "class Sample(unittest.TestCase):\n"
            "    def test_ok(self):\n"
            "        self.assertTrue(True)\n"
        )
        self.assertEqual(result.returncode, 0, result.stderr)

    def test_rejects_a_skipped_test(self):
        result = self.run_suite(
            "import unittest\n"
            "class Sample(unittest.TestCase):\n"
            "    @unittest.skip('not run')\n"
            "    def test_skipped(self):\n"
            "        pass\n"
        )
        self.assertEqual(result.returncode, 1)
        self.assertIn("1 test(s) were skipped", result.stderr)

    def test_rejects_a_failing_test(self):
        result = self.run_suite(
            "import unittest\n"
            "class Sample(unittest.TestCase):\n"
            "    def test_failure(self):\n"
            "        self.fail('failure')\n"
        )
        self.assertEqual(result.returncode, 1)
        self.assertIn("FAILED", result.stderr)


if __name__ == "__main__":
    unittest.main()
