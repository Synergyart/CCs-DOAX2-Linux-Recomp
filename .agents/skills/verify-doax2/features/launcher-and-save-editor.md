# Launcher and save editor

Launcher and save editor lets a player configure frame rate, graphics, photo, and input settings, visually inspect the native GTK3 main window, and safely inspect or edit `ups.dat` saves without corrupting live files.

## Sub-features

- `launcher-core-ctest` passes `doax2_launcher_core` CTests under `LANG=es_AR.UTF-8` covering INI round-trip, legacy `renderer=1` migration, unknown key preservation, Vulkan GPU enumeration, strict FIFO launch command generation, non-reaping process probing, userdata backup traversal, `ups.dat` load/repair/atomic-save behavior, and Vacation & Minigames operations (minigame ticket bitmasks preserving swimsuit completion bits, active character ID validation, vacation day 1-14 and time-of-day updates, and all 8 `PrepareMinigame` presets with symmetric partner/opponent placement).
- `launcher-main-gui` displays the GTK3 Xbox 360 era glass window with the active-girl background (defaulting to Hitomi when no vacation save is active, or switching across all 9 embedded per-girl backgrounds for active saves), top-left weathered driftwood `[CC's] DOAX2 LINUX RECOMP` plaque and oval character portrait medallions, top-right status header showing `v1.1.3`, 7 left-side menu capsules (`PLAY DOAX2`, `GRAPHICS SETTINGS`, `SETTINGS`, `PHOTO SETTINGS`, `INPUT CONTROLS`, `SAVE EDITOR`, `MOD MANAGER`), right preview/telemetry card with Morning/Evening/Night beach preview, `30 FPS` / `60 FPS` toggle, and emerald `LAUNCH DOAX2` CTA, plus the bottom Xbox 360 controller legend bar, with zero stderr warnings.
- `save-editor-tabs` provides 4 top-level tabs inside `SAVE EDITOR`: `GIRLS` (money and 48-slot inventory editing with hidden-slot repair), `COLLECTIONS` (swimsuit, accessory, and item collection bitfields), `VACATION` (per-girl minigame tickets plus Unlock All Tickets, Vacation Day 1-14 and Time of Day, and 8-preset Force Minigame Available, with Day/Time and presets disabled until an active vacation exists and all changes staged until `SAVE`), and `GENERAL` (total play time and read-only profile metadata).
- `launcher-non-destructive-open` opens and closes cleanly without mutating live `userdata/` or `config/launcher.ini`.

## How to get to it (user POV)

- Run `./CCs-DOAX2-Linux-Recomp-Launcher` from the repository root (or desktop shortcut).
- Run `ctest --test-dir out/game -R doax2_launcher_core --output-on-failure` to verify the GUI-free launcher core and Save Editor engine.

## Driving it with verify-doax2

Preconditions:

- `.agents/skills/verify-doax2/scripts/doctor.sh` reports `DOCTOR_STATUS: OK`.
- No other instance of `CCs-DOAX2-Linux-Recomp-Launcher` is running.
- `RUN_ID="launcher-$(date -u +%Y%m%dT%H%M%SZ)"`.

- **Run launcher core CTest suite under comma-decimal locale.** Execute `.agents/skills/verify-doax2/scripts/run-launcher.sh --run-id "${RUN_ID}-ctest" --mode ctest --locale es_AR.UTF-8`. Exit code is `0` and `out/verify-evidence/${RUN_ID}-ctest/launcher_ctest.txt` reports `100% tests passed` with `EXIT_RC=0`.
- **Launch live GTK3 window and capture screenshot.** Execute `.agents/skills/verify-doax2/scripts/run-launcher.sh --run-id "${RUN_ID}-gui" --mode gui --locale es_AR.UTF-8 --capture launcher_main --hold-sec 1.2`. Output prints `LAUNCHER_PID=...`, `WINDOW_ID=...`, `CAPTURED=.../launcher_main.png`, and `STDERR_BYTES=0`.
- **Visually inspect captured window and state diff.** Inspect `out/verify-evidence/${RUN_ID}-gui/launcher_main.png` and verify `out/verify-evidence/${RUN_ID}-gui/launcher_state_diff.txt` is empty. The image shows the crisp active-girl background (or Hitomi fallback), top-left weathered driftwood `[CC's] DOAX2 LINUX RECOMP` plaque and oval portrait medallions, top-right status header with `v1.1.3`, 7 unclipped left-side capsules (`PLAY DOAX2`, `GRAPHICS SETTINGS`, `SETTINGS`, `PHOTO SETTINGS`, `INPUT CONTROLS`, `SAVE EDITOR`, `MOD MANAGER`), right smoky translucent preview/telemetry card with Morning/Evening/Night beach preview, `30 FPS`/`60 FPS` toggle, and emerald `LAUNCH DOAX2` button, and bottom Xbox 360 controller legend bar.
- **Clean up tracked launcher process.** Execute `.agents/skills/verify-doax2/scripts/cleanup.sh --run-id "${RUN_ID}-gui"` and `.agents/skills/verify-doax2/scripts/cleanup.sh --run-id "${RUN_ID}-ctest"`. Tracked PID stops cleanly and all evidence files survive under `out/verify-evidence/`.

## Gotchas

- Opening the GUI launcher automatically refreshes `save-backup/` from `userdata/` if `userdata/` exists; `run-launcher.sh` verifies that `userdata/` itself and `config/launcher.ini` remain byte-identical.
- Never run two GUI launcher instances concurrently because both share `config/launcher.ini` and `save-backup/` at the repository root.
- If `STDERR_BYTES` is non-zero, read `out/verify-evidence/${RUN_ID}-gui/launcher.stderr` for GTK, Pango, Cairo, or SDL3 warnings before accepting the run.
