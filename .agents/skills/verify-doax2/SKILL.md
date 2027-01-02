---
name: verify-doax2
description: "Verify CC's DOAX2 Linux Recomp (Linux x86_64 Vulkan game runtime out/game/doax2 and native GTK3/Cairo/SDL3 desktop launcher CCs-DOAX2-Linux-Recomp-Launcher) end to end: isolated launch, doctor health check, focus-independent pad/capture/X11 driving, screenshot and telemetry evidence collection, and PID-tracked cleanup. Reach for this skill after any SDK, renderer, 60 FPS hook, launcher, save editor, or build change."
---

# Verify DOAX2 Recomp

Use this skill to verify DOAX2 Recomp the way a real Linux player runs it. The repository ships two desktop surfaces plus a host test suite:

- **Primary surface:** `out/game/doax2` (native Linux Vulkan 1.3 + SDL3 game runtime).
- **Secondary surface:** `./CCs-DOAX2-Linux-Recomp-Launcher` (native GTK 3 + Cairo + SDL3 launcher, Mod Manager, and `ups.dat` Save Editor).
- **Host unit tests:** `ctest --test-dir out/game --output-on-failure` (13 CTests covering native60 phase, render planning, title playlist, occlusion query ring, core logic, `doax2_launcher_core`, and Mod Manager runtime/VFS/renderer tests).

Always run from the repository root. Read [features/README.md](features/README.md) before driving a feature, then follow the matching feature recipe under `features/`.

## Launch

Build the binaries first if `out/game/doax2` or `./CCs-DOAX2-Linux-Recomp-Launcher` is missing or stale:

```bash
./scripts/setup-sdk.sh --skip-build
./scripts/configure-game.sh
./scripts/build-game.sh
ctest --test-dir out/game --output-on-failure
```

