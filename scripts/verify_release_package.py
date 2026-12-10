#!/usr/bin/env python3
"""Verify a packaged release archive independently of its build workspace."""

from __future__ import annotations

import argparse
import hashlib
import json
import os
import re
import shutil
import subprocess
import sys
import tarfile
from pathlib import Path


ARCHIVE_RE = re.compile(r"^paraelio-([0-9]+\.[0-9]+\.[0-9]+)-linux-x86_64\.tar\.gz$")
CHECKSUM_RE = re.compile(r"^([0-9a-f]{64})  (\S+)\n?$")
SHA_RE = re.compile(r"^[0-9a-f]{40}$")
VERSION_RE = re.compile(r"^[0-9]+\.[0-9]+\.[0-9]+$")
BUILD_INFO_LIMIT = 4096

REQUIRED_MEMBERS = {
    "paraelio-linux/install.sh",
    "paraelio-linux/build-info.json",
    "paraelio-linux/bin/paraelio",
    "paraelio-linux/bin/paraelio-updater",
    "paraelio-linux/bin/paraelio-runtime/muse-backend",
    "paraelio-linux/bin/paraelio-runtime/LICENSE",
    "paraelio-linux/share/licenses/paraelio/LICENSE",
    "paraelio-linux/share/licenses/paraelio/ARTWORK.md",
    "paraelio-linux/share/paraelio/paraelio.desktop",
    "paraelio-linux/share/paraelio/paraelio.png",
}
EXECUTABLES = {
    "install.sh",
    "bin/paraelio",
    "bin/paraelio-updater",
    "bin/paraelio-runtime/muse-backend",
}
RUNTIME_VARIABLES = ("CMAKE_PREFIX_PATH", "LD_LIBRARY_PATH", "QT_PLUGIN_PATH", "QML_IMPORT_PATH")


class VerificationError(Exception):
    """The package does not satisfy the release contract."""


def require(condition: bool, message: str) -> None:
    if not condition:
        raise VerificationError(message)


def repository_version(repo: Path) -> str:
    try:
        cmake = (repo / "CMakeLists.txt").read_text(encoding="utf-8")
    except OSError as error:
        raise VerificationError(f"reading CMakeLists.txt: {error}") from error
    match = re.search(
        r"project\s*\(\s*Paraelio\s+VERSION\s+([0-9]+\.[0-9]+\.[0-9]+)\b",
        cmake,
    )
    require(match is not None, "CMakeLists.txt does not declare the Paraelio version")
    return match.group(1)


def sha256(path: Path) -> str:
    digest = hashlib.sha256()
    with path.open("rb") as handle:
        for block in iter(lambda: handle.read(1024 * 1024), b""):
            digest.update(block)
    return digest.hexdigest()


def validate_checksum(archive: Path) -> None:
    checksum_path = Path(f"{archive}.sha256")
    require(checksum_path.is_file(), f"missing checksum file: {checksum_path.name}")
    try:
        text = checksum_path.read_text(encoding="utf-8")
    except OSError as error:
        raise VerificationError(f"reading {checksum_path.name}: {error}") from error
    match = CHECKSUM_RE.fullmatch(text)
    require(match is not None, f"malformed checksum file: {checksum_path.name}")
    digest, name = match.groups()
    require(name == archive.name, f"checksum covers {name}, expected {archive.name}")
    actual = sha256(archive)
    require(actual == digest, f"archive SHA-256 is {actual}, expected {digest}")


def validate_members(archive: Path) -> None:
    try:
        with tarfile.open(archive, "r:gz") as package:
            members = package.getmembers()
    except (OSError, tarfile.TarError) as error:
        raise VerificationError(f"reading {archive.name}: {error}") from error
    names = set()
    for member in members:
        name = member.name
        require(not name.startswith("/"), f"archive member has an absolute path: {name}")
        require(".." not in Path(name).parts, f"archive member escapes the package: {name}")
        require(
            name == "paraelio-linux" or name.startswith("paraelio-linux/"),
            f"unexpected top-level archive member: {name}",
        )
        require(not member.issym(), f"archive member is a symbolic link: {name}")
        require(not member.islnk(), f"archive member is a hard link: {name}")
        require(name not in names, f"archive member is duplicated: {name}")
        names.add(name)
    missing = sorted(REQUIRED_MEMBERS - names)
    require(not missing, f"archive is missing: {', '.join(missing)}")


