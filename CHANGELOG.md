# Changelog

## 1.1.3

### Xbox 360 Era Launcher Redesign

- **Frutiger Aero Glass UI Redesign (`src/launcher/draw.{h,cpp}`, `src/launcher/pages.{h,cpp}`, `src/launcher/main.cpp`, `src/launcher/save_editor_ui.{h,cpp}`, `src/launcher/mod_manager_ui.{h,cpp}`, `src/launcher/mod_tools_ui.{h,cpp}`)**:
  - Redesigned `CCs-DOAX2-Linux-Recomp-Launcher` in a distinct Xbox 360 era / DOAX2 Frutiger Aero glass style with a weathered driftwood `[CC's] DOAX2 LINUX RECOMP` plaque, frosty silver and expanding sky-blue glass capsules, emerald `PLAY DOAX2` / `LAUNCH DOAX2` call-to-action buttons, smoky translucent slate cards, ink-centered Xbox 360 glyphs, and Cairo vector chevrons across the main screen, sub-pages, Save Editor, and Mod Manager.
  - Replaced the desktop window icon with a square glossy Aqua glass orb icon (`resources/launcher/icon.png`).
- **Live Vacation Save Integration & Dynamic Per-Girl Backgrounds (`src/doax2_girl_icons.{h,cpp}`, `src/launcher/main.cpp`, `src/launcher/pages.cpp`, `scripts/embed-launcher-assets.py`)**:
  - Linked `src/doax2_girl_icons.cpp` into `doax2_launcher_core` so the launcher reads the active `ups.dat` vacation save read-only and renders real decoded `spr.afs` character oval portrait medallions for the active girl and partner (clicking opens Save Editor).
  - Embedded all 9 dynamic per-girl backgrounds (`resources/launcher/backgrounds/*.jpg`) with lazy single-surface decoding matching the active vacation character (Hitomi fallback when no vacation is active) plus optional on-disk overrides under `resources/launcher/backgrounds/`.
  - Added automatic Morning, Evening, and Night DOAX2 beach preview switching (`resources/launcher/preview_morning.jpg`, `preview_evening.jpg`, `preview_night.jpg`) inside the right-hand preview and telemetry card alongside `30 FPS` / `60 FPS` controls.
- **Full Gamepad, Keyboard & Mouse Navigation (`src/launcher/input_controller.{h,cpp}`, `src/launcher/main.cpp`, `src/launcher/pages.cpp`)**:
  - Added full keyboard, mouse, and SDL3 gamepad (`SDL_INIT_GAMEPAD`) menu navigation with demand-driven 60 Hz animations (`0%` idle CPU) and a contextual bottom Xbox 360 controller legend bar across launcher screens.
  - Set `SDL_HINT_NO_SIGNAL_HANDLERS` before SDL3 gamepad initialization so `SIGTERM` shuts the launcher down cleanly.

### Lua Mod HUD Extensions

- **Girl Portrait & Rectangle Overlay APIs (`src/doax2_girl_icons.{h,cpp}`, `src/doax2_mod_lua.cpp`, `src/doax2_mod_overlay.{h,cpp}`, `src/doax2_mod_runtime.h`, `tests/mod_runtime_test.cpp`)**:
  - Added `doax2.hud.draw_girl_icon` (decoding `spr.afs` `chrface` XPR2 oval head portraits lazily into a persistent Vulkan UI texture cache with neutral, happy, and unhappy expressions) and `doax2.hud.draw_rect`, raised the per-frame HUD command cap to 512, and aligned 2D HUD letterboxing with the active guest display aspect ratio.

## 1.1.0

### Mod Manager & Official Example Mods

