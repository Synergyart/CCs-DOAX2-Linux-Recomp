# ADR-0001: Linux-Only Native Vulkan Architecture and Unified SDK Patch

## Status

Accepted

## Context

DOAX2 Recomp originally carried Windows (Win32/D3D12/DXGI/WIC/XInput/WinHTTP/PowerShell) and experimental Android (Java/NDK/adrenotools) layers alongside two stacked SDK patches (`0001-doax2-runtime-changes.patch` and `0002-linux-native-support.patch`) totaling over 30,000 added lines across 139 files. Maintaining three divergent host platforms increased patch fragility, duplicated filesystem and presentation paths, and complicated verification.

At the same time, several symbols with historical Windows-flavored names or shared render-planning headers remain actively required on Linux:
- `d3d12_doax2_incremental_resolve` is read by the active Vulkan native render-target cache, `src/doax2_app.h`, and the launcher launch contract.
- The five shared render-planning headers (`include/rex/graphics/{frame_bank,render_composition_plan,render_operation_sequence,render_owner_lineage,render_region_versions}.h`) are exercised by active Linux host CTests.

## Decision

1. Target **x86_64 Linux with Vulkan 1.3** exclusively as the host platform. Remove all Windows-host and Android-host source files, presets, build scripts, and SDK hunks.
2. Replace the stacked patches with one unified, idempotent patch (`patches/rexglue-sdk/0001-doax2-linux-runtime.patch`) on top of pinned upstream `sdk/rexglue-sdk` commit `c94f5ebd`, cutting the SDK patch by more than 52% (~14.5k added lines across ~102 files).
3. Intentionally retain `d3d12_doax2_incremental_resolve` and the five `include/rex/graphics/{frame_bank,render_*}.h` headers because they serve active Linux Vulkan paths and host CTests.
4. Keep Xbox 360 guest/kernel concepts (such as guest D3D9 markers, `NetDll_WSAStartup`, and `X_INPUT_GAMEPAD`) untouched because they describe the recompiled Xbox 360 binary rather than the host OS.

## Consequences

- Clean, reproducible single-patch SDK setup (`./scripts/setup-sdk.sh`) with zero Windows/Android deadwood.
- Future audits must not blindly delete `d3d12_doax2_incremental_resolve` or the five `render_*` / `frame_bank` headers based on naming alone.
- Re-introducing another host platform in the future would require a fresh, explicit platform adapter rather than reviving deleted legacy code.
