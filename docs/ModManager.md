# DOAX2 Mod Manager Guide

CC's DOAX2 Linux Recomp includes a non-destructive Mod Manager built into `CCs-DOAX2-Linux-Recomp-Launcher` and `out/game/doax2`. Every mod stays inside its own folder, core files in `game/` are never edited on disk, and disabling mods (or turning on **SAFE MODE**) returns the game to exact vanilla behavior with zero runtime overhead.

## Quick Start for Players

1. Put each mod inside its own subfolder in `mods/` next to the launcher (for example `mods/my-texture-pack/mod.toml`).
2. Start `./CCs-DOAX2-Linux-Recomp-Launcher` and open **MOD MANAGER** from the left menu stack.
3. Toggle mods **ON** or **OFF** using the right-hand switch on each row.
4. Set load order with the up/down arrows (`#1` at the top wins whenever two enabled mods target the same file or texture).
5. Click **OPTIONS...** in the right inspector panel for any mod that exposes customizable settings (such as camera angle or CPU difficulty).
6. Return to the main screen and press **PLAY DOAX2** (or **LAUNCH DOAX2**).
7. Press **`F8`** in-game at any time to open the **Mod Controls** overlay (live mod options, Photo Studio Free-Cam controls, hot-reload, and texture/shader inspector).

### Launcher Mod Controls

- **Profiles**: Switch between built-in profiles (`Default`, `Vanilla`, `HD Pack`, `Photo Mode`) at the top of the **MOD MANAGER** page. Each profile stores its own load order and enabled mod list in `config/mods.toml`.
- **SAFE MODE**: One-click master switch at the top of the **MOD MANAGER** page. Forces `--doax2_mods_enabled=false` at launch without erasing your enabled checkboxes or load order, making crash troubleshooting fast.
- **Category Filters & Search**: Filter mods by `ALL`, `ON`, `TEX`, `AFS`, `LOGIC`, or `FX`, or search by name, ID, or author.
- **OPEN MODS FOLDER / CHOOSE FOLDER...**: Open `mods/` directly in your file manager or point the launcher at another folder (for example `~/mods/doax2` or a secondary drive). Folders without a DOAX2 `mod.toml` are silently ignored so shared directories stay clean.
- **ARCHIVE BROWSER**: Browse all 3,944 human-readable DOAX2 archive paths (indexed automatically into `userdata/cache/afs_catalog.tsv` on first game launch) and extract any vanilla entry read-only with one click (**EXTRACT TO SELECTED MOD** or **EXTRACT TO FOLDER...**).
- **CREATOR TOOLS**: Generate starter mod templates (**Standard Mod**, **Photo Studio Free-Cam**, or **Post-FX Preset**), toggle **Dump Seen Textures** (`PNG (Auto DDS)` or `Raw DDS`), toggle **Apply Post-FX to Hi-Res Photos**, adjust the **HD Texture VRAM Budget**, and manage the opt-in native plugin gate.

## Mod Folder Layout

Each mod lives in `<mods_dir>/<mod-folder>/` (default `<install_root>/mods/<mod-folder>/`):