- **Native Launcher Mod Manager (`src/launcher/mod_core.{h,cpp}`, `src/launcher/mod_manager_ui.{h,cpp}`, `src/launcher/mod_tools_ui.{h,cpp}`)**:
  - Added the **MODS** button above **FRAME RATE** on the main screen (`Page::kMods`) scanning per-mod folders in `mods/` (`<install_root>/mods`, configurable via **CHOOSE FOLDER...**, silently ignoring folders without a DOAX2 `mod.toml`).
  - Added per-mod ON/OFF switches, `#1` top-wins priority arrows, one-click **SAFE MODE** (forcing `--doax2_mods_enabled=false` without losing checkboxes), starter profiles (`Default`, `Vanilla`, `HD Pack`, `Photo Mode`), category filters, live search, conflict + split-pair (`.tpr`/`.cat`, `.xwb`/`.xsb`) + slab headroom diagnostics, monolithic `files/*.afs` rejection, per-mod **OPTIONS...** dialog, and SHA-256 native `.so` approval dialog.
  - Added **ARCHIVE BROWSER** (browsing all 3,944 indexed DOAX2 archive paths with 1-click read-only vanilla file extraction) and **CREATOR TOOLS** (Standard, Photo Studio Free-Cam, and Post-FX Preset template generator, Texture Dumper toggle with `PNG (Auto DDS)` / `Raw DDS` selector, Apply Post-FX to Hi-Res Photos toggle, and HD Texture VRAM budget selector).
- **Non-Destructive Virtual AFS & VFS Overlay (`src/doax2_afs_catalog.{h,cpp}`, `src/doax2_virtual_afs.{h,cpp}`, `src/doax2_mod_vfs.{h,cpp}`)**:
  - Added read-only composite `ModOverlayDevice` mounted in `Doax2App::OnPostSetup()` ahead of `NullDevice` for loose overrides (`files/`) and contiguous 2048-byte-packed per-entry Virtual AFS overrides (`afs/`) plus zero-copy `[afs.alias]` swaps without modifying `game/*.afs`.
  - Automatically indexes all 3,944 live `(ptid, fid, path)` archive entries from guest RAM into `userdata/cache/afs_catalog.tsv` on load.
- **Vulkan GPU Texture Dumper, HD Replacement, Post-FX & Materials (`sdk/rexglue-sdk`, `patches/rexglue-sdk/0001-doax2-linux-runtime.patch`, `src/doax2_mod_renderer.{h,cpp}`)**:
  - Added narrow `ModRendererRegistry` DSO seam in `librexruntime.so` bridging `out/game/doax2` and `librexgpu-xenos.so`.
  - Added async CPU-hashed (`XXH3_64bits`) texture dumper (`--doax2_mods_dump_textures`, skipping GPU-written render targets) and background-decoded PNG/DDS/BCn HD texture replacement (`2D_ARRAY`, `UNORM`, mipmap sampler LOD fix, configurable VRAM cap) preserving strict FIFO 60 FPS pacing.
  - Added ReShade-style Vulkan compute Post-FX pass chain (`shaders/postfx/*.glsl` compiled with `glslang` and validated via `SpirvToolsContext`, running in `IssueSwap` and optionally in `hires_capture`), declarative float4 material constant overrides (`[[material_preset]]`), and Phase 3 per-draw guest SPIR-V overrides (`shaders/guest/*.spv`) isolated from vanilla shader/pipeline caches.
- **Declarative TOML Patches, Sandboxed Lua 5.4 & `F8` Mod Controls (`src/doax2_mod_memory_guard.h`, `src/doax2_mod_runtime.{h,cpp}`, `src/doax2_mod_lua.{h,cpp}`, `src/doax2_mod_overlay.{h,cpp}`, `thirdparty/lua-5.4/`)**:
  - Added TOCTOU-hardened `config/active_mods.toml` loader, strict guest-memory write guard blocking the host function-pointer table (`0x83E90000..0x84B90000`), XEX `.text`, MMIO, and unmapped ranges, declarative `[[boot_patch]]` (supporting temporary page protection for `.rdata` float constants), `[[tick_patch]]`, `[camera_preset]`, `[[camera_bookmark]]`, and `[slab_override]`.
  - Vendored Lua 5.4.7 with per-mod 16 MiB memory cap, 50,000-instruction callback budget, stripped dangerous stdlib modules, `lua_pcall` fault isolation, curated `doax2.*` APIs (including `doax2.camera.world_to_screen`, double-buffered `doax2.hud` vector overlay primitives with zero-overhead dynamic `ModHudDialog` attach/detach, and `on_unload()` cleanup hooks), camera Euler yaw synchronization for camera-relative controls, automatic lens-field restore when clearing overrides, and unified **`F8`** in-game ImGui Mod Controls + Renderer Inspector dialog.
