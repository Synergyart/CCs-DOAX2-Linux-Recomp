#!/usr/bin/env bash
set -euo pipefail

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
REPO_ROOT="$(cd "$SCRIPT_DIR/../../../.." && pwd)"

RUN_ID="$(date -u +%Y%m%dT%H%M%SZ)-$$"
MODE="gui"
RUN_LOCALE="C.UTF-8"
CAPTURE_LABEL="launcher_main"
HOLD_SEC="1.2"

while [[ $# -gt 0 ]]; do
    case "$1" in
        --run-id) RUN_ID="$2"; shift 2 ;;
        --mode) MODE="$2"; shift 2 ;;
        --locale) RUN_LOCALE="$2"; shift 2 ;;
        --capture) CAPTURE_LABEL="$2"; shift 2 ;;
        --hold-sec) HOLD_SEC="$2"; shift 2 ;;
        -h|--help)
            echo "Usage: $0 [--run-id <id>] [--mode <gui|ctest>] [--locale <loc>] [--capture <label>] [--hold-sec <sec>]"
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

STATE_DIR="/tmp/doax2-verify-state-$RUN_ID"
EVIDENCE_DIR="$REPO_ROOT/out/verify-evidence/$RUN_ID"
LAUNCHER="$REPO_ROOT/CCs-DOAX2-Linux-Recomp-Launcher"

if ! mkdir -m 0700 "$STATE_DIR" 2>/dev/null; then
    echo "Refusing to reuse existing or inaccessible state dir: $STATE_DIR" >&2
    exit 1
fi
mkdir -p "$EVIDENCE_DIR"

hash_state() {
    local out="$1"
    {
        if [[ -d "$REPO_ROOT/userdata" ]]; then
            find "$REPO_ROOT/userdata" -type f -exec sha256sum {} + | sort
        fi
        if [[ -f "$REPO_ROOT/config/launcher.ini" ]]; then
            sha256sum "$REPO_ROOT/config/launcher.ini"
        fi
    } > "$out"
}

if [[ "$MODE" == "ctest" ]]; then
    OUT_FILE="$EVIDENCE_DIR/launcher_ctest.txt"
    set +e
    LANG="$RUN_LOCALE" LC_ALL="$RUN_LOCALE" \
        ctest --test-dir "$REPO_ROOT/out/game" -R doax2_launcher_core --output-on-failure >"$OUT_FILE" 2>&1
    RC=$?
    set -e
    echo "EXIT_RC=$RC" >> "$OUT_FILE"
    cat "$OUT_FILE"
    exit "$RC"
fi

if [[ "$MODE" != "gui" ]]; then
    echo "Unknown mode: $MODE (expected gui or ctest)" >&2
    exit 1
fi

if [[ ! -x "$LAUNCHER" ]]; then
    echo "Launcher binary not found: $LAUNCHER" >&2
    exit 1
fi

hash_state "$STATE_DIR/hashes_before.txt"
ERR_FILE="$EVIDENCE_DIR/launcher.stderr"
OUT_PNG="$EVIDENCE_DIR/${CAPTURE_LABEL}.png"
rm -f "$ERR_FILE" "$OUT_PNG"

DISPLAY="${DISPLAY:-:0}" LANG="$RUN_LOCALE" LC_ALL="$RUN_LOCALE" \
    "$LAUNCHER" >/dev/null 2>"$ERR_FILE" &
LPID=$!
echo "$LPID" >> "$STATE_DIR/pids"

WID=""
DEADLINE=$((SECONDS + 10))
while (( SECONDS < DEADLINE )); do
    if ! kill -0 "$LPID" 2>/dev/null; then
        echo "Launcher exited early; stderr:" >&2
        cat "$ERR_FILE" >&2
        exit 1
    fi
    WID="$(DISPLAY="${DISPLAY:-:0}" xdotool search --pid "$LPID" --onlyvisible 2>/dev/null | tail -n 1 || true)"
    if [[ -n "$WID" ]]; then
        break
    fi
    sleep 0.15
done

if [[ -z "$WID" ]]; then
    echo "Timed out waiting for launcher window; run cleanup.sh --run-id $RUN_ID" >&2
    exit 1
fi

sleep "$HOLD_SEC"
DISPLAY="${DISPLAY:-:0}" import -window "$WID" "$OUT_PNG"

hash_state "$STATE_DIR/hashes_after.txt"
if ! diff -u "$STATE_DIR/hashes_before.txt" "$STATE_DIR/hashes_after.txt" >"$EVIDENCE_DIR/launcher_state_diff.txt"; then
    echo "WARNING: userdata or config/launcher.ini changed during GUI smoke run" >&2
fi

STDERR_BYTES="$(wc -c < "$ERR_FILE")"
echo "RUN_ID=$RUN_ID"
echo "LAUNCHER_PID=$LPID"
echo "WINDOW_ID=$WID"
echo "CAPTURED=$OUT_PNG"
echo "STDERR_BYTES=$STDERR_BYTES"
echo "EVIDENCE_DIR=$EVIDENCE_DIR"
