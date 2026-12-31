#!/usr/bin/env bash
set -euo pipefail

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
REPO_ROOT="$(cd "$SCRIPT_DIR/../../../.." && pwd)"
RUN_ID=""
HAS_RUN_ID=0
WITH_TESTS=0

while [[ $# -gt 0 ]]; do
    case "$1" in
        --run-id)
            RUN_ID="$2"
            HAS_RUN_ID=1
            shift 2
            ;;
        --with-tests)
            WITH_TESTS=1
            shift
            ;;
        -h|--help)
            echo "Usage: $0 [--run-id <id>] [--with-tests]"
            exit 0
            ;;
        *)
            echo "Unknown argument: $1" >&2
            exit 1
            ;;
    esac
done

if [[ "$HAS_RUN_ID" -eq 1 ]]; then
    if [[ ! "$RUN_ID" =~ ^[A-Za-z0-9._-]+$ || "$RUN_ID" == "." || "$RUN_ID" == ".." ]]; then
        echo "Invalid --run-id: $RUN_ID" >&2
        exit 1
    fi
fi

FAIL=0
EXPECTED_XEX_SHA256="c4a14853e1f7af951be34f380604113703638780b36d5e74e674fe7431992870"

check_bin() {
    local rel="$1"
    local full="$REPO_ROOT/$rel"
    if [[ ! -e "$full" ]]; then
        echo "MISSING: $rel" >&2
        FAIL=1
        return
    fi
    if ldd "$full" 2>&1 | grep -q "not found"; then
        echo "BROKEN_LDD: $rel" >&2
        ldd "$full" | grep "not found" >&2
        FAIL=1
    else
        echo "BIN_OK: $rel"
    fi
}

check_bin "out/game/doax2"
check_bin "out/game/librexruntime.so"
check_bin "out/game/librexgpu-xenos.so"
check_bin "out/game/stfs_extract"
check_bin "CCs-DOAX2-Linux-Recomp-Launcher"

XEX_FOUND=""
for dir in "extracted game files here" "game"; do
    if [[ -d "$REPO_ROOT/$dir" ]]; then
        found="$(find "$REPO_ROOT/$dir" -maxdepth 1 -iname "default.xex" -type f -print -quit 2>/dev/null || true)"
        if [[ -n "$found" ]]; then
            XEX_FOUND="$found"
            break
        fi
    fi
done

if [[ -n "$XEX_FOUND" ]]; then
    ACTUAL_SHA="$(sha256sum "$XEX_FOUND" | awk '{print $1}')"
    if [[ "$ACTUAL_SHA" == "$EXPECTED_XEX_SHA256" ]]; then
        echo "GAME_XEX_OK: ${XEX_FOUND#"$REPO_ROOT/"} (sha256 verified)"
    else
        echo "GAME_XEX_SHA_MISMATCH: $ACTUAL_SHA" >&2
        FAIL=1
    fi
else
    echo "GAME_XEX_MISSING: place extracted default.xex in game/ or extracted game files here/" >&2
    FAIL=1
fi

if [[ -n "${DISPLAY:-}" ]]; then
    echo "DISPLAY_OK: X11 DISPLAY=$DISPLAY"
elif [[ -n "${WAYLAND_DISPLAY:-}" ]]; then
    echo "DISPLAY_OK: Wayland WAYLAND_DISPLAY=$WAYLAND_DISPLAY"
else
    echo "DISPLAY_MISSING: set DISPLAY or WAYLAND_DISPLAY" >&2
    FAIL=1
fi

for tool in python3 ffmpeg xdotool import ctest; do
    if command -v "$tool" >/dev/null 2>&1; then
        echo "TOOL_OK: $tool"
    else
        echo "TOOL_MISSING: $tool" >&2
        FAIL=1
    fi
done

if command -v vulkaninfo >/dev/null 2>&1; then
    echo "VULKAN_DEVICES:"
    vulkaninfo --summary 2>/dev/null | grep -E "GPU[0-9]+:|deviceName|deviceType" || true
fi

if [[ "$WITH_TESTS" -eq 1 ]]; then
    if ctest --test-dir "$REPO_ROOT/out/game" --output-on-failure; then
        echo "CTEST_OK"
    else
        echo "CTEST_FAIL" >&2
        FAIL=1
    fi
fi

if [[ -n "$RUN_ID" ]]; then
    STATE_DIR="/tmp/doax2-verify-state-$RUN_ID"
    EVIDENCE_DIR="$REPO_ROOT/out/verify-evidence/$RUN_ID"
    echo "RUN_ID: $RUN_ID"
    if [[ ! -d "$STATE_DIR" || -L "$STATE_DIR" || ! -O "$STATE_DIR" ]]; then
        echo "STATE_INVALID: $STATE_DIR" >&2
        FAIL=1
    elif [[ -f "$STATE_DIR/pids" && ! -L "$STATE_DIR/pids" && -O "$STATE_DIR/pids" ]]; then
        while IFS= read -r pid; do
            [[ -z "$pid" || ! "$pid" =~ ^[0-9]+$ ]] && continue
            if kill -0 "$pid" 2>/dev/null; then
                echo "PID_ALIVE: $pid"
            else
                echo "PID_DEAD: $pid" >&2
                FAIL=1
            fi
        done < "$STATE_DIR/pids"
    else
        echo "STATE_MISSING: $STATE_DIR/pids" >&2
        FAIL=1
    fi
    if [[ -f "$EVIDENCE_DIR/doax2.log" ]]; then
        grep -E "Selected Vulkan device|Dedicated present queue|Created .* swapchain|DOAX2 screen:|DOAX2 engine frame rate:|VK_ERROR|DeviceLost|SIGSEGV" "$EVIDENCE_DIR/doax2.log" | tail -n 12 || true
    fi
fi

if [[ "$FAIL" -ne 0 ]]; then
    echo "DOCTOR_STATUS: FAIL" >&2
    exit 1
fi
echo "DOCTOR_STATUS: OK"
