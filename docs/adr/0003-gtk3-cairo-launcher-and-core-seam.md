# ADR-0003: GTK 3 + Cairo + Gamepad-Only SDL3 Launcher Behind a GUI-Free Core Seam

## Status

Accepted

## Context

The native Linux launcher (`CCs-DOAX2-Linux-Recomp-Launcher`) must render custom art, scaled 16:9 panels, photo examples, keyboard/controller remapping, and a full `ups.dat` Save Editor without initializing a Vulkan or OpenGL context in the launcher process, without conflicting with SDL3 video drivers, and without leaking GUI dependencies into configuration, save persistence, or launch-contract logic.

Previously, all launcher code lived in a single 2,848-line file with ~35 global variables, hand-rolled Vulkan ABI structs, a baked-in `--self-test` path inside the GUI binary, and zero CTest coverage.

## Decision

1. Render the launcher UI with **GTK 3 + Cairo + PangoCairo** on the CPU (zero Vulkan/OpenGL context created by the launcher, with demand-driven 60 Hz animations and `0%` idle CPU) and initialize SDL3 strictly with `SDL_INIT_GAMEPAD` (never `SDL_INIT_VIDEO`, with `SDL_HINT_NO_SIGNAL_HANDLERS=1` for clean `SIGTERM` shutdown) inside `InputController` for both button remapping and launcher menu navigation.
2. Probe Vulkan GPUs via `dlopen("libvulkan.so.1")` using official `<vulkan/vulkan.h>` types under `#define VK_NO_PROTOTYPES` (zero link-time Vulkan dependency, zero hand-rolled ABI structs).
3. Split all non-GUI launcher logic (`src/launcher/{host,config,save_core,mod_core}.cpp`, `src/doax2_afs_catalog.cpp`, and `src/doax2_girl_icons.cpp`) into a GUI-free static library **`doax2_launcher_core`** with two real adapters:
   - `doax2_public_launcher` (GTK3 desktop binary)
   - `doax2_launcher_core_test` (host CTest exercising INI round-trip under `LC_NUMERIC=es_AR.UTF-8`, legacy `renderer=1` migration, strict FIFO launch flags, non-reaping process probing, backup traversal, `SaveDocument` repair/atomic-save and Vacation presets, and `mod_core` discovery/validation at their real interfaces).
4. Keep launcher files modular, eliminate shared mutable state bags (`app_state.h`), and encapsulate Input, Save Editor, and Mod Manager interactions inside `InputController`, `SaveEditor`, and `ModManagerUi`.
   - *Status note (v1.1.3)*: As the `VACATION` Save Editor tab, Mod Manager, and Xbox 360 era Frutiger Aero glass redesign (live read-only vacation save portraits, 9 embedded per-girl backgrounds with lazy single-surface decoding, Morning/Evening/Night previews, demand-driven animations, and full keyboard/gamepad navigation) landed, `save_editor_ui.cpp`, `mod_core.cpp`, `draw.cpp`, and `main.cpp` grew above the original 1,000-line guideline; all non-GUI configuration, save persistence, mod discovery, AFS catalog, and `spr.afs` portrait decoding remain isolated inside `doax2_launcher_core` (`src/launcher/{host,config,save_core,mod_core}.cpp`, `src/doax2_afs_catalog.cpp`, `src/doax2_girl_icons.cpp`).
5. Keep the launcher completely offline (no network client, no Windows `-win64.zip` updater page) with 6 configuration screens (`GRAPHICS SETTINGS`, `SETTINGS`, `PHOTO SETTINGS`, `INPUT CONTROLS`, `SAVE EDITOR`, `MOD MANAGER`), `PLAY DOAX2` / `LAUNCH DOAX2`, live read-only vacation save integration, and full mouse/keyboard/SDL3 gamepad navigation.

## Consequences

- Launcher business logic is tested automatically on every `ctest` run without requiring a display server or baking test code into the production binary.
- Zero GPU context contention between the launcher and `out/game/doax2`, and clean child reaping via GLib `g_child_watch_add` (never stolen by `waitpid()`).
- Future audits should not re-introduce GTK4/ImGui rewrites or pull GTK headers back into `doax2_launcher_core`.
