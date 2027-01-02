# Architecture

This document describes the module layout, runtime seams, Vulkan presentation architecture, launcher separation, and verification pipeline for **CC's DOAX2 Linux Recomp**, a native Linux x86_64 static recompilation of *Dead or Alive Xtreme 2*.

Authoritative domain terminology lives in [GLOSSARY.md](GLOSSARY.md). Load-bearing design decisions are recorded in [docs/adr/](docs/adr/).

## 1. System Overview

The project statically translates the Xbox 360 PowerPC executable (`game/default.xex`) into native x86_64 C++23 using the ReXGlue SDK, then links that generated code with DOAX2-specific guest hooks and a Linux Vulkan runtime.

```text
game/default.xex (user-supplied)
        |
        v  [scripts/generate-code.sh + doax2_manifest.toml + config/*.toml]
generated/default/doax2_recomp.*.cpp  (weak PowerPC sub_XXXXXXXX symbols)
        |
        +--> linked with src/*.cpp (1,163 strong REX_HOOK_RAW guest hooks)
        +--> linked with librexruntime.so + SDL3 (host runtime, audio, input, UI)
        +--> loads librexgpu-xenos.so at runtime (Vulkan Native Xenos GPU plugin)
        v
out/game/doax2  <--- launched by --->  CCs-DOAX2-Linux-Recomp-Launcher (GTK3/Cairo/SDL3)
```

### Build & Submodule Layer

- `sdk/rexglue-sdk`: Upstream ReXGlue SDK submodule pinned at commit `c94f5ebdcb3c9d1a460ca48e04f9758448f8d518`.
- `patches/rexglue-sdk/0001-doax2-linux-runtime.patch`: Single unified Linux-only runtime patch applied idempotently on top of `c94f5ebd` by `scripts/setup-sdk.sh` (see [ADR-0001](docs/adr/0001-linux-only-native-vulkan-and-unified-sdk-patch.md)). Contains zero Windows D3D12 or Android code.
- `doax2_manifest.toml`, `config/fibers.toml`, `config/startup-functions.toml`: Entrypoint metadata, Xbox 360 `setjmp`/`longjmp` addresses, fiber hooks, and indirect jump/callback targets missed by static discovery.
- `CMakeLists.txt` & `CMakePresets.json`: Linux-only CMake build using Clang, Ninja, and `doax2_stage_runtime()` to stage `librexruntime.so` with `$ORIGIN` RPATH next to `doax2`, `stfs_extract`, `doax2_title_playlist_test`, and `doax2_mod_vfs_test`.
- `thirdparty/lua-5.4/`: Vendored Lua 5.4.7 static C library compiled into `doax2` behind a restricted sandbox (`io`, `os`, `package`, `debug`, and `dofile`/`loadfile` removed).
- `install.sh`: One-command Linux installer checking required dependencies and orchestrating SDK setup, optional ISO extraction, code generation, CMake configuration, build, CTest execution, and launcher startup.
- `scripts/`: Five sequential build scripts (`setup-sdk.sh`, `build-sdk.sh`, `generate-code.sh`, `configure-game.sh`, `build-game.sh`), asset/ISO/SPIR-V tools (`embed-launcher-assets.py`, `extract-iso.py`, `generate-a8-resolve-spirv.py`), privacy gate (`check-personal-data.sh`), and offline reverse-engineering helpers.

## 2. Linux Vulkan Runtime Stack (`patches/rexglue-sdk/0001-doax2-linux-runtime.patch`)

All GPU translation and host OS integration live inside the patched ReXGlue SDK (`librexruntime.so` + `librexgpu-xenos.so`):

