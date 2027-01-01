#!/usr/bin/env bash
set -euo pipefail

PROJECT_ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
TARGET_DIR="$PROJECT_ROOT"
EXTRA_PATTERNS=()

while [[ $# -gt 0 ]]; do
    case "$1" in
        --extra)
            EXTRA_PATTERNS+=("$2")
            shift 2
            ;;
        -h|--help)
            echo "Usage: $0 [--extra <regex>] [directory]"
            exit 0
            ;;
        *)
            TARGET_DIR="$1"
            shift
            ;;
    esac
done

TARGET_DIR="$(cd "$TARGET_DIR" && pwd)"

escape_regex() {
    printf '%s' "$1" | sed -E 's/[][(){}.^$*+?|\\]/\\&/g'
}

PATTERNS=(
    '/home/[A-Za-z0-9._-]+/'
    '[A-Za-z]:[/\\]Users[/\\]'
    'comfyui\.local'
    '-----BEGIN ''[A-Z0-9 ]*PRIVATE KEY-----'
)

if [[ -n "${HOME:-}" && "${#HOME}" -ge 4 ]]; then
    PATTERNS+=("$(escape_regex "$HOME")")
fi

if [[ -n "${USER:-}" && "${#USER}" -ge 3 ]]; then
    PATTERNS+=("$(escape_regex "$USER")")
fi

GIT_NAME="$(git -C "$PROJECT_ROOT" config user.name 2>/dev/null || true)"
GIT_EMAIL="$(git -C "$PROJECT_ROOT" config user.email 2>/dev/null || true)"
if [[ -n "$GIT_NAME" && "${#GIT_NAME}" -ge 3 ]]; then
    PATTERNS+=("$(escape_regex "$GIT_NAME")")
fi
if [[ -n "$GIT_EMAIL" && "${#GIT_EMAIL}" -ge 3 ]]; then
    PATTERNS+=("$(escape_regex "$GIT_EMAIL")")
fi

for extra in "${EXTRA_PATTERNS[@]}"; do
    if [[ -n "$extra" ]]; then
        PATTERNS+=("$extra")
    fi
done

COMBINED_REGEX="$(IFS='|'; echo "${PATTERNS[*]}")"
FORBIDDEN_PATH_REGEX='(^|/)(userdata|logs|captures|Backups|save-backup|photos|mods|textures-dump|extracted game files here)(/|$)|\.(log|dmp|rdc|iso|xex|xexp|xcp|sfd|xwb|xgs|afs|stfs)$|(^|/)(launcher\.ini|mods\.toml|active_mods\.toml)$|B13EBABEBABEBABE'
ALLOWED_PUBLIC_REGEX='Synergyart/CCs-DOAX2-Linux-Recomp|hibikifukui22/Dead-or-Alive-Xtreme-2-Recompilation|Copyright \(c\) [0-9-]+,? Synergyart'

FILES=()
if [[ "$TARGET_DIR" == "$PROJECT_ROOT" ]] && git -C "$PROJECT_ROOT" rev-parse --is-inside-work-tree >/dev/null 2>&1; then
    while IFS= read -r -d '' rel; do
        FILES+=("$rel")
    done < <(git -C "$PROJECT_ROOT" ls-files -z --cached --others --exclude-standard)
else
    while IFS= read -r -d '' abs; do
        rel="${abs#"$TARGET_DIR/"}"
        FILES+=("$rel")
    done < <(find "$TARGET_DIR" -type f \
        ! -path '*/.git/*' \
        ! -path '*/sdk/rexglue-sdk/thirdparty/*' \
        ! -path '*/sdk/rexglue-sdk/out/*' \
        ! -path '*/out/build/*' \
        -print0)
fi

is_allowed_mod_path() {
    local p="$1"
    [[ "$p" == *".."* ]] && return 1
    [[ "$p" =~ \.(log|dmp|rdc|iso|xex|xexp|xcp|sfd|xwb|xgs|afs|stfs)$|(^|/)(launcher\.ini|mods\.toml|active_mods\.toml)$|B13EBABEBABEBABE ]] && return 1
    [[ "$p" == "mods/README.md" || "$p" == mods/volleyball-camera-views/* || "$p" == mods/cpu-difficulty/* || "$p" == mods/slot-machine-odds/* || "$p" == mods/pool-hopping-prompts/* ]]
}

PROBLEMS=()

if [[ "$TARGET_DIR" == "$PROJECT_ROOT" ]] && git -C "$PROJECT_ROOT" rev-parse --is-inside-work-tree >/dev/null 2>&1; then
    while IFS= read -r staged; do
        [[ -z "$staged" ]] && continue
        if [[ "$staged" == game/* && "$staged" != "game/README.md" ]]; then
            PROBLEMS+=("staged forbidden path: $staged")
        elif [[ "$staged" == mods/* ]] && ! is_allowed_mod_path "$staged"; then
            PROBLEMS+=("staged forbidden path: $staged")
        elif [[ "$staged" =~ ^(generated|out|userdata|Backups|save-backup|photos|textures-dump)/ || "$staged" == "config/launcher.ini" || "$staged" == "config/mods.toml" || "$staged" == "config/active_mods.toml" || "$staged" == "CCs-DOAX2-Linux-Recomp-Launcher" || "$staged" == */CCs-DOAX2-Linux-Recomp-Launcher || "$staged" == *.map || "$staged" == "CMakeUserPresets.json" || "$staged" == */CMakeUserPresets.json ]]; then
            PROBLEMS+=("staged forbidden path: $staged")
        fi
    done < <(git -C "$PROJECT_ROOT" diff --cached --name-only)
fi

for rel in "${FILES[@]}"; do
    [[ -z "$rel" ]] && continue
    [[ "$rel" == "sdk/rexglue-sdk" ]] && continue
    [[ "$rel" == sdk/rexglue-sdk/thirdparty/* ]] && continue
    [[ "$rel" == sdk/rexglue-sdk/out/* ]] && continue

    if [[ "$rel" =~ $FORBIDDEN_PATH_REGEX ]] && ! is_allowed_mod_path "$rel"; then
        PROBLEMS+=("forbidden file: $rel")
        continue
    fi

    [[ "$rel" == "scripts/check-personal-data.sh" ]] && continue

    full="$TARGET_DIR/$rel"
    [[ ! -f "$full" ]] && continue

    case "${rel,,}" in
        *.png|*.jpg|*.jpeg|*.webp|*.ico|*.wav|*.ogg|*.bin|*.spv)
            continue
            ;;
    esac

    if grep -Iq . "$full" 2>/dev/null; then
        MATCH="$(sed -E "s#$ALLOWED_PUBLIC_REGEX#PUBLIC_REF#g" "$full" | grep -Ein -m 1 -- "$COMBINED_REGEX" || true)"
        if [[ -n "$MATCH" ]]; then
            PROBLEMS+=("$rel:$MATCH")
        fi
    fi
done

if [[ "${#PROBLEMS[@]}" -gt 0 ]]; then
    for problem in "${PROBLEMS[@]}"; do
        echo "PERSONAL DATA: $problem" >&2
    done
    echo "${#PROBLEMS[@]} issue(s) found." >&2
    exit 1
fi

echo "No personal data or forbidden files found in $TARGET_DIR (${#FILES[@]} files checked)."
