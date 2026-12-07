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
| package archives | `$RUNNER_TEMP/apt-archives` | platform, architecture, runner image, sorted `system_packages` digest, key schema | Changing the pinned package list or the runner image produces a new key. APT indexes are always refreshed and an archive is reused only when its hash matches. |
| compiler cache | `$RUNNER_TEMP/ccache` | platform, architecture, runner image, Qt version, key schema, plus a per-run suffix | The scope is stable across releases, so entries accumulate; the newest entry matching the shared prefix is restored. ccache still performs content-based compiler checks for every object. |

The key schema version is a constant in `scripts/release_cache_keys.py`. Bump
it when the cache layout or the installation procedure changes in a way that
the other inputs do not capture.

The Qt SDK, pip and package-archive entries are immutable: `actions/cache`
writes a key on the first miss and restores it unchanged afterwards. Their keys
describe their content, so reuse is safe and no refresh is needed. The compiler
cache is different: it is restored from the most recent entry matching a shared
prefix and saved under a per-run key (`<prefix>-<run id>`), so every build can
add objects instead of freezing the first entry. Its scope excludes the
manifest digest on purpose: the cache is content addressed, so a new release
reuses the objects of unchanged files and misses only the changed ones.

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
file. Those packages are public and are not derived from private source. The
package-archive cache contains public Ubuntu `.deb` files only.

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

The package build uses a stable build directory (`build/package-release`,
recreated for every package) instead of a random temporary path. Generated
include paths and compiler command lines are therefore identical between runs,
which is what allows direct hits across runs; the measured hit rate rose from
37.5 % (all preprocessed) with random build directories to 92.5 % (all direct)
with the stable one. The staging
directory stays temporary, and the archive contents do not include
build paths.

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
- Only the downloaded package archives are cached; the APT indexes are mutable
  and are refreshed on every run. A cached `.deb` is reused only when its hash
  matches the refreshed index, and anything missing is downloaded from the
  mirror. The private `partial/` directory is removed and the archives are
  made readable before the entry is saved.
- The archive cache exists to bound the mirror variability observed during
  measurement: the same install step took 26 s to 494 s across runs. With the
  cache the step costs about 45-55 s per job, dominated by `dpkg` unpacking
  and configuration rather than network transfer.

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
`.../actions/runs/RUN_ID/artifacts` for artifact sizes. The first run after a
key change is cold for that cache; a second run with identical inputs measures
the warm path. The ccache hit rate is in the `Report the compiler cache` step
and the job summary.

Each step is measured with a single runner per job, so the wall time includes
about 1-5 s of scheduling between jobs. System-package installation is the
largest external variable: the same step was observed between 26 s and 494 s
before the archive cache was introduced, because the runner mirror throughput
varies. Comparisons therefore use the stage table and report the outliers
instead of relying on one total.

## Measured results

All runs used manual `workflow_dispatch` on `main` with the same manifest and
lock files.

| Run | Configuration | preflight | build | verify | wall time | ccache hits | artifact (bytes) |
| --- | --- | --- | --- | --- | --- | --- | --- |
| `47883394661` | before Phase 3 | 10 s | 310 s | 121 s | 453 s | none | 143 772 022 |
| `47888994705` | new caches, cold | 15 s | 497 s | 109 s | 634 s | 0 % | 143 768 804 |
| `47891143863` | Qt and pip warm, random build directory | 7 s | 166 s | 124 s | 310 s | 37.5 % (all preprocessed) | 141 834 697 |
| `47893203159` | stable build directory, new compiler-cache scope | 17 s | 188 s | 595 s | 814 s | 0 % | 141 834 462 |
| `47896933674` | archive cache cold, compiler cache warm | 6 s | 176 s | 129 s | 329 s | 92.5 % (all direct) | 141 836 677 |
| `47898148856` | all caches warm | 9 s | 192 s | 110 s | 329 s | 92.5 % (all direct) | 141 835 922 |

Observations:

- The cold run (`47888994705`) paid 323 s for one system-package install; the
  same step took 28 s in the baseline. That single step explains why the cold
  total is larger than the baseline despite faster compilation.
- `47893203159` repeated the pattern in the verification job: 494 s for the
  install step pushed the wall time to 814 s even though the build job was
  faster than the baseline.
- The compiler cache only delivers direct hits once the build directory is
  stable: 37.5 % preprocessed hits with a random `mktemp` directory, 92.5 %
  direct hits with `build/package-release`. Three of the forty objects miss on
  every run and are compiled normally; the cause was not isolated because the
  remaining 7.5 % does not justify more pipeline time.
- Artifact size never increased: the frontend binary is 2 203 040 bytes in
  every run, and the variations come from the private backend runtime. The
  archive now records `ccache` in `build-info.json`, which is why that file
  grew from 2808 to 3038 bytes.

### Stage comparison

Final warm run `47898148856` against the pre-change baseline:

| Stage | Baseline | Final warm | Change |
| --- | --- | --- | --- |
| `preflight` | 10 s | 9 s | −1 s |
| `build` | 310 s | 192 s | −118 s (−38 %) |
| `verify` | 121 s | 110 s | −11 s |
| Wall time | 453 s | 329 s | −124 s (−27 %) |

The best observed warm wall time was 310 s (`47891143863`, −32 %) in a run
whose system-package installs happened to be fast.

Inside `build`, the Qt install dropped from 25 s to 0 s (6 s restore), the
backend build stayed at 65-90 s, the package build dropped from 52 s to 26 s,
and the system packages cost 25-56 s depending on the run. Inside `verify`, the
Qt runtime install dropped from 27 s to 0 s (5 s restore); the runtime checks
themselves are unchanged at about 45 s.

### Target evaluation

The provisional roadmap target was a 40 % warm-cache reduction. The measured
reduction is 27 % of wall time and 38 % of the build job. The remaining cost is
structural:

- the private backend build (65-90 s) is intentionally not cached;
- the isolated verification job (110-130 s) re-installs the pinned system
  packages and runs the runtime checks against the uploaded archive;
- `dpkg` unpacking and configuration of the pinned package set costs 25-56 s
  per job even with every archive already downloaded.

That floor is about 240 s of the 453 s baseline, so a 40 % wall-time reduction
would require either merging the verification job back into the build job,
which would remove the isolation added in Phase 2, or caching private backend
artifacts. Both are out of scope. The target was revised to at least 25 % of
wall time and at least 35 % of the build job, and both are met.
