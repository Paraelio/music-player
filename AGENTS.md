# Agent guidelines

## Purpose and scope

- Paraelio is a Linux desktop client for YouTube Music: C++17, Qt 6.7+
  (release builds use Qt 6.8.3) and QML. Playback, YouTube Music
  authentication and session persistence belong to `paraelio-backend`; use its
  documented IPC commands instead of reimplementing them.
- `README.md` is user-facing install documentation. Build, package and run
  details are in `docs/REFERENCE.md`; test details are in `docs/TESTING.md`.
  The backend IPC reference is at `../music-backend/API.md` or in the private
  `Paraelio/music-backend` repository.

## Layout

- `src/SocketClient.*`: newline-delimited JSON over a Unix socket, asynchronous
  replies, timeouts and transport errors.
- `src/PlayerController.*`: owns connection/reconnection, playback, queue and
  browsing, and aggregates the other controllers.
- `src/*Controller.*`: account, playlist, lyrics, preferences and update
  logic. `src/Appearance.*` and `src/Artwork.*` handle theming and artwork.
  `qml/` holds the interface, `tests/` the C++/Qt and Python suites,
  `scripts/` packaging and installers, `assets/` icons and screenshots.

## Build and run

```sh
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build
```

- A development build leaves `PARAELIO_BACKEND_DIR` empty: run
  `paraelio-backend serve` separately, then `./build/paraelio`.
- Default socket: `$XDG_RUNTIME_DIR/muse-backend.sock`, falling back to
  `$XDG_CONFIG_HOME/muse-backend/muse-backend.sock`. `--socket PATH` selects a
  specific instance and disables automatic backend startup.
- A package build requires `PARAELIO_BACKEND_DIR` pointing to a checkout containing
  an executable `dist/paraelio-backend` and `LICENSE`, plus
  `-DCMAKE_INSTALL_BINDIR=bin` (see `docs/REFERENCE.md`).

## Tests

- Use a separate Ninja build directory for tests; do not reuse the normal
  development or release build.

```sh
cmake -S . -B build/tests -G Ninja -DBUILD_TESTING=ON -DCMAKE_BUILD_TYPE=Debug
cmake --build build/tests --parallel 2
ctest --test-dir build/tests --output-on-failure
```

- Run one suite with `ctest --test-dir build/tests -R '^account$' --output-on-failure`.
  Registered names: `discovery`, `runtime_recovery`, `account`, `main_header`,
  `browser_catalog`, `playlist`, `preferences`, `lyrics`, `updaters`,
  `appearance`. Note `updaters` is the `update_test` target, so
  build that target before running it alone.
- Python suite: `python3 -m unittest discover -s tests -v`. The publisher tests
  use a fake `gh` and do not touch GitHub.
- New test executables and their `add_test` entries must be added manually to
  `CMakeLists.txt`. GUI tests run offscreen: CMake sets
  `QT_QPA_PLATFORM=offscreen` (and usually `QT_QUICK_BACKEND=software`).

## CMake and QML gotchas

- Every QML file and C++ source used by the app or a test must be listed in
  `qt_add_qml_module` in `CMakeLists.txt`; `qml/Theme.qml` is a QML singleton.
- `build/` is gitignored generated output, including copies of the QML files.
  Never edit files under `build/`; edit the sources and rebuild.

## Behavioral invariants

- Preserve the backend's newline-delimited JSON protocol, with one request and
  one response per connection. Validate replies before applying state, and
  keep credentials and authenticated URLs out of logs.
- Treat `events` as a signal to refresh snapshots. Discard stale replies after
  reconnecting, and associate queue snapshots and entry IDs with the current
  server instance.
- Queue indices refer to current visible order. Use entry IDs to target
  individual occurrences, including duplicate tracks. A track can keep playing
  after its queue occurrence is removed.
- A timed-out backend mutation may have succeeded. Refresh the relevant state
  before retrying.

## Conventions

- Respond to the user in Brazilian Portuguese; write code, identifiers,
  comments and technical documentation in English.
- Use Conventional Commits. Keep the `project(... VERSION ...)` in
  `CMakeLists.txt`, the `CHANGELOG.md` section and the release tag in sync:
  `scripts/publish-release.sh` derives release notes from the changelog heading
  `## [X.Y.Z]` and rejects a mismatched tag.
- Releases are published by tagging `vX.Y.Z` on `main`; the release workflow
  builds, validates and publishes. Do not use a production tag to test the
  local publisher.
