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

## Uninstallation

Use **Preferences → Installation → Uninstall** while Paraelio Music is open.
The application closes gracefully and removes its managed files, launcher and
icon. Personal data outside the managed installation directory is preserved.

If the application cannot be opened, close every Paraelio Music window and run
the installed copy of the installer:

```sh
"${XDG_DATA_HOME:-$HOME/.local/share}/paraelio-installation/install.sh" --uninstall
```

If the graphical or terminal uninstallation fails, the application leaves the
installation in place when possible and records a diagnostic at
`${XDG_STATE_HOME:-$HOME/.local/state}/paraelio/uninstall-error.log`. Close all
windows and retry after resolving the reported problem. Do not delete the
installation directory while an update or another instance is running.

## Update or uninstall finished but the application did not reopen

If an update or uninstall transaction completes but Paraelio Music cannot be
relaunched automatically, open it manually from the application menu or the
installed launcher. The next start shows a notice explaining whether the
installation succeeded, rolled back or failed. The technical diagnostic is in
`${XDG_STATE_HOME:-$HOME/.local/state}/paraelio/logs/paraelio.log`; the pending
notice is stored in `paraelio/relaunch-failure` beside it until consumed.

## Backend does not connect

The packaged player normally starts its bundled backend automatically.
Check the binary is present and reports its version:

```sh
root="${XDG_DATA_HOME:-$HOME/.local/share}/paraelio-installation"
backend="$root/bin/paraelio-runtime/paraelio-backend"
[ -x "$backend" ] || backend="$root/bin/paraelio-runtime/muse-backend"
"$backend" --version
```

Close the player before testing the backend separately. If no independent
backend is already running, start it in a terminal:

```sh
"$backend" serve
```

Inspect the terminal output, then open the player in another terminal.
If the failure happened while Paraelio Music was running, also inspect
`${XDG_STATE_HOME:-$HOME/.local/state}/paraelio/logs/paraelio.log` for the
managed backend output and exit status.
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
(Wayland or X11), reproduction steps and relevant diagnostics from
`${XDG_STATE_HOME:-$HOME/.local/state}/paraelio/logs/paraelio.log`. The log
contains application, managed backend and updater records; see
[Logging and diagnostics](REFERENCE.md#logging-and-diagnostics) for rotation,
severity filtering and privacy details. Re-run with `PARAELIO_LOG_LEVEL=debug`
to include more detail before reproducing a problem. Report issues on
[GitHub](https://github.com/Paraelio/music-player/issues).
Remove cookies, credentials, authenticated URLs and personal information
from any logs before sharing them.
