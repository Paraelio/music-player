#!/usr/bin/env bash
set -euo pipefail

usage() {
    cat >&2 <<'EOF'
Usage: check-qt-xcb.sh [--plugin FILE]

Verifies that the Qt XCB platform plugin (default:
$QT_PLUGIN_PATH/platforms/libqxcb.so) exists and has no unresolved runtime
dependencies.
EOF
    exit 2
}

plugin=${QT_PLUGIN_PATH:-}/platforms/libqxcb.so

while [[ $# -gt 0 ]]; do
    case $1 in
        --plugin)
            [[ $# -ge 2 ]] || usage
            plugin=$2
            shift 2
            ;;
        *)
            usage
            ;;
    esac
done

if [[ ! -f $plugin ]]; then
    echo "::error::Qt's XCB platform plugin was not found at $plugin." >&2
    exit 1
fi

dependencies=$(ldd "$plugin")
printf '%s\n' "$dependencies"
if grep -Fq 'not found' <<< "$dependencies"; then
    echo "::error::Qt's XCB platform plugin has unresolved runtime dependencies." >&2
    exit 1
fi