| Path | Purpose |
| --- | --- |
| `mod.toml` | Required mod manifest (`game = "doax2"` or `title_id = "544307D2"`). |
| `preview.png` or `preview.jpg` | Optional inspector thumbnail (max 2 MiB, max 2048x2048). |
| `afs/<archive>/<entry_or_fid>` | Per-entry Virtual AFS overrides (models, costumes, stages, animations, UI banks, sound banks, catalogs). |
| `files/<game_rel_path>` | Loose `game:\` file overrides (MP3 songs, `.sfd` movies, loose sound/dictionary files). Monolithic `files/*.afs` files are rejected. |
| `textures/<xxh3_hex>.{dds,png}` | GPU HD texture replacements keyed by 16-hex-digit XXH3 content hash. |
| `shaders/postfx/*.{glsl,toml}` | ReShade-style Vulkan compute Post-FX shaders and parameter presets. |
| `shaders/guest/*.spv` | Per-draw guest SPIR-V shader overrides (isolated from vanilla shader caches). |
| `patches/*.toml` | Declarative boot patches, tick patches, camera presets, camera bookmarks, material constant presets, and optional UI slab overrides. |
| `scripts/*.lua` | Sandboxed Lua 5.4 gameplay, camera, and Photo Studio scripts. |
| `plugins/*.so` | Opt-in native Linux plugins (disabled by default; requires explicit SHA-256 trust approval). |

## `mod.toml` Manifest Reference

```toml
[mod]
schema_version = 1
id = "example-mod"
name = "Example DOAX2 Mod"
version = "1.0.0"
author = "ModAuthor"
description = "Short description shown in the launcher inspector."
game = "doax2"
title_id = "544307D2"
min_recomp_version = "1.1.0"
tags = ["textures", "afs", "patches", "postfx", "lua"]
default_priority = 100
requires = []
conflicts = []

[capabilities]
afs_overlay = true
file_overlay = false
texture_override = true
postfx_shader = true
guest_shader = false
declarative_patch = true
lua_script = false
native_plugin = false

[afs.alias]
"werone:2" = "werone:160"

[options.mode]
type = "choice"
label = "Mode"
default = "balanced"
choices = ["balanced", "vivid"]

[options.enabled_feature]
type = "bool"
label = "Enable Feature"
default = true

[options.strength]
type = "int"
label = "Strength"
default = 50
min = 0
max = 100
step = 5

[options.scale]
type = "float"
label = "Scale"
default = 1.0
min = 0.25
max = 2.0
step = 0.05
```

- `id` must match `[a-z0-9][a-z0-9._-]{0,63}` with no `..` sequence.
- `[options.<key>]` supports `bool`, `choice`, `int`, `float`, and `string`. User selections persist in `config/mods.toml` and pass to the game in `config/active_mods.toml`.

## Creating Each Mod Type

### 1. Virtual AFS Overrides & Zero-Copy Aliases (`afs/` and `[afs.alias]`)

DOAX2 stores models, costumes, stages, animations, UI sprites, and sound banks inside 11 CRI AFS archives (`spr`, `avt`, `stg`, `boat`, `chr`, `itm`, `cmn`, `mot`, `snd`, `werone`, `wertwo`). The runtime mounts a read-only `ModOverlayDevice` and synthesizes a contiguous 2048-byte-aligned virtual AFS view in memory without touching `game/*.afs`.

- Place overridden entries under `afs/<archive_stem>/<entry>` using either a numeric ID (`afs/werone/2`), basename (`afs/werone/vay_ch_g_m_a.tpr`), or relative catalog path.
- Use **ARCHIVE BROWSER** inside the launcher to search all 3,944 paths and extract any vanilla entry straight into your mod folder as a starting point.
- Use `[afs.alias]` in `mod.toml` (`"werone:2" = "werone:160"`) to swap costumes, stages, or voices in memory with zero copied bytes on disk. Aliases must stay within the same archive.
- **Paired files**: Characters, costumes, and items pair `.tpr` (even `fid`) with `.cat` (odd `fid`), and `snd.afs` pairs `.xwb` with `.xsb`. If two mods split a pair, the launcher shows a `SPLIT_PAIR` warning.
- **Guest memory slabs**: Fixed guest slabs (such as 8 MB per swimsuit `.tpr` or 106 KB for `spLoad.xpr`) trigger a `SLAB_OVERFLOW` warning badge in the launcher while still loading. For UI sprite banks (`spr.afs`), `[slab_override]` in `patches/*.toml` can enlarge slots within the 96 MiB UI safety cap. For HD textures, prefer GPU texture replacement (`textures/`) instead of enlarging `.tpr`/`.xpr` files.
- **Monolithic `files/*.afs` files are rejected** so multiple mods can safely override different entries inside the same archive.

### 2. Loose File Overrides (`files/`)

Drop replacement files mirroring paths inside `game/`, for example:

- Custom soundtrack MP3s: `files/dat/sound/songs/BahaMen1.mp3`
- Custom movies: `files/movie/Opening_720p.sfd`
- Loose sound or dictionary data: `files/dat/sound/...`, `files/dic/...`

### 3. HD Texture Packs & Texture Dumper (`textures/`)

GPU-level texture replacement swaps Xenos textures by their 64-bit XXH3 content hash (`<16-hex-digits>.dds` or `<16-hex-digits>.png`), bypassing Xbox 360 texture tiling and guest RAM limits so 2x/4x HD packs work cleanly on both 3D models and 2D UI.

1. Open **MOD MANAGER -> CREATOR TOOLS** and turn **Dump Seen Textures** ON (choose `PNG (Auto DDS)` for easy editing with automatic `.dds` fallback for BC5/SNORM/float textures, or `Raw DDS`).
2. Launch the game and visit the scenes whose textures you want to edit. GPU-written render targets are skipped automatically.
3. Click **OPEN DUMP FOLDER** (default `textures-dump/`), edit or upscale the dumped files (up to 8192x8192), and save them in `mods/<your-mod>/textures/` keeping the 16-hex-digit hash prefix in the filename (for example `0123456789abcdef_diffuse.png` or `0123456789abcdef.dds`).
4. Decoding runs asynchronously on a background worker thread so strict FIFO 60 FPS pacing is preserved. Adjust the dedicated VRAM cap via **HD Texture VRAM Budget** (default 1024 MB).

### 4. ReShade-Style Post-FX Compute Shaders (`shaders/postfx/`)

Create a starter shader via **CREATOR TOOLS -> Post-FX Preset**, or place `.glsl` compute shaders and a matching `.toml` pass config in `shaders/postfx/`:

```toml
schema_version = 1

[[pass]]
id = "vibrance"
shader = "vibrance.glsl"
enabled = true
params = [0.18, 0.06, 0.0, 0.0, 0.0, 0.0, 0.0, 0.0, 0.0, 0.0, 0.0, 0.0, 0.0, 0.0, 0.0, 0.0]
```

```glsl
#version 450
layout(local_size_x = 16, local_size_y = 8, local_size_z = 1) in;
layout(push_constant) uniform ModPostFxConstants {
  uvec2 u_size;
  vec2 u_size_inv;
  float u_time;
  uint u_frame;
  vec4 u_params[4];
};
layout(set = 0, binding = 0) uniform sampler2D u_source;
layout(set = 1, binding = 0, rgba16f) writeonly uniform image2D u_dest;
void main() {
  uvec2 pixel = gl_GlobalInvocationID.xy;
  if (any(greaterThanEqual(pixel, u_size))) return;
  vec2 uv = (vec2(pixel) + vec2(0.5)) * u_size_inv;
  vec4 col = textureLod(u_source, uv, 0.0);
  float luma = dot(col.rgb, vec3(0.2126, 0.7152, 0.0722));
  vec3 sat = mix(vec3(luma), col.rgb, 1.0 + u_params[0].x);
  vec3 out_rgb = clamp((sat - 0.5) * (1.0 + u_params[0].y) + 0.5, 0.0, 1.0);
  imageStore(u_dest, ivec2(pixel), vec4(out_rgb, col.a));
}
```

- Every shader is compiled at runtime with `glslang` and validated by `SpirvToolsContext` before pipeline creation.
- **Apply Post-FX to Hi-Res Photos** defaults to ON so photos saved in `photos/` match your on-screen grading; toggle it OFF in **CREATOR TOOLS** for clean raw renders.
- Edit `params` and toggle passes live inside **`F8` -> Renderer Inspector**, or click **Reload** for live shader hot-reload.

### 5. Declarative TOML Patches & Material Presets (`patches/*.toml`)

Place `.toml` files in `patches/` for zero-code data patches, camera presets, camera bookmarks, material constant overrides, or UI slab adjustments:

```toml
schema_version = 1

[[boot_patch]]
address = 0x823EC1B8
type = "f32"
value = 0.25

[[tick_patch]]
address = 0x834262A4
type = "f32"
value = 1.0
only_screen = 7

[camera_preset]
enabled = true
bypass_collision = true
fov_deg = 55.0
near_clip = 0.05
far_clip = 4000.0

[[camera_bookmark]]
name = "relax_portrait"
screen_id = 7
eye = [0.0, 1.45, 2.2]
target = [0.0, 1.25, 0.0]
fov_deg = 38.0
roll_deg = 0.0
near_clip = 0.05
far_clip = 2000.0

[[material_preset]]
shader_hash = "0x123456789abcdef0"
stage = "ps"
reg_index = 12
write_mask = 0xF
op = "mul"
value = [1.05, 1.0, 0.95, 1.0]
```

- `[[boot_patch]]` applies once at startup and permits XEX `.rdata` float constants (`0x82000000..0x82410000`) via temporary page protection alongside writable `.data`/`.bss`.
- `[[tick_patch]]` applies each engine frame on writable guest RAM only.
- `[[material_preset]]` modifies vertex (`stage = "vs"`) or pixel (`stage = "ps"`) float4 shader constants using `op = "set" | "mul" | "add"`. Find live `shader_hash` values inside **`F8` -> Renderer Inspector**.

### 6. Sandboxed Lua 5.4 Scripting (`scripts/*.lua`)

Each Lua mod runs in an isolated Lua 5.4.7 VM (16 MiB RAM cap, 50,000 instructions/callback budget, `os`/`io`/`package`/`debug`/`coroutine`/`dofile`/`loadfile`/`load` stripped, `lua_pcall` fault isolation so an error only disables that script).

Use **CREATOR TOOLS -> Photo Studio Free-Cam** to generate a complete working 6-DOF Free-Cam + spline dolly + pause/slow-mo + hi-res photo script template.

**Lifecycle callbacks (all optional)**:

- `on_init()`: Runs once after script load (and again after `F8` hot-reload).
- `on_frame(dt)`: Runs once per engine tick (`dt` in seconds).
- `on_camera(cam)`: Runs immediately before camera matrix build; receives `{ active, cam_obj, cam_index, cam_mode, screen_id, eye, target, fov, roll, near_clip, far_clip }`.
- `on_unload()`: Runs once (under the 50,000-instruction budget) right before closing the script state on `F8` reload, mod disable, or shutdown so scripts that modify writable guest `.data` tables can restore exact vanilla bytes cleanly.

**`doax2` Lua API**:

- `doax2.camera`: `get_active()` (`get_state`), `set_override(tbl)`, `clear_override()`, `set_collision_bypass(bool)`, `set_input_suppress(bool)`, `list_bookmarks()`, `apply_bookmark(name)`, `save_bookmark(name, tbl)`, `world_to_screen(x, y, z)` (returns `visible, nx, ny, depth` in normalized `[0, 1]` guest viewport coordinates projected through DOAX2's exact View-Projection matrix). When overriding `eye`/`target`, the runtime keeps the camera's internal Euler yaw synchronized so camera-relative player controls stay natural, and restores original lens fields (`fov`/`roll`/`near_clip`/`far_clip`) automatically when `clear_override()` is called.
- `doax2.hud`: Double-buffered, zero-input-capture 2D and 3D-projected overlay drawn onto `ImGui::GetBackgroundDrawList()` clipped to the active guest viewport rectangle (matching `present_letterbox` and guest display aspect ratio), capped at 512 commands per frame with finite/range clamping and per-script fault rollback. The runtime attaches `ModHudDialog` only while commands are active and detaches it automatically when empty, giving zero overhead in idle, menu, vanilla, or non-HUD gameplay:
  - `clear()`: Clears the calling script's staged HUD commands for the current frame.
  - `draw_xbox_button(nx, ny, button, opts?)`: Draws a crisp anti-aliased vector Xbox 360 badge (`"A"` green, `"B"` red, `"X"` blue, `"Y"` yellow, plus `"LB"`, `"RB"`, `"LT"`, `"RT"`). Optional `opts`: `radius` (`6..64`), `scale` (`0.25..3.0`), `alpha` (`0..1`), `pulse` (`0..1`), `chevron` (bool), `label` (up to 32 bytes, e.g. `"TAP"` or `"HOLD"`).
  - `draw_text(nx, ny, text, opts?)`: Draws text (up to 128 bytes). Optional `opts`: `size` (`8..48`), `color` (`0xRRGGBB` or `{r, g, b[, a]}`), `alpha`, `align` (`"left"`, `"center"`, `"right"`), `shadow` (bool), `bg_alpha` (`0..1`).
  - `draw_circle(nx, ny, radius, opts?)`: Draws an outline or filled circle (`radius` `1..200`). Optional `opts`: `color`, `alpha`, `filled` (bool), `thickness` (`0.5..16`).
  - `draw_chevron(nx, ny, opts?)`: Draws a directional chevron. Optional `opts`: `size` (`4..40`), `color`, `alpha`, `direction` (`"down"` or `"up"`).
  - `draw_rect(nx, ny, nw, nh, opts?)`: Draws a rounded filled and/or bordered rectangle with normalized dimensions `nw`, `nh` in `(0, 1.5]`. Optional `opts`: `color` (`0xRRGGBB` or `{r, g, b[, a]}`, default `0x000000`), `alpha` (`0..1`, default `0.65`), `border_color` (default `0xFFFFFF`), `border_alpha` (`0..1`, default `0.0`), `border_thickness` (`0..8`, default `1.0`), `rounding` (`0..32`, default `6.0`), `align` (`"top_left"`, `"center"`, `"left"`, `"right"`).
  - `draw_girl_icon(nx, ny, girl_id, opts?)`: Draws a girl's oval head portrait decoded lazily at runtime from local retail `game/spr.afs` (`girl_id` `0..8`: Tina, Kasumi, Helena, Lei Fang, Ayane, Hitomi, Lisa, Christie, Kokoro), falling back to a colored oval initial badge if unavailable. Optional `opts`: `size` (`10..128` 720p virtual px height, default `28`), `expression` (`"neutral"`/`0`, `"happy"`/`1`, `"unhappy"`/`2`, default `0`), `alpha` (`0..1`, default `1.0`), `align` (`"left"`, `"center"`, `"right"`, default `"center"`), `ring_color` (`0xRRGGBB` or `{r, g, b}`), `ring_alpha` (`0..1`, default `0.95` when `ring_color` is set, else `0.0`), `ring_thickness` (`0..6`, default `1.5`).
- `doax2.game`: `get_screen_id()` (`screen_id`), `get_frame_count()` (`frame_count`), `get_speed_modifier()`, `set_speed_modifier(scale)` (clamped `0.0..4.0` for pause/slow-mo), `get_money(girl_index)`.
- `doax2.memory` (alias `doax2.mem`): Big-endian `read_u8/read_u16/read_u32/read_f32(addr)` and allowlisted `write_u8/write_u16/write_u32/write_f32(addr, val)`.
- `doax2.input`: `is_key_down(scancode)`, `was_key_pressed(scancode)`, `get_pad_buttons()`, `get_pad_sticks()`, `gamepad()`.
- `doax2.photo`: `capture_hires(tag)` (saves full-resolution PNG to `photos/`).
- `doax2.options`: `get_string(key, def)`, `get_int(key, def)`, `get_float(key, def)`, `get_bool(key, def)` reading `[options.*]` values configured in the launcher.
- `doax2.ui`: `checkbox(key, label, val)`, `slider_float(key, label, min, max, val)`, `slider_int(key, label, min, max, val)`, `combo(key, label, items, index_1based)`, `button(key, label)`, `text(key, str)` rendered live under **`F8` -> Script Controls**.
- `doax2.log(msg)`: Rate-limited log output to `out/game/logs/doax2_*.log`.

## Bundled Example Mods

Study or enable any of the four official example mods shipped under `mods/`:

- **Volleyball Camera Views** ([mods/volleyball-camera-views/README.md](../mods/volleyball-camera-views/README.md)): Live-match Beach Volleyball `Back View`, `In-Game View`, and `Top View` (`Behind Court` / `Broadcast Side`), `F6` quick-cycle, smooth ball tracking, automatic side-switch tracking, and full camera-relative movement and shot controls.
- **CPU Difficulty** ([mods/cpu-difficulty/README.md](../mods/cpu-difficulty/README.md)): `Chill`, `Normal` (exact vanilla restore), and `Hard` difficulty across Beach Volleyball, Marine Race, Pool Hopping, Tug of War, Butt Battle, and Beach Flags with per-minigame toggles and human/partner isolation.
- **Slot Machine Odds** ([mods/slot-machine-odds/README.md](../mods/slot-machine-odds/README.md)): Adjustable odds presets (`Boosted`, `Lucky`, `Jackpot Fever`, `Vanilla`), jackpot focus modes (`Top Jackpots (3-Girl & 777)`, `Top Jackpot Only (Tier 1)`, `Second Jackpot Only (Tier 2)`, `All Positive Wins`), and optional penalty suppression (`suppress_penalties`) across all 9 Casino slot machines with live `F8` status and automatic vanilla restore via `on_unload()`.
- **Pool Hopping Button Prompts** ([mods/pool-hopping-prompts/README.md](../mods/pool-hopping-prompts/README.md)): Floating 3D-projected Xbox 360 button badges (`A` green, `B` red, `X` blue, `Y` yellow) with `TAP` / `HOLD` action pills and water-gap promotion directly above upcoming Pool Hopping pads, strictly gated to active play with live `F8` options (`enabled`, `lookahead_pads`, `show_action_hint`, `badge_scale`, `height_offset`, `pulse_next`).

## CLI CVars (Direct Launch / Automation)

All mod flags use the `--doax2_mods_*` namespace (normally managed automatically by the launcher):

- `--doax2_mods_enabled=false|true` (default `false`; `false` bypasses the entire mod stack)
- `--doax2_mods_manifest=<path/to/config/active_mods.toml>`
- `--doax2_mods_dir=<path/to/mods>`
- `--doax2_mods_dump_textures=false|true`
- `--doax2_mods_dump_dir=<path>`
- `--doax2_mods_dump_format=png|dds` (default `png` with automatic `.dds` fallback for BC5/SNORM/float)
- `--doax2_mods_postfx_in_photos=true|false` (default `true`)
- `--doax2_mods_vram_budget_mb=<256..8192>` (default `1024`)
- `--doax2_mods_allow_native_plugins=false|true` (default `false`)

## Security Safeguards

- **Non-destructive core**: `game/` files are mounted read-only; Virtual AFS overlays and texture overrides stay strictly in memory.
- **Guest memory write guard**: Guest writes unconditionally block the host function-pointer table (`0x83E90000..0x84B90000`), guest `.text` (`0x82410000..0x82A80000`), MMIO (`0x7F000000..0x80000000`), low unmapped pages, and uint32 wraparound. Runtime writes additionally verify committed `kReadWrite` heap protection.
- **Path & symlink containment**: Both launcher and runtime re-validate mod IDs, relative paths, and component-wise `weakly_canonical` containment inside each mod folder, blocking path traversal (`..`) and escaping symlinks.
- **Offline launcher**: The Mod Manager performs zero network requests; all mods are strictly local folders.
- **Lua sandbox**: Per-mod 16 MiB memory cap, 50,000-instruction callback budget, no filesystem/process/FFI libraries, and isolated error handling.
- **Opt-in native `.so` gate**: Disabled by default in both launcher and runtime; requires explicit warning approval, dual launcher + runtime SHA-256 hash pinning, `O_NOFOLLOW`, and non-world-writable permissions. Any modification to a `.so` file revokes trust immediately.

## Troubleshooting

- **Game crashes or behaves unexpectedly after adding mods**: Toggle **SAFE MODE** ON in the **MOD MANAGER** menu and press **PLAY DOAX2** (or **LAUNCH DOAX2**) to confirm vanilla stability, then re-enable mods one at a time.
- **Yellow `CONFLICT (N)` or `SPLIT_PAIR` badge**: Click the mod to see exact conflicting files in the right inspector panel and adjust load order with the up/down arrows (`#1` wins). Keep `.tpr`/`.cat` and `.xwb`/`.xsb` pairs together in the same mod.
- **Yellow `SLAB WARN` badge**: An AFS entry is larger than DOAX2's fixed retail guest buffer. The override still loads, but very large replacements can destabilize the game; prefer `textures/` for HD visuals.
- **Red `REJECTED` / `BLOCKED` badge (`MONOLITHIC_AFS`)**: The mod contains a full `files/*.afs` replacement, which is blocked so mods stay composable. Extract only the changed entries into `afs/<archive>/`.
- **Archive Browser says index not generated**: Launch DOAX2 once so `OnPostLoadXexImage()` writes `userdata/cache/afs_catalog.tsv`, then click **RESCAN INDEX**.
- **Mod changes made while DOAX2 is running**: Asset/AFS/launcher toggle changes apply on next launch; Lua script options, TOML patches, Post-FX shaders, and texture overrides can be hot-reloaded live via **`F8`**.
