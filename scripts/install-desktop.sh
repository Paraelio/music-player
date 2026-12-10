#!/bin/sh
set -eu
umask 077

fail() {
    printf 'error: %s\n' "$1" >&2
    exit 1
}

[ "$#" -le 1 ] || fail "use $0 --help"
if [ "$#" -eq 1 ]; then
    case $1 in
        --help) printf 'Usage: %s [--uninstall | --update]\n' "$0"; exit 0 ;;
        --uninstall | --update) ;;
        *) fail "use $0 --help" ;;
    esac
fi

[ "$(id -u)" -ne 0 ] || fail 'run this installer as a regular user'
case ${XDG_DATA_HOME-} in
    /*) data_dir=$XDG_DATA_HOME ;;
    *) data_dir=${HOME:?HOME is required}/.local/share ;;
esac

install_dir=$data_dir/paraelio-installation
desktop_entry=$data_dir/applications/paraelio.desktop
icon_theme=$data_dir/icons/hicolor
icon=$icon_theme/scalable/apps/paraelio.png

remove_files() {
    if [ "$(readlink -- "$desktop_entry")" = "$install_dir/paraelio.desktop" ]; then
        rm -- "$desktop_entry"
    fi
    if [ "$(readlink -- "$icon")" = "$install_dir/paraelio.png" ]; then
        rm -- "$icon"
        touch -- "$icon_theme"
    fi
    rm -f -- "$install_dir/bin/paraelio" \
        "$install_dir/bin/paraelio-runtime/paraelio-backend" \
        "$install_dir/bin/paraelio-runtime/muse-backend" \
        "$install_dir/bin/paraelio-runtime/LICENSE" \
        "$install_dir/LICENSE" "$install_dir/ARTWORK.md" \
        "$install_dir/paraelio.desktop" "$install_dir/paraelio.png"
    rm -f -- "$install_dir/build-info.json" "$install_dir/bin/paraelio-updater"
    for dir in "$install_dir/bin/paraelio-runtime" "$install_dir/bin"; do
        if [ -d "$dir" ]; then
            rmdir --ignore-fail-on-non-empty -- "$dir"
        fi
    done
    rm -f -- "$install_dir/install.sh"
    rmdir --ignore-fail-on-non-empty -- "$install_dir"
}

if [ "${1-}" = --uninstall ]; then
    if [ ! -e "$install_dir" ] && [ ! -L "$install_dir" ]; then
        printf 'Paraelio Music is already uninstalled.\n'
        exit 0
    fi
    [ -f "$install_dir/install.sh" ] && [ ! -L "$install_dir" ] && [ ! -L "$install_dir/install.sh" ] \
        && [ ! -L "$install_dir/bin" ] && [ ! -L "$install_dir/bin/paraelio-runtime" ] \
        || fail "cannot identify an installation at $install_dir"
    [ ! -L "$install_dir.lock" ] || fail 'invalid installation lock'
    exec 9>> "$install_dir.lock"
    flock -n 9 || fail 'close Paraelio Music and any active update before uninstalling'
    remove_files
    printf 'Uninstalled Paraelio Music.\n'
    exit 0
fi

archive_dir=$(CDPATH='' cd -- "$(dirname -- "$0")" && pwd)
runtime=$archive_dir/bin/paraelio-runtime
backend=$runtime/paraelio-backend
# Release archives use the filename required by the v1.6.10 updater.
[ -e "$backend" ] || backend=$runtime/muse-backend
license_dir=$archive_dir/share/licenses/paraelio
[ -x "$archive_dir/bin/paraelio" ] && [ -x "$backend" ] \
    && [ -s "$license_dir/LICENSE" ] && [ -s "$license_dir/ARTWORK.md" ] \
    && [ -s "$runtime/LICENSE" ] \
    || fail 'extract the complete Paraelio Music archive before installing'

if [ "${1-}" = --update ]; then
    [ -x "$archive_dir/bin/paraelio-updater" ] && [ -f "$archive_dir/build-info.json" ] \
        || fail 'use a complete, verified release archive'
    version=$(QT_QPA_PLATFORM=offscreen "$archive_dir/bin/paraelio" --version)
    case $version in
        'Paraelio '*) version=${version#Paraelio } ;;
        *) fail 'the release archive has an invalid version' ;;
    esac
    exec "$archive_dir/bin/paraelio-updater" migrate "$archive_dir" "$version"
fi

mkdir -p -- "$data_dir"
mkdir -- "$install_dir" || fail 'installation directory is occupied; uninstall Paraelio Music first if installed'
trap 'remove_files' 0
trap 'exit 1' HUP INT TERM
install -D -m 755 -- "$archive_dir/bin/paraelio" "$install_dir/bin/paraelio"
install -D -m 755 -- "$backend" "$install_dir/bin/paraelio-runtime/paraelio-backend"
install -m 644 -- "$runtime/LICENSE" "$install_dir/bin/paraelio-runtime/LICENSE"
install -m 644 -- "$license_dir/LICENSE" "$license_dir/ARTWORK.md" "$install_dir/"
install -m 644 -- "$archive_dir/share/paraelio/paraelio.desktop" "$install_dir/paraelio.desktop"
install -m 644 -- "$archive_dir/share/paraelio/paraelio.png" "$install_dir/paraelio.png"

mkdir -p -- "${desktop_entry%/*}" "${icon%/*}"
ln -sT -- "$install_dir/paraelio.png" "$icon"
touch -- "$icon_theme"
ln -sT -- "$install_dir/paraelio.desktop" "$desktop_entry"
install -m 755 -- "$archive_dir/install.sh" "$install_dir/install.sh"
if [ -x "$archive_dir/bin/paraelio-updater" ] && [ -f "$archive_dir/build-info.json" ]; then
    install -m 755 -- "$archive_dir/bin/paraelio-updater" "$install_dir/bin/paraelio-updater"
    install -m 644 -- "$archive_dir/build-info.json" "$install_dir/build-info.json"
fi
trap - 0 HUP INT TERM
printf 'Installed Paraelio Music in the application menu.\n'