- **Bundled Official Example Mods (`mods/volleyball-camera-views/`, `mods/cpu-difficulty/`, `mods/slot-machine-odds/`, `mods/pool-hopping-prompts/`, `docs/ModManager.md`)**:
  - Added `Volleyball Camera Views` (`Back View`, `In-Game View`, `Top View` with `Behind Court` / `Broadcast Side`, `F6` quick-cycle, smooth ball tracking, and camera-relative controls).
  - Added `CPU Difficulty` (`Chill`, `Normal` exact vanilla restore, `Hard`) across all 6 player-vs-CPU minigames with per-minigame toggles and human/partner isolation.
  - Added `Slot Machine Odds` (`Boosted`, `Lucky`, `Jackpot Fever`, `Vanilla`, 4 jackpot focus modes for 3-Girl and 777 wins, and optional penalty suppression across all 9 Casino slot machines with exact `on_unload()` vanilla restore).
  - Added `Pool Hopping Button Prompts` (floating 3D-projected Xbox 360 `A`/`B`/`X`/`Y` badges with `TAP`/`HOLD` hints and water-gap promotion above upcoming Pool Hopping pads, strictly gated to active play).
  - Added `docs/ModManager.md`, `mods/README.md`, and 4 new CTest suites (`doax2_virtual_afs`, `doax2_mod_vfs`, `doax2_mod_runtime`, `doax2_mod_renderer`, bringing total host tests to `13/13`).

## 1.0.8

### Bug Fixes

- Fixed Water Slide timer hold re-arm when a guest function returns early without stepping (`WaterSlideStepHold60::End`).
- Fixed cross-thread data race on Water Slide `phase3_sim_frame` using `std::atomic`.
- Fixed Water Slide Phase 7 exit timer hold reset when leaving exit substate (`sub_826A7C70`).
- Removed dead audio/CVar hooks, unused input-ring guest loads, unreachable guards, and duplicated gate/camera helpers across minigame 60 FPS code.

## 1.0.7

60 FPS gameplay, physics, camera, banner, and timer parity fixes for Butt Battle, Pool Hopping, Beach Flags, and Water Slide.

### Butt Battle 60 FPS Parity

- **Gameplay, controls, AI, and float physics parity (`src/doax2_native60_buttbattle.h`, `src/doax2_60fps.cpp`)**:
  - Replaced the legacy 12-offset timer loop in `sub_8269A070` with `ButtPhaseTimerHold60` and added focused hooks (`sub_8269D6D0`, `sub_8269B9C8`, `sub_8269E7F0`, `sub_8269E930`, `sub_8269B7B0`, `sub_82699EF0`, `sub_8269F5C8`) covering phase timers, single-fire transitions, and payout wait countdowns (`0x8341F984`).
  - Restored the 16-tick directional/attack pre-input buffer (`ButtInputBuffer16`) with CPU slot-0 priority, half-step yaw rotation (`ButtPaceYawStep`), and frame-1 CPU reaction suppression (`ButtAiReactionEdge60`) so 1P attacks, side steps, and AI reactions match 30 FPS.
  - Stabilized pool float buoyancy and knockback with 30 Hz physics stepping, 60 Hz midpoint interpolation, and conserved `vy` impulses (`ButtFloatMidpointState60`).
