#!/usr/bin/env bash
set -euo pipefail

usage() {
    cat >&2 <<'EOF'
Usage: verify-remote-tag.sh --repository OWNER/REPO --tag TAG --sha SHA
                            [--remote URL]

Confirms that TAG on the remote still points to SHA. The remote defaults to
https://github.com/OWNER/REPO.git.
EOF
    exit 2
}

repository=
tag=
sha=
remote=

while [[ $# -gt 0 ]]; do
    case $1 in
        --repository)
            [[ $# -ge 2 ]] || usage
            repository=$2
            shift 2
            ;;
        --tag)
            [[ $# -ge 2 ]] || usage
            tag=$2
            shift 2
            ;;
        --sha)
            [[ $# -ge 2 ]] || usage
            sha=$2
            shift 2
            ;;
        --remote)
            [[ $# -ge 2 ]] || usage
            remote=$2
            shift 2
            ;;
        *)
            usage
            ;;
    esac
done

if [[ -z $repository || -z $tag || -z $sha ]]; then
    usage
fi
if [[ ! $repository =~ ^[A-Za-z0-9_.-]+/[A-Za-z0-9_.-]+$ ]]; then
    echo "Invalid repository: $repository" >&2
    exit 2
fi
if [[ ! $tag =~ ^v[0-9]+\.[0-9]+\.[0-9]+$ ]]; then
    echo "Invalid release tag: $tag" >&2
    exit 2
fi
if [[ ! $sha =~ ^[0-9a-f]{40}$ ]]; then
    echo "Invalid commit: $sha" >&2
    exit 2
fi

remote=${remote:-https://github.com/$repository.git}
ref="refs/tags/$tag"
tag_refs=$(git ls-remote --exit-code "$remote" "$ref" "$ref^{}")
tag_sha=$(awk -v ref="$ref" '
    $2 == ref { tag = $1 }
    $2 == ref "^{}" { peeled = $1 }
    END { print (peeled ? peeled : tag) }
' <<< "$tag_refs")
if [[ $tag_sha != "$sha" ]]; then
    echo "The release tag changed after the build." >&2
    exit 1
fi
