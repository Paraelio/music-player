#!/bin/sh

usage() {
    cat <<'EOF'
Usage: install.sh (--local | --global) [--build-dir PATH] [--check]
       install.sh --help

  --local           Use $HOME/.local/bin
  --global          Use /usr/local/bin
  --build-dir PATH  Use a packaged build (default: build/package in the checkout)
  --check           Verify the installed files and versions without using the build
EOF
}

usage_error() {
    printf 'error: %s\n' "$1" >&2
    usage >&2
    exit 2
}

fail() {
    printf 'error: %s\n' "$1" >&2
    exit 1
}

validate_files() {
    for executable in "$2/paraelio" "$3"; do
        [ -f "$executable" ] && [ -x "$executable" ] ||
            fail "$1: missing or non-executable file: $executable"
    done
    license=$2/paraelio-runtime/LICENSE
    [ -f "$license" ] && [ -r "$license" ] && [ -s "$license" ] ||
        fail "$1: missing, unreadable or empty license: $license"
}

copy_file() {
    if [ "$mode" = global ]; then
        parent=${3%/*}
        while [ ! -e "$parent" ] && [ ! -L "$parent" ]; do
            parent=${parent%/*}
            parent=${parent:-/}
        done
        if [ -d "$parent" ] && { [ ! -w "$parent" ] || [ ! -x "$parent" ]; }; then
            sudo install -D -m "$1" -T -- "$2" "$3" || fail "copying $3"
            return
        fi
    fi
    install -D -m "$1" -T -- "$2" "$3" || fail "copying $3"
}

mode=
build_dir=
check=false
while [ "$#" -gt 0 ]; do
    case "$1" in
        --help) usage; exit 0 ;;
        --local|--global)
            [ -z "$mode" ] || usage_error 'specify exactly one of --local or --global'
            mode=${1#--}
            ;;
        --build-dir)
            case "${2-}" in
                ''|--*) usage_error '--build-dir requires a path' ;;
            esac
            build_dir=$2
            shift
            ;;
        --check) check=true ;;
        *) usage_error "unknown option: $1" ;;
    esac
    shift
done

case "$mode" in
    local)
        [ -n "${HOME:-}" ] || fail 'choosing the local destination: HOME is unset or empty'
        destination=$HOME/.local/bin
        ;;
    global) destination=/usr/local/bin ;;
    *) usage_error 'specify exactly one of --local or --global' ;;
esac

if [ "$check" = false ]; then
    if [ -z "$build_dir" ]; then
        script_path=$(readlink -f -- "$0") || fail 'locating the checkout'
        scripts_dir=${script_path%/*}
        build_dir=${scripts_dir%/*}/build/package
    fi

    cache=$build_dir/CMakeCache.txt
    [ -f "$cache" ] && [ -r "$cache" ] || fail "reading the build cache: $cache"
    project=
    backend=
    bindir=
    while IFS= read -r line || [ -n "$line" ]; do
        case "$line" in
            CMAKE_PROJECT_NAME:*=*) project=${line#*=} ;;
            PARAELIO_BACKEND_DIR:*=*) backend=${line#*=} ;;
            CMAKE_INSTALL_BINDIR:*=*) bindir=${line#*=} ;;
        esac
    done < "$cache" || fail "reading the build cache: $cache"

    [ "$project" = Paraelio ] && [ -n "$backend" ] && [ "$bindir" = bin ] ||
        fail "validating $cache: expected a Paraelio Music build with PARAELIO_BACKEND_DIR set and CMAKE_INSTALL_BINDIR=bin"

    temporary_dir=${TMPDIR:-/tmp}
    case "$temporary_dir" in
        /*) ;;
        *) temporary_dir=$PWD/$temporary_dir ;;
    esac
    stage=$(mktemp -d -- "$temporary_dir/paraelio-install.XXXXXXXX") ||
        fail 'creating the temporary install prefix'
    trap 'rm -rf -- "$stage"' 0
    trap 'exit 1' HUP INT TERM
    env -u DESTDIR cmake --install "$build_dir" --prefix "$stage" ||
        fail "staging the Paraelio Music build: $build_dir"
    validate_files 'validating staged files' "$stage/bin" "$stage/bin/paraelio-runtime/paraelio-backend"

    copy_file 755 "$stage/bin/paraelio-runtime/paraelio-backend" "$destination/paraelio-runtime/paraelio-backend"
    copy_file 644 "$stage/bin/paraelio-runtime/LICENSE" "$destination/paraelio-runtime/LICENSE"
    copy_file 755 "$stage/bin/paraelio" "$destination/paraelio"
fi

installed_backend=$destination/paraelio-runtime/paraelio-backend
if [ "$check" = true ] && [ ! -e "$installed_backend" ] && [ ! -L "$installed_backend" ]; then
    installed_backend=$destination/paraelio-runtime/muse-backend
fi
validate_files 'validating installed files' "$destination" "$installed_backend"
QT_QPA_PLATFORM=offscreen "$destination/paraelio" --version ||
    fail "running $destination/paraelio --version"
"$installed_backend" --version || fail "running $installed_backend --version"

if [ "$check" = true ]; then
    printf 'Verified Paraelio Music at %s/paraelio\n' "$destination"
else
    printf 'Installed Paraelio Music at %s/paraelio\n' "$destination"
fi