Start an isolated game run with a unique `RUN_ID` and disposable `--user_data_root` under `/tmp/doax2-verify-state-<RUN_ID>/userdata` (never point `--user_data_root` directly at the repository's live `userdata/`):

```bash
RUN_ID="verify-$(date -u +%Y%m%dT%H%M%SZ)"
.agents/skills/verify-doax2/scripts/run-game.sh \
  --run-id "$RUN_ID" \
  --gpu 0 \
  --scale 1 \
  --width 1280 \
  --height 720 \
  --fullscreen false \
  --fps 60 \
  --hires-photos true \
  --seed-userdata empty \
  --locale es_AR.UTF-8
```

For save-dependent flows (Sports Shop, Beach Volleyball, Day 2 Island Map), pass `--seed-userdata userdata` so `run-game.sh` copies the local save into `/tmp/doax2-verify-state-<RUN_ID>/userdata` without touching the original `userdata/`.

Ready means usable, not merely that a PID exists: `run-game.sh` waits until `out/verify-evidence/<RUN_ID>/doax2.log` logs both `VulkanPresenter: Created` and the first `DOAX2 engine frame rate:` sample while the tracked PID remains alive.

Isolation rules:
- Run only one live 3D `doax2` instance per GPU/display at a time so VSync frame pacing (`60.0 FPS`) is not distorted by a competing swapchain.
- Pin the intended rendering GPU with `--gpu 0` (or explicit Vulkan index, name substring, or PCI bus ID) so multi-GPU hosts never offload prolonged workloads onto secondary GPUs.
- `run-game.sh` unsets `NVPRESENT_ENABLE_SMOOTH_MOTION` automatically so driver frame generation cannot break 30/60 FPS pacing.
- Do not drive two GUI launcher instances simultaneously because the GTK3 launcher reads `config/launcher.ini` and writes `save-backup/` in the repository root.

Teardown is always explicit via `cleanup.sh --run-id "$RUN_ID"` (see `Cleanup`).

## Doctor

Run the read-only health check before starting a run, or pass `--run-id "$RUN_ID"` to inspect an active instance:

```bash
.agents/skills/verify-doax2/scripts/doctor.sh --with-tests
.agents/skills/verify-doax2/scripts/doctor.sh --run-id "$RUN_ID"
```

`doctor.sh` checks:
- Built ELF binaries exist (`out/game/doax2`, `out/game/librexruntime.so`, `out/game/librexgpu-xenos.so`, `out/game/stfs_extract`, `CCs-DOAX2-Linux-Recomp-Launcher`) and have zero missing shared libraries (`ldd`).
- Extracted retail disc `default.xex` exists in `game/` or `extracted game files here/` and matches SHA-256 `c4a14853e1f7af951be34f380604113703638780b36d5e74e674fe7431992870`.
- Active desktop display session (`DISPLAY` or `WAYLAND_DISPLAY`) and required tools (`python3`, `ffmpeg`, `xdotool`, `import`, `ctest`) are present.
- Available Vulkan physical devices (`vulkaninfo --summary`).
- When `--with-tests` is passed: runs all 13 host CTests (`ctest --test-dir out/game --output-on-failure`).
- When `--run-id` is provided: every tracked PID in `/tmp/doax2-verify-state-<RUN_ID>/pids` is still alive, and recent Vulkan/swapchain/screen/FPS/error lines from `out/verify-evidence/<RUN_ID>/doax2.log`.

Stop and fix any `DOCTOR_STATUS: FAIL` before driving features.

## Drive

Drive `out/game/doax2` through its built-in focus-independent pad file (`--input_test_pad_file`), frontbuffer capture hook (`--gpu_capture_request_file`), and PID-targeted X11 window controls via `drive-game.sh`:

```bash
.agents/skills/verify-doax2/scripts/drive-game.sh --run-id "$RUN_ID" tap start 0.22 1.5
.agents/skills/verify-doax2/scripts/drive-game.sh --run-id "$RUN_ID" wait-screen 0 25
.agents/skills/verify-doax2/scripts/drive-game.sh --run-id "$RUN_ID" tap a 0.22 2.5
.agents/skills/verify-doax2/scripts/drive-game.sh --run-id "$RUN_ID" capture title_screen
.agents/skills/verify-doax2/scripts/drive-game.sh --run-id "$RUN_ID" resize 1600 900
.agents/skills/verify-doax2/scripts/drive-game.sh --run-id "$RUN_ID" minimize
.agents/skills/verify-doax2/scripts/drive-game.sh --run-id "$RUN_ID" restore
.agents/skills/verify-doax2/scripts/drive-game.sh --run-id "$RUN_ID" telemetry
```

Supported `tap` button names: `up`, `down`, `left`, `right`, `start`, `back`, `lb`, `rb`, `a`, `b`, `x`, `y`, or raw hex mask `0x1000`. All pad writes use atomic temp-file replacement so the 30 ms poller never reads a partial line.

Drive `./CCs-DOAX2-Linux-Recomp-Launcher` and its core unit suite via `run-launcher.sh`:

```bash
.agents/skills/verify-doax2/scripts/run-launcher.sh --run-id "${RUN_ID}-ctest" --mode ctest --locale es_AR.UTF-8
.agents/skills/verify-doax2/scripts/run-launcher.sh --run-id "${RUN_ID}-gui" --mode gui --locale es_AR.UTF-8 --capture launcher_main
```

## Evidence

Every run writes proof artifacts to a dedicated, gitignored directory that survives cleanup:

```text
out/verify-evidence/<RUN_ID>/
```

Required proof standards:
- Exercise the real user path (live Vulkan rendering, real pad input, real GTK3 window), not stubbed mocks.
- Capture both the action and the resulting state: pair `doax2.log` + `telemetry.txt` (Vulkan device, `Dedicated present queue enabled`, swapchain `presentation mode 2`, `DOAX2 screen:` transitions, 5-second `DOAX2 engine frame rate:` windows, and zero `VK_ERROR`/`DeviceLost`/`SIGSEGV`) with frontbuffer `.png` captures visually inspected by the agent.
- For launcher GUI runs, capture `launcher_main.png`, `launcher.stderr` (expect `STDERR_BYTES=0`), and `launcher_state_diff.txt` proving live `userdata/` and `config/launcher.ini` hashes did not change.
- For multi-GPU hosts, record `nvidia-smi` GPU utilization/VRAM alongside telemetry to verify GPU0 executes the workload and secondary GPUs stay idle.
- Always confirm `./scripts/check-personal-data.sh` passes before finishing a repo verification run.

## Cleanup

Tear down every started instance and disposable state directory using its exact `RUN_ID`:

```bash
.agents/skills/verify-doax2/scripts/cleanup.sh --run-id "$RUN_ID"
```

Cleanup rules:
- `cleanup.sh` stops only the exact PIDs recorded in `/tmp/doax2-verify-state-<RUN_ID>/pids` (`SIGTERM`, 8 s wait, `SIGKILL` fallback on tracked PIDs only). Never run `pkill` or `killall` by process name.
- `cleanup.sh` deletes `/tmp/doax2-verify-state-<RUN_ID>/` (disposable userdata copy, pad file, capture request file, PID list).
- `cleanup.sh` NEVER deletes `out/verify-evidence/<RUN_ID>/`. After cleanup, confirm the expected logs, `telemetry.txt`, and `.png` files still exist inside `out/verify-evidence/<RUN_ID>/`.
- Run `cleanup.sh` after failed runs as well so no process or scratch directory is left behind.

## Helpers

All helper scripts live in `.agents/skills/verify-doax2/scripts/` and are executable:

- `.agents/skills/verify-doax2/scripts/doctor.sh [--run-id <id>] [--with-tests]` checks binaries, `ldd`, game `default.xex` SHA-256, display session, Vulkan devices, tools, optional 13/13 CTest run, and optional live run health.
- `.agents/skills/verify-doax2/scripts/run-game.sh [--run-id <id>] [--gpu <sel>] [--scale <1-4>] [--width <w>] [--height <h>] [--fullscreen <true|false>] [--fps <30|60>] [--hires-photos <true|false>] [--seed-userdata <empty|path>] [--prepare-minigame <preset>] [--locale <loc>] [--timeout <sec>]` launches an isolated `out/game/doax2` instance and waits for Vulkan + engine readiness. When `--prepare-minigame <preset>` is passed, it requires `--seed-userdata <path>` with a valid `ups.dat` and prepares only the disposable `/tmp/doax2-verify-state-<id>/userdata` copy.
- `.agents/skills/verify-doax2/scripts/prepare-save-minigame.py <ups_dat_path> <preset> [--allow-in-place]` prepares a scratch `ups.dat` save atomically for `tug_of_war`, `butt_battle`, `pool_hopping`, `water_slide`, `beach_flags`, `volleyball`, `jet_ski`, `casino`, or `unlock_tickets`, refusing live `userdata/` paths unless `--allow-in-place` is given.
- `.agents/skills/verify-doax2/scripts/drive-game.sh --run-id <id> <tap|stick|capture|wait-screen|resize|minimize|restore|telemetry> [args...]` drives pad input, screen waits, PNG frontbuffer capture, X11 window resizing/minimize/restore, and log telemetry extraction.
- `.agents/skills/verify-doax2/scripts/run-launcher.sh [--run-id <id>] [--mode <gui|ctest>] [--locale <loc>] [--capture <label>] [--hold-sec <sec>]` runs `ctest -R doax2_launcher_core` or launches the GTK3 launcher, captures its live window PNG, verifies `stderr=0`, and checks pre/post `userdata/` and `config/launcher.ini` hashes.
- `.agents/skills/verify-doax2/scripts/cleanup.sh --run-id <id>` stops only tracked PIDs for `<id>`, deletes `/tmp/doax2-verify-state-<id>/`, and preserves `out/verify-evidence/<id>/`.
