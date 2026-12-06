#!/bin/sh

# Download and install the latest stable Paraelio Music release.
main() (
    set -eu
    umask 077

    fail() {
        printf 'error: %s\n' "$1" >&2
        exit 1
    }

    [ "$(id -u)" -ne 0 ] || fail 'run as a regular user, without sudo'
    [ "$(uname -s)" = Linux ] && [ "$(uname -m)" = x86_64 ] \
        || fail 'the release archive requires Linux x86_64'
    for tool in curl sha256sum tar mktemp; do
        command -v "$tool" >/dev/null 2>&1 || fail "$tool is required"
    done

    repo=https://github.com/Paraelio/music-player
    release=$(curl -fsSL --proto '=https' --proto-redir '=https' \
        -o /dev/null -w '%{url_effective}' "$repo/releases/latest")
    case "$release" in
        "$repo/releases/tag/v"*) version=${release#"$repo/releases/tag/v"} ;;
        *) fail 'could not resolve the latest stable release' ;;
    esac
    case "$version" in
        ''|*[!0-9.]*) fail 'invalid release version' ;;
        [0-9]*.[0-9]*.[0-9]*) ;;
        *) fail 'invalid release version' ;;
    esac
    archive="paraelio-$version-linux-x86_64.tar.gz"
    download="$repo/releases/download/v$version"

    tmp=$(mktemp -d)
    trap 'rm -rf -- "$tmp"' 0
    trap 'exit 1' HUP INT TERM
    cd "$tmp"

    printf 'Downloading Paraelio Music %s...\n' "$version"
    curl -fsSL --proto '=https' --proto-redir '=https' -o "$archive" "$download/$archive"
    curl -fsSL --proto '=https' --proto-redir '=https' -o "$archive.sha256" "$download/$archive.sha256"
    # The release workflow writes the checksum for this exact archive filename.
    expected=$(sha256sum "$archive")
    [ "$(cat "$archive.sha256")" = "$expected" ] || fail 'release checksum mismatch'
    printf '%s: OK\n' "$archive"
    tar -xzf "$archive"
    ./paraelio-linux/install.sh
)

# Keep execution after the complete function so a truncated download cannot
# start installation while the shell is still reading the script.
main
