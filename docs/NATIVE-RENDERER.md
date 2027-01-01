# Native Vulkan renderer

The launcher's **Renderer** setting selects between **Vulkan (Native)**
(default) and **Vulkan (Emulated)** (fallback). Vulkan (Native) makes the GPU
command processor and render target cache aware of the game's Direct3D 9 render
passes instead of reconstructing every pass from the Xbox 360's 10 MB EDRAM.

## How it works

The game's guest Direct3D library (XDK 2.0.3529, D3D9 link-time code generation)
is hooked in `src/doax2_60fps.cpp`, and `src/doax2_d3d_trace.cpp` writes
**in-band markers** into the guest D3D command buffer at each call: a PM4
type-3 NOP whose payload starts with `DXNR` (`0x44584E52`), followed by a kind
and its values. The GPU command processor
(`sdk/rexglue-sdk/src/graphics/command_processor.cpp`) consumes them in draw
order (`CommandProcessor::OnNativeMarker`).

| Kind | Guest D3D call | Address | Payload |
| --- | --- | --- | --- |
| 1 | `SetRenderTarget` | `82703438` | index, surface, `RB_SURFACE_INFO`, `RB_COLOR_INFO`, dims, size |
| 2 | `SetDepthStencilSurface` | `82703768` | surface, `RB_SURFACE_INFO`, `RB_DEPTH_INFO`, dims, size |
| 3 | `BeginTiling` | `827088B8` | tile count, `x1 y1 x2 y2` per tile |
| 4 | `EndTiling` (before resolves) | `82708CC0` | - |
| 5 | `ClearF` (before) | `826F86D0` | flags, rect, color, Z, stencil, RT0 and depth surface words |
| 6 | `ClearF` (after) | `826F86D0` | - |

Guest surface object layout: `+0x18` `RB_SURFACE_INFO`, `+0x1C` `RB_COLOR_INFO`
or `RB_DEPTH_INFO`, `+0x24` `((width-1) << 18) | ((height-1) << 3)`, `+0x2C`
size.

## Runtime settings

Enabled by default in Vulkan (Native) mode (via `src/doax2_app.h` and the
launcher):

- `doax2_native_markers`: emit `DXNR` markers from the hooked guest D3D9 calls.
- `gpu_native_tiling`: **predicated tiling collapse.** A 1280x720 2x MSAA
  color+depth pass exceeds the Xbox 360's 10 MB EDRAM, so the game renders the
  main scene in two 640x720 tiles by replaying the command buffer section once
  per tile. With host Vulkan render targets there is no EDRAM cap: the first
  pass draws at full width (widened pitch, scissors, and resolves) and the
  second tile replay is skipped, roughly halving 3D draw counts.
- `gpu_native_clears`: **native clears.** Replaces guest `ClearF` draw-based
  clear rectangles with direct host render target clears when clearing 8-bit
  color and/or depth/stencil from the surface origin.
- `gpu_native_transfer_elision`: full-coverage opaque rectangle draws
  (estimated via `DrawExtentEstimator::EstimateVertexRectangle` and
  `draw_util::DrawWritesColorOpaquely`) cut covered regions out of EDRAM
  ownership transfers.
- `d3d12_doax2_incremental_resolve`: shared render-target cache flag (historical
  name kept for CLI/config compatibility) enabling incremental dirty-band
  resolves on the Vulkan native path.
- `gpu_force_1x_msaa` (launcher MSAA Mode "Off"): rewrites `RB_SURFACE_INFO` to
  single-sampled per draw while preserving guest clear sample counts so clear
  values still propagate cleanly. Requires `doax2_native_markers`.
- `gpu_native_marker_log`: diagnostic log of one frame's markers and register
  state every 5 seconds.

## Vulkan screen copies and Linux pipeline optimizations

Resolves that were nearly free on the Xbox 360 (EDRAM to memory) traditionally
required a dump, copy shader, texture upload, and buffer-to-image copy on PC.
On Vulkan:

- `vulkan_direct_texture_store`: uploads textures through a compute shader with
  a uint storage view (1/2/4/8/16 bytes per texel) instead of
  `vkCmdCopyBufferToImage`.
- `vulkan_direct_resolve_to_texture` / `vulkan_direct_depth_resolve_to_texture`:
  writes `k_8_8_8_8` (1x and 2x averaged) and `kD24S8 -> k_24_8` resolves
  directly from the host render target into the destination texture, bit-exact
  with the memory path.
- `vulkan_lazy_resolve_memory`: skips writing resolved pixels back to scaled
  resolve memory unless another consumer reads that range; later resolves to
  the same address mark overwritten texels dead instead of forcing write-back.
- **Base-address keyed readback buffers**: `VulkanCommandProcessor` keys
  `ReadbackResolve` double-buffers by resolve base address instead of
  `(address, dirty_length)` to avoid mid-frame allocation and `vkDeviceWaitIdle`
  stutters in menus and shops (such as the Sports Shop).
- **Dedicated present queue + timeline semaphores**: `VulkanPresenter` uses a
  second graphics/present queue when available (`family 0, queue 1`) with a
  timeline semaphore and strict `VK_PRESENT_MODE_FIFO_KHR`
  (`--vulkan_allow_present_mode_fifo_relaxed=false`,
  `--vulkan_allow_present_mode_immediate=false`) so swapchain presentation never
  blocks Xenos command submission.
- **Async occlusion queries**: occlusion query readbacks poll across
  submissions asynchronously instead of stalling the command processor thread.
- `vulkan_direct_resolve_verify`, `vulkan_doax2_resolve_census`: diagnostic
  flags for resolve verification.

## Mod Manager GPU hooks

When `--doax2_mods_enabled=true` (or `--doax2_mods_dump_textures=true`),
`src/doax2_mod_renderer.cpp` configures `rex::graphics::ModRendererRegistry`
inside `librexruntime.so`, which `librexgpu-xenos.so` consumes across the DSO
boundary with zero overhead when mods are disabled:

- **Async texture dumper & HD replacement (`mod_texture_io.{h,cpp}`, `texture_cache.{h,cpp}`)**:
  Hashes visible base-mip guest texels on CPU (`XXH3_64bits`), skips GPU-written
  render targets via `DescribeRangeOrigin`, writes dumps (`--doax2_mods_dump_format=png|dds`)
  on a background writer thread, and uploads background-decoded PNG/DDS/BCn
  replacements as `VK_IMAGE_VIEW_TYPE_2D_ARRAY` / `UNORM` images (preserving
  shader PWL gamma) with full mipmap sampler support and LRU VRAM eviction under
  `--doax2_mods_vram_budget_mb` (default `1024`).
- **Post-FX compute stack & material presets (`command_processor.{h,cpp}`, `hires_capture.cpp`)**:
  Compiles `shaders/postfx/*.glsl` via `glslang`, validates SPIR-V with
  `SpirvToolsContext`, dispatches enabled passes in `IssueSwap` (and on
  high-resolution photo captures when `--doax2_mods_postfx_in_photos=true`), and
  applies float4 `[[material_preset]]` constant overrides in `UpdateBindings`.
- **Guest SPIR-V cache isolation (`shader.{h,cpp}`, `pipeline_cache.cpp`)**:
  Optional per-draw `.spv` overrides in `shaders/guest/` bypass disk writes to
  `.xsh`, `.vk.xpso`, and `.vulkan_pipelines.bin` so vanilla shader caches stay
  uncontaminated.

See [ModManager.md](ModManager.md) for usage and shader contracts.

## Measured performance (Linux)

On CachyOS x86_64 with an NVIDIA RTX 5090 (Open Kernel Module, X11, strict
FIFO VSync) at both 1x (`1280x720`) and 4K fullscreen 4x (`5120x2880`), Vulkan
(Native) maintains a locked **60.0 FPS** across menu navigation, Sports Shop
entry/scrolling (with `hires_photos=true`), and Beach Volleyball rallies.