- **Camera, banners, HUD fades, and transitions (`src/doax2_60fps.cpp`)**:
  - Extended shared camera smoothing, skeletal cross-fades (`sub_82513930`), and Poolside hooks (`sub_8250DCF0`, `sub_8250D5F8`, `sub_825EEF00`, `sub_824DABF0`, `sub_824FF258`, `sub_824F3740`, `sub_824F3890`, `sub_824F40D0`, `sub_826B2890`) to Butt Battle, restoring Controls card, `READY`/`GO!!`/`WINNER` banners, round-transition water-wall wipes, HUD fade max (`20 -> 40`), and State 5 exit fade pacing.

### Pool Hopping 60 FPS Parity

- **Jump timing, pad physics, and AI parity (`src/doax2_native60_poolhopping.h`, `src/doax2_60fps.cpp`)**:
  - Replaced the blanket 5120-word `sub_82695940` hook and `Native60MarkMinigameUpdate` throttle with 17 surgical hooks (`sub_82695940`, `sub_826966F0`, `sub_82696D18`, `sub_826973B8`, `sub_82696C08`, `sub_826932E8`, `sub_826979B8`, `sub_826945A0`, `sub_826948A0`, `sub_82698838`, `sub_82698900`, `sub_826984E0`, `sub_82699578`, `sub_82699698`, `sub_8242E268`, `sub_826992D0`, `sub_826E36E8`).
  - Restored exact short-hop vs long-hop hold thresholds (`4 -> 8` ticks, `133.3 ms`), the 2-tick pre-input buffer window, `{2, 1, 0}` rhythm bonus pacing, centered float snap scaling (`PoolScaleSnapInit`), and exact `0.25 * g` jump gravity (`sub_82699698`).
  - Added lane-0/lane-1 114-slot floating pad pacing (`PoolPadPacer60`), ripple deduplication, `sqrt(ratio)` idle bobbing decay, CPU pad trigger deduplication (`ctx.lr == 0x82697BC8`), and doubled pad blend durations (`5 -> 10`, `2 -> 4`).
- **Camera, banners, inline text, and Z$ tally (`src/doax2_60fps.cpp`)**:
  - Extended shared camera smoothing, skeletal cross-fades, and Poolside banner/fade/Controls card pacing to Pool Hopping, doubled inline text close duration (`sub_824C4450`, `15 -> 30`), and paced the rolling Z$ payout tally (`sub_826E36E8`).

### Beach Flags 60 FPS Parity

- **Sprint gauge, CPU parity, flag animation, and pacing (`src/doax2_native60_flags.h`, `src/doax2_60fps.cpp`)**:
  - Removed the `Native60MarkMinigameUpdate` 30 Hz fiber throttle in `sub_826ACB20` so Beach Flags runs natively at 60 Hz across all states.
  - Added pause-guarded state clock and banner timer pacing (`sub_826AC790`), per-runner CPU timer holding (`sub_826AE108`), unified power-gauge pacing (`sub_826AFAE0`, restoring `doax2_native60_flags_cpu_strength` default from `0.85` to `1.0`), and `FlagsKeyframeEvalPlan` (`sub_826ACB20`) to eliminate planted-flag keyframe jitter.
  - Added State 6 Z$ payout roller cadence (`sub_826AB1B8`) and wait countdown pacing (`sub_826AB488`), tuned root-motion smoother thresholds (`sub_82510218`), paced footstep cooldowns (`sub_8250E260`), and wired Beach Flags into shared camera, skeletal cross-fade, Controls card, and `READY`/`GO!!`/`FALSE START`/`YOU LOSE`/`WINNER` banner hooks.

### Water Slide 60 FPS Parity

