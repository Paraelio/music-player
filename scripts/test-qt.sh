#!/usr/bin/env bash
set -euo pipefail

source_dir=$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")/.." && pwd)

usage() {
    cat >&2 <<'EOF'
Usage: test-qt.sh [--build-dir DIR] [--parallel JOBS]

Configures a Debug build with BUILD_TESTING=ON, builds every target and runs
the complete CTest suite. DIR defaults to build/tests. The script fails when no
test is discovered, when a registered test is disabled, or when any test fails.
EOF
    exit 2
}

build_dir="$source_dir/build/tests"
parallel=${PARAELIO_BUILD_PARALLEL:-$(nproc)}

while [[ $# -gt 0 ]]; do
    case $1 in
        --build-dir)
            [[ $# -ge 2 ]] || usage
            build_dir=$2
            shift 2
            ;;
        --parallel)
            [[ $# -ge 2 ]] || usage
            parallel=$2
            shift 2
            ;;
        *)
            usage
            ;;
    esac
done

if [[ ! $parallel =~ ^[1-9][0-9]*$ ]]; then
    echo "--parallel must be a positive integer." >&2
    exit 2
fi

cmake -S "$source_dir" -B "$build_dir" -G Ninja \
    -DBUILD_TESTING=ON -DCMAKE_BUILD_TYPE=Debug
cmake --build "$build_dir" --parallel "$parallel"

tests_json=$(mktemp)
trap 'rm -f -- "$tests_json"' EXIT
ctest --test-dir "$build_dir" --show-only=json-v1 > "$tests_json"

test_count=$(jq -er '.tests | length' "$tests_json")
if (( test_count == 0 )); then
    echo "No CTest tests were discovered in $build_dir." >&2
    exit 1
fi

disabled=$(jq -r '[.tests[]
    | select(any(.properties[]?; .name == "DISABLED" and .value == true))
    | .name] | join(", ")' "$tests_json")
if [[ -n $disabled ]]; then
    echo "Disabled CTest tests are not allowed in the release gate: $disabled" >&2
    exit 1
fi

printf 'Running %d registered CTest cases.\n' "$test_count"
ctest --test-dir "$build_dir" --output-on-failure --no-tests=error
