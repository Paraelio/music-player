# Paraelio Music
Paraelio Music is a Linux desktop player for YouTube Music. Browse personalized
recommendations, search for tracks and collections, and manage the playback
queue. Paraelio Backend (`paraelio-backend`) handles playback, authentication, library access, and
session persistence.
The Qt Quick interface features circular artwork, a blurred backdrop,
artwork-derived accents, and a compact control bar.
The radial markers show track progress.
## Install from a release archive
Download the Linux x86_64 archive and its matching checksum from
[GitHub Releases](https://github.com/Paraelio/music-player/releases/latest).
In the download directory, verify the checksum and run the installer as your
regular user. Replace the example version with the downloaded version.
```sh
archive=paraelio-1.6.7-linux-x86_64.tar.gz
sha256sum -c "$archive.sha256" &&
  tar -xzf "$archive" &&
  ./paraelio-linux/install.sh
```
Open **Paraelio Music** from the application menu. The installer registers the
launcher and its icon and copies Paraelio Music, the bundled backend, and its
license into `paraelio-installation/` under your XDG data directory. It
uses the `XDG_DATA_HOME` of your desktop session, or `~/.local/share` by
default. The extracted archive can be removed after installation.
Use the [account dialog](#account-and-browser-discovery) for normal sign-in.
The packaged backend also provides a CLI setup alternative:
```sh
"${XDG_DATA_HOME:-$HOME/.local/share}/paraelio-installation/bin/paraelio-runtime/paraelio-backend" setup
```
If the installation was updated by the v1.6.10 updater, use `muse-backend` in
that path until the next update. See [Migration and updates](MIGRATION.md).

To uninstall, use **Preferences → Installation → Uninstall** in the running
application. When the application cannot be opened, close every window and run
the installed copy of the installer instead.
```sh
"${XDG_DATA_HOME:-$HOME/.local/share}/paraelio-installation/install.sh" --uninstall
```
Both paths serialise with the installation runtime lock and refuse to remove
files while another managed instance or update transaction is active.

To upgrade an existing installation in place, extract the newer archive and run
`./paraelio-linux/install.sh --update`. Do not uninstall first. The updater
validates the bundle, replaces the managed installation atomically and restores
the previous version if the new build fails its startup check. Paraelio 1.5.3
cannot discover releases after the repository transfer to
`Paraelio/music-player`; use the same `--update` command for that manual
recovery. Accounts, settings, history, downloads and cache are preserved.

Removal preserves account settings, sessions, history, downloads and cache.
See [Migration and updates](MIGRATION.md) for version-specific instructions.

## Runtime requirements

The installer needs a shell and GNU coreutils, and extraction uses `tar`.
Uninstallation also requires `flock` (util-linux). Install a Qt runtime at least
as recent as the Qt version used to build the archive, with the QML modules
listed under [Build](#build) and the Qt platform plugin for your Wayland or
X11 session. The release workflow uses Qt 6.8.3; Qt 6.7 is the source build minimum,
not a guarantee that release binaries run on Qt 6.7. The frontend/updater
uses libarchive, and the bundled backend needs system `libmpv.so.2`.
Install these dependencies using your distribution's packages. Package
names and Qt versions vary between distributions; check the available version
and QML modules before installing. See [Troubleshooting](TROUBLESHOOTING.md).
The archive install and removal were tested on Arch Linux x86_64 with Qt
6.12.0 and mpv 0.42.0. Launcher discovery and icon lookup were checked with
GIO and GTK. Interactive Wayland and X11 menu launch and close checks are
pending. Other distributions have not been confirmed by these tests.

## Build
Install CMake 3.21 or newer, a C++17 compiler, libarchive development
files (for example, `libarchive-dev` on Debian/Ubuntu), and Qt 6.7 or newer with Qt
Network and the `QtQuick`, `QtQuick.Controls`, `QtQuick.Layouts`,
`QtQuick.Effects`, and `QtQuick.Shapes` QML modules.
```sh
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build
```
Use this build with a separately running `paraelio-backend` service.
Build with Qt Test to check discovery against a simulated backend. These
tests require a local Unix socket.
```sh
cmake -S . -B build/tests -DBUILD_TESTING=ON
cmake --build build/tests
ctest --test-dir build/tests --output-on-failure
```
## Package for Linux
Packaging expects `dist/paraelio-backend` and `LICENSE` in the directory passed
as `PARAELIO_BACKEND_DIR`. To build the backend from source, follow the
[standalone build instructions](https://github.com/Paraelio/music-backend/blob/main/DEVELOPMENT.md#development-validation-and-packaging)
in the private `Paraelio/music-backend` repository. The commands below assume
the backend is checked out at `../music-backend`. Set `PARAELIO_BACKEND_DIR` to its
absolute path if you use a different location.
```sh
cmake -S . -B build/package -DCMAKE_BUILD_TYPE=Release \
  -DPARAELIO_BACKEND_DIR="$PWD/../music-backend" -DCMAKE_INSTALL_BINDIR=bin
cmake --build build/package
cmake --install build/package --prefix "$PWD/build/paraelio-linux"
tar -czf build/paraelio-linux.tar.gz -C build paraelio-linux
```
The archive contains a relocatable directory. Keep `paraelio-runtime/` beside
`paraelio` after extracting or moving it. That runtime directory contains the
backend executable and its license.
The target system needs the Qt runtime modules listed under [Build](#build)
and the system libarchive and `libmpv` shared libraries. Build both executables for the target
architecture and a compatible Linux distribution.
From the checkout, extract the archive and launch Paraelio Music. Use the
account dialog to sign in. The backend uses its usual XDG locations for
account and session files.
```sh
tar -xzf build/paraelio-linux.tar.gz
./paraelio-linux/bin/paraelio
```
## Automated releases
The [release workflow](../.github/workflows/release.yml) builds on an Ubuntu
24.04 x86_64 runner with Qt 6.8.3. Every build input is pinned in
[`release.lock.json`](../release.lock.json): the Paraelio Backend commit, the Python
patch, Qt and `aqtinstall`, the CMake/Ninja/GCC/tar/jq versions and the runner
image. The Python dependency closures are hash-locked in `release/` and
installed with `pip --require-hashes`; see
[Pinned release dependencies](release/dependencies.md) for the update process.
The archive records both source commits and versions in
`paraelio-linux/build-info.json` (`paraelio` and `paraelio_backend`), together
with the manifest and the runner and system package versions actually used.
The release archive preserves the legacy backend filename and `muse_backend`
metadata for the v1.6.10 updater. The target system provides Qt and
`libmpv` as described under [Package for Linux](#package-for-linux).
The workflow runs preflight, build, isolated verification and publication as
separate jobs. Preflight rejects an invalid ref, tag, version, changelog,
pinned input or commit check before installing system packages or compiling.
A clean verification runner then checks the archive format, dynamic library
resolution, Qt/QML startup, backend IPC, installation, updater recovery and
migration from the supported legacy release; see
[Release validation and isolation](release/verification.md).
Set up the `release-build` GitHub Actions environment in the Paraelio Music
repository. Allow `main` and version tags from trusted maintainers. Add
`PARAELIO_BACKEND_READ_TOKEN` as an environment secret with read-only Contents
access to `Paraelio/music-backend`. If the secret is unset, the workflow
uses the existing `MUSE_BACKEND_READ_TOKEN` during the transition. Preflight
verifies the canonical repository name, private visibility, and that the
pinned commit is on `main`. Build and verification check out the same repository
and SHA without persisting credentials. The publishing job uses the Paraelio
Music workflow token with Contents write access.
Run **Build and release Paraelio Music** manually on `main` to build and test
the archive as a workflow artifact. For a release, set the Paraelio Music
version in `CMakeLists.txt`, update the changelog, then push the corresponding
`vMAJOR.MINOR.PATCH` tag on a commit in `main`. The workflow validates the
manifest, tag, version and changelog before installing system packages or
compiling. Selecting that tag in a manual run also builds and publishes its
release. A retry replaces the assets of an incomplete workflow draft as a pair.
Published releases keep their original assets.
Download both release assets into the same directory, then verify and
extract the archive. Substitute the published version if it differs.
```sh
archive=paraelio-1.6.7-linux-x86_64.tar.gz
sha256sum -c "$archive.sha256" &&
  tar -xzf "$archive" &&
  cat paraelio-linux/build-info.json
```
## Install on Linux
After compiling the package build, choose one of these installers and run it
from the checkout root. Each uses `build/package` by default and installs a
launcher named `paraelio`.
```sh
./scripts/install.sh --local
./scripts/install.py --local
c++ -std=c++17 -O2 "$PWD/scripts/install.cpp" -o build/install-paraelio
./build/install-paraelio --local
```
The C++ compile command uses the absolute source path so the installer can
find the checkout when launched from another directory. The Python installer
requires Python 3.
All three installers accept the same options. Use `--local` to install under
`$HOME/.local/bin` or `--global` to install under `/usr/local/bin`. Run the
installer as your regular user. For a global install it calls `sudo` when
copying to a destination that requires elevated permissions. Use `--help` to
see the available options.
Use `--build-dir PATH` to select another compiled package build. The build
must have `PARAELIO_BACKEND_DIR` set and `CMAKE_INSTALL_BINDIR=bin`.
```sh
./scripts/install.sh --local --build-dir "/path/to/package build"
./scripts/install.py --local --check
./build/install-paraelio --global --check
```
Installation places `paraelio-runtime/paraelio-backend` and
`paraelio-runtime/LICENSE` next to `paraelio` in the selected bin directory.
The installers check that both executables run with `--version` and that the
license is readable and nonempty. Use `--check` with either destination to run
these checks on an existing installation without copying files or accessing
the build. The version checks do not cover playback sessions, login, or all
runtime dependencies.
## Account and browser discovery

The account dialog lists the browsers accepted by the running backend. Each
browser is checked against XDG desktop entries and the executables on `PATH`,
so an entry that is not installed is marked as such. Flatpak exports are
recognized through `X-Flatpak` and launched with `flatpak run`.

The dialog reads `x-scheme-handler/https` (falling back to
`x-scheme-handler/http`) from `mimeapps.list` to pre-select the desktop's
default browser. When that default is not a supported browser, the dialog
explains why and leaves the choice to the user.

Account lookups and setup requests use the backend's typed error codes when
available. Older backends keep the previous behavior: a static browser list and
generic error messages. Sign in to YouTube Music in the selected browser, then
return to Paraelio Music to search for the account.

## Run
The packaged Paraelio Music reuses a backend listening on the default socket. If
the socket is missing or refuses the first connection, Paraelio Music starts the
bundled backend. Closing the window gives a backend started by Paraelio Music up
to 10 seconds to shut down and save the session. An already running service
continues running after Paraelio Music closes.
For a development build with an empty `PARAELIO_BACKEND_DIR`, set up your account
with `paraelio-backend setup` if needed. Start `paraelio-backend serve` in one terminal
and run `./build/paraelio` in another.
Paraelio Music uses `$XDG_RUNTIME_DIR/muse-backend.sock` by default. If
`XDG_RUNTIME_DIR` is unset, it uses
`$XDG_CONFIG_HOME/muse-backend/muse-backend.sock`, with `~/.config` as the
default configuration base. Pass `--socket /path/to/muse-backend.sock` to use
a specific instance and disable automatic backend startup. The player
reconnects when the selected socket becomes available.
- **Ctrl+F** opens search. Press **Enter** to submit.
- **Ctrl+J** opens or closes the playback queue. Use **↑/↓** to select a track,
**Enter** to play it, and **Delete** to remove it.
- **←/→** move between the main playback controls when they have focus.
- **F11** toggles fullscreen. Pass `--fullscreen` to start in fullscreen.
The header also provides minimize, maximize or restore, and close controls,
including while the window is fullscreen.
Playing a track from search, library, or history replaces the current queue.
Use **Adicionar à fila** to append tracks and keep the current playback. In the
queue, play and remove operations use occurrence IDs so duplicate tracks can be
managed individually.
Open **Início** to browse recommendations for your signed-in account. Select a
track to play it or a supported collection to browse it. Choose
**Iniciar rádio** on a track or in the player to replace the queue with radio
tracks. A failed or empty radio lookup leaves playback and the queue in place.
These actions require a backend with the `home` and `radio` IPC commands.
See the [changelog](../CHANGELOG.md) for user-visible changes and the
[backend IPC reference](https://github.com/Paraelio/music-backend/blob/main/API.md)
for the protocol used by Paraelio Music.

## Logging and diagnostics
Paraelio Music, its managed backend process and the updater write diagnostic
records to
`${XDG_STATE_HOME:-$HOME/.local/state}/paraelio/logs/paraelio.log`. The active
file is rotated at 1 MiB, three rotated files are kept and rotated files older
than 14 days are removed. Backend standard output and standard error are
captured into the same log, so startup, communication and exit failures remain
available after the application closes. The updater runs in a separate process
and writes to the same location, so update failures survive a restart.
Records are also forwarded to the terminal on standard error. Standard output
keeps the machine-readable contracts of `--version` and `--update-probe`.
Set `PARAELIO_LOG_LEVEL` to `debug`, `info`, `warning` or `critical` to change
the minimum severity; the default is `info`. If the log directory or file
cannot be written, the application keeps running and prints diagnostics to the
terminal only.
Messages are sanitized before they are persisted or forwarded: cookies,
authorization headers, tokens, passwords and credentials embedded in URLs are
replaced with `[redacted]`. Review a log before sharing it and remove any
personal information that sanitization cannot recognize.
The standalone `paraelio-backend` service has its own logging configuration; this
section covers the backend process managed by Paraelio Music.
