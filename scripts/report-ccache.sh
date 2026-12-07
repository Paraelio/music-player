#!/usr/bin/env bash
set -euo pipefail

usage() {
    cat >&2 <<'EOF'
Usage: report-ccache.sh

Prints the ccache statistics and adds them to the GitHub step summary when
GITHUB_STEP_SUMMARY is set. It succeeds when ccache is not installed.
EOF
    exit 2
}

if [[ $# -gt 0 ]]; then
    usage
fi

if ! command -v ccache >/dev/null 2>&1; then
    echo "ccache is not installed; no compiler cache statistics to report."
    exit 0
fi

ccache --show-stats --verbose || true
{
    echo '### Compiler cache'
    echo '```'
    ccache --show-stats || true
    echo '```'
} >> "${GITHUB_STEP_SUMMARY:-/dev/null}"
