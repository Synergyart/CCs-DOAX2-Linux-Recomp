# Window lifecycle

Window lifecycle lets a player resize the game window freely across resolutions, minimize and restore the window during active 60 FPS gameplay, and close the game cleanly without swapchain hangs, crashes, or use-after-free errors.

## Sub-features

- `window-live-resize` recreates the Vulkan swapchain across multiple window sizes while actively rendering at 60 FPS with `presentation mode 2`.
- `window-minimize-restore` survives minimizing and restoring the X11 window without stalling or losing the Vulkan device.
- `window-clean-teardown` shuts down cleanly on `SIGTERM` with exit status `0`, zero Vulkan errors, and zero zombie processes.

## How to get to it (user POV)

- Drag the game window borders or use desktop tiling/maximize shortcuts while playing in windowed mode.
- Minimize the game window to the taskbar and restore it back into focus.
- Close the game window or send `SIGTERM`.

## Driving it with verify-doax2

Preconditions:

- `.agents/skills/verify-doax2/scripts/doctor.sh` reports `DOCTOR_STATUS: OK`.
- Active X11 display (`DISPLAY` set) with `xdotool` available.
- `RUN_ID="lifecycle-$(date -u +%Y%m%dT%H%M%SZ)"`.

- **Launch windowed 60 FPS instance.** Start an isolated windowed run. Run `.agents/skills/verify-doax2/scripts/run-game.sh --run-id "$RUN_ID" --gpu 0 --scale 1 --width 1280 --height 720 --fullscreen false --fps 60 --seed-userdata userdata --locale es_AR.UTF-8`. Instance reaches ready state and logs `Dedicated present queue enabled`.
- **Advance into active 3D scene.** Skip boot logos and load past the title screen so the GPU submits steady 60 FPS frames. Run `.agents/skills/verify-doax2/scripts/drive-game.sh --run-id "$RUN_ID" tap start 0.22 1.5`, `tap start 0.22 2.0`, `tap a 0.22 2.0`, `tap a 0.22 2.5`, `tap a 0.22 4.0`. Game enters active menu/island rendering (`DOAX2 screen: 1`).
- **Resize across 6 distinct window sizes.** Hammer swapchain and guest-output pool recreation under live load. Run `for sz in "1920 1080" "960 540" "2560 1440" "800 450" "1600 900" "1280 720"; do .agents/skills/verify-doax2/scripts/drive-game.sh --run-id "$RUN_ID" resize $sz; sleep 0.65; done`. Each step prints `RESIZED:` and `doax2.log` logs clean `Created <WxH> swapchain ... presentation mode 2` transitions with zero errors.
- **Minimize and restore.** Minimize for 1.8 s, restore, and resize once more. Run `.agents/skills/verify-doax2/scripts/drive-game.sh --run-id "$RUN_ID" minimize`, `sleep 1.8`, `.agents/skills/verify-doax2/scripts/drive-game.sh --run-id "$RUN_ID" restore`, `sleep 2.5`, `.agents/skills/verify-doax2/scripts/drive-game.sh --run-id "$RUN_ID" resize 1600 900`, `sleep 2.0`, `.agents/skills/verify-doax2/scripts/drive-game.sh --run-id "$RUN_ID" resize 1280 720`, `sleep 2.0`. Process remains alive (`doctor.sh --run-id "$RUN_ID"` prints `PID_ALIVE`).
- **Capture post-stress frame and telemetry.** Run `.agents/skills/verify-doax2/scripts/drive-game.sh --run-id "$RUN_ID" capture resize_stress_final` and `.agents/skills/verify-doax2/scripts/drive-game.sh --run-id "$RUN_ID" telemetry`. `resize_stress_final.png` shows an uncorrupted active game frame and `telemetry.txt` shows multiple recreated `presentation mode 2` swapchains with zero `VK_ERROR`, `DeviceLost`, or `SIGSEGV`.
- **Clean up.** Run `.agents/skills/verify-doax2/scripts/cleanup.sh --run-id "$RUN_ID"`. Tracked PID exits cleanly via `SIGTERM` and evidence survives under `out/verify-evidence/$RUN_ID/`.

## Gotchas

- `xdotool` window geometry commands require X11 (`DISPLAY` set); on pure Wayland sessions without XWayland, test window resize through the Wayland compositor or launch with `SDL_VIDEODRIVER=x11`.
- Brief FPS dips during rapid consecutive resizes (0.65 s apart) are expected while Vulkan recreates swapchains; steady `60.0 FPS` resumes once resizing settles.
- Always run `minimize` before `restore` so `drive-game.sh` caches the exact X11 window ID in `/tmp/doax2-verify-state-<RUN_ID>/wid` before the window becomes unmapped.
