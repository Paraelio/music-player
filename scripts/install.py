#!/usr/bin/env python3

import os
from pathlib import Path
import subprocess
import sys
import tempfile


USAGE = """Usage: install.py (--local | --global) [--build-dir PATH] [--check]
       install.py --help

  --local           Use $HOME/.local/bin
  --global          Use /usr/local/bin
  --build-dir PATH  Use a packaged build (default: build/package in the checkout)
  --check           Verify the installed files and versions without using the build"""

RUNTIME = Path("paraelio-runtime")
BACKEND = RUNTIME / "paraelio-backend"
LICENSE = RUNTIME / "LICENSE"


def validate_cache(build_dir):
    cache = build_dir / "CMakeCache.txt"
    entries = {}
    if not os.path.isfile(cache):
        raise RuntimeError(f"reading the build cache: {cache}")
    try:
        with cache.open("rb") as stream:
            for line in stream:
                entry, separator, value = line.rstrip(b"\n").partition(b"=")
                key, type_separator, _ = entry.partition(b":")
                if separator and type_separator and key in (
                    b"CMAKE_PROJECT_NAME", b"PARAELIO_BACKEND_DIR", b"CMAKE_INSTALL_BINDIR"
                ):
                    entries[key] = value
    except OSError as error:
        raise RuntimeError(f"reading the build cache: {cache}: {error}") from error

    if (
        entries.get(b"CMAKE_PROJECT_NAME") != b"Paraelio"
        or not entries.get(b"PARAELIO_BACKEND_DIR")
        or entries.get(b"CMAKE_INSTALL_BINDIR") != b"bin"
    ):
        raise RuntimeError(
            f"validating {cache}: expected a Paraelio Music build with "
            "PARAELIO_BACKEND_DIR set and CMAKE_INSTALL_BINDIR=bin"
        )


def validate_files(stage, directory, *, allow_legacy=False):
    backend = directory / BACKEND
    if allow_legacy and not os.path.lexists(backend):
        backend = directory / RUNTIME / "muse-backend"
    for executable in (directory / "paraelio", backend):
        if not os.path.isfile(executable) or not os.access(executable, os.X_OK):
            raise RuntimeError(f"{stage}: missing or non-executable file: {executable}")

    license_file = directory / LICENSE
    if os.path.isfile(license_file):
        try:
            with license_file.open("rb") as stream:
                if stream.read(1):
                    return backend
        except OSError as error:
            raise RuntimeError(f"{stage}: reading license: {license_file}: {error}") from error
    raise RuntimeError(f"{stage}: missing, unreadable or empty license: {license_file}")


def run(step, command, **kwargs):
    try:
        subprocess.run(command, check=True, **kwargs)
    except (OSError, subprocess.CalledProcessError) as error:
        raise RuntimeError(f"{step}: {error}") from error


def copy_file(source, target, permissions, use_global):
    command = ["install", "-D", "-m", permissions, "-T", "--", source, target]
    if use_global:
        parent = target.parent
        while not os.path.lexists(parent):
            parent = parent.parent
        if os.path.isdir(parent) and not os.access(parent, os.W_OK | os.X_OK):
            command.insert(0, "sudo")
    run(f"copying {target}", command)


def install(build_dir, destination, use_global):
    validate_cache(build_dir)
    try:
        temporary_dir = Path(os.getenv("TMPDIR") or "/tmp").absolute()
        staging = tempfile.TemporaryDirectory(prefix="paraelio-install.", dir=temporary_dir)
    except OSError as error:
        raise RuntimeError(f"creating the temporary install prefix: {error}") from error

    with staging as temporary_prefix:
        stage = Path(temporary_prefix)
        environment = os.environ.copy()
        environment.pop("DESTDIR", None)
        run(
            f"staging the Paraelio Music build: {build_dir}",
            ["cmake", "--install", build_dir, "--prefix", stage],
            env=environment,
        )
        validate_files("validating staged files", stage / "bin")
        for path, permissions in ((BACKEND, "755"), (LICENSE, "644"), (Path("paraelio"), "755")):
            copy_file(stage / "bin" / path, destination / path, permissions, use_global)


def main():
    mode = None
    build_dir = None
    check = False
    arguments = iter(sys.argv[1:])
    try:
        for argument in arguments:
            if argument == "--help":
                print(USAGE)
                return 0
            if argument in ("--local", "--global"):
                if mode is not None:
                    raise ValueError("specify exactly one of --local or --global")
                mode = argument
            elif argument == "--build-dir":
                path = next(arguments, "")
                if not path or path.startswith("--"):
                    raise ValueError("--build-dir requires a path")
                build_dir = Path(path)
            elif argument == "--check":
                check = True
            else:
                raise ValueError(f"unknown option: {argument}")
        if mode is None:
            raise ValueError("specify exactly one of --local or --global")
    except ValueError as error:
        print(f"error: {error}\n{USAGE}", file=sys.stderr)
        return 2

    try:
        use_global = mode == "--global"
        if use_global:
            destination = Path("/usr/local/bin")
        else:
            home = os.getenv("HOME")
            if not home:
                raise RuntimeError("choosing the local destination: HOME is unset or empty")
            destination = Path(home) / ".local" / "bin"

        if not check:
            if build_dir is None:
                build_dir = Path(__file__).resolve().parents[1] / "build" / "package"
            install(build_dir, destination, use_global)

        backend = validate_files("validating installed files", destination, allow_legacy=check)
        launcher = destination / "paraelio"
        run(
            f"running {launcher} --version",
            [launcher, "--version"],
            env={**os.environ, "QT_QPA_PLATFORM": "offscreen"},
        )
        run(f"running {backend} --version", [backend, "--version"])
        print(f"{'Verified' if check else 'Installed'} Paraelio Music at {launcher}")
    except (OSError, RuntimeError) as error:
        print(f"error: {error}", file=sys.stderr)
        return 1
    return 0


if __name__ == "__main__":
    sys.exit(main())
