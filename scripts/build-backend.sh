#!/usr/bin/env bash
set -euo pipefail

source_dir=$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")/.." && pwd)

usage() {
    cat >&2 <<'EOF'
Usage: build-backend.sh [--backend DIR] [--requirements FILE]
                        [--retry-script FILE] [--log FILE]

Installs the pinned backend test dependencies and builds the PyInstaller
binary in DIR (default: .). The build output is captured in FILE (default:
$RUNNER_TEMP/backend-build.log, or /tmp/backend-build.log) to keep source
paths and build diagnostics out of the workflow output.
EOF
    exit 2
}

backend=.
requirements="$source_dir/release/backend-requirements.txt"
retry="$source_dir/scripts/retry.sh"
log=${RUNNER_TEMP:-/tmp}/backend-build.log

while [[ $# -gt 0 ]]; do
    case $1 in
        --backend)
            [[ $# -ge 2 ]] || usage
            backend=$2
            shift 2
            ;;
        --requirements)
            [[ $# -ge 2 ]] || usage
            requirements=$2
            shift 2
            ;;
        --retry-script)
            [[ $# -ge 2 ]] || usage
            retry=$2
            shift 2
            ;;
        --log)
            [[ $# -ge 2 ]] || usage
            log=$2
            shift 2
            ;;
        *)
            usage
            ;;
    esac
done

backend=$(cd -- "$backend" && pwd)
mkdir -p -- "$(dirname -- "$log")"

if ! (
    cd -- "$backend"
    "$retry" --attempts 3 --delay 5 --timeout 300 \
        "${PYTHON:-python}" -m pip install --require-hashes -r "$requirements" &&
        "${PYTHON:-python}" -m pip install --no-cache-dir --no-build-isolation \
            --no-deps '.[binary,dev]' &&
        "${PYTHON:-python}" scripts/build_binary.py
) > "$log" 2>&1; then
    echo "::error::Paraelio Backend build failed. Reproduce the build in the backend checkout." >&2
    echo "Build log: $log" >&2
    exit 1
fi
