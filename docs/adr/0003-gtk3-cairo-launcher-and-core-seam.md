# ADR-0003: GTK 3 + Cairo + Gamepad-Only SDL3 Launcher Behind a GUI-Free Core Seam

## Status

Accepted

## Context

The native Linux launcher (`CCs-DOAX2-Linux-Recomp-Launcher`) must render custom art, scaled 16:9 panels, photo examples, keyboard/controller remapping, and a full `ups.dat` Save Editor without initializing a Vulkan or OpenGL context in the launcher process, without conflicting with SDL3 video drivers, and without leaking GUI dependencies into configuration, save persistence, or launch-contract logic.

Previously, all launcher code lived in a single 2,848-line file with ~35 global variables, hand-rolled Vulkan ABI structs, a baked-in `--self-test` path inside the GUI binary, and zero CTest coverage.

## Decision

1. Render the launcher UI with **GTK 3 + Cairo + PangoCairo** on the CPU (zero Vulkan/OpenGL context created by the launcher) and initialize SDL3 strictly with `SDL_INIT_GAMEPAD` (never `SDL_INIT_VIDEO`) inside `InputController`.
2. Probe Vulkan GPUs via `dlopen("libvulkan.so.1")` using official `<vulkan/vulkan.h>` types under `#define VK_NO_PROTOTYPES` (zero link-time Vulkan dependency, zero hand-rolled ABI structs).
3. Split all non-GUI launcher logic (`src/launcher/{host,config,save_core}.cpp`) into a GUI-free static library **`doax2_launcher_core`** with two real adapters:
   - `doax2_public_launcher` (GTK3 desktop binary)
   - `doax2_launcher_core_test` (host CTest exercising INI round-trip under `LC_NUMERIC=es_AR.UTF-8`, legacy `renderer=1` migration, strict FIFO launch flags, non-reaping process probing, backup traversal, and `SaveDocument` repair/atomic-save at their real interfaces).
4. Keep every file under `src/launcher/` well below 1,000 lines, eliminate shared mutable state bags (`app_state.h`), and encapsulate Input and Save Editor interactions inside `InputController` and `SaveEditor`.
   - *Status note (v1.0.8)*: `src/launcher/save_editor_ui.cpp` grew past 1,000 lines (currently 1,551 lines) when the `VACATION` tab was added; all non-GUI vacation and minigame save logic remains isolated inside `doax2_launcher_core` (`src/launcher/save_core.{h,cpp}`).
5. Keep the launcher completely offline (no network client, no Windows `-win64.zip` updater page) with 5 main menu screens (`SETTINGS`, `PHOTO SETTINGS`, `GRAPHICS SETTINGS`, `INPUT`, `SAVE EDITOR`).

## Consequences

- Launcher business logic is tested automatically on every `ctest` run without requiring a display server or baking test code into the production binary.
- Zero GPU context contention between the launcher and `out/game/doax2`, and clean child reaping via GLib `g_child_watch_add` (never stolen by `waitpid()`).
- Future audits should not re-introduce GTK4/ImGui rewrites or pull GTK headers back into `doax2_launcher_core`.
