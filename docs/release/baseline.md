# Release infrastructure baseline

Phase 0 of the release infrastructure roadmap records the current pipeline
before any infrastructure change. This document is the baseline for later
phases: every later change must be measured against it.

- Date of audit: 2026-12-07
- Repository: `Paraelio/music-player` (public), base commit `3e4234e`
- Reference release run: `v1.6.4`, workflow run `47724978692`
- Comparison runs: `v1.6.3` (`47722163160`), `v1.6.2` (`47682611367`)

## Method

Evidence was collected from the repository and from GitHub without changing
the pipeline:

- `.github/workflows/release.yml` (the only workflow in the repository).
- `scripts/package-release.sh`, `scripts/publish-release.sh`,
  `scripts/install-desktop.sh`, `scripts/install.sh`, `install.sh`.
- `CMakeLists.txt`, `CHANGELOG.md`, `docs/REFERENCE.md`, `docs/TESTING.md`.
- `tests/` (Python publication, updater, desktop-install and smoke tests).
- `src/UpdateRepository.h`, `src/UpdateController.cpp`.
- GitHub Actions runs, artifacts, releases, environments and rulesets via
  `gh api`/`gh run view`.
- Installed `agt` command surface (`agt --help`, `agt log summarize --help`).

No local build was executed. All timings below are step durations reported by
GitHub Actions, rounded to whole seconds. Durations include step checkout and
setup overhead and vary between runs.

## Current release lifecycle

1. A maintainer sets `project(Paraelio VERSION X.Y.Z)` in `CMakeLists.txt`,
   adds the matching `## [X.Y.Z]` changelog section and merges to `main`.
2. A maintainer pushes the tag `vX.Y.Z` on a commit in `main`
   (`release.yml` trigger `push: tags: ['v*']`), or runs the workflow manually
   (`workflow_dispatch`) on `main` or on a version tag.
3. `build` job (Ubuntu 24.04, `release-build` environment, 30 min timeout):
   1. Check out Paraelio Music with `fetch-depth: 0`, credentials not
      persisted.
   2. Verify the ref: `main` is allowed; other refs must match
      `^refs/tags/(v[0-9]+\.[0-9]+\.[0-9]+)$`, and the tag commit must be an
      ancestor of `origin/main`.
   3. Install Linux packages with `apt-get` (X11, Xvfb, dbus, mpv, libarchive,
      window manager, `playerctl`).
   4. `setup-python` 3.12; run `python -m unittest discover -s tests -v`
      (publication/retry tests plus desktop-install tests; updater and legacy
      artifact tests skip when their inputs are absent).
   5. Install Qt 6.8.3 with `aqtinstall==3.3.0`, export
      `CMAKE_PREFIX_PATH`, `LD_LIBRARY_PATH`, `QT_PLUGIN_PATH`,
      `QML_IMPORT_PATH`.
   6. Verify that Qt's XCB platform plugin has no unresolved `ldd`
      dependencies.
   7. Check out `Caetanoag/muse-backend` at `refs/heads/main` with the
      environment secret `MUSE_BACKEND_READ_TOKEN`, credentials not persisted.
   8. Build the backend with `pip install '.[binary,dev]'` and
      `python scripts/build_binary.py`; output is captured in a temporary log
      and only a generic error is printed on failure.
   9. `scripts/package-release.sh`: CMake Release configure with
      `MUSE_BACKEND_DIR` and `CMAKE_INSTALL_BINDIR=bin`, build with
      `--parallel 2`, install to a staging prefix, check application and
      backend `--version` output, compare bundled licenses, write
      `build-info.json` (frontend and backend SHA/version), create
      `paraelio-X.Y.Z-linux-x86_64.tar.gz` and its `.sha256`, then verify the
      checksum and extract the archive.
   10. Run the packaged-updater suite (`PARAELIO_TEST_UPDATER` pointing at the
       extracted updater), the packaged-backend `pytest` suite (fails if any
       case is skipped), and `tests/smoke_release.py` under Xvfb + D-Bus
       (bundled backend startup, IPC status, crash recovery, window, clean
       shutdown).
   11. Upload `paraelio-linux-x86_64` (archive + checksum) as a workflow
       artifact with `compression-level: 0` and `overwrite: true`.
