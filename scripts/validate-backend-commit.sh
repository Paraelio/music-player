#!/usr/bin/env bash
set -euo pipefail

usage() {
    cat >&2 <<'EOF'
Usage: validate-backend-commit.sh [--manifest FILE] [--output FILE]

Reads backend.repository and backend.commit from FILE (default:
release.lock.json) and confirms through the GitHub API that the commit exists.
Requires an authenticated gh CLI.

Writes commit=SHA to FILE when --output is given, to GITHUB_OUTPUT when set, or
to stdout otherwise.
EOF
    exit 2
}

manifest=release.lock.json
output=${GITHUB_OUTPUT:-}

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
        *)
            usage
            ;;
    esac
done

repository=$(jq -er '.backend.repository' "$manifest")
commit=$(jq -er '.backend.commit' "$manifest")
if [[ ! $repository =~ ^[A-Za-z0-9_.-]+/[A-Za-z0-9_.-]+$ ]]; then
    echo "Invalid backend repository: $repository" >&2
    exit 1
fi
if [[ ! $commit =~ ^[0-9a-f]{40}$ ]]; then
    echo "Invalid backend commit: $commit" >&2
    exit 1
fi

actual=$(gh api "repos/$repository/commits/$commit" --jq .sha)
if [[ $actual != "$commit" ]]; then
    echo "::error::Muse Backend commit $commit is not available in $repository." >&2
    exit 1
fi

result="commit=$commit"
if [[ -n $output ]]; then
    printf '%s\n' "$result" >> "$output"
else
    printf '%s\n' "$result"
fi
