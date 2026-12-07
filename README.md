<div align="center">

<img src="assets/banner.svg" alt="Paraelio Music banner" width="100%">

# Paraelio Music

**A native YouTube Music player for Linux.**

Enjoy your favorite music, discover new tracks and manage your library through a dedicated desktop experience.

[![Release](https://img.shields.io/github/v/release/Paraelio/music-player?style=flat-square)](https://github.com/Paraelio/music-player/releases/latest)
![Linux](https://img.shields.io/badge/platform-Linux-555?style=flat-square)
[![License](https://img.shields.io/github/license/Paraelio/music-player?style=flat-square)](LICENSE)

[Installation](#installation) · [Features](#features) · [Getting started](#getting-started) · [Documentation](#documentation)

<img src="assets/player.png" alt="Paraelio Music" width="850">

</div>

## Installation

Install the latest stable release with a single command:

```sh
curl -fsSL https://raw.githubusercontent.com/Paraelio/music-player/main/install.sh | sh
```

The installer automatically downloads and verifies the latest release. No root privileges are required.

Once installed, open **Paraelio Music** from your application menu.

Make sure your system meets the [runtime requirements](#runtime-requirements). You can also review the [installer source](install.sh) or [download the release manually](https://github.com/Paraelio/music-player/releases/latest).

## Features

- **Native desktop experience** — a dedicated music application designed for Linux.
- **Personalized discovery** — explore recommendations based on your YouTube Music account.
- **Music search** — quickly find tracks and collections.
- **Library and history** — access your saved music and recently played tracks.
- **Playback queue** — organize and manage upcoming tracks.
- **Track radio** — discover related music from any track.
- **Dynamic appearance** — artwork-driven colors and backgrounds.
- **Session persistence** — resume your listening experience between sessions.
- **Keyboard navigation** — control playback and navigate with keyboard shortcuts.
- **Built-in updates** — stay up to date directly from the application.

<img src="assets/queue.png" alt="Playback queue">

<img src="assets/search.png" alt="Music search">

## Runtime requirements

- Linux x86_64.
- Qt 6.8.3 or newer for the v1.6.4 release, with the required QML modules and Wayland or X11 platform support.
- System libarchive and `libmpv.so.2`.
- GNU coreutils, a shell and `tar`.
- `curl` for automatic installation.
- `flock` (util-linux) for uninstallation.

Installation and removal have been tested on Arch Linux. Compatibility with other distributions has not yet been confirmed.

### Manual installation

1. Download the archive and its SHA-256 checksum from [GitHub Releases](https://github.com/Paraelio/music-player/releases/latest).
2. Verify the checksum.
3. Extract the archive.
4. Run the included installer.

For example, using version 1.6.4:

```sh
archive=paraelio-1.6.4-linux-x86_64.tar.gz
sha256sum -c "$archive.sha256" &&
  tar -xzf "$archive" &&
  ./paraelio-linux/install.sh
```

Replace the version with the one you downloaded. Do not proceed if checksum verification fails.

Run the installer as your regular user, without `sudo`.

## Getting started

### Sign in

1. Open Paraelio Music.
2. Click **Sign in**.
3. Select your browser and click **Open YouTube Music**.
4. Sign in to your YouTube Music account in the browser.
5. Return to Paraelio Music and click **Find accounts**.
6. Select your account and confirm.

### Play music

Explore your personalized recommendations, browse your library or search for your favorite tracks.

Select a track to start listening, add it to your queue or start a radio to discover related music.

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

Open **Preferences → Check for updates** to install the latest version.

Your account, preferences, playback history and other personal data are preserved during updates.

If you are upgrading from an older version of Paraelio or QuickMusic, follow the [migration guide](docs/MIGRATION.md).

## Uninstallation

Open **Preferences → Installation → Uninstall** and confirm the operation.

Paraelio Music will close and remove itself from your system. Your account,
preferences, playback history and downloaded music will be preserved.

If the application cannot be opened or your version does not include this
option, follow the [manual uninstallation guide](docs/TROUBLESHOOTING.md).

## Documentation

- [Troubleshooting](docs/TROUBLESHOOTING.md)
- [Migration guide](docs/MIGRATION.md)
- [Technical reference](docs/REFERENCE.md)
- [Testing guide](docs/TESTING.md)
- [Changelog](CHANGELOG.md)
- [Releases](https://github.com/Paraelio/music-player/releases)

## Feedback and contributions

Found a bug or have a feature suggestion? Open an [issue on GitHub](https://github.com/Paraelio/music-player/issues).

Contributions and feedback are welcome.

## License

See [LICENSE](LICENSE) for licensing information and [ARTWORK.md](ARTWORK.md) for artwork attribution.

---

<div align="center">

Developed by <a href="https://github.com/Paraelio">Paraelio</a>.

Paraelio Music is an independent project and is not affiliated with YouTube or Google.

</div>
