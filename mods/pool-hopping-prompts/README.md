# Pool Hopping Button Prompts

Draws floating Xbox 360 controller button badges directly above upcoming Pool Hopping pads in 3D space so you can read the next color and jump length at a glance.

## Button & Action Mapping

- **Green `A`**: Green pad (color ID 0)
- **Red `B`**: Red pad (color ID 1)
- **Blue `X`**: Blue pad (color ID 2)
- **Yellow `Y`**: Yellow pad (color ID 3)
- **`TAP` (1 pad ahead)**: Tap the matching button for a single hop.
- **`HOLD` (2 pads ahead)**: Hold the matching button briefly for a double hop. When the pad directly ahead is a water gap, the 2nd pad ahead is automatically promoted to the primary pulsing `HOLD` prompt.

## Options (Launcher `OPTIONS...` and In-Game `F8`)

- **Show Floating Prompts** (`enabled`, default `true`): Toggle badges on or off live.
- **Lookahead Pads** (`lookahead_pads`, `1..4`, default `3`): Number of pads ahead to preview.
- **Show TAP / HOLD Hints** (`show_action_hint`, default `true`): Show action pills above the next 1-2 pads.
- **Badge Scale** (`badge_scale`, `0.6..1.8`, default `1.0`): Overall badge size multiplier.
- **Float Height (m)** (`height_offset`, `0.05..1.0`, default `0.22`): Height above each pad surface.
- **Pulse Next Target** (`pulse_next`, default `true`): Subtle pulse ring around the primary next pad.

## How It Works (Modder Reference)

- Strictly gated to live Pool Hopping gameplay (`0x834204BC != 0`, `0x833B7454 == 2`, `0x833B74B1 == 0`, `0x83952DE0 == 3`, `0x83957598 == 0`, `0x839575EC == 0`). Outside active play, the script emits zero HUD calls so the HUD overlay detaches with zero overhead.
- Reads each human-lane pad (`0x83952E40 + idx * 160`) including live bobbing offsets (`+64..+72`), projects `(x + dx, y + dy + height_offset, z + dz)` through DOAX2's exact View-Projection matrix via `doax2.camera.world_to_screen(x, y, z)`, and renders anti-aliased vector Xbox 360 badges back-to-front via `doax2.hud.draw_xbox_button(...)`.
