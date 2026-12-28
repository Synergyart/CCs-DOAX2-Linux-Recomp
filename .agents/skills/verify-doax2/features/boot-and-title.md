# Boot and title screen

Boot and title screen lets a player launch DOAX2 Recomp from scratch with an empty save directory, skip opening movies, reach the interactive title screen on Vulkan (Native), and exit cleanly.

## Sub-features

- `boot-empty-userdata` starts cleanly from an empty `--user_data_root` with no pre-existing save or shader cache dependency failure.
- `boot-vulkan-fifo` selects the requested Vulkan GPU, enables dedicated present queue when exposed, and creates a `VK_PRESENT_MODE_FIFO_KHR` (`presentation mode 2`) swapchain.
- `boot-fmv-skip` skips opening movies on controller `Start` input and reaches `DOAX2 screen: 0`.
- `boot-clean-exit` exits cleanly on `SIGTERM` with zero Vulkan or runtime errors.

## How to get to it (user POV)

- Press **PLAY** in `./CCs-DOAX2-Linux-Recomp-Launcher` after extracting the retail Xbox 360 disc.
- Run `./out/game/doax2` directly from a terminal in the repository root.

## Driving it with verify-doax2

Preconditions:

- `.agents/skills/verify-doax2/scripts/doctor.sh` reports `DOCTOR_STATUS: OK`.
- No other `doax2` instance is running on the target GPU.
- `RUN_ID="boot-$(date -u +%Y%m%dT%H%M%SZ)"`.

- **Launch from empty userdata.** Start the game with an empty disposable save folder and non-English comma locale (`es_AR.UTF-8`). Run `.agents/skills/verify-doax2/scripts/run-game.sh --run-id "$RUN_ID" --gpu 0 --scale 1 --width 1280 --height 720 --fullscreen false --fps 60 --seed-userdata empty --locale es_AR.UTF-8`. The command prints `RUN_ID=...` and exits `0` after `VulkanPresenter: Created` and `DOAX2 engine frame rate:` appear in `doax2.log`.
- **Confirm health.** Verify the running instance. Run `.agents/skills/verify-doax2/scripts/doctor.sh --run-id "$RUN_ID"`. Output shows `PID_ALIVE` and `DOCTOR_STATUS: OK`.
- **Skip opening movies to title screen.** Press `Start` twice to advance past boot logos into the title screen. Run `.agents/skills/verify-doax2/scripts/drive-game.sh --run-id "$RUN_ID" tap start 0.22 1.5`, `.agents/skills/verify-doax2/scripts/drive-game.sh --run-id "$RUN_ID" tap start 0.22 2.5`, and `.agents/skills/verify-doax2/scripts/drive-game.sh --run-id "$RUN_ID" wait-screen 0 25`. Output prints `REACHED_SCREEN: 0`.
- **Capture title screen proof.** Capture the rendered title frame and telemetry. Run `.agents/skills/verify-doax2/scripts/drive-game.sh --run-id "$RUN_ID" capture title_screen` and `.agents/skills/verify-doax2/scripts/drive-game.sh --run-id "$RUN_ID" telemetry`. `out/verify-evidence/$RUN_ID/title_screen.png` shows the DOAX2 title screen cleanly rendered, and `telemetry.txt` shows the selected Vulkan GPU, `presentation mode 2`, `DOAX2 screen: 0`, and zero errors.
- **Clean up and verify preserved proof.** Stop the tracked PID and remove scratch state. Run `.agents/skills/verify-doax2/scripts/cleanup.sh --run-id "$RUN_ID"`. Output shows `STOPPED_PID` (via `SIGTERM`) and lists `doax2.log`, `telemetry.txt`, and `title_screen.png` under `PRESERVED_EVIDENCE_DIR`.

## Gotchas

- Opening FMV frames run briefly above 60 FPS while skipping logos; judge steady-state frame pacing only after `DOAX2 screen: 0` settles.
- On a cold shader cache (empty userdata), the first few seconds compile Vulkan pipelines before reaching steady 60.0 FPS.
- Non-English locales such as `es_AR.UTF-8` use comma decimal separators; running with `--locale es_AR.UTF-8` ensures decimal CVars still parse cleanly.
