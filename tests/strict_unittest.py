#!/usr/bin/env python3
"""Run a unittest suite and fail when any test is skipped."""

from __future__ import annotations

import argparse
import sys
import unittest
from pathlib import Path


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(
        description="Run a unittest discovery suite without permitting skips.",
    )
    parser.add_argument("--start-directory", default="tests")
    parser.add_argument("--pattern", default="test_*.py")
    parser.add_argument("--top-level-directory")
    parser.add_argument("--verbosity", type=int, default=2)
    args = parser.parse_args(argv)

    start = Path(args.start_directory)
    if not start.is_dir():
        print(f"error: test directory does not exist: {start}", file=sys.stderr)
        return 2
    suite = unittest.defaultTestLoader.discover(
        str(start),
        pattern=args.pattern,
        top_level_dir=args.top_level_directory,
    )
    result = unittest.TextTestRunner(verbosity=args.verbosity).run(suite)
    if not result.wasSuccessful():
        return 1
    if result.skipped:
        print(
            f"error: {len(result.skipped)} test(s) were skipped; "
            "this suite requires every test to run.",
            file=sys.stderr,
        )
        return 1
    return 0


if __name__ == "__main__":
    sys.exit(main())
