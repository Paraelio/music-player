# Changelog

## [Unreleased]

### Added

- The main header now provides minimize, maximize or restore and close controls
  alongside the fullscreen toggle. The controls show tooltips, expose accessible
  names, support keyboard activation and remain usable at the minimum window
  width.

### Removed

- Remove the optional Google Desktop OAuth connection and its YouTube Data
  API playlist browser from the account dialog. Playlists remain available
  through the authenticated YouTube Music library, and no Google Cloud
  configuration is required.

## [1.6.1]

This release updates the interface to call the playback service **Paraelio
Backend**, while preserving the existing runtime contract.

### Changed

- The lyrics, downloads, Google connection and playback status messages now
  label the service as **Paraelio Backend** instead of **Muse Backend**.
- User-facing diagnostics for startup failures, playback recovery, backend
  extraction and updates now refer to `paraelio-backend`.
- The runtime recovery test asserts the updated diagnostic text.

### Compatibility

- The bundled service remains `paraelio-runtime/muse-backend`, its socket
  remains `muse-backend.sock` (or
  `$XDG_CONFIG_HOME/muse-backend/muse-backend.sock`), and build metadata keeps
  the `muse_backend` key. `MUSE_BACKEND_DIR` and the package layout are
  unchanged.
- There are no protocol, storage-format or configuration changes. Existing
  accounts, sessions, downloads, playlists, cache and preferences are
  preserved.

### Validation

- Built the test configuration with
  `cmake --build build/tests --parallel 2`.
- Ran `ctest --test-dir build/tests --output-on-failure`: 11/11 tests passed.
## [1.6.0]

Paraelio Music is the new name of Paraelio. This release changes the
user-facing identity and fixes update discovery for future versions while
preserving existing data and integrations.

### Highlights

- The interface, application menu, dialogs, documentation and release titles
  now use **Paraelio Music**.
- Automatic update discovery uses the canonical `Paraelio/music-player`
  endpoints and validates redirects against the repository path, GitHub asset
  hosts, HTTPS and the redirect limit.
- Existing Paraelio 1.5.3 installations can move to 1.6.0 with the verified
  in-place `install.sh --update` path. Automatic discovery from 1.5.3 remains
  unavailable because the legacy updater rejects the transferred-repository
  redirect.

### Compatibility

- Executables remain `paraelio` and `paraelio-updater`. The installation root,
  desktop file, icon ID, QML module and backend identity are unchanged.
- Accounts, sessions, history, playlists, downloads, cache and appearance
  preferences are preserved.
- Archives remain `paraelio-<version>-linux-x86_64.tar.gz` with the
  `paraelio-linux/` root, schema 1 `update.json` and `Paraelio <version>` CLI
  output.

### Validation

- Added coverage for the published 1.5.3 archive, incompatible platforms,
  malformed manifests and malformed archives.

## [1.5.3]

### Changed

- Default to Vulkan for Qt Quick rendering on Linux, while preserving an
  explicitly configured `QSG_RHI_BACKEND`. This does not change the playback
  backend or add a new application dependency.

### Fixed

- Initialize the graphics backend inside `main()`, before constructing
  `QGuiApplication`, rather than placing executable statements at file scope.

### Performance investigation

- An initial observation of approximately 500 MB of RAM prompted a process
  breakdown using `ps`. The Qt/QML frontend accounted for approximately 73%
  of the combined RSS of the three identified processes.
- Inspection with `pmap` revealed substantial resident mappings associated
  with Mesa/Gallium and LLVM. Qt scene graph diagnostics (`QSG_INFO=1`)
  confirmed hardware-accelerated OpenGL on Intel Raptor Lake-P graphics.
- Switching to Vulkan through `QSG_RHI_BACKEND=vulkan` allowed a reversible
  experiment before changing the source code. The observed frontend RSS
  decreased from 266.8 MiB to 146.0 MiB (approximately 45.3%, or 120.8 MiB).
  The Vulkan sample reported 88.6 MiB PSS, including 48.0 MiB anonymous PSS.
- These are individual observations on one Linux system, not a controlled
  benchmark. OpenGL PSS was not recorded, and identical application state
  was not established. The original 500 MB observation was not fully
  reconciled, and no memory leak was demonstrated.

### Follow-up validation and improvements

- Repeat cold-start and playback measurements under identical conditions,
  recording total frontend and backend RSS/PSS, CPU and GPU utilization.
- Monitor memory growth during extended playback, browsing and artwork
  loading; investigate unbounded caches or retained components if indicated.
- Test Vulkan across Intel, AMD and NVIDIA graphics and different drivers
  and Linux environments. Assess systems without a usable Vulkan driver.
- Consider automatic OpenGL fallback and a persistent graphics API selector.
  Until then, users can manually select OpenGL with
  `QSG_RHI_BACKEND=opengl paraelio`.

## [1.5.2]

### Changed

