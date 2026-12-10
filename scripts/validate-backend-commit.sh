#!/usr/bin/env bash
set -euo pipefail

usage() {
    cat >&2 <<'EOF'
Usage: validate-backend-commit.sh [--manifest FILE] [--output FILE]

Reads backend.repository and backend.commit from FILE (default:
release.lock.json) and verifies the pinned commit is on the private repository's main.
Requires an authenticated gh CLI.

Writes repository=OWNER/REPO and commit=SHA to FILE when --output is given,
to GITHUB_OUTPUT when set, or to stdout otherwise.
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

identity=$(gh api "repos/$repository" --jq '[.full_name, .visibility] | @tsv')
if [[ $identity != "$repository"$'\tprivate' ]]; then
    echo "::error::Expected the private Paraelio Backend repository at $repository." >&2
    exit 1
fi

merge_base=$(gh api "repos/$repository/compare/$commit...main?per_page=1" --jq .merge_base_commit.sha)
if [[ $merge_base != "$commit" ]]; then
    echo "::error::Paraelio Backend commit $commit is not on $repository main." >&2
    exit 1
fi

if [[ -n $output ]]; then
    exec >> "$output"
fi
printf 'repository=%s\ncommit=%s\n' "$repository" "$commit"
