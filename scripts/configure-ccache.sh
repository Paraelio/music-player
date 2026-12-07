#!/usr/bin/env bash
set -euo pipefail

usage() {
    cat >&2 <<'EOF'
Usage: configure-ccache.sh [--max-size SIZE]

Configures ccache for a release build, clears the statistics and compiles a
small probe to prove that the compiler cache works. The probe compiler defaults
to gcc and can be overridden with CCACHE_PROBE_COMPILER.
EOF
    exit 2
}

max_size=500M

while [[ $# -gt 0 ]]; do
    case $1 in
        --max-size)
            [[ $# -ge 2 ]] || usage
            max_size=$2
            shift 2
            ;;
        *)
            usage
            ;;
    esac
done

if ! command -v ccache >/dev/null 2>&1; then
    echo "ccache is required to configure the compiler cache." >&2
    exit 1
fi

ccache --version
ccache --max-size="$max_size"
ccache --set-config=compression=true
ccache --set-config=compiler_check=content
ccache --zero-stats

probe=$(mktemp -d)
trap 'rm -rf -- "$probe"' EXIT
printf '#include <stdio.h>\nint main(void) { puts("ccache-ok"); return 0; }\n' \
    > "$probe/probe.c"
ccache "${CCACHE_PROBE_COMPILER:-gcc}" -O2 "$probe/probe.c" -o "$probe/probe"
[[ $("$probe/probe") == ccache-ok ]]
