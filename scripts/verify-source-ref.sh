#!/usr/bin/env bash
set -euo pipefail

usage() {
    cat >&2 <<'EOF'
Usage: verify-source-ref.sh [--ref REF] [--output FILE]

REF defaults to GITHUB_REF. The repository must have refs/remotes/origin/main
when REF is a version tag.

KEY=VALUE lines are appended to FILE, or to GITHUB_OUTPUT when FILE is omitted.
Without either, they are printed to stdout.
EOF
    exit 2
}

ref=${GITHUB_REF:-}
output=${GITHUB_OUTPUT:-}

while [[ $# -gt 0 ]]; do
    case $1 in
        --ref)
            [[ $# -ge 2 ]] || usage
            ref=$2
            shift 2
            ;;
        --output)
            [[ $# -ge 2 ]] || usage
            output=$2
            shift 2
            ;;
        *)
            usage
            ;;
    esac
done

if [[ -z $ref ]]; then
    echo "A source ref is required (--ref or GITHUB_REF)." >&2
    exit 2
fi

tag=
sha=$(git rev-parse HEAD)
if [[ $ref != refs/heads/main ]]; then
    if [[ ! $ref =~ ^refs/tags/(v[0-9]+\.[0-9]+\.[0-9]+)$ ]]; then
        echo "Run on main or a version tag." >&2
        exit 1
    fi
    tag=${BASH_REMATCH[1]}
    if ! git rev-parse --verify --quiet refs/remotes/origin/main >/dev/null; then
        echo "refs/remotes/origin/main is required to validate a version tag." >&2
        exit 1
    fi
    if ! git merge-base --is-ancestor "$sha" refs/remotes/origin/main; then
        echo "Release tags must point to a commit on main." >&2
        exit 1
    fi
fi

result=$(printf 'tag=%s\nsha=%s' "$tag" "$sha")
if [[ -n $output ]]; then
    printf '%s\n' "$result" >> "$output"
else
    printf '%s\n' "$result"
fi
