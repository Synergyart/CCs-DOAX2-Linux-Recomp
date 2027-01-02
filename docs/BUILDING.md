# Building DOAX2 Recomp (Linux)

This guide covers building the ReXGlue SDK, recompiled game executable, native
GTK3 launcher, and host test suite on x86_64 Linux. See [LINUX.md](LINUX.md)
for multi-GPU selection, display/VSync tuning, audio, and troubleshooting.

## Requirements

- 64-bit x86_64 Linux with AVX2 support (AVX-512 is not required)
- Vulkan 1.3+ GPU and driver:
  - NVIDIA: `nvidia-utils` (+ Open Kernel Module on RTX 50-series)
  - AMD: `vulkan-radeon` (Mesa RADV)
  - Intel: `vulkan-intel` (Mesa ANV)
- Compiler, build, and runtime packages (CachyOS / Arch Linux):

```bash
sudo pacman -S --needed base-devel git cmake ninja clang lld pkgconf python \
  vulkan-icd-loader vulkan-headers vulkan-tools wayland-protocols \
  gtk3 sdl3 pipewire pipewire-pulse pipewire-alsa libevdev
```

- Optional packages: `vulkan-validation-layers` for Vulkan debugging
- Your own Dead or Alive Xtreme 2 Xbox 360 retail disc image (`.iso`) or
  extracted disc files (see supported `default.xex` SHA-256 in [README.md](../README.md))

## Automatic install

After installing the prerequisite packages above, run the full setup, ISO
extraction, code generation, build, test suite, and launcher in one command:

```bash
git clone --recurse-submodules https://github.com/Synergyart/CCs-DOAX2-Linux-Recomp.git
cd CCs-DOAX2-Linux-Recomp
./install.sh "path/to/Dead or Alive Xtreme 2.iso"
```

If your game files are already extracted in `game/` (or `extracted game files
here/`), run `./install.sh` without an argument. Useful flags include `-j <N>`,
`--skip-sdk-build`, `--skip-tests`, and `--no-launch` (see `./install.sh --help`).
Or follow the manual step-by-step instructions below.

## 1. Clone and set up the SDK

```bash
git clone --recurse-submodules https://github.com/Synergyart/CCs-DOAX2-Linux-Recomp.git
cd CCs-DOAX2-Linux-Recomp
./scripts/setup-sdk.sh
```

`setup-sdk.sh` initializes `sdk/rexglue-sdk` and its nested submodules, applies
`patches/rexglue-sdk/0001-doax2-linux-runtime.patch` idempotently, and builds
and installs the SDK into `sdk/rexglue-sdk/out/install/linux-amd64` using
Clang, Ninja, and LLD.

Use `./scripts/setup-sdk.sh --skip-build` to apply or verify the patch without
rebuilding, or `./scripts/build-sdk.sh -j $(nproc)` to rebuild the SDK directly.

## 2. Extract your game files

Place your extracted disc files in `game/` so `game/default.xex` exists (or in
`extracted game files here/`). Both folders are ignored by git.

If you have a full Xbox 360 `.iso` (XISO, XGD2, or XGD3), extract the game
partition directly without modifying the image:

```bash
./scripts/extract-iso.py "game/Dead or Alive Xtreme 2.iso" game
```

Confirm the printed `default.xex` SHA-256 matches
`c4a14853e1f7af951be34f380604113703638780b36d5e74e674fe7431992870`. Standard
`7z` only sees the DVD-Video partition on Xbox 360 disc images and cannot
extract `default.xex`.

## 3. Generate recompiled code

```bash
./scripts/generate-code.sh
```

This runs the installed `rexglue` code generator on `game/default.xex` with
`doax2_manifest.toml` and writes C++ files under `generated/default/`.
Generated code is derived from the game and is never committed.

## 4. Configure, build, and test

```bash
./scripts/configure-game.sh
./scripts/build-game.sh
ctest --test-dir out/game --output-on-failure
```

Outputs:
- `out/game/doax2` (with staged `librexruntime.so`, `librexgpu-xenos.so`, and `doax2.map`)
- `CCs-DOAX2-Linux-Recomp-Launcher` at the repository root (and `out/game/public/CCs-DOAX2-Linux-Recomp-Launcher`)
- `out/game/stfs_extract`
- Host test binaries under `out/game/` (13 CTest targets covering native60 phase, render planning, title playlist, occlusion query ring, core logic, `doax2_launcher_core`, and Mod Manager runtime/VFS/renderer tests)

You can also run `./scripts/configure-game.sh` and `./scripts/build-game.sh`
before extracting `default.xex` to build the launcher, `stfs_extract`, and host
tests.

## Changing the SDK

Edit files inside `sdk/rexglue-sdk`, rebuild with `./scripts/build-sdk.sh`, and
regenerate the unified patch before committing:

```bash
cd sdk/rexglue-sdk
git add -A
git diff --cached --binary HEAD > ../../patches/rexglue-sdk/0001-doax2-linux-runtime.patch
git reset
```

Verify that the regenerated patch applies cleanly on top of a clean upstream
`sdk/rexglue-sdk` checkout before committing.

## Before you push

```bash
./scripts/check-personal-data.sh
```

The check fails if local user names, home paths, git author/email strings,
legacy identities, saves, logs, captures, backups, or game files appear in
tracked or unignored workspace files.