- **Slide physics, phase pacing, and smooth interpolation (`src/doax2_native60_waterslide.h`, `src/doax2_60fps.cpp`)**:
  - Removed the legacy 73 KB midpoint smoother and odd-frame skip hacks and wired Water Slide into shared Poolside, camera, and skeletal cross-fade hooks, restoring Controls card auto-advance, `READY`/`GO!!`/`OUT OF COURSE`/`FINISHED` banners, crossfades, and Phase 7 Z$ payout rollup pacing (`sub_826E36E8`, `sub_826A7C70`).
  - Run Phases 1, 2, 4, and 7 natively at 60 Hz (`sub_826A4800`, `sub_826A4CF0`, `sub_826A75A8`, `sub_826A3550`, `sub_826A39D8`, `sub_826A69A8`, `sub_826A7C70`) with 30 Hz timer pacing, one-shot event guards, halved Phase 4 tumble spin with re-sync, and exact 2D lean lerp scaling.
  - Run Phase 3 active sliding (`sub_826A4E00`) at exact 30 Hz simulation with directional pad edge latching and monotonic render-only interpolation across 35 pose/camera floats using shortest-arc Euler wrapping, basis renormalization, and discontinuity guards.
- **VFX, water reflections, audio, and Camera Mode 14 (`src/doax2_60fps.cpp`)**:
  - Restored 30 Hz splash spray spawn density with 60 Hz particle integration (`sub_825F83D0`), halved wrapped chute UV scroll and paced caustics (`sub_825F4BD8`), skipped odd-frame lake water ripple steps (`sub_8262B080`), paced audio cooldowns and doubled fade durations (`sub_826AA728`, `sub_82668EB0`), and held Camera Mode 14 cut blend timers (`sub_82431348`).

### Testing & Verification

- Expanded `tests/native60_phase_test.cpp` with comprehensive host unit tests covering all Butt Battle, Pool Hopping, Beach Flags, and Water Slide 60 FPS helpers (`9/9` CTests passing under `es_AR.UTF-8`).
- Live-verified 60 FPS vs 30 FPS wall-clock parity and 30 FPS regression checks across all four minigames on Vulkan (Native) with locked 60.0 FPS FIFO pacing.

## 1.0.5

Tug-of-War 60 FPS parity fixes and Save Editor Vacation & Minigames scheduling controls.

### Tug-of-War 60 FPS Parity

- **Gameplay, mash balance, and physics parity (`src/doax2_native60_tugofwar.h`, `src/doax2_60fps.cpp`)**:
  - Fixed halved human mash recovery bursts in `sub_826A2580` so each A press in clinches and edge recovery grants the full `+1.0` animation frame boost matching 30 FPS.
  - Replaced the blunt alternate-frame CPU skip hook in `sub_826A2670` with decoupled hooks on `sub_826A2670`, `sub_826A2818`, and `sub_826A2B68`, eliminating 50% dropped 1-frame opponent reactions and halved CPU mash bursts while keeping 30 Hz AI cadence.
  - Restored the 200 ms human pre-input lookback buffer in `sub_826A3238` (`max_age = 12` at 60 Hz).
  - Fixed inverted rope damping (`damping^4`), gravity/solver stiffness, and squared underwater drag (`sub_825E9C58`, `sub_825E9E48`, `sub_825B1348`) via race-free 30 Hz simulation with smooth 60 Hz midpoint interpolation and live endpoint pinning.
- **Camera, animations, banners, and transition pacing (`src/doax2_60fps.cpp`)**:
  - Extended shared camera smoothing/shake/impulse pacing and skeletal cross-fades (`sub_82513930`, `sub_8250DCF0`, `sub_8250D5F8`) to Tug-of-War, and halved Mode 12 fall FOV zoom (`sub_8242E3F8`).
  - Paced Controls/How-to-Play card dismissal (`sub_824FF258`), `READY`/`GO!!`/`WINNER` banners (`sub_824F3740`, `sub_824F3890`, `sub_824F40D0`), round-transition water-wall wipes (`sub_826B2890`), winner float splashes (`sub_826A0C48`, `sub_825EEF00`), screen fades (`sub_824DABF0`), and phase/HUD/payout timers (`sub_8269FB38`, `sub_8269FCE0`, `sub_8269FF40`, `sub_826A02B0`, `sub_826A0450`, `sub_826A0608`).

