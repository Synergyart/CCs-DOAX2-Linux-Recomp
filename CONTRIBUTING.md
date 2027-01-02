# Contributing to CC's DOAX2 Linux Recomp

Thank you for your interest in contributing to **CC's DOAX2 Linux Recomp**.

## 1. Project Scope (Linux-Only)

This repository is a **native Linux x86_64** port and continuation of *Dead or Alive Xtreme 2* static recompilation:

- **Primary GPU target**: NVIDIA Vulkan on Linux (X11 and Wayland).
- **Secondary GPU targets**: AMD RADV and Intel ANV Vulkan on Linux.
- **Out of scope**: Windows, Direct3D 12, Wine/Proton wrappers, macOS, and Android. Pull requests reintroducing Windows/D3D12/Android code paths or PowerShell scripts will not be accepted.

## 2. High-Value Areas for Contributions

- AMD RADV and Intel ANV Vulkan validation, driver quirks, and 1-queue / Wayland `MAILBOX` testing.
- Vulkan Native renderer performance, frame pacing, and shader correctness.
- PipeWire / PulseAudio / SDL3 audio edge cases and controller mapping across Linux gamepads.
- GTK3/Cairo launcher UX, HiDPI scaling, Wayland polish, and save-editor improvements.
- Automated host CTest coverage and documentation updates.

## 3. Reporting Bugs

Please include the following in every bug report:

1. Linux distribution and kernel version (`uname -a`).
2. GPU model and Vulkan driver version (`vulkaninfo --summary` or `nvidia-smi`).
3. Display server and compositor (X11/Wayland, desktop environment, monitor resolution and refresh rate).
4. Selected renderer (`Vulkan (Native)` vs `Vulkan (Emulated)`), internal resolution scale, MSAA setting, and FPS mode (`30` vs `60`).
5. Clear reproduction steps and the relevant `out/game/logs/doax2_*.log` file (never attach saves containing personal filenames or copyrighted game files).

## 4. Strict Legal & Copyright Rules

- **Never** commit, attach, or link to Xbox 360 ISOs, `default.xex`, extracted `game/` assets, audio/video files, or `generated/` recompiled C++ sources.
- **Never** commit personal `userdata/`, `config/launcher.ini`, `config/mods.toml`, `config/active_mods.toml`, `textures-dump/`, `photos/`, `Backups/`, user mods inside `mods/` (outside the four bundled official examples `mods/volleyball-camera-views/`, `mods/cpu-difficulty/`, `mods/slot-machine-odds/`, and `mods/pool-hopping-prompts/`), or `out/` build outputs.
- Respect the BSD 3-Clause license ([LICENSE](LICENSE)) and third-party attributions ([THIRD-PARTY-NOTICES.md](THIRD-PARTY-NOTICES.md)).

## 5. AI-Assisted Contribution Disclosure

External contributors using AI agents, coding assistants, or LLMs must:

- Disclose the AI tool and model used in their commit messages and pull request descriptions for transparency.
- Personally review, compile, and test every line of submitted code before opening a pull request. Unreviewed or untested AI-generated pull requests will be closed.

## 6. Code & Architecture Standards

Before making structural changes, read [ARCHITECTURE.md](ARCHITECTURE.md), [GLOSSARY.md](GLOSSARY.md), and [docs/adr/](docs/adr/):

- **Toolchain**: C++23 compiled with Clang + Ninja (must build cleanly with zero new warnings).
- **Locale safety**: Linux desktops with comma-decimal locales (such as `es_AR.UTF-8` or `de_DE.UTF-8`) must work identically to `C`; keep `LC_NUMERIC=C` enforced and test under a comma-decimal locale.
- **Launcher seam**: Keep `doax2_launcher_core` (`src/launcher/{host,config,save_core,mod_core}.cpp`, `src/doax2_afs_catalog.cpp`, `src/doax2_girl_icons.cpp`) free of GTK3, GDK, GLib, Cairo, Pango, and SDL3 dependencies so it remains directly testable in `ctest`.
- **Guest hooks**: Preserve strong `REX_HOOK_RAW` symbol parity when refactoring `src/` (`nm --defined-only out/game/doax2 | awk '$2 == "T" && $3 ~ /^sub_82/ {print $3}' | sort`).
- **SDK changes**: Keep all ReXGlue SDK modifications inside the unified patch `patches/rexglue-sdk/0001-doax2-linux-runtime.patch` and verify it applies cleanly on top of upstream commit `c94f5ebd`.
- **Verification maps**: Update `.agents/skills/verify-doax2/features/` whenever user-facing menus, launch flags, or gameplay entry points change.

## 7. Pull Request Verification Checklist

Run the full Linux build, test, and hygiene pipeline before submitting a PR:

```bash
./scripts/setup-sdk.sh
./scripts/generate-code.sh
./scripts/configure-game.sh
./scripts/build-game.sh
LANG=es_AR.UTF-8 LC_ALL=es_AR.UTF-8 ctest --test-dir out/game --output-on-failure
./scripts/check-personal-data.sh
.agents/skills/verify-doax2/scripts/doctor.sh --with-tests
```

All 13 CTest targets must pass, `./scripts/check-personal-data.sh` must report 0 issues, and `.agents/skills/verify-doax2/scripts/doctor.sh --with-tests` must report `DOCTOR_STATUS: OK`. For runtime, renderer, 60 FPS, or launcher changes, also run the relevant live gameplay/GUI verification flow documented in [.agents/skills/verify-doax2/SKILL.md](.agents/skills/verify-doax2/SKILL.md) using isolated scratch user data.
