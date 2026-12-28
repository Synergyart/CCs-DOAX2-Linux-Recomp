# Shops and scrolling

Shops and scrolling lets a player enter the Sports Shop from the Day 2 Island Map, browse swimsuit previews at 4K fullscreen 4x resolution scale with high-resolution photo capture enabled, and scroll smoothly at a locked 60.0 FPS.

## Sub-features

- `shop-entry-4k` opens the Sports Shop (`DOAX2 screen: 3`) at 4x (`5120x2880`) fullscreen with `hires_photos=true` without stutter or readback stalls.
- `shop-scroll-down` scrolls down through 14 consecutive shop entries at locked 60.0 FPS.
- `shop-scroll-up` scrolls back up through 10 consecutive shop entries at locked 60.0 FPS.
- `shop-visual-fidelity` renders sharp swimsuit preview icons, prices, and background geometry with zero visual corruption.

## How to get to it (user POV)

- Load a Vacation save from the Title Screen (`Start` -> `A` through main menu -> continue Vacation) to reach the Island Map (`DOAX2 screen: 1`).
- Move right on the D-pad across Island Map locations to the Sports Shop, then press `A` to enter (`DOAX2 screen: 3`) and use D-pad Down / Up to browse items.

## Driving it with verify-doax2

Preconditions:

- `.agents/skills/verify-doax2/scripts/doctor.sh` reports `DOCTOR_STATUS: OK`.
- The repository's `userdata/` contains a valid Vacation save (Day 2 Island Map reachable via continue). If absent, report failure with unmet precondition `missing Vacation save in userdata/`.
- `RUN_ID="shop4k-$(date -u +%Y%m%dT%H%M%SZ)"`.

- **Launch 4K 4x fullscreen with seeded scratch save.** Start an isolated 4K 4x instance copying `userdata/` into scratch state. Run `.agents/skills/verify-doax2/scripts/run-game.sh --run-id "$RUN_ID" --gpu 0 --scale 4 --width 3840 --height 2160 --fullscreen true --fps 60 --hires-photos true --seed-userdata userdata --locale es_AR.UTF-8`. Output prints `RUN_ID=...` and `doax2.log` logs `src_scaled=5120x2880` and `presentation mode 2`.
- **Navigate to Island Map (`SCREEN 1`).** Skip opening logos and load the seeded Vacation save. Run `.agents/skills/verify-doax2/scripts/drive-game.sh --run-id "$RUN_ID" tap start 0.22 1.5`, `tap start 0.22 2.5`, `tap a 0.22 2.5`, `tap a 0.22 3.0`, `tap a 0.22 5.5`, `tap a 0.22 1.5`, then `wait-screen 1 25`. Output prints `REACHED_SCREEN: 1`.
- **Enter Sports Shop (`SCREEN 3`).** Move right 7 times on the Island Map and confirm. Run `for i in 1 2 3 4 5 6 7; do .agents/skills/verify-doax2/scripts/drive-game.sh --run-id "$RUN_ID" tap right 0.16 0.5; done`, then `.agents/skills/verify-doax2/scripts/drive-game.sh --run-id "$RUN_ID" tap a 0.22 7.0` and `wait-screen 3 20`. Output prints `REACHED_SCREEN: 3`.
- **Scroll down and up through shop items.** Wait 5 seconds settled, scroll down 14 items, scroll up 10 items, and wait 5 seconds settled. Run `sleep 5`, `for i in $(seq 1 14); do .agents/skills/verify-doax2/scripts/drive-game.sh --run-id "$RUN_ID" tap down 0.14 0.55; done`, `for i in $(seq 1 10); do .agents/skills/verify-doax2/scripts/drive-game.sh --run-id "$RUN_ID" tap up 0.14 0.55; done`, `sleep 5`. Every 5-second `DOAX2 engine frame rate:` window in `doax2.log` stays locked at `60.0 FPS (300 frames / 5.00 s)`.
- **Capture shop frame and telemetry.** Run `.agents/skills/verify-doax2/scripts/drive-game.sh --run-id "$RUN_ID" capture shop_4k_final` and `.agents/skills/verify-doax2/scripts/drive-game.sh --run-id "$RUN_ID" telemetry`. `shop_4k_final.png` shows the Sports Shop swimsuit list and large right-hand preview crisply rendered; `telemetry.txt` confirms `Dedicated present queue enabled`, `presentation mode 2`, `60.0 FPS` across all shop windows, and zero errors.
- **Clean up.** Run `.agents/skills/verify-doax2/scripts/cleanup.sh --run-id "$RUN_ID"`. Tracked PID exits cleanly via `SIGTERM` and `out/verify-evidence/$RUN_ID/` retains all artifacts.

## Gotchas

- Never pass `--user_data_root=userdata` directly; always use `--seed-userdata userdata` so scratch mutations never modify the user's real save.
- `hires_photos=true` exercises the high-resolution resolve capture staging buffer on shop entry and preview updates; keep it enabled to catch readback or staging regressions.
- Fullscreen 4x (`5120x2880`) uses ~7.8 GB VRAM on GPU0; check `nvidia-smi` during the run to verify GPU0 executes the workload and secondary GPUs stay idle.
