#!/usr/bin/env bash
set -euo pipefail

PROJECT_ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
PRESET="linux-amd64-release"
BUILD_REL="out/game"
JOBS="$(nproc)"

while [[ $# -gt 0 ]]; do
    case "$1" in
        -j|--jobs)
            JOBS="$2"
            shift 2
            ;;
        --preset)
            PRESET="$2"
            shift 2
            ;;
        --build-dir)
            BUILD_REL="$2"
            shift 2
            ;;
        *)
            echo "Unknown argument: $1" >&2
            exit 1
            ;;
    esac
done

BUILD_DIR="$PROJECT_ROOT/$BUILD_REL"

if [[ ! -f "$BUILD_DIR/build.ninja" ]]; then
    "$PROJECT_ROOT/scripts/configure-game.sh" "$PRESET" "$BUILD_REL"
fi

AVAILABLE_TARGETS="$(ninja -C "$BUILD_DIR" -t targets all | cut -d: -f1)"
TARGETS=()

for candidate in doax2 doax2_public_launcher stfs_extract doax2_tests; do
    if printf '%s\n' "$AVAILABLE_TARGETS" | grep -Fxq "$candidate"; then
        TARGETS+=("$candidate")
    fi
done

if [[ "${#TARGETS[@]}" -eq 0 ]]; then
    echo "No buildable targets found in $BUILD_DIR." >&2
    exit 1
fi

cmake --build "$BUILD_DIR" --target "${TARGETS[@]}" --parallel "$JOBS"

BUILD_REL_NORM="${BUILD_REL#./}"
BUILD_REL_NORM="${BUILD_REL_NORM%/}"
if [[ "$BUILD_REL_NORM" == "out/game" && -f "$BUILD_DIR/public/CCs-DOAX2-Linux-Recomp-Launcher" ]]; then
    cp -a "$BUILD_DIR/public/CCs-DOAX2-Linux-Recomp-Launcher" "$PROJECT_ROOT/CCs-DOAX2-Linux-Recomp-Launcher"
fi

echo "Built targets: ${TARGETS[*]}"
