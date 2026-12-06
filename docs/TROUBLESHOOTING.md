# Troubleshooting

## Installation or launch fails

- Confirm you downloaded the Linux x86_64 archive and its matching checksum.
- Run `sha256sum -c <archive>.sha256` with the actual checksum filename
  in the download directory. Do not install an archive that fails verification.
- Install the required Qt runtime, QML modules, platform plugin, libarchive
  and `libmpv.so.2` from your distribution. See [runtime requirements](REFERENCE.md#runtime-requirements).
- Run the archive installer as your regular user, not with `sudo`.
- If the installation directory is occupied, identify the existing installation
  and follow the [migration guide](MIGRATION.md). Do not delete user data.

To diagnose a launcher failure, start the installed binary from a terminal:

```sh
root="${XDG_DATA_HOME:-$HOME/.local/share}/paraelio-installation"
"$root/bin/paraelio"
```

For a missing Qt platform plugin, repeat with `QT_DEBUG_PLUGINS=1`.
Inspect the output for missing libraries or QML modules. A version check
alone does not establish that a graphical session or playback will work.

## Backend does not connect

The packaged player normally starts its bundled backend automatically.
Check the binary is present and reports its version:

```sh
root="${XDG_DATA_HOME:-$HOME/.local/share}/paraelio-installation"
"$root/bin/paraelio-runtime/muse-backend" --version
```

Close the player before testing the backend separately. If no independent
backend is already running, start it in a terminal:

```sh
"$root/bin/paraelio-runtime/muse-backend" serve
```

Inspect the terminal output, then open the player in another terminal.
Stop the manually started service with Ctrl+C when finished. Do not delete
socket files while their service is running. See [Run](REFERENCE.md#run)
for default socket locations and external backend behavior.

## Account not found or session expired

Select an installed, supported browser in the account dialog, open YouTube
Music, sign in, then return to the player to find and confirm your account.
Use the same browser and profile for login and discovery. If the session
expired, repeat the sign-in flow. If verification reports a network error,
check the connection and retry when it is available.

## Reporting an issue

Include the player and backend versions, Linux distribution, desktop session
(Wayland or X11), reproduction steps and relevant terminal diagnostics.
Report issues on [GitHub](https://github.com/Paraelio/music-player/issues).
Remove cookies, credentials, authenticated URLs and personal information
from any logs before sharing them. Terminal diagnostics are described here;
no persistent log location is assumed.
