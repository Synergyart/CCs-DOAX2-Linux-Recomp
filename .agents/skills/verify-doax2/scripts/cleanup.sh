#!/usr/bin/env bash
set -euo pipefail

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
REPO_ROOT="$(cd "$SCRIPT_DIR/../../../.." && pwd)"

if [[ $# -ne 2 || "$1" != "--run-id" ]]; then
    echo "Usage: $0 --run-id <id>" >&2
    exit 1
fi

RUN_ID="$2"
if [[ ! "$RUN_ID" =~ ^[A-Za-z0-9._-]+$ || "$RUN_ID" == "." || "$RUN_ID" == ".." ]]; then
    echo "Invalid --run-id: $RUN_ID" >&2
    exit 1
fi

STATE_DIR="/tmp/doax2-verify-state-$RUN_ID"
EVIDENCE_DIR="$REPO_ROOT/out/verify-evidence/$RUN_ID"

if [[ -L "$STATE_DIR" ]]; then
    echo "Refusing to remove symlink state dir: $STATE_DIR" >&2
    exit 1
fi

if [[ -e "$STATE_DIR" ]]; then
    if [[ ! -d "$STATE_DIR" || ! -O "$STATE_DIR" ]]; then
        echo "Refusing to remove unowned or non-directory state dir: $STATE_DIR" >&2
        exit 1
    fi
    if [[ -f "$STATE_DIR/pids" && ! -L "$STATE_DIR/pids" && -O "$STATE_DIR/pids" ]]; then
        while IFS= read -r pid; do
            [[ -z "$pid" || ! "$pid" =~ ^[0-9]+$ ]] && continue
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
    rm -rf "$STATE_DIR"
    echo "REMOVED_STATE_DIR: $STATE_DIR"
fi

if [[ -d "$EVIDENCE_DIR" ]]; then
    echo "PRESERVED_EVIDENCE_DIR: $EVIDENCE_DIR"
    ls -1 "$EVIDENCE_DIR"
else
    echo "NO_EVIDENCE_DIR: $EVIDENCE_DIR"
fi
