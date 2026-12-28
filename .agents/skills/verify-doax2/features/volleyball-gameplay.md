# Volleyball gameplay

Volleyball gameplay lets a player enter a Beach Volleyball match from the Island Map, participate in an active 60 FPS rally with controller input, and maintain locked 60.0 FPS frame pacing without VSync present bursts.

## Sub-features

- `vb-enter-match` transitions from the Island Map (`SCREEN 1`) into a Beach Volleyball match (`DOAX2 screen: 11`).
- `vb-active-rally` accepts live serve/spike/pass inputs (`A`) across multiple consecutive 5-second windows at a locked `60.0 FPS (300 frames / 5.00 s)`.
- `vb-visual-rendering` renders characters, beach sand, net, shadows, water reflections, and ball cleanly with zero Vulkan artifacts.

## How to get to it (user POV)

- Load a Vacation save from the Title Screen to reach the Island Map (`DOAX2 screen: 1`).
- Select the beach location, choose **Play Volleyball**, and confirm partner/opponent prompts to enter `DOAX2 screen: 11`.
- Press `A` (Space on keyboard) during play to serve, pass, and spike.

## Driving it with verify-doax2

Preconditions:

- `.agents/skills/verify-doax2/scripts/doctor.sh` reports `DOCTOR_STATUS: OK`.
- The repository's `userdata/` contains a valid Vacation save on the Island Map. If absent, report failure with unmet precondition `missing Vacation save in userdata/`.
- `RUN_ID="volleyball-$(date -u +%Y%m%dT%H%M%SZ)"`.

- **Launch isolated 60 FPS instance with seeded save.** Run `.agents/skills/verify-doax2/scripts/run-game.sh --run-id "$RUN_ID" --gpu 0 --scale 1 --width 1280 --height 720 --fullscreen false --fps 60 --hires-photos true --seed-userdata userdata --locale es_AR.UTF-8`. Output prints `RUN_ID=...` and `doax2.log` logs `Dedicated present queue enabled` and `presentation mode 2`.
- **Navigate from title into Beach Volleyball (`SCREEN 11`).** Advance through title, continue save, beach selection, and match intro prompts until `DOAX2 screen: 11` appears. Run `.agents/skills/verify-doax2/scripts/drive-game.sh --run-id "$RUN_ID" tap start 0.22 1.5`, `tap start 0.22 2.5`, `tap a 0.22 2.5`, `tap a 0.22 3.0`, `tap a 0.22 5.5`, `tap a 0.22 1.5`, `tap a 0.22 1.5`, `tap a 0.22 2.0`, then tap `a` (`0.14 0.7`) in a loop up to 35 seconds until `DOAX2 screen: 11` appears in `out/verify-evidence/$RUN_ID/doax2.log`.
- **Drive active volleyball rally.** Send 28 timed `A` taps (`0.12 0.75`) over ~24 seconds of live gameplay: `for i in $(seq 1 28); do .agents/skills/verify-doax2/scripts/drive-game.sh --run-id "$RUN_ID" tap a 0.12 0.75; done`. Every 5-second `DOAX2 engine frame rate:` window during `SCREEN 11` reports `60.0 FPS (300 frames / 5.00 s)`.
- **Capture rally frame and telemetry.** Run `.agents/skills/verify-doax2/scripts/drive-game.sh --run-id "$RUN_ID" capture vb_rally_final` and `.agents/skills/verify-doax2/scripts/drive-game.sh --run-id "$RUN_ID" telemetry`. `vb_rally_final.png` shows the active beach court, characters, net, and volleyball cleanly rendered; `telemetry.txt` confirms `DOAX2 screen: 11`, locked `60.0 FPS`, `presentation mode 2`, and zero errors.
- **Clean up.** Run `.agents/skills/verify-doax2/scripts/cleanup.sh --run-id "$RUN_ID"`. Tracked PID exits cleanly via `SIGTERM` and all proof files survive in `out/verify-evidence/$RUN_ID/`.

## Gotchas

- `VK_PRESENT_MODE_FIFO_RELAXED_KHR` on X11 NVIDIA can stall `vkQueuePresentKHR` across multiple VBlanks during volleyball; verify `telemetry.txt` explicitly shows `presentation mode 2` (`VK_PRESENT_MODE_FIFO_KHR`).
- Pre-match dialogue/character intro prompts vary slightly by day and partner state; always poll `doax2.log` for `DOAX2 screen: 11` before starting the 28-tap rally measurement window.
