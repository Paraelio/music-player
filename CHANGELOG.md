# Changelog

## [Unreleased]

## [1.6.11]

### Changed

- Bundle Paraelio Backend under its new name. Updates from Paraelio Music
  v1.6.10 keep working and reuse existing accounts, sessions, preferences,
  listening history, and cached or downloaded audio.
- Publish the backend source in [Paraelio/music-backend](https://github.com/Paraelio/music-backend).

## [1.6.10]

This release removes the offline audio downloads feature from the frontend.

### Removed

- Remove the offline audio downloads feature from the frontend, including its
  navigation entry, the `Ctrl+D` shortcut and the downloads dialog. The frontend
  no longer issues the related backend download commands. Audio files downloaded
  previously remain on disk.

## [1.6.9]

This release restores album artwork in album track lists and playback.

### Fixed

- Show the album cover for album tracks that carry no thumbnail of their own,
  in album listings, the playback queue and the now-playing view.

## [1.6.8]

This hotfix addresses YouTube Music playback failures caused by HTTP 403 errors during audio streaming.

### Fixed

- Update the Muse Backend stream extraction dependencies.
- Include yt-dlp's JavaScript challenge-solving dependencies (EJS) in the packaged backend.
- Improve compatibility with YouTube's current streaming infrastructure.

## [1.6.7]

This release fixes Paraelio Music crashing or hanging on exit while writing diagnostics. It supersedes 1.6.5 and 1.6.6, which were tagged but never published because the release verification smoke test failed.

### Fixed

- Stop forwarding Qt messages after logging shutdown so messages emitted while static objects are destroyed cannot reach a destroyed logger and crash or hang Paraelio Music on exit.

## [1.6.6]

> Tagged but not published: the release verification smoke test failed. Use 1.6.7 instead.

This release handles a failed automatic relaunch after update or uninstall transactions.

### Fixed

- Detect a failed automatic relaunch after an update or uninstall transaction, keep the installation outcome unchanged, persist the diagnostic and show manual recovery instructions the next time Paraelio Music starts.

## [1.6.5]

> Tagged but not published: the release verification smoke test failed. Use 1.6.7 instead.

This release adds persistent diagnostics for the application, managed backend and updater.

### Added

- Persistent application, managed backend and updater diagnostics under `${XDG_STATE_HOME:-$HOME/.local/state}/paraelio/logs/`, with severity filtering, bounded rotation, retention and redaction of credentials before writing or forwarding.
- `PARAELIO_LOG_LEVEL` to select the minimum log severity, and documentation for collecting diagnostics.

## [1.6.4]

This release makes the version of the active backend visible in the Preferences footer.

### Added

- Backend version in the Preferences footer, read from the active backend through its existing diagnostics IPC command and refreshed when it reconnects.
- Graceful fallback to `Backend: Versão indisponível` when the backend does not report a version.

## [1.6.3]

This release adds graphical uninstallation for managed installations and refreshes the installation documentation.

### Added

- Graphical uninstallation from **Preferences → Installation → Uninstall**, with explicit confirmation, graceful shutdown and preservation of personal data.
- `uninstall` operation in `paraelio-updater`, serialised with update transactions and the installation runtime lock.
- `install.sh` at the repository root to download and install the latest stable release.

### Changed

- Uninstallation documentation now presents the graphical path first and keeps the terminal installer as a fallback.
- Rewrote the README and installation guides around the current installation, update and removal flows.

## [1.6.2]

This release improves desktop window management and simplifies account integration by removing the redundant Google Desktop OAuth and YouTube Data API v3 connection. Existing YouTube Music functionality remains available through the authenticated browser session.

### Added

- Native window management controls integrated into the main application header:
  - Minimize the application window.
  - Maximize and restore the previous window state.
  - Enter and exit fullscreen mode.
  - Close the application through its existing graceful shutdown path.
- Mouse-accessible window controls while in fullscreen mode.
- Accessible names, tooltips, keyboard focus and keyboard activation for window controls.
- Responsive header layout that adapts to the available window width, including the minimum supported width of 520 pixels.

### Changed

- Extracted the main application header into a dedicated `MainHeader.qml` component, separating window management and navigation from the main application layout.
- Navigation labels are displayed according to the available horizontal space to prevent overlapping interface elements.
- Simplified the account dialog by consolidating authentication and playlist access around the existing YouTube Music session.
- Updated the application reference and testing documentation to reflect the new window controls and account integration.

### Removed

- Removed the optional Google Desktop OAuth connection and its YouTube Data API v3 playlist browser.
- Removed the Google connection entry from the account dialog.
- Removed `GoogleDialog.qml`, `GoogleController` and the associated `PlayerController` property.
- Removed the redundant Google OAuth service from the backend.
- Removed the following obsolete IPC commands:
  - `google_start`
  - `google_status`
  - `google_cancel`
  - `google_disconnect`
  - `google_playlists`
  - `google_playlist_items`
- Removed obsolete OAuth-specific configuration constants, build targets and tests.

### Compatibility

- YouTube Music browser authentication, account discovery, account switching and session persistence remain available.
- Music playback, search, queue management, playlists, personal library, recommendations, favorites, cache and downloads are preserved.
- Playlists continue to be accessible through the authenticated YouTube Music library without requiring a separate Google Cloud OAuth configuration.
- Existing Google OAuth configuration and token files are no longer used but are not automatically deleted.
- Existing F11 and Escape fullscreen behavior is preserved.
- No manual reinstallation or data migration is expected for supported managed installations.
- Third-party clients using the removed Google-specific IPC commands must migrate away from those commands.

### Testing

- Added a dedicated Qt test suite covering the main header layout, window controls, navigation requests and keyboard activation.
- Added layout coverage for narrow and expanded application windows.
- Validated QML loading in an offscreen environment during development.
- The backend removal PR reported 1,412 passing tests and two skipped tests, with Ruff checks passing.
- The release workflow validates the packaged updater, bundled backend, archive integrity and application smoke tests before publication.

### Pull requests

- Frontend: [#51 — Remove redundant YouTube Data API integration](https://github.com/Paraelio/music-player/pull/51)
- Frontend: [#52 — Add window controls to the main header](https://github.com/Paraelio/music-player/pull/52)
- Backend: [#12 — Remove redundant YouTube Data API integration](https://github.com/Caetanoag/muse-backend/pull/12)

**Full Changelog:** https://github.com/Paraelio/music-player/compare/v1.6.1...v1.6.2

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
