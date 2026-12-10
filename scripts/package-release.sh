#!/usr/bin/env bash
set -euo pipefail

if [[ $# -lt 2 || $# -gt 3 ]]; then
    echo "Usage: $0 BACKEND_CHECKOUT OUTPUT_DIRECTORY [RELEASE_TAG]" >&2
    exit 2
fi

if [[ $(uname -sm) != 'Linux x86_64' ]]; then
    echo "Release packaging requires Linux x86_64." >&2
    exit 1
fi

source_dir=$(cd -- "$(dirname -- "$0")/.." && pwd)
backend_dir=$(cd -- "$1" && pwd)
output_dir=$(mkdir -p -- "$2" && cd -- "$2" && pwd)
release_tag=${3:-}
validation=(--repo "$source_dir")
if [[ -n $release_tag ]]; then
    validation+=(--tag "$release_tag")
fi
python3 "$source_dir/scripts/validate_release_inputs.py" "${validation[@]}"
paraelio_sha=$(git -C "$source_dir" rev-parse HEAD)
backend_sha=$(git -C "$backend_dir" rev-parse HEAD)
locked_backend_sha=$(jq -er '.backend.commit' "$source_dir/release.lock.json")
if [[ $backend_sha != "$locked_backend_sha" ]]; then
    echo "Paraelio Backend commit $backend_sha does not match release.lock.json ($locked_backend_sha)." >&2
    exit 1
fi
work_dir=$(mktemp -d)
trap 'rm -rf -- "$work_dir"' EXIT
stage="$work_dir/paraelio-linux"
# A stable build directory keeps the generated include paths and compiler
# command lines identical between runs, so a compiler cache can reuse objects
# from an earlier build. It is recreated on every package build.
build_dir="$source_dir/build/package-release"
rm -rf -- "$build_dir"

parallel=${PARAELIO_BUILD_PARALLEL:-$(nproc)}
if [[ ! $parallel =~ ^[1-9][0-9]*$ ]]; then
    echo "PARAELIO_BUILD_PARALLEL must be a positive integer." >&2
    exit 2
fi
launcher_options=()
if [[ ${PARAELIO_USE_CCACHE:-0} == 1 ]]; then
    if ! command -v ccache >/dev/null 2>&1; then
        echo "PARAELIO_USE_CCACHE=1 requires ccache in PATH." >&2
        exit 1
    fi
    launcher_options+=(
        -DCMAKE_C_COMPILER_LAUNCHER=ccache
        -DCMAKE_CXX_COMPILER_LAUNCHER=ccache
    )
fi

cmake -S "$source_dir" -B "$build_dir" -G Ninja -DCMAKE_BUILD_TYPE=Release \
    -DCMAKE_INSTALL_BINDIR=bin -DPARAELIO_BACKEND_DIR="$backend_dir" \
    "${launcher_options[@]}"
cmake --build "$build_dir" --parallel "$parallel"
cmake --install "$build_dir" --prefix "$stage"

app_version=$(QT_QPA_PLATFORM=offscreen "$stage/bin/paraelio" --version)
backend_version=$("$stage/bin/paraelio-runtime/paraelio-backend" --version)
cmp "$source_dir/LICENSE" "$stage/share/licenses/paraelio/LICENSE"
cmp "$source_dir/ARTWORK.md" "$stage/share/licenses/paraelio/ARTWORK.md"
cmp "$backend_dir/LICENSE" "$stage/bin/paraelio-runtime/LICENSE"

if [[ ! $app_version =~ ^Paraelio\ ([0-9]+\.[0-9]+\.[0-9]+)$ ]]; then
    echo "Unexpected Paraelio version output." >&2
    exit 1
fi
version=${BASH_REMATCH[1]}
if [[ -n $release_tag && $release_tag != "v$version" ]]; then
    echo "Release tag $release_tag does not match Paraelio version $version." >&2
    exit 1
fi
if [[ ! $backend_version =~ ^paraelio-backend,\ version\ ([0-9][a-zA-Z0-9.!+_-]*)$ ]]; then
    echo "Unexpected Paraelio Backend version output." >&2
    exit 1
fi
backend_version=${BASH_REMATCH[1]}

# The v1.6.10 updater accepts only this archive member and metadata key.
mv -- "$stage/bin/paraelio-runtime/paraelio-backend" "$stage/bin/paraelio-runtime/muse-backend"
if [[ $("$stage/bin/paraelio-runtime/muse-backend" --version) != "muse-backend, version $backend_version" ]]; then
    echo "Unexpected Paraelio Backend version output under the legacy archive name." >&2
    exit 1
fi

system_packages='{}'
while IFS= read -r package; do
    if command -v dpkg-query >/dev/null 2>&1; then
        package_version=$(dpkg-query -W -f='${Version}' "$package" 2>/dev/null || true)
    fi
    system_packages=$(jq -c --arg package "$package" \
        --arg version "${package_version:-unknown}" \
        '. + {($package): $version}' <<<"$system_packages")
    unset package_version
done < <(jq -r '.system_packages[]' "$source_dir/release.lock.json")
environment=$(jq -cn \
    --arg image "${ImageVersion:-local}" \
    --arg os "${ImageOS:-local}" \
    --argjson packages "$system_packages" \
    '{runner_image: $image, runner_os: $os, system_packages: $packages}')
release_lock=$(jq -c . "$source_dir/release.lock.json")

jq -n --arg app_sha "$paraelio_sha" --arg app_version "$version" \
    --arg backend_sha "$backend_sha" --arg backend_version "$backend_version" \
    --argjson release_lock "$release_lock" --argjson environment "$environment" \
    '{paraelio: {sha: $app_sha, version: $app_version},
      paraelio_backend: {sha: $backend_sha, version: $backend_version},
      muse_backend: {sha: $backend_sha, version: $backend_version},
      release_lock: $release_lock,
      build_environment: $environment}' > "$stage/build-info.json"

archive="paraelio-$version-linux-x86_64.tar.gz"
tar -czf "$output_dir/$archive" -C "$work_dir" paraelio-linux
(cd -- "$output_dir" && sha256sum "$archive" > "$archive.sha256")
printf 'Packaged Paraelio Music %s (%s) with Paraelio Backend %s (%s).\n' \
    "$version" "$paraelio_sha" "$backend_version" "$backend_sha"
