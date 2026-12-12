# Testing

Run these commands from the repository root before merging a change or
publishing a release. The local suites do not require YouTube credentials,
a live Muse Backend service, or a GitHub token.

## Requirements

- Linux, CMake 3.21+, a C++17 compiler and Ninja.
- Qt 6.7+ with Qt Test, Quick, Quick Controls, Network and the QML modules
  listed in the [technical reference](REFERENCE.md#build).
- libarchive development files, Python 3, Bash, GNU coreutils and jq.
- A working local Unix socket and the Qt offscreen platform plugin.

Use the backend checkout for full package integration tests.

## Quick checks

Validate the release manifest and input lock files, then validate the release
scripts' shell syntax and run their isolated tests:

```sh
python3 scripts/validate_release_inputs.py
bash -n scripts/package-release.sh scripts/publish-release.sh scripts/verify-release.sh
python3 -m unittest discover -s tests -p 'test_publish_release.py' -v
python3 -m unittest discover -s tests -p 'test_release_inputs.py' -v
python3 -m unittest discover -s tests -p 'test_verify_commit_checks.py' -v
python3 -m unittest discover -s tests -p 'test_verify_release_package.py' -v
```

The manifest check rejects branch references, unpinned or unhashed Python
requirements, tag/version mismatches and missing changelog sections. It does
not require the CI runner; add `--runtime` only on the pinned runner.

The publication tests use a fake `gh` executable; they do not create,
modify or upload a real GitHub release. They cover manifest generation,
checksum validation, delayed draft visibility and partial upload recovery.
The commit-check and package-verification tests also use temporary inputs and
never touch a real release.

## Python suite

```sh
python3 -m unittest discover -s tests -v
```

Some package integration tests require an explicitly supplied built updater.
See the packaged validation section below.

## C++ and Qt tests

Run the complete suite through the same script used by the release workflow:

```sh
scripts/test-qt.sh
```

The script configures a separate Ninja Debug build in `build/tests` with
`BUILD_TESTING=ON`, builds every target and runs all registered CTest cases. It
fails when no test is discovered, when a registered test is disabled, or when
any test fails. Pass `--build-dir DIR` or `--parallel JOBS` to override the
defaults.

To configure and run the build manually:

```sh
cmake -S . -B build/tests -G Ninja \
  -DBUILD_TESTING=ON -DCMAKE_BUILD_TYPE=Debug
cmake --build build/tests --parallel 2
ctest --test-dir build/tests --output-on-failure
```

Increase the parallel job count if your machine has sufficient memory.
CTest configures the offscreen Qt platform and software rendering where
needed. Do not use the same build directory with another CMake generator.

The release workflow runs `scripts/test-qt.sh` in the build job with the pinned
Qt 6.8.3 SDK and release system dependencies before it builds the backend and
package. A failing CTest case fails that job, so the verification and
publication jobs do not run. GUI tests stay headless through the
`QT_QPA_PLATFORM=offscreen` and `QT_QUICK_BACKEND=software` test properties in
`CMakeLists.txt`.

List registered tests:

```sh
ctest --test-dir build/tests -N
```

Run only the updater suite (compile its target first):

```sh
cmake --build build/tests --target update_test --parallel 2
ctest --test-dir build/tests -R '^updaters$' --output-on-failure
```

Run an individual suite by name, for example `account`:

```sh
ctest --test-dir build/tests -R '^account$' --output-on-failure
```

The CMake configuration registers these suites:

| CTest name | Area |
| --- | --- |
| `discovery` | Backend discovery |
| `runtime_recovery` | Backend runtime recovery |
| `account` | YouTube Music account handling |
| `main_header` | Main window header layout and controls |
| `browser_catalog` | Browsing catalog parsing |
| `playlist` | Playlist management |
| `preferences` | Playback preferences |
| `lyrics` | Lyrics |
| `updaters` | Update discovery and download |
| `logging` | Diagnostic logging |
| `appearance` | Appearance settings |

For detailed output, add `-V` to CTest. If a test fails, correct the
underlying problem before proceeding to release validation.

## Packaged release validation

The [release workflow](../.github/workflows/release.yml) builds and checks
the relocatable Linux x86_64 package and bundled Muse Backend. Preflight
validation runs before any system package or compiler; a separate verification
job then downloads the archive onto a clean runner. A manual run on `main`
creates a verified workflow artifact without publishing a release. It requires
the repository's configured release-build environment and access to the private
backend. See [Release validation and isolation](release/verification.md).

For a locally built package, follow [Package for Linux](REFERENCE.md#package-for-linux).
The packaged updater test expects the path to the extracted updater:

```sh
PARAELIO_TEST_UPDATER="$PWD/build/paraelio-linux/bin/paraelio-updater" \
  python3 -m unittest discover -s tests -p test_update_installer.py -v
```

Adjust the path to your extracted package. The verification runner executes
`scripts/verify-release.sh` with the built archive and the published legacy
archive; it checks the archive format, dynamic library resolution, Qt/QML
startup, backend IPC, installation, updater recovery and migration. Mandatory
suites run through `tests/strict_unittest.py`, which fails if any case is
skipped. Failure logs are kept under `$RUNNER_TEMP/verification-logs` and
uploaded as the `release-verification-logs` artifact.

## Release checklist

- [ ] `scripts/validate_release_inputs.py` passes and the backend commit in
  `release.lock.json` matches the intended backend revision.
- [ ] The pinned Python locks were regenerated if the backend commit or
  toolchain changed.
- [ ] `verification.legacy_version` still names an available published release.
- [ ] Shell syntax and all applicable Python tests pass.
- [ ] The complete CTest suite passes through `scripts/test-qt.sh`.
- [ ] Package build, checksum, isolated runtime verification and bundled
  backend integration checks pass without skipped mandatory tests.
- [ ] For updater changes, verify update discovery, download, cancellation
  and installation on a disposable test installation.
- [ ] For publisher changes, verify all release assets, including
  `update.json`, and confirm that published releases remain untouched.
- [ ] Update the changelog and confirm the version in `CMakeLists.txt`
  matches the intended `vMAJOR.MINOR.PATCH` tag.

The manifest is available only after a release containing it is published.
Older releases still use the REST API and can update using the
traditional archive and checksum when the quota permits. Do not use a
production release tag just to test the local publisher.

See [Automated releases](REFERENCE.md#automated-releases) for the publishing
process.
