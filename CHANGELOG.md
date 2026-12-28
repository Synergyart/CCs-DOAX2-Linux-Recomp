# Changelog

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
