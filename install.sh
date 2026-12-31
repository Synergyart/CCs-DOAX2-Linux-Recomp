#!/usr/bin/env bash
set -euo pipefail

PROJECT_ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
CALLER_PWD="$PWD"
PRESET="linux-amd64-release"
BUILD_REL="out/game"
JOBS="$(nproc 2>/dev/null || echo 4)"
ISO_INPUT=""
SKIP_SDK_BUILD=0
SKIP_TESTS=0
NO_LAUNCH=0

print_usage() {
    printf '%s\n' \
        "Usage: ./install.sh [OPTIONS] [ISO_PATH]" \
        "" \
        "Automatically sets up the SDK, extracts the Xbox 360 ISO (if needed)," \
        "generates recompiled C++ code, configures, builds, runs host tests," \
        "and opens CCs-DOAX2-Linux-Recomp-Launcher." \
        "" \
        "Arguments:" \
        "  ISO_PATH                Path to your Dead or Alive Xtreme 2 Xbox 360 .iso image." \
        "                          Optional if game/default.xex already exists." \
        "" \
        "Options:" \
        "  -j, --jobs <N>          Parallel build jobs (default: all CPU cores)." \
        "  --preset <name>         CMake preset (default: linux-amd64-release)." \
        "  --build-dir <relpath>   Build directory relative to repo root (default: out/game)." \
        "  --skip-sdk-build        Pass --skip-build to scripts/setup-sdk.sh." \
        "  --skip-tests            Skip running ctest after building." \
        "  --no-launch             Finish after tests without opening the launcher." \
        "  -h, --help              Show this help message and exit."
}

die() {
    printf 'Error: %s\n' "$1" >&2
    exit 1
}

print_step() {
    local step_num="$1"
    local step_total="$2"
    local message="$3"
    printf '\n[%s/%s] %s\n' "$step_num" "$step_total" "$message"
}

