# ADR-0002: Dedicated Vulkan Present Queue (Queue 1) and Strict FIFO Mode 2

## Status

Accepted

## Context

On Linux X11 with NVIDIA GPUs (including RTX 50-series Blackwell on the Open Kernel Module), presenting swapchain images on the same Vulkan queue (`family 0, queue 0`) as the Xenos command processor caused severe frame-pacing stalls:
- `vkQueuePresentKHR` blocked queue 0 across up to 3 VBlanks (~50 ms) during heavy Sports Shop transitions and scrolling, stalling command processor submission behind presentation.
- Even after separating presentation onto a dedicated queue, `VK_PRESENT_MODE_FIFO_RELAXED_KHR` (mode 3) triggered 67-83 ms X11 present bursts during Beach Volleyball (`SCREEN 11`).
- Loose cross-queue lifetime fields scattered across `VulkanPresenter` created subtle resize eviction and teardown ordering hazards.

## Decision

1. When the selected Vulkan device exposes Vulkan 1.2 timeline semaphores and at least two graphics/present queues in the graphics family, `VulkanPresenter` binds `queue 1` exclusively for swapchain presentation and guest-output capture while `queue 0` remains dedicated to Xenos command submission.
2. Encapsulate all guest-output image pooling, dual timeline semaphores, RAII `ReadLease` tracking, resize eviction safety (`active_paint_count() == 0 && last_paint_timeline_value() <= paint_completed`), and mailbox-before-pool shutdown ordering inside `VulkanPresenter::GuestOutputSyncPool`, preserving automatic single-queue fallback for 1-queue GPUs (such as AMD/Intel configurations exposing a single graphics queue).
3. Enforce strict `VK_PRESENT_MODE_FIFO_KHR` (`presentation mode 2`) by defaulting both `--vulkan_allow_present_mode_immediate=false` and `--vulkan_allow_present_mode_fifo_relaxed=false` in `src/doax2_app.h` and `src/launcher/config.cpp`.

## Consequences

- Locked `60.0 FPS (300 frames / 5.00 s)` across 1x (`1280x720`), 4K fullscreen 4x (`5120x2880`) Sports Shop scrolling with `hires_photos=true`, and Beach Volleyball (`SCREEN 11`) on RTX 5090 X11.
- Clean survival of rapid live X11 window resizes and minimize/restore cycles with zero use-after-free or device-loss errors.
- GPUs without a second graphics queue continue functioning transparently on the single-queue path through the same `GuestOutputSyncPool` interface.