- **Vulkan Native Renderer**: Consumes in-band `DXNR` PM4 markers injected by `src/doax2_d3d_trace.cpp` to perform native render-target tracking, native tiling collapse (`gpu_native_tiling`), native host clears (`gpu_native_clears`), transfer elision (`gpu_native_transfer_elision`), incremental resolve (`d3d12_doax2_incremental_resolve`, shared name retained for Vulkan compatibility), and scoped RGBA8-to-A8 SPIR-V resolve shaders.
- **Dedicated Present Queue & `VulkanPresenter::GuestOutputSyncPool`**: On GPUs exposing at least two graphics queues and Vulkan 1.2 timeline semaphores, `VulkanDevice` allocates queue 0 for Xenos command submission and queue 1 for swapchain presentation (see [ADR-0002](docs/adr/0002-dedicated-vulkan-present-queue-and-strict-fifo.md)). `GuestOutputSyncPool` encapsulates the guest-output image pool, mailbox slots, dual timeline semaphores, RAII `ReadLease` lifetimes, safe resize eviction, and mailbox-before-pool shutdown ordering. Single-queue and pre-1.2 GPUs fall back automatically to queue 0.
- **Strict FIFO VSync (`presentation mode 2`)**: Disables both `IMMEDIATE` and `FIFO_RELAXED` on Linux (`--vulkan_allow_present_mode_immediate=false`, `--vulkan_allow_present_mode_fifo_relaxed=false`) so NVIDIA X11 uses strict `VK_PRESENT_MODE_FIFO_KHR` without multi-VBlank present bursts, while Wayland/AMD/Intel drivers exposing `MAILBOX` still select `MAILBOX` first.
- **Base-Keyed `ReadbackResolve` & `vulkan_lazy_resolve_memory`**: Keys readback buffers by `RB_COPY_DEST_BASE`, defers buffer/memory destruction safely instead of calling mid-frame `AwaitAllQueueOperationsCompletion()`, keeps `vulkan_lazy_resolve_memory` active whenever readback is not requested, and promotes armed high-resolution photos and 64x64 album thumbnails to full readback.
- **Async `rex::graphics::OcclusionQueryRing`**: Dependency-free 8,192-slot query ring (`include/rex/graphics/occlusion_query_ring.h`) tracking submission-ordered deferred occlusion readbacks and address-keyed fallback samples without blocking the command processor.
- **Mod Manager GPU Hooks (`ModRendererRegistry`)**: DSO-safe singleton registry in `librexruntime.so` consumed by `librexgpu-xenos.so` without linking `doax2` directly to the GPU plugin. Supports async PNG/DDS texture dumping and live HD texture replacement, user-authored Post-FX compute passes (`16x8x1` local workgroup, `u_params[4]`) with optional hi-res photo export (`--doax2_mods_postfx_in_photos`), per-shader float constant `[[material_preset]]` overrides, and guest SPIR-V overrides isolated under a `mod_<hash>` shader cache prefix.
- **Multi-GPU & Host OS Fixes**:
  - `VulkanProvider` preserves Vulkan ICD enumeration order (`vkEnumeratePhysicalDevices`), auto-selects by `DeviceTypeRank` and optional feature score, and honors `--vulkan_device=<auto|index|name|pci>`.
  - `GraphicsSystem` uses monotonic `clock_nanosleep` (`PreciseSleepUntil`) for jitter-free Linux VBlank pacing.
  - POSIX fiber teardown handles cross-thread `Fiber::Destroy()`, POSIX signal handling restores default crash delivery on unhandled faults, and `rex::filesystem::ResolveCaseInsensitiveSegment` / `ResolveCaseInsensitivePath` provide canonical case-insensitive path lookup for Xbox 360 assets on case-sensitive Linux filesystems.
  - `title_playlist_player` decodes in-game MP3 tracks into the SDL3 audio mixer, and `guest_network=false` keeps Xbox Live sockets offline on POSIX.

## 3. Core Game Layer (`src/` and `tools/`)

`out/game/doax2` links the generated PowerPC functions with DOAX2's Linux application wrapper and 1,163 strong `REX_HOOK_RAW` guest hooks:

- **Application & Path Adapter**:
  - `src/main.cpp`: Registers `Doax2App` with `REX_DEFINE_APP`.
  - `src/doax2_app.h`: Forces `std::setlocale(LC_NUMERIC, "C")` before config/runtime init, discovers `extracted game files here/` or `game/` with case-insensitive `default.xex`, sets portable `userdata/` and `cache/` paths, mounts the Mod Overlay VFS device and initializes the Mod Manager runtime when `--doax2_mods_enabled=true` (with a zero-overhead bypass when disabled), and applies Linux Vulkan Native / FIFO / readback defaults via a single `ApplyDefaults(...)` table only when `GetFlagSource == Source::kDefault`.
  - `src/doax2_paths.h`: Pure dependency-injected path resolvers (`ResolveInstallRootFrom`, `ResolvePhotoFolder`, `ResolveModsDir`, `ResolveModsConfigPath`, `ResolveActiveModsPath`, `ResolveTextureDumpDir`).
