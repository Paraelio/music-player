#!/usr/bin/env bash
set -euo pipefail

if [[ $# -lt 1 || $# -gt 2 ]]; then
    echo "Usage: $0 ARTIFACT_DIRECTORY [LEGACY_ARCHIVE]" >&2
    exit 2
fi

source_dir=$(cd -- "$(dirname -- "$0")/.." && pwd)
artifact_dir=$(cd -- "$1" && pwd)
legacy_archive=${2:-}
log_dir=${VERIFY_LOG_DIR:-$(mktemp -d)}
mkdir -p -- "$log_dir"
extract_dir="$log_dir/extracted package"

fail() {
    echo "::error::$*" >&2
    exit 1
}

mapfile -t archives < <(find "$artifact_dir" -maxdepth 1 -name 'paraelio-*-linux-x86_64.tar.gz' -print)
if [[ ${#archives[@]} -ne 1 ]]; then
    fail "expected exactly one release archive in $artifact_dir"
fi
if [[ -z $legacy_archive || ! -f $legacy_archive ]]; then
    fail "a published legacy release archive is required"
fi

run() {
    local name=$1
    shift
    local log="$log_dir/$name.log"
    if ! "$@" >"$log" 2>&1; then
        echo "::error::$name failed." >&2
        tail -n 80 -- "$log" >&2 || true
        exit 1
    fi
    echo "Passed: $name"
}

package_arguments=(--archive "${archives[0]}" --repo "$source_dir" --extract-dir "$extract_dir")
if [[ -n ${GITHUB_WORKSPACE:-} ]]; then
    package_arguments+=(--workspace "$GITHUB_WORKSPACE")
fi
run package-verification python3 "$source_dir/scripts/verify_release_package.py" "${package_arguments[@]}"

extracted="$extract_dir/paraelio-linux"
updater="$extracted/bin/paraelio-updater"
[[ -x $updater ]] || fail "the packaged updater is missing"
[[ -x $extracted/bin/paraelio ]] || fail "the packaged application is missing"

# Untagged verification can run before the frontend version has been bumped.
# In that case the old updater exercises a versioned fixture instead.
candidate=${archives[0]}
if [[ ${candidate##*/} == "${legacy_archive##*/}" ]]; then
    candidate=
fi
run updater-tests env \
    PARAELIO_TEST_UPDATER="$updater" \
    PARAELIO_LEGACY_ARCHIVE="$legacy_archive" \
    PARAELIO_CANDIDATE_ARCHIVE="$candidate" \
    python3 "$source_dir/tests/strict_unittest.py" \
    --start-directory "$source_dir/tests" --pattern test_update_installer.py

run desktop-install-tests python3 "$source_dir/tests/strict_unittest.py" \
    --start-directory "$source_dir/tests" --pattern test_desktop_install.py

run smoke-test env QT_DEBUG_PLUGINS=1 \
    xvfb-run -a dbus-run-session -- python3 "$source_dir/tests/smoke_release.py" \
    "$extracted/bin/paraelio"

echo "Release package, installation, update and runtime checks passed."
