# ADR-0004: Co-Located Core 60 FPS Hooks With Extracted Standalone Feature Modules

## Status

Accepted

## Context

`src/doax2_60fps.cpp` contains over 1,100 active `REX_HOOK_RAW` guest-function overrides, including macro-generated probe hooks (`DOAX2_NATIVE60_POS_PROBE`, `DOAX2_NATIVE60_RARE_AUDIO`, `DOAX2_NATIVE60_CHILD_PROBE`) and tightly coupled 60 Hz pacing, fiber, camera, slide, water, and volleyball hooks sharing internal timing state. Over time, unrelated features (high-resolution photos, casino/minigame payout multiplier, music volume bridge, boot FMV skip, gimbal quaternion fix, census, and retired Windows debug tools) also accumulated in the same translation unit.

## Decision

1. Delete all dead Windows/Android tooling and zero-caller legacy scanners from `src/doax2_60fps.cpp`.
2. Extract cleanly bounded, standalone non-pacing features into focused translation units with testable value-level interfaces:
   - `src/doax2_paths.h` (`doax2::ResolveInstallRootFrom`, `doax2::ResolvePhotoFolder`)
   - `src/doax2_hires_photos.cpp`
   - `src/doax2_money.{h,cpp}` (`doax2::SanitizeMoneyMultiplier`, payout/counter math)
   - `src/doax2_music_bridge.{h,cpp}` (`doax2::MusicVolumeBridge`)
   - `src/doax2_fmv_skip.{h,cpp}` (`doax2::BootAudioGuard` + boot FMV skip and post-skip audio stop hook)
   - `src/doax2_gimbal_fix.{h,cpp}` (`doax2::SnapGimbalQuaternion`)
   - `src/doax2_census.{h,cpp}`
3. Cover the extracted pure domain interfaces (`BootAudioGuard`, `MusicVolumeBridge`, `SnapGimbalQuaternion`, `Money`, `ResolveInstallRootFrom`, `ResolvePhotoFolder`) directly in `tests/doax2_core_logic_test.cpp` via CTest.
4. Deliberately keep the tightly coupled core 60 Hz pacing hooks co-located in `src/doax2_60fps.cpp`, and gate every refactor of hook translation units with an `nm -g --defined-only out/game/doax2` strong `T` `sub_82*` symbol parity diff to guarantee zero accidental hook dropouts.

## Consequences

- Standalone features have strict locality and fast unit test coverage (<5 ms in `ctest`) while `src/doax2_60fps.cpp` loses over 1,800 lines of unrelated code and Windows deadwood.
- Zero behavioral regressions across all 1,137 active guest hooks, verified mechanically via strong-symbol parity checks.
- Future contributors should avoid splitting tightly coupled minigame/pacing hooks out of `src/doax2_60fps.cpp` unless a genuinely self-contained domain seam and symbol-parity check exist.
