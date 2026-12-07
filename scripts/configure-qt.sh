#!/usr/bin/env bash
set -euo pipefail

usage() {
    cat >&2 <<'EOF'
Usage: configure-qt.sh --mode build|runtime [--manifest FILE] [--root DIR]
                       [--env-file FILE]

Validates the Qt installation under DIR (default: $RUNNER_TEMP/qt, or /tmp/qt)
and writes the environment needed by the selected MODE. KEY=VALUE lines are
appended to FILE, or to GITHUB_ENV when FILE is omitted; without either they are
printed to stdout.
EOF
    exit 2
}

mode=
manifest=release.lock.json
root=${RUNNER_TEMP:-/tmp}/qt
env_file=${GITHUB_ENV:-}

while [[ $# -gt 0 ]]; do
    case $1 in
        --mode)
            [[ $# -ge 2 ]] || usage
            mode=$2
            shift 2
            ;;
        --manifest)
            [[ $# -ge 2 ]] || usage
            manifest=$2
            shift 2
            ;;
        --root)
            [[ $# -ge 2 ]] || usage
            root=$2
            shift 2
            ;;
        --env-file)
            [[ $# -ge 2 ]] || usage
            env_file=$2
            shift 2
            ;;
        *)
            usage
            ;;
    esac
done

qt_version=$(jq -er '.toolchain.qt' "$manifest")
qt_dir="$root/$qt_version/gcc_64"

case $mode in
    build)
        description='Qt SDK'
        result=$(printf 'CMAKE_PREFIX_PATH=%s\nLD_LIBRARY_PATH=%s/lib\nQT_PLUGIN_PATH=%s/plugins\nQML_IMPORT_PATH=%s/qml' \
            "$qt_dir" "$qt_dir" "$qt_dir" "$qt_dir")
        ;;
    runtime)
        description='Qt runtime'
        result=$(printf 'LD_LIBRARY_PATH=%s/lib\nQT_PLUGIN_PATH=%s/plugins\nQML_IMPORT_PATH=%s/qml' \
            "$qt_dir" "$qt_dir" "$qt_dir")
        ;;
    *)
        usage
        ;;
esac

if [[ ! -x $qt_dir/bin/qmake ]]; then
    echo "::error::The $description is incomplete at $qt_dir." >&2
    exit 1
fi

if [[ -n $env_file ]]; then
    printf '%s\n' "$result" >> "$env_file"
else
    printf '%s\n' "$result"
fi
