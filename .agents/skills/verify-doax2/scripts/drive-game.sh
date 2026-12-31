#!/usr/bin/env bash
set -euo pipefail

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
REPO_ROOT="$(cd "$SCRIPT_DIR/../../../.." && pwd)"

if [[ $# -lt 3 || "$1" != "--run-id" ]]; then
    echo "Usage: $0 --run-id <id> <tap|stick|capture|wait-screen|resize|minimize|restore|telemetry> [args...]" >&2
    exit 1
fi

RUN_ID="$2"
ACTION="$3"
shift 3

if [[ ! "$RUN_ID" =~ ^[A-Za-z0-9._-]+$ || "$RUN_ID" == "." || "$RUN_ID" == ".." ]]; then
    echo "Invalid --run-id: $RUN_ID" >&2
    exit 1
fi

EXPECTED_RUN_ID="$RUN_ID"
EXPECTED_STATE_DIR="/tmp/doax2-verify-state-$RUN_ID"
STATE_DIR="$EXPECTED_STATE_DIR"
if [[ ! -d "$STATE_DIR" || -L "$STATE_DIR" || ! -O "$STATE_DIR" ]]; then
    echo "Invalid or unowned state dir for RUN_ID=$RUN_ID ($STATE_DIR)" >&2
    exit 1
fi
if [[ ! -f "$STATE_DIR/meta.env" || -L "$STATE_DIR/meta.env" || ! -O "$STATE_DIR/meta.env" ]]; then
    echo "Run state not found for RUN_ID=$RUN_ID ($STATE_DIR/meta.env)" >&2
    exit 1
fi

GAME_PID=""
EVIDENCE_DIR=""
PAD_FILE=""
CAP_REQ=""
LOG_FILE=""
USER_ROOT=""
while IFS= read -r line; do
    [[ -z "$line" ]] && continue
    if [[ "$line" != *=* ]]; then
        echo "Malformed line in $EXPECTED_STATE_DIR/meta.env" >&2
        exit 1
    fi
    k="${line%%=*}"
    v="${line#*=}"
    case "$k" in
        RUN_ID) RUN_ID="$v" ;;
        GAME_PID) GAME_PID="$v" ;;
        STATE_DIR) STATE_DIR="$v" ;;
        EVIDENCE_DIR) EVIDENCE_DIR="$v" ;;
        PAD_FILE) PAD_FILE="$v" ;;
        CAP_REQ) CAP_REQ="$v" ;;
        LOG_FILE) LOG_FILE="$v" ;;
        USER_ROOT) USER_ROOT="$v" ;;
        *)
            echo "Unexpected key in $EXPECTED_STATE_DIR/meta.env: $k" >&2
            exit 1
            ;;
    esac
done < "$EXPECTED_STATE_DIR/meta.env"

if [[ "$RUN_ID" != "$EXPECTED_RUN_ID" || "$STATE_DIR" != "$EXPECTED_STATE_DIR" || ! "$GAME_PID" =~ ^[0-9]+$ || -z "$EVIDENCE_DIR" || -z "$PAD_FILE" || -z "$CAP_REQ" || -z "$LOG_FILE" || -z "$USER_ROOT" ]]; then
    echo "Incomplete or invalid run state in $EXPECTED_STATE_DIR/meta.env" >&2
    exit 1
fi

write_pad() {
    local mask="$1"
    local lx="$2"
    local ly="$3"
    local tmp="$PAD_FILE.tmp"
    printf 'buttons=%s lx=%s ly=%s\n' "$mask" "$lx" "$ly" > "$tmp"
    mv -f "$tmp" "$PAD_FILE"
}

button_mask() {
    case "${1,,}" in
        up|dpad_up) echo "1" ;;
        down|dpad_down) echo "2" ;;
        left|dpad_left) echo "4" ;;
        right|dpad_right) echo "8" ;;
        start) echo "10" ;;
        back) echo "20" ;;
        lb|left_shoulder) echo "100" ;;
        rb|right_shoulder) echo "200" ;;
        a) echo "1000" ;;
        b) echo "2000" ;;
        x) echo "4000" ;;
        y) echo "8000" ;;
        0x*) echo "${1#0x}" ;;
        *)
            echo "Unknown button: $1" >&2
            exit 1
            ;;
    esac
}