normalize_interactive_path() {
    local raw="$1"
    raw="${raw#"${raw%%[![:space:]]*}"}"
    raw="${raw%"${raw##*[![:space:]]}"}"
    if [[ "${#raw}" -ge 2 ]]; then
        if [[ "${raw:0:1}" == "'" && "${raw: -1}" == "'" ]]; then
            raw="${raw:1:${#raw}-2}"
        elif [[ "${raw:0:1}" == '"' && "${raw: -1}" == '"' ]]; then
            raw="${raw:1:${#raw}-2}"
        fi
    fi
    if [[ "$raw" == "~/"* && -n "${HOME:-}" ]]; then
        raw="${HOME}/${raw#\~/}"
    fi
    if [[ ! -e "$raw" && "$raw" == *"\\ "* ]]; then
        local unescaped="${raw//\\ / }"
        if [[ -e "$unescaped" ]]; then
            raw="$unescaped"
        fi
    fi
    printf '%s' "$raw"
}

find_existing_xex() {
    local candidate_dir found
    for candidate_dir in "$PROJECT_ROOT/game" "$PROJECT_ROOT/extracted game files here"; do
        if [[ -d "$candidate_dir" ]]; then
            found="$(find "$candidate_dir" -maxdepth 1 -type f -iname 'default.xex' -print -quit 2>/dev/null || true)"
            if [[ -n "$found" ]]; then
                printf '%s' "$found"
                return 0
            fi
        fi
    done
    return 1
}

find_single_iso() {
    local dir
    local -a matches
    for dir in "$PROJECT_ROOT/game" "$PROJECT_ROOT"; do
        [[ -d "$dir" ]] || continue
        shopt -s nullglob nocaseglob
        matches=("$dir"/*.iso)
        shopt -u nullglob nocaseglob
        if [[ "${#matches[@]}" -eq 1 && -f "${matches[0]}" && -r "${matches[0]}" ]]; then
            printf '%s' "${matches[0]}"
            return 0
        fi
    done
    return 1
}

resolve_iso_file() {
    local candidate="$1"
    local full_candidate="$candidate"
    if [[ "$full_candidate" != /* ]]; then
        full_candidate="$CALLER_PWD/$full_candidate"
    fi
    if [[ -d "$full_candidate" ]]; then
        printf "Error: '%s' is a directory, not an .iso file.\n" "$candidate" >&2
        return 1
    fi
    if [[ ! -f "$full_candidate" ]]; then
        printf "Error: ISO file not found: %s\n" "$candidate" >&2
        return 1
    fi
    if [[ ! -r "$full_candidate" ]]; then
        printf "Error: ISO file is not readable: %s\n" "$candidate" >&2
        return 1
    fi
    realpath -- "$full_candidate"
}

check_prerequisites() {
    if [[ "$(uname -s)" != "Linux" ]]; then
        die "This installer supports Linux only."
    fi
    if [[ "$(uname -m)" != "x86_64" ]]; then
        die "This installer requires a 64-bit x86_64 Linux system (detected: $(uname -m))."
    fi
    if [[ ! -e "$PROJECT_ROOT/.git" ]]; then
        die "Missing .git repository metadata. Clone with: git clone --recurse-submodules https://github.com/Synergyart/CCs-DOAX2-Linux-Recomp.git"
    fi

    local -a missing_tools=()
    local -a missing_libs=()
    local tool pkg_config_bin=""

    for tool in git cmake ninja clang clang++ python3 ctest sha256sum realpath; do
        if ! command -v "$tool" >/dev/null 2>&1; then
            missing_tools+=("$tool")
        fi
    done

    if ! command -v ld.lld >/dev/null 2>&1 && ! command -v lld >/dev/null 2>&1; then
        missing_tools+=("lld")
    fi

    if command -v pkg-config >/dev/null 2>&1; then
        pkg_config_bin="pkg-config"
    elif command -v pkgconf >/dev/null 2>&1; then
        pkg_config_bin="pkgconf"
    else
        missing_tools+=("pkgconf")
    fi

    if [[ -n "$pkg_config_bin" ]]; then
        if ! "$pkg_config_bin" --exists gtk+-3.0; then
            missing_libs+=("gtk+-3.0 (gtk3)")
        fi
        if ! "$pkg_config_bin" --exists sdl3; then
            missing_libs+=("sdl3")
        fi
        if ! "$pkg_config_bin" --exists vulkan && [[ ! -f /usr/include/vulkan/vulkan.h ]]; then
            missing_libs+=("vulkan (vulkan-headers / vulkan-icd-loader)")
        fi
    fi

    if [[ "${#missing_tools[@]}" -gt 0 || "${#missing_libs[@]}" -gt 0 ]]; then
        printf 'Error: Missing required build dependencies.\n' >&2
        if [[ "${#missing_tools[@]}" -gt 0 ]]; then
            printf '  Missing tools: %s\n' "${missing_tools[*]}" >&2
        fi
        if [[ "${#missing_libs[@]}" -gt 0 ]]; then
            printf '  Missing libraries: %s\n' "${missing_libs[*]}" >&2
        fi
        printf '%s\n' \
            "" \
            "On CachyOS / Arch Linux, install prerequisites with:" \
            "  sudo pacman -S --needed base-devel git cmake ninja clang lld pkgconf python \\" \
            "    vulkan-icd-loader vulkan-headers vulkan-tools wayland-protocols \\" \
            "    gtk3 sdl3 pipewire pipewire-pulse pipewire-alsa libevdev" \
            "" \
            "See docs/BUILDING.md for full dependency details." >&2
        exit 1
    fi

    local req_script
    for req_script in setup-sdk.sh extract-iso.py generate-code.sh configure-game.sh build-game.sh; do
        if [[ ! -x "$PROJECT_ROOT/scripts/$req_script" ]]; then
            die "Required script is missing or not executable: scripts/$req_script"
        fi
    done
}

while [[ $# -gt 0 ]]; do
    case "$1" in
        -j|--jobs)
            [[ $# -ge 2 ]] || die "Option $1 requires a positive integer value."
            JOBS="$2"
            shift 2
            ;;
        --preset)
            [[ $# -ge 2 ]] || die "Option $1 requires a preset name."
            PRESET="$2"
            shift 2
            ;;
        --build-dir)
            [[ $# -ge 2 ]] || die "Option $1 requires a relative build directory."
            BUILD_REL="$2"
            shift 2
            ;;
        --skip-sdk-build)
            SKIP_SDK_BUILD=1
            shift
            ;;
        --skip-tests)
            SKIP_TESTS=1
            shift
            ;;
        --no-launch)
            NO_LAUNCH=1
            shift
            ;;
        -h|--help)
            print_usage
            exit 0
            ;;
        --)
            shift
            if [[ $# -gt 0 ]]; then
                [[ -z "$ISO_INPUT" ]] || die "Only one ISO path may be provided."
                ISO_INPUT="$1"
                shift
            fi
            if [[ $# -gt 0 ]]; then
                die "Unexpected extra argument: $1"
            fi
            ;;
        -*)
            die "Unknown option: $1 (use --help for usage)"
            ;;
        *)
            [[ -z "$ISO_INPUT" ]] || die "Unexpected extra argument: $1 (only one ISO path is accepted)"
            ISO_INPUT="$1"
            shift
            ;;
    esac
done

if [[ ! "$JOBS" =~ ^[1-9][0-9]*$ ]]; then
    die "Invalid --jobs value: $JOBS (must be a positive integer)"
fi

if [[ ! "$PRESET" =~ ^[A-Za-z0-9._-]+$ ]]; then
    die "Invalid --preset value: $PRESET"
fi

if [[ -z "$BUILD_REL" || "$BUILD_REL" == /* || "$BUILD_REL" == -* || "$BUILD_REL" == ".." || "$BUILD_REL" == "../"* || "$BUILD_REL" == *"/.." || "$BUILD_REL" == *"/../"* ]]; then
    die "Invalid --build-dir value: $BUILD_REL (must be a safe path relative to the repository root)"
fi

check_prerequisites

NEED_EXTRACT=0
ISO_RESOLVED=""
EXISTING_XEX=""

if [[ -n "$ISO_INPUT" ]]; then
    ISO_RESOLVED="$(resolve_iso_file "$ISO_INPUT")" || exit 1
    NEED_EXTRACT=1
else
    EXISTING_XEX="$(find_existing_xex || true)"
    if [[ -n "$EXISTING_XEX" ]]; then
        NEED_EXTRACT=0
    else
        DETECTED_ISO="$(find_single_iso || true)"
        if [[ -t 0 ]]; then
            while true; do
                if [[ -n "$DETECTED_ISO" ]]; then
                    DETECTED_REL="${DETECTED_ISO#"$PROJECT_ROOT/"}"
                    printf 'Detected ISO image: %s\n' "$DETECTED_REL"
                    if ! read -r -p "Press Enter to use it, or enter the path to your Dead or Alive Xtreme 2 .iso: " entered_path; then
                        die "Aborted: no ISO path provided."
                    fi
                    entered_path="$(normalize_interactive_path "$entered_path")"
                    if [[ -z "$entered_path" ]]; then
                        entered_path="$DETECTED_ISO"
                    fi
                else
                    if ! read -r -p "Enter the path to your Dead or Alive Xtreme 2 Xbox 360 .iso (drag and drop works): " entered_path; then
                        die "Aborted: no ISO path provided."
                    fi
                    entered_path="$(normalize_interactive_path "$entered_path")"
                    if [[ -z "$entered_path" ]]; then
                        printf 'Please enter a valid path to your .iso file (or press Ctrl+C to cancel).\n' >&2
                        continue
                    fi
                fi
                if ISO_RESOLVED="$(resolve_iso_file "$entered_path")"; then
                    NEED_EXTRACT=1
                    break
                fi
            done
        else
            printf '%s\n' \
                "Error: Could not find default.xex in game/ or 'extracted game files here/', and no ISO path was provided." \
                "Run: ./install.sh \"path/to/Dead or Alive Xtreme 2.iso\"" >&2
            exit 1
        fi
    fi
fi

BUILD_DIR="$PROJECT_ROOT/$BUILD_REL"

cd "$PROJECT_ROOT"

SDK_ARGS=(--jobs "$JOBS")
if [[ "$SKIP_SDK_BUILD" -eq 1 ]]; then
    SDK_ARGS+=(--skip-build)
fi

print_step 1 7 "Setting up ReXGlue SDK"
"$PROJECT_ROOT/scripts/setup-sdk.sh" "${SDK_ARGS[@]}"

if [[ "$NEED_EXTRACT" -eq 1 ]]; then
    print_step 2 7 "Extracting Xbox 360 ISO into game/"
    "$PROJECT_ROOT/scripts/extract-iso.py" -- "$ISO_RESOLVED" "$PROJECT_ROOT/game"
else
    print_step 2 7 "Skipping ISO extraction (found ${EXISTING_XEX#"$PROJECT_ROOT/"})"
fi

print_step 3 7 "Generating recompiled C++ code"
"$PROJECT_ROOT/scripts/generate-code.sh"

print_step 4 7 "Configuring game build ($PRESET -> $BUILD_REL)"
"$PROJECT_ROOT/scripts/configure-game.sh" "$PRESET" "$BUILD_REL"

print_step 5 7 "Building game runtime, launcher, and tests ($JOBS jobs)"
"$PROJECT_ROOT/scripts/build-game.sh" --jobs "$JOBS" --preset "$PRESET" --build-dir "$BUILD_REL"

if [[ "$SKIP_TESTS" -eq 0 ]]; then
    print_step 6 7 "Running host tests"
    ctest --test-dir "$BUILD_DIR" --output-on-failure
else
    print_step 6 7 "Skipping host tests (--skip-tests)"
fi

BUILD_REL_NORM="${BUILD_REL#./}"
BUILD_REL_NORM="${BUILD_REL_NORM%/}"
if [[ "$BUILD_REL_NORM" == "out/game" ]]; then
    LAUNCHER_BIN="$PROJECT_ROOT/CCs-DOAX2-Linux-Recomp-Launcher"
    LAUNCHER_HINT="./CCs-DOAX2-Linux-Recomp-Launcher"
else
    LAUNCHER_BIN="$BUILD_DIR/public/CCs-DOAX2-Linux-Recomp-Launcher"
    LAUNCHER_HINT="./$BUILD_REL_NORM/public/CCs-DOAX2-Linux-Recomp-Launcher"
fi
if [[ ! -x "$LAUNCHER_BIN" ]]; then
    die "Launcher binary was not found or is not executable at $LAUNCHER_BIN"
fi

if [[ "$NO_LAUNCH" -eq 1 ]]; then
    print_step 7 7 "Installation complete (skipping launcher due to --no-launch)"
    printf 'Run %s to start the launcher.\n' "$LAUNCHER_HINT"
    exit 0
fi

if [[ -z "${DISPLAY:-}" && -z "${WAYLAND_DISPLAY:-}" ]]; then
    print_step 7 7 "Installation complete (no graphical display detected)"
    printf 'Run %s from a desktop session to start the launcher.\n' "$LAUNCHER_HINT"
    exit 0
fi

print_step 7 7 "Launching CCs-DOAX2-Linux-Recomp-Launcher"
exec "$LAUNCHER_BIN"
