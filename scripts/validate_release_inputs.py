#!/usr/bin/env python3
"""Validate the pinned inputs used to build and publish a release."""

from __future__ import annotations

import argparse
import json
import os
import platform
import re
import shutil
import subprocess
import sys
from pathlib import Path


SHA_RE = re.compile(r"^[0-9a-f]{40}$")
REPOSITORY_RE = re.compile(r"^[A-Za-z0-9_.-]+/[A-Za-z0-9_.-]+$")
VERSION_RE = re.compile(r"^[0-9]+\.[0-9]+\.[0-9]+$")
TOOL_VERSION_RE = re.compile(r"^[0-9]+(?:\.[0-9]+)+$")
PIN_RE = re.compile(r"^[A-Za-z0-9][A-Za-z0-9_.-]*(?:\[[^\]]+\])?==[^\s;]+(?:\s*;.*)?$")
HASH_RE = re.compile(r"--hash=sha256:([0-9a-f]{64})")

MANIFEST_KEYS = {
    "schema_version",
    "repository",
    "target",
    "backend",
    "toolchain",
    "runner",
    "python_locks",
    "verification",
    "system_packages",
}
BACKEND_KEYS = {"repository", "commit"}
TOOLCHAIN_KEYS = {
    "python",
    "qt",
    "aqtinstall",
    "cmake",
    "ninja",
    "gcc",
    "tar",
    "jq",
}
RUNNER_KEYS = {"label", "image", "os"}
LOCK_KEYS = {"toolchain", "backend"}
VERIFICATION_KEYS = {"legacy_version"}


class ValidationError(Exception):
    """A release input is missing or inconsistent."""


def require(condition: bool, message: str) -> None:
    if not condition:
        raise ValidationError(message)


def read_text(path: Path, description: str) -> str:
    try:
        return path.read_text(encoding="utf-8")
    except OSError as error:
        raise ValidationError(f"reading {description} ({path}): {error}") from error


def read_json(path: Path) -> object:
    text = read_text(path, "the release manifest")
    try:
        return json.loads(text)
    except json.JSONDecodeError as error:
        raise ValidationError(f"parsing {path}: {error}") from error


def require_object(value: object, where: str) -> dict:
    require(isinstance(value, dict), f"{where} must be an object")
    return value


def require_keys(value: dict, expected: set[str], where: str) -> None:
    missing = expected - value.keys()
    unknown = value.keys() - expected
    require(not missing, f"{where} is missing: {', '.join(sorted(missing))}")
    require(not unknown, f"{where} has unknown keys: {', '.join(sorted(unknown))}")


def require_string(value: object, where: str) -> str:
    require(isinstance(value, str) and value.strip() == value and value,
            f"{where} must be a non-empty string without surrounding whitespace")
    return value


def require_version(value: object, where: str) -> str:
    version = require_string(value, where)
    require(VERSION_RE.fullmatch(version) is not None,
            f"{where} must be a MAJOR.MINOR.PATCH version")
    return version


def require_tool_version(value: object, where: str) -> str:
    version = require_string(value, where)
    require(TOOL_VERSION_RE.fullmatch(version) is not None,
            f"{where} must be a numeric version")
    return version


def logical_requirement_lines(text: str) -> list[str]:
    lines = []
    current = ""
    for line in text.splitlines():
        stripped = line.strip()
        if not stripped or stripped.startswith("#"):
            continue
        if stripped.endswith("\\"):
            current += stripped[:-1].strip() + " "
            continue
        current += stripped
        if current:
            lines.append(current.strip())
        current = ""
    if current:
        lines.append(current.strip())
    return lines


def validate_lock_file(path: Path, where: str) -> str:
    text = read_text(path, where)
    lines = logical_requirement_lines(text)
    require(lines, f"{where} has no pinned requirements")
    for line in lines:
        require("--hash=sha256:" in line, f"{where} has an unhashed requirement: {line}")
        hashes = HASH_RE.findall(line)
        require(hashes, f"{where} has an invalid SHA-256 hash: {line}")
        requirement = line.split("--hash=", 1)[0].strip()
        require(PIN_RE.fullmatch(requirement) is not None,
                f"{where} has an unpinned requirement: {requirement}")
    return text