find_wid() {
    local visible_only="${1:-1}"
    local wid=""
    local tries=0
    if [[ "$visible_only" == "0" && -s "$STATE_DIR/wid" ]]; then
        cat "$STATE_DIR/wid"
        return 0
    fi
    while (( tries < 25 )); do
        if [[ "$visible_only" == "1" ]]; then
            wid="$(DISPLAY="${DISPLAY:-:0}" xdotool search --pid "$GAME_PID" --onlyvisible 2>/dev/null | tail -n 1 || true)"
        else
            wid="$(DISPLAY="${DISPLAY:-:0}" xdotool search --pid "$GAME_PID" 2>/dev/null | tail -n 1 || true)"
        fi
        if [[ -n "$wid" ]]; then
            printf '%s\n' "$wid" > "$STATE_DIR/wid"
            echo "$wid"
            return 0
        fi
        sleep 0.2
        tries=$((tries + 1))
    done
    echo "No X11 window found for PID $GAME_PID" >&2
    exit 1
}

case "$ACTION" in
    tap)
        BTN="${1:?button required}"
        HOLD="${2:-0.18}"
        AFTER="${3:-0.65}"
        MASK="$(button_mask "$BTN")"
        write_pad "$MASK" 0 0
        sleep "$HOLD"
        write_pad 0 0 0
        sleep "$AFTER"
        ;;
    stick)
        LX="${1:?lx required}"
        LY="${2:?ly required}"
        HOLD="${3:-0.5}"
        AFTER="${4:-0.3}"
        write_pad 0 "$LX" "$LY"
        sleep "$HOLD"
        write_pad 0 0 0
        sleep "$AFTER"
        ;;
    capture)
        LABEL="${1:?label required}"
        PPM="$STATE_DIR/${LABEL}.ppm"
        PNG="$EVIDENCE_DIR/${LABEL}.png"
        rm -f "$PPM" "$PNG"
        printf '%s\n' "$PPM" > "$CAP_REQ"
        DEADLINE=$((SECONDS + 8))
        CAPTURED=0
        while (( SECONDS < DEADLINE )); do
            if [[ -s "$PPM" ]]; then
                sleep 0.08
                ffmpeg -y -i "$PPM" "$PNG" -loglevel error
                rm -f "$PPM"
                CAPTURED=1
                break
            fi
            sleep 0.08
        done
        if [[ "$CAPTURED" -ne 1 || ! -s "$PNG" ]]; then
            echo "Capture failed for label=$LABEL" >&2
            exit 1
        fi
        echo "CAPTURED: $PNG"
        ;;
    wait-screen)
        SCREEN_ID="${1:?screen id required}"
        TIMEOUT="${2:-30}"
        DEADLINE=$((SECONDS + TIMEOUT))
        while (( SECONDS < DEADLINE )); do
            if grep -q "DOAX2 screen: ${SCREEN_ID} " "$LOG_FILE" 2>/dev/null; then
                echo "REACHED_SCREEN: $SCREEN_ID"
                exit 0
            fi
            sleep 0.25
        done
        echo "Timed out waiting for DOAX2 screen: $SCREEN_ID" >&2
        exit 1
        ;;
    resize)
        W="${1:?width required}"
        H="${2:?height required}"
        WID="$(find_wid)"
        DISPLAY="${DISPLAY:-:0}" xdotool windowsize "$WID" "$W" "$H"
        echo "RESIZED: wid=$WID ${W}x${H}"
        ;;
    minimize)
        WID="$(find_wid)"
        DISPLAY="${DISPLAY:-:0}" xdotool windowminimize "$WID"
        echo "MINIMIZED: wid=$WID"
        ;;
    restore)
        WID="$(find_wid 0)"
        DISPLAY="${DISPLAY:-:0}" xdotool windowmap "$WID"
        DISPLAY="${DISPLAY:-:0}" xdotool windowactivate "$WID"
        echo "RESTORED: wid=$WID"
        ;;
    telemetry)
        OUT="$EVIDENCE_DIR/telemetry.txt"
        {
            echo "=== VULKAN_DEVICE ==="
            grep -E "Selected Vulkan device" "$LOG_FILE" || true
            echo "=== PRESENT_QUEUE ==="
            grep -E "Dedicated present queue" "$LOG_FILE" || true
            echo "=== SWAPCHAIN ==="
            grep -E "VulkanPresenter: Created .* swapchain" "$LOG_FILE" || true
            echo "=== DRAW_SCALE ==="
            grep -E "Vulkan draw-scale swap sizing" "$LOG_FILE" || true
            echo "=== SCREENS_AND_FPS ==="
            grep -E "DOAX2 (screen:|engine frame rate:)" "$LOG_FILE" || true
            echo "=== ERRORS ==="
            grep -E "VK_ERROR|DeviceLost|SIGSEGV|FATAL" "$LOG_FILE" || true
        } > "$OUT"
        cat "$OUT"
        ;;
    *)
        echo "Unknown action: $ACTION" >&2
        exit 1
        ;;
esac
