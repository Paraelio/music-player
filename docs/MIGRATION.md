# Migration and updates

Paraelio Music was previously named Paraelio, which replaced QuickMusic.
The repository transfer requires a manual update for Paraelio 1.5.3.

## Paraelio Music 1.6.0 and later

Use **Preferences → Check for updates**. For a manual update, use the
verified release archive and the `--update` command described below.
Do not uninstall a managed installation before updating.

### Paraelio Backend rename

When updating from v1.6.10, the existing updater can install the renamed
backend automatically. It retains the old `muse-backend` filename for that
installation. Clean installations, manual upgrades with `install.sh --update`,
and later updates using the new updater install `paraelio-backend`.
The old filename on an automatically updated installation does not require
any action. Account, cookies, session, preferences, history, and cache stay
in their original XDG directories; do not rename or move them.

## Paraelio 1.5.3

Download the new Linux x86_64 archive and its matching checksum from
[GitHub Releases](https://github.com/Paraelio/music-player/releases/latest).
Close the player and run the following in the download directory as your
regular user, replacing the example version with the downloaded version:

```sh
archive=paraelio-1.6.7-linux-x86_64.tar.gz
sha256sum -c "$archive.sha256" &&
  tar -xzf "$archive" &&
  ./paraelio-linux/install.sh --update
```

The updater replaces the managed installation and restores the previous
version if its startup check fails. Account, session, history, download and
appearance data are preserved. Do not continue if checksum verification fails.

## QuickMusic

Use the original QuickMusic installer to remove the old application, then
follow the fresh installation instructions in the [README](../README.md).
Do not assume that the managed Paraelio updater can migrate a QuickMusic
installation or that QuickMusic data will be transferred automatically.

If the upgrade fails, consult [Troubleshooting](TROUBLESHOOTING.md).