- **Co-Located 60 Hz Engine Core (`src/doax2_60fps.cpp` + 21 render/timing/minigame headers)**:
  - Keeps tightly coupled 60 FPS simulation, camera, minigame, fiber, water, and render-probe hooks together to avoid fragile cross-TU state splitting (see [ADR-0004](docs/adr/0004-colocated-60fps-hooks-with-extracted-feature-modules.md)).
  - Uses 21 pure header modules shared directly with host CTests: 11 render/telemetry headers (`doax2_render_history.h`, `doax2_deformation_recipe.h`, etc.), 2 core timing headers (`doax2_native60_phase.h`, `doax2_native60_keyframe.h`), and 8 minigame math headers (`doax2_native60_jetski.h`, `doax2_native60_volleyball_gameplay.h`, `doax2_native60_volleyball_fx.h`, `doax2_native60_tugofwar.h`, `doax2_native60_buttbattle.h`, `doax2_native60_poolhopping.h`, `doax2_native60_flags.h`, `doax2_native60_waterslide.h`). Note: `src/doax2_frame_bank.h` is test-only (included by `tests/render_history_test.cpp`).
- **Extracted Standalone Feature Modules**:
  - `src/doax2_d3d_trace.{h,cpp}`: Injects `DXNR` in-band markers and optional per-frame D3D pass traces.
  - `src/doax2_fmv_skip.{h,cpp}`: Pure clock-injected `doax2::BootAudioGuard` + `doax2::IsBootMovieName` plus CRI Sofdec boot FMV skip (`sub_829BF270`, `sub_829BD948`) and post-skip title-voice stop protection (`sub_82669180`), reading both ReXGlue gamepads and SDL3 keyboard state.
  - `src/doax2_music_bridge.{h,cpp}`: Stateful `doax2::MusicVolumeBridge` synchronizing DOAX2's 3-address in-game Music slider (`0x8397D290`, `0x8397D294`, `0x8398A5D8`) to the host MP3 playlist mixer.
  - `src/doax2_gimbal_fix.{h,cpp}`: Pure `doax2::SnapGimbalQuaternion` + `sub_825A4E78` hook fixing relax-scene floatie rotation flips.
  - `src/doax2_money.{h,cpp}`: Pure `doax2::ComputeBoostedPayout` / `ComputeCounterUpdate` arithmetic + 14 casino and minigame payout hooks.
  - `src/doax2_hires_photos.cpp`: Full-resolution PNG capture hooks (`sub_824110C0`, `sub_82411360`), album thumbnail buffer capacity fix (`sub_82781150`), and libjpeg diagnostic logging (`sub_827D0FB8`).
  - `src/doax2_census.{h,cpp}`: Opt-in `DOAX2_FUNC_CENSUS` guest function call profiler.
- **Mod Manager Runtime (`src/doax2_mod_*`, `src/doax2_afs_*`, `src/doax2_virtual_afs.*`)**:
  - `src/doax2_afs_catalog.{h,cpp}`, `src/doax2_virtual_afs.{h,cpp}`, `src/doax2_mod_vfs.{h,cpp}`: Non-destructive Virtual AFS archive synthesizer and case-insensitive loose-file Mod Overlay VFS device (`game:/`) with symlink-rejection path containment.
  - `src/doax2_mod_memory_guard.h`: Guest memory write allowlist (`0x82000000`-`0x84000000` plus validated heap writes) and per-frame write caps.
  - `src/doax2_mod_runtime.{h,cpp}`: Parses `config/active_mods.toml`, captures the active camera's View-Projection matrix and aspect ratio (`OnPostCameraBuildMatrices` -> `ProjectWorldPoint` / `ComputeGuestViewportRect`), applies declarative TOML `[[boot_patch]]`, `[[tick_patch]]`, `[camera_preset]`, `[[camera_bookmark]]`, `[[material_preset]]`, and `[slab_override]` (`ui_slots`, 96 MiB combined cap), and gates optional SHA-256-pinned native `.so` plugins behind `--doax2_mods_allow_native_plugins=true`.
  - `src/doax2_mod_lua.{h,cpp}`: Sandboxed Lua 5.4.7 host exposing `doax2.{camera,hud,game,memory,input,photo,options,ui,log}` (including `camera.world_to_screen`, double-buffered 512-command-capped `hud.*` with `draw_girl_icon` and `draw_rect`, and `on_unload()` cleanup) with a 50,000-instruction per-callback budget.
  - `src/doax2_girl_icons.{h,cpp}`: Shared `spr.afs` `chrface` XPR2 oval head-portrait decoder used both by the in-game Lua HUD overlay (`doax2.hud.draw_girl_icon`) and by `doax2_launcher_core` for live vacation save medallions.
  - `src/doax2_mod_overlay.{h,cpp}`: `F8` in-game ImGui `ModControlsDialog` (live mod options, camera bookmarks, texture/shader inspector, Post-FX tuning, hot-reload) plus lightweight `ModHudDialog` drawing anti-aliased vector Xbox 360 badges and HUD primitives onto `ImGui::GetBackgroundDrawList()` (dynamically attached only while HUD commands are active, zero input capture).
  - `src/doax2_mod_renderer.{h,cpp}`: Game-side bridge publishing enabled HD textures, Post-FX compute passes, material presets, guest SPIR-V overrides, and texture-dumper flags into `ModRendererRegistry`.
