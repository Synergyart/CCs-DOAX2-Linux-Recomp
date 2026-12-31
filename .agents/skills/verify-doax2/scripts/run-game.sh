#!/usr/bin/env bash
set -euo pipefail

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
REPO_ROOT="$(cd "$SCRIPT_DIR/../../../.." && pwd)"

RUN_ID="$(date -u +%Y%m%dT%H%M%SZ)-$$"
GPU_SELECTOR="0"
SCALE="1"
WIDTH="1280"
HEIGHT="720"
FULLSCREEN="false"
FPS_MODE="60"
HIRES_PHOTOS="true"
SEED_USERDATA="empty"
PREPARE_MINIGAME=""
RUN_LOCALE="C.UTF-8"
WAIT_TIMEOUT="30"

while [[ $# -gt 0 ]]; do
    case "$1" in
        --run-id) RUN_ID="$2"; shift 2 ;;
        --gpu) GPU_SELECTOR="$2"; shift 2 ;;
        --scale) SCALE="$2"; shift 2 ;;
        --width) WIDTH="$2"; shift 2 ;;
        --height) HEIGHT="$2"; shift 2 ;;
        --fullscreen) FULLSCREEN="$2"; shift 2 ;;
        --fps) FPS_MODE="$2"; shift 2 ;;
        --hires-photos) HIRES_PHOTOS="$2"; shift 2 ;;
        --seed-userdata) SEED_USERDATA="$2"; shift 2 ;;
        --prepare-minigame) PREPARE_MINIGAME="$2"; shift 2 ;;
        --locale) RUN_LOCALE="$2"; shift 2 ;;
        --timeout) WAIT_TIMEOUT="$2"; shift 2 ;;
        -h|--help)
            echo "Usage: $0 [--run-id <id>] [--gpu <sel>] [--scale <1-4>] [--width <w>] [--height <h>] [--fullscreen <true|false>] [--fps <30|60>] [--hires-photos <true|false>] [--seed-userdata <empty|path>] [--prepare-minigame <preset>] [--locale <loc>] [--timeout <sec>]"
            exit 0
            ;;
        *)
            echo "Unknown argument: $1" >&2
            exit 1
            ;;
    esac
done

if [[ ! "$RUN_ID" =~ ^[A-Za-z0-9._-]+$ || "$RUN_ID" == "." || "$RUN_ID" == ".." ]]; then
    echo "Invalid --run-id: $RUN_ID" >&2
    exit 1
fi

if [[ -n "$PREPARE_MINIGAME" && "$SEED_USERDATA" == "empty" ]]; then
    echo "--prepare-minigame requires --seed-userdata <path> (cannot use --seed-userdata empty)" >&2
    exit 1
fi

STATE_DIR="/tmp/doax2-verify-state-$RUN_ID"
EVIDENCE_DIR="$REPO_ROOT/out/verify-evidence/$RUN_ID"
USER_ROOT="$STATE_DIR/userdata"
PAD_FILE="$STATE_DIR/pad.txt"
CAP_REQ="$STATE_DIR/cap_req.txt"
LOG_FILE="$EVIDENCE_DIR/doax2.log"
ERR_FILE="$EVIDENCE_DIR/doax2.stderr"

if ! mkdir -m 0700 "$STATE_DIR" 2>/dev/null; then
    echo "Refusing to reuse existing or inaccessible state dir: $STATE_DIR" >&2
    exit 1
fi
mkdir -p "$EVIDENCE_DIR"

if [[ "$SEED_USERDATA" == "empty" ]]; then
    mkdir -p "$USER_ROOT"
