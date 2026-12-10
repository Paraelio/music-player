<div align="center">

<img src="assets/banner.svg" alt="Paraelio Music banner" width="100%">

# Paraelio Music

**A native YouTube Music player for Linux.**

Listen, discover and manage your music library in a dedicated desktop application, without keeping a browser tab open.

[![Release](https://img.shields.io/github/v/release/Paraelio/music-player?style=flat-square)](https://github.com/Paraelio/music-player/releases/latest)
[![License](https://img.shields.io/github/license/Paraelio/music-player?style=flat-square)](LICENSE)
![Linux](https://img.shields.io/badge/platform-Linux-555?style=flat-square)

[Download](https://github.com/Paraelio/music-player/releases/latest) · [Installation](#installation) · [Getting started](#getting-started) · [Features](#features) · [Documentation](#documentation)

<img src="assets/player.png" alt="Paraelio Music desktop player" width="850">

</div>

## Installation

Install the latest stable release as your regular user:

```sh
curl -fsSL https://raw.githubusercontent.com/Paraelio/music-player/main/install.sh | sh
```

The installer downloads and verifies the latest release. No root privileges are required. Review the [installer source](install.sh) or [download the release manually](https://github.com/Paraelio/music-player/releases/latest).

Check the [runtime requirements](#runtime-requirements), then open **Paraelio Music** from your application menu.

If Paraelio Music is already installed, use **Preferences → Check for updates**
or follow [Migration and updates](docs/MIGRATION.md). The bundled Paraelio Backend
reuses your existing sign-in, session, settings, and local data.

## Getting started

### Sign in
1. Wait for **Paraelio Backend** to start.
2. Open Paraelio Music and click **Account > Sign in**.
3. Select your browser and click **Open YouTube Music**.
4. Sign in to your YouTube Music account in the browser.
5. Return to Paraelio Music and click **Find accounts**.
6. Select your account and confirm.

### Play music

Explore personalized recommendations, browse your library or search for a track. Select a track to start listening, add it to your queue or start a radio to discover related music.

## Features

- **Native desktop experience** — dedicated Linux music application.
- **Personalized discovery** — recommendations based on your YouTube Music account.
- **Music search** — quickly find tracks and collections.
- **Library and history** — access saved music and recently played tracks.
- **Playback queue** — organize and manage upcoming tracks.
- **Track radio** — discover related music from any track.
- **Dynamic appearance** — artwork-driven colors and backgrounds.
- **Session persistence** — resume your listening experience between sessions.
- **Keyboard navigation** — control playback and navigate with shortcuts.
- **Built-in updates** — stay up to date from the application.

<p align="center">
  <img src="assets/queue.png" alt="Playback queue" width="49%">
  <img src="assets/search.png" alt="Music search" width="49%">
</p>

## Runtime requirements

- Linux x86_64.
- Qt 6.8.3 or newer for v1.6.7, with the required QML modules and Wayland or X11 platform support.
- System libarchive and `libmpv.so.2`.
- GNU coreutils, a shell and `tar`.
- `curl` for automatic installation.
- `flock` (util-linux) for uninstallation.

Installation and removal have been tested on Arch Linux. Compatibility with other distributions has not yet been confirmed.

### Manual installation

Download the archive and its SHA-256 checksum from [GitHub Releases](https://github.com/Paraelio/music-player/releases/latest). For example, using version 1.6.7:

```sh
archive=paraelio-1.6.7-linux-x86_64.tar.gz
sha256sum -c "$archive.sha256" &&
  tar -xzf "$archive" &&
  ./paraelio-linux/install.sh
```

Replace the version with the one you downloaded. Do not proceed if checksum verification fails. Run the installer without `sudo`.

## Keyboard shortcuts

| Shortcut | Action |
| --- | --- |
| `Ctrl+F` | Open search |
| `Ctrl+J` | Toggle playback queue |
| `↑` / `↓` | Select a queue entry |
| `Enter` | Submit search or play selected track |
| `Delete` | Remove selected queue entry |
| `←` / `→` | Navigate focused playback controls |
| `F11` | Toggle fullscreen |

## Updates

Open **Preferences → Check for updates** to install the latest version. Your account, preferences, playback history and other personal data are preserved during updates.

Upgrading from an older Paraelio or QuickMusic version? Follow the [migration guide](docs/MIGRATION.md).

## Uninstallation

Open **Preferences → Installation → Uninstall** and confirm. Paraelio Music will close and remove itself. Your account, preferences, playback history and downloaded music are preserved.

If the application cannot be opened or your version does not include this option, follow the [manual uninstallation guide](docs/TROUBLESHOOTING.md).

## Documentation

- [Troubleshooting](docs/TROUBLESHOOTING.md)
- [Migration guide](docs/MIGRATION.md)
- [Technical reference](docs/REFERENCE.md)
- [Testing guide](docs/TESTING.md)
- [Changelog](CHANGELOG.md)
- [Releases](https://github.com/Paraelio/music-player/releases)

## Feedback and contributions

Report bugs, propose improvements or contribute through [GitHub Issues](https://github.com/Paraelio/music-player/issues). For development guidelines, see [AGENTS.md](AGENTS.md).

## License

See [LICENSE](LICENSE) for licensing information and [ARTWORK.md](ARTWORK.md) for artwork attribution.

---

<div align="center">

Developed by <a href="https://github.com/Paraelio">Paraelio</a>.

Paraelio Music is an independent project and is not affiliated with YouTube or Google.

</div>
