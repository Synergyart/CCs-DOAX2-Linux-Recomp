# Volleyball Camera Views

Official example camera mod for CC's DOAX2 Linux Recomp. It adds selectable live-match camera angles for Beach Volleyball while leaving menus, replays, and point celebrations completely untouched.

## Camera Views

- **Back View (default)**: TV-tennis style camera behind your character and partner, looking across the net toward the opposing team. Tracks court side switches automatically.
- **In-Game View**: Original untouched DOAX2 side-on volleyball camera.
- **Top View**: Elevated overview showing all 4 players, the full court, and the ball. Includes two styles:
  - **Behind Court (default)**: High overhead angle positioned behind your side of the court so palm trees stay out of the frame.
  - **Broadcast Side**: High angled sideline view from the open side of the beach.

## Controls and Options

Configure defaults before launch or adjust them live during a match:

- **Launcher**: Open the **MODS** page, enable `Volleyball Camera Views`, and click **OPTIONS...** to set `Camera View`, `Top View Style`, and `Camera Smoothing`.
- **In-Game Overlay (`F8`)**: Press `F8` to open Mod Controls and switch to the **Script Controls** tab to change view, top style, or smoothing live.
- **Quick Cycle (`F6`)**: Press `F6` during a match to cycle through `Back View -> In-Game View -> Top View`.

## Camera-Relative Volleyball Controls

The mod runtime automatically updates the game's internal camera yaw whenever the camera position or target is overridden, so movement and directional shots always follow your active screen angle (including after court side switches):

- **Serve (`A`)**:
  - **Neutral + `A`**: Underhand serve.
  - **Toward Net + `A`**: Jump serve toss, then press **`A`** again mid-air to strike (`Up/Forward + A` in Back View or Behind Court Top View; `Right + A` on the left court / `Left + A` on the right court in In-Game View).
  - **Away from Net + `A`**: Standing overhand serve (`Down + A` in Back View; `Left + A` / `Right + A` in In-Game View).
- **Rally Attacks**:
  - **Quick Attack setup**: Hold **Toward Net + `B`** on the first touch (`Up/Forward + B` in Back View).
  - **Standard Spike / Feint**: After the second-touch set, your attacker jumps automatically. While airborne, press **`A`** (spike) or **`B`** (feint) while holding the stick toward your target spot on the opponent's court.
  - **Block**: Press **`A`** near the net when the opposing team spikes.

## How It Works (Modder Reference)

Files in `mods/volleyball-camera-views/`:

- `mod.toml`: Declares `lua_script = true` and exposes three persistent options (`view`, `top_style`, `smoothing`) rendered automatically by the launcher's **OPTIONS...** dialog.
- `scripts/volleyball_camera.lua`: Implements `on_init()`, `on_frame(dt)`, and `on_camera(cam)`:
  - **Live-match gate (`check_volleyball_live`)**: Activates only when `cam.screen_id == 11`, `cam.cam_mode == 4`, Beach Volleyball is active (`0x834204BC != 0`, `0x833B7454 == 0`, `0x839528D8 != 0`), match phase is Serve (`2`) or Rally (`3`) at `0x839528DC`, and all pause flags are zero. Outside live play (menus, cutscenes, point celebrations, replays, pauses), the script calls `doax2.camera.clear_override()` and yields cleanly to the game camera.
  - **Court coordinate system**: Court length runs along `Z` (net at `Z = 0`), court width runs along `X`, and height runs along `+Y`. `compute_human_side_sign()` reads the human slot's team, side-flip bit (`0x839528C0`), and live player `Z` coordinate (`0x833B8520 + p * 152 + 20`) to determine `s = -1` (`-Z` side) or `s = +1` (`+Z` side).
  - **Ball tracking and smoothing**: Reads the live volleyball position from `0x8394E878`, computes frame-rate-independent exponential smoothing (`1 - exp(-smoothing * dt)`), and applies `{ eye, target, fov, roll }` via `doax2.camera.set_override(...)`. Clip planes (`near_clip` / `far_clip`) are intentionally omitted so the game preserves its skybox and depth precision.