def validate_manifest(manifest: object, repo: Path) -> None:
    manifest = require_object(manifest, "the release manifest")
    require_keys(manifest, MANIFEST_KEYS, "the release manifest")
    require(manifest["schema_version"] == 1, "schema_version must be 1")
    require_string(manifest["repository"], "repository")
    require(REPOSITORY_RE.fullmatch(manifest["repository"]) is not None,
            "repository must be OWNER/NAME")
    require(manifest["target"] == "linux-x86_64",
            "target must be linux-x86_64")

    backend = require_object(manifest["backend"], "backend")
    require_keys(backend, BACKEND_KEYS, "backend")
    require_string(backend["repository"], "backend.repository")
    require(REPOSITORY_RE.fullmatch(backend["repository"]) is not None,
            "backend.repository must be OWNER/NAME")
    require_string(backend["commit"], "backend.commit")
    require(SHA_RE.fullmatch(backend["commit"]) is not None,
            "backend.commit must be an immutable 40-character commit SHA, not a branch or tag")

    toolchain = require_object(manifest["toolchain"], "toolchain")
    require_keys(toolchain, TOOLCHAIN_KEYS, "toolchain")
    for name in sorted(TOOLCHAIN_KEYS):
        require_string(toolchain[name], f"toolchain.{name}")
    require_version(toolchain["python"], "toolchain.python")
    require_version(toolchain["qt"], "toolchain.qt")
    require_version(toolchain["aqtinstall"], "toolchain.aqtinstall")
    for name in ("cmake", "ninja", "gcc", "tar", "jq"):
        require_tool_version(toolchain[name], f"toolchain.{name}")

    runner = require_object(manifest["runner"], "runner")
    require_keys(runner, RUNNER_KEYS, "runner")
    for name in sorted(RUNNER_KEYS):
        require_string(runner[name], f"runner.{name}")
    require(runner["label"] == "ubuntu-24.04", "runner.label must be ubuntu-24.04")

    locks = require_object(manifest["python_locks"], "python_locks")
    require_keys(locks, LOCK_KEYS, "python_locks")
    lock_texts = {}
    repo_root = repo.resolve()
    for name in sorted(LOCK_KEYS):
        relative = require_string(locks[name], f"python_locks.{name}")
        path = (repo / relative).resolve()
        require(repo_root == path or repo_root in path.parents,
                f"python_locks.{name} escapes the repository: {relative}")
        lock_texts[name] = validate_lock_file(path, f"python_locks.{name}")

    aqtinstall = re.escape(toolchain["aqtinstall"])
    require(re.search(rf"(?m)^aqtinstall=={aqtinstall}", lock_texts["toolchain"]) is not None,
            "python_locks.toolchain must pin toolchain.aqtinstall")

    verification = require_object(manifest["verification"], "verification")
    require_keys(verification, VERIFICATION_KEYS, "verification")
    require_version(verification["legacy_version"], "verification.legacy_version")

    packages = manifest["system_packages"]
    require(isinstance(packages, list) and packages, "system_packages must be a non-empty list")
    require(all(isinstance(package, str) and package for package in packages),
            "system_packages must contain non-empty strings")
    require(len(set(packages)) == len(packages), "system_packages must not contain duplicates")


def repository_version(repo: Path) -> str:
    cmake = read_text(repo / "CMakeLists.txt", "CMakeLists.txt")
    match = re.search(
        r"project\s*\(\s*Paraelio\s+VERSION\s+([0-9]+\.[0-9]+\.[0-9]+)\b",
        cmake,
    )
    require(match is not None, "CMakeLists.txt does not declare the Paraelio version")
    return match.group(1)


def validate_changelog(repo: Path, version: str) -> None:
    changelog = read_text(repo / "CHANGELOG.md", "CHANGELOG.md")
    heading = f"## [{version}]"
    found = False
    has_content = False
    for line in changelog.splitlines():
        if line == heading:
            found = True
            continue
        if found and line.startswith("## ["):
            break
        if found and line.strip():
            has_content = True
    require(found, f"CHANGELOG.md has no {heading} section")
    require(has_content, f"CHANGELOG.md has an empty {heading} section")