4. `publish` job (only when the ref verified a version tag; 10 min timeout,
   `contents: write`):
   1. Check out the exact frontend commit built by `build`.
   2. Download the verified artifact.
   3. Re-read the tag from the remote and abort if it no longer points at the
      built commit.
   4. `scripts/publish-release.sh`: verify the archive checksum; derive release
      notes from the exact changelog section (missing/empty notes abort);
      create or recover a draft with a workflow marker; reject drafts with
      unexpected assets; upload archive, checksum and `update.json` with
      `--clobber`; verify uploaded asset names, sizes/digests through the API;
      publish the draft.

A manual run on `main` builds and tests the package but produces no tag; the
`publish` job is skipped because the tag output is empty.

## Component and dependency map

```
CMakeLists.txt (version) ──► paraelio / paraelio-updater binaries
        │                         │
        │                         ├─ paraelio_update_files (UpdateInstall, UpdatePackage)
        │                         └─ Qt6 Quick/Controls/Network + libarchive
        │
        ├─ MUSE_BACKEND_DIR ──► dist/muse-backend + LICENSE bundled into paraelio-runtime/
        │        ▲
        │        └─ Caetanoag/muse-backend @ main (private, mutable ref)
        │
CHANGELOG.md `## [X.Y.Z]` ──► publish-release.sh release notes
        │
package-release.sh ──► tar.gz + sha256 + build-info.json
        │
publish-release.sh ──► GitHub draft/published release + update.json
        │
UpdateRepository.h ──► https://github.com/Paraelio/music-player/releases/latest/download/update.json
        │              archive/checksum under releases/download/vX.Y.Z/
        └─ UpdateController (metadata/archive/checksum, host allowlist)
               └─ paraelio-updater (prepare/commit/migrate/uninstall, rollback,
                  installation runtime lock, data preservation)