def extract(archive: Path, destination: Path) -> Path:
    require(not destination.exists() or not any(destination.iterdir()),
            f"extraction directory is not empty: {destination}")
    destination.mkdir(parents=True, exist_ok=True)
    try:
        with tarfile.open(archive, "r:gz") as package:
            package.extractall(destination, filter="data")
    except (OSError, tarfile.TarError) as error:
        raise VerificationError(f"extracting {archive.name}: {error}") from error
    root = destination / "paraelio-linux"
    require(root.is_dir(), "archive does not contain paraelio-linux/")
    return root


def validate_build_info(root: Path, version: str) -> dict:
    path = root / "build-info.json"
    require(path.is_file(), "archive has no build-info.json")
    require(path.stat().st_size <= BUILD_INFO_LIMIT,
            f"build-info.json exceeds {BUILD_INFO_LIMIT} bytes")
    try:
        info = json.loads(path.read_text(encoding="utf-8"))
    except (OSError, json.JSONDecodeError) as error:
        raise VerificationError(f"reading build-info.json: {error}") from error
    require(isinstance(info, dict), "build-info.json must be an object")

    application = info.get("paraelio")
    require(isinstance(application, dict), "build-info.json has no paraelio object")
    require(application.get("version") == version,
            f"build-info.json records Paraelio {application.get('version')}, expected {version}")
    require(isinstance(application.get("sha"), str) and SHA_RE.fullmatch(application["sha"]),
            "build-info.json has no valid paraelio.sha")

    backend = info.get("paraelio_backend")
    require(isinstance(backend, dict), "build-info.json has no paraelio_backend object")
    require(isinstance(backend.get("sha"), str) and SHA_RE.fullmatch(backend["sha"]),
            "build-info.json has no valid paraelio_backend.sha")
    require(isinstance(backend.get("version"), str) and backend["version"],
            "build-info.json has no paraelio_backend.version")
    require(info.get("muse_backend") == backend,
            "build-info.json has incompatible legacy backend metadata")

    manifest = info.get("release_lock")
    require(isinstance(manifest, dict), "build-info.json has no release_lock object")
    locked = manifest.get("backend")
    require(isinstance(locked, dict), "build-info.json has no release_lock.backend object")
    require(locked.get("commit") == backend["sha"],
            "build-info.json backend SHA does not match release_lock.backend.commit")

    environment = info.get("build_environment")
    require(isinstance(environment, dict), "build-info.json has no build_environment object")
    packages = environment.get("system_packages")
    require(isinstance(packages, dict) and packages,
            "build-info.json has no recorded system packages")
    require(isinstance(environment.get("runner_image"), str) and environment["runner_image"],
            "build-info.json has no recorded runner image")
    return info


def within(path: Path, parent: Path) -> bool:
    try:
        path.resolve().relative_to(parent.resolve())
        return True
    except ValueError:
        return False


def validate_runtime_environment(workspace: Path | None) -> None:
    for variable in RUNTIME_VARIABLES:
        for entry in os.environ.get(variable, "").split(":"):
            if not entry:
                continue
            path = Path(entry)
            if workspace is not None and within(path, workspace):
                raise VerificationError(
                    f"{variable} inherits the build workspace: {entry}"
                )
            require("/build/" not in str(path), f"{variable} points at a build directory: {entry}")


def resolved_libraries(output: str) -> list[str]:
    libraries = []
    for line in output.splitlines():
        line = line.strip()
        if "=>" in line:
            target = line.split("=>", 1)[1].strip().split(" ", 1)[0]
        elif line.startswith("/"):
            target = line.split(" ", 1)[0]
        else:
            continue
        if target and target != "not found":
            libraries.append(target)
    return libraries


def run_tool(arguments: list[str], name: str) -> str:
    environment = dict(os.environ)
    environment["LC_ALL"] = "C"
    try:
        result = subprocess.run(
            arguments,
            check=False,
            capture_output=True,
            text=True,
            timeout=60,
            env=environment,
        )
    except (OSError, subprocess.TimeoutExpired) as error:
        raise VerificationError(f"running {name}: {error}") from error
    require(result.returncode == 0, f"{name} failed: {result.stderr.strip()}")
    return result.stdout


def runtime_search_paths(output: str) -> list[str]:
    paths = []
    for line in output.splitlines():
        if "(RPATH)" not in line and "(RUNPATH)" not in line:
            continue
        start = line.find("[")
        end = line.rfind("]")
        if start == -1 or end <= start:
            continue
        paths.append(line[start + 1:end])
    return paths