else
    SEED_PATH="$SEED_USERDATA"
    if [[ ! "$SEED_PATH" = /* ]]; then
        SEED_PATH="$REPO_ROOT/$SEED_PATH"
    fi
    if [[ ! -d "$SEED_PATH" ]]; then
        rm -rf "$STATE_DIR"
        echo "Seed userdata directory not found: $SEED_PATH" >&2
        exit 1
    fi
    cp -a "$SEED_PATH" "$USER_ROOT"
    if [[ -n "$PREPARE_MINIGAME" ]]; then
        UPS_DAT="$(find "$USER_ROOT" -type f -iname "ups.dat" -printf '%T@ %p\n' 2>/dev/null | sort -rn | awk 'NR==1 {sub(/^[^ ]+ /, ""); print}')"
        if [[ -z "$UPS_DAT" || ! -f "$UPS_DAT" ]]; then
            rm -rf "$STATE_DIR"
            rmdir "$EVIDENCE_DIR" 2>/dev/null || true
            echo "No ups.dat found in disposable userdata copy: $USER_ROOT" >&2
            exit 1
        fi
        if ! python3 "$SCRIPT_DIR/prepare-save-minigame.py" "$UPS_DAT" "$PREPARE_MINIGAME"; then
            rm -rf "$STATE_DIR"
            rmdir "$EVIDENCE_DIR" 2>/dev/null || true
            exit 1
        fi
    fi
fi

GAME_ROOT=""
for dir in "extracted game files here" "game"; do
    if [[ -d "$REPO_ROOT/$dir" ]]; then
        found="$(find "$REPO_ROOT/$dir" -maxdepth 1 -iname "default.xex" -type f -print -quit 2>/dev/null || true)"
        if [[ -n "$found" ]]; then
            GAME_ROOT="$REPO_ROOT/$dir"
            break
        fi
    fi
done

if [[ -z "$GAME_ROOT" ]]; then
    rm -rf "$STATE_DIR"
    echo "No default.xex found under game/ or extracted game files here/" >&2
    exit 1
fi

printf 'buttons=0 lx=0 ly=0\n' > "$PAD_FILE"
rm -f "$CAP_REQ" "$LOG_FILE" "$ERR_FILE"

ENGINE_60="true"
REFRESH_RATE="120"
if [[ "$FPS_MODE" == "30" ]]; then
    ENGINE_60="false"
    REFRESH_RATE="60"
fi

ARGS=(
    "--game_data_root=$GAME_ROOT"
    "--user_data_root=$USER_ROOT"
    "--log_file=$LOG_FILE"
    "--gpu_capture_request_file=$CAP_REQ"
    "--input_test_pad_file=$PAD_FILE"
    "--gpu_plugin=xenos"
    "--gpu_backend=vulkan"
    "--vulkan_device=$GPU_SELECTOR"
    "--vulkan_allow_present_mode_immediate=false"
    "--vulkan_allow_present_mode_fifo_relaxed=false"
    "--window_width=$WIDTH"
    "--window_height=$HEIGHT"
    "--video_mode_width=$WIDTH"
    "--video_mode_height=$HEIGHT"
    "--resolution_scale=$SCALE"
    "--anisotropic_override=5"
    "--native_2x_msaa=true"
    "--doax2_native_markers=true"
    "--gpu_force_1x_msaa=false"
    "--gpu_native_tiling=true"
    "--gpu_native_clears=true"
    "--gpu_native_transfer_elision=true"
    "--d3d12_doax2_incremental_resolve=true"
    "--vsync=true"
    "--video_mode_refresh_rate=$REFRESH_RATE"
    "--vblank_counter_rate_multiplier=1"
    "--doax2_engine_60fps=$ENGINE_60"
    "--doax2_shadow_quality=3"
    "--doax2_music_volume_bridge=true"
    "--gpu_allow_invalid_fetch_constants=true"
    "--fullscreen=$FULLSCREEN"
    "--doax2_fps_overlay=false"
    "--swap_post_effect=none"
    "--execute_unclipped_draw_vs_on_cpu=true"
    "--execute_unclipped_draw_vs_on_cpu_with_scissor=true"
    "--gpu_display_locked_vblank=true"
    "--gpu_precise_vblank_timer=true"
    "--present_ui_with_guest_frames=true"
    "--doax2_native60_counter_scan=false"
    "--readback_resolve=fast"
    "--readback_resolve_frame_only=true"
    "--hires_resolve_capture=$HIRES_PHOTOS"
    "--hires_resolve_capture_aspect=1.5"
    "--doax2_hires_photos=$HIRES_PHOTOS"
)

if [[ "$ENGINE_60" == "true" ]]; then
    ARGS+=(
        "--doax2_native60_tick_scale=0.5"
        "--doax2_native60_menu_transition_scale=2"
        "--doax2_native60_menu_window_scale=4"
        "--doax2_native60_menu_repeat_scale=2"
    )
fi

env -u NVPRESENT_ENABLE_SMOOTH_MOTION \
    DISPLAY="${DISPLAY:-:0}" \
    LANG="$RUN_LOCALE" \
    LC_ALL="$RUN_LOCALE" \
    "$REPO_ROOT/out/game/doax2" "${ARGS[@]}" >/dev/null 2>"$ERR_FILE" &
GAME_PID=$!

echo "$GAME_PID" >> "$STATE_DIR/pids"
printf 'RUN_ID=%s\nGAME_PID=%s\nSTATE_DIR=%s\nEVIDENCE_DIR=%s\nPAD_FILE=%s\nCAP_REQ=%s\nLOG_FILE=%s\nUSER_ROOT=%s\n' \
    "$RUN_ID" "$GAME_PID" "$STATE_DIR" "$EVIDENCE_DIR" "$PAD_FILE" "$CAP_REQ" "$LOG_FILE" "$USER_ROOT" \
    > "$STATE_DIR/meta.env"

DEADLINE=$((SECONDS + WAIT_TIMEOUT))
READY=0
while (( SECONDS < DEADLINE )); do
    if ! kill -0 "$GAME_PID" 2>/dev/null; then
        echo "doax2 exited early during startup; check $LOG_FILE and $ERR_FILE" >&2
        exit 1
    fi
    if [[ -f "$LOG_FILE" ]] && grep -q "VulkanPresenter: Created" "$LOG_FILE" && grep -q "DOAX2 engine frame rate:" "$LOG_FILE"; then
        READY=1
        break
    fi
    sleep 0.25
done

if [[ "$READY" -ne 1 ]]; then
    echo "Timed out waiting for doax2 readiness ($WAIT_TIMEOUT s); run cleanup.sh --run-id $RUN_ID" >&2
    exit 1
fi

echo "RUN_ID=$RUN_ID"
echo "GAME_PID=$GAME_PID"
echo "STATE_DIR=$STATE_DIR"
echo "EVIDENCE_DIR=$EVIDENCE_DIR"
echo "LOG_FILE=$LOG_FILE"