### Save Editor: Vacation & Minigames

- **GUI-free core API (`src/launcher/save_core.{h,cpp}`, `docs/SAVE_FORMAT.md`)**:
  - Added per-girl Minigame Ticket bitmask helpers (`Butt Battle`, `Tug-of-War`, `Beach Flags`, `Water Slide`) and `UnlockAllMinigameTickets`, preserving swimsuit completion bit `0x10`.
  - Added `InspectVacation`, `SetVacationDayTime` (Day `1-14`, `Morning`/`Noon`/`Evening`/`Night`, syncing both time-slot bytes and ensuring a valid hotel ID at Night), and `PrepareMinigame` presets for all 8 minigame categories (`Tug-of-War`, `Butt Battle`, `Pool Hopping`, `Water Slide`, `Beach Flags`, `Beach Volleyball`, `Marine Race / Jet Ski`, and `Casino`) with symmetric partner enforcement and exact opponent counts.
- **Native Save Editor `VACATION` tab (`src/launcher/save_editor_ui.{h,cpp}`)**:
  - Added a dedicated `VACATION` tab with per-girl ticket checkboxes, `UNLOCK ALL TICKETS (ALL GIRLS)`, Day/Time of Day controls, an 8-preset `Force Minigame Available` dropdown with location instructions, staged-until-`SAVE` dirty tracking, and updated `INFORMATION` help text.

### Testing & Tooling

- Added unit tests for all Tug-of-War 60 FPS helpers in `tests/native60_phase_test.cpp` and all Vacation/Minigame `save_core` presets and invariants in `tests/launcher_core_test.cpp`.
- Added scratch-only `.agents/skills/verify-doax2/scripts/prepare-save-minigame.py` and `--prepare-minigame <preset>` support to `.agents/skills/verify-doax2/scripts/run-game.sh` (operating only on disposable `/tmp` save copies).

## 1.0.3

60 FPS gameplay parity fixes for Jet Ski (Marine Race) and Beach Volleyball, plus a one-command Linux installer script.

### Automatic Linux Installer

- **One-command setup script (`install.sh`)**: Checks required Linux x86_64 tools and libraries (`clang`, `lld`, `cmake`, `ninja`, `python3`, `gtk3`, `sdl3`, `vulkan`), validates or prompts for the Xbox 360 `.iso` (skipping extraction when `game/default.xex` already exists), and runs SDK setup, ISO extraction, code generation, configuration, build, CTest, and `CCs-DOAX2-Linux-Recomp-Launcher` automatically.
- Updated `README.md` and `docs/BUILDING.md` with automatic install instructions and CLI options (`-j`, `--preset`, `--build-dir`, `--skip-sdk-build`, `--skip-tests`, `--no-launch`).

### Jet Ski (Marine Race) 60 FPS Parity

- **Smooth steering, drag, and top-speed parity (`src/doax2_native60_jetski.h`, `src/doax2_60fps.cpp`)**:
  - Fixed halved `vel_1888` water drag (`sub_82637B98`), restoring 60 FPS top speed from ~77 mph to the 30 FPS baseline (~67-69 mph) and eliminating excess hull resistance against gentle stick deflections.
  - Removed the artificial `1.3x` turn-in boost in `sub_82631908` and applied the halved shoulder-lean value when computing the target steering angle.
  - Scaled unpaced direct angular-velocity additions (`r31+224` low-speed/trigger lean and `r31+256` airborne/wave-cresting spin) and `r31+1640` carve bank roll-in in `sub_826329B0`, and halved the recovery quaternion half-step (`0x823EC498`) alongside `0x823EC120` in `ApplyNative60PhysicsStep`.
  - Paced the Marine Race HUD timer (`sub_82646CB0`) so race clocks, lap splits, and finish times run at 1.0x real time.

