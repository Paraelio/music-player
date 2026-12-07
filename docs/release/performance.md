# Release build performance

Phase 3 reduces release duration and hosted-runner usage without changing what
the pipeline validates or exposing private inputs. This document records the
cache policy, the compiler-cache configuration and the measurement method. It
complements the immutable-input rules in
[`dependencies.md`](dependencies.md) and the stage layout in
[`verification.md`](verification.md).

## Pre-change baseline

The last successful `main` run before Phase 3 was workflow run
[`47883394661`](https://github.com/Paraelio/music-player/actions/runs/47883394661)
(commit `81f5e73`, manual dispatch, `publish` skipped):

| Stage | Duration |
| --- | --- |
| `preflight` | 10 s |
| `build` | 310 s |
| `verify` | 121 s |
| Workflow wall time | 453 s |

The expensive build steps were:

| Step | Duration |
| --- | --- |
| Install Linux dependencies | 28 s |
| Install Qt | 25 s |
| Build the backend (pinned pip install and PyInstaller) | 90 s |
| Build and check the relocatable package (frontend compile, install, checks, archive) | 52 s |

In `verify`, installing the system packages took 26 s, installing the Qt
runtime 27 s and installing the backend test dependencies 11 s. Job startup
cost 1 s per job; uploading the package artifact cost 2 s and downloading it
2 s. These numbers are the comparison point for the cold and warm runs
recorded below.

The Phase 0 baseline recorded a 242 s `build` job and 273 s wall time for
`v1.6.4` with the pre-Phase-2 workflow. Phase 2 added preflight and the
isolated verification job, so the immediate comparison for Phase 3 is run
`47883394661`, not the Phase 0 table.

## Cache policy

`scripts/release_cache_keys.py` emits deterministic keys from public inputs
only. It reads `release.lock.json` and the two hash-locked requirement files;
it never reads the backend checkout or its build products.

| Cache | Path | Key inputs | Invalidation |
| --- | --- | --- | --- |
| Qt SDK | `$RUNNER_TEMP/qt` | platform, architecture, runner image, Qt version, `aqtinstall` version, selected archive set, `release/toolchain-requirements.txt` digest, key schema | Any change to one of those inputs produces a new key; there is no partial restore. |
| pip downloads | `$RUNNER_TEMP/pip-cache` | platform, architecture, runner image, Python version, both lock-file digests, key schema | Updating either lock or Python invalidates the cache. |
| compiler cache | `$RUNNER_TEMP/ccache` | platform, architecture, runner image, `release.lock.json` digest, key schema | A manifest or toolchain change invalidates the cache; ccache still performs content-based compiler checks for every object. |

The key schema version is a constant in `scripts/release_cache_keys.py`. Bump
it when the cache layout or the installation procedure changes in a way that
the other inputs do not capture.

Cache restores use `continue-on-error`. A cache service failure, a missing
entry or a corrupt entry therefore falls through to the normal install path:
the workflow always installs Qt when the `qt` cache misses, and pip and ccache
are optional accelerators only. Cache hits never skip validation: the Qt XCB
dependency check, toolchain validation, package verification and all release
tests still run.

### Confidentiality

The frontend repository and the Qt SDK are public. The backend repository is
private, so:

- the compiler cache wraps only the frontend CMake build in
  `scripts/package-release.sh`; the backend is built with PyInstaller and
  never passes through ccache;
- both local backend installs use `pip --no-cache-dir`, so a wheel built from
  private backend sources cannot be written to the pip cache;
- no cache path contains the backend checkout, backend build logs or backend
  build products.

The pip cache can still contain public PyPI artifacts named by the backend lock
file. Those packages are public and are not derived from private source.

## Compiler cache

The build job installs `ccache` from the pinned system package list, configures
it before the package build and records its statistics:

- maximum size: 500 MiB;
- compression enabled;
- `compiler_check=content` so a compiler change cannot reuse an incompatible
  object;
- a small GCC compile probes compatibility before the release build;
- statistics are printed and added to the job summary.

`scripts/package-release.sh` passes `CMAKE_C_COMPILER_LAUNCHER=ccache` and
`CMAKE_CXX_COMPILER_LAUNCHER=ccache` only when `PARAELIO_USE_CCACHE=1`. This
keeps local packaging without ccache unchanged.

Compilation parallelism defaults to the runner's available CPUs
(`nproc`) instead of the previous fixed `--parallel 2`. `PARAELIO_BUILD_PARALLEL`
overrides it when a runner has a different memory-to-CPU balance.

The release builds the frontend exactly once. The verification job consumes
the uploaded archive and does not compile frontend sources. The backend binary
is also built once; verification installs the backend's Python test
dependencies from source to run its packaged-process tests, but does not
rebuild the binary.

## Workflow timeouts and retries

- Every job keeps an explicit `timeout-minutes` value.
- `apt-get` uses bounded HTTP timeouts and retries.
- pip, `aqt` and `gh release download` run through `scripts/retry.sh` with
  per-attempt network timeouts and bounded attempts.
- Retries apply only to idempotent downloads or installs; build and
  verification commands are not retried.
- The package artifact keeps `compression-level: 0` because the release
  archive is already compressed. Only the archive and its checksum cross jobs.
- Artifact transfer is limited to the release archive and its checksum. The
  verification job downloads them once; diagnostics are uploaded only on
  failure.
- The verification checks remain sequential because they share the extracted
  package and the X11/D-Bus display. Running them concurrently would risk
  cross-test interference and would not remove the dominant setup cost.
  Splitting them into separate jobs would duplicate checkout, system packages
  and the Qt runtime, so it was not beneficial.
- The build job's system-package and Qt install steps are independent, but the
  Qt step is skipped on every warm run; parallelizing them would only change
  the cold path while adding log-handling complexity.
- `apt-get` package caching was evaluated and rejected. The package indexes
  are mutable, the install step still has to run, and a stale `/var/lib/apt`
  cache can turn a cache miss into a failed build. The network cost is bounded
  with retries and timeouts instead.

## Packaging

The release archive contains one frontend binary, one updater binary, one
PyInstaller backend runtime and the shared assets, licenses and desktop entry.
There is no second frontend library tree or duplicate Qt bundle to remove.
The 138 MiB backend runtime is the dominant member and is owned by the private
backend repository, so package-size work in that area is out of scope here.
The archive and workflow artifact sizes are recorded with each measurement to
detect unexplained growth.

## Measurement method

GitHub reports step durations at second granularity. For a completed run:

```sh
gh api repos/Paraelio/music-player/actions/runs/RUN_ID/jobs --paginate \
  --jq '.jobs[] | .name as $job | .steps[]
        | select(.started_at != null)
        | [$job, .name,
           ((.completed_at|fromdate)-(.started_at|fromdate))] | @tsv'
```

Use `gh api repos/Paraelio/music-player/actions/runs/RUN_ID` for wall time and
`.../actions/runs/RUN_ID/artifacts` for artifact sizes. The first run after
this change is cold for the new keys. Run the workflow again without changing
the manifest or lock files to measure the warm path. The ccache hit rate is in
the `Report the compiler cache` step and the job summary.

The private backend build is intentionally not cached. Its duration therefore
remains part of both cold and warm totals and limits the achievable reduction.
The 40 % provisional warm-cache target from the roadmap is re-evaluated against
the measured split between cacheable and non-cacheable work.

## Post-change measurements

Cold and warm measurements for the new keys are recorded after the change is
merged to `main`, using two consecutive manual `workflow_dispatch` runs with
identical inputs. The table records the run IDs, stage durations and ccache hit
rate so the result can be reproduced.

| Run | Kind | preflight | build | verify | wall time | ccache hits |
| --- | --- | --- | --- | --- | --- | --- |
| `47883394661` | pre-change | 10 s | 310 s | 121 s | 453 s | none |
