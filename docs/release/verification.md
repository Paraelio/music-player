# Release validation and isolation

Phase 2 separates release validation into stages that run on independent
runners. A failure in a cheap check stops the workflow before compilation, and
the published package is verified from a clean runtime environment instead of
the workspace that produced it.

## Stages

| Stage | Runner | Purpose |
| --- | --- | --- |
| `preflight` | `ubuntu-24.04`, `release-build` environment | Validate the ref, tag, application version, changelog, pinned inputs and commit checks before any system package or compiler runs. |
| `build` | `ubuntu-24.04`, `release-build` environment | Install pinned inputs, run the complete Qt test suite, build the backend, package the archive and upload it. |
| `verify` | `ubuntu-24.04`, `release-build` environment | Download the archive onto a clean runner and validate its contents, runtime dependencies, installation, updater behavior and IPC. |
| `publish` | `ubuntu-24.04`, `contents: write` | Re-check the remote tag and publish the verified artifact. |

`preflight`, `build` and `verify` run in the `release-build` environment and
can access the public backend with the workflow's read-only token. `verify`
uses a fresh runner and does not inherit the build workspace, Qt CMake
variables or compiler cache.

The build job runs `scripts/test-qt.sh` against the pinned Qt SDK before it
builds the backend or package. Any CTest failure, undiscovered test or disabled
test fails the job and prevents the verification and publication stages.

The workflow steps are implemented by scripts under `scripts/`, so each stage
can run outside GitHub Actions. Job boundaries, script ownership and local
execution examples are in [`architecture.md`](architecture.md).

## Preflight

- `Verify the source ref` accepts `main` or a `vMAJOR.MINOR.PATCH` tag and
  requires tag commits to be ancestors of `origin/main`.
- `Validate the pinned release inputs` checks `release.lock.json`, the
  hash-locked Python requirements, tag/version consistency and the changelog
  section.
- `Verify the release commit checks` queries the GitHub check-runs and commit
  status APIs for the exact commit. Failing checks fail the release; pending
  checks are waited on for up to ten minutes. The check runs of the current
  workflow run are ignored. When the repository reports no checks, the step
  succeeds with an explicit message.
- `Validate the pinned Paraelio Backend commit` confirms through the GitHub API
  that the canonical repository is public and the pinned revision is on `main`.

## Package verification

`scripts/verify-release.sh` runs on the clean verification runner and:

1. Extracts the archive into a directory whose name contains spaces.
2. Verifies the archive and checksum names, SHA-256 digest, required members,
   executable modes and the absence of links or paths outside the package.
3. Validates `build-info.json`: both revisions, the pinned backend commit and
   the recorded runner and system packages, within the updater's 4 KiB limit.
4. Runs `ldd` on the application, updater and backend and rejects unresolved
   libraries. It also rejects RPATH/RUNPATH entries and resolved libraries that
   point inside the build workspace.
5. Runs `paraelio --version` and the bundled backend `--version` without
   `CMAKE_PREFIX_PATH`.
6. Runs the packaged updater suite, including an in-place upgrade using the
   updater from the published legacy archive, the desktop installation and
   uninstallation suite, and `tests/smoke_release.py` under Xvfb and D-Bus. The smoke test
   covers Qt platform plugin and QML loading, backend startup and termination,
   IPC status, crash recovery and clean shutdown.
7. Runs the backend repository's packaged-process integration tests against the
   extracted backend and fails if any case is skipped. The build job checks
   that the backend includes translation catalogs and excludes raw backend
   sources before uploading the package.

The updater, desktop-install and backend suites run through strict runners:
`tests/strict_unittest.py` fails when any case is skipped, and the backend
pytest result is parsed to reject skipped cases.

## Legacy release input

`verification.legacy_version` in `release.lock.json` selects the published
release used for migration coverage (currently `1.6.10`). The verification job
downloads and verifies that release's archive and passes it to the updater suite. The suite
upgrades it to the candidate package; an untagged build with the same version
uses a newer-version fixture for this check. Keep the selected release
available. The manual recovery path from 1.5.3 is also covered with a fixture.

## Diagnostics

The verification job writes one log per check under
`$RUNNER_TEMP/verification-logs`. On failure it prints the last 80 lines of the
failing log and uploads the directory as the `release-verification-logs`
workflow artifact for seven days. The backend's test logs and XML
report are kept separate on the runner and are not uploaded.

## Current environments

Only Ubuntu 24.04 with X11/XCB is automated. Wayland and other distributions
(including Arch Linux) remain documented manual checks; Phase 0 recorded them
as gaps. The verification job uses a separately installed Qt runtime and the
system packages listed in `release.lock.json`; it does not reuse the build
job's Qt installation.
