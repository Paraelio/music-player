#!/usr/bin/env python3
"""Emit deterministic GitHub Actions cache keys for release dependencies."""

from __future__ import annotations

import argparse
import hashlib
import json
import re
import sys
from pathlib import Path


SAFE_RE = re.compile(r"^[A-Za-z0-9._-]+$")
SCHEMA_VERSION = 1
KEY_NAMES = ("qt", "pip", "ccache", "apt")
# The release workflow installs the default linux desktop archive set (qtbase).
# Change this token when the selected aqt archives or modules change so a
# cached SDK is never reused with a different archive selection.
QT_ARCHIVES = "linux-desktop-gcc_64-base"


class CacheKeyError(Exception):
    """A release input needed for a cache key is missing or invalid."""


def require_platform(value: str, where: str) -> str:
    if SAFE_RE.fullmatch(value) is None:
        raise CacheKeyError(
            f"{where} must contain only letters, digits, dots, dashes or underscores"
        )
    return value


def require_string(value: object, where: str) -> str:
    if not isinstance(value, str) or not value:
        raise CacheKeyError(f"{where} must be a non-empty string")
    return value


def file_digest(paths: list[Path]) -> str:
    hasher = hashlib.sha256()
    for path in paths:
        try:
            data = path.read_bytes()
        except OSError as error:
            raise CacheKeyError(f"reading {path}: {error}") from error
        hasher.update(path.name.encode("utf-8"))
        hasher.update(b"\0")
        hasher.update(data)
        hasher.update(b"\0")
    return hasher.hexdigest()


def cache_keys(repo: Path, platform: str, architecture: str) -> dict[str, str]:
    require_platform(platform, "platform")
    require_platform(architecture, "architecture")
    manifest_path = repo / "release.lock.json"
    try:
        manifest = json.loads(manifest_path.read_text(encoding="utf-8"))
    except (OSError, json.JSONDecodeError) as error:
        raise CacheKeyError(f"reading {manifest_path}: {error}") from error
    if not isinstance(manifest, dict):
        raise CacheKeyError("release.lock.json must be an object")
    toolchain = manifest.get("toolchain")
    if not isinstance(toolchain, dict):
        raise CacheKeyError("release.lock.json has no toolchain object")
    runner = manifest.get("runner")
    if not isinstance(runner, dict):
        raise CacheKeyError("release.lock.json has no runner object")
    qt = require_string(toolchain.get("qt"), "toolchain.qt")
    aqt = require_string(toolchain.get("aqtinstall"), "toolchain.aqtinstall")
    python = require_string(toolchain.get("python"), "toolchain.python")
    image = require_string(runner.get("image"), "runner.image")
    packages = manifest.get("system_packages")
    if (
        not isinstance(packages, list)
        or not packages
        or not all(isinstance(item, str) and item for item in packages)
    ):
        raise CacheKeyError(
            "system_packages must be a non-empty list of non-empty strings"
        )
    require_platform(qt, "toolchain.qt")
    require_platform(aqt, "toolchain.aqtinstall")
    require_platform(python, "toolchain.python")
    require_platform(image, "runner.image")
    toolchain_lock = repo / "release/toolchain-requirements.txt"
    backend_lock = repo / "release/backend-requirements.txt"
    prefix = f"{platform}-{architecture}-{image}-v{SCHEMA_VERSION}"
    package_digest = hashlib.sha256(
        "\n".join(sorted(packages)).encode("utf-8")
    ).hexdigest()[:32]
    return {
        "qt": (
            f"qt-{prefix}-{qt}-{aqt}-{QT_ARCHIVES}-"
            f"{file_digest([toolchain_lock])[:32]}"
        ),
        "pip": (
            f"pip-{prefix}-py{python}-"
            f"{file_digest([toolchain_lock, backend_lock])[:32]}"
        ),
        # The compiler cache is content addressed and only scoped by the build
        # environment. It deliberately excludes the manifest digest so entries
        # survive across releases and unchanged objects can be reused.
        "ccache": f"ccache-{prefix}-qt{qt}",
        # Only the downloaded package archives are cached, keyed by the pinned
        # package list. APT indexes stay mutable and are always refreshed.
        "apt": f"apt-{prefix}-{package_digest}",
    }


def platform_type(value: str) -> str:
    if SAFE_RE.fullmatch(value) is None:
        raise argparse.ArgumentTypeError(
            f"invalid value {value!r}: use letters, digits, dots, dashes or underscores"
        )
    return value


def parse_args(argv: list[str] | None) -> argparse.Namespace:
    parser = argparse.ArgumentParser(
        description="Emit deterministic GitHub Actions cache keys for release dependencies.",
    )
    parser.add_argument("--repo", type=Path, default=Path("."), help="repository checkout")
    parser.add_argument(
        "--platform", required=True, type=platform_type, help="runner OS, for example Linux"
    )
    parser.add_argument(
        "--architecture",
        required=True,
        type=platform_type,
        help="runner architecture, for example X64",
    )
    return parser.parse_args(argv)


def main(argv: list[str] | None = None) -> int:
    args = parse_args(argv)
    try:
        keys = cache_keys(args.repo.resolve(), args.platform, args.architecture)
    except CacheKeyError as error:
        print(f"error: {error}", file=sys.stderr)
        return 1
    for name in KEY_NAMES:
        print(f"{name}={keys[name]}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
