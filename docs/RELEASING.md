# Releasing (Linux)

Development happens on `main`. Release tags are cut from verified Linux builds
with zero personal data or game files included.

## 1. Prepare the release

Update `VERSION`, `CHANGELOG.md`, and `release/README.txt` as needed, then run
the full verification suite:

```bash
./scripts/setup-sdk.sh
./scripts/generate-code.sh
./scripts/configure-game.sh
./scripts/build-game.sh
ctest --test-dir out/game --output-on-failure
```

Confirm all rebuilt ELF binaries have zero missing shared libraries (`ldd`),
zero AVX-512 instructions (`objdump`), and that `doax2` runs cleanly on Vulkan
(Native) with strict FIFO VSync.

## 2. Run the personal-data check

```bash
./scripts/check-personal-data.sh
```

The script fails if any tracked or unignored file contains local usernames,
home paths, git author/email strings, legacy identities, or forbidden game,
save, log, capture, photo, or backup artifacts. Never bypass this check.

## 3. Package and verify

A Linux distribution package contains only:
- `CCs-DOAX2-Linux-Recomp-Launcher`
- `out/game/doax2`, `out/game/librexruntime.so`, `out/game/librexgpu-xenos.so`, `out/game/stfs_extract`
- `release/README.txt`, `LICENSE`, `THIRD-PARTY-NOTICES.md`
- An empty `extracted game files here/` directory

To comply with the LGPL components linked into `librexruntime.so` (FFmpeg and
libmspack), publish a matching source archive containing this repository,
`patches/rexglue-sdk/0001-doax2-linux-runtime.patch`, and the `sdk/rexglue-sdk`
submodule tree (excluding `game/`, `generated/`, `out/`, `userdata/`, `photos/`,
`save-backup/`, `Backups/`, and `config/launcher.ini`), along with a
`SHA256SUMS.txt` file.

Never package or link game files (`default.xex`, `.iso`, `.afs`, `.sfd`,
`.xwb`, `.xgs`, `.stfs`), generated recompiled sources (`generated/`), saves,
or personal logs.