### Beach Volleyball 60 FPS Parity

- **Gameplay, input, and timing parity (`src/doax2_native60_volleyball_gameplay.h`, `src/doax2_60fps.cpp`)**:
  - Restored 30 FPS input feel by pacing button tap-vs-hold thresholds (`sub_82680C70`, `166.7 ms`), pre-input lookback buffers (`sub_82681368`), and double-hit fault debounce windows (`sub_82693018`, `100 ms`).
  - Fixed 2x receive/set/dive interpolation surge (`sub_82690970`), 2x blocker air velocity/net approach and squared falling damping (`sub_8268D258`), 2x player yaw overshoot on motions `817..837` (`sub_8268D840`, `sub_8268E658`, `sub_82679A30`), and halved AI defensive crouch timeouts (`sub_82678BF0`).
  - Fixed block-touch collision gating during slow-motion spikes (`sub_82690160`), spike jump-frame pre-holding (`sub_8268CAB0`), slow-motion ramp Step 0 (`sub_8268B3D8`), AI and held countdown `1 -> 0` transitions, and Beach Volleyball animation cross-fades (`sub_82513930`); removed non-1.0x overrides (`doax2_volley_serve_press_delay=0.0`, `doax2_volley_spike_power_leniency=0`, and `+2.0 s` `outro_extra`).
- **Instant Replay, camera, rumble, and pacing parity (`src/doax2_native60_volleyball_fx.h`, `src/doax2_60fps.cpp`)**:
  - Restored full 10-second Instant Replay capture, rewind markers, slow-mo ramp, and smooth interpolated 60 FPS playback (`sub_82502880`, `sub_82502ED8`).
  - Paced Beach Volleyball camera smoothing, Mode 4 transitions, shake, and manual orbit (`sub_82417358`, `sub_824173E0`, `sub_8242F530`, `sub_8241C360`, `sub_8241BFE0`, `sub_8241E330`, guarded to `Native60VolleyballActive`), Phase 2/4/5/6/7 serve-prep and intermission timers (`sub_826885F8`, `sub_826888F0`, `sub_82688BA0`, `sub_82688DD8`, `sub_826890F0`), controller rumble (`sub_826F3C90`), voice cooldowns with duplicate-taunt prevention (`sub_8268EE68`), and remaining ball/HUD/FX timers.

### Testing & Tooling

- Expanded `tests/native60_phase_test.cpp` with host unit tests covering all new Jet Ski and Beach Volleyball 60 FPS helpers.
- Fixed `.agents/skills/verify-doax2/scripts/run-game.sh` `--fps 30` refresh rate (`60` Hz) and enabled engine frame-rate telemetry logging in 30 FPS mode.

## 1.0.0

Initial standalone Linux x86_64 release of **CC's DOAX2 Linux Recomp**.

### Linux Runtime & Vulkan Renderer

