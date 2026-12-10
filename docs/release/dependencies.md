# Pinned release dependencies

The release pipeline builds from exactly the inputs recorded in
[`release.lock.json`](../release.lock.json). Changing an application version or
a source file does not change these inputs; changing any of them requires an
explicit manifest update.

## Files

| File | Purpose |
| --- | --- |
| `release.lock.json` | Backend commit, Qt/Python/tool versions, runner image, system package list, lock file locations and the legacy verification version. |
| `release/toolchain-requirements.txt` | Hash-locked Python closure for `aqtinstall`. Installed with `pip --require-hashes`. |
| `release/backend-requirements.txt` | Hash-locked Python closure for the pinned backend, including the `binary` and `dev` extras and the `hatchling` build backend. Installed with `pip --require-hashes`. |
| `scripts/validate_release_inputs.py` | Validates the manifest, lock files, tag/version/changelog consistency and, with `--runtime`, the installed toolchain and runner image. |
| `scripts/verify-release.sh` | Verifies a built archive and its installation, update and runtime behavior on the isolated verification runner. |
| `tests/strict_unittest.py` | Runs a unittest suite and fails when any case is skipped. |

The workflow installs `release/toolchain-requirements.txt`, validates the
runner and toolchain against `release.lock.json`, checks out the backend
commit after confirming it exists through the GitHub API, and installs
`release/backend-requirements.txt` before building the backend. The backend
project itself is installed with `--no-deps --no-build-isolation`; all of its
dependencies come from the hash-locked file.

`scripts/package-release.sh` revalidates the manifest and tag, rejects a
backend checkout whose `HEAD` differs from `backend.commit`, and records the
manifest plus the actual runner image and system package versions in
`paraelio-linux/build-info.json` inside the archive.

## Updating the backend

The private source repository is `Paraelio/paraelio-backend`. When integrating
the rename, merge the backend change and verify the commit on the destination
repository's `main` after the transfer. If the merge rewrites the SHA, update
`backend.commit` before integrating the frontend. Configure
`PARAELIO_BACKEND_READ_TOKEN` in the `release-build` environment with Contents
read permission for that repository. Confirm preflight can access the pinned
commit before tagging a release.

1. Select a commit that is on the backend `main` branch and whose own tests
   pass. Record the full 40-character SHA.
2. Update `backend.commit` in `release.lock.json`. Never use a branch or tag
   name.
3. Check out that exact commit and regenerate the backend lock with Python
   3.12.16 and `pip-tools==7.5.2`:

   ```sh
   backend=/path/to/paraelio-backend
   work=$(mktemp -d)
   printf 'hatchling>=1.14\n' > "$work/build.in"
   docker run --rm -v "$backend:/src" -v "$work:/work" \
     python:3.12.16-slim sh -c \
     "pip install --quiet pip-tools==7.5.2 &&
      cd /src &&
      pip-compile --no-header --generate-hashes --allow-unsafe \
        --extra binary --extra dev \
        --output-file=/work/backend-requirements.txt \
        pyproject.toml /work/build.in"
   ```

4. Replace `release/backend-requirements.txt` with the generated file and
   restore this header:

   ```text
   # Python dependencies for the pinned Paraelio Backend build (binary and dev extras).
   # Regeneration steps are documented in docs/release/dependencies.md.
   #
   ```

5. Open one pull request containing the manifest and lock changes. The
   release workflow will reject a backend checkout that does not match the
   manifest.

Never edit `release/backend-requirements.txt` by hand. A range, an unpinned
transitive dependency, a package without a SHA-256 hash or a URL source fails
validation and `pip --require-hashes`.

## Updating the toolchain

1. Update the relevant value in `release.lock.json`:
   `toolchain.python`, `toolchain.qt`, `toolchain.aqtinstall`,
   `toolchain.cmake`, `toolchain.ninja`, `toolchain.gcc`, `toolchain.tar` or
   `toolchain.jq`.
2. Update `runner.image` to the image advertised by the
   [Ubuntu 24.04 runner image](https://github.com/actions/runner-images/blob/main/images/ubuntu/Ubuntu2404-Readme.md)
   after reviewing its tool versions. The workflow refuses to build on a
   different image.
3. If the Qt or `aqtinstall` versions change, regenerate the toolchain lock:

   ```sh
   work=$(mktemp -d)
   printf 'aqtinstall==3.3.0\n' > "$work/toolchain.in"
   docker run --rm -v "$work:/work" python:3.12.16-slim sh -c \
     "pip install --quiet pip-tools==7.5.2 &&
      cd /work &&
      pip-compile --no-header --generate-hashes \
        --output-file=toolchain-requirements.txt toolchain.in"
   ```

   Replace the `aqtinstall` pin with the selected version and keep this
   header in `release/toolchain-requirements.txt`:

   ```text
   # Python dependencies for the release toolchain (aqtinstall and its closure).
   # Regeneration steps are documented in docs/release/dependencies.md.
   #
   ```

4. Keep `system_packages` in the manifest in sync with the dependencies
   required by the package and its runtime tests. The workflow installs that
   list with `apt-get`; the validator checks that every listed package is
   installed, and the build manifest records the versions actually used.
   `binutils` is required because PyInstaller needs `objdump` and package
   verification uses `readelf`. `ccache` is the frontend compiler cache; it
   never sees the private backend build.

## Build caches

The release workflow caches the Qt SDK, pip downloads, the downloaded Ubuntu
package archives and frontend compiler objects using keys derived from public
release inputs. Cache misses fall back to the normal install, and no cache
contains private backend sources or build products. The key inputs,
invalidation rules, compiler-cache settings and measurement method are
documented in [`performance.md`](performance.md).

`scripts/install-release-dependencies.sh` installs `system_packages` and
`scripts/install-qt.sh` installs `toolchain.qt`; both read the manifest and fall
back to the normal install on a cache miss. The build and verification jobs
restore the caches through the `setup-release-environment` composite action
described in [`architecture.md`](architecture.md).

## Updating the legacy verification baseline

`verification.legacy_version` selects the published release used by the
updater migration test. The verification job downloads
`paraelio-VERSION-linux-x86_64.tar.gz` from that release and fails if it is
missing. When a newer release becomes the supported migration baseline, update
the field and keep the selected release published; do not point it at an
unpublished or deleted version.

Validate a local manifest without requiring the CI runner:

```sh
python3 scripts/validate_release_inputs.py --tag v1.6.4
```

Use `--runtime` only on the pinned runner or an equivalent environment; it
rejects a different Python patch, tool versions, runner image or missing
system packages.

## Remaining non-reproducibility

- PyInstaller output is not bit-for-bit reproducible: the standalone backend
  may embed timestamps and build paths, so the archive checksum is expected to
  change between otherwise identical builds.
- `apt-get` resolves the current Ubuntu archive packages. Their versions are
  recorded in `build-info.json`, but the package indexes themselves are not
  snapshotted.
- The GitHub-hosted `ubuntu-24.04` label is mutable. The exact image version is
  validated and recorded, but an image can be withdrawn or replaced.
- The runner's bootstrap `pip` is not part of the lock files; the lock closure
  is installed with the `pip` provided by `actions/setup-python`.
- The frontend/backend IPC contract has no version number. Compatibility is
  covered by the backend's packaged integration tests and
  `tests/smoke_release.py`, which run against the pinned backend commit.

These gaps are recorded here so later phases can measure any attempt to close
them instead of treating the current build as fully reproducible.
