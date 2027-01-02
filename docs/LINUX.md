# Linux Runtime, Vulkan, and Desktop Guide

This guide covers runtime architecture, multi-GPU Vulkan selection, swapchain
presentation, audio, input, and troubleshooting for DOAX2 Recomp on x86_64
Linux. For step-by-step build instructions, see [BUILDING.md](BUILDING.md).

Primary testing targets CachyOS / Arch Linux with NVIDIA RTX 50-series
(Blackwell, Open Kernel Module), with AMD (Mesa RADV) and Intel (Mesa ANV)
supported via standard Vulkan 1.3 paths.

## Launching the game

### Native GTK3 launcher (recommended)

```bash
./CCs-DOAX2-Linux-Recomp-Launcher
```

The native Linux launcher is built from modular sources under `src/launcher/`
using GTK 3, Cairo, Pango, and SDL3 (gamepad input only, with
`SDL_HINT_NO_SIGNAL_HANDLERS=1` for clean `SIGTERM` shutdown) in an Xbox 360
era Frutiger Aero glass layout navigable by mouse, keyboard, or SDL3 gamepad:
- **30 FPS** / **60 FPS** toggle and **PLAY DOAX2** / **LAUNCH DOAX2** buttons,
  plus a bottom Xbox 360 controller legend bar and demand-driven 60 Hz
  animations (`0%` idle CPU).
- Live read-only vacation save integration displaying `spr.afs` character oval
  portrait medallions, dynamic per-girl backgrounds (all 9 girls embedded with
  optional on-disk override under `resources/launcher/backgrounds/`), and
  automatic Morning/Evening/Night beach previews.
- Six configuration screens: **GRAPHICS SETTINGS**, **SETTINGS**,
  **PHOTO SETTINGS**, **INPUT CONTROLS**, **SAVE EDITOR**, and **MOD MANAGER**.
- Vulkan GPU selector (dynamically probed via `libvulkan.so.1` with
  `VK_NO_PROTOTYPES`), Vulkan (Native) vs Vulkan (Emulated) renderer toggle,
  resolution scale, MSAA, character shadows, FXAA, texture filtering, and Guest
  V-Sync.
- Live SDL3 controller remapping (Xbox, PlayStation, Nintendo labels) and
  keyboard bindings.
- Built-in Save Editor for `userdata/<xuid>/544307D2/00000001/ups.dat/ups.dat`
  with atomic save writes and automatic startup backups to `save-backup/`.
- High-resolution photo settings (`hires_photos`, FXAA, 1.5x supersampling).
- Core launcher & save editor test suite: `ctest --test-dir out/game -R doax2_launcher_core --output-on-failure`.

### Direct command line

```bash
./out/game/doax2
```

When launched directly without flags, `doax2` locates `extracted game files here/`
or `game/` case-insensitively, defaults to `--gpu_backend=vulkan` with
`--gpu_plugin=xenos`, enables Vulkan Native optimizations, strict FIFO VSync,
and uses the Linux monotonic high-resolution VBlank timer.

## Vulkan presentation and frame pacing

- **Dedicated present queue**: On GPUs exposing at least two graphics/present
  queues in the graphics family (including NVIDIA RTX 50-series and 30-series),
  `VulkanPresenter` automatically binds queue 1 for swapchain presentation and
  synchronizes guest output handoff with a Vulkan timeline semaphore. This
  keeps swapchain blocking off queue 0 (the Xenos command processor queue).
- **Strict FIFO VSync**: Both `doax2` and the launcher default to
  `--vulkan_allow_present_mode_immediate=false` and
  `--vulkan_allow_present_mode_fifo_relaxed=false`, selecting strict
  `VK_PRESENT_MODE_FIFO_KHR` (mode 2). On X11 NVIDIA, `FIFO_RELAXED` can stall
  `vkQueuePresentKHR` across multiple VBlanks during heavy scenes; strict `FIFO`
  delivers locked 60.0 FPS frame pacing.
- **Readback and occlusion queries**: `VulkanCommandProcessor` keys readback
  resolve buffers by base address (avoiding dirty-band reallocation thrashing),
  enables `vulkan_lazy_resolve_memory`, and resolves occlusion queries
  asynchronously across submissions.
- **Render target paths**: The default host render target (`fbo`) path runs on
  NVIDIA, AMD, and Intel. GPUs exposing `VK_EXT_fragment_shader_interlock` can
  also use `--render_target_path_vulkan=fsi`.

## Multi-GPU Vulkan selection

On systems with multiple GPUs (such as dual discrete GPUs or hybrid iGPU + dGPU
laptops), `doax2` auto-selects the first compatible surface-capable discrete GPU
by default.

To pin a specific GPU, choose it under **Graphics Settings** in the launcher or
pass `--vulkan_device=<selector>` on the command line:
- `--vulkan_device=auto` (or empty): auto-select best discrete GPU (default).
- `--vulkan_device=0`: select by 0-based Vulkan physical device index.
- `--vulkan_device="RTX 5090"`: case-insensitive substring match against the Vulkan device name.
- `--vulkan_device=0000:0f:00.0`: match by PCI bus ID (`VK_EXT_pci_bus_info`).

If a requested selector matches no compatible device, `doax2` logs a warning
and falls back to `auto`.

## Desktop, audio, input, and kernel notes

- **NVIDIA Smooth Motion**: Leave `NVPRESENT_ENABLE_SMOOTH_MOTION` unset or `0`.
  Frame generation interferes with DOAX2's 30/60 FPS timing loop. The launcher
  unsets it automatically for child processes.
- **X11 vs Wayland**: SDL3 picks `x11` or `wayland` automatically from the
  active session. Override with `SDL_VIDEODRIVER=x11` or
  `SDL_VIDEODRIVER=wayland`. On multi-monitor dual-GPU X11 setups, keep the
  game window on a monitor driven by the primary rendering GPU for clean VSync
  pacing.
- **Audio**: SDL3 prefers PipeWire (`pipewire`), falling back to `pulseaudio`
  and `alsa`. PipeWire accepts the 6-channel 48 kHz XAudio mix and downmixes
  cleanly to stereo headsets and speakers.
- **Controllers**: SDL3 uses Linux evdev/hidraw. Standard desktop sessions
  grant device permissions via `systemd-logind` `uaccess` ACLs. If a
  third-party controller is not detected, install `game-devices-udev` or add
  your user to the `input` group.
- **Locales (`LC_NUMERIC`)**: Both `doax2` and the launcher force
  `LC_NUMERIC=C` internally so decimal values parse reliably under non-English
  locales (such as `es_AR.UTF-8` or `de_DE.UTF-8`).
- **Case-sensitive filesystems**: Linux filesystems (`btrfs`, `ext4`, `xfs`)
  are case-sensitive. The runtime resolves `default.xex`, saves, and VFS
  content paths case-insensitively via canonical `rex::filesystem` helpers, and
  `scripts/extract-iso.py` preserves exact disc filenames.
- **Memory & Transparent Huge Pages**: Large sparse guest memory reservations
  advise `MADV_NOHUGEPAGE` on Linux to avoid RSS inflation under `THP=always`.
  Ensure `vm.max_map_count` is at least `262144` (CachyOS defaults to
  `1048576`).
- **Logs**: Runtime logs are written under `out/game/logs/doax2_*.log` unless
  overridden with `--log_file=<path>`.