def validate_repository(repo: Path, tag: str | None) -> str:
    require(repo.is_dir(), f"repository directory does not exist: {repo}")
    version = repository_version(repo)
    validate_changelog(repo, version)
    if tag:
        require(VERSION_RE.fullmatch(tag[1:]) is not None and tag.startswith("v"),
                f"release tag is not vMAJOR.MINOR.PATCH: {tag}")
        require(tag == f"v{version}",
                f"release tag {tag} does not match Paraelio version {version}")
    return version


def command_output(command: list[str], name: str) -> str:
    try:
        result = subprocess.run(
            command,
            check=False,
            capture_output=True,
            text=True,
            timeout=30,
        )
    except (OSError, subprocess.TimeoutExpired) as error:
        raise ValidationError(f"running {name}: {error}") from error
    require(result.returncode == 0,
            f"{name} failed with exit code {result.returncode}: {result.stderr.strip()}")
    return result.stdout + result.stderr


def contains_version(output: str, expected: str) -> bool:
    return re.search(rf"(?<![\d.]){re.escape(expected)}(?![\d.])", output) is not None


def validate_runtime(manifest: dict) -> None:
    toolchain = manifest["toolchain"]
    require(platform.system() == "Linux" and platform.machine() == "x86_64",
            "release builds require Linux x86_64")
    require(platform.python_version() == toolchain["python"],
            f"Python {toolchain['python']} is required, found {platform.python_version()}")

    for name, command in (
        ("cmake", ["cmake", "--version"]),
        ("ninja", ["ninja", "--version"]),
        ("gcc", ["gcc", "--version"]),
        ("tar", ["tar", "--version"]),
        ("jq", ["jq", "--version"]),
    ):
        output = command_output(command, name)
        require(contains_version(output, toolchain[name]),
                f"{name} {toolchain[name]} is required, found: {output.splitlines()[0]}")

    image = os.environ.get("ImageVersion")
    if os.environ.get("GITHUB_ACTIONS") == "true":
        require(image is not None, "ImageVersion is required on GitHub Actions")
    if image is not None:
        require(image == manifest["runner"]["image"],
                f"runner image {manifest['runner']['image']} is required, found {image}")

    dpkg = shutil.which("dpkg-query")
    if dpkg is None:
        require(os.environ.get("GITHUB_ACTIONS") != "true",
                "dpkg-query is required on GitHub Actions")
        return
    for package in manifest["system_packages"]:
        try:
            result = subprocess.run(
                [dpkg, "-W", "-f=${Status}", package],
                check=False,
                capture_output=True,
                text=True,
                timeout=30,
            )
        except (OSError, subprocess.TimeoutExpired) as error:
            raise ValidationError(f"checking package {package}: {error}") from error
        require(result.returncode == 0 and "install ok installed" in result.stdout,
                f"required system package is not installed: {package}")


def parse_args(argv: list[str] | None) -> argparse.Namespace:
    parser = argparse.ArgumentParser(
        description="Validate release.lock.json and the exact release inputs.",
    )
    parser.add_argument("--repo", default=".", help="repository directory (default: .)")
    parser.add_argument("--manifest", help="manifest path (default: REPO/release.lock.json)")
    parser.add_argument("--tag", help="release tag that must match the application version")
    parser.add_argument(
        "--runtime",
        action="store_true",
        help="also validate the installed toolchain, runner image and system packages",
    )
    return parser.parse_args(argv)


def main(argv: list[str] | None = None) -> int:
    args = parse_args(argv)
    repo = Path(args.repo).resolve()
    manifest_path = Path(args.manifest) if args.manifest else repo / "release.lock.json"
    if not manifest_path.is_absolute():
        manifest_path = repo / manifest_path
    try:
        manifest = read_json(manifest_path)
        validate_manifest(manifest, repo)
        version = validate_repository(repo, args.tag)
        if args.runtime:
            validate_runtime(manifest)
    except ValidationError as error:
        print(f"error: {error}", file=sys.stderr)
        return 1
    backend = manifest["backend"]
    print(
        f"Release inputs valid: Paraelio {version}, "
        f"backend {backend['repository']}@{backend['commit']}, "
        f"target {manifest['target']}."
    )
    return 0


if __name__ == "__main__":
    sys.exit(main())
