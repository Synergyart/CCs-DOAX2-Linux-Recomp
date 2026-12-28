#!/usr/bin/env bash
set -euo pipefail

PROJECT_ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
SDK_INSTALL="$PROJECT_ROOT/sdk/rexglue-sdk/out/install/linux-amd64"
PRESET="${1:-linux-amd64-release}"
BUILD_DIR="${2:-out/game}"

if [[ ! -d "$SDK_INSTALL" ]]; then
    echo "Installed SDK not found at $SDK_INSTALL. Run ./scripts/setup-sdk.sh first." >&2
    exit 1
fi

cd "$PROJECT_ROOT"
cmake --preset "$PRESET" -B "$BUILD_DIR" "-DCMAKE_PREFIX_PATH=$SDK_INSTALL"
