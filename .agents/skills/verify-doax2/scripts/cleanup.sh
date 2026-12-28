#!/usr/bin/env bash
set -euo pipefail

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
REPO_ROOT="$(cd "$SCRIPT_DIR/../../../.." && pwd)"

if [[ $# -ne 2 || "$1" != "--run-id" ]]; then
    echo "Usage: $0 --run-id <id>" >&2
    exit 1
fi

RUN_ID="$2"
STATE_DIR="/tmp/doax2-verify-state-$RUN_ID"
EVIDENCE_DIR="$REPO_ROOT/out/verify-evidence/$RUN_ID"

if [[ -f "$STATE_DIR/pids" ]]; then
    while IFS= read -r pid; do
        [[ -z "$pid" ]] && continue
        if kill -0 "$pid" 2>/dev/null; then
            kill -TERM "$pid" 2>/dev/null || true
            DEADLINE=$((SECONDS + 8))
            while (( SECONDS < DEADLINE )); do
                if ! kill -0 "$pid" 2>/dev/null; then
                    break
                fi
                sleep 0.15
            done
            if kill -0 "$pid" 2>/dev/null; then
                kill -KILL "$pid" 2>/dev/null || true
                echo "KILLED_PID: $pid (SIGKILL)"
            else
                echo "STOPPED_PID: $pid (SIGTERM)"
            fi
        else
            echo "ALREADY_EXITED_PID: $pid"
        fi
    done < "$STATE_DIR/pids"
fi

if [[ -d "$STATE_DIR" ]]; then
    rm -rf "$STATE_DIR"
    echo "REMOVED_STATE_DIR: $STATE_DIR"
fi

if [[ -d "$EVIDENCE_DIR" ]]; then
    echo "PRESERVED_EVIDENCE_DIR: $EVIDENCE_DIR"
    ls -1 "$EVIDENCE_DIR"
else
    echo "NO_EVIDENCE_DIR: $EVIDENCE_DIR"
fi
