# Changelog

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
