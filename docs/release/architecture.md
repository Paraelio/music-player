# Release architecture

The release is a single workflow that orchestrates four jobs. Each job owns one
stage, runs on its own runner and has only the permissions it needs. Build and
verification communicate through an artifact, never through a shared workspace.

## Jobs and permissions

| Job | Permissions | Responsibility |
| --- | --- | --- |
| `preflight` | `contents: read`, `checks: read`, `statuses: read` | Validate the ref, tag, version, changelog, pinned inputs, commit checks and backend commit before any package or compiler runs. |
| `build` | `contents: read` | Install pinned inputs, run the complete Qt test suite, build the backend, package the archive and upload it. |
| `verify` | `contents: read` | Download the archive on a clean runner and validate contents, runtime dependencies, installation, updater behavior and IPC. |
| `publish` | `contents: write` | Re-check the remote tag and publish the verified artifact. It runs only for version tags. |

The workflow keeps `contents: read` as its default and widens permissions only
in the job that needs them. Build and verification remain separate jobs so a
verification failure cannot be hidden by build state, while publication uses a
different permission boundary from compilation.

## Orchestration and implementation

`release.yml` checks out sources, passes values between jobs, moves the artifact
and calls versioned scripts. The scripts are the implementation and can run
outside GitHub Actions:

| Script | Responsibility |
| --- | --- |
| `scripts/verify-source-ref.sh` | Accept `main` or a version tag and report the commit. |
| `scripts/validate-backend-commit.sh` | Confirm that the pinned backend commit exists. |
| `scripts/install-release-dependencies.sh` | Install the pinned system packages and reuse downloaded archives. |
| `scripts/install-qt.sh` | Install the pinned Qt version with `aqt`. |
| `scripts/configure-qt.sh` | Validate the Qt tree and export the build or runtime environment. |
| `scripts/check-qt-xcb.sh` | Reject an XCB plugin with missing runtime dependencies. |
| `scripts/test-qt.sh` | Configure, build and run the complete CTest suite, rejecting missing or disabled tests. |
| `scripts/configure-ccache.sh` | Configure the compiler cache and probe it. |
| `scripts/report-ccache.sh` | Print statistics and add them to the step summary. |
| `scripts/build-backend.sh` | Build the backend binary with its log kept out of the workflow output. |
| `scripts/verify-remote-tag.sh` | Reject a tag that moved after the build. |
| `scripts/package-release.sh` | Build the frontend, create `build-info.json`, the archive and its checksum. |
| `scripts/verify-release.sh` | Verify the packaged archive and runtime. |
| `scripts/publish-release.sh` | Create or recover the draft release, generate `update.json` and publish only after asset verification. |
| `scripts/validate_release_inputs.py` | Validate the manifest, locks, versions and changelog. |
| `scripts/release_cache_keys.py` | Derive cache keys from public inputs. |

Scripts write GitHub values (`GITHUB_OUTPUT`, `GITHUB_ENV`, step summaries) only
when the path is available; otherwise they print the same values. This keeps
local execution possible without a second implementation.

## Shared environment setup

`.github/actions/setup-release-environment/action.yml` is a composite action
used by the build and verification jobs. It:

1. points `PIP_CACHE_DIR` at the runner temp directory and, when requested,
   `CCACHE_DIR`;
2. installs the pinned Python version;
3. computes the dependency cache keys;
4. restores the Qt SDK, pip downloads and downloaded system packages, and the
   compiler cache for the build job.

The action exposes whether Qt came from the cache so the Qt install step can be
skipped. Cache restores use `continue-on-error`; a miss falls back to the normal
install. The cache policy and key inputs are documented in
[`performance.md`](performance.md).

Build and verification are not reusable workflows. They are sequential, exchange
an artifact and have different setup: extracting them into `workflow_call`
files would add inputs, outputs and nesting without allowing either stage to run
independently. `publish` is already isolated by permissions and condition. If a
standalone verification or recovery entry point is needed later, it can call
`verify-release.sh` and the composite action without restructuring the release.

## Artifact and manifest ownership

- `release.lock.json` is the single source for the backend commit, toolchain
  versions and system packages. `validate_release_inputs.py` enforces it.
- `package-release.sh` owns the archive name, staging layout, checksum and
  `build-info.json`.
- `publish-release.sh` owns the release manifest `update.json`, verifies the
  archive and checksum, and uploads the three assets together.
- The job artifact is named `paraelio-linux-x86_64` and contains only the
  archive and its checksum; diagnostics are uploaded separately on failure.

## Execution graph

```text
push tag or manual dispatch
           |
           v
        preflight
           |
           v
  Qt tests and package  -- artifact -->  isolated verification
           |                                   |
           +----------------+------------------+
                            |
                            v
                 publish (version tags only)
```

## Local execution

Each script accepts explicit paths and defaults to the GitHub environment. For
example:

```sh
scripts/validate_release_inputs.py
scripts/install-release-dependencies.sh --archives /tmp/apt-archives
scripts/configure-qt.sh --mode build --root /tmp/qt
scripts/test-qt.sh --build-dir build/tests --parallel 2
scripts/verify-remote-tag.sh --repository owner/repo --tag v1.6.4 --sha "$(git rev-parse HEAD)"
```

Commands that need `sudo`, a backend checkout or GitHub credentials fail with
an explicit message when those inputs are absent. `tests/test_release_scripts.py`
runs every script with temporary repositories and fake command-line tools, and
the release job runs the full Python suite before building.

## Static validation

`.github/workflows/ci.yml` runs on every pull request and on pushes to `main`:

1. `python -m unittest discover -s tests -v`, which covers the release scripts,
   publisher and retry helpers;
2. `actionlint` against every workflow;
3. ShellCheck against `scripts/*.sh`.

Both linters use container images pinned by digest. The same checks can be run
locally:

```sh
docker run --rm -v "$PWD:/repo" -w /repo rhysd/actionlint
docker run --rm -v "$PWD:/mnt" -w /mnt koalaman/shellcheck scripts/*.sh
python3 -m unittest discover -s tests -v
```

The workflow pins every third-party action by commit and the shell scripts use
`set -euo pipefail`.
