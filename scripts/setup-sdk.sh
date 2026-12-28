#!/usr/bin/env bash
set -euo pipefail

PROJECT_ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
SDK_DIR="$PROJECT_ROOT/sdk/rexglue-sdk"
PATCH_FILE="$PROJECT_ROOT/patches/rexglue-sdk/0001-doax2-linux-runtime.patch"

JOBS="$(nproc)"
SKIP_BUILD=0

while [[ $# -gt 0 ]]; do
    case "$1" in
        -j|--jobs)
            JOBS="$2"
            shift 2
            ;;
        --skip-build)
            SKIP_BUILD=1
            shift
            ;;
        *)
            echo "Unknown argument: $1" >&2
            exit 1
            ;;
    esac
done

git -C "$PROJECT_ROOT" submodule update --init --recursive

if git -C "$SDK_DIR" apply --reverse --check "$PATCH_FILE" >/dev/null 2>&1; then
    echo "SDK patch already applied."
else
    git -C "$SDK_DIR" apply --check "$PATCH_FILE"
    git -C "$SDK_DIR" apply "$PATCH_FILE"
    echo "SDK patch applied."
fi

if [[ "$SKIP_BUILD" -eq 0 ]]; then
    "$PROJECT_ROOT/scripts/build-sdk.sh" --jobs "$JOBS"
fi
