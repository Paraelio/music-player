#!/usr/bin/env bash
set -euo pipefail

source_dir=$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")/.." && pwd)

usage() {
    cat >&2 <<'EOF'
Usage: install-qt.sh [--manifest FILE] [--output DIR] [--retry-script FILE]

Installs the Qt version pinned in FILE (default: release.lock.json) with aqt
under DIR (default: $RUNNER_TEMP/qt, or /tmp/qt). The toolchain requirements are
resolved from release/toolchain-requirements.txt in this repository.
EOF
    exit 2
}

manifest=release.lock.json
output=${RUNNER_TEMP:-/tmp}/qt
retry="$source_dir/scripts/retry.sh"

while [[ $# -gt 0 ]]; do
    case $1 in
        --manifest)
            [[ $# -ge 2 ]] || usage
            manifest=$2
            shift 2
            ;;
        --output)
            [[ $# -ge 2 ]] || usage
            output=$2
            shift 2
            ;;
        --retry-script)
            [[ $# -ge 2 ]] || usage
            retry=$2
            shift 2
            ;;
        *)
            usage
            ;;
    esac
done

qt_version=$(jq -er '.toolchain.qt' "$manifest")

"$retry" --attempts 3 --delay 5 --timeout 300 \
    "${PYTHON:-python}" -m pip install --require-hashes \
    -r "$source_dir/release/toolchain-requirements.txt"
"$retry" --attempts 3 --delay 10 --timeout 600 \
    aqt install-qt linux desktop "$qt_version" linux_gcc_64 \
    --outputdir "$output"
