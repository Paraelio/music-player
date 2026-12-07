#!/usr/bin/env bash
set -euo pipefail

usage() {
    echo "Usage: $0 [--attempts N] [--delay SECONDS] [--timeout SECONDS] COMMAND [ARG...]" >&2
    exit 2
}

attempts=${RELEASE_RETRY_ATTEMPTS:-3}
delay=${RELEASE_RETRY_DELAY_SECONDS:-5}
timeout_seconds=${RELEASE_RETRY_TIMEOUT_SECONDS:-0}

while [[ $# -gt 0 ]]; do
    case $1 in
        --attempts)
            [[ $# -ge 2 ]] || usage
            attempts=$2
            shift 2
            ;;
        --delay)
            [[ $# -ge 2 ]] || usage
            delay=$2
            shift 2
            ;;
        --timeout)
            [[ $# -ge 2 ]] || usage
            timeout_seconds=$2
            shift 2
            ;;
        --)
            shift
            break
            ;;
        -*)
            echo "Unknown option: $1" >&2
            usage
            ;;
        *)
            break
            ;;
    esac
done

[[ $# -gt 0 ]] || usage
[[ $attempts =~ ^[1-9][0-9]*$ ]] || {
    echo "--attempts must be a positive integer." >&2
    exit 2
}
[[ $delay =~ ^[0-9]+$ ]] || {
    echo "--delay must be a non-negative integer." >&2
    exit 2
}
[[ $timeout_seconds =~ ^[0-9]+$ ]] || {
    echo "--timeout must be a non-negative integer." >&2
    exit 2
}

for ((attempt = 1; attempt <= attempts; attempt++)); do
    status=0
    if (( timeout_seconds > 0 )); then
        timeout "$timeout_seconds" "$@" || status=$?
    else
        "$@" || status=$?
    fi
    if (( status == 0 )); then
        exit 0
    fi
    if (( attempt == attempts )); then
        echo "Command failed after $attempts attempt(s): $*" >&2
        exit "$status"
    fi
    pause=$((delay * attempt))
    echo "Attempt $attempt/$attempts failed with status $status; retrying in ${pause}s." >&2
    sleep "$pause"
done