- **Host Tool (`tools/stfs_extract.cpp`)**: Standalone STFS package extractor normalizing Xbox 360 backslash paths to POSIX slashes.

## 4. Native Linux Launcher Seam (`src/launcher/`)

The launcher is split cleanly across a GUI-free seam into a testable static library and a thin GTK3/Cairo/SDL3 desktop application (see [ADR-0003](docs/adr/0003-gtk3-cairo-launcher-and-core-seam.md)):

- **`doax2_launcher_core` (static library, zero GTK3/SDL3/Vulkan-link dependencies)**:
  - `src/launcher/host.{h,cpp}`: Runtime Vulkan GPU enumeration via `#define VK_NO_PROTOTYPES` + `<vulkan/vulkan.h>` + `dlopen("libvulkan.so.1")`, POSIX double-fork `xdg-open` and `OpenFolder()`, non-reaping `IsExecutableRunning()` via `kill(pid, 0)` and `/proc/<pid>/stat`, atomic `WriteFileAtomic()`, canonical `CopyUserdataTree()`, and `BackupSaves()`.
  - `src/launcher/config.{h,cpp}`: Typed Linux-only `Renderer` enum (`kVulkanEmulated`, `kVulkanNative`), consume-from-map `config/launcher.ini` persistence preserving unknown keys (including `mods_*` settings), input remap helpers, and `BuildLaunchCommand()` producing the exact Linux Launch Contract (`--doax2_mods_enabled`, `--doax2_mods_dir`, `--doax2_mods_manifest`, `--doax2_mods_allow_native_plugins`, `--doax2_mods_postfx_in_photos`, `--doax2_mods_vram_budget_mb`, `--doax2_mods_dump_textures`, `--doax2_mods_dump_dir`, `--doax2_mods_dump_format`).
  - `src/launcher/save_core.{h,cpp}` & `src/launcher/save_names.h`: Byte-preserving 51,200-byte big-endian `ups.dat` `SaveDocument` model with hidden-slot repair, collection bitfields, UTF-16BE profile name reading, `VACATION` state/tickets/day-time editing and 8-preset `PrepareMinigame`, and atomic `open`/`write`/`fsync`/`rename` saves.
  - `src/launcher/mod_core.{h,cpp}`, `src/doax2_afs_catalog.cpp`, & `src/doax2_girl_icons.cpp`: Non-destructive mod discovery under `mods/`, `mod.toml` schema validation, static conflict/split-pair/slab analysis (loose files, AFS entries, textures, memory patches, Post-FX, shaders), profile and load-order persistence (`config/mods.toml`), active runtime snapshot generation (`config/active_mods.toml`), SHA-256 native-plugin trust hashing, starter mod template scaffolding, and read-only `spr.afs` character portrait decoding.
