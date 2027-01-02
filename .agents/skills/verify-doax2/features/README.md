# DOAX2 Recomp verification map

This directory is the maintained source for verifying the user-facing behavior of DOAX2 Recomp on Linux. Read this index before driving the app, then follow the matching feature file.

## Baseline preconditions

- Build the Linux binaries (`./scripts/configure-game.sh && ./scripts/build-game.sh`) and confirm `ctest --test-dir out/game --output-on-failure` passes.
- Confirm `.agents/skills/verify-doax2/scripts/doctor.sh` exits with `DOCTOR_STATUS: OK`.
- Run from the repository root on an active X11 or Wayland desktop session (`DISPLAY` or `WAYLAND_DISPLAY` set).
- Choose a unique `RUN_ID` per run so `/tmp/doax2-verify-state-<RUN_ID>/` and `out/verify-evidence/<RUN_ID>/` never collide.
- Pin the primary Vulkan GPU (`--gpu 0` by default) and run only one live 3D game instance at a time.
- Never point `--user_data_root` directly at the repository's live `userdata/`; use `--seed-userdata empty` or `--seed-userdata userdata` (which copies into `/tmp/doax2-verify-state-<RUN_ID>/userdata`).

## Driving conventions

- Start every recipe from a clean isolated launch via `run-game.sh` or `run-launcher.sh`.
- Drive game inputs exclusively through `drive-game.sh` (`tap`, `stick`, `wait-screen`, `capture`, `resize`, `minimize`, `restore`, `telemetry`).
- Wait for concrete log transitions (`wait-screen`) or ready markers rather than blind sleeps whenever a transition marker exists.
- Always invoke `cleanup.sh --run-id "$RUN_ID"` at the end of a run (including on failure) and confirm `out/verify-evidence/<RUN_ID>/` remains intact.

## Proof and skip reporting

- Capture both the user action and the resulting state, not just a single final frame.
- Game proof includes `doax2.log`, `telemetry.txt` (Vulkan device, dedicated present queue, `presentation mode 2`, screen transitions, 5-second FPS samples, zero errors), and visually inspected `.png` captures.
- Launcher proof includes `launcher_ctest.txt` (exit `0`, `100% tests passed` for `doax2_launcher_core`), `launcher_main.png` visually inspected, `launcher.stderr` (`0` bytes), and `launcher_state_diff.txt` (empty diff).
- If a seeded save precondition (such as Day 2 vacation save for Sports Shop or Beach Volleyball) is absent, report the journey as failed with the missing precondition rather than weakening the test.
- Do not mark an untested entry point as verified through another path.

## Feature entry contract

Each feature file starts with an H1 title and one paragraph describing the user-visible behavior. It then uses exactly four H2 sections in this order:

1. `Sub-features` lists short IDs with one line for each behavior.
2. `How to get to it (user POV)` lists every user entry point.
3. `Driving it with verify-doax2` starts with `Preconditions:` and uses labeled bullets pairing each user action with an exact command and observable result.
4. `Gotchas` lists traps that can waste or invalidate a verification run.

Keep internal implementation details out of the map. Name only user paths, stable commands, required state, and observable proof.

## Features

- [Boot and title screen](./boot-and-title.md) covers cold startup from empty userdata, FMV skip, title screen rendering, and Vulkan/FIFO initialization.
- [Shops and scrolling](./shops-and-scrolling.md) covers Day 2 Sports Shop entry, high-resolution 4K 4x rendering with photo capture enabled, and smooth menu scrolling.
- [Volleyball gameplay](./volleyball-gameplay.md) covers entering Beach Volleyball (`SCREEN 11`), active rally inputs, and locked 60 FPS pacing under strict FIFO VSync.
- [Launcher and save editor](./launcher-and-save-editor.md) covers the GTK3 Xbox 360 era glass launcher main screen (dynamic per-girl background, driftwood plaque, vacation portrait medallions, 7-pill menu stack, preview/telemetry card, and controller legend bar), `doax2_launcher_core` CTest suite, and save round-trip safety.
- [Window lifecycle](./window-lifecycle.md) covers live X11 window resizing across resolutions, minimize/restore recovery, and clean SIGTERM shutdown.
