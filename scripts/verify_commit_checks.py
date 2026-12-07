#!/usr/bin/env python3
"""Reject a release commit with failing or pending CI checks."""

from __future__ import annotations

import argparse
import json
import subprocess
import sys
import time


ACCEPTED_CONCLUSIONS = {"success", "neutral", "skipped"}
ACCEPTED_STATUSES = {"success"}


class ChecksError(Exception):
    """A check could not be retrieved or is not acceptable."""


def run_gh(gh: str, arguments: list[str]) -> str:
    try:
        result = subprocess.run(
            [gh, *arguments],
            check=False,
            capture_output=True,
            text=True,
            timeout=60,
        )
    except (OSError, subprocess.TimeoutExpired) as error:
        raise ChecksError(f"running {gh}: {error}") from error
    if result.returncode != 0:
        message = result.stderr.strip().splitlines()
        detail = message[-1] if message else f"exit code {result.returncode}"
        raise ChecksError(f"GitHub API request failed: {detail}")
    return result.stdout


def api_pages(gh: str, path: str) -> list[dict]:
    output = run_gh(gh, ["api", "--paginate", "--slurp", path])
    try:
        data = json.loads(output or "[]")
    except json.JSONDecodeError as error:
        raise ChecksError(f"invalid GitHub API response for {path}: {error}") from error
    pages = data if isinstance(data, list) else [data]
    if not all(isinstance(page, dict) for page in pages):
        raise ChecksError(f"unexpected GitHub API response for {path}")
    return pages


def api_object(gh: str, path: str) -> dict:
    output = run_gh(gh, ["api", path])
    try:
        data = json.loads(output or "{}")
    except json.JSONDecodeError as error:
        raise ChecksError(f"invalid GitHub API response for {path}: {error}") from error
    if not isinstance(data, dict):
        raise ChecksError(f"unexpected GitHub API response for {path}")
    return data


def label(value: object) -> str:
    text = str(value).replace("\n", " ").replace("\r", " ")
    return text[:120]


def check_runs(gh: str, repository: str, sha: str, exclude_run_id: str | None) -> list[dict]:
    path = f"repos/{repository}/commits/{sha}/check-runs?per_page=100"
    runs = []
    for page in api_pages(gh, path):
        runs.extend(page.get("check_runs", []))
    if exclude_run_id:
        marker = f"/actions/runs/{exclude_run_id}"
        runs = [
            run for run in runs
            if marker not in str(run.get("details_url", ""))
            and marker not in str(run.get("html_url", ""))
        ]
    return runs


def commit_statuses(gh: str, repository: str, sha: str) -> list[dict]:
    data = api_object(gh, f"repos/{repository}/commits/{sha}/status?per_page=100")
    statuses = data.get("statuses", [])
    if not isinstance(statuses, list):
        raise ChecksError("unexpected GitHub API commit status response")
    return statuses


def evaluate(runs: list[dict], statuses: list[dict]) -> tuple[list[str], list[str]]:
    failures = []
    pending = []
    for run in runs:
        name = label(run.get("name", "unnamed check"))
        if run.get("status") != "completed":
            pending.append(f"{name} is {label(run.get('status', 'unknown'))}")
            continue
        conclusion = run.get("conclusion")
        if conclusion not in ACCEPTED_CONCLUSIONS:
            failures.append(f"{name} concluded {label(conclusion or 'unknown')}")
    for status in statuses:
        name = label(status.get("context", "unnamed status"))
        state = status.get("state")
        if state == "pending":
            pending.append(f"{name} is pending")
        elif state not in ACCEPTED_STATUSES:
            failures.append(f"{name} is {label(state or 'unknown')}")
    return failures, pending


def verify(args: argparse.Namespace) -> int:
    deadline = time.monotonic() + args.wait_seconds
    interval = max(args.interval_seconds, 1)
    while True:
        runs = check_runs(args.gh, args.repository, args.sha, args.exclude_run_id)
        statuses = commit_statuses(args.gh, args.repository, args.sha)
        failures, pending = evaluate(runs, statuses)
        if failures:
            for failure in failures:
                print(f"error: {failure}", file=sys.stderr)
            return 1
        if not pending:
            print(
                f"Release commit {args.sha} has no failing or pending checks "
                f"({len(runs)} check runs, {len(statuses)} statuses)."
            )
            return 0
        remaining = deadline - time.monotonic()
        if remaining <= 0:
            for item in pending:
                print(f"error: {item}", file=sys.stderr)
            print(
                f"error: checks did not complete within {args.wait_seconds} seconds",
                file=sys.stderr,
            )
            return 1
        for item in pending:
            print(f"waiting: {item}")
        time.sleep(min(interval, remaining))


def parse_args(argv: list[str] | None) -> argparse.Namespace:
    parser = argparse.ArgumentParser(
        description="Reject a release commit with failing or pending CI checks.",
    )
    parser.add_argument("--repository", required=True, help="OWNER/NAME of the checked repository")
    parser.add_argument("--sha", required=True, help="exact commit SHA to verify")
    parser.add_argument("--gh", default="gh", help="GitHub CLI executable (default: gh)")
    parser.add_argument(
        "--wait-seconds",
        type=int,
        default=0,
        help="how long to wait for pending checks before failing (default: 0)",
    )
    parser.add_argument(
        "--interval-seconds",
        type=int,
        default=15,
        help="delay between check queries while waiting (default: 15)",
    )
    parser.add_argument(
        "--exclude-run-id",
        help="workflow run ID whose own check runs must be ignored",
    )
    args = parser.parse_args(argv)
    if args.wait_seconds < 0:
        parser.error("--wait-seconds must not be negative")
    return args


def main(argv: list[str] | None = None) -> int:
    args = parse_args(argv)
    try:
        return verify(args)
    except ChecksError as error:
        print(f"error: {error}", file=sys.stderr)
        return 1


if __name__ == "__main__":
    sys.exit(main())