def validate_binary(path: Path, workspace: Path | None) -> None:
    require(path.is_file(), f"missing packaged executable: {path}")
    require(os.access(path, os.X_OK), f"packaged file is not executable: {path}")

    libraries = run_tool(["ldd", str(path)], f"ldd for {path.name}")
    require("not found" not in libraries, f"{path.name} has unresolved shared libraries")
    for library in resolved_libraries(libraries):
        if workspace is not None:
            require(not within(Path(library), workspace),
                    f"{path.name} resolves {library} from the build workspace")

    for search_path in runtime_search_paths(
        run_tool(["readelf", "-d", str(path)], f"readelf for {path.name}")
    ):
        require("/build/" not in search_path,
                f"{path.name} has a build-directory runtime search path: {search_path}")
        if workspace is not None:
            for entry in search_path.split(":"):
                entry = entry.replace("$ORIGIN", str(path.parent))
                require(not within(Path(entry), workspace),
                        f"{path.name} has a build-workspace runtime search path: {search_path}")


def run_version(path: Path, expected: str, timeout: int = 60) -> None:
    environment = dict(os.environ)
    environment.pop("CMAKE_PREFIX_PATH", None)
    environment["LC_ALL"] = "C"
    environment["QT_QPA_PLATFORM"] = "offscreen"
    environment["QT_QUICK_BACKEND"] = "software"
    try:
        result = subprocess.run(
            [str(path), "--version"],
            check=False,
            capture_output=True,
            text=True,
            timeout=timeout,
            env=environment,
        )
    except (OSError, subprocess.TimeoutExpired) as error:
        raise VerificationError(f"running {path.name} --version: {error}") from error
    require(result.returncode == 0,
            f"{path.name} --version failed with exit code {result.returncode}")
    output = f"{result.stdout}\n{result.stderr}".strip()
    require(re.search(rf"(?m)^{expected}$", output) is not None,
            f"{path.name} --version returned unexpected output: {output.splitlines()[0] if output else ''}")


def verify(args: argparse.Namespace) -> None:
    archive = args.archive.resolve()
    require(archive.is_file(), f"release archive does not exist: {archive}")
    match = ARCHIVE_RE.fullmatch(archive.name)
    require(match is not None,
            f"unexpected release archive name: {archive.name}")
    version = args.version or repository_version(args.repo.resolve())
    require(VERSION_RE.fullmatch(version) is not None, f"invalid release version: {version}")
    require(match.group(1) == version,
            f"archive name records version {match.group(1)}, expected {version}")

    validate_checksum(archive)
    validate_members(archive)
    root = extract(archive, args.extract_dir.resolve())
    info = validate_build_info(root, version)

    for relative in EXECUTABLES:
        require(os.access(root / relative, os.X_OK),
                f"packaged file is not executable: {relative}")

    if args.skip_runtime:
        print(f"Release package verified (static only): Paraelio {version}.")
        return

    validate_runtime_environment(args.workspace)
    for relative in ("bin/paraelio", "bin/paraelio-updater", "bin/paraelio-runtime/muse-backend"):
        validate_binary(root / relative, args.workspace)
    run_version(root / "bin/paraelio", rf"Paraelio {re.escape(version)}")
    run_version(
        root / "bin/paraelio-runtime/muse-backend",
        f"muse-backend, version {re.escape(info['paraelio_backend']['version'])}",
    )
    backend = info["paraelio_backend"]["sha"]
    print(f"Release package verified: Paraelio {version}, backend {backend}.")


def parse_args(argv: list[str] | None) -> argparse.Namespace:
    parser = argparse.ArgumentParser(
        description="Verify a packaged Paraelio Music release archive.",
    )
    parser.add_argument("--archive", type=Path, required=True, help="release .tar.gz")
    parser.add_argument("--repo", type=Path, default=Path("."), help="source checkout")
    parser.add_argument("--version", help="expected version (default: from CMakeLists.txt)")
    parser.add_argument("--extract-dir", type=Path, required=True, help="empty extraction directory")
    parser.add_argument("--workspace", type=Path, help="build workspace that must not be referenced")
    parser.add_argument(
        "--skip-runtime",
        action="store_true",
        help="skip shared-library and executable checks",
    )
    return parser.parse_args(argv)


def main(argv: list[str] | None = None) -> int:
    args = parse_args(argv)
    try:
        verify(args)
    except VerificationError as error:
        print(f"error: {error}", file=sys.stderr)
        return 1
    return 0


if __name__ == "__main__":
    sys.exit(main())