- **Linux-only native codebase**: Removed all Windows-host (Win32/D3D12/DXGI/WIC/XInput/WinHTTP/PowerShell) and Android-host code; consolidated the SDK changes into a single idempotent patch (`patches/rexglue-sdk/0001-doax2-linux-runtime.patch`) on pinned ReXGlue SDK v0.10.0 (`c94f5ebd`).
- **Dedicated Vulkan present queue (`GuestOutputSyncPool`)**: Automatically binds a second graphics/present queue (`family 0, queue 1`) synchronized with Vulkan 1.2 timeline semaphores and RAII `ReadLease` lifetimes (with automatic single-queue fallback), keeping swapchain presentation off the Xenos command queue.
- **Strict FIFO VSync (`presentation mode 2`)**: Defaults to `VK_PRESENT_MODE_FIFO_KHR` (`--vulkan_allow_present_mode_immediate=false`, `--vulkan_allow_present_mode_fifo_relaxed=false`), delivering locked 60.0 FPS pacing across 1x (`1280x720`), 4K fullscreen 4x (`5120x2880`) Sports Shop scrolling with `hires_photos=true`, and Beach Volleyball (`SCREEN 11`).
- **Readback & async occlusion optimizations**: Base-address keyed double-buffered `ReadbackResolve` buffers, member-scoped deferred `hires_staging_` teardown, `vulkan_lazy_resolve_memory`, and a standalone dependency-free `rex::graphics::OcclusionQueryRing`.
- **Multi-GPU & Linux platform support**: PCI-ordered `--vulkan_device` selection (`auto`, index, name substring, or PCI bus ID), high-precision monotonic `PreciseSleepUntil` VBlank timer, `MADV_NOHUGEPAGE` guest memory reservations, POSIX fiber cross-thread destruction safety, canonical case-insensitive `rex::filesystem` path resolution, `LC_NUMERIC=C` locale safety, PipeWire/PulseAudio/ALSA audio, and SDL3 evdev/hidraw gamepad support.

### Native Linux Launcher & Save Editor

- **Modular GTK 3 + Cairo + PangoCairo + gamepad-only SDL3 launcher** (`CCs-DOAX2-Linux-Recomp-Launcher`):
  - Separated into a pure GUI-free `doax2_launcher_core` static library (`host`, `config`, `save_core`) and a clean GTK3 desktop frontend (`draw`, `input_controller`, `pages`, `save_editor_ui`, `main`).
  - Dynamic Vulkan GPU probing via `dlopen("libvulkan.so.1")` with official `<vulkan/vulkan.h>` (`VK_NO_PROTOTYPES`), non-reaping process probe compatible with GLib `g_child_watch_add`, and automatic `NVPRESENT_ENABLE_SMOOTH_MOTION` clearing for child runs.
  - Updated 16:9 Hitomi launcher background (`2560x1440`), embedded PNG window icon, 5 streamlined configuration screens (`SETTINGS`, `PHOTO SETTINGS`, `GRAPHICS SETTINGS`, `INPUT`, `SAVE EDITOR`), completely offline operation, and atomic `ups.dat` Save Editor writes with automatic startup backups to `save-backup/`.

### Core Architecture, Testing & Tooling

- **Extracted standalone runtime modules**: Cleanly separated `doax2_paths.h`, `doax2_hires_photos.cpp`, `doax2_money.{h,cpp}`, `doax2_music_bridge.{h,cpp}`, `doax2_fmv_skip.{h,cpp}` (`BootAudioGuard`), `doax2_gimbal_fix.{h,cpp}`, and `doax2_census.{h,cpp}` while maintaining 100% parity across all 1,137 active guest hooks.
- **9 host CTest targets**: `doax2_native60_phase`, `doax2_core_logic`, `doax2_launcher_core`, `doax2_render_history`, `doax2_render_operation_sequence`, `doax2_render_region_versions`, `doax2_render_owner_lineage`, `doax2_occlusion_query_ring`, and `doax2_title_playlist`.
- **Developer & verification tooling**: Zero-dependency Xbox 360 ISO extractor (`scripts/extract-iso.py`), Linux build scripts (`scripts/*.sh`), personal-data pre-push scanner (`scripts/check-personal-data.sh`), `ARCHITECTURE.md`, `CONTRIBUTING.md`, `GLOSSARY.md`, `docs/adr/0001..0004`, and the project-local `.agents/skills/verify-doax2/` verification skill.

### Upstream Heritage

- Built upon the BSD 3-Clause upstream DOAX2 Recomp project (original 60 FPS gameplay and minigame timing fixes, in-band `DXNR` native renderer markers, licensed title soundtrack playback, high-resolution photo capture, and `ups.dat` save format documentation).