```

- Frontend, updater library and updater binary are built from this repository
  by `CMakeLists.txt`; the updater is installed only when
  `CMAKE_INSTALL_BINDIR=bin` (package builds).
- The backend is compiled from a private repository checkout and only its
  binary and license are bundled; its source is never packaged.
- The release archive is the only distribution unit; `update.json` tells the
  in-app updater the version, platform and archive/checksum sizes. The updater
  constructs archive and checksum URLs from the release tag.
- `install.sh` at the repository root resolves `/releases/latest`, downloads
  archive + checksum, verifies the checksum and runs the archive's
  `install.sh`. The packaged `install.sh` (`scripts/install-desktop.sh`) then
  installs into `$XDG_DATA_HOME/paraelio-installation` with desktop entry and
  icon, or delegates to `paraelio-updater migrate` for `--update`/`--uninstall`.

## Measured baseline

Step durations in seconds for the three most recent successful releases
(steps of the `build` and `publish` jobs; `-` means the step does not exist in
that job).

| Step | v1.6.4 | v1.6.3 | v1.6.2 |
| --- | --- | --- | --- |
| build: Check out Paraelio Music | 2 | 2 | 4 |
| build: Verify the source ref | 0 | 0 | 1 |
| build: Install Linux dependencies | 26 | 21 | 63 |
| build: Set up Python | 1 | 1 | 1 |
| build: Test release publication and retries | 3 | 2 | 3 |
| build: Install Qt | 26 | 22 | 25 |
| build: Check Qt XCB runtime dependencies | 0 | 1 | 0 |
| build: Check out Muse Backend main | 1 | 0 | 1 |
| build: Build the backend (incl. pip install) | 84 | 72 | 66 |
| build: Build and check the relocatable package | 52 | 38 | 49 |
| build: Test the packaged updater | 16 | 15 | 2 |
| build: Test the packaged backend process | 14 | 13 | 11 |
| build: Test the packaged app and bundled backend | 8 | 8 | 13 |
| build: Store the verified package (upload) | 3 | 2 | 4 |
| build job total | 242 | 201 | 250 |
| publish: Download the verified package | 6 | 2 | 3 |
| publish: Publish the tag's release | 13 | 10 | 12 |
| publish job total | 25 | 17 | 20 |
| Workflow wall time | 273 | 223 | 276 |

Artifact and asset sizes (bytes):

| Item | v1.6.4 | v1.6.3 | v1.6.2 |
| --- | --- | --- | --- |
| Workflow artifact `paraelio-linux-x86_64` | 143,770,558 | 143,770,020 | 143,762,883 |
| Release archive (`v1.6.4` measured) | 143,770,101 | n/a | n/a |
| Release checksum | 101 | n/a | n/a |
| Release `update.json` | 123 | n/a | n/a |

The release archive is approximately 137.1 MiB. Upload of the artifact takes
2–4 s and download 2–6 s on the hosted runners.

Runner metadata (v1.6.4): label `ubuntu-24.04`, image `20261129.29.1`
(`ubuntu24/20261129.29`), provisioner `20261111.635`. The label is mutable;
the image version is only visible in logs.

Observations:

- The two most expensive stages are the backend build (66–84 s, including an
  unpinned `pip install`) and the relocatable package build (38–52 s, which
  mixes frontend compilation, install, version checks and archive creation
  into one step).
- `Install Linux dependencies` (21–63 s) and `Install Qt` (22–26 s) repeat in
  full on every run; there is no cache usage anywhere in `.github/`
  (`grep -RIn cache .github/` finds nothing).
- The Python publication suite runs before Qt is installed and takes 2–3 s,
  so cheap validation already precedes most expensive work, but the C++
  test suite is not part of the release pipeline (see gaps).
- The workflow artifact is almost exactly the release archive size; compression
  level 0 avoids recompressing the already compressed tarball.

## Validation coverage today

| Check | Local command | Release workflow |
| --- | --- | --- |
| Publication publisher/retry tests | `python3 -m unittest discover -s tests -p test_publish_release.py` | yes (full Python discovery) |
| Desktop install/uninstall tests | `python3 -m unittest discover -s tests -p test_desktop_install.py` | yes (full Python discovery) |
| C++/Qt suites (discovery, account, playlist, updater, etc.) | `ctest --test-dir build/tests` | **no** |
| Packaged updater suite | `PARAELIO_TEST_UPDATER=... test_update_installer.py` | yes (explicit helper path) |
| Published legacy archive upgrade | `PARAELIO_LEGACY_ARCHIVE=...` | **no** (always skipped; no legacy archive supplied) |
| Packaged backend process tests | backend repo `pytest` | yes, fails on skips |
| GUI/IPC smoke test under Xvfb + D-Bus | `tests/smoke_release.py` | yes (X11/XCB only) |
| Install under a path with spaces | covered by `test_desktop_install.py` | indirectly, via the Python suite |
| Update discovery against a real release | none | no |

There is no CI workflow for pull requests or branches: `gh workflow list
--all` reports only `Build and release Paraelio Music`. Tests therefore run
only when a maintainer runs them locally or triggers the release workflow.

## Failure history

Two of the last fifteen workflow runs failed, both because the tag did not
match the application version after a full compilation:

- `v1.6.2` run `47681744469`: `Release tag v1.6.2 does not match Paraelio
  version 1.6.1.` (`Build and check the relocatable package`; `publish`
  skipped).
- `v1.4.3` run `47399263723`: `Release tag v1.4.3 does not match QuickMusic
  version 1.4.2.` (same step; `publish` skipped).

The checks behaved correctly and no public release was produced, but the
failures consumed 2.5–3.5 minutes of compilation and package creation before
the inconsistency was detected. A preflight stage would surface this
before any compilation.

Recent successful runs also log a Node.js 20 deprecation warning for the
pinned `actions/checkout`, `actions/setup-python`, `actions/upload-artifact` and
`actions/download-artifact` versions.

## Security assessment

Existing strengths:

- Least-privilege workflow: top-level `permissions: contents: read`; only the
  `publish` job raises `contents: write`.
- Third-party actions are pinned to commit SHAs (`actions/checkout` v4.2.2,
  `actions/setup-python` v5.6.0, `actions/upload-artifact` v4.6.2,
  `actions/download-artifact` v4.3.0).
- `persist-credentials: false` on every checkout; the backend token is only
  used to fetch the private repository.
- Repository default workflow token permissions are `read`
  (`actions/permissions/workflow`), and workflows cannot approve pull requests.
- The release job is restricted to repository id `1479675146`
  (`if: github.repository_id == ...`), so forks cannot publish.
- Release tags must point at commits reachable from `origin/main`, and the
  `publish` job re-reads the remote tag and aborts if it changed after the
  build.
- The publisher rejects unexpected drafts/assets, verifies uploaded digests
  through the API, refuses empty or missing changelog sections, and never
  modifies an already published release.
- Backend build logs stay in `RUNNER_TEMP` and are not uploaded; failures print
  only a generic message.

Weaknesses and risks:

- `release-build` environment has only a branch protection rule
  (`deployment_branch_policy.protected_branches = true`, no custom policies);
  there are no required reviewers or wait timer. Publication therefore needs
  no human approval beyond the tag push.
- The ruleset named `No force pushs to main` (target `branch`, enforcement
  `disabled`) is not enforced, and no ruleset protects release tags. Tag
  immutability relies on the post-build `ls-remote` check.
- `sha_pinning_required` is `false` at repository level, so SHA pinning is a
  convention rather than an enforced policy.
- No cache is used today (no poisoning surface), but any future cache must be
  keyed to public inputs only; private backend sources and build products must
  stay out of caches reachable by untrusted workflows.
- Workflow artifacts are stored in repository Actions storage with default
  retention and `overwrite: true`; they contain the public archive and
  checksum only. Retention expiry means recovery from a failed publication
  cannot rely on old artifacts without rebuilding.
- `MUSE_BACKEND_READ_TOKEN` is a long-lived environment secret. Its scope is
  documented as read-only Contents access to the private backend, but rotation
  and short-lived credentials are not implemented.
- `update.json` contains only `schema`, `version`, `platform`, `archive_size`
  and `checksum_size`; it does not carry SHA-256 digests or a download URL, so
  consumers depend on filename conventions.
- There is no SBOM, artifact attestation, dependency vulnerability scan or
  licence audit in the pipeline.

## Determinism and reproducibility gaps

- The backend is resolved from the mutable `refs/heads/main`; the exact commit
  is recorded only after the build in `build-info.json` inside the archive.
  Reconstructing a release from its tag alone is not possible.
- `pip install '.[binary,dev]'` for the backend is unpinned (no lockfile, no
  hashes); `setup-python` uses `3.12` without a patch pin.
- `apt-get` packages and the `ubuntu-24.04` image are not pinned; the image
  version is only available in retained logs.
- Qt 6.8.3 and `aqtinstall==3.3.0` are pinned; compiler, CMake, Ninja, tar,
  jq and other tool versions are not declared.
- There is no `release.lock.json` or equivalent manifest, no machine-readable
  toolchain record alongside the release, and no dependency integrity
  verification by hash.
- The frontend commit is validated against `main` and the tag, and the version
  is validated against the tag in two places (`package-release.sh` and the
  `ls-remote` check in `publish`), which is sound but not centralized.

## Duplicated and missing operations

Duplicated:

- Three development installers (`scripts/install.sh`, `scripts/install.py`,
  `scripts/install.cpp`) plus the packaged `scripts/install-desktop.sh`; all
  are documented and intentionally separate, but they duplicate validation
  logic and increase maintenance.
- Version/tag validation appears in `package-release.sh`, the workflow `Verify
  the source ref` step and `publish-release.sh` (tag regex); consistent today,
  but spread across languages and files.

Missing:

- No pull-request/branch CI workflow; CTest is never executed by the pipeline.
- No preflight gate before compilation for tag/version/changelog consistency
  (failure evidence above).
- No isolated runtime verification environment separate from the build job
  (the smoke test runs in the same job and workspace as the build).
- No publication-only recovery path: retrying a failed publication always
  recompiles everything.
- No post-publication verification that the published assets are downloadable,
  hashes match, and the existing updater can discover and consume the release.
- No automated installation test on a clean environment, under Wayland, or on
  a second distribution (Arch is documented as a manual check).
- No checksum/hash list in `update.json`; no release manifest next to the
  assets.

## Agent Toolkit capabilities

`agt` is installed (`/home/reinhack/.local/bin/agt`) and currently provides:
`repo inspect`, `git diff`, `git conflicts`, `test run`, `log summarize`,
`context snapshot`, `context handoff`, `workflow list`, `workflow run`.

The roadmap's proposed release commands (`agt release validate`,
`release verify-ref`, `release check-ci`, `release notes`, `artifact verify`,
`ci diagnose`, `binary inspect`, `release audit`) are **not implemented**.
`agt log summarize` and `agt test run` are the only currently relevant
capabilities and could replace ad-hoc log/test parsing in later phases without
changing this repository. Recording candidate commands in the Agent Toolkit
`NEXT_STEPS.md` is a cross-repository change and requires explicit
authorization; no toolkit change was made.

## Prioritized weaknesses

P0 — correctness and reproducibility of published releases:

1. Backend `main` is a mutable build input; pin an immutable commit
   (Phase 1).
2. No release dependency manifest/lockfile, and unpinned Python/apt/system
   toolchains (Phase 1).
3. No CTest execution and no pull-request CI; the only automated C++ coverage
   happens outside the pipeline (Phases 2 and 4).
4. Preflight validation is missing, so tag/version/changelog errors are found
   after compilation (Phase 2).
5. Publication retries rebuild everything; no publication-only recovery path
   (Phase 5).
6. No post-publication download/integrity/updater-discovery verification
   (Phase 5).

P1 — security and operability:

7. `release-build` has no required reviewers or wait timer (Phase 6).
8. Branch ruleset is disabled and tags are unprotected (Phase 6).
9. `sha_pinning_required` is off; Node 20 deprecation warnings for pinned
   actions (Phases 6 and 4).
10. Every run re-downloads apt packages and Qt; no caching or cache policy
    (Phase 3).
11. No SBOM, attestation, vulnerability scanning or licence audit (Phase 6).
12. Workflow-artifact retention limits recovery options (Phase 5).
13. Mandatory-looking Python tests can silently skip outside the explicit
    packaged runs (`test_published_legacy_artifact_upgrades_in_place` never
    runs in the workflow) (Phase 2).

P2 — maintainability:

14. Three development installers duplicate validation logic (Phases 4 and 7).
15. `update.json` lacks digests/download metadata, coupling consumers to
    filename conventions (Phase 5).
16. Manual runs on non-`main` branches are accepted by `Verify the source
    ref` (build only, `publish` skipped), consuming hosted-runner time.
17. `workflow_dispatch` tag selection and tag-push runs share a concurrency
    group only per ref; different versions can publish concurrently, which is
    acceptable today but undocumented (Phase 5).

## Baseline targets for later phases

- Warm-cache release duration: at least 40 % below the 223–273 s wall time
  measured here, with no reduction in verification coverage (Phase 3).
- Every release must identify the exact frontend and backend commits and
  reconstruct its inputs from the repository (Phase 1).
- No public release on any validation failure; repeated publication of the
  same verified artifacts is a no-op (Phase 5).
- Backend rebuild avoided when its pinned revision and toolchain are unchanged
  (Phase 7).

## Limitations of this audit

- The backend repository is private; only repository metadata and the current
  `main` SHA (`2c53e9cace74d18cd4583fe5d7d857bf1315e9ab`) were inspected.
  Backend build contents and dependency resolution were not reviewed.
- Step timings are second-granularity and variable; they do not isolate
  individual compiler invocations. The frontend compile time is embedded in
  `Build and check the relocatable package` together with install, version
  checks and archiving.
- Only three successful runs and two failures were compared; cold/warm cache
  behavior cannot be measured until caching exists.
