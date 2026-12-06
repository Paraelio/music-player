<div align="center">

# Paraelio Music

**A native YouTube Music player for Linux.**

A desktop music experience built with C++ and Qt Quick, featuring artwork-driven visuals, personalized discovery and keyboard-friendly playback controls.

[![Release](https://img.shields.io/github/v/release/Paraelio/music-player?style=flat-square)](https://github.com/Paraelio/music-player/releases/latest)
![Linux](https://img.shields.io/badge/platform-Linux-555?style=flat-square)
![C++](https://img.shields.io/badge/C%2B%2B-17-555?style=flat-square)
![Qt build minimum](https://img.shields.io/badge/Qt%20build-6.7%2B-555?style=flat-square)

[Download](https://github.com/Paraelio/music-player/releases/latest) · [Features](#features) · [Getting started](#getting-started) · [Architecture](#architecture) · [Development](#development)

<img src="assets/player.png" alt="Paraelio Music player" width="850">

</div>

## Overview

Paraelio Music brings YouTube Music to the Linux desktop through a native Qt Quick interface. The interface combines circular album artwork, radial playback progress, a blurred backdrop and colors derived from the current track.

The application separates the graphical interface from playback and account management through Paraelio Backend, a dedicated service responsible for music playback, authentication, library access and session persistence.

## Features

| Feature                  | Description                                                                          |
| ------------------------ | ------------------------------------------------------------------------------------ |
| Native desktop interface | Qt Quick interface with circular artwork, dynamic accents and a compact control bar. |
| Music discovery          | Browse personalized recommendations for your signed-in account.                      |
| Search                   | Search for tracks and collections.                                                   |
| Library and history      | Access your library and playback history.                                            |
| Playback queue           | Append, play and remove individual queue entries, including duplicate tracks.        |
| Track radio              | Start a radio queue from a track or the player.                                      |
| Session persistence      | Account and session state managed by the backend.                                    |
| Keyboard navigation      | Search, queue navigation, playback controls and fullscreen shortcuts.                |
| Backend integration      | Reuse an existing backend service or start the bundled executable automatically.     |

<img src="assets/queue.png" alt="Playback queue">
<img src="assets/search.png" alt="Music search">

## Installation

### Runtime requirements

- Linux x86_64 for the distributed archive.
- Qt runtime at least as recent as the version used to build the archive
  (Qt 6.8.3 for v1.6.2), including Qt Network, Quick, Quick Controls, Layouts,
  Effects, Shapes and the appropriate Wayland or X11 platform plugin.
- System libarchive, `libmpv.so.2`, a shell, GNU coreutils and `tar`.
  Uninstallation also uses `flock` (util-linux).

Archive installation and removal were tested on Arch Linux x86_64 with
Qt 6.12.0 and mpv 0.42.0. Other distributions are not confirmed by these
tests; interactive Wayland and X11 launcher checks remain pending.

### Download and install

1. Download the Linux x86_64 `.tar.gz` archive and its matching `.sha256`
   file from [GitHub Releases](https://github.com/Paraelio/music-player/releases/latest).
2. Open a terminal in the download directory. Verify the checksum, then
   extract and install the archive. For example, for v1.6.2:

   ```sh
   archive=paraelio-1.6.2-linux-x86_64.tar.gz
   sha256sum -c "$archive.sha256" &&
     tar -xzf "$archive" &&
     ./paraelio-linux/install.sh
   ```

   Replace the version in the filename with the one you downloaded. If the
   checksum fails, do not extract or install the archive. Run the installer
   as your regular user, without `sudo`.
3. Open **Paraelio Music** from your application menu. The installer includes
   the backend and registers the desktop launcher.

## Getting started

<<<<<<< Updated upstream
### Sign in
=======
### Quick install (recommended)

```sh
curl -fsSL https://raw.githubusercontent.com/Paraelio/music-player/main/install.sh | sh
```

The installer downloads the latest stable release, verifies its SHA-256
checksum and installs Paraelio Music without sudo.

You can review the [installer source](install.sh) before running it.


### Download
>>>>>>> Stashed changes

1. Open the account dialog using **Sign in** (`Entrar`) or **Account** (`Conta`).
2. Select an installed, supported browser and click **Open YouTube Music**
   (`Abrir YouTube Music`).
3. Sign in to YouTube Music in that browser.
4. Return to Paraelio Music and click **Find accounts** (`Buscar contas`).
5. Select your account and click **Confirm account** (`Confirmar conta`).

No separate OAuth client configuration is required for this flow. The dialog
detects installed browsers and pre-selects the supported desktop default
when available. Supported Flatpak browsers are launched through Flatpak.

### Play music

Browse your recommendations on the home screen or press `Ctrl+F` to search
for a track. Select a track to start playback, or add it to the queue.

For manual account setup, the bundled backend also exposes a CLI:

```sh
"${XDG_DATA_HOME:-$HOME/.local/share}/paraelio-installation/bin/paraelio-runtime/muse-backend" setup
```

## Updates and uninstallation

- **Paraelio Music 1.6.0 and later:** use **Preferences → Check for updates**.
- **Paraelio 1.5.3:** the old updater cannot discover releases after the
  repository transfer. Verify and extract the new release as described above,
  then run `./paraelio-linux/install.sh --update` instead of the fresh installer.
- **QuickMusic:** uninstall using its original installer before installing
  Paraelio Music.

The managed update preserves account, session, history, download and
appearance data and restores the previous version if its startup check fails.
For an existing managed installation, use `--update` rather than uninstalling
first.

To uninstall, close Paraelio Music and run:

```sh
"${XDG_DATA_HOME:-$HOME/.local/share}/paraelio-installation/install.sh" --uninstall
```

Account settings, sessions, history, downloads and cache are preserved.

## Keyboard shortcuts

| Shortcut  | Action                                     |
| --------- | ------------------------------------------ |
| `Ctrl+F`  | Open search                                |
| `Ctrl+J`  | Toggle playback queue                      |
| `↑` / `↓` | Select a queue entry                       |
| `Enter`   | Submit search or play selected queue entry |
| `Delete`  | Remove selected queue entry                |
| `←` / `→` | Navigate focused playback controls         |
| `F11`     | Toggle fullscreen                          |

## Architecture

```mermaid
flowchart TD
    UI[Paraelio Music · C++ / Qt Quick] <-->|Unix socket IPC| Backend[Paraelio Backend]
    Backend --> Music[YouTube Music]
    Backend --> MPV[libmpv]
    Backend --> State[Account and session state]
```

Paraelio Music is the presentation layer. Paraelio Backend handles playback, authentication, library operations and persistent sessions. The two processes communicate over a local Unix socket.

The packaged player automatically starts its bundled backend when necessary, reconnects when the selected socket becomes available and leaves an independently running backend untouched when the window closes.

The backend repository is currently private. Release archives include the executable; building a complete package from source requires access to the backend distribution.

## Development

### Build from source

Requirements: CMake 3.21+, a C++17 compiler, libarchive development files, Qt 6.7+ with Qt Network and the `QtQuick`, `QtQuick.Controls`, `QtQuick.Layouts`, `QtQuick.Effects` and `QtQuick.Shapes` modules.

```sh
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build
```

For an unbundled development build, start `muse-backend serve` separately, then run `./build/paraelio`.

### Tests

See the [testing guide](docs/TESTING.md) for local Python and C++/Qt tests,
packaged validation and the release checklist.

## Documentation

- [Testing guide](docs/TESTING.md) — local tests and release validation.
- [Migration guide](docs/MIGRATION.md) — upgrades and legacy installations.
- [Troubleshooting](docs/TROUBLESHOOTING.md) — launch, dependencies, backend and account diagnostics.
- [Technical reference](docs/REFERENCE.md) — installation, packaging, runtime configuration and release workflows.
- [Changelog](CHANGELOG.md) — user-visible changes.
- [Releases](https://github.com/Paraelio/music-player/releases) — downloadable builds.

## Acknowledgments

The project uses Qt Quick and Paraelio Backend with libmpv for playback.

Paraelio Music is an independent project and is not affiliated with YouTube or Google.
