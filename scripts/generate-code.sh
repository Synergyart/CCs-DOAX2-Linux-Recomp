#!/usr/bin/env bash
set -euo pipefail

PROJECT_ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
REXGLUE="$PROJECT_ROOT/sdk/rexglue-sdk/out/install/linux-amd64/bin/rexglue"
EXPECTED_SHA256="c4a14853e1f7af951be34f380604113703638780b36d5e74e674fe7431992870"

if [[ ! -x "$REXGLUE" ]]; then
    echo "ReXGlue code generator not found at $REXGLUE. Run ./scripts/setup-sdk.sh first." >&2
    exit 1
fi

XEX_PATH=""
for candidate_dir in "$PROJECT_ROOT/game" "$PROJECT_ROOT/extracted game files here"; do
    if [[ -d "$candidate_dir" ]]; then
        found="$(find "$candidate_dir" -maxdepth 1 -type f -iname 'default.xex' -print -quit || true)"
        if [[ -n "$found" ]]; then
            XEX_PATH="$found"
            break
        fi
    fi
done

if [[ -z "$XEX_PATH" ]]; then
    echo "Could not find default.xex in game/ or 'extracted game files here/'." >&2
    echo "Extract your Dead or Alive Xtreme 2 Xbox 360 disc so game/default.xex exists, then rerun." >&2
    exit 1
fi

ACTUAL_SHA256="$(sha256sum "$XEX_PATH" | awk '{print tolower($1)}')"
if [[ "$ACTUAL_SHA256" != "$EXPECTED_SHA256" ]]; then
    echo "Warning: $XEX_PATH SHA-256 ($ACTUAL_SHA256) differs from expected ($EXPECTED_SHA256)." >&2
fi

CANONICAL_XEX="$PROJECT_ROOT/game/default.xex"
if [[ ! -e "$CANONICAL_XEX" ]]; then
    mkdir -p "$PROJECT_ROOT/game"
    ln -sfn "$XEX_PATH" "$CANONICAL_XEX"
fi

cd "$PROJECT_ROOT"
"$REXGLUE" codegen doax2_manifest.toml --ignore-stamp

if grep -Eq 'FATAL: unresolved|REX_FATAL\("Unresolved' "$PROJECT_ROOT"/generated/default/*.cpp; then
    echo "Generated source still contains unresolved calls." >&2
    exit 1
fi

echo "Code generation complete."