- Rename QuickMusic to Paraelio, including the executable, package, desktop
  entry, QML module, and installation paths. Existing users must reinstall
  manually; the previous updater cannot install renamed packages.
- Adopt the Paraelio logo set as the application icon and repository artwork,
  replacing the previous placeholder icon.

## [1.5.1]

### Fixed

- Find LibreWolf accounts when the browser keeps its profiles in the nested
  `librewolf/librewolf` XDG configuration directory, including Flatpak
  installations. Requires Muse Backend 1.4.1.

## [1.5.0]

### Added

- Discover installed browsers from XDG desktop entries and the system default
  from `mimeapps.list`, marking unavailable choices and pre-selecting the
  default browser.
- Launch native and Flatpak browsers through their desktop entries instead of a
  hard-coded executable list.
- Explain account lookup and setup failures with the backend's typed error
  codes, while keeping the previous behavior with older backends.

## [1.4.5]

### Fixed

- Recognize managed installations reached through a symlinked parent directory
  and resolve desktop and icon links by their destinations. Explain why
  automatic updates are unavailable instead of showing a generic message.
- Discover updates from a static release manifest without consuming the GitHub
  REST API quota. Preserve version, platform, size and checksum validation.
- Retry release draft discovery when GitHub has not listed a newly created draft.

## [1.4.1]

### Fixed

- Extract the bundled Muse Backend in a private user cache when launching
  Paraelio or checking an update. Report when the cache is unavailable or
  out of space.
- If v1.4.0 cannot verify the update because its temporary directory is
  unwritable, run `./install.sh --update` from the verified v1.4.1 archive.

## [1.4.0]

### Added

- Check GitHub Releases in Preferences and download verified Linux x86_64
  updates for the per-user desktop installation. Install Paraelio and the
  bundled Muse Backend together and restart from the existing launcher.
- Migrate a v1.3.0 desktop installation with the v1.4.0 archive's installer
  using `--update`. The update preserves user data and restores the previous
  bundle if the replacement fails its local startup check.

## [1.3.0]

### Added

- Connect a locally configured Google Desktop OAuth client from the account
  dialog and browse official YouTube playlists and items with read-only access.
- Show consent, denial, cancellation, timeout and expired authorization
  states. Disconnect Google separately from the YouTube Music playback
  account. The app requires a locally configured Desktop OAuth client.

## [1.2.0]

### Added

- Open **Downloads** (Ctrl+D) to preview, save and play eligible Wikimedia
  Commons audio offline. The library retains the creator, source page and
  license. Transfers show progress and support cancellation and retry.
- Play and remove saved recordings without a network connection. Saved
  recordings remain available after clearing the streaming cache.

## [1.1.0]

### Added

- Open **Letra** on the Now Playing screen to see time-synchronized lyrics
  or plain text. The panel follows playback across pauses and seeks, shows
  provider attribution, and lets you scroll independently and resume following.
- Lyrics require a compatible Muse Backend. The panel reports unavailable
  and instrumental tracks and offers a retry after lookup errors.

## [1.0.0]

### Added

- Linux desktop player for YouTube Music through `muse-backend`, with artwork,
  playback controls, seeking, volume, shuffle, repeat, and fullscreen mode.
- Search for songs, videos, albums, artists, and playlists. Browse your
  library and listening history, and play or queue tracks and collections.
- Open search with Ctrl+F, toggle fullscreen with F11, and open the queue
  with Ctrl+J. Play, move, or remove individual queue entries, including
  duplicate tracks, or clear the entire queue.
- Optional Linux package with a bundled backend. Paraelio reuses a service
  on the default socket or starts its bundled backend if the socket is
  unavailable at startup. It reconnects after interruptions and shuts down
  the process it started when the window closes. Use `--socket` to select
  a specific backend instance.
- Browse personalized recommendations from the Home page, open supported
  collections, and start a radio from a track. Failed or empty radio lookups
  leave the current playback queue intact.
- Publish a versioned Linux x86_64 archive from a Paraelio version tag.
  Each build bundles the latest Muse Backend from `main`, records both source
  revisions, and includes a SHA-256 checksum.
- Shell, Python, and C++ installers for per-user and system-wide installations.
  Use `--check` to verify the installed executables and backend license.
- Playback preferences for autoplay, YouTube Music history sync, and MPRIS,
  with an in-app restart for the bundled backend started by Paraelio.
- Browser sign-in, account selection, reauthentication, and sign-out from
  the app.
- Private playlist creation, renaming, and deletion, plus track addition and
  removal with support for duplicate occurrences.
- Per-user Linux application-menu installation from the release archive.
- Audio cache usage, enablement, and confirmed clearing from Preferences.
- Optional pywal appearance with the existing artwork-derived theme as
  the default and fallback.
- GPLv3 license and artwork credits included in the Linux package.

### Changed

- The app is now named Paraelio. Launch it with `paraelio`. Packaged
  installations keep the bundled backend in `paraelio-runtime/` beside
  the executable.
