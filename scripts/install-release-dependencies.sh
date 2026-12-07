#!/usr/bin/env bash
set -euo pipefail

usage() {
    cat >&2 <<'EOF'
Usage: install-release-dependencies.sh [--manifest FILE] [--archives DIR]

Installs the system packages pinned in FILE (default: release.lock.json) with
APT. DIR (default: $RUNNER_TEMP/apt-archives, or /tmp/apt-archives) holds the
downloaded .deb archives so a later run can reuse them. APT indexes are always
refreshed and require sudo.
EOF
    exit 2
}

manifest=release.lock.json
archives=${RUNNER_TEMP:-/tmp}/apt-archives

while [[ $# -gt 0 ]]; do
    case $1 in
        --manifest)
            [[ $# -ge 2 ]] || usage
            manifest=$2
            shift 2
            ;;
        --archives)
            [[ $# -ge 2 ]] || usage
            archives=$2
            shift 2
            ;;
        *)
            usage
            ;;
    esac
done

mapfile -t packages < <(jq -r '.system_packages[]' "$manifest")
if [[ ${#packages[@]} -eq 0 ]]; then
    echo "The manifest does not list any system packages." >&2
    exit 1
fi

mkdir -p "$archives/partial"
sudo apt-get -o Acquire::Retries=3 -o Acquire::http::Timeout=30 update
sudo apt-get -o Acquire::Retries=3 -o Acquire::http::Timeout=30 \
    -o Dir::Cache::archives="$archives/" \
    install --yes "${packages[@]}"
# APT creates a private partial directory; drop it and make the downloaded
# archives readable so the cache can be saved.
sudo rm -rf "$archives/partial"
sudo chmod -R a+rX "$archives"