- **`doax2_public_launcher` (`CCs-DOAX2-Linux-Recomp-Launcher`)**:
  - `src/launcher/draw.{h,cpp}`: Cairo/PangoCairo Xbox 360 era / Frutiger Aero glass primitives (`DrawDriftwoodPlaque`, `DrawGlassPill`, `DrawGlassPanel`, `DrawGlassCardHeader`, `DrawPortraitBubble`, `DrawXboxLegendBar`, Cairo vector chevrons, typography/spacing tokens, and `BeginModalCard`).
  - `src/launcher/input_controller.{h,cpp}`: `InputController` managing GTK keyboard capture, `SDL_INIT_GAMEPAD`-only SDL3 controller remapping and menu navigation (`PollNavAction`, never initializing `SDL_INIT_VIDEO`), and `SDL_HINT_NO_SIGNAL_HANDLERS=1` for clean `SIGTERM` shutdown.
  - `src/launcher/pages.{h,cpp}`: Main screen (driftwood plaque, live read-only vacation save portrait medallions, 7-pill left menu stack, hover-synced right preview card with Morning/Evening/Night beach images, 30/60 FPS toggle, display/GPU/mods telemetry well, launch CTA, and bottom Xbox 360 legend bar) plus Graphics Settings, Settings, Photo Settings, Input Controls, Save Editor, and `Page::kMods` navigation consuming a narrow `PageEnv`.
  - `src/launcher/save_editor_ui.{h,cpp}`: Self-contained `SaveEditor` class owning `SaveDocument`, `NumberEdit`, item pickers, `VACATION` tab controls (minigame tickets, vacation day 1-14 & time of day, 8-preset Force Minigame Available), guide scrolling, and GTK dialogs.
  - `src/launcher/mod_manager_ui.{h,cpp}` & `src/launcher/mod_tools_ui.{h,cpp}`: Self-contained `ModManager` UI owning the two-pane mod list and inspector, search/category filters, priority controls, per-mod options dialog, conflict/slab details, profile switcher, Safe Mode toggle, Archive Browser with 1-click extraction, and Creator Tools (Texture Dumper, VRAM budget, Post-FX photo toggle, and New Mod Template generator).
  - `src/launcher/main.cpp`: GTK3 window lifecycle, lazy single-surface decoding of all 9 embedded per-girl backgrounds (with optional `resources/launcher/backgrounds/` on-disk overrides), demand-driven 60 Hz animation loop (`0%` idle CPU), `std::setlocale(LC_NUMERIC, "C")` right after `gtk_init`, XRandR/GDK display mode probing, and `g_child_watch_add` child reaping.
  - Embedded UI images (all 9 per-girl backgrounds, Morning/Evening/Night beach previews, glossy Aqua orb `icon.png`, controller diagram, photo examples) and `VERSION` compiled into `generated_launcher/launcher_assets_data.h` by `scripts/embed-launcher-assets.py`.

## 5. Verification Architecture

1. **Automated Host CTests (`ctest --test-dir out/game`, 13 targets)**:
   - `doax2_native60_phase`: Fractional phase halving, keyframe/scene cadence math, and unit tests for all 8 minigame `doax2_native60_*.h` headers (`jetski`, `volleyball_gameplay`, `volleyball_fx`, `tugofwar`, `buttbattle`, `poolhopping`, `flags`, `waterslide`).
   - `doax2_core_logic`: Direct interface tests for `BootAudioGuard`, `MusicVolumeBridge`, `SnapGimbalQuaternion`, money payout/counter math, and install/photo/mods path resolution.
   - `doax2_launcher_core`: Direct interface tests for `doax2_launcher_core` (INI round-trip under `es_AR.UTF-8`, Vulkan GPU enum, Launch Contract flags including Mod Manager flags, non-reaping process probe, `BackupSaves`, `SaveDocument` load/repair/atomic save, Vacation & Minigames presets, and `mod_core` discovery, conflict/split-pair/slab analysis, profiles, SHA-256 trust, and template scaffolding).
   - `doax2_virtual_afs`, `doax2_mod_vfs`, `doax2_mod_runtime`, `doax2_mod_renderer`: Mod Manager subsystem tests covering Virtual AFS archive synthesis, Mod Overlay VFS path containment and case-insensitive resolution, TOML patches, sandboxed Lua execution (`world_to_screen`, `doax2.hud`, `on_unload`), memory write guardrails, and `ModRendererRegistry` texture/Post-FX/material/shader hooks.
   - `doax2_render_history`, `doax2_render_operation_sequence`, `doax2_render_region_versions`, `doax2_render_owner_lineage`: Frame-bank ownership and render-audit invariants.
   - `doax2_occlusion_query_ring`: 8,192-slot wraparound, deferred submission collection, and fallback cache invariants.
   - `doax2_title_playlist`: Live MP3 decode and mixer control verification against `game/dat/sound/songs/BahaMen1.mp3`.
2. **Privacy & Hygiene Gate (`scripts/check-personal-data.sh`)**: Verifies no personal paths, emails, forbidden saves/logs, or game assets are tracked or staged.
3. **End-to-End Live Verification Skill (`.agents/skills/verify-doax2/`)**: Provides isolated scratch `--user_data_root` launches (including `--prepare-minigame` via `prepare-save-minigame.py` for disposable minigame save preparation), `doctor.sh` preflight checks, focus-independent pad/capture driving (`--input_test_pad_file`, `--gpu_capture_request_file`), PID-tracked cleanup, surviving proof evidence under gitignored `out/verify-evidence/`, and 5 feature maps (`boot-and-title`, `shops-and-scrolling`, `volleyball-gameplay`, `launcher-and-save-editor`, `window-lifecycle`).
