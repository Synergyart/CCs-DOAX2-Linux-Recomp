// DOAX2 title-specific engine frame-rate unlock.

#include "generated/default/doax2_pch.h"
#include "doax2_render_history.h"
#include "doax2_render_packet.h"
#include "doax2_capture_summary.h"
#include "doax2_submission_packet.h"
#include "doax2_procedural_matrix.h"
#include "doax2_instance_evaluator.h"
#include "doax2_pass_trace.h"
#include "doax2_deformation_recipe.h"
#include "doax2_transient_registry.h"
#include "doax2_deformation_draw.h"
#include "doax2_fps_telemetry.h"
#include "doax2_native60_phase.h"
#include "doax2_native60_keyframe.h"
#include "doax2_native60_jetski.h"
#include "doax2_native60_volleyball_gameplay.h"
#include "doax2_native60_volleyball_fx.h"
#include "doax2_native60_tugofwar.h"
#include "doax2_native60_buttbattle.h"
#include "doax2_native60_poolhopping.h"
#include "doax2_native60_flags.h"
#include "doax2_native60_waterslide.h"
#include "doax2_d3d_trace.h"
#include "doax2_census.h"
#include "doax2_fmv_skip.h"
#include "doax2_music_bridge.h"

#include <algorithm>
#include <bit>
#include <cerrno>
#include <cstdio>
#include <string_view>
#include <fstream>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <array>
#include <atomic>
#include <thread>
#include <functional>
#include <limits>
#include <cstring>
#include <string>
#include <mutex>
#include <map>
#include <filesystem>
#include <tuple>
#include <set>
#include <sys/mman.h>
#include <unistd.h>
#if defined(__x86_64__)
#include <immintrin.h>
#endif
#include <vector>

#include <rex/audio/title_playlist_player.h>
#include <rex/cvar.h>
#include <rex/hook.h>
#include <rex/input/input.h>
#include <rex/input/input_system.h>
#include <rex/runtime.h>
#include <rex/logging.h>
#include <rex/system/kernel_state.h>
#include <rex/system/mmio_handler.h>
#include <rex/system/xmemory.h>

namespace {
std::atomic<uint64_t> doax2_engine_frame_count{0};
std::atomic<double> doax2_engine_fps{0.0};
std::atomic<uint32_t> native60_watched_manager{0};
}

double Doax2EngineFramesPerSecond() {
  return doax2_engine_fps.load(std::memory_order_relaxed);
}

uint64_t Doax2EngineFrameCount() {
  return doax2_engine_frame_count.load(std::memory_order_relaxed);
}

REXCVAR_DEFINE_BOOL(doax2_engine_60fps, false, "DOAX2",
                    "Enable legacy DOAX2 frame timing diagnostics")
    .lifecycle(rex::cvar::Lifecycle::kRequiresRestart);

REXCVAR_DEFINE_BOOL(doax2_native60_phase_half, false, "DOAX2",
                    "Experimental: halve verified procedural phase advances for a 60 Hz guest loop")
    .lifecycle(rex::cvar::Lifecycle::kRequiresRestart);

REXCVAR_DEFINE_BOOL(doax2_native60_keyframe_half, false, "DOAX2",
                    "Experimental: advance the verified integer keyframe step every other 60 Hz evaluation")
    .lifecycle(rex::cvar::Lifecycle::kRequiresRestart);

REXCVAR_DEFINE_BOOL(doax2_native60_scene_timeline_half, false, "DOAX2",
                    "Experimental: halve the verified per-call scene-object timeline increment at 60 Hz")
    .lifecycle(rex::cvar::Lifecycle::kRequiresRestart);

REXCVAR_DEFINE_BOOL(doax2_native60_scene_counters_half, false, "DOAX2",
                    "Experimental: advance verified scene-fiber counters every other 60 Hz call")
    .lifecycle(rex::cvar::Lifecycle::kRequiresRestart);

REXCVAR_DEFINE_BOOL(doax2_native60_mode3_gate_half, false, "DOAX2",
                    "Experimental: halve the verified mode-3 scene countdown decrement")
    .lifecycle(rex::cvar::Lifecycle::kRequiresRestart);

REXCVAR_DEFINE_BOOL(doax2_native60_preview_motion_half, false, "DOAX2",
                    "Experimental: halve verified title-preview motion-track phase and remaining-time steps")
    .lifecycle(rex::cvar::Lifecycle::kRequiresRestart);

REXCVAR_DEFINE_DOUBLE(doax2_native60_flags_cpu_strength, 1.0, "DOAX2",
                      "Beach Flags (60 Hz mode): scale of the CPU runner's per-update gauge gain (1 = original)")
    .lifecycle(rex::cvar::Lifecycle::kRequiresRestart);
REXCVAR_DEFINE_DOUBLE(doax2_volley_serve_press_delay, 0.0, "DOAX2",
                      "Volleyball, 60 FPS: serve-timer units (30 Hz frames) the player's serve "
                      "press reaches the grading later, as at 30 FPS; 0 = original timing");
REXCVAR_DEFINE_INT32(doax2_volley_spike_power_leniency, 0, "DOAX2",
                     "Volleyball, 60 FPS: power levels to add to a spike the player starts with A, "
                     "up to power 3 (the strong spike; power 4 is a steep smash that hits the net "
                     "from close range); 0 = original timing");
REXCVAR_DEFINE_INT32(doax2_native60_intro_bisect, 0, "DOAX2",
                     "Diagnostics: Niki Marina intro bisect - run one group of race-loop functions only on "
                     "alternate updates during the intro (1 jet update, 2 rider, 3 girl placement, "
                     "4 race management, 5 girls' character update)")
    .lifecycle(rex::cvar::Lifecycle::kRequiresRestart);
REXCVAR_DEFINE_BOOL(doax2_native60_anim_sweep, false, "DOAX2",
                    "Diagnostics: animation memory sweep during the Niki Marina intro")
    .lifecycle(rex::cvar::Lifecycle::kRequiresRestart);
REXCVAR_DEFINE_DOUBLE(doax2_native60_tick_scale, 1.0, "DOAX2",
                      "Experimental: multiply the title base game speed 83426298 (0.5 for a 60 Hz guest loop)")
    .lifecycle(rex::cvar::Lifecycle::kRequiresRestart);

REXCVAR_DEFINE_BOOL(doax2_native60_script_fibers_30hz, false, "DOAX2",
                    "With the base speed halved, resume scripted-sequence fibers every other update (system fibers 0/10/14/15 stay per frame)")
    .lifecycle(rex::cvar::Lifecycle::kRequiresRestart);

REXCVAR_DEFINE_DOUBLE(doax2_native60_menu_transition_scale, 2.0, "DOAX2",
                      "60 FPS: menu/UI transition durations are multiplied by this (2 = original timing)");
REXCVAR_DEFINE_DOUBLE(doax2_native60_menu_window_scale, 3.0, "DOAX2",
                      "60 FPS: menu window pop in/out durations are multiplied by this (2 = original timing)");
REXCVAR_DEFINE_DOUBLE(doax2_native60_menu_repeat_scale, 2.0, "DOAX2",
                      "60 FPS: held-direction menu auto-repeat delay/interval are multiplied by this (2 = original speed)");
REXCVAR_DEFINE_INT32(doax2_shadow_quality, 3, "DOAX2",
                     "Shadow map quality: 0 off (no caster draws), 1 low, 2 medium, 3 high");
REXCVAR_DEFINE_BOOL(doax2_surface_log, false, "DOAX2",
                    "Diagnostics: log D3D surface creation (sizes, callers)");
REXCVAR_DEFINE_BOOL(doax2_native60_dev_keys, false, "DOAX2",
                    "Experimental build: F7 smoothing modes without diagnostic logging");
REXCVAR_DEFINE_BOOL(doax2_native60_counter_scan, false, "DOAX2",
                    "Diagnostic: report static-data words that change by exactly +-1 per guest update")
    .lifecycle(rex::cvar::Lifecycle::kRequiresRestart);

REXCVAR_DEFINE_BOOL(doax2_native60_eval_probe, false, "DOAX2",
                    "Observe one recurring procedural instance output per guest frame")
    .lifecycle(rex::cvar::Lifecycle::kRequiresRestart);

REXCVAR_DEFINE_BOOL(doax2_render_queue_probe, false, "DOAX2",
                    "Observe CPU render queue callback identities without replay")
    .lifecycle(rex::cvar::Lifecycle::kRequiresRestart);

REXCVAR_DEFINE_BOOL(doax2_host_instance_test, false, "DOAX2",
                    "Use validated host matrices at one verified render stack call site (30 Hz)")
    .lifecycle(rex::cvar::Lifecycle::kRequiresRestart);

REXCVAR_DEFINE_BOOL(doax2_host_deformation_test, false, "DOAX2",
                    "Supply validated host deformation weights to one normal draw (30 Hz)")
    .lifecycle(rex::cvar::Lifecycle::kRequiresRestart);

REXCVAR_DEFINE_BOOL(doax2_time_source_probe, false, "DOAX2",
                    "Read-only census of title timing-source consumers")
    .lifecycle(rex::cvar::Lifecycle::kRequiresRestart);

// Fiber scheduler 8258CC00: 24 slots at 834A3258 (28 bytes: +0 flags,
// +4 wait, +8 fiber); 834A34F8 holds the slot currently running (-1 outside
// fibers). Scripts yield with wait 1 and count frames themselves, so their
// delays (minigame intros, READY/GO, lead-in shots) ran at double speed.
// Slots 0/10/14/15 are permanent system fibers (camera fiber is slot 10).
constexpr uint32_t kNative60FiberTable = 0x834A3258;
constexpr uint32_t kNative60FiberCurrent = 0x834A34F8;
inline bool Native60IsSystemFiberSlot(uint32_t slot) {
  return slot == 0 || slot == 10 || slot == 14 || slot == 15;
}
// Engine frame of the last update in which a minigame manager ran (jet ski
// 826496A0, Beach Flags 826ACB20, volleyball 82687C20). Script pacing is
// limited to minigames: pacing every script broke the pre-title FMV
// sequence, which waits on per-frame events (user report after log 196).
inline std::atomic<uint64_t> native60_minigame_frame{~0ull};
inline void Native60MarkMinigameUpdate() {
  native60_minigame_frame.store(Doax2EngineFrameCount(), std::memory_order_relaxed);
}
// Engine frame of the last jet-ski race manager (826496A0) update.
inline std::atomic<uint64_t> native60_jet_frame{~0ull};
inline bool Native60JetRaceActive() {
  const uint64_t last = native60_jet_frame.load(std::memory_order_relaxed);
  return last != ~0ull && Doax2EngineFrameCount() - last <= 2;
}
inline std::atomic<uint64_t> native60_volley_frame{~0ull};
inline bool Native60VolleyballActive(uint8_t* base) {
  const uint64_t last = native60_volley_frame.load(std::memory_order_relaxed);
  if (last != ~0ull && Doax2EngineFrameCount() - last <= 2) return true;
  return int8_t(REX_LOAD_U8(0x834BCFE0)) == 11;
}
inline std::atomic<uint64_t> native60_tug_frame{~0ull};
inline void Native60MarkTugOfWarFrame() {
  native60_tug_frame.store(Doax2EngineFrameCount(), std::memory_order_relaxed);
}
inline bool Native60TugOfWarActive(uint8_t* base) {
  if (REX_LOAD_U32(0x834204BC) == 0u || REX_LOAD_U32(0x833B7454) != 3u) return false;
  const uint64_t last = native60_tug_frame.load(std::memory_order_relaxed);
  return last != ~0ull && Doax2EngineFrameCount() - last <= 2u;
}
inline std::atomic<uint64_t> native60_butt_frame{~0ull};
inline void Native60MarkButtBattleFrame() {
  native60_butt_frame.store(Doax2EngineFrameCount(), std::memory_order_relaxed);
}
inline bool Native60ButtBattleActive(uint8_t* base) {
  if (REX_LOAD_U32(0x834204BCu) == 0u || REX_LOAD_U32(0x833B7454u) != 5u ||
      REX_LOAD_U32(0x83CAF200u) == 0u)
    return false;
  const uint64_t last = native60_butt_frame.load(std::memory_order_relaxed);
  return last != ~0ull && Doax2EngineFrameCount() - last <= 2u;
}
inline std::atomic<uint64_t> native60_poolhop_frame{~0ull};
inline void Native60MarkPoolHoppingFrame() {
  native60_poolhop_frame.store(Doax2EngineFrameCount(), std::memory_order_relaxed);
}
inline bool Native60PoolHoppingActive(uint8_t* base) {
  if (REX_LOAD_U32(0x834204BCu) == 0u || REX_LOAD_U32(0x833B7454u) != 2u ||
      REX_LOAD_U32(0x8395759Cu) == 0u)
    return false;
  const uint64_t last = native60_poolhop_frame.load(std::memory_order_relaxed);
  return last != ~0ull && Doax2EngineFrameCount() - last <= 2u;
}
inline std::atomic<uint64_t> native60_flags_frame{~0ull};
inline void Native60MarkBeachFlagsFrame() {
  native60_flags_frame.store(Doax2EngineFrameCount(), std::memory_order_relaxed);
}
inline bool Native60BeachFlagsActive(uint8_t* base) {
  if (REX_LOAD_U32(0x834204BCu) == 0u || REX_LOAD_U32(0x833B7454u) != 6u ||
      REX_LOAD_U32(doax2::kFlagsActiveFlagAddr) == 0u)
    return false;
  const uint64_t last = native60_flags_frame.load(std::memory_order_relaxed);
  return last != ~0ull && Doax2EngineFrameCount() - last <= 2u;
}
inline std::atomic<uint64_t> native60_slide_frame{~0ull};
inline void Native60MarkWaterSlideFrame() {
  native60_slide_frame.store(Doax2EngineFrameCount(), std::memory_order_relaxed);
}
inline bool Native60WaterSlideActive(uint8_t* base) {
  if (REX_LOAD_U32(doax2::kWaterSlideActiveFlagAddr) == 0u ||
      REX_LOAD_U32(doax2::kWaterSlideMinigameIdAddr) != doax2::kWaterSlideMinigameId)
    return false;
  const uint64_t last = native60_slide_frame.load(std::memory_order_relaxed);
  return last != ~0ull && Doax2EngineFrameCount() - last <= 2u;
}
inline bool Native60IntroBisectSkip(uint8_t* base, int group);
inline bool Native60ScriptFibersThrottled() {
  if (!REXCVAR_GET(doax2_native60_script_fibers_30hz) ||
      float(REXCVAR_GET(doax2_native60_tick_scale)) != 0.5f)
    return false;
  const uint64_t last = native60_minigame_frame.load(std::memory_order_relaxed);
  return last != ~0ull && Doax2EngineFrameCount() - last <= 2;
}
inline bool Native60InScriptFiber(uint8_t* base) {
  if (!Native60ScriptFibersThrottled()) return false;
  const int32_t slot = int32_t(REX_LOAD_U32(kNative60FiberCurrent));
  return slot >= 0 && slot < 24 && !Native60IsSystemFiberSlot(uint32_t(slot));
}
inline bool Native60VolleyScaled(uint8_t* base) {
  return float(REXCVAR_GET(doax2_native60_tick_scale)) == 0.5f &&
         !Native60InScriptFiber(base);
}
inline bool Native60VolleyCameraScaled(uint8_t* base) {
  return Native60VolleyScaled(base) &&
         (Native60VolleyballActive(base) || Native60TugOfWarActive(base) ||
          Native60ButtBattleActive(base) || Native60PoolHoppingActive(base) ||
          Native60BeachFlagsActive(base) || Native60WaterSlideActive(base));
}
inline bool Native60TugScaled(uint8_t* base) {
  return Native60VolleyScaled(base) && Native60TugOfWarActive(base);
}
inline bool Native60ButtBattleScaled(uint8_t* base) {
  return Native60VolleyScaled(base) && Native60ButtBattleActive(base);
}
inline bool Native60PoolHoppingScaled(uint8_t* base) {
  return Native60VolleyScaled(base) && Native60PoolHoppingActive(base);
}
inline bool Native60BeachFlagsScaled(uint8_t* base) {
  return Native60VolleyScaled(base) && Native60BeachFlagsActive(base);
}
inline bool Native60WaterSlideScaled(uint8_t* base) {
  return Native60VolleyScaled(base) && Native60WaterSlideActive(base);
}
inline bool Native60PoolsideScaled(uint8_t* base) {
  return Native60TugScaled(base) || Native60ButtBattleScaled(base) ||
         Native60PoolHoppingScaled(base) || Native60BeachFlagsScaled(base) ||
         Native60WaterSlideScaled(base);
}
// Diagnostic: log once which fiber slot a corrected function runs in.
inline void Native60NoteFiberContext(uint8_t* base, const char* site) {
  if (!REXCVAR_GET(doax2_native60_counter_scan)) return;
  static std::mutex mutex;
  static std::set<std::string> seen;
  std::lock_guard lock(mutex);
  if (!seen.insert(site).second) return;
  REXLOG_INFO("DOAX2 native60 fiber context: site={} slot={}", site,
              int32_t(REX_LOAD_U32(kNative60FiberCurrent)));
}

// Scene camera index (839BC0F0 + 968) change detector for probe wrappers.
inline uint32_t Native60SceneIndex(uint8_t* base) {
  return REX_LOAD_U32(0x839BC0F0 + 968);
}
inline void Native60SceneIndexCheck(uint8_t* base, const char* site,
                                    uint32_t before) {
  if (!REXCVAR_GET(doax2_native60_counter_scan)) return;
  const uint32_t after = Native60SceneIndex(base);
  if (after == before) return;
  static uint64_t lines = 0;
  if (++lines <= 2000)
    REXLOG_INFO("DOAX2 native60 scene index changed inside {}: {} -> {} "
                "engine_frame={}", site, before, after, Doax2EngineFrameCount());
}

struct Native60PhaseSnapshot {
  uint32_t manager = 0;
  uint32_t bits = 0;
};

Native60PhaseSnapshot SnapshotNative60Phase(uint8_t* base) {
  if (!REXCVAR_GET(doax2_native60_eval_probe)) return {};
  const uint32_t manager = native60_watched_manager.load(std::memory_order_relaxed);
  return manager ? Native60PhaseSnapshot{manager, REX_LOAD_U32(manager + 28)}
                 : Native60PhaseSnapshot{};
}

void ReportNative60PhaseBoundary(uint8_t* base, const char* boundary,
                                 Native60PhaseSnapshot before) {
  if (!before.manager) return;
  const uint32_t after = REX_LOAD_U32(before.manager + 28);
  if (after == before.bits) return;
  static std::atomic<uint64_t> changes{0};
  const uint64_t count = changes.fetch_add(1, std::memory_order_relaxed) + 1;
  if (count <= 24 || count % 512 == 0) {
    REXLOG_INFO("DOAX2 native60 phase boundary: site={} changes={} manager={:08X} "
                "before={} after={} engine_frame={}; read-only, may include "
                "concurrent guest writes",
                boundary, count, before.manager,
                std::bit_cast<float>(before.bits), std::bit_cast<float>(after),
                Doax2EngineFrameCount());
  }
}

void CorrectNative60PhaseField(uint8_t* base, const char* writer,
                               uint32_t phase_address, uint32_t before_bits) {
  if (!REXCVAR_GET(doax2_native60_phase_half)) return;
  const float before = std::bit_cast<float>(before_bits);
  const float native_after = std::bit_cast<float>(REX_LOAD_U32(phase_address));
  if (native_after == before) return;
  const float unit = std::bit_cast<float>(REX_LOAD_U32(0x82E2DD44));
  const auto corrected = doax2::HalfExpectedNativePhaseStep(
      before, native_after, unit);
  if (!corrected) {
    static std::atomic<uint64_t> rejected{0};
    const auto count = rejected.fetch_add(1, std::memory_order_relaxed) + 1;
    if (count <= 8 || count % 512 == 0)
      REXLOG_WARN("DOAX2 native60 phase correction skipped: writer={} "
                  "address={:08X} before={} after={} expected_unit={}",
                  writer, phase_address, before, native_after, unit);
    return;
  }
  REX_STORE_U32(phase_address, std::bit_cast<uint32_t>(*corrected));
  static std::atomic<uint64_t> corrected_calls{0};
  const auto count = corrected_calls.fetch_add(1, std::memory_order_relaxed) + 1;
  if (count <= 8 || count % 512 == 0)
    REXLOG_INFO("DOAX2 native60 phase correction: writer={} calls={} "
                "address={:08X} before={} native_after={} corrected_after={} "
                "unit={}; no global clock change",
                writer, count, phase_address, before, native_after,
                *corrected, unit);
}

struct Native60KeyframeSnapshot {
  uint32_t manager = 0;
  uint32_t record = 0;
  uint32_t phase_bits = 0;
  uint32_t subframe = 0;
  uint32_t integer_step = 0;
  uint32_t modulus = 0;
  uint32_t blend_bits = 0;
};

Native60KeyframeSnapshot SnapshotNative60Keyframe(uint8_t* base,
                                                  uint32_t manager) {
  if (!manager || !REXCVAR_GET(doax2_time_source_probe) ||
      !REX_LOAD_U32(manager + 24) || !REX_LOAD_U32(manager + 4))
    return {};
  const uint32_t table = REX_LOAD_U32(manager);
  if (!table || !REX_LOAD_U32(table + 4)) return {};
  const uint32_t record = REX_LOAD_U32(table);
  if (!record) return {};
  return {manager, record, REX_LOAD_U32(record),
          REX_LOAD_U32(record + 16), REX_LOAD_U32(manager + 16),
          REX_LOAD_U32(manager + 12), REX_LOAD_U32(record + 12)};
}

void ReportNative60Keyframe(uint8_t* base, Native60KeyframeSnapshot before) {
  if (!before.record) return;
  const uint32_t after_bits = REX_LOAD_U32(before.record);
  const uint32_t after_subframe = REX_LOAD_U32(before.record + 16);
  const float phase_before = std::bit_cast<float>(before.phase_bits);
  const float phase_after = std::bit_cast<float>(after_bits);
  static thread_local uint64_t samples = 0, phase_changes = 0,
                               subframe_changes = 0, blend_changes = 0;
  static thread_local double phase_total = 0.0;
  ++samples;
  phase_changes += after_bits != before.phase_bits;
  subframe_changes += after_subframe != before.subframe;
  blend_changes += REX_LOAD_U32(before.record + 12) != before.blend_bits;
  if (std::isfinite(phase_before) && std::isfinite(phase_after))
    phase_total += double(phase_after) - double(phase_before);
  if (samples == 1 || samples % 120 == 0)
    REXLOG_INFO("DOAX2 native60 keyframe record: samples={} manager={:08X} "
                "record={:08X} phase_before={} phase_after={} "
                "subframe_before={} subframe_after={} integer_step={} "
                "modulus={} changed_phase={} changed_subframe={} "
                "changed_blend={} phase_delta_total={}; observed only",
                samples, before.manager, before.record, phase_before,
                phase_after, before.subframe, after_subframe,
                before.integer_step, before.modulus, phase_changes,
                subframe_changes, blend_changes, phase_total);
}

struct Native60SchedulerSnapshot {
  std::array<uint32_t, 24> flags{};
  std::array<uint32_t, 24> waits{};
};

Native60SchedulerSnapshot SnapshotNative60Scheduler(uint8_t* base) {
  Native60SchedulerSnapshot snapshot;
  if (!REXCVAR_GET(doax2_time_source_probe)) return snapshot;
  for (uint32_t i = 0; i < 24; ++i) {
    constexpr uint32_t table = 0x834A3258;
    snapshot.flags[i] = REX_LOAD_U32(table + i * 28);
    snapshot.waits[i] = REX_LOAD_U32(table + i * 28 + 4);
  }
  return snapshot;
}

void ReportNative60Scheduler(uint8_t* base,
                             const Native60SchedulerSnapshot& before) {
  if (!REXCVAR_GET(doax2_time_source_probe)) return;
  uint32_t active = 0, waiting = 0, ready = 0, decremented = 0,
           resumed = 0;
  for (uint32_t i = 0; i < 24; ++i) {
    constexpr uint32_t table = 0x834A3258;
    const uint32_t flags = before.flags[i];
    if (!(flags & 1) || (flags & 2)) continue;
    ++active;
    waiting += static_cast<int32_t>(before.waits[i]) > 0;
    ready += static_cast<int32_t>(before.waits[i]) <= 0;
    const uint32_t after = REX_LOAD_U32(table + i * 28 + 4);
    if (static_cast<int32_t>(before.waits[i]) > 0 &&
        after + 1 == before.waits[i]) ++decremented;
    if (static_cast<int32_t>(before.waits[i]) > 0 && after == 0) ++resumed;
  }
  static thread_local uint64_t calls = 0, total_decrements = 0,
                               total_resumes = 0, active_calls = 0;
  ++calls;
  total_decrements += decremented;
  total_resumes += resumed;
  active_calls += active != 0;
  if (calls == 1 || calls % 120 == 0)
    REXLOG_INFO("DOAX2 native60 scheduler: calls={} active={} waiting={} ready={} "
                "decrements_total={} resumes_total={} active_calls={}; "
                "24-slot fiber table, read-only",
                calls, active, waiting, ready, total_decrements, total_resumes,
                active_calls);
}

struct Native60CameraSnapshot {
  uint64_t first = 0;
  uint64_t second = 0;
  uint32_t first_position_bits = 0;
};

Native60CameraSnapshot SnapshotNative60Camera(uint8_t* base) {
  if (!REXCVAR_GET(doax2_time_source_probe)) return {};
  auto hash_matrix = [base](uint32_t address) {
    uint64_t hash = 1469598103934665603ull;
    for (uint32_t i = 0; i < 16; ++i) {
      hash ^= REX_LOAD_U32(address + i * 4);
      hash *= 1099511628211ull;
    }
    return hash;
  };
  constexpr uint32_t first = 0x839BC1D0;
  constexpr uint32_t second = 0x839BC210;
  return {hash_matrix(first), hash_matrix(second), REX_LOAD_U32(first + 48)};
}

uint32_t Native60SelectedCameraObject(uint8_t* base) {
  // The camera corrections need the selected object independently of the
  // read-only probe; log 134 silently ran without them.
  if (!REXCVAR_GET(doax2_time_source_probe) &&
      !REXCVAR_GET(doax2_native60_scene_timeline_half) &&
      !REXCVAR_GET(doax2_native60_mode3_gate_half) &&
      !REXCVAR_GET(doax2_native60_preview_motion_half))
    return 0;
  constexpr uint32_t scene = 0x839BC0F0;
  const uint32_t index = REX_LOAD_U32(scene + 968);
  const uint32_t objects = REX_LOAD_U32(scene + 928);
  return objects && index < 8 ? objects + index * 4144 : 0;
}

bool IsNative60SceneObject(uint8_t* base, uint32_t object) {
  constexpr uint32_t scene = 0x839BC0F0;
  const uint32_t objects = REX_LOAD_U32(scene + 928);
  if (!object || !objects || object < objects) return false;
  const uint32_t offset = object - objects;
  return offset < 8 * 4144 && offset % 4144 == 0 &&
         REX_LOAD_U32(object + 3620) != 0;
}

struct Native60ObjectCameraSnapshot {
  uint64_t first = 0;
  uint64_t second = 0;
  uint64_t source = 0;
  uint64_t evaluated = 0;
  uint64_t auxiliary = 0;
  uint64_t camera_basis = 0;
  uint64_t camera_target = 0;
  uint32_t timeline = 0;
  std::array<uint32_t, 4> motion_inputs{};
};

Native60ObjectCameraSnapshot SnapshotNative60ObjectCamera(uint8_t* base,
                                                          uint32_t object) {
  if (!object) return {};
  auto hash_matrix = [base](uint32_t address) {
    uint64_t hash = 1469598103934665603ull;
    for (uint32_t i = 0; i < 16; ++i) {
      hash ^= REX_LOAD_U32(address + i * 4);
      hash *= 1099511628211ull;
    }
    return hash;
  };
  return {hash_matrix(object + 512), hash_matrix(object + 576),
          hash_matrix(object), hash_matrix(object + 192),
          hash_matrix(object + 704), hash_matrix(object + 448),
          hash_matrix(object + 2736),
          REX_LOAD_U32(object + 3540),
          {REX_LOAD_U32(object + 240), REX_LOAD_U32(object + 244),
           REX_LOAD_U32(object + 3564), REX_LOAD_U32(object + 3568)}};
}

void ReportNative60ObjectCamera(uint8_t* base, const char* boundary,
                                uint32_t object,
                                Native60ObjectCameraSnapshot before,
                                uint32_t site) {
  if (!object) return;
  const auto after = SnapshotNative60ObjectCamera(base, object);
  static thread_local std::array<uint64_t, 20> changes{};
  if (before.first == after.first && before.second == after.second &&
      before.source == after.source &&
      before.evaluated == after.evaluated &&
      before.auxiliary == after.auxiliary &&
      before.camera_basis == after.camera_basis &&
      before.camera_target == after.camera_target &&
      before.timeline == after.timeline &&
      before.motion_inputs == after.motion_inputs) return;
  const auto count = ++changes[site];
  if (count <= 4 || count % 120 == 0)
    REXLOG_INFO("DOAX2 native60 selected camera object: boundary={} "
                "changes={} object={:08X} matrix_a_changed={} "
                "matrix_b_changed={} source_changed={} evaluated_changed={} "
                "auxiliary_changed={} basis_changed={} target_changed={} "
                "timeline_before={} timeline_after={} "
                "motion_a_before={} motion_a_after={} motion_b_before={} "
                "motion_b_after={} blend_a_before={} blend_a_after={} "
                "blend_b_before={} blend_b_after={}; "
                "read-only",
                boundary, count, object, before.first != after.first,
                before.second != after.second,
                before.source != after.source,
                before.evaluated != after.evaluated,
                before.auxiliary != after.auxiliary,
                before.camera_basis != after.camera_basis,
                before.camera_target != after.camera_target,
                std::bit_cast<float>(before.timeline),
                std::bit_cast<float>(after.timeline),
                std::bit_cast<float>(before.motion_inputs[0]),
                std::bit_cast<float>(after.motion_inputs[0]),
                std::bit_cast<float>(before.motion_inputs[1]),
                std::bit_cast<float>(after.motion_inputs[1]),
                std::bit_cast<float>(before.motion_inputs[2]),
                std::bit_cast<float>(after.motion_inputs[2]),
                std::bit_cast<float>(before.motion_inputs[3]),
                std::bit_cast<float>(after.motion_inputs[3]));
}

void ReportNative60Camera(uint8_t* base, const char* boundary,
                          Native60CameraSnapshot before, uint32_t site) {
  if (!REXCVAR_GET(doax2_time_source_probe)) return;
  const auto after = SnapshotNative60Camera(base);
  struct Counters {
    uint64_t calls = 0, first_changes = 0, second_changes = 0;
  };
  static thread_local std::array<Counters, 16> counters;
  auto& c = counters[site];
  ++c.calls;
  c.first_changes += before.first != after.first;
  c.second_changes += before.second != after.second;
  if (c.calls == 1 || c.calls % 120 == 0)
    REXLOG_INFO("DOAX2 native60 camera source: boundary={} calls={} "
                "first_changes={} second_changes={} first_pos_before={} "
                "first_pos_after={}; two 64-byte inputs to 82740E08",
                boundary, c.calls, c.first_changes, c.second_changes,
                std::bit_cast<float>(before.first_position_bits),
                std::bit_cast<float>(after.first_position_bits));
}

class Native60KeyframeStepScope {
 public:
  Native60KeyframeStepScope(uint8_t* base, uint32_t manager)
      : base_(base), manager_(manager) {
    if (!manager || !REXCVAR_GET(doax2_native60_keyframe_half) ||
        !REX_LOAD_U32(manager + 24) || !REX_LOAD_U32(manager + 4) ||
        REX_LOAD_U32(manager + 16) != 1 || REX_LOAD_U32(manager + 12) < 2)
      return;
    const uint32_t table = REX_LOAD_U32(manager);
    if (!table || !REX_LOAD_U32(table + 4)) return;
    const uint32_t record = REX_LOAD_U32(table);
    if (!record) return;
    static thread_local doax2::Native60KeyframeCadence cadence;
    const auto step = cadence.Next(manager, record, 1);
    if (!step) return;
    if (*step == 0) {
      REX_STORE_U32(manager + 16, 0);
      restore_ = true;
    }
    static std::atomic<uint64_t> calls{0}, held{0};
    const uint64_t count = calls.fetch_add(1, std::memory_order_relaxed) + 1;
    if (restore_) held.fetch_add(1, std::memory_order_relaxed);
    if (count <= 8 || count % 120 == 0)
      REXLOG_INFO("DOAX2 native60 keyframe step: calls={} held={} manager={:08X} "
                  "record={:08X} effective_step={}; original evaluator still runs",
                  count, held.load(std::memory_order_relaxed), manager, record,
                  *step);
  }

  Native60KeyframeStepScope(const Native60KeyframeStepScope&) = delete;
  Native60KeyframeStepScope& operator=(const Native60KeyframeStepScope&) = delete;
  ~Native60KeyframeStepScope() { Restore(); }

  void Restore() {
    if (!restore_) return;
    auto* base = base_;
    const uint32_t current = REX_LOAD_U32(manager_ + 16);
    if (current == 0) {
      REX_STORE_U32(manager_ + 16, 1);
    } else {
      REXLOG_WARN("DOAX2 native60 keyframe step: manager {:08X} changed "
                  "inside original update to {}; leaving it unchanged",
                  manager_, current);
    }
    restore_ = false;
  }

 private:
  uint8_t* base_;
  uint32_t manager_;
  bool restore_ = false;
};

REX_EXTERN(__imp__sub_82631818);
REX_EXTERN(__imp__sub_82643028);
REX_EXTERN(__imp__sub_826A4E00);
REX_EXTERN(__imp__sub_826A4CF0);
REX_EXTERN(__imp__sub_826A4288);
REX_EXTERN(__imp__sub_825F83D0);
REX_EXTERN(__imp__sub_826A4800);
REX_EXTERN(__imp__sub_826A75A8);
REX_EXTERN(__imp__sub_826A7C70);
REX_EXTERN(__imp__sub_826A3550);
REX_EXTERN(__imp__sub_826A39D8);
REX_EXTERN(__imp__sub_826A69A8);
REX_EXTERN(__imp__sub_826A99C8);
REX_EXTERN(__imp__sub_825F4BD8);
REX_EXTERN(__imp__sub_8262B080);
REX_EXTERN(__imp__sub_826AA728);
REX_EXTERN(__imp__sub_82668EB0);
REX_EXTERN(__imp__sub_82431348);
REX_EXTERN(sub_82672C20);
REX_EXTERN(__imp__sub_82633FE0);
REX_EXTERN(__imp__sub_82630458);
REX_EXTERN(__imp__sub_825153A0);
REX_EXTERN(__imp__sub_8262C8C0);
REX_EXTERN(__imp__sub_82513930);
REX_EXTERN(__imp__sub_82640B70);
REX_EXTERN(__imp__sub_826572A0);
REX_EXTERN(__imp__sub_82659568);
REX_EXTERN(__imp__sub_82657020);
REX_EXTERN(__imp__sub_82657B60);
REX_EXTERN(__imp__sub_82631908);
REX_EXTERN(__imp__sub_827571F8);
REX_EXTERN(__imp__sub_8275A800);
REX_EXTERN(__imp__sub_8275BDD0);
REX_EXTERN(__imp__sub_8275AAB0);
REX_EXTERN(__imp__sub_8275AB70);
REX_EXTERN(__imp__sub_825ABAE0);
REX_EXTERN(__imp__sub_825AC548);
REX_EXTERN(__imp__sub_825B0E70);
REX_EXTERN(__imp__sub_825AF158);

namespace {

doax2::CaptureSummary<256> capture_summary;
doax2::CaptureSummary<128> shader_input_summary;
doax2::CaptureSummary<256> geometry_input_summary;
thread_local uint32_t shader_input_parent = 0;
thread_local doax2::TransientRegistry<1024> transient_registry;
thread_local doax2::DeformationDrawPacket deformation_draw;
thread_local uint64_t deformation_draw_prepared = 0, deformation_draw_skipped = 0;
thread_local uint64_t deformation_draw_checked = 0, deformation_draw_mismatch = 0, deformation_draw_incomplete = 0;
thread_local uint64_t deformation_draw_supplied = 0, deformation_changed_words = 0;
struct DeformationDrawScope {
  doax2::DeformationDrawPacket previous = deformation_draw;
  DeformationDrawScope() { deformation_draw = {}; }
  ~DeformationDrawScope() { deformation_draw = previous; }
};
thread_local uint64_t transient_created = 0, transient_rejected = 0;
thread_local uint64_t transient_matched = 0, transient_missing = 0, transient_retired = 0;
struct ShaderInputScope {
  uint32_t previous = shader_input_parent;
  explicit ShaderInputScope(uint32_t parent) { shader_input_parent = parent; }
  ~ShaderInputScope() { shader_input_parent = previous; }
};
std::atomic<uint64_t> capture_epoch{0};

enum class TimeProbeSite : size_t {
  kAnimationKeyframe,
  kProceduralPhase,
  kCameraSceneTransform,
  kEffectOscillator,
  kSpringPhysics,
  kGameplayCountdowns,
  kCameraPublish,
  kCount,
};
std::array<std::atomic<uint64_t>, size_t(TimeProbeSite::kCount)> time_probe_calls{};
std::array<std::atomic<uint32_t>, size_t(TimeProbeSite::kCount)> time_probe_callers{};
void ObserveTimeProbe(TimeProbeSite site, const PPCContext& ctx) {
  if (!REXCVAR_GET(doax2_time_source_probe)) return;
  time_probe_calls[size_t(site)].fetch_add(1, std::memory_order_relaxed);
  time_probe_callers[size_t(site)].store(static_cast<uint32_t>(ctx.lr),
                                         std::memory_order_relaxed);
}
thread_local uint32_t capture_parent = 0;
thread_local doax2::SubmissionPacket<512> hierarchy_packet;
thread_local doax2::PassTrace<128> pass_trace;
void RecordPassCall(uint32_t function, PPCContext& ctx) {
  pass_trace.Add(function, static_cast<uint32_t>(ctx.lr), ctx.r3.u32, ctx.r4.u32, ctx.r5.u32,
                 {ctx.r6.u32, ctx.r7.u32, ctx.r8.u32, ctx.r9.u32, ctx.r10.u32});
}
struct CaptureParentScope {
  uint32_t previous;
  explicit CaptureParentScope(uint32_t parent) : previous(capture_parent) { capture_parent = parent; }
  ~CaptureParentScope() { capture_parent = previous; }
};

void CaptureEdge(uint32_t function, uint32_t caller, uint32_t parent,
                 uint32_t a0, uint32_t a1, uint32_t a2, uint32_t result) {
  static thread_local const uint64_t thread_tag = std::hash<std::thread::id>{}(std::this_thread::get_id());
  capture_summary.Observe({function, caller, parent, thread_tag,
      capture_epoch.load(std::memory_order_relaxed), a0, a1, a2, result});
}

void ReportCapture() {
  REXLOG_INFO("DOAX2 host deformation consumption: enabled {}, supplied {}, differing words {}; same-phase normal draws only; cache restored, simulation untouched",
      REXCVAR_GET(doax2_host_deformation_test), deformation_draw_supplied, deformation_changed_words);
  REXLOG_INFO("DOAX2 deformation draw check: prepared {}, skipped {}, checked {}, mismatches {}, incomplete {}; current allocation only, all five bindings required; comparison gates optional same-phase consumption; no replay",
      deformation_draw_prepared, deformation_draw_skipped, deformation_draw_checked,
      deformation_draw_mismatch, deformation_draw_incomplete);
  REXLOG_INFO("DOAX2 transient ownership: created {}, rejected {}, matched wrappers {}, missing wrappers {}, retirements {}; same-thread allocation tickets only, not persistent model generations",
      transient_created, transient_rejected, transient_matched, transient_missing, transient_retired);
  const auto geometry = geometry_input_summary.Read();
  REXLOG_INFO("DOAX2 geometry input coverage: events {}, edges {}/256, dropped {}; observed renderer thread only; slot-keyed inputs, not pose identity",
              geometry.events, geometry.size, geometry.dropped);
  for (size_t i = 0; i < geometry.size; ++i) {
    const auto& entry = geometry.entries[i];
    const auto& e = entry.last;
    REXLOG_INFO("DOAX2 geometry input edge: fn {:08X}, caller {:08X}, slot {}, thread {:016X}, calls {}, args {:08X} {:08X} {:08X}; constant: count/source/device; stream: buffer/device/unused",
                e.function, e.caller, e.parent, e.thread, entry.calls, e.a0, e.a1, e.a2);
  }
  const auto inputs = shader_input_summary.Read();
  REXLOG_INFO("DOAX2 shader input provenance: events {}, edges {}/128, dropped {}; parent is callback or draw wrapper; numeric source labels only, not bone classification",
              inputs.events, inputs.size, inputs.dropped);
  for (size_t i = 0; i < inputs.size; ++i) {
    const auto& entry = inputs.entries[i];
    const auto& e = entry.last;
    REXLOG_INFO("DOAX2 shader input edge: fn {:08X}, caller {:08X}, parent {:08X}, thread {:016X}, calls {}, args {:08X} {:08X} {:08X}; uploads: start/count/source; wrapper: object/payload/material",
                e.function, e.caller, e.parent, e.thread, entry.calls, e.a0, e.a1, e.a2);
  }
  const auto data = capture_summary.Read(); // Release lock before logging.
  REXLOG_INFO("DOAX2 combined capture: epoch {}, events {}, edges {}/256, dropped {}; thread tags are host hashes; epochs observational, not worker synchronization",
              capture_epoch.load(), data.events, data.size, data.dropped);
  for (size_t i = 0; i < data.size; ++i) {
    const auto& entry = data.entries[i];
    const auto& e = entry.last;
    REXLOG_INFO("DOAX2 capture edge: fn {:08X}, caller {:08X}, parent {:08X}, thread {:016X}, calls {}, epochs {}-{}, args {:08X} {:08X} {:08X}, result {:08X}",
                e.function, e.caller, e.parent, e.thread, entry.calls,
                entry.first_epoch, e.epoch, e.a0, e.a1, e.a2, e.result);
  }
}

// Per-thread capture intentionally excludes worker callbacks outside the root
// scope. This is not a complete scene snapshot or an interpolation permission.
thread_local doax2::RenderHistory<2048> render_history;

// Read-only equivalence check for the two statically classified uploaders.
// No pointers are retained beyond the original call; no resource is replayed.
// Nonstandard count getters and oversized/invalid layouts fail closed.
struct InstanceUploadCheck {
  std::array<doax2::MatrixBits, 128> packed{};
  uint32_t owner = 0, destination = 0, count = 0;
  uint32_t caller = 0, getter = 0;
  const char* skip = "none";
};

InstanceUploadCheck CaptureInstanceUpload(PPCContext& ctx, uint8_t* base, bool ring) {
  InstanceUploadCheck check;
  check.owner = ctx.r3.u32;
  check.caller = static_cast<uint32_t>(ctx.lr);
  const uint32_t owner = check.owner;
  const uint32_t capacity = REX_LOAD_U32(owner + 4);
  if (!capacity) { check.skip = "empty capacity"; return check; }
  const uint32_t kind = REX_LOAD_U32(owner + (ring ? 20 : 16));
  if (kind > 2 && kind != 6) { check.skip = "non-matrix kind"; return check; }
  const uint32_t table = REX_LOAD_U32(owner);
  const uint32_t getter = REX_LOAD_U32(table + 40);
  check.getter = getter;
  if (getter != (ring ? 0x825D9FC8u : 0x825AD898u)) {
    check.skip = "unclassified count getter"; return check;
  }
  const uint32_t slot = REX_LOAD_U32(owner + (ring ? 28 : 48));
  // The known double/triple-buffer layouts have two/three count slots.
  if (slot >= (ring ? 3u : 2u)) { check.skip = "slot out of range"; return check; }
  const uint32_t count = REX_LOAD_U32(owner + (ring ? 188 : 132) + slot * 4);
  if (!count) { check.skip = "empty count"; return check; }
  if (count > capacity || count > check.packed.size()) {
    check.skip = "count exceeds capacity or verifier limit"; return check;
  }
  const uint32_t source = REX_LOAD_U32(owner + 8);
  const uint32_t scalars = REX_LOAD_U32(owner + 12);
  const uint32_t destination = REX_LOAD_U32(owner + (ring ? 68 : 36) + slot * 4);
  const auto fits = [](uint32_t at, uint32_t bytes) {
    return at && at <= UINT32_MAX - bytes;
  };
  if (!fits(source, count * 64) || !fits(destination, count * 64) ||
      (scalars && !fits(scalars, count * 4))) {
    check.skip = "invalid address range"; return check;
  }
  for (uint32_t i = 0; i < count; ++i) {
    doax2::MatrixBits input;
    for (uint32_t j = 0; j < 16; ++j) input[j] = REX_LOAD_U32(source + i * 64 + j * 4);
    const uint32_t scalar = scalars ? REX_LOAD_U32(scalars + i * 4) : 0x3f800000;
    check.packed[i] = doax2::PackRenderInstance(input, scalar);
  }
  check.destination = destination;
  check.count = count;
  return check;
}

void VerifyInstanceUpload(PPCContext& ctx, uint8_t* base,
                          const InstanceUploadCheck& check, bool ring) {
  struct Totals { uint64_t calls = 0, skipped = 0, records = 0, mismatches = 0; };
  static thread_local std::array<Totals, 2> totals{};
  auto& total = totals[ring ? 1 : 0];
  ++total.calls;
  if (!check.count) ++total.skipped;
  uint32_t mismatches = 0;
  for (uint32_t i = 0; i < check.count; ++i) {
    bool differs = false;
    for (uint32_t j = 0; j < 16; ++j)
      differs |= check.packed[i][j] != REX_LOAD_U32(check.destination + i * 64 + j * 4);
    mismatches += differs;
  }
  total.records += check.count;
  total.mismatches += mismatches;
  CaptureEdge(ring ? 0x825AC548u : 0x825ABAE0u, check.caller, capture_parent,
              check.owner, check.destination, check.count, mismatches);
  if (total.calls == 1 || total.calls % 120 == 0 || (mismatches && total.mismatches == mismatches)) {
    REXLOG_INFO("DOAX2 instance pack check: uploader {:08X}, calls {}, skipped {}, checked records {}, mismatched records {}; latest owner {:08X}, caller {:08X}, getter {:08X}, count {}, skip {}; host comparison only",
                ring ? 0x825AC548u : 0x825ABAE0u, total.calls, total.skipped,
                total.records, total.mismatches, check.owner, check.caller,
                check.getter, check.count, check.skip);
  }
}

void ObserveInlineMatrices(PPCContext& ctx, uint8_t* base, uint32_t count) {
  if (!render_history.active()) return;
  const uint32_t object = ctx.r3.u32;
  const uint32_t type = REX_LOAD_U32(object);
  for (uint32_t n = 0; n < count; ++n) {
    const uint32_t source = object + 16 + n * 64;
    doax2::MatrixBits values;
    for (uint32_t i = 0; i < 16; ++i) values[i] = REX_LOAD_U32(source + i * 4);
    render_history.Observe({object, type, source, 0, n + 3}, values);
  }
}

// Bounded observations of proven renderer inputs, never replacement guest data.
void ObserveRenderType(PPCContext& ctx, uint8_t* base, uint32_t object, bool delegate = false) {
  const uint32_t table = REX_LOAD_U32(object);
  static thread_local std::array<uint32_t, 128> seen{};
  static thread_local size_t count = 0;
  for (size_t i = 0; i < count; ++i) if (seen[i] == table) return;
  if (count == seen.size()) return;
  seen[count++] = table;
  REXLOG_INFO("DOAX2 render type: object {:08X}, vtable {:08X}, slots4-32 {:08X} {:08X} {:08X} {:08X} {:08X} {:08X} {:08X} {:08X}",
              object, table, REX_LOAD_U32(table + 4), REX_LOAD_U32(table + 8),
              REX_LOAD_U32(table + 12), REX_LOAD_U32(table + 16),
              REX_LOAD_U32(table + 20), delegate ? 0 : REX_LOAD_U32(table + 24),
              delegate ? 0 : REX_LOAD_U32(table + 28), delegate ? 0 : REX_LOAD_U32(table + 32));
}
}  // namespace

REX_HOOK_RAW(sub_825B0E70) {
  if (!REXCVAR_GET(doax2_render_queue_probe)) {
    __imp__sub_825B0E70(ctx, base);
    return;
  }
  const uint32_t destination = ctx.r3.u32;
  const uint32_t parameters = ctx.r4.u32;
  const uint32_t caller = static_cast<uint32_t>(ctx.lr);
  const float phase = static_cast<float>(ctx.f1.f64);
  std::array<float, 4> p;
  for (uint32_t i = 0; i < 4; ++i)
    p[i] = std::bit_cast<float>(REX_LOAD_U32(parameters + 12 + i * 4));
  std::array<float, 16> expected;
  const bool supported = doax2::EvaluateProceduralMatrix(phase, p, expected);
  __imp__sub_825B0E70(ctx, base);
  static thread_local uint64_t calls = 0, checked = 0, skipped = 0, mismatched = 0;
  static thread_local float max_error = 0;
  ++calls;
  bool mismatch = false;
  if (!supported) ++skipped;
  else {
    ++checked;
    for (uint32_t i = 0; i < 16; ++i) {
      const float actual = std::bit_cast<float>(REX_LOAD_U32(destination + i * 4));
      const float error = std::abs(actual - expected[i]);
      if (std::isfinite(error) && error > max_error) max_error = error;
      mismatch |= !std::isfinite(actual) || error > 1e-5f * (1.0f + std::abs(actual));
    }
    if (mismatch) ++mismatched;
  }
  if (calls == 1 || calls % 4096 == 0 || (mismatch && mismatched == 1)) {
    REXLOG_INFO("DOAX2 procedural matrix check: calls {}, checked {}, skipped {}, mismatched {}, max finite abs error {}; caller {:08X}, parameters {:08X}, phase {}; tolerance 1e-5*(1+abs(actual)); comparison only",
                calls, checked, skipped, mismatched, max_error, caller, parameters, phase);
  }
}

REX_HOOK_RAW(sub_825AF158) {
  if (!REXCVAR_GET(doax2_render_queue_probe)) {
    const bool native60_probe = REXCVAR_GET(doax2_native60_eval_probe);
    const uint32_t output = ctx.r3.u32;
    const uint32_t manager = ctx.r4.u32;
    const uint32_t index = ctx.r5.u32;
    __imp__sub_825AF158(ctx, base);
    if (native60_probe) {
      // Follow one recurring manager/index on this worker. A changed matrix
      // proves this evaluator produced a new visual input, not that a whole
      // completed game image was distinct. The separate final-swap capture
      // supplies the image-level proof.
      static thread_local uint32_t selected_manager = 0;
      static thread_local uint32_t selected_index = 0;
      static thread_local uint64_t previous_frame = UINT64_MAX;
      static thread_local uint64_t previous_hash = 0;
      static thread_local uint64_t samples = 0, changed = 0;
      static thread_local float previous_phase = 0.0f;
      static thread_local double phase_advance = 0.0;
      static thread_local auto window_start = std::chrono::steady_clock::now();
      if (!selected_manager && REX_LOAD_U32(manager + 48) != 0) {
        selected_manager = manager;
        selected_index = index;
        uint32_t empty = 0;
        native60_watched_manager.compare_exchange_strong(
            empty, manager, std::memory_order_relaxed);
        const uint32_t vtable = REX_LOAD_U32(manager);
        REXLOG_INFO("DOAX2 native60 evaluator selected: manager={:08X} "
                    "index={} vtable={:08X} advance_12={:08X} active={}; "
                    "address is a sample label, not lifetime identity",
                    manager, index, vtable, REX_LOAD_U32(vtable + 12),
                    REX_LOAD_U32(manager + 48));
      }
      const uint64_t frame = Doax2EngineFrameCount();
      if (manager == selected_manager && index == selected_index &&
          frame != previous_frame) {
        uint64_t hash = 14695981039346656037ull;
        for (uint32_t i = 0; i < 16; ++i) {
          hash ^= REX_LOAD_U32(output + i * 4);
          hash *= 1099511628211ull;
        }
        const float phase = std::bit_cast<float>(REX_LOAD_U32(manager + 28));
        if (samples) {
          changed += hash != previous_hash;
          phase_advance += double(phase) - double(previous_phase);
        }
        ++samples;
        previous_frame = frame;
        previous_hash = hash;
        previous_phase = phase;
        if (samples % 120 == 0) {
          const uint32_t previous_watch = native60_watched_manager.exchange(
              selected_manager, std::memory_order_relaxed);
          if (previous_watch != selected_manager) {
            REXLOG_INFO("DOAX2 native60 phase watch selected recurring manager "
                        "{:08X} (previous {:08X}); read-only",
                        selected_manager, previous_watch);
          }
          const auto now = std::chrono::steady_clock::now();
          const double seconds = std::chrono::duration<double>(now - window_start).count();
          REXLOG_INFO("DOAX2 native60 evaluator: manager={:08X} index={} "
                      "sampled_frames={} changed_matrices={} phase_advance={} "
                      "elapsed_s={:.3f}; one render input only",
                      manager, index, samples, changed, phase_advance, seconds);
          window_start = now;
        }
      }
    }
    return;
  }
  const uint32_t output = ctx.r3.u32, manager = ctx.r4.u32, index = ctx.r5.u32;
  const uint32_t entry_stack = ctx.r1.u32;
  const uint32_t caller = static_cast<uint32_t>(ctx.lr);
  const uint32_t parameters = REX_LOAD_U32(manager + 24);
  // Original PPC address arithmetic wraps at 32 bits; only read its 64-byte
  // matrix input, not the rest of the 96-byte record.
  const uint32_t source = REX_LOAD_U32(manager + 8) + index * 96u;
  doax2::FloatMatrix basis, expected;
  std::array<float, 4> p;
  for (uint32_t i = 0; i < 16; ++i) basis[i] = std::bit_cast<float>(REX_LOAD_U32(source + i * 4));
  for (uint32_t i = 0; i < 4; ++i) p[i] = std::bit_cast<float>(REX_LOAD_U32(parameters + 12 + i * 4));
  const float phase = std::bit_cast<float>(REX_LOAD_U32(manager + 28));
  const float stride = std::bit_cast<float>(REX_LOAD_U32(parameters + 28));
  const bool supported = doax2::EvaluateInstanceMatrix(basis, phase, stride, index, p, expected);
  __imp__sub_825AF158(ctx, base);
  static thread_local uint64_t calls = 0, checked = 0, skipped = 0, mismatched = 0;
  static thread_local float max_error = 0;
  ++calls;
  bool mismatch = false;
  if (!supported) ++skipped;
  else {
    ++checked;
    for (uint32_t i = 0; i < 16; ++i) {
      const float actual = std::bit_cast<float>(REX_LOAD_U32(output + i * 4));
      const float error = std::abs(actual - expected[i]);
      if (std::isfinite(error) && error > max_error) max_error = error;
      mismatch |= !std::isfinite(actual) || error > 1e-4f * (1.0f + std::abs(actual));
    }
    if (mismatch) ++mismatched;
  }
  static thread_local uint64_t substituted = 0, retained = 0;
  const bool replacement_requested = REXCVAR_GET(doax2_host_instance_test);
  const bool replace = replacement_requested &&
      doax2::CanSubstituteInstance(caller, capture_parent, entry_stack, output, supported, mismatch);
  if (replace) {
    // Only caller-owned stack output; never write the live source matrix or
    // phase. Original execution preserves PPC register/FP side effects.
    for (uint32_t i = 0; i < 16; ++i)
      REX_STORE_U32(output + i * 4, std::bit_cast<uint32_t>(expected[i]));
    ++substituted;
  } else if (replacement_requested) ++retained;
  if (calls == 1 || calls % 4096 == 0 || (mismatch && mismatched == 1) || (replace && substituted == 1)) {
    REXLOG_INFO("DOAX2 instance evaluator check: calls {}, checked {}, skipped {}, mismatched {}, max finite abs error {}; caller {:08X}, manager {:08X}, source {:08X}, index {}; tolerance 1e-4*(1+abs(actual))",
                calls, checked, skipped, mismatched, max_error, caller, manager, source, index);
    REXLOG_INFO("DOAX2 host instance test: enabled {}, substituted {}, retained {}, latest stack-site eligible {}; original simulation cadence; no extra frame",
                replacement_requested, substituted, retained, replace);
  }
}

// Register-only observations: unknown guest layouts are never walked here.
// Producer scopes link indirect append/upload calls to their enclosing caller.
// Writer probe scope for functions that already have their own hooks (the
// DOAX2_NATIVE60_POS_PROBE wrappers cover the rest); defined with the probes.
struct Native60WriterProbeState {
  std::array<uint32_t, 12> pos{};
  std::array<uint32_t, 64> cam{};
  std::array<uint32_t, 16> watch{};
  int depth = 0;
  bool active = false;
};
Native60WriterProbeState Native60WriterProbeBegin(uint8_t* base);
void Native60WriterProbeEnd(uint8_t* base, const char* name, const Native60WriterProbeState& state);
struct Native60WriterProbeScope {
  uint8_t* base;
  const char* name;
  Native60WriterProbeState state;
  Native60WriterProbeScope(uint8_t* b, const char* n)
      : base(b), name(n), state(Native60WriterProbeBegin(b)) {}
  ~Native60WriterProbeScope() { Native60WriterProbeEnd(base, name, state); }
};

#define DOAX2_CAPTURE_PRODUCER(name, address) \
  REX_EXTERN(__imp__##name); \
  REX_HOOK_RAW(name) { \
    if constexpr (address == 0x825A4550) \
      ObserveTimeProbe(TimeProbeSite::kAnimationKeyframe, ctx); \
    const auto native60_keyframe_before = SnapshotNative60Keyframe( \
        base, address == 0x825A4550 ? ctx.r3.u32 : 0); \
    const auto native60_phase_before = SnapshotNative60Phase(base); \
    Native60KeyframeStepScope keyframe_step( \
        base, address == 0x825A4550 ? ctx.r3.u32 : 0); \
    if (!REXCVAR_GET(doax2_render_queue_probe)) { \
      __imp__##name(ctx, base); \
      keyframe_step.Restore(); \
      ReportNative60Keyframe(base, native60_keyframe_before); \
      ReportNative60PhaseBoundary(base, #name, native60_phase_before); \
      return; \
    } \
    const uint32_t caller = static_cast<uint32_t>(ctx.lr); \
    const uint32_t a0 = ctx.r3.u32, a1 = ctx.r4.u32, a2 = ctx.r5.u32; \
    const uint32_t parent = capture_parent; \
    CaptureParentScope scope(address); \
    __imp__##name(ctx, base); \
    keyframe_step.Restore(); \
    ReportNative60Keyframe(base, native60_keyframe_before); \
    ReportNative60PhaseBoundary(base, #name, native60_phase_before); \
    CaptureEdge(address, caller, parent, a0, a1, a2, ctx.r3.u32); \
  }

#define DOAX2_CAPTURE_LEAF(name, address) \
  REX_EXTERN(__imp__##name); \
  REX_HOOK_RAW(name) { \
    if (!REXCVAR_GET(doax2_render_queue_probe)) { __imp__##name(ctx, base); return; } \
    const uint32_t caller = static_cast<uint32_t>(ctx.lr); \
    const uint32_t a0 = ctx.r3.u32, a1 = ctx.r4.u32, a2 = ctx.r5.u32; \
    __imp__##name(ctx, base); \
    CaptureEdge(address, caller, capture_parent, a0, a1, a2, ctx.r3.u32); \
  }

DOAX2_CAPTURE_PRODUCER(sub_825A4550, 0x825A4550)
DOAX2_CAPTURE_PRODUCER(sub_825B0050, 0x825B0050)
DOAX2_CAPTURE_PRODUCER(sub_825F3110, 0x825F3110)
DOAX2_CAPTURE_LEAF(sub_825AD8F0, 0x825AD8F0)
DOAX2_CAPTURE_LEAF(sub_825DA020, 0x825DA020)
DOAX2_CAPTURE_LEAF(sub_82551240, 0x82551240)
DOAX2_CAPTURE_LEAF(sub_82551528, 0x82551528)
#undef DOAX2_CAPTURE_PRODUCER
#undef DOAX2_CAPTURE_LEAF

// Read-only representative timing consumers. Static tracing establishes that
// 825A4550/825B0028/825E04C8/82605298 read the common float at 82E2DD44.
// 825B7C08 instead performs a spring-like fixed-step update, and 8265E7B8
// decrements integer gameplay counters. Only the explicitly opt-in phase
// correction hook below changes behavior.
#define DOAX2_TIME_PROBE_HOOK(name, site) \
  REX_EXTERN(__imp__##name); \
  REX_HOOK_RAW(name) { \
    Native60WriterProbeScope native60_probe_scope(base, #name); \
    ObserveTimeProbe(TimeProbeSite::site, ctx); \
    const auto native60_phase_before = SnapshotNative60Phase(base); \
    const uint32_t native60_index_before = Native60SceneIndex(base); \
    __imp__##name(ctx, base); \
    Native60SceneIndexCheck(base, #name, native60_index_before); \
    ReportNative60PhaseBoundary(base, #name, native60_phase_before); \
  }
// 825ACE88 dispatches virtual +12 on each 200-byte manager in its list.
// Observe whether this producer is actually reached before attributing the
// evaluator's changing phase to 825B0028. This probe never edits guest state.
REX_EXTERN(__imp__sub_825ACE88);
REX_HOOK_RAW(sub_825ACE88) {
  if (REXCVAR_GET(doax2_native60_eval_probe)) {
    static thread_local uint64_t calls = 0;
    ++calls;
    if (calls == 1 || calls % 512 == 0) {
      const uint32_t list = ctx.r3.u32;
      const uint32_t count = REX_LOAD_U32(list + 4);
      const uint32_t first = count ? REX_LOAD_U32(list) : 0;
      const uint32_t vtable = first ? REX_LOAD_U32(first) : 0;
      const uint32_t target = vtable ? REX_LOAD_U32(vtable + 12) : 0;
      REXLOG_INFO("DOAX2 native60 phase dispatcher: calls={} caller={:08X} "
                  "list={:08X} count={} first={:08X} virtual_12={:08X}",
                  calls, static_cast<uint32_t>(ctx.lr), list, count, first,
                  target);
    }
  }
  __imp__sub_825ACE88(ctx, base);
}
// 825AE0E8 also adds the shared scalar to object+28, but unlike 825B0028
// it does not check object+48. Observe its live object identity and call rate
// before deciding whether either writer is appropriate for a timing fix.
REX_EXTERN(__imp__sub_825AE0E8);
REX_HOOK_RAW(sub_825AE0E8) {
  const bool probe_enabled = REXCVAR_GET(doax2_native60_eval_probe);
  const uint32_t object = ctx.r3.u32;
  const uint32_t caller = static_cast<uint32_t>(ctx.lr);
  const float before = probe_enabled
      ? std::bit_cast<float>(REX_LOAD_U32(object + 28)) : 0.0f;
  __imp__sub_825AE0E8(ctx, base);
  if (probe_enabled) {
    static thread_local uint64_t calls = 0;
    ++calls;
    if (calls == 1 || calls % 512 == 0) {
      const float after = std::bit_cast<float>(REX_LOAD_U32(object + 28));
      REXLOG_INFO("DOAX2 native60 alternate phase writer: calls={} "
                  "caller={:08X} object={:08X} before={} after={} vtable={:08X}",
                  calls, caller, object, before, after, REX_LOAD_U32(object));
    }
  }
}
REX_EXTERN(__imp__sub_825B0028);
REX_HOOK_RAW(sub_825B0028) {
  ObserveTimeProbe(TimeProbeSite::kProceduralPhase, ctx);
  const bool correction_enabled = REXCVAR_GET(doax2_native60_phase_half);
  const bool probe_enabled = REXCVAR_GET(doax2_native60_eval_probe);
  if (!correction_enabled && !probe_enabled) {
    __imp__sub_825B0028(ctx, base);
    return;
  }

  // This title function has one persistent write: when manager+48 is active,
  // it adds the shared per-tick scalar to manager+28. Run the original first
  // to preserve its PPC context effects, then correct only that phase write.
  // No global delta, gameplay clock, or other instance is changed here.
  const uint32_t manager = ctx.r3.u32;
  const uint32_t caller = static_cast<uint32_t>(ctx.lr);
  const bool active = REX_LOAD_U32(manager + 48) != 0;
  const float before = std::bit_cast<float>(REX_LOAD_U32(manager + 28));
  __imp__sub_825B0028(ctx, base);
  const float native_after = std::bit_cast<float>(REX_LOAD_U32(manager + 28));
  if (probe_enabled) {
    static thread_local uint64_t observed_calls = 0;
    ++observed_calls;
    if (observed_calls == 1 || observed_calls % 512 == 0) {
      REXLOG_INFO("DOAX2 native60 phase writer: calls={} caller={:08X} "
                  "manager={:08X} active={} before={} after={}; original call",
                  observed_calls, caller, manager, active, before, native_after);
    }
  }
  if (!correction_enabled) return;
  if (!active) return;

  const auto corrected_value = doax2::HalfNativePhaseStep(before, native_after);
  if (!corrected_value) {
    REXLOG_WARN("DOAX2 native60 phase correction skipped: nonfinite manager {:08X}",
                manager);
    return;
  }
  const float native_step = native_after - before;
  const float corrected = *corrected_value;
  REX_STORE_U32(manager + 28, std::bit_cast<uint32_t>(corrected));
  ctx.f0.f64 = double(corrected);

  static thread_local uint64_t corrected_calls = 0;
  static thread_local double native_step_total = 0.0;
  static thread_local double corrected_step_total = 0.0;
  ++corrected_calls;
  native_step_total += double(native_step);
  corrected_step_total += double(corrected - before);
  if (corrected_calls == 1 || corrected_calls % 512 == 0) {
    REXLOG_INFO(
        "DOAX2 native60 procedural phase: corrected_calls={} manager={:08X} "
        "last_before={} native_after={} corrected_after={} "
        "mean_native_step={} mean_corrected_step={}; only manager+28 altered",
        corrected_calls, manager, before, native_after, corrected,
        native_step_total / double(corrected_calls),
        corrected_step_total / double(corrected_calls));
  }
}
DOAX2_TIME_PROBE_HOOK(sub_825E04C8, kCameraSceneTransform)
DOAX2_TIME_PROBE_HOOK(sub_82605298, kEffectOscillator)
DOAX2_TIME_PROBE_HOOK(sub_825B7C08, kSpringPhysics)
DOAX2_TIME_PROBE_HOOK(sub_8265E7B8, kGameplayCountdowns)
DOAX2_TIME_PROBE_HOOK(sub_82740E08, kCameraPublish)
#undef DOAX2_TIME_PROBE_HOOK

// Game-wide step: 8250A568 publishes 833B84CC = base (83426298) * modifier
// (834262A4) when either changes, and 825C19C8 copies it into 82E2DD44.
// The base is written only by init 8250A118; the modifier carries the
// title's own pause/slow-motion. Scaling the base therefore halves every
// step consumer through the game's own formula while keeping pause intact.
constexpr uint32_t kNative60BaseSpeed = 0x83426298;
constexpr uint32_t kNative60SpeedModifier = 0x834262A4;
constexpr uint32_t kNative60GameStep = 0x833B84CC;
constexpr uint32_t kNative60TickUnit = 0x82E2DD44;

float Native60LoadFloat(uint8_t* base, uint32_t address) {
  return std::bit_cast<float>(REX_LOAD_U32(address));
}

REX_EXTERN(__imp__sub_8250A118);
REX_HOOK_RAW(sub_8250A118) {
  __imp__sub_8250A118(ctx, base);
  const float scale = float(REXCVAR_GET(doax2_native60_tick_scale));
  if (scale == 1.0f || !std::isfinite(scale) || scale <= 0) return;
  const float native_base = Native60LoadFloat(base, kNative60BaseSpeed);
  // The cached copy at 834262A0 still holds the native base, so the next
  // 8250A568 call observes a change and republishes the game step.
  REX_STORE_U32(kNative60BaseSpeed, std::bit_cast<uint32_t>(native_base * scale));
  static std::atomic<uint64_t> inits{0};
  REXLOG_INFO("DOAX2 native60 base speed ACTIVE: init={} native_base={} "
              "scaled_base={} modifier={}; game recomputes its own step",
              inits.fetch_add(1) + 1, native_base, native_base * scale,
              Native60LoadFloat(base, kNative60SpeedModifier));
}

// Camera tracks and the mode-3 gate size their sample tables/durations from
// the game step (600 entries at step 0.5 versus 300 at 1.0) and then also
// advance by the step, which double-compensates to half speed (logs 140/141).
// Present the unscaled step only for the duration of those calls so they
// advance one 60 Hz table entry per update.
class Native60UnscaledStep {
 public:
  explicit Native60UnscaledStep(uint8_t* guest_base) : base(guest_base) {
    const float scale = float(REXCVAR_GET(doax2_native60_tick_scale));
    if (scale == 1.0f || !std::isfinite(scale) || scale <= 0) return;
    // 82424558 reaches 82421CF8 through 82421680; only the outermost
    // scope rewrites the step.
    if (depth_++ != 0) { nested_ = true; return; }
    scaled_bits_ = REX_LOAD_U32(kNative60GameStep);
    unscaled_bits_ = std::bit_cast<uint32_t>(
        std::bit_cast<float>(scaled_bits_) / scale);
    REX_STORE_U32(kNative60GameStep, unscaled_bits_);
    active_ = true;
  }
  ~Native60UnscaledStep() {
    if (nested_ || active_) --depth_;
    // Leave any value the guest itself published during the call.
    if (active_ && REX_LOAD_U32(kNative60GameStep) == unscaled_bits_)
      REX_STORE_U32(kNative60GameStep, scaled_bits_);
  }

 private:
  static inline thread_local int depth_ = 0;
  uint8_t* base;
  bool active_ = false, nested_ = false;
  uint32_t scaled_bits_ = 0, unscaled_bits_ = 0;
};

// Logs selected camera object / mode changes with wall time so 30 Hz and
// scaled 60 Hz runs of the same scene can be compared shot by shot.
void ReportNative60CameraState(uint8_t* base) {
  if (!REXCVAR_GET(doax2_engine_60fps)) return;
  constexpr uint32_t scene = 0x839BC0F0;
  const uint32_t index = REX_LOAD_U32(scene + 968);
  const uint32_t objects = REX_LOAD_U32(scene + 928);
  const uint32_t object = objects && index < 8 ? objects + index * 4144 : 0;
  const uint32_t mode = object ? REX_LOAD_U32(object + 3580) : 0;
  static uint32_t last_index = ~0u, last_mode = ~0u, last_objects = ~0u;
  static uint64_t updates = 0, transitions = 0;
  static const auto start = std::chrono::steady_clock::now();
  ++updates;
  static double next_sample = 0;
  const double now_seconds = std::chrono::duration<double>(
      std::chrono::steady_clock::now() - start).count();
  if (object && now_seconds >= next_sample) {
    next_sample = now_seconds + 0.5;
    constexpr uint32_t camera = 0x839BC1D0;
    REXLOG_INFO("DOAX2 native60 camera sample: t={:.3f}s update={} mode={} "
                "gate={} timer={} trackA={}/{} trackB={}/{} cam=({:.3f},{:.3f},{:.3f})",
                now_seconds, updates, mode,
                Native60LoadFloat(base, object + 1940),
                Native60LoadFloat(base, object + 1944),
                Native60LoadFloat(base, object + 832 + 128),
                Native60LoadFloat(base, object + 832 + 136),
                Native60LoadFloat(base, object + 1024 + 128),
                Native60LoadFloat(base, object + 1024 + 136),
                Native60LoadFloat(base, camera + 48),
                Native60LoadFloat(base, camera + 52),
                Native60LoadFloat(base, camera + 56));
  }
  if (index == last_index && mode == last_mode && objects == last_objects) return;
  last_index = index;
  last_mode = mode;
  last_objects = objects;
  if (++transitions > 400) return;
  const double seconds = std::chrono::duration<double>(
      std::chrono::steady_clock::now() - start).count();
  REXLOG_INFO("DOAX2 native60 camera state: t={:.3f}s update={} index={} "
              "objects={:08X} mode={} gate={} step={}",
              seconds, updates, index, objects, mode,
              object ? Native60LoadFloat(base, object + 1940) : 0.0f,
              Native60LoadFloat(base, kNative60GameStep));
}

REXCVAR_DEFINE_STRING(doax2_spike_trace, "", "DOAX2",
                      "Diagnostic: during relax scenes, log these guest floats every update "
                      "(\"ADDR:WORDS,ADDR:WORDS\", hex address)")
    .lifecycle(rex::cvar::Lifecycle::kRequiresRestart);

void TraceSpikes(uint8_t* base) {
  static std::vector<std::pair<uint32_t, uint32_t>> ranges;
  static bool parsed = false;
  if (!parsed) {
    parsed = true;
    const std::string spec = REXCVAR_GET(doax2_spike_trace);
    size_t pos = 0;
    while (pos < spec.size()) {
      const size_t end = std::min(spec.find(',', pos), spec.size());
      const std::string item = spec.substr(pos, end - pos);
      const size_t colon = item.find(':');
      if (colon != std::string::npos)
        ranges.push_back({uint32_t(std::stoul(item.substr(0, colon), nullptr, 16)),
                          uint32_t(std::stoul(item.substr(colon + 1)))});
      pos = end + 1;
    }
  }
  const int8_t screen = int8_t(REX_LOAD_U8(0x834BCFE0));
  // Relax (7): every update; other screens: once per second.
  static uint64_t ticks = 0;
  if (ranges.empty() || (screen != 7 && ++ticks % 60 != 0)) return;
  static uint64_t lines = 0;
  if (++lines > 4000) return;
  std::string text;
  for (const auto& [guest, words] : ranges) {
    text += fmt::format(" [{:08X}]", guest);
    for (uint32_t i = 0; i < words; ++i)
      text += screen == 7 ? fmt::format(" {:.4f}", std::bit_cast<float>(REX_LOAD_U32(guest + i * 4)))
                          : fmt::format(" {:X}", REX_LOAD_U32(guest + i * 4));
  }
  REXLOG_INFO("DOAX2 spike trace: frame={} screen={}{}", Doax2EngineFrameCount(), screen, text);
}

REXCVAR_DEFINE_INT32(doax2_girl_probe, -2, "DOAX2",
                     "Diagnostic: -1 log the game state fields 82E225E4/82E225E8 (+7500/+7504 of 82E20798) "
                     "once per second; >= 0 also write that value to +7504")
    .lifecycle(rex::cvar::Lifecycle::kRequiresRestart);
void GirlProbe(uint8_t* base) {
  const int32_t mode = REXCVAR_GET(doax2_girl_probe);
  if (mode == -2) return;
  static uint64_t n = 0;
  if (mode == -3) {  // hires capture self-test: save the newest capture every 5 s
    if (++n % 300 == 280) {
      static int32_t arm = 5000;
      rex::cvar::SetFlagByName("hires_resolve_capture_arm", std::to_string(++arm));
    }
    if (n % 300 == 0) {
      static int request = 0;
      std::error_code test_ec;
      std::filesystem::create_directories("photos/test", test_ec);
      rex::cvar::SetFlagByName("hires_resolve_capture_path", fmt::format("photos/test/frame_{}.png", n / 300));
      rex::cvar::SetFlagByName("hires_resolve_capture_request", std::to_string(++request));
    }
    return;
  }
  if (mode >= 0) REX_STORE_U32(0x82E225E8, uint32_t(mode));
  if (++n % 60 == 0)
    REXLOG_INFO("DOAX2 girl probe: +7500={} +7504={} screen={}", int32_t(REX_LOAD_U32(0x82E225E4)),
                int32_t(REX_LOAD_U32(0x82E225E8)), int32_t(int8_t(REX_LOAD_U8(0x834BCFE0))));
}

// Per-update counter finder. With the base speed scaled, step-driven timers
// move by +-0.5 per update; anything still moving by exactly +-1 per update
// (integer or float) is a fixed-step counter that runs at double speed.
// Segments split on camera mode/object changes; each segment reports its
// consistent +-1 words.
void ScanNative60Counters(uint8_t* base, uint32_t mode, uint32_t index) {
  if (!REXCVAR_GET(doax2_native60_counter_scan)) return;
  // 83300000-83CFFFFF: includes the player-state table 833B8520 and the
  // Butt Battle state 83CAF200 (outside the earlier 834-839 range).
  constexpr uint32_t kStart = 0x83300000, kWords = 0xA00000 / 4;
  static std::vector<uint32_t> previous(kWords), current(kWords);
  static std::vector<uint16_t> int_hits(kWords), float_hits(kWords),
      half_hits(kWords), unit_hits(kWords), change_count(kWords);
  static std::vector<uint8_t> unit_kind(kWords);
  // Alternation finder (Beach Flags hitch): words that change on exactly
  // every other update produce 30 Hz motion even though the loop is 60 Hz.
  static std::vector<uint8_t> changed_last(kWords);
  static std::vector<uint16_t> alternations(kWords);
  static bool primed = false;
  static uint32_t seg_mode = ~0u, seg_index = ~0u, seg_updates = 0, segments = 0;
  static double seg_start = 0;
  static const auto start = std::chrono::steady_clock::now();
  const double now = std::chrono::duration<double>(
      std::chrono::steady_clock::now() - start).count();
  std::memcpy(current.data(), base + kStart, kWords * 4);
  auto report = [&] {
    if (seg_updates < 45 || ++segments > 300) return;
    uint32_t lines = 0;
    const uint32_t need = seg_updates * 4 / 5;
    for (uint32_t i = 0; i < kWords && lines < 160; ++i) {
      const bool is_int = int_hits[i] >= need, is_float = float_hits[i] >= need;
      if (!is_int && !is_float) continue;
      const uint32_t value = std::byteswap(current[i]);
      REXLOG_INFO("DOAX2 native60 counter: seg={} t={:.1f}-{:.1f}s mode={} "
                  "index={} updates={} addr={:08X} kind={} hits={} half={} "
                  "value={}",
                  segments, seg_start, now, seg_mode, seg_index, seg_updates,
                  kStart + i * 4, is_int ? "int" : "float",
                  is_int ? int_hits[i] : float_hits[i], half_hits[i],
                  is_int ? std::to_string(int32_t(value))
                         : std::to_string(std::bit_cast<float>(value)));
      ++lines;
    }
    // Short or sub-word counters: every change is an exact one-step tick of
    // an 8/16/32-bit field or a float, and there were at least 12 ticks.
    static const char* kinds[] = {"none", "u32", "hi16", "byte2", "byte0",
                                  "float"};
    uint32_t short_lines = 0;
    for (uint32_t i = 0; i < kWords && short_lines < 200; ++i) {
      if (change_count[i] < 12 || unit_hits[i] * 10 < change_count[i] * 9)
        continue;
      if (int_hits[i] >= need || float_hits[i] >= need) continue;
      const uint32_t value = std::byteswap(current[i]);
      REXLOG_INFO("DOAX2 native60 short counter: seg={} t={:.1f}-{:.1f}s "
                  "mode={} index={} updates={} addr={:08X} kind={} ticks={} "
                  "changes={} raw={:08X}",
                  segments, seg_start, now, seg_mode, seg_index, seg_updates,
                  kStart + i * 4, kinds[unit_kind[i] < 6 ? unit_kind[i] : 0],
                  unit_hits[i], change_count[i], value);
      ++short_lines;
    }
    // Non-counter values (not unit ticks) changing on ~half the updates in
    // strict alternation, grouped into address ranges.
    uint32_t alt_lines = 0, range_start = 0, range_count = 0, range_first = 0;
    auto flush_range = [&](uint32_t end) {
      if (range_count && alt_lines < 40) {
        const uint32_t value = std::byteswap(current[range_first]);
        REXLOG_INFO("DOAX2 native60 alternating: seg={} t={:.1f}-{:.1f}s "
                    "mode={} index={} updates={} range={:08X}-{:08X} words={} "
                    "changes={} alternations={} first_float={}",
                    segments, seg_start, now, seg_mode, seg_index, seg_updates,
                    kStart + range_start * 4, kStart + end * 4, range_count,
                    change_count[range_first], alternations[range_first],
                    std::bit_cast<float>(value));
        ++alt_lines;
      }
      range_count = 0;
    };
    uint32_t range_last = 0;
    for (uint32_t i = 0; i < kWords; ++i) {
      const bool alt = change_count[i] * 20 >= seg_updates * 7 &&
                       change_count[i] * 20 <= seg_updates * 13 &&
                       alternations[i] * 5 >= seg_updates * 4 &&
                       unit_hits[i] * 2 < change_count[i];
      if (range_count && i - range_last > 3) {
        flush_range(range_last + 1);
      }
      if (!alt) continue;
      if (!range_count) { range_start = i; range_first = i; }
      ++range_count;
      range_last = i;
    }
    flush_range(range_last + 1);
  };
  if (mode != seg_mode || index != seg_index || seg_updates >= 600) {
    report();
    std::fill(int_hits.begin(), int_hits.end(), 0);
    std::fill(float_hits.begin(), float_hits.end(), 0);
    std::fill(half_hits.begin(), half_hits.end(), 0);
    std::fill(unit_hits.begin(), unit_hits.end(), 0);
    std::fill(change_count.begin(), change_count.end(), 0);
    std::fill(alternations.begin(), alternations.end(), 0);
    seg_mode = mode;
    seg_index = index;
    seg_updates = 0;
    seg_start = now;
  }
  if (primed) {
    ++seg_updates;
    for (uint32_t i = 0; i < kWords; ++i) {
      const uint8_t changed = current[i] != previous[i];
      if (changed != changed_last[i] && alternations[i] < 0xFFFF) ++alternations[i];
      changed_last[i] = changed;
      if (!changed) continue;
      const uint32_t now_value = std::byteswap(current[i]);
      const uint32_t old_value = std::byteswap(previous[i]);
      const int32_t int_delta = int32_t(now_value - old_value);
      if (int_delta == 1 || int_delta == -1) ++int_hits[i];
      const float delta = std::bit_cast<float>(now_value) -
                          std::bit_cast<float>(old_value);
      if (delta == 1.0f || delta == -1.0f) ++float_hits[i];
      else if (delta == 0.5f || delta == -0.5f) ++half_hits[i];
      if (change_count[i] < 0xFFFF) ++change_count[i];
      const uint32_t diff = now_value - old_value;
      uint8_t kind = 0;
      if (diff == 1u || diff == 0xFFFFFFFFu) kind = 1;
      else if (diff == 0x10000u || diff == 0xFFFF0000u) kind = 2;
      else if (diff == 0x100u || diff == 0xFFFFFF00u) kind = 3;
      else if (diff == 0x1000000u || diff == 0xFF000000u) kind = 4;
      else if (delta == 1.0f || delta == -1.0f) kind = 5;
      if (kind && unit_hits[i] < 0xFFFF) {
        ++unit_hits[i];
        unit_kind[i] = kind;
      }
    }
  }
  primed = true;
  previous.swap(current);
}

// Jet-ski (and related water) physics use a hard-coded integration step of
// 1/120 s at 823EC120 (read by 82634EB0/82635BD8/82643028 and the jet-ski
// camera 8242D1B8; 82583B90/825851B0 were idle in the tested modes) instead
// of the game step, so the whole race ran at double speed at 60 Hz (census
// log 189). With the base speed scaled, halve that constant in place.
void ApplyNative60PhysicsStep(uint8_t* base) {
  struct PhysicsConst {
    uint32_t address;
    float original;
    const char* label;
  };
  static constexpr std::array<PhysicsConst, 2> kConsts = {{
      {0x823EC120u, 1.0f / 120.0f, "step"},
      {0x823EC498u, 1.0f / 240.0f, "half-step"},
  }};
  const float scale = float(REXCVAR_GET(doax2_native60_tick_scale));
  static bool failed = false;
  if (failed) return;
  const uintptr_t page_size = uintptr_t(sysconf(_SC_PAGESIZE));
  for (const auto& entry : kConsts) {
    const float current = Native60LoadFloat(base, entry.address);
    const auto target = doax2::ResolveNative60PhysicsStepTarget(current, entry.original, scale);
    if (!target) continue;
    void* page = reinterpret_cast<void*>(uintptr_t(base + entry.address) & ~(page_size - 1));
    if (mprotect(page, page_size, PROT_READ | PROT_WRITE) != 0) {
      failed = true;
      REXLOG_INFO("DOAX2 native60 physics {}: mprotect failed ({}: {})",
                  entry.label, errno, std::strerror(errno));
      return;
    }
    REX_STORE_U32(entry.address, std::bit_cast<uint32_t>(*target));
    REXLOG_INFO("DOAX2 native60 physics {} scaled: {} -> {}", entry.label, current,
                Native60LoadFloat(base, entry.address));
  }
}

// Diagnostic: confirm the jet-ski racer physics runs outside script fibers
// (the halved physics step assumes one call per 60 Hz update).
REX_EXTERN(__imp__sub_82634EB0);
REX_HOOK_RAW(sub_82634EB0) {
  Native60NoteFiberContext(base, "82634EB0 jet physics");
  if (Native60InScriptFiber(base)) {
    static uint64_t warnings = 0;
    if (++warnings <= 4)
      REXLOG_INFO("DOAX2 native60 WARNING: jet physics inside a throttled "
                  "script fiber; physics would run at half speed");
  }
  __imp__sub_82634EB0(ctx, base);
}

void ReportNative60HitWindows(uint8_t* base);
void ReportNative60StaticRegions(uint8_t* base);

// Jet race intro pacing, applied once per update after the game step:
// - the 16 bob/sway records 834237A8 + 680k: +4 is an integer angle
//   (0..359, random start, 82506C60 feeds it to a sine) advancing 1 per
//   update at both rates (counter census, logs 291/292), so the jets'
//   handlebar sway ran twice as fast; hold alternate +1 steps during the
//   jet race.
void ApplyNative60JetIntroPacing(uint8_t* base) {
  if (float(REXCVAR_GET(doax2_native60_tick_scale)) != 0.5f || !Native60JetRaceActive()) return;
  // Camera object 0 +1940 counts down 1 per update during the intro
  // fly-over (420 -> 209 over the 7 s intro at 30 Hz): halve 1-step drops.
  const uint32_t objects = REX_LOAD_U32(0x839BC0F0 + 928);
  const uint32_t camera_index = REX_LOAD_U32(0x839BC0F0 + 968);
  static float last_gate = 0.0f;
  static uint32_t last_object = 0;
  if (objects && camera_index == 0) {
    const float gate = Native60LoadFloat(base, objects + 1940);
    if (REX_LOAD_U32(objects + 3580) == 3 && objects == last_object && std::isfinite(gate) &&
        std::fabs((last_gate - gate) - 1.0f) < 0.01f)
      REX_STORE_U32(objects + 1940, std::bit_cast<uint32_t>(last_gate - 0.5f));
    last_gate = Native60LoadFloat(base, objects + 1940);
    last_object = objects;
  }
  static std::array<uint32_t, 16> last_angle{};
  static bool hold = false;
  hold = !hold;
  for (uint32_t k = 0; k < 16; ++k) {
    const uint32_t record = 0x834237A8 + k * 680;
    const uint32_t angle = REX_LOAD_U32(record + 4);
    if (REX_LOAD_U32(record) != 0xFFFF && hold && angle < 360 && last_angle[k] < 360 &&
        angle == (last_angle[k] + 1) % 360)
      REX_STORE_U32(record + 4, last_angle[k]);
    last_angle[k] = REX_LOAD_U32(record + 4);
  }
}
// Jet intro rate scan (diagnostics): snapshots 83300000-83CFFFFF when the
// player's race state 0 frame counter (834D8CA0 +20, 90 per second at both
// rates after pacing) reaches 90, 270 and 450, then logs every float word
// that changed steadily (both intervals within 25% of each other) so the
// 60 and 30 runs can be compared for values advancing twice as fast.
void Native60JetIntroRateScan(uint8_t* base) {
  if (!REXCVAR_GET(doax2_native60_counter_scan)) return;
  if (!REXCVAR_GET(doax2_native60_anim_sweep)) return;
  constexpr uint32_t kStart = 0x83300000, kWords = 0xA00000 / 4;
  static std::array<std::vector<uint32_t>, 3> snaps;
  static int taken = 0;
  static bool done = false;
  if (done) return;
  const int32_t state = int32_t(REX_LOAD_U32(0x834D8CA0 + 16));
  const int32_t frames = int32_t(REX_LOAD_U32(0x834D8CA0 + 20));
  static constexpr int32_t kMarks[3] = {90, 270, 450};
  if (state != 0 || taken >= 3 || frames < kMarks[taken]) return;
  snaps[taken].resize(kWords);
  const uint32_t* src = reinterpret_cast<const uint32_t*>(base + kStart);
  std::memcpy(snaps[taken].data(), src, kWords * 4);
  REXLOG_INFO("DOAX2 native60 jet rate scan snapshot {} at frames={} engine_frame={}", taken, frames,
              Doax2EngineFrameCount());
  if (++taken < 3) return;
  done = true;
  uint32_t lines = 0;
  for (uint32_t w = 0; w < kWords && lines < 30000; ++w) {
    // Skip the water height-field buffers (8 x 512 KB from 834FA800).
    const uint32_t address = kStart + w * 4;
    if (address >= 0x834F8000 && address < 0x83900000) continue;
    const float a = std::bit_cast<float>(std::byteswap(snaps[0][w]));
    const float b = std::bit_cast<float>(std::byteswap(snaps[1][w]));
    const float c = std::bit_cast<float>(std::byteswap(snaps[2][w]));
    if (!std::isfinite(a) || !std::isfinite(b) || !std::isfinite(c)) continue;
    if (std::fabs(a) > 1e6f || std::fabs(c) > 1e6f) continue;
    const float d1 = b - a, d2 = c - b;
    if (std::fabs(d1) < 1e-4f || std::fabs(d2) < 1e-4f || (d1 > 0) != (d2 > 0)) continue;
    if (std::fabs(d1 - d2) > 0.25f * std::max(std::fabs(d1), std::fabs(d2))) continue;
    // Skip integers stored as words (small ints read as denormals are
    // already rejected by the magnitude test below).
    if (std::fabs(a) < 1e-30f && a != 0.0f) continue;
    REXLOG_INFO("DOAX2 native60 jet rate {:08X} {:.6g} {:.6g} {:.6g}", kStart + w * 4, a, d1, d2);
    ++lines;
  }
  REXLOG_INFO("DOAX2 native60 jet rate scan done: {} steady words", lines);
  for (auto& v : snaps) std::vector<uint32_t>().swap(v);
}
// Jet intro transition scan (diagnostics): during race state 0 (intro) of
// racer 0, every 0.1 s of intro time (race-state frames step 9, 90/s at
// both rates) each float word in 83300000-83CFFFFF (minus water buffers)
// keeps the time of its largest single change; at the end of the intro
// words whose largest change is big are logged with that time, so the
// 60 and 30 runs show which animation value moves early at 60.
void Native60JetTransitionScan(uint8_t* base) {
  if (!REXCVAR_GET(doax2_native60_counter_scan)) return;
  if (!REXCVAR_GET(doax2_native60_anim_sweep)) return;
  constexpr uint32_t kStart = 0x83300000, kWords = 0xA00000 / 4;
  static std::vector<uint32_t> prev;
  static std::vector<float> best;
  static std::vector<uint16_t> when;
  static int32_t next_mark = 0;
  static uint16_t samples = 0;
  static bool active = false, done = false;
  if (done) return;
  const int32_t state = int32_t(REX_LOAD_U32(0x834D8CA0 + 16));
  const int32_t frames = int32_t(REX_LOAD_U32(0x834D8CA0 + 20));
  const uint32_t* src = reinterpret_cast<const uint32_t*>(base + kStart);
  if (!active) {
    if (state != 0 || !Native60JetRaceActive() || frames > 9) return;
    prev.assign(src, src + kWords);
    best.assign(kWords, 0.0f);
    when.assign(kWords, 0);
    next_mark = 9;
    samples = 0;
    active = true;
    return;
  }
  if (state != 0) {
    done = true;
    uint32_t lines = 0;
    for (uint32_t w = 0; w < kWords && lines < 30000; ++w) {
      const uint32_t address = kStart + w * 4;
      if (address >= 0x834F8000 && address < 0x83900000) continue;
      if (std::fabs(best[w]) < 0.02f) continue;
      REXLOG_INFO("DOAX2 native60 jet transition {:08X} {} {:.5g} {:.5g}", address, when[w], best[w],
                  std::bit_cast<float>(std::byteswap(prev[w])));
      ++lines;
    }
    REXLOG_INFO("DOAX2 native60 jet transition scan done: {} samples, {} words", samples, lines);
    std::vector<uint32_t>().swap(prev);
    std::vector<float>().swap(best);
    std::vector<uint16_t>().swap(when);
    return;
  }
  if (frames < next_mark) return;
  next_mark += 9;
  ++samples;
  for (uint32_t w = 0; w < kWords; ++w) {
    const uint32_t now = src[w];
    if (now == prev[w]) continue;
    const float a = std::bit_cast<float>(std::byteswap(prev[w]));
    const float b = std::bit_cast<float>(std::byteswap(now));
    prev[w] = now;
    if (!std::isfinite(a) || !std::isfinite(b) || std::fabs(a) > 1e5f || std::fabs(b) > 1e5f) continue;
    const float d = b - a;
    if (std::fabs(d) > std::fabs(best[w])) {
      best[w] = d;
      when[w] = samples;
    }
  }
}
void ReportNative60PosWriters();
void Native60CountModeUpdate(uint8_t* base);
void Native60JetCameraDump(uint8_t* base);
// Jet intro dump (diagnostics): from the first update the jet race manager
// runs until the race camera (mode 9) starts, or 11 s, the jet control
// records, bodies, rigs and player 0 are sampled every update (every
// other update at 60 Hz, so both rates log 30 samples per second) to
// compare intro animation state between 60 and 30 updates per second.
inline std::array<std::atomic<uint32_t>, 8> native60_characters{};
inline void Native60NoteCharacter(uint32_t character) {
  for (auto& slot : native60_characters) {
    uint32_t expected = slot.load();
    if (expected == character) return;
    if (expected == 0 && slot.compare_exchange_strong(expected, character)) return;
  }
}
void Native60JetIntroDump(uint8_t* base) {
  if (!REXCVAR_GET(doax2_native60_counter_scan)) return;
  const uint32_t index = REX_LOAD_U32(0x839BC0F0 + 968);
  const uint32_t objects = REX_LOAD_U32(0x839BC0F0 + 928);
  const uint32_t object = objects && index < 8 ? objects + index * 4144 : 0;
  const bool race_camera = object && REX_LOAD_U32(object + 3580) == 9;
  const bool half = float(REXCVAR_GET(doax2_native60_tick_scale)) == 0.5f;
  struct Block { const char* name; uint32_t address; uint32_t bytes; };
  static std::vector<Block> blocks = {{"ctl", 0x834CD960, 0x344 * 4},
                                            {"body", 0x834D99C0, 208 * 4},
                                            {"rig", 0x83CA3050, 736 * 4},
                                            {"bones", 0x833B5310, 2048},
                                            {"player0", 0x833B8520, 152},
                                            {"rec", 0x834F7E00, 0xA0 * 4},
                                            {"pose", 0x834271A0, 288 * 8},
                                            {"sway", 0x834237A8, 680 * 4},
                                            {"clock", 0x839865C0, 32},
                                            {"rstate", 0x834D8CA0, 44 * 4},
                                            {"root", 0x83426FD0, 116 * 4},
                                            {"poleblend", 0x833B7330, 16},
                                            {"motion", 0x8342B418, 1512 * 4},
                                            {"models", 0x8342CA30, 412 * 8},
                                            {"blendtab", 0x834D9900, 0xC0}};
  static std::vector<std::vector<uint32_t>> samples(blocks.size());
  static uint32_t collected = 0, updates = 0;
  static bool active = false, done = false;
  const uint32_t limit = 330;  // 11 s (lead-in ~2 s + intro ~7.3 s)
  auto dump = [&]() {
    done = true;
    active = false;
    REXLOG_INFO("DOAX2 native60 jet intro dump: {} samples", collected);
    for (size_t b = 0; b < blocks.size(); ++b) {
      const uint32_t words = blocks[b].bytes / 4;
      for (uint32_t w = 0; w < words; ++w) {
        bool changed = false, is_float = true;
        for (uint32_t i = 0; i < collected; ++i) {
          const uint32_t v = samples[b][i * words + w];
          if (i && v != samples[b][(i - 1) * words + w]) changed = true;
          const float f = std::bit_cast<float>(v);
          if (!std::isfinite(f) || (v && std::fabs(f) < 1e-6f) || std::fabs(f) > 1e6f) is_float = false;
        }
        if (!changed) continue;
        std::string line;
        for (uint32_t i = 0; i < collected; ++i) {
          const uint32_t v = samples[b][i * words + w];
          line += is_float ? fmt::format(" {:.6g}", std::bit_cast<float>(v)) : fmt::format(" {:08X}", v);
        }
        REXLOG_INFO("DOAX2 native60 jet intro {}+{}:{}", blocks[b].name, w * 4, line);
      }
    }
  };
  if (done) return;
  if (!active) {
    if (!Native60JetRaceActive() || race_camera) return;
    active = true;
    collected = 0;
    updates = 0;
    static const char* kCharNames[8] = {"char0", "char1", "char2", "char3", "char4", "char5", "char6", "char7"};
    while (!blocks.empty() && std::string_view(blocks.back().name).rfind("char", 0) == 0) blocks.pop_back();
    for (uint32_t i = 0; i < 8; ++i)
      if (const uint32_t c = native60_characters[i].load())
        blocks.push_back({kCharNames[i], c, 512});
    // Jet pole animation records ([82B498D4] + 2528k), +1240..+1295.
    static const char* kAnimNames[4] = {"char_anim0", "char_anim1", "char_anim2", "char_anim3"};
    if (const uint32_t anim = REX_LOAD_U32(0x82B498D4))
      for (uint32_t k = 0; k < 4; ++k) blocks.push_back({kAnimNames[k], anim + 2528 * k + 1240, 56});
    samples.assign(blocks.size(), {});
    for (auto& b : blocks)
      if (std::string_view(b.name).rfind("char", 0) == 0)
        REXLOG_INFO("DOAX2 native60 jet intro {} = {:08X} (player {})", b.name, b.address,
                    REX_LOAD_U8(b.address + 398));
  }
  if (race_camera || collected >= limit) {
    dump();
    return;
  }
  if (half && (updates++ & 1)) return;
  for (size_t b = 0; b < blocks.size(); ++b)
    for (uint32_t offset = 0; offset < blocks[b].bytes; offset += 4)
      samples[b].push_back(REX_LOAD_U32(blocks[b].address + offset));
  ++collected;
}
namespace native60_waterslide {
inline doax2::WaterSlideStepHold60 phase1_timer_hold{false, 0u, 100u};
inline doax2::WaterSlideStepHold60 phase2_timer_hold{false, 0u, ~0u};
inline doax2::WaterSlideStepHold60 phase4_timer_hold{false, 0u, 15u};
inline doax2::WaterSlideStepHold60 phase7_payout_wait_hold{false, 0u, ~0u};
inline doax2::WaterSlideStepHold60 phase7_exit_timer_hold{true, 15u, ~0u};
inline doax2::WaterSlideStepHold60 audio_voice_cooldown_hold{false, 0u, ~0u};
inline doax2::WaterSlideStepHold60 cam_cut_blend_hold{false, 0u, ~0u};
inline doax2::WaterSlideHalfRateGate phase3_sim_gate{};
inline doax2::WaterSlideHalfRateGate fx_spawn_gate{};
inline doax2::WaterSlideHalfRateGate ripple_sim_gate{};
inline doax2::WaterSlidePadEdgeLatch pad_edge_latch{};
inline doax2::WaterSlidePoseInterpolator pose_interp{};
inline doax2::WaterSlideCausticsHold60 caustics_hold{};
inline uint64_t phase3_sim_frame = ~0ull;
inline bool phase3_sim_ran_this_call = false;

inline float LoadFloat(uint8_t* base, uint32_t addr) {
  return std::bit_cast<float>(REX_LOAD_U32(addr));
}

inline void StoreFloat(uint8_t* base, uint32_t addr, float value) {
  REX_STORE_U32(addr, std::bit_cast<uint32_t>(value));
}

inline std::array<float, 3> LoadVec3(uint8_t* base, uint32_t addr) {
  return {LoadFloat(base, addr), LoadFloat(base, addr + 4u), LoadFloat(base, addr + 8u)};
}

inline void StoreVec3(uint8_t* base, uint32_t addr, const std::array<float, 3>& v) {
  StoreFloat(base, addr, v[0]);
  StoreFloat(base, addr + 4u, v[1]);
  StoreFloat(base, addr + 8u, v[2]);
}

inline doax2::WaterSlidePoseSnapshot SnapshotPose(uint8_t* base) {
  doax2::WaterSlidePoseSnapshot p{};
  p.on_slide = REX_LOAD_U8(doax2::kWaterSlideStateAddr + doax2::kWaterSlideStateOnSlideOffset);
  p.anim_a = REX_LOAD_U16(doax2::kWaterSlidePlayer0Addr + doax2::kWaterSlidePlayerAnimAOffset);
  p.anim_b = REX_LOAD_U16(doax2::kWaterSlidePlayer0Addr + doax2::kWaterSlidePlayerAnimBOffset);
  p.track_s = LoadFloat(base, doax2::kWaterSlideStateAddr + doax2::kWaterSlideStateTrackSOffset);
  p.track_t = LoadFloat(base, doax2::kWaterSlideStateAddr + doax2::kWaterSlideStateTrackTOffset);
  p.player_pos = LoadVec3(base, doax2::kWaterSlidePlayer0Addr + doax2::kWaterSlidePlayerPosOffset);
  p.player_rot = LoadVec3(base, doax2::kWaterSlidePlayer0Addr + doax2::kWaterSlidePlayerRotOffset);
  p.player_pose = {
      LoadFloat(base, doax2::kWaterSlidePlayer0Addr + doax2::kWaterSlidePlayerPoseFrameAOffset),
      LoadFloat(base, doax2::kWaterSlidePlayer0Addr + doax2::kWaterSlidePlayerPoseFrameBOffset),
      LoadFloat(base, doax2::kWaterSlidePlayer0Addr + doax2::kWaterSlidePlayerPoseBlendOffset),
  };
  p.phys_pos = LoadVec3(base, doax2::kWaterSlideProxyPhysAddr + doax2::kWaterSlideProxyPosOffset);
  p.phys_up = LoadVec3(base, doax2::kWaterSlideProxyPhysAddr + doax2::kWaterSlideProxyUpOffset);
  p.phys_fwd = LoadVec3(base, doax2::kWaterSlideProxyPhysAddr + doax2::kWaterSlideProxyFwdOffset);
  p.phys_rot = LoadVec3(base, doax2::kWaterSlideProxyPhysAddr + doax2::kWaterSlideProxyRotOffset);
  p.char_pos = LoadVec3(base, doax2::kWaterSlideProxyCharAddr + doax2::kWaterSlideProxyPosOffset);
  p.char_up = LoadVec3(base, doax2::kWaterSlideProxyCharAddr + doax2::kWaterSlideProxyUpOffset);
  p.char_fwd = LoadVec3(base, doax2::kWaterSlideProxyCharAddr + doax2::kWaterSlideProxyFwdOffset);
  p.char_rot = LoadVec3(base, doax2::kWaterSlideProxyCharAddr + doax2::kWaterSlideProxyRotOffset);
  return p;
}

inline void ApplyPoseFloats(uint8_t* base, const doax2::WaterSlidePoseSnapshot& p) {
  StoreFloat(base, doax2::kWaterSlideStateAddr + doax2::kWaterSlideStateTrackSOffset, p.track_s);
  StoreFloat(base, doax2::kWaterSlideStateAddr + doax2::kWaterSlideStateTrackTOffset, p.track_t);
  StoreVec3(base, doax2::kWaterSlidePlayer0Addr + doax2::kWaterSlidePlayerPosOffset, p.player_pos);
  StoreVec3(base, doax2::kWaterSlidePlayer0Addr + doax2::kWaterSlidePlayerRotOffset, p.player_rot);
  StoreFloat(base, doax2::kWaterSlidePlayer0Addr + doax2::kWaterSlidePlayerPoseFrameAOffset, p.player_pose[0]);
  StoreFloat(base, doax2::kWaterSlidePlayer0Addr + doax2::kWaterSlidePlayerPoseFrameBOffset, p.player_pose[1]);
  StoreFloat(base, doax2::kWaterSlidePlayer0Addr + doax2::kWaterSlidePlayerPoseBlendOffset, p.player_pose[2]);
  StoreVec3(base, doax2::kWaterSlideProxyPhysAddr + doax2::kWaterSlideProxyPosOffset, p.phys_pos);
  StoreVec3(base, doax2::kWaterSlideProxyPhysAddr + doax2::kWaterSlideProxyUpOffset, p.phys_up);
  StoreVec3(base, doax2::kWaterSlideProxyPhysAddr + doax2::kWaterSlideProxyFwdOffset, p.phys_fwd);
  StoreVec3(base, doax2::kWaterSlideProxyPhysAddr + doax2::kWaterSlideProxyRotOffset, p.phys_rot);
  StoreVec3(base, doax2::kWaterSlideProxyCharAddr + doax2::kWaterSlideProxyPosOffset, p.char_pos);
  StoreVec3(base, doax2::kWaterSlideProxyCharAddr + doax2::kWaterSlideProxyUpOffset, p.char_up);
  StoreVec3(base, doax2::kWaterSlideProxyCharAddr + doax2::kWaterSlideProxyFwdOffset, p.char_fwd);
  StoreVec3(base, doax2::kWaterSlideProxyCharAddr + doax2::kWaterSlideProxyRotOffset, p.char_rot);
}

inline void FlushMidpoint(uint8_t* base) {
  if (pose_interp.MidpointActive() && pose_interp.HasCurrent()) {
    ApplyPoseFloats(base, pose_interp.Current());
    pose_interp.SetMidpointActive(false);
  }
}

inline void ResetAll() {
  phase1_timer_hold.Reset();
  phase2_timer_hold.Reset();
  phase4_timer_hold.Reset();
  phase7_payout_wait_hold.Reset();
  phase7_exit_timer_hold.Reset();
  audio_voice_cooldown_hold.Reset();
  cam_cut_blend_hold.Reset();
  phase3_sim_gate.Reset();
  fx_spawn_gate.Reset();
  ripple_sim_gate.Reset();
  pad_edge_latch.Reset();
  pose_interp.Reset();
  caustics_hold.Reset();
  phase3_sim_frame = ~0ull;
  phase3_sim_ran_this_call = false;
}

inline uint32_t ActivePadAddr(uint8_t* base) {
  if (REX_LOAD_U32(doax2::kWaterSlidePadUseArrayAddr) != 0u) {
    return doax2::kWaterSlidePadArrayBaseAddr +
           REX_LOAD_U32(doax2::kWaterSlidePadIndexAddr) * doax2::kWaterSlidePadStride;
  }
  return doax2::kWaterSlidePadSingleAddr;
}

inline doax2::WaterSlideLeanPose LoadLeanPose(uint8_t* base) {
  doax2::WaterSlideLeanPose p{};
  p.magnitude = LoadFloat(base, doax2::kWaterSlideStateAddr + doax2::kWaterSlideStateLeanMagOffset);
  p.anim_a = REX_LOAD_U16(doax2::kWaterSlidePlayer0Addr + doax2::kWaterSlidePlayerAnimAOffset);
  p.anim_b = REX_LOAD_U16(doax2::kWaterSlidePlayer0Addr + doax2::kWaterSlidePlayerAnimBOffset);
  p.flag_a = REX_LOAD_U8(doax2::kWaterSlidePlayer0Addr + doax2::kWaterSlidePlayerAnimFlagAOffset);
  p.flag_b = REX_LOAD_U8(doax2::kWaterSlidePlayer0Addr + doax2::kWaterSlidePlayerAnimFlagBOffset);
  p.frame_a = LoadFloat(base, doax2::kWaterSlidePlayer0Addr + doax2::kWaterSlidePlayerPoseFrameAOffset);
  p.frame_b = LoadFloat(base, doax2::kWaterSlidePlayer0Addr + doax2::kWaterSlidePlayerPoseFrameBOffset);
  p.blend = LoadFloat(base, doax2::kWaterSlidePlayer0Addr + doax2::kWaterSlidePlayerPoseBlendOffset);
  return p;
}

inline void StoreLeanPose(uint8_t* base, const doax2::WaterSlideLeanPose& p) {
  StoreFloat(base, doax2::kWaterSlideStateAddr + doax2::kWaterSlideStateLeanMagOffset, p.magnitude);
  REX_STORE_U16(doax2::kWaterSlidePlayer0Addr + doax2::kWaterSlidePlayerAnimAOffset, p.anim_a);
  REX_STORE_U16(doax2::kWaterSlidePlayer0Addr + doax2::kWaterSlidePlayerAnimBOffset, p.anim_b);
  REX_STORE_U8(doax2::kWaterSlidePlayer0Addr + doax2::kWaterSlidePlayerAnimFlagAOffset, p.flag_a);
  StoreFloat(base, doax2::kWaterSlidePlayer0Addr + doax2::kWaterSlidePlayerPoseBlendOffset, p.blend);
  if (p.anim_a != doax2::kWaterSlideAnimIdle) {
    StoreFloat(base, doax2::kWaterSlidePlayer0Addr + doax2::kWaterSlidePlayerPoseFrameAOffset, p.frame_a);
  }
  if (p.anim_b != doax2::kWaterSlideAnimNone) {
    REX_STORE_U8(doax2::kWaterSlidePlayer0Addr + doax2::kWaterSlidePlayerAnimFlagBOffset, p.flag_b);
    StoreFloat(base, doax2::kWaterSlidePlayer0Addr + doax2::kWaterSlidePlayerPoseFrameBOffset, p.frame_b);
  }
}

struct FrameDivisorZeroScope {
  uint8_t* base;
  uint32_t saved;
  bool active;

  FrameDivisorZeroScope(uint8_t* mem_base, bool enable)
      : base(mem_base), saved(0u), active(enable) {
    if (active) {
      saved = REX_LOAD_U32(doax2::kWaterSlideFrameDivisorAddr);
      REX_STORE_U32(doax2::kWaterSlideFrameDivisorAddr, 0u);
    }
  }

  ~FrameDivisorZeroScope() {
    if (active) {
      REX_STORE_U32(doax2::kWaterSlideFrameDivisorAddr, saved);
    }
  }
};
}

REX_HOOK_RAW(sub_826A4288) {
  Native60WriterProbeScope native60_probe_scope(base, "sub_826A4288");
  Native60MarkWaterSlideFrame();
  native60_waterslide::FlushMidpoint(base);
  native60_waterslide::phase3_sim_ran_this_call = false;
  const uint32_t mgr = ctx.r3.u32;
  __imp__sub_826A4288(ctx, base);
  const uint32_t phase = REX_LOAD_U32(mgr + doax2::kWaterSlideMgrPhaseOffset);
  const bool paused = REX_LOAD_U8(doax2::kWaterSlidePauseFlagAddr) != 0u;
  if (!Native60WaterSlideScaled(base) || phase != 3u || paused) {
    native60_waterslide::pose_interp.Reset();
    native60_waterslide::pad_edge_latch.Reset();
    if (phase != 3u || paused) {
      native60_waterslide::phase3_sim_gate.Reset();
    }
    return;
  }
  if (native60_waterslide::phase3_sim_ran_this_call) {
    native60_waterslide::pose_interp.OnSimStep(native60_waterslide::SnapshotPose(base));
    if (native60_waterslide::pose_interp.CanInterpolate()) {
      native60_waterslide::ApplyPoseFloats(base, native60_waterslide::pose_interp.Midpoint());
      native60_waterslide::pose_interp.SetMidpointActive(true);
    }
  } else {
    native60_waterslide::pose_interp.SetMidpointActive(false);
  }
}

REX_HOOK_RAW(sub_826A4800) {
  Native60WriterProbeScope native60_probe_scope(base, "sub_826A4800");
  const uint32_t mgr = ctx.r3.u32;
  const bool pace = Native60WaterSlideScaled(base) &&
                    REX_LOAD_U32(mgr + doax2::kWaterSlideMgrSubStateOffset) == 1u;
  if (!pace) {
    native60_waterslide::phase1_timer_hold.Reset();
    __imp__sub_826A4800(ctx, base);
    return;
  }
  const uint32_t timer_addr = mgr + doax2::kWaterSlideMgrTimerOffset;
  if (const auto pre = native60_waterslide::phase1_timer_hold.Begin(REX_LOAD_U32(timer_addr))) {
    REX_STORE_U32(timer_addr, *pre);
  }
  __imp__sub_826A4800(ctx, base);
  if (REX_LOAD_U32(mgr + doax2::kWaterSlideMgrPhaseOffset) == 1u &&
      REX_LOAD_U32(mgr + doax2::kWaterSlideMgrSubStateOffset) == 1u) {
    if (const auto post = native60_waterslide::phase1_timer_hold.End(REX_LOAD_U32(timer_addr))) {
      REX_STORE_U32(timer_addr, *post);
    }
  } else {
    native60_waterslide::phase1_timer_hold.Reset();
  }
}

REX_HOOK_RAW(sub_826A4CF0) {
  Native60WriterProbeScope native60_probe_scope(base, "sub_826A4CF0");
  const uint32_t mgr = ctx.r3.u32;
  if (!Native60WaterSlideScaled(base)) {
    native60_waterslide::phase2_timer_hold.Reset();
    __imp__sub_826A4CF0(ctx, base);
    return;
  }
  const uint32_t timer_addr = mgr + doax2::kWaterSlideMgrTimerOffset;
  if (const auto pre = native60_waterslide::phase2_timer_hold.Begin(REX_LOAD_U32(timer_addr))) {
    REX_STORE_U32(timer_addr, *pre);
  }
  __imp__sub_826A4CF0(ctx, base);
  if (REX_LOAD_U32(mgr + doax2::kWaterSlideMgrPhaseOffset) == 2u) {
    if (const auto post = native60_waterslide::phase2_timer_hold.End(REX_LOAD_U32(timer_addr))) {
      REX_STORE_U32(timer_addr, *post);
    }
  } else {
    native60_waterslide::phase2_timer_hold.Reset();
  }
}

REX_HOOK_RAW(sub_826A4E00) {
  Native60WriterProbeScope native60_probe_scope(base, "sub_826A4E00");
  if (!Native60WaterSlideScaled(base)) {
    native60_waterslide::phase3_sim_gate.Reset();
    native60_waterslide::pad_edge_latch.Reset();
    native60_waterslide::phase3_sim_ran_this_call = true;
    __imp__sub_826A4E00(ctx, base);
    return;
  }
  const uint64_t frame = Doax2EngineFrameCount();
  const uint32_t pad_edge_addr =
      native60_waterslide::ActivePadAddr(base) + doax2::kWaterSlidePadEdgeOffset;
  const uint32_t orig_edges = REX_LOAD_U32(pad_edge_addr);
  if (!native60_waterslide::phase3_sim_gate.ShouldRun(frame)) {
    native60_waterslide::pad_edge_latch.Latch(orig_edges);
    native60_waterslide::phase3_sim_ran_this_call = false;
    return;
  }
  const uint32_t sim_edges = native60_waterslide::pad_edge_latch.ApplyForSim(orig_edges);
  if (sim_edges != orig_edges) {
    REX_STORE_U32(pad_edge_addr, sim_edges);
  }
  native60_waterslide::phase3_sim_ran_this_call = true;
  native60_waterslide::phase3_sim_frame = frame;
  __imp__sub_826A4E00(ctx, base);
  if (sim_edges != orig_edges) {
    REX_STORE_U32(pad_edge_addr, orig_edges);
  }
}

REX_HOOK_RAW(sub_826A75A8) {
  Native60WriterProbeScope native60_probe_scope(base, "sub_826A75A8");
  const uint32_t mgr = ctx.r3.u32;
  if (!Native60WaterSlideScaled(base)) {
    native60_waterslide::phase4_timer_hold.Reset();
    __imp__sub_826A75A8(ctx, base);
    return;
  }
  const uint32_t timer_addr = mgr + doax2::kWaterSlideMgrTimerOffset;
  if (const auto pre = native60_waterslide::phase4_timer_hold.Begin(REX_LOAD_U32(timer_addr))) {
    REX_STORE_U32(timer_addr, *pre);
  }
  __imp__sub_826A75A8(ctx, base);
  if (REX_LOAD_U32(mgr + doax2::kWaterSlideMgrPhaseOffset) == 4u) {
    if (const auto post = native60_waterslide::phase4_timer_hold.End(REX_LOAD_U32(timer_addr))) {
      REX_STORE_U32(timer_addr, *post);
    }
  } else {
    native60_waterslide::phase4_timer_hold.Reset();
  }
}

REX_HOOK_RAW(sub_826A3550) {
  Native60WriterProbeScope native60_probe_scope(base, "sub_826A3550");
  const bool scaled = Native60WaterSlideScaled(base);
  const auto rot_before =
      scaled ? native60_waterslide::LoadVec3(
                   base, doax2::kWaterSlideProxyCharAddr + doax2::kWaterSlideProxyRotOffset)
             : std::array<float, 3>{};
  {
    native60_waterslide::FrameDivisorZeroScope divisor_scope(base, scaled);
    __imp__sub_826A3550(ctx, base);
  }
  if (!scaled) return;
  const auto rot_after = native60_waterslide::LoadVec3(
      base, doax2::kWaterSlideProxyCharAddr + doax2::kWaterSlideProxyRotOffset);
  if (const auto paced = doax2::ScalePhase4TumbleDelta(rot_before, rot_after)) {
    native60_waterslide::StoreVec3(
        base, doax2::kWaterSlideProxyCharAddr + doax2::kWaterSlideProxyRotOffset, *paced);
    const uint64_t saved_r3 = ctx.r3.u64;
    const uint64_t saved_r4 = ctx.r4.u64;
    const uint64_t saved_lr = ctx.lr;
    ctx.r3.u64 = doax2::kWaterSlideProxyCharAddr;
    ctx.r4.u64 = doax2::kWaterSlidePlayer0Addr;
    __imp__sub_826A99C8(ctx, base);
    ctx.r3.u64 = saved_r3;
    ctx.r4.u64 = saved_r4;
    ctx.lr = saved_lr;
  }
}

REX_HOOK_RAW(sub_826A39D8) {
  Native60WriterProbeScope native60_probe_scope(base, "sub_826A39D8");
  const bool scaled = Native60WaterSlideScaled(base) && ctx.r3.u32 == 0u;
  native60_waterslide::FrameDivisorZeroScope divisor_scope(base, scaled);
  __imp__sub_826A39D8(ctx, base);
}

REX_HOOK_RAW(sub_826A69A8) {
  Native60WriterProbeScope native60_probe_scope(base, "sub_826A69A8");
  const bool scale_lerp =
      Native60WaterSlideScaled(base) &&
      REX_LOAD_U32(doax2::kWaterSlideMgrAddr + doax2::kWaterSlideMgrPhaseOffset) == 4u;
  const auto before = scale_lerp ? native60_waterslide::LoadLeanPose(base)
                                 : doax2::WaterSlideLeanPose{};
  __imp__sub_826A69A8(ctx, base);
  if (!scale_lerp) return;
  const auto after = native60_waterslide::LoadLeanPose(base);
  if (const auto paced = doax2::ScalePhase4LeanLerp(before, after)) {
    native60_waterslide::StoreLeanPose(base, *paced);
  }
}

REX_HOOK_RAW(sub_826A7C70) {
  Native60WriterProbeScope native60_probe_scope(base, "sub_826A7C70");
  const uint32_t mgr = ctx.r3.u32;
  if (!Native60WaterSlideScaled(base)) {
    native60_waterslide::phase7_payout_wait_hold.Reset();
    native60_waterslide::phase7_exit_timer_hold.Reset();
    __imp__sub_826A7C70(ctx, base);
    return;
  }
  const bool exiting_before =
      REX_LOAD_U32(mgr + doax2::kWaterSlideMgrSubStateOffset) == 1u;
  const uint32_t exit_timer_addr = mgr + doax2::kWaterSlideMgrTimerOffset;
  if (const auto pre_wait = native60_waterslide::phase7_payout_wait_hold.Begin(
          REX_LOAD_U32(doax2::kWaterSlidePayoutWaitTimerAddr))) {
    REX_STORE_U32(doax2::kWaterSlidePayoutWaitTimerAddr, *pre_wait);
  }
  if (exiting_before) {
    if (const auto pre_exit = native60_waterslide::phase7_exit_timer_hold.Begin(
            REX_LOAD_U32(exit_timer_addr))) {
      REX_STORE_U32(exit_timer_addr, *pre_exit);
    }
  } else {
    native60_waterslide::phase7_exit_timer_hold.Reset();
  }
  __imp__sub_826A7C70(ctx, base);
  if (REX_LOAD_U32(mgr + doax2::kWaterSlideMgrPhaseOffset) == 7u) {
    if (const auto post_wait = native60_waterslide::phase7_payout_wait_hold.End(
            REX_LOAD_U32(doax2::kWaterSlidePayoutWaitTimerAddr))) {
      REX_STORE_U32(doax2::kWaterSlidePayoutWaitTimerAddr, *post_wait);
    }
    if (exiting_before &&
        REX_LOAD_U32(mgr + doax2::kWaterSlideMgrSubStateOffset) == 1u) {
      if (const auto post_exit = native60_waterslide::phase7_exit_timer_hold.End(
              REX_LOAD_U32(exit_timer_addr))) {
        REX_STORE_U32(exit_timer_addr, *post_exit);
      }
    } else if (!exiting_before) {
      native60_waterslide::phase7_exit_timer_hold.Reset();
    }
  } else {
    native60_waterslide::phase7_payout_wait_hold.Reset();
    native60_waterslide::phase7_exit_timer_hold.Reset();
  }
}

REX_HOOK_RAW(sub_825F83D0) {
  Native60WriterProbeScope native60_probe_scope(base, "sub_825F83D0");
  if (Native60WaterSlideScaled(base) &&
      REX_LOAD_U32(doax2::kWaterSlideGlobalPauseAddr) == 0u) {
    if (!native60_waterslide::fx_spawn_gate.ShouldRun(Doax2EngineFrameCount())) {
      const uint64_t saved_lr = ctx.lr;
      sub_82672C20(ctx, base);
      ctx.lr = saved_lr;
      return;
    }
  } else {
    native60_waterslide::fx_spawn_gate.Reset();
  }
  __imp__sub_825F83D0(ctx, base);
}

REX_HOOK_RAW(sub_825F4BD8) {
  Native60WriterProbeScope native60_probe_scope(base, "sub_825F4BD8");
  const bool pace = Native60WaterSlideScaled(base) &&
                    REX_LOAD_U32(doax2::kWaterSlideGlobalPauseAddr) == 0u;
  const float uv_before =
      pace ? native60_waterslide::LoadFloat(base, doax2::kWaterSlideChuteUvAddr) : 0.0f;
  const uint32_t caustics_before =
      pace ? REX_LOAD_U32(doax2::kWaterSlideCausticsIndexAddr) : 0u;
  __imp__sub_825F4BD8(ctx, base);
  if (!pace) {
    native60_waterslide::caustics_hold.Reset();
    return;
  }
  const float uv_after = native60_waterslide::LoadFloat(base, doax2::kWaterSlideChuteUvAddr);
  if (const auto uv_paced = doax2::HalveWrappedUnitScroll(uv_before, uv_after)) {
    native60_waterslide::StoreFloat(base, doax2::kWaterSlideChuteUvAddr, *uv_paced);
    native60_waterslide::StoreFloat(base, doax2::kWaterSlideChuteUvMirrorAddr, *uv_paced);
  }
  const uint32_t caustics_after = REX_LOAD_U32(doax2::kWaterSlideCausticsIndexAddr);
  if (const auto held = native60_waterslide::caustics_hold.Pace(caustics_before, caustics_after)) {
    REX_STORE_U32(doax2::kWaterSlideCausticsIndexAddr, *held);
  }
}

REX_HOOK_RAW(sub_8262B080) {
  Native60WriterProbeScope native60_probe_scope(base, "sub_8262B080");
  const bool is_slide_ripple = ctx.r3.u32 == doax2::kWaterSlideRippleSimObjectAddr;
  if (Native60WaterSlideScaled(base) && is_slide_ripple &&
      REX_LOAD_U32(doax2::kWaterSlideGlobalPauseAddr) == 0u) {
    if (!native60_waterslide::ripple_sim_gate.ShouldRun(Doax2EngineFrameCount())) {
      return;
    }
  } else if (is_slide_ripple) {
    native60_waterslide::ripple_sim_gate.Reset();
  }
  __imp__sub_8262B080(ctx, base);
}

REX_HOOK_RAW(sub_826AA728) {
  Native60WriterProbeScope native60_probe_scope(base, "sub_826AA728");
  if (!Native60WaterSlideScaled(base)) {
    native60_waterslide::audio_voice_cooldown_hold.Reset();
    __imp__sub_826AA728(ctx, base);
    return;
  }
  const uint32_t phase =
      REX_LOAD_U32(doax2::kWaterSlideMgrAddr + doax2::kWaterSlideMgrPhaseOffset);
  if (phase == 3u) {
    native60_waterslide::audio_voice_cooldown_hold.Reset();
    if (!native60_waterslide::phase3_sim_ran_this_call) {
      return;
    }
    __imp__sub_826AA728(ctx, base);
    return;
  }
  const uint32_t cd_addr =
      doax2::kWaterSlideAudioStateAddr + doax2::kWaterSlideAudioVoiceCooldownOffset;
  if (const auto pre = native60_waterslide::audio_voice_cooldown_hold.Begin(
          REX_LOAD_U32(cd_addr))) {
    REX_STORE_U32(cd_addr, *pre);
  }
  __imp__sub_826AA728(ctx, base);
  if (const auto post = native60_waterslide::audio_voice_cooldown_hold.End(
          REX_LOAD_U32(cd_addr))) {
    REX_STORE_U32(cd_addr, *post);
  }
}

REX_HOOK_RAW(sub_82668EB0) {
  Native60WriterProbeScope native60_probe_scope(base, "sub_82668EB0");
  if (Native60WaterSlideScaled(base)) {
    ctx.r4.u64 = doax2::ScaleAudioFadeFrames60(ctx.r4.u32);
  }
  __imp__sub_82668EB0(ctx, base);
}

REX_HOOK_RAW(sub_82431348) {
  Native60WriterProbeScope native60_probe_scope(base, "sub_82431348");
  if (!Native60WaterSlideScaled(base)) {
    native60_waterslide::cam_cut_blend_hold.Reset();
    __imp__sub_82431348(ctx, base);
    return;
  }
  if (const auto pre = native60_waterslide::cam_cut_blend_hold.Begin(
          REX_LOAD_U32(doax2::kWaterSlideCamCutBlendTimerAddr))) {
    REX_STORE_U32(doax2::kWaterSlideCamCutBlendTimerAddr, *pre);
  }
  __imp__sub_82431348(ctx, base);
  if (const auto post = native60_waterslide::cam_cut_blend_hold.End(
          REX_LOAD_U32(doax2::kWaterSlideCamCutBlendTimerAddr))) {
    REX_STORE_U32(doax2::kWaterSlideCamCutBlendTimerAddr, *post);
  }
}

// Menu / UI transitions (title options popup, write watch log 472): a
// transition object { +0 state, +8 frame counter (+1 per update, 824C4450),
// +12 in-duration (s16), +14 out-duration (s16), +16 progress =
// blend(counter / duration) (8244EB40) } with durations authored in 30 FPS
// frames, so every pop-in / pop-out / slide ran in half the time at 60 Hz.
// The two starters 824C4128 (open) and 824C41A0 (close) - 100+ callers -
// get doubled durations: same wall time as the original, and the float
// progress advances in half steps (smoother than the original 30 FPS).
inline double Native60TransitionScale() {
  const double k = REXCVAR_GET(doax2_native60_menu_transition_scale);
  return k >= 1.0 && k <= 8.0 ? k : 2.0;
}
inline void Native60DoubleTransitionDurations(PPCContext& ctx) {
  if (float(REXCVAR_GET(doax2_native60_tick_scale)) != 0.5f) return;
  const double k = Native60TransitionScale();
  const int32_t in = ctx.r6.s32, out = ctx.r5.s32;
  // stored in-duration = r6 + 1: pass k*(r6 + 1) - 1.
  if (in > 0 && in < 0x1FFF) ctx.r6.s64 = int32_t(std::lround(k * (in + 1))) - 1;
  if (out > 0 && out < 0x1FFF) ctx.r5.s64 = int32_t(std::lround(k * out));
}
REX_EXTERN(__imp__sub_824C4128);
REX_EXTERN(__imp__sub_824C41A0);
inline bool Native60TransitionLogOn() {
  return REXCVAR_GET(doax2_native60_dev_keys) || REXCVAR_GET(doax2_native60_counter_scan);
}
inline void Native60TransitionStartLog(const char* name, const PPCContext& ctx, int32_t in, int32_t out) {
  if (!Native60TransitionLogOn()) return;
  static std::atomic<uint32_t> lines{0};
  if (lines.fetch_add(1) >= 2000) return;
  REXLOG_INFO("DOAX2 native60 transition start {}: frame={} obj={:08X} in={} -> {} out={} -> {} lr={:08X}", name,
              Doax2EngineFrameCount(), ctx.r3.u32, in, ctx.r6.s32, out, ctx.r5.s32, uint32_t(ctx.lr));
}
REX_HOOK_RAW(sub_824C4128) {
  const int32_t in = ctx.r6.s32, out = ctx.r5.s32;
  Native60DoubleTransitionDurations(ctx);
  Native60TransitionStartLog("open", ctx, in, out);
  __imp__sub_824C4128(ctx, base);
}
REX_HOOK_RAW(sub_824C41A0) {
  const int32_t in = ctx.r6.s32, out = ctx.r5.s32;
  Native60DoubleTransitionDurations(ctx);
  Native60TransitionStartLog("close", ctx, in, out);
  __imp__sub_824C41A0(ctx, base);
}
// Popup window transitions started inline (not via 824C4128/824C41A0, log
// 476): 825A0060 (open) and 825A37D8 (close) write the window object at
// 833B93D0 directly - transition at +164 (+172 counter = 1, +176 delay,
// +178 duration = 8 frames). Double them right after the start.
inline double Native60WindowScale() {
  const double k = REXCVAR_GET(doax2_native60_menu_window_scale);
  return k >= 1.0 && k <= 8.0 ? k : 2.0;
}
inline void Native60DoubleInlineTransition(uint8_t* base, uint32_t transition) {
  if (float(REXCVAR_GET(doax2_native60_tick_scale)) != 0.5f) return;
  if (REX_LOAD_U32(transition + 8) != 1) return;  // only right after a start
  for (uint32_t off : {12u, 14u}) {
    const int16_t v = int16_t(REX_LOAD_U16(transition + off));
    if (v > 0 && v < 0x1FFF) REX_STORE_U16(transition + off, uint16_t(std::lround(Native60WindowScale() * v)));
  }
}
// Popup animation scan (diagnostics): started by the popup open/close
// (825A0060 / 825A37D8). For the next 40 updates every word of
// 83300000-83CFFFFF is compared with the previous update; words that changed
// on >= 6 updates are reported with their change count, the first and last
// update they changed on and first/last values, so the 30 FPS reference and
// the 60 FPS build can be compared (animation length in updates).
namespace native60_popup_scan {
constexpr uint32_t kStart = 0x83300000, kWords = 0xA00000 / 4;
inline std::vector<uint32_t> prev, first_value;
inline std::vector<uint8_t> changes, first_change, last_change;
inline int step = -1;
inline int scans = 0;
inline const char* label = "";
inline std::chrono::steady_clock::time_point start_time;
inline void Start(const char* what) {
  if (!REXCVAR_GET(doax2_native60_counter_scan) || step >= 0 || scans >= 40) return;
  label = what;
  step = 0;
  start_time = std::chrono::steady_clock::now();
}
// Held-direction repeat: every update with the menu's up/down flags
// (pad +8 & 0x330) is logged with the real time since the previous one.
inline void LogDirection(uint8_t* base) {
  if (!REXCVAR_GET(doax2_native60_counter_scan)) return;
  // Combined pad record (824FFF20(4)), the one the menus read.
  const uint32_t flags = REX_LOAD_U32(0x8342050C + 8) & 0xFFFF;
  static uint32_t last_flags = 0, last_held = 0;
  const uint32_t held = REX_LOAD_U32(0x8342050C) & 0xFFFF;
  static uint32_t held_updates = 0;
  held_updates = (held & 0xF) && (held & 0xF) == (last_held & 0xF) ? held_updates + 1 : 0;
  if (held_updates == 60) Start("hold");
  if (held != last_held) {
    static uint32_t held_lines = 0;
    if (++held_lines <= 400)
      REXLOG_INFO("DOAX2 native60 menu held: {:04X} -> {:04X} frame={}", last_held, held, Doax2EngineFrameCount());
    last_held = held;
  }
  if ((flags & 0x30) && !(last_flags & 0x30)) Start((flags & 0x10) ? "confirm" : "cancel");
  last_flags = flags;
  static auto last = std::chrono::steady_clock::now();
  static uint32_t lines = 0;
  if (!flags || ++lines > 600) return;
  const auto now = std::chrono::steady_clock::now();
  REXLOG_INFO("DOAX2 native60 menu direction: flags={:03X} ms_since_last={:.1f} frame={}", flags,
              std::chrono::duration<double, std::milli>(now - last).count(), Doax2EngineFrameCount());
  last = now;
}
inline void Update(uint8_t* base) {
  LogDirection(base);
  if (step < 0) return;
  if (step >= 1 && step <= 60) {
    auto f = [&](uint32_t a) { return std::bit_cast<float>(REX_LOAD_U32(a)); };
    REXLOG_INFO("DOAX2 native60 popup track ({}) update {} ms={:.1f}: t164={:.3f} t184={:.3f} box0=({:.1f},{:.1f},{:.1f},{:.1f}) "
                "state164={} state184={}",
                label, step,
                std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start_time).count(),
                f(0x833B9484), f(0x833B9498), f(0x833BE314), f(0x833BE318), f(0x833BE31C), f(0x833BE320),
                REX_LOAD_U32(0x833B9474), REX_LOAD_U32(0x833B9488));
  }
  const uint32_t* now = reinterpret_cast<const uint32_t*>(base + kStart);
  if (step == 0) {
    prev.assign(now, now + kWords);
    first_value = prev;
    changes.assign(kWords, 0);
    first_change.assign(kWords, 0);
    last_change.assign(kWords, 0);
    step = 1;
    return;
  }
  for (uint32_t i = 0; i < kWords; ++i)
    if (now[i] != prev[i]) {
      if (!changes[i]) first_change[i] = uint8_t(step);
      last_change[i] = uint8_t(step);
      ++changes[i];
      prev[i] = now[i];
    }
  if (++step <= 60) return;
  ++scans;
  uint32_t lines = 0;
  for (uint32_t i = 0; i < kWords && lines < 400; ++i) {
    if (changes[i] < 3 || (last_change[i] >= 58 && std::string_view(label) != "hold")) continue;
    const float a = std::bit_cast<float>(std::byteswap(first_value[i]));
    const float b = std::bit_cast<float>(std::byteswap(prev[i]));
    REXLOG_INFO("DOAX2 native60 popup scan {} ({}): addr={:08X} changes={} updates {}..{} value {:08X} -> {:08X} "
                "(float {:.4g} -> {:.4g})",
                scans, label, kStart + i * 4, changes[i], first_change[i], last_change[i],
                std::byteswap(first_value[i]), std::byteswap(prev[i]), a, b);
    ++lines;
  }
  REXLOG_INFO("DOAX2 native60 popup scan {} ({}) done: {} words reported, {:.1f} ms for 60 updates", scans, label,
              lines, std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start_time).count());
  std::vector<uint32_t>().swap(prev);
  std::vector<uint32_t>().swap(first_value);
  step = -1;
}
}  // namespace native60_popup_scan
// Button auto-repeat (diagnostics): 8274B3E0(device r3, record r4) sets the
// repeat bits (record +12) from real time: initial delay float device+576,
// interval device+580. Log the settings and every repeat with real time.
REX_EXTERN(__imp__sub_8274B3E0);
REX_HOOK_RAW(sub_8274B3E0) {
  const uint32_t device = ctx.r3.u32, record = ctx.r4.u32;
  __imp__sub_8274B3E0(ctx, base);
  if (!REXCVAR_GET(doax2_native60_counter_scan)) return;
  static uint32_t lines = 0;
  static auto last = std::chrono::steady_clock::now();
  static uint32_t last_delay = 0, last_interval = 0;
  const uint32_t delay = REX_LOAD_U32(device + 576), interval = REX_LOAD_U32(device + 580);
  if ((delay != last_delay || interval != last_interval) && lines < 800) {
    ++lines;
    REXLOG_INFO("DOAX2 native60 repeat settings: device={:08X} delay={:.4f}s interval={:.4f}s", device,
                std::bit_cast<float>(delay), std::bit_cast<float>(interval));
    last_delay = delay;
    last_interval = interval;
  }
  const uint32_t repeat = REX_LOAD_U32(record + 12), held = REX_LOAD_U32(record + 0);
  if (repeat && lines < 800) {
    ++lines;
    const auto now = std::chrono::steady_clock::now();
    REXLOG_INFO("DOAX2 native60 repeat: held={:08X} repeat={:08X} ms_since_last={:.1f} frame={}", held, repeat,
                std::chrono::duration<double, std::milli>(now - last).count(), Doax2EngineFrameCount());
    last = now;
  }
}
// Menu text box 833BBB78 (824D8B98): characters are typed on when the frame
// counter +2060 is a multiple of the s16 interval +2056, so the text typed on
// twice as fast at 60. Double the interval for the call.
REX_EXTERN(__imp__sub_824D8B98);
REX_HOOK_RAW(sub_824D8B98) {
  constexpr uint32_t kInterval = 0x833BBB78 + 2056;
  const uint16_t interval = REX_LOAD_U16(kInterval);
  const bool stretch = float(REXCVAR_GET(doax2_native60_tick_scale)) == 0.5f && int16_t(interval) > 0 &&
                       int16_t(interval) < 0x4000;
  if (stretch) REX_STORE_U16(kInterval, uint16_t(interval * 2));
  __imp__sub_824D8B98(ctx, base);
  if (stretch && REX_LOAD_U16(kInterval) == uint16_t(interval * 2)) REX_STORE_U16(kInterval, interval);
}
// Menu held-direction auto-repeat: 8258ED90 / 8258EE40 / 8258EEF0 /
// 8258EFA0 (up / down / left / right, 58 call sites) return true on a press
// or when (frames held - delay r5) is a positive multiple of interval r4;
// each menu passes its own frame counts (title list: 5), so held scrolling
// ran twice as fast at 60. Scale both for the call.
inline void Native60MenuRepeatScale(PPCContext& ctx) {
  if (float(REXCVAR_GET(doax2_native60_tick_scale)) != 0.5f) return;
  double k = REXCVAR_GET(doax2_native60_menu_repeat_scale);
  if (!(k >= 1.0 && k <= 8.0)) k = 2.0;
  const int32_t interval = ctx.r4.s32, delay = ctx.r5.s32;
  if (Native60TransitionLogOn()) {
    static std::mutex mutex;
    static std::set<std::pair<int32_t, int32_t>> seen;
    std::lock_guard lock(mutex);
    if (seen.insert({interval, delay}).second && seen.size() < 64)
      REXLOG_INFO("DOAX2 native60 menu repeat: interval={} delay={} lr={:08X}", interval, delay, uint32_t(ctx.lr));
  }
  if (interval > 0 && interval < 0x4000) ctx.r4.s64 = std::max<int32_t>(1, int32_t(std::lround(k * interval)));
  if (delay > 0 && delay < 0x4000) ctx.r5.s64 = int32_t(std::lround(k * delay));
}
#define DOAX2_NATIVE60_MENU_REPEAT(name) \
  REX_EXTERN(__imp__##name); \
  REX_HOOK_RAW(name) { \
    Native60MenuRepeatScale(ctx); \
    __imp__##name(ctx, base); \
  }
DOAX2_NATIVE60_MENU_REPEAT(sub_8258ED90)
DOAX2_NATIVE60_MENU_REPEAT(sub_8258EE40)
DOAX2_NATIVE60_MENU_REPEAT(sub_8258EEF0)
DOAX2_NATIVE60_MENU_REPEAT(sub_8258EFA0)
// Menu item bounce: 824C6F58(window, transition, item, dt f1) steps a spring
// per item in the tables 83C0E828 (acc, vel, pos, target):
// acc = k1*(target - pos) - k2*vel; vel += acc*dt; pos += vel*dt, with a
// fixed dt (82064494) once per update (824C6038), so the options/images
// bounced twice as fast at 60. Halve the step (f1 = 0 calls only evaluate).
REX_EXTERN(__imp__sub_824C6F58);
REX_HOOK_RAW(sub_824C6F58) {
  if (float(REXCVAR_GET(doax2_native60_tick_scale)) == 0.5f) ctx.f1.f64 *= 0.5;
  __imp__sub_824C6F58(ctx, base);
}
REX_EXTERN(__imp__sub_825A0060);
REX_EXTERN(__imp__sub_825A37D8);
REX_HOOK_RAW(sub_825A0060) {
  native60_popup_scan::Start("open");
  __imp__sub_825A0060(ctx, base);
}
REX_HOOK_RAW(sub_825A37D8) {
  native60_popup_scan::Start("close");
  __imp__sub_825A37D8(ctx, base);
}

// Transition step 824C4450(obj, desc): log state changes with the counter and
// how many times the object stepped in this update.
REX_EXTERN(__imp__sub_824C4450);
// Menu window records 833B93D0 + n*232 carry their open/close transition at
// +164; about 20 inline starters (825A0060, 825A37D8, ...) set its counter to
// 1 with fixed durations (8 frames), and +196 (the eased value driving the
// window's elements: sub-option fades, popup boxes) follows it. Stretch every
// window transition on its first step after a start (counter still 1), so
// all menus pop in/out at the 30 FPS timing (logs 484-491).
inline bool Native60IsWindowTransition(uint32_t obj) {
  constexpr uint32_t kFirst = 0x833B93D0 + 164, kStride = 232;
  return obj >= kFirst && obj < kFirst + 16 * kStride && (obj - kFirst) % kStride == 0;
}
REX_HOOK_RAW(sub_824C4450) {
  const uint32_t obj = ctx.r3.u32;
  if (Native60IsWindowTransition(obj) && REX_LOAD_U32(obj + 8) == 1) {
    const uint32_t state = REX_LOAD_U32(obj + 0);
    if (state == 0 || state == 1 || state == 3 || state == 4) Native60DoubleInlineTransition(base, obj);
  } else if (obj == 0x833BC450u &&
             float(REXCVAR_GET(doax2_native60_tick_scale)) == 0.5f &&
             (Native60PoolHoppingActive(base) || REX_LOAD_U32(0x833B7454u) == 2u)) {
    const auto doubled = doax2::PoolDoubleInlineTextOutDuration(
        REX_LOAD_U32(obj + 0u), REX_LOAD_U32(obj + 8u),
        int16_t(REX_LOAD_U16(obj + 12u)), int16_t(REX_LOAD_U16(obj + 14u)));
    if (doubled) {
      REX_STORE_U16(obj + 14u, *doubled);
    }
  }
  const uint32_t state_before = REX_LOAD_U32(obj + 0);
  const uint32_t lr = uint32_t(ctx.lr);
  __imp__sub_824C4450(ctx, base);
  if (!Native60TransitionLogOn()) return;
  const uint32_t state_after = REX_LOAD_U32(obj + 0);
  static std::mutex mutex;
  static std::map<uint32_t, std::pair<uint64_t, uint32_t>> steps;  // obj -> (frame, count)
  const uint64_t frame = Doax2EngineFrameCount();
  uint32_t per_update;
  {
    std::lock_guard lock(mutex);
    auto& e = steps[obj];
    if (e.first != frame) e = {frame, 0};
    per_update = ++e.second;
  }
  static std::atomic<uint32_t> lines{0};
  if ((state_after != state_before || per_update == 2) && lines.fetch_add(1) < 3000)
    REXLOG_INFO("DOAX2 native60 transition step: frame={} obj={:08X} state {} -> {} counter={} in={} out={} progress={:.3f} calls_this_update={} lr={:08X}",
                frame, obj, state_before, state_after, int32_t(REX_LOAD_U32(obj + 8)),
                int16_t(REX_LOAD_U16(obj + 12)), int16_t(REX_LOAD_U16(obj + 14)),
                Native60LoadFloat(base, obj + 16), per_update, lr);
}

void ReportNative60GameStep(uint8_t* base) {
  native60_popup_scan::Update(base);
  if (!Native60WaterSlideActive(base)) {
    native60_waterslide::FlushMidpoint(base);
    native60_waterslide::ResetAll();
  }
  ApplyNative60JetIntroPacing(base);
  if (REXCVAR_GET(doax2_native60_counter_scan)) {
    Native60JetCameraDump(base);
    Native60JetIntroDump(base);
    Native60JetIntroRateScan(base);
    Native60JetTransitionScan(base);
    Native60CountModeUpdate(base);
    static uint64_t writer_updates = 0;
    if (++writer_updates % 600 == 0) ReportNative60PosWriters();
  }
  ApplyNative60PhysicsStep(base);
  if (REXCVAR_GET(doax2_native60_counter_scan)) ReportNative60StaticRegions(base);
  DumpNative60Census(base);
  if (REXCVAR_GET(doax2_native60_counter_scan)) ReportNative60HitWindows(base);
  {
    constexpr uint32_t scene = 0x839BC0F0;
    const uint32_t index = REX_LOAD_U32(scene + 968);
    const uint32_t objects = REX_LOAD_U32(scene + 928);
    const uint32_t object = objects && index < 8 ? objects + index * 4144 : 0;
    ScanNative60Counters(base, object ? REX_LOAD_U32(object + 3580) : 0, index);
  }
  GirlProbe(base);
  TraceSpikes(base);
  ReportNative60CameraState(base);
  if (float(REXCVAR_GET(doax2_native60_tick_scale)) == 1.0f) return;
  static uint64_t frames = 0;
  if (++frames != 1 && frames % 600 != 0) return;
  REXLOG_INFO("DOAX2 native60 game step: frames={} base={} modifier={} "
              "step={} tick_unit={}",
              frames, Native60LoadFloat(base, kNative60BaseSpeed),
              Native60LoadFloat(base, kNative60SpeedModifier),
              Native60LoadFloat(base, kNative60GameStep),
              Native60LoadFloat(base, kNative60TickUnit));
}

// Immediate children of 8258E500. Each wrapper only compares the selected
// recurring manager's phase before and after the original guest call. This
// localizes the +1 write without altering update order or guest memory.
#define DOAX2_NATIVE60_CHILD_PROBE(name) \
  REX_EXTERN(__imp__##name); \
  REX_HOOK_RAW(name) { \
    Native60WriterProbeScope native60_probe_scope(base, #name); \
    const auto native60_phase_before = SnapshotNative60Phase(base); \
    __imp__##name(ctx, base); \
    ReportNative60PhaseBoundary(base, #name, native60_phase_before); \
  }
DOAX2_NATIVE60_CHILD_PROBE(sub_82782F78)
DOAX2_NATIVE60_CHILD_PROBE(sub_82782C60)
// Fiber scheduler 8258CC00: 24 slots at 834A3258 (28 bytes; +0 flags, +4
// wait count decremented once per call while positive). Scripted fibers
// sleep "N frames" authored at 30 Hz (lead-in camera cuts ran 44 updates
// where the original takes 49 frames = 1.64 s). With the base speed scaled,
// hold decrements of waits > 1 on alternate calls; waits of 1 ("resume next
// frame") are untouched so per-frame fibers keep running at 60 Hz.
struct Native60FiberWaits {
  std::array<uint32_t, 24> before{};
  bool active = false;
};
Native60FiberWaits Native60FiberWaitsBegin(uint8_t* base) {
  Native60FiberWaits waits;
  if (float(REXCVAR_GET(doax2_native60_tick_scale)) != 0.5f) return waits;
  waits.active = true;
  for (uint32_t i = 0; i < 24; ++i)
    waits.before[i] = REX_LOAD_U32(0x834A3258 + i * 28 + 4);
  return waits;
}
void Native60FiberWaitsEnd(uint8_t* base, const Native60FiberWaits& waits) {
  if (!waits.active) return;
  static bool hold = false;
  hold = !hold;
  if (!hold) return;
  uint32_t held = 0;
  for (uint32_t i = 0; i < 24; ++i) {
    const int32_t before = int32_t(waits.before[i]);
    const uint32_t address = 0x834A3258 + i * 28 + 4;
    if (before > 1 && int32_t(REX_LOAD_U32(address)) == before - 1) {
      REX_STORE_U32(address, uint32_t(before));
      ++held;
    }
  }
  static uint64_t total = 0, lines = 0;
  total += held;
  if (held && (++lines <= 8 || lines % 600 == 0))
    REXLOG_INFO("DOAX2 native60 fiber waits held: held={} total={}", held,
                total);
}

// Fiber slot census (diagnostics): which scheduler slots are active, their
// fiber handles, and how often each resumes, to separate scripted-sequence
// fibers (intros/lead-ins that count frames themselves with wait 1) from
// per-frame system fibers such as the camera.
void ReportNative60FiberSlots(uint8_t* base) {
  if (!REXCVAR_GET(doax2_native60_counter_scan)) return;
  constexpr uint32_t kTable = 0x834A3258;
  static std::array<uint32_t, 24> last_fiber{}, runs{};
  static std::array<uint32_t, 24> last_wait{};
  static uint32_t calls = 0;
  ++calls;
  for (uint32_t i = 0; i < 24; ++i) {
    const uint32_t flags = REX_LOAD_U32(kTable + i * 28);
    const uint32_t wait = REX_LOAD_U32(kTable + i * 28 + 4);
    const uint32_t fiber = (flags & 1) ? REX_LOAD_U32(kTable + i * 28 + 8) : 0;
    if (fiber != last_fiber[i]) {
      REXLOG_INFO("DOAX2 native60 fiber slot {} {}: fiber={:08X} flags={:08X} "
                  "engine_frame={}", i, fiber ? "started" : "stopped",
                  fiber ? fiber : last_fiber[i], flags, Doax2EngineFrameCount());
      last_fiber[i] = fiber;
      runs[i] = 0;
    }
    // A slot that shows wait 0 after the scheduler ran this update resumed.
    if (fiber && wait == 0) ++runs[i];
    last_wait[i] = wait;
  }
  if (calls % 300 != 0) return;
  std::string line;
  for (uint32_t i = 0; i < 24; ++i)
    if (last_fiber[i])
      line += fmt::format(" [{}:{:08X} runs={} wait={}]", i, last_fiber[i], runs[i],
                          last_wait[i]);
  REXLOG_INFO("DOAX2 native60 fiber slots (300 updates):{}", line);
  runs = {};
}

REX_EXTERN(__imp__sub_8258CC00);
REX_HOOK_RAW(sub_8258CC00) {
  // Test G (intro bisect 7): during the Niki Marina intro (racer 0 race
  // state 0) the intro-time script slots 1, 9 and 12 (frame-counting waits
  // 826CC5CC / 82511C24) resume only on alternate updates.
  if (REXCVAR_GET(doax2_native60_intro_bisect) == 7 &&
      float(REXCVAR_GET(doax2_native60_tick_scale)) == 0.5f && Native60JetRaceActive() &&
      REX_LOAD_U32(0x834D8CA0 + 16) == 0) {
    static bool hold_g = false;
    hold_g = !hold_g;
    if (hold_g) {
      for (uint32_t i : {1u, 9u, 12u}) {
        const uint32_t entry = kNative60FiberTable + i * 28;
        const uint32_t flags = REX_LOAD_U32(entry);
        if (!(flags & 1) || (flags & 2)) continue;
        if (int32_t(REX_LOAD_U32(entry + 4)) <= 1) REX_STORE_U32(entry + 4, 2);
      }
    }
  }
  if (Native60ScriptFibersThrottled()) {
    // On alternate updates, keep script fibers that would resume now asleep
    // for one more update (wait 1 -> 2), so they run at the original 30 Hz.
    static bool hold = false;
    hold = !hold;
    if (hold) {
      uint32_t delayed = 0;
      for (uint32_t i = 0; i < 24; ++i) {
        if (Native60IsSystemFiberSlot(i)) continue;
        const uint32_t entry = kNative60FiberTable + i * 28;
        const uint32_t flags = REX_LOAD_U32(entry);
        if (!(flags & 1) || (flags & 2)) continue;
        const int32_t wait = int32_t(REX_LOAD_U32(entry + 4));
        if (wait > 1) continue;
        REX_STORE_U32(entry + 4, 2);
        ++delayed;
      }
      static uint64_t lines = 0;
      if (delayed && (++lines <= 4 || lines % 1800 == 0))
        REXLOG_INFO("DOAX2 native60 script fibers paced to 30 Hz: delayed={}",
                    delayed);
    }
  }
  const auto native60_fiber_waits = Native60FiberWaitsBegin(base);
  const auto phase_before = SnapshotNative60Phase(base);
  const auto scheduler_before = SnapshotNative60Scheduler(base);
  const auto camera_before = SnapshotNative60Camera(base);
  const uint32_t native60_index_before_sub_8258CC00 = Native60SceneIndex(base);
  __imp__sub_8258CC00(ctx, base);
  Native60SceneIndexCheck(base, "sub_8258CC00", native60_index_before_sub_8258CC00);
  Native60FiberWaitsEnd(base, native60_fiber_waits);
  ReportNative60FiberSlots(base);
  ReportNative60Scheduler(base, scheduler_before);
  ReportNative60Camera(base, "sub_8258CC00", camera_before, 0);
  ReportNative60PhaseBoundary(base, "sub_8258CC00", phase_before);
}
REX_EXTERN(__imp__sub_82783210);
REX_HOOK_RAW(sub_82783210) {
  // Yield-site census (diagnostics): a yield is a switch from inside a
  // fiber slot back to the scheduler fiber (834A3254). The return address
  // identifies the wait loop; intro/READY-GO loops can then be paced
  // individually without slowing the gameplay fibers.
  if (REXCVAR_GET(doax2_native60_counter_scan)) {
    const int32_t slot = int32_t(REX_LOAD_U32(kNative60FiberCurrent));
    if (slot >= 0 && slot < 24 && ctx.r3.u32 == REX_LOAD_U32(0x834A3254)) {
      const uint32_t site = uint32_t(ctx.lr);
      const uint32_t wait = REX_LOAD_U32(kNative60FiberTable + slot * 28 + 4);
      static std::mutex mutex;
      static std::map<std::pair<int32_t, uint32_t>, uint64_t> counts;
      static std::set<std::pair<int32_t, uint32_t>> seen;
      std::lock_guard lock(mutex);
      const auto key = std::make_pair(slot, site);
      ++counts[key];
      if (seen.insert(key).second) {
        constexpr uint32_t scene = 0x839BC0F0;
        const uint32_t index = REX_LOAD_U32(scene + 968);
        const uint32_t objects = REX_LOAD_U32(scene + 928);
        const uint32_t object = objects && index < 8 ? objects + index * 4144 : 0;
        REXLOG_INFO("DOAX2 native60 yield site new: slot={} site={:08X} wait={} "
                    "camera_mode={} camera_index={} engine_frame={}",
                    slot, site, int32_t(wait),
                    object ? REX_LOAD_U32(object + 3580) : 0, index,
                    Doax2EngineFrameCount());
      }
      static uint64_t last_report = 0;
      const uint64_t frame = Doax2EngineFrameCount();
      if (frame >= last_report + 300) {
        last_report = frame;
        std::string line;
        for (const auto& [k, v] : counts)
          line += fmt::format(" [{}:{:08X}={}]", k.first, k.second, v);
        REXLOG_INFO("DOAX2 native60 yield sites (300 updates):{}", line);
        counts.clear();
      }
    }
  }
  const bool probe = REXCVAR_GET(doax2_time_source_probe);
  const auto before = SnapshotNative60Camera(base);
  uint32_t slot_index = 24, callback = 0, wait = 0;
  if (probe) {
    for (uint32_t i = 0; i < 24; ++i) {
      constexpr uint32_t table = 0x834A3258;
      const uint32_t slot = table + i * 28;
      if (REX_LOAD_U32(slot + 8) != ctx.r3.u32) continue;
      slot_index = i;
      callback = REX_LOAD_U32(slot + 12);
      wait = REX_LOAD_U32(slot + 4);
      break;
    }
  }
  __imp__sub_82783210(ctx, base);
  if (!probe || slot_index == 24) return;
  const auto after = SnapshotNative60Camera(base);
  if (before.first == after.first && before.second == after.second) return;
  static thread_local uint64_t camera_writes = 0;
  ++camera_writes;
  if (camera_writes <= 8 || camera_writes % 120 == 0)
    REXLOG_INFO("DOAX2 native60 fiber camera write: changes={} slot={} "
                "callback={:08X} wait_at_resume={} first_changed={} "
                "second_changed={} first_pos_before={} first_pos_after={}; "
                "guest callback identity only",
                camera_writes, slot_index, callback, static_cast<int32_t>(wait),
                before.first != after.first, before.second != after.second,
                std::bit_cast<float>(before.first_position_bits),
                std::bit_cast<float>(after.first_position_bits));
}
#define DOAX2_NATIVE60_CAMERA_CHILD(name, site) \
  REX_EXTERN(__imp__##name); \
  REX_HOOK_RAW(name) { \
    Native60WriterProbeScope native60_probe_scope(base, #name); \
    const auto camera_before = SnapshotNative60Camera(base); \
    const uint32_t native60_index_before = Native60SceneIndex(base); \
    __imp__##name(ctx, base); \
    Native60SceneIndexCheck(base, #name, native60_index_before); \
    ReportNative60Camera(base, #name, camera_before, site); \
  }
DOAX2_NATIVE60_CAMERA_CHILD(sub_82418280, 2)
DOAX2_NATIVE60_CAMERA_CHILD(sub_82418AA8, 3)
REX_EXTERN(__imp__sub_82417ED8);
REX_HOOK_RAW(sub_82417ED8) {
  Native60WriterProbeScope native60_probe_scope(base, "sub_82417ED8");
  const auto camera_before = SnapshotNative60Camera(base);
  const uint32_t record = ctx.r3.u32;
  const uint32_t table = REX_LOAD_U32(0x839BC0F0 + 932);
  const uint32_t offset = record - table;
  const bool correct = REXCVAR_GET(doax2_native60_scene_counters_half) &&
                       table && record >= table && offset < 4 * 60 &&
                       offset % 60 == 0;
  static thread_local doax2::Native60SceneCounterCadence cadence;
  const auto advance = correct ? cadence.Advance(record) : std::nullopt;
  std::array<uint32_t, 14> counters_before{};
  if (advance == false)
    for (uint32_t i = 0; i < counters_before.size(); ++i)
      counters_before[i] = REX_LOAD_U32(record + i * 4);
  __imp__sub_82417ED8(ctx, base);
  uint32_t held = 0;
  if (advance == false) {
    for (uint32_t i = 0; i < counters_before.size(); ++i) {
      const uint32_t address = record + i * 4;
      if (REX_LOAD_U32(address) == counters_before[i] + 1) {
        REX_STORE_U32(address, counters_before[i]);
        ++held;
      }
    }
  }
  if (advance.has_value()) {
    static thread_local uint64_t calls = 0, held_calls = 0,
                                 held_fields = 0;
    ++calls;
    held_calls += !*advance;
    held_fields += held;
    if (calls <= 8 || calls % 480 == 0)
      REXLOG_INFO("DOAX2 native60 scene counter correction: calls={} "
                  "held_calls={} held_fields={} record={:08X} "
                  "advance_this_call={}; opt-in original function executed",
                  calls, held_calls, held_fields, record, *advance);
  }
  ReportNative60Camera(base, "sub_82417ED8", camera_before, 4);
}
DOAX2_NATIVE60_CAMERA_CHILD(sub_824183F0, 5)
REX_EXTERN(__imp__sub_8241A630);
REX_HOOK_RAW(sub_8241A630) {
  Native60WriterProbeScope native60_probe_scope(base, "sub_8241A630");
  const auto camera_before = SnapshotNative60Camera(base);
  const bool probe = REXCVAR_GET(doax2_time_source_probe);
  const uint32_t object = ctx.r3.u32;
  const uint32_t timeline_before = probe ? REX_LOAD_U32(object + 3540) : 0;
  const uint32_t active = probe ? REX_LOAD_U32(object + 3620) : 0;
  const uint32_t mode = probe ? REX_LOAD_U32(object + 3580) : 0;
  __imp__sub_8241A630(ctx, base);
  ReportNative60Camera(base, "sub_8241A630", camera_before, 6);
  if (!probe || !active) return;
  const uint32_t timeline_after = REX_LOAD_U32(object + 3540);
  static thread_local uint64_t calls = 0, changes = 0;
  ++calls;
  changes += timeline_before != timeline_after;
  if (calls <= 8 || calls % 512 == 0)
    REXLOG_INFO("DOAX2 native60 scene object timeline: calls={} changed={} "
                "object={:08X} mode={} before={} after={} camera_output_changed={}; "
                "read-only",
                calls, changes, object, mode,
                std::bit_cast<float>(timeline_before),
                std::bit_cast<float>(timeline_after),
                camera_before.first != SnapshotNative60Camera(base).first);
}
DOAX2_NATIVE60_CAMERA_CHILD(sub_824187E0, 7)
DOAX2_NATIVE60_CAMERA_CHILD(sub_824186C8, 8)
#undef DOAX2_NATIVE60_CAMERA_CHILD
#define DOAX2_NATIVE60_OBJECT_CHILD(name, site) \
  REX_EXTERN(__imp__##name); \
  REX_HOOK_RAW(name) { \
    Native60WriterProbeScope native60_probe_scope(base, #name); \
    const uint32_t selected = Native60SelectedCameraObject(base); \
    const uint32_t object = selected == ctx.r3.u32 ? selected : 0; \
    const auto before = SnapshotNative60ObjectCamera(base, object); \
    __imp__##name(ctx, base); \
    ReportNative60ObjectCamera(base, #name, object, before, site); \
  }
DOAX2_NATIVE60_OBJECT_CHILD(sub_8241CD58, 0)
REX_EXTERN(__imp__sub_8241D038);
REX_HOOK_RAW(sub_8241D038) {
  Native60WriterProbeScope native60_probe_scope(base, "sub_8241D038");
  const uint32_t object = ctx.r3.u32;
  const bool correct = REXCVAR_GET(doax2_native60_scene_timeline_half) &&
                       IsNative60SceneObject(base, object);
  const uint32_t before_bits = correct ? REX_LOAD_U32(object + 3540) : 0;
  const uint32_t selected = Native60SelectedCameraObject(base);
  const uint32_t observed = selected == object ? selected : 0;
  const auto before = SnapshotNative60ObjectCamera(base, observed);
  __imp__sub_8241D038(ctx, base);
  if (correct) {
    const float native_after =
        std::bit_cast<float>(REX_LOAD_U32(object + 3540));
    const auto corrected = doax2::HalfExpectedNativePhaseStep(
        std::bit_cast<float>(before_bits), native_after, 1.0f);
    if (corrected) {
      REX_STORE_U32(object + 3540, std::bit_cast<uint32_t>(*corrected));
      static std::atomic<uint64_t> corrections{0};
      const auto count = corrections.fetch_add(1, std::memory_order_relaxed) + 1;
      if (count <= 8 || count % 512 == 0)
        REXLOG_INFO("DOAX2 native60 scene timeline correction: calls={} "
                    "object={:08X} before={} native_after={} corrected_after={}; "
                    "original update and later pose evaluation still run",
                    count, object, std::bit_cast<float>(before_bits),
                    native_after, *corrected);
    }
  }
  ReportNative60ObjectCamera(base, "sub_8241D038", observed, before, 1);
}
DOAX2_NATIVE60_OBJECT_CHILD(sub_82431050, 2)
DOAX2_NATIVE60_OBJECT_CHILD(sub_8241B1E0, 3)
DOAX2_NATIVE60_OBJECT_CHILD(sub_8241B640, 4)
DOAX2_NATIVE60_OBJECT_CHILD(sub_8241EB78, 5)
DOAX2_NATIVE60_OBJECT_CHILD(sub_8241B748, 6)
DOAX2_NATIVE60_OBJECT_CHILD(sub_8241D278, 7)
REX_EXTERN(__imp__sub_8241E330);
REX_HOOK_RAW(sub_8241E330) {
  Native60WriterProbeScope native60_probe_scope(base, "sub_8241E330");
  const uint32_t cam_obj = ctx.r3.u32;
  const uint32_t selected = Native60SelectedCameraObject(base);
  const uint32_t object = selected == cam_obj ? selected : 0;
  const auto before = SnapshotNative60ObjectCamera(base, object);
  const bool pace = Native60VolleyCameraScaled(base) && cam_obj != 0u;
  uint32_t cam_slot = doax2::kCamManualSlotCount;
  uint32_t zoom_addr = 0;
  uint32_t roll_addr = 0;
  float zoom_before = 0.0f;
  float roll_before = 0.0f;
  if (pace) {
    cam_slot = REX_LOAD_U32(cam_obj + 3556);
    if (cam_slot < doax2::kCamManualSlotCount) {
      zoom_addr = doax2::kCamManualZoomBaseAddr + cam_slot * 4u;
      roll_addr = doax2::kCamManualRollBaseAddr + cam_slot * 4u;
      zoom_before = Native60LoadFloat(base, zoom_addr);
      roll_before = Native60LoadFloat(base, roll_addr);
    }
  }
  __imp__sub_8241E330(ctx, base);
  if (pace && cam_slot < doax2::kCamManualSlotCount) {
    const float zoom_after = Native60LoadFloat(base, zoom_addr);
    const float roll_after = Native60LoadFloat(base, roll_addr);
    const float out_zoom = Native60LoadFloat(base, cam_obj + 3948);
    const float out_roll = Native60LoadFloat(base, cam_obj + 3972);
    const float paced_zoom = doax2::PaceManualOrbitAxis(zoom_before, zoom_after);
    const float paced_roll = doax2::PaceManualOrbitAxis(roll_before, roll_after);
    if (paced_zoom != zoom_after) {
      const uint32_t bits = std::bit_cast<uint32_t>(paced_zoom);
      REX_STORE_U32(zoom_addr, bits);
      if (out_zoom == zoom_after) REX_STORE_U32(cam_obj + 3948, bits);
    }
    if (paced_roll != roll_after) {
      const uint32_t bits = std::bit_cast<uint32_t>(paced_roll);
      REX_STORE_U32(roll_addr, bits);
      if (out_roll == roll_after) REX_STORE_U32(cam_obj + 3972, bits);
    }
  }
  ReportNative60ObjectCamera(base, "sub_8241E330", object, before, 8);
}
REX_EXTERN(__imp__sub_8241BFE0);
REX_HOOK_RAW(sub_8241BFE0) {
  Native60WriterProbeScope native60_probe_scope(base, "sub_8241BFE0");
  const uint32_t cam_obj = ctx.r3.u32;
  const uint32_t selected = Native60SelectedCameraObject(base);
  const uint32_t object = selected == cam_obj ? selected : 0;
  const auto before = SnapshotNative60ObjectCamera(base, object);
  struct CamImpulseState {
    uint32_t cam = 0;
    doax2::Native60PreHoldPtr ptr_hold;
    std::array<doax2::Native60PreHoldCounter, doax2::kCamImpulseChannelCount> ch_elapsed{};
    CamImpulseState() {
      for (auto& c : ch_elapsed) c.Reset(false);
    }
  };
  static std::array<CamImpulseState, 4> states{};
  static size_t next_evict = 0;
  const bool pace = Native60VolleyCameraScaled(base) && cam_obj != 0u;
  CamImpulseState* state = nullptr;
  doax2::Native60PreHoldU32Plan ptr_plan{};
  std::array<bool, doax2::kCamImpulseChannelCount> active_before{};
  std::array<doax2::Native60PreHoldPlan, doax2::kCamImpulseChannelCount> elapsed_plan{};
  std::array<int32_t, doax2::kCamImpulseChannelCount> period_before{};
  std::array<int32_t, doax2::kCamImpulseChannelCount> period_pre{};
  if (pace) {
    for (auto& s : states) {
      if (s.cam == cam_obj) {
        state = &s;
        break;
      }
    }
    if (!state) {
      for (auto& s : states) {
        if (s.cam == 0u) {
          state = &s;
          break;
        }
      }
      if (!state) {
        state = &states[next_evict % states.size()];
        ++next_evict;
      }
      *state = CamImpulseState{};
      state->cam = cam_obj;
    }
    const uint32_t ptr_before = REX_LOAD_U32(cam_obj + doax2::kCamImpulsePtrOffset);
    const uint32_t cur_script = REX_LOAD_U32(cam_obj + doax2::kCamImpulseCurScriptOffset);
    const uint32_t req_script = REX_LOAD_U32(cam_obj + doax2::kCamImpulseReqScriptOffset);
    const bool no_new_req =
        req_script == doax2::kCamImpulseScriptNone || req_script == cur_script;
    ptr_plan = state->ptr_hold.PrepareAdvance(ptr_before, 4u, ptr_before != 0u && no_new_req);
    if (ptr_plan.held) {
      REX_STORE_U32(cam_obj + doax2::kCamImpulsePtrOffset, ptr_plan.pre_value);
    }
    for (uint32_t k = 0; k < doax2::kCamImpulseChannelCount; ++k) {
      const uint32_t ch_base =
          cam_obj + doax2::kCamImpulseChannelBaseOffset + k * doax2::kCamImpulseChannelStride;
      active_before[k] = REX_LOAD_U32(ch_base + 24u) != 0u;
      if (active_before[k]) {
        const int32_t elapsed = int32_t(REX_LOAD_U32(ch_base + 20u));
        elapsed_plan[k] = state->ch_elapsed[k].PrepareIncrement(elapsed);
        if (elapsed_plan[k].held) {
          REX_STORE_U32(ch_base + 20u, uint32_t(elapsed_plan[k].pre_value));
        }
        period_before[k] = int32_t(REX_LOAD_U32(ch_base - 28u));
        period_pre[k] = doax2::PaceCameraImpulsePeriod(period_before[k]);
        if (period_pre[k] != period_before[k]) {
          REX_STORE_U32(ch_base - 28u, uint32_t(period_pre[k]));
        }
      } else {
        state->ch_elapsed[k].Reset(false);
      }
    }
  }
  __imp__sub_8241BFE0(ctx, base);
  if (pace && state) {
    const uint32_t ptr_after = REX_LOAD_U32(cam_obj + doax2::kCamImpulsePtrOffset);
    const uint32_t ptr_final = state->ptr_hold.CommitAdvance(ptr_plan, ptr_after, 4u);
    if (ptr_final != ptr_after) {
      REX_STORE_U32(cam_obj + doax2::kCamImpulsePtrOffset, ptr_final);
    }
    for (uint32_t k = 0; k < doax2::kCamImpulseChannelCount; ++k) {
      if (!active_before[k]) continue;
      const uint32_t ch_base =
          cam_obj + doax2::kCamImpulseChannelBaseOffset + k * doax2::kCamImpulseChannelStride;
      if (period_pre[k] != period_before[k] &&
          int32_t(REX_LOAD_U32(ch_base - 28u)) == period_pre[k]) {
        REX_STORE_U32(ch_base - 28u, uint32_t(period_before[k]));
      }
      const int32_t elapsed_after = int32_t(REX_LOAD_U32(ch_base + 20u));
      const int32_t elapsed_final =
          state->ch_elapsed[k].CommitIncrement(elapsed_plan[k], elapsed_after);
      if (elapsed_final != elapsed_after) {
        REX_STORE_U32(ch_base + 20u, uint32_t(elapsed_final));
      }
    }
  }
  ReportNative60ObjectCamera(base, "sub_8241BFE0", object, before, 9);
}
DOAX2_NATIVE60_OBJECT_CHILD(sub_8241BC30, 10)
REX_EXTERN(__imp__sub_8241C360);
REX_HOOK_RAW(sub_8241C360) {
  Native60WriterProbeScope native60_probe_scope(base, "sub_8241C360");
  const uint32_t cam_obj = ctx.r3.u32;
  const uint32_t selected = Native60SelectedCameraObject(base);
  const uint32_t object = selected == cam_obj ? selected : 0;
  const auto before = SnapshotNative60ObjectCamera(base, object);
  std::array<uint32_t, 16> words_before{};
  if (object)
    for (uint32_t i = 0; i < words_before.size(); ++i)
      words_before[i] = REX_LOAD_U32(object + 192 + i * 4);
  struct CamSwayState {
    uint32_t cam = 0;
    doax2::CameraSwayChannel60 ch_a;
    doax2::CameraSwayChannel60 ch_b;
  };
  static std::array<CamSwayState, 4> sway_states{};
  static size_t sway_evict = 0;
  const bool pace = Native60VolleyCameraScaled(base) && cam_obj != 0u;
  CamSwayState* sway = nullptr;
  doax2::CameraSwayPlan plan_a{};
  doax2::CameraSwayPlan plan_b{};
  float a0_before = 0.0f, a1_before = 0.0f, da = 0.0f;
  float b0_before = 0.0f, b1_before = 0.0f, db = 0.0f;
  if (pace) {
    for (auto& s : sway_states) {
      if (s.cam == cam_obj) {
        sway = &s;
        break;
      }
    }
    if (!sway) {
      for (auto& s : sway_states) {
        if (s.cam == 0u) {
          sway = &s;
          break;
        }
      }
      if (!sway) {
        sway = &sway_states[sway_evict % sway_states.size()];
        ++sway_evict;
      }
      *sway = CamSwayState{};
      sway->cam = cam_obj;
    }
    a0_before = Native60LoadFloat(base, cam_obj + 2944);
    a1_before = Native60LoadFloat(base, cam_obj + 2948);
    da = Native60LoadFloat(base, cam_obj + 2976);
    b0_before = Native60LoadFloat(base, cam_obj + 2960);
    b1_before = Native60LoadFloat(base, cam_obj + 2964);
    db = Native60LoadFloat(base, cam_obj + 2980);
    plan_a = sway->ch_a.Prepare(int32_t(REX_LOAD_U32(cam_obj + 3056)),
                                int32_t(REX_LOAD_U32(cam_obj + 2984)), true);
    plan_b = sway->ch_b.Prepare(int32_t(REX_LOAD_U32(cam_obj + 3060)),
                                int32_t(REX_LOAD_U32(cam_obj + 2988)), false);
    if (plan_a.active) REX_STORE_U32(cam_obj + 2984, uint32_t(plan_a.pre_duration));
    if (plan_b.active) REX_STORE_U32(cam_obj + 2988, uint32_t(plan_b.pre_duration));
  }
  __imp__sub_8241C360(ctx, base);
  if (pace && sway) {
    const auto com_a = sway->ch_a.Commit(plan_a, int32_t(REX_LOAD_U32(cam_obj + 3056)),
                                         int32_t(REX_LOAD_U32(cam_obj + 2984)));
    if (com_a.write_counter) REX_STORE_U32(cam_obj + 3056, uint32_t(com_a.counter));
    if (com_a.write_duration) REX_STORE_U32(cam_obj + 2984, uint32_t(com_a.duration));
    const auto com_b = sway->ch_b.Commit(plan_b, int32_t(REX_LOAD_U32(cam_obj + 3060)),
                                         int32_t(REX_LOAD_U32(cam_obj + 2988)));
    if (com_b.write_counter) REX_STORE_U32(cam_obj + 3060, uint32_t(com_b.counter));
    if (com_b.write_duration) REX_STORE_U32(cam_obj + 2988, uint32_t(com_b.duration));
    if (auto v = doax2::PaceExponentialDampIfMatched(
            a0_before, Native60LoadFloat(base, cam_obj + 2944), da)) {
      REX_STORE_U32(cam_obj + 2944, std::bit_cast<uint32_t>(*v));
    }
    if (auto v = doax2::PaceExponentialDampIfMatched(
            a1_before, Native60LoadFloat(base, cam_obj + 2948), da)) {
      REX_STORE_U32(cam_obj + 2948, std::bit_cast<uint32_t>(*v));
    }
    if (auto v = doax2::PaceExponentialDampIfMatched(
            b0_before, Native60LoadFloat(base, cam_obj + 2960), db)) {
      REX_STORE_U32(cam_obj + 2960, std::bit_cast<uint32_t>(*v));
    }
    if (auto v = doax2::PaceExponentialDampIfMatched(
            b1_before, Native60LoadFloat(base, cam_obj + 2964), db)) {
      REX_STORE_U32(cam_obj + 2964, std::bit_cast<uint32_t>(*v));
    }
  }
  ReportNative60ObjectCamera(base, "sub_8241C360", object, before, 11);
  if (!object) return;
  uint32_t changed_mask = 0, first_changed = 16, first_after = 0;
  for (uint32_t i = 0; i < words_before.size(); ++i) {
    const uint32_t after = REX_LOAD_U32(object + 192 + i * 4);
    if (after == words_before[i]) continue;
    changed_mask |= 1u << i;
    if (first_changed == 16) {
      first_changed = i;
      first_after = after;
    }
  }
  static thread_local uint64_t calls = 0, changed_calls = 0;
  ++calls;
  changed_calls += changed_mask != 0;
  if (calls <= 8 || calls % 60 == 0)
    REXLOG_INFO("DOAX2 native60 camera recurrence: calls={} changed_calls={} "
                "object={:08X} changed_mask={:04X} first_word={} "
                "first_before={} first_after={}; "
                "read-only",
                calls, changed_calls, object, changed_mask, first_changed,
                first_changed == 16 ? 0.0f :
                    std::bit_cast<float>(words_before[first_changed]),
                std::bit_cast<float>(first_after));
}
REX_EXTERN(__imp__sub_8241AF08);
REX_HOOK_RAW(sub_8241AF08) {
  Native60WriterProbeScope native60_probe_scope(base, "sub_8241AF08");
  const uint32_t selected = Native60SelectedCameraObject(base);
  const uint32_t object = selected == ctx.r3.u32 ? selected : 0;
  const auto before = SnapshotNative60ObjectCamera(base, object);
  static thread_local uint32_t last_object = 0;
  static thread_local std::array<uint32_t, 16> last_evaluated{};
  static thread_local std::array<uint32_t, 16> last_auxiliary{};
  static thread_local Native60ObjectCameraSnapshot last_before{};
  static thread_local uint64_t selected_calls = 0;
  static thread_local uint64_t source_changed_calls = 0;
  static thread_local uint64_t evaluated_changed_calls = 0;
  static thread_local uint64_t auxiliary_changed_calls = 0;
  static thread_local uint64_t motion_changed_calls = 0;
  static thread_local uint32_t evaluated_changed_words = 0;
  static thread_local uint32_t auxiliary_changed_words = 0;
  uint32_t evaluated_cross_mask = 0, auxiliary_cross_mask = 0;
  std::array<uint32_t, 16> current_evaluated{}, current_auxiliary{};
  if (object) {
    for (uint32_t i = 0; i < 16; ++i) {
      current_evaluated[i] = REX_LOAD_U32(object + 192 + i * 4);
      current_auxiliary[i] = REX_LOAD_U32(object + 704 + i * 4);
      if (object == last_object &&
          current_evaluated[i] != last_evaluated[i])
        evaluated_cross_mask |= 1u << i;
      if (object == last_object &&
          current_auxiliary[i] != last_auxiliary[i])
        auxiliary_cross_mask |= 1u << i;
    }
  }
  __imp__sub_8241AF08(ctx, base);
  ReportNative60ObjectCamera(base, "sub_8241AF08", object, before, 12);
  if (!object) return;
  ++selected_calls;
  if (object == last_object) {
    source_changed_calls += before.source != last_before.source;
    evaluated_changed_calls += before.evaluated != last_before.evaluated;
    auxiliary_changed_calls += before.auxiliary != last_before.auxiliary;
    motion_changed_calls += before.motion_inputs != last_before.motion_inputs;
    evaluated_changed_words |= evaluated_cross_mask;
    auxiliary_changed_words |= auxiliary_cross_mask;
  }
  if (selected_calls <= 8 || selected_calls % 120 == 0)
    REXLOG_INFO("DOAX2 native60 camera inputs: calls={} object={:08X} "
                "evaluated_cross_mask={:04X} auxiliary_cross_mask={:04X} "
                "cumulative_source_changes={} evaluated_changes={} "
                "auxiliary_changes={} motion_changes={} "
                "evaluated_words={:04X} auxiliary_words={:04X} "
                "source_hash={:016X} evaluated_hash={:016X} "
                "auxiliary_hash={:016X}; read-only",
                selected_calls, object, evaluated_cross_mask,
                auxiliary_cross_mask, source_changed_calls,
                evaluated_changed_calls, auxiliary_changed_calls,
                motion_changed_calls, evaluated_changed_words,
                auxiliary_changed_words, before.source, before.evaluated,
                before.auxiliary);
  last_object = object;
  last_before = before;
  last_evaluated = current_evaluated;
  last_auxiliary = current_auxiliary;
}
DOAX2_NATIVE60_OBJECT_CHILD(sub_8241D600, 13)
DOAX2_NATIVE60_OBJECT_CHILD(sub_82421118, 14)
DOAX2_NATIVE60_OBJECT_CHILD(sub_82421680, 15)
struct Native60TrackSampleContext {
  uint32_t phase_index = 0;
  uint32_t limit = 0;
  float fraction = 0;
};
static thread_local Native60TrackSampleContext native60_track_sample;
REX_EXTERN(__imp__sub_82417810);
REX_HOOK_RAW(sub_82417810) {
  const auto sample = native60_track_sample;
  const bool fractional = sample.fraction > 0 &&
                          ctx.r3.u32 == sample.phase_index &&
                          ctx.r4.u32 == sample.limit &&
                          sample.phase_index + 1 < sample.limit;
  if (!fractional) {
    __imp__sub_82417810(ctx, base);
    return;
  }
  PPCContext next = ctx;
  next.r3.u64 = sample.phase_index + 1;
  // Run the real guest invocation last so its stack/register side effects
  // remain the authoritative ones for the caller.
  __imp__sub_82417810(next, base);
  __imp__sub_82417810(ctx, base);
  const double current_value = ctx.f1.f64;
  ctx.f1.f64 = double(float(current_value + sample.fraction *
                          (next.f1.f64 - current_value)));
  static thread_local uint64_t samples = 0;
  if (++samples <= 6 || samples % 120 == 0)
    REXLOG_INFO("DOAX2 native60 fractional track sample: calls={} "
                "index={} fraction={} limit={} native={} next={} output={}; "
                "original track curve evaluated twice, no frame replay",
                samples, sample.phase_index, sample.fraction, sample.limit,
                current_value, next.f1.f64, ctx.f1.f64);
}
REX_EXTERN(__imp__sub_82421CF8);
REX_HOOK_RAW(sub_82421CF8) {
  Native60WriterProbeScope native60_probe_scope(base, "sub_82421CF8");
  const uint32_t object = Native60SelectedCameraObject(base);
  const uint32_t track = ctx.r4.u32;
  const uint32_t slot = object && track == object + 832 ? 0 :
                        object && track == object + 1024 ? 1 : 2;
  const uint32_t observed = slot < 2 && object == ctx.r3.u32 ? object : 0;
  const auto camera_before = SnapshotNative60ObjectCamera(base, observed);
  constexpr std::array<uint32_t, 9> offsets =
      {64, 68, 72, 112, 124, 128, 132, 136, 140};
  std::array<uint32_t, offsets.size()> before{};
  if (observed)
    for (uint32_t i = 0; i < offsets.size(); ++i)
      before[i] = REX_LOAD_U32(track + offsets[i]);
  const auto prior_sample = native60_track_sample;
  native60_track_sample = {};
  // With the base speed scaled, 82421CF8 itself advances phase by the
  // fractional game step, but its curve lookup truncates to an integer
  // index. Sample the authored curve fractionally for every scene object's
  // tracks so motion changes each 60 Hz update instead of every other one.
  const bool scaled_speed = float(REXCVAR_GET(doax2_native60_tick_scale)) != 1.0f;
  const uint32_t scene_object = ctx.r3.u32;
  if (scaled_speed && IsNative60SceneObject(base, scene_object) &&
      (track == scene_object + 832 || track == scene_object + 1024)) {
    const float phase = std::bit_cast<float>(REX_LOAD_U32(track + 128));
    const float phase_floor = std::floor(phase);
    const uint32_t limit = REX_LOAD_U32(track + 124);
    if (std::isfinite(phase) && phase >= 0 && phase < limit && limit <= 4096)
      native60_track_sample = {static_cast<uint32_t>(phase_floor), limit,
                               phase - phase_floor};
  } else if (observed && REXCVAR_GET(doax2_native60_preview_motion_half) &&
      REX_LOAD_U32(observed + 3580) == 3) {
    const float phase = std::bit_cast<float>(before[5]);
    const float phase_floor = std::floor(phase);
    const uint32_t limit = before[4];
    if (std::isfinite(phase) && phase >= 0 && phase < limit && limit <= 4096)
      native60_track_sample = {static_cast<uint32_t>(phase_floor), limit,
                               phase - phase_floor};
  }
  const bool scene_track = scaled_speed && IsNative60SceneObject(base, scene_object) &&
                           (track == scene_object + 832 || track == scene_object + 1024);
  const float remaining_before = scene_track ? Native60LoadFloat(base, track + 136) : 0.0f;
  const float phase_before = scene_track ? Native60LoadFloat(base, track + 128) : 0.0f;
  {
    // Test F (intro bisect 6): only scene camera objects get the unscaled
    // step; other callers (e.g. jet model tracks) run at the scaled step.
    const bool camera_object = IsNative60SceneObject(base, scene_object);
    if (!camera_object && REXCVAR_GET(doax2_native60_counter_scan)) {
      static std::mutex mutex;
      static std::set<uint32_t> seen;
      std::lock_guard lock(mutex);
      if (seen.size() < 64 && seen.insert(scene_object).second)
        REXLOG_INFO("DOAX2 native60 track user (non-camera): object={:08X} track={:08X} lr={:08X}",
                    scene_object, track, uint32_t(ctx.lr));
    }
    if (!camera_object && REXCVAR_GET(doax2_native60_intro_bisect) == 6) {
      __imp__sub_82421CF8(ctx, base);
    } else {
      Native60UnscaledStep unscaled(base);
      __imp__sub_82421CF8(ctx, base);
    }
  }
  // Camera-script waits (+136) count down by the (unscaled) step once per
  // update. Step-sized shots start at limit - 1 (599 of 600) and need that,
  // but the jet-ski intro shot waits an authored 220 frames on a 240-entry
  // table (log 201), so the race and READY/GO began after 220 updates:
  // 3.7 s instead of 7.3 s. Halve single-step decrements of such authored
  // waits during the jet race (other minigames were fixed and confirmed).
  if (scene_track) {
    struct Wait { uint32_t track = 0; float start = 0; uint32_t limit = 0; bool authored = false; };
    static std::array<Wait, 16> waits{};
    const uint32_t objects = REX_LOAD_U32(0x839BC0F0 + 928);
    const uint32_t index = ((scene_object - objects) / 4144) * 2 + (track == scene_object + 1024);
    const float remaining = Native60LoadFloat(base, track + 136);
    const uint32_t limit = REX_LOAD_U32(track + 124);
    if (index < waits.size()) {
      Wait& wait = waits[index];
      if (wait.track != track || limit != wait.limit || remaining > remaining_before) {
        // New shot (the call itself already applied its first decrement).
        wait = {track, remaining + 1.0f, limit,
                std::fabs(remaining + 1.0f - float(limit)) > 1.5f};
        static uint64_t shots = 0;
        if (wait.authored && Native60JetRaceActive() && ++shots <= 64)
          REXLOG_INFO("DOAX2 native60 jet authored camera wait: object={} "
                      "track_offset={} wait={} limit={} engine_frame={}",
                      index / 2, track - scene_object, wait.start, limit,
                      Doax2EngineFrameCount());
      } else if (wait.authored && Native60JetRaceActive()) {
        const float delta = remaining_before - remaining;
        if (delta > 0.0f && delta <= 1.01f)
          REX_STORE_U32(track + 136,
                        std::bit_cast<uint32_t>(remaining_before - 0.5f * delta));
        // The shot's phase also advances by the unscaled step (the fly-over
        // reached phase 211 of 240 in the 7 s intro at 30 Hz); halve it so
        // the 60 Hz intro (now full length, race state pacing) matches.
        const float phase = Native60LoadFloat(base, track + 128);
        const float advance = phase - phase_before;
        if (advance > 0.0f && advance <= 1.01f)
          REX_STORE_U32(track + 128, std::bit_cast<uint32_t>(phase_before + 0.5f * advance));
      }
    }
  }
  if (IsNative60SceneObject(base, scene_object)) {
    // Shot census (both rates: 30 FPS reference comparison): log each new track length so step-sized tables (600 at
    // step 0.5) can be told apart from fixed-length cutscene tracks.
    static std::array<uint32_t, 16> last_limit{};
    const uint32_t objects = REX_LOAD_U32(0x839BC0F0 + 928);
    const uint32_t slot_index =
        ((scene_object - objects) / 4144) * 2 + (track == scene_object + 1024);
    const uint32_t limit = REX_LOAD_U32(track + 124);
    static uint64_t shots = 0;
    if (slot_index < last_limit.size() && limit != last_limit[slot_index] &&
        ++shots <= 400) {
      last_limit[slot_index] = limit;
      REXLOG_INFO("DOAX2 native60 camera shot: object_index={} track_offset={} "
                  "limit={} phase={} remaining={} mode={} step={} engine_frame={}",
                  slot_index / 2, track - scene_object, int32_t(limit),
                  Native60LoadFloat(base, track + 128),
                  Native60LoadFloat(base, track + 136),
                  REX_LOAD_U32(scene_object + 3580),
                  Native60LoadFloat(base, kNative60GameStep),
                  Doax2EngineFrameCount());
    }
  }
  native60_track_sample = prior_sample;
  if (observed && REXCVAR_GET(doax2_native60_preview_motion_half) &&
      IsNative60SceneObject(base, observed) &&
      REX_LOAD_U32(observed + 3580) == 3) {
    const auto phase = doax2::HalfExpectedNativePhaseStep(
        std::bit_cast<float>(before[5]),
        std::bit_cast<float>(REX_LOAD_U32(track + 128)), 1.0f);
    const auto remaining = doax2::HalfExpectedNativePhaseStep(
        std::bit_cast<float>(before[7]),
        std::bit_cast<float>(REX_LOAD_U32(track + 136)), -1.0f);
    if (phase && remaining) {
      REX_STORE_U32(track + 128, std::bit_cast<uint32_t>(*phase));
      REX_STORE_U32(track + 136, std::bit_cast<uint32_t>(*remaining));
      static thread_local std::array<uint64_t, 2> corrections{};
      const uint64_t count = ++corrections[slot];
      if (count <= 6 || count % 120 == 0)
        REXLOG_INFO("DOAX2 native60 preview motion correction: slot={} "
                    "calls={} track={:08X} phase={} remaining={}; "
                    "original track evaluation executed",
                    slot, count, track, *phase, *remaining);
    }
  }
  ReportNative60ObjectCamera(base, "sub_82421CF8", observed,
                             camera_before, 16);
  if (!observed) return;
  std::array<uint32_t, offsets.size()> after{};
  uint32_t changed_mask = 0;
  for (uint32_t i = 0; i < offsets.size(); ++i) {
    after[i] = REX_LOAD_U32(track + offsets[i]);
    changed_mask |= (before[i] != after[i]) << i;
  }
  static thread_local std::array<uint64_t, 2> calls{}, phase_changes{};
  const uint64_t count = ++calls[slot];
  phase_changes[slot] += (changed_mask & (1u << 5)) != 0;
  if (count <= 6 || count % 120 == 0)
    REXLOG_INFO("DOAX2 native60 motion track: slot={} calls={} "
                "phase_changes={} changed_mask={:03X} object={:08X} "
                "track={:08X} phase={} -> {} fraction={} -> {} "
                "reverse={} -> {} reverse_fraction={} -> {} "
                "limit={} status={} -> {}; read-only",
                slot, count, phase_changes[slot], changed_mask, object,
                track, std::bit_cast<float>(before[5]),
                std::bit_cast<float>(after[5]),
                std::bit_cast<float>(before[6]),
                std::bit_cast<float>(after[6]),
                std::bit_cast<float>(before[7]),
                std::bit_cast<float>(after[7]),
                std::bit_cast<float>(before[8]),
                std::bit_cast<float>(after[8]),
                static_cast<int32_t>(after[4]), before[3], after[3]);
}
#undef DOAX2_NATIVE60_OBJECT_CHILD

// Volleyball ball (8394E878): 82685040 evaluates an analytic flight from
// time +7364, which 82681628 advances by the game step. The launch helpers
// below set a new flight; 82684B08/82684C30 take the planned flight time in
// f1. Logging planned versus elapsed ball time at the next launch shows
// whether hitters contact the ball when the plan expected (read-only).
constexpr uint32_t kNative60Ball = 0x8394E878;
std::array<uint64_t, 4> native60_motion_start_update{};
std::array<float, 4> native60_queue_target{};
struct Native60BallFlight {
  const char* kind = "none";
  uint32_t caller = 0;
  float planned = 0;
};
Native60BallFlight native60_ball_flight;
uint64_t native60_ball_launches = 0;

void ReportNative60BallLaunch(uint8_t* base, const char* kind, uint32_t caller,
                              float planned, const PPCContext& ctx) {
  const float elapsed = Native60LoadFloat(base, kNative60Ball + 7364);
  const auto previous = native60_ball_flight;
  native60_ball_flight = {kind, caller, planned};
  if (++native60_ball_launches > 2000) return;
  REXLOG_INFO("DOAX2 native60 ball launch: n={} kind={} caller={:08X} "
              "planned_T={} args=({},{},{}) | prev kind={} caller={:08X} "
              "planned_T={} elapsed={} ratio={} | pos=({:.2f},{:.2f},{:.2f}) "
              "target=({:.2f},{:.2f},{:.2f}) step={} engine_frame={}",
              native60_ball_launches, kind, caller, planned, ctx.f1.f64,
              ctx.f2.f64, ctx.f3.f64, previous.kind, previous.caller,
              previous.planned, elapsed,
              previous.planned > 0 ? elapsed / previous.planned : 0.0f,
              Native60LoadFloat(base, kNative60Ball + 0),
              Native60LoadFloat(base, kNative60Ball + 4),
              Native60LoadFloat(base, kNative60Ball + 8),
              Native60LoadFloat(base, kNative60Ball + 24),
              Native60LoadFloat(base, kNative60Ball + 28),
              Native60LoadFloat(base, kNative60Ball + 32),
              Native60LoadFloat(base, kNative60GameStep),
              Doax2EngineFrameCount());
}

// Object delta probe: diff the first 1 KiB of the object passed in r3
// across one guest call and tally per-offset changes of exactly +-1 (int
// or float) versus +-0.5, reporting every 600 calls. Beach Flags state is
// heap allocated and invisible to the static counter scan.
struct Native60ObjectDelta {
  const char* name;
  uint32_t object = 0;
  uint64_t calls = 0;
  std::array<uint32_t, 256> before{};
  std::array<uint16_t, 256> int_hits{}, float_hits{}, half_hits{}, changes{};
};
void Native60ObjectDeltaBegin(uint8_t* base, Native60ObjectDelta& probe,
                              uint32_t object) {
  if (!REXCVAR_GET(doax2_native60_counter_scan) || object < 0x40000000) {
    probe.object = 0;
    return;
  }
  if (object != probe.object) {
    probe.int_hits = {}; probe.float_hits = {};
    probe.half_hits = {}; probe.changes = {};
    probe.calls = 0;
  }
  probe.object = object;
  for (uint32_t i = 0; i < 256; ++i) probe.before[i] = REX_LOAD_U32(object + i * 4);
}
void Native60ObjectDeltaEnd(uint8_t* base, Native60ObjectDelta& probe) {
  if (!probe.object) return;
  const uint32_t object = probe.object;
  ++probe.calls;
  for (uint32_t i = 0; i < 256; ++i) {
    const uint32_t now = REX_LOAD_U32(object + i * 4), old = probe.before[i];
    if (now == old) continue;
    ++probe.changes[i];
    const int32_t int_delta = int32_t(now - old);
    if (int_delta == 1 || int_delta == -1) ++probe.int_hits[i];
    const float delta = std::bit_cast<float>(now) - std::bit_cast<float>(old);
    if (delta == 1.0f || delta == -1.0f) ++probe.float_hits[i];
    else if (delta == 0.5f || delta == -0.5f) ++probe.half_hits[i];
  }
  if (probe.calls % 600 != 0) return;
  static uint32_t reports = 0;
  if (++reports > 200) return;
  for (uint32_t i = 0; i < 256; ++i) {
    if (probe.changes[i] < probe.calls / 4) continue;
    const uint32_t value = REX_LOAD_U32(object + i * 4);
    REXLOG_INFO("DOAX2 native60 object delta: fn={} object={:08X} calls={} "
                "offset={} changes={} int1={} float1={} half={} int={} float={}",
                probe.name, object, probe.calls, i * 4, probe.changes[i],
                probe.int_hits[i], probe.float_hits[i], probe.half_hits[i],
                int32_t(value), std::bit_cast<float>(value));
  }
  probe.int_hits = {}; probe.float_hits = {};
  probe.half_hits = {}; probe.changes = {};
}
Native60ObjectDelta native60_flags_a{"826AC790"}, native60_flags_b{"826ACB20"};
// Beach Flags stutter dump (diagnostics): the F10 bursts show the race view
// stepping back for one update every ~20 updates while the camera position
// (839BC1D0+48) is smooth. Once per race, 200 updates after the race camera
// (mode 13) starts, record up to 300 updates (written early if the race ends) of every changing word in the camera,
// the race object, both runner records and both pose records, so the field
// that steps back can be found. Floats are logged as values, others as hex.
void Native60FlagsCameraDump(uint8_t* base) {
  if (!REXCVAR_GET(doax2_native60_counter_scan)) return;
  constexpr uint32_t scene = 0x839BC0F0;
  const uint32_t index = REX_LOAD_U32(scene + 968);
  const uint32_t objects = REX_LOAD_U32(scene + 928);
  const uint32_t object = objects && index < 8 ? objects + index * 4144 : 0;
  const bool race = object && REX_LOAD_U32(object + 3580) == 13;
  constexpr uint32_t kSamples = 300, kSkip = 200;
  struct Block { const char* name; uint32_t address; uint32_t bytes; };
  static uint32_t race_updates = 0;
  static bool dumped_this_race = false;
  static std::vector<Block> blocks;
  static std::vector<std::vector<uint32_t>> samples;
  static uint32_t collected = 0;
  auto dump = [&]() {
    dumped_this_race = true;
    static uint32_t dumps = 0;
    ++dumps;
    REXLOG_INFO("DOAX2 native60 flags dump {}: {} updates ending at engine frame {}", dumps,
                collected, Doax2EngineFrameCount());
    for (size_t b = 0; b < blocks.size(); ++b) {
      const uint32_t words = blocks[b].bytes / 4;
      for (uint32_t w = 0; w < words; ++w) {
        bool changed = false, is_float = true;
        for (uint32_t s = 0; s < collected; ++s) {
          const uint32_t v = samples[b][s * words + w];
          if (s && v != samples[b][(s - 1) * words + w]) changed = true;
          const float f = std::bit_cast<float>(v);
          if (!std::isfinite(f) || (v && std::fabs(f) < 1e-6f) || std::fabs(f) > 1e6f)
            is_float = false;
        }
        if (!changed) continue;
        std::string line;
        for (uint32_t s = 0; s < collected; ++s) {
          const uint32_t v = samples[b][s * words + w];
          line += is_float ? fmt::format(" {:.5g}", std::bit_cast<float>(v))
                           : fmt::format(" {:08X}", v);
        }
        REXLOG_INFO("DOAX2 native60 flags dump {} {}+{}:{}", dumps, blocks[b].name, w * 4,
                    line);
      }
    }
  };
  if (!race) {
    if (!dumped_this_race && collected >= 60) dump();
    race_updates = 0;
    collected = 0;
    dumped_this_race = false;
    return;
  }
  if (dumped_this_race || ++race_updates <= kSkip) return;
  if (race_updates == kSkip + 1) {
    const uint32_t runners = REX_LOAD_U32(0x8398A4A0 + 32);
    blocks = {{"camera", 0x839BC1D0, 256},
              {"race", 0x8398A4A0, 256},
              {"pose0", 0x834271A0, 288},
              {"pose1", 0x834272C0, 288}};
    if (runners >= 0x40000000 && runners < 0xA0000000) {
      blocks.push_back({"runner0", runners, 192});
      blocks.push_back({"runner1", runners + 192, 192});
    }
    samples.assign(blocks.size(), {});
    collected = 0;
  }
  for (size_t b = 0; b < blocks.size(); ++b)
    for (uint32_t offset = 0; offset < blocks[b].bytes; offset += 4)
      samples[b].push_back(REX_LOAD_U32(blocks[b].address + offset));
  if (++collected >= kSamples) dump();
}
// Same dump during the jet-ski race (camera mode 9): camera turn stepping
// in two-frame pairs while steering (F10 bursts, 2026-10-05).
void Native60JetCameraDump(uint8_t* base) {
  if (!REXCVAR_GET(doax2_native60_counter_scan)) return;
  constexpr uint32_t scene = 0x839BC0F0;
  const uint32_t index = REX_LOAD_U32(scene + 968);
  const uint32_t objects = REX_LOAD_U32(scene + 928);
  const uint32_t object = objects && index < 8 ? objects + index * 4144 : 0;
  const bool race = object && REX_LOAD_U32(object + 3580) == 9;
  // Same real-time window at 60 and 30 updates per second (3.3 s .. 8.3 s).
  const bool half = float(REXCVAR_GET(doax2_native60_tick_scale)) == 0.5f;
  const uint32_t kSamples = half ? 300 : 150, kSkip = half ? 200 : 100;
  struct Block { const char* name; uint32_t address; uint32_t bytes; };
  static uint32_t race_updates = 0;
  static bool dumped_this_race = false;
  static std::vector<Block> blocks;
  static std::vector<std::vector<uint32_t>> samples;
  static uint32_t collected = 0;
  auto dump = [&]() {
    dumped_this_race = true;
    static uint32_t dumps = 0;
    ++dumps;
    REXLOG_INFO("DOAX2 native60 jet dump {}: {} updates ending at engine frame {}", dumps,
                collected, Doax2EngineFrameCount());
    for (size_t b = 0; b < blocks.size(); ++b) {
      const uint32_t words = blocks[b].bytes / 4;
      for (uint32_t w = 0; w < words; ++w) {
        bool changed = false, is_float = true;
        for (uint32_t s = 0; s < collected; ++s) {
          const uint32_t v = samples[b][s * words + w];
          if (s && v != samples[b][(s - 1) * words + w]) changed = true;
          const float f = std::bit_cast<float>(v);
          if (!std::isfinite(f) || (v && std::fabs(f) < 1e-6f) || std::fabs(f) > 1e6f)
            is_float = false;
        }
        if (!changed) continue;
        std::string line;
        for (uint32_t s = 0; s < collected; ++s) {
          const uint32_t v = samples[b][s * words + w];
          line += is_float ? fmt::format(" {:.9g}", std::bit_cast<float>(v))
                           : fmt::format(" {:08X}", v);
        }
        REXLOG_INFO("DOAX2 native60 jet dump {} {}+{}:{}", dumps, blocks[b].name, w * 4,
                    line);
      }
    }
  };
  if (!race) {
    if (!dumped_this_race && collected >= 60) dump();
    race_updates = 0;
    collected = 0;
    dumped_this_race = false;
    return;
  }
  if (dumped_this_race || ++race_updates <= kSkip) return;
  if (race_updates == kSkip + 1) {
    const uint32_t runners = REX_LOAD_U32(0x8398A4A0 + 32);
    blocks = {{"camera", 0x839BC1D0, 256},
              {"camobj", object, 4144},
              {"player0", 0x833B8520, 152},
              {"jetphys", 0x834CDB00, 0x344 * 4},
              {"jetrec", 0x834F7E00, 0xA0 * 4},
              {"jetdt", 0x823EC120, 16},
              {"jetbody", 0x834D99C0, 208 * 4},
              {"jetrig", 0x83CA3050, 736 * 2}};
    samples.assign(blocks.size(), {});
    collected = 0;
  }
  for (size_t b = 0; b < blocks.size(); ++b)
    for (uint32_t offset = 0; offset < blocks[b].bytes; offset += 4)
      samples[b].push_back(REX_LOAD_U32(blocks[b].address + offset));
  if (++collected >= kSamples) dump();
}
// Player-state position writer probe (diagnostics, Beach Flags run stutter):
// the runner record copies its position from the player state table
// 833B8520 (+12/+16/+20, 152 bytes per player) in 826AF880, so the stall at
// run-motion switches happens in whatever writes the player state. Every
// function referencing the table (447, minus those hooked elsewhere) is
// wrapped; a call counts as a write only when it changed a player position
// and no nested probed call did (innermost writer).
constexpr uint32_t kNative60PlayerStates = 0x833B8520;
using Native60PosSnapshot = std::array<uint32_t, 12>;
inline Native60PosSnapshot Native60PosSnap(uint8_t* base) {
  Native60PosSnapshot s;
  for (uint32_t p = 0; p < 4; ++p)
    for (uint32_t c = 0; c < 3; ++c)
      s[p * 3 + c] = REX_LOAD_U32(kNative60PlayerStates + p * 152 + 12 + c * 4);
  return s;
}
// Pose-camera stutter (volleyball between-point/win poses, Beach Flags win
// pose): the scene camera block 839BC1D0 (rotation + position, 16 words)
// changes only every other update in those modes (log 205 alternation
// scan). The same probes also attribute its innermost writer per camera mode.
// Groups: 0 view matrix (object+512), 1 object+32..+63 and +96..+127,
// 2 eye/target block object+192..+255, 3 character point 838FB650..+60.
using Native60CamSnapshot = std::array<uint32_t, 64>;
inline uint32_t Native60ActiveCameraObject(uint8_t* base) {
  const uint32_t index = REX_LOAD_U32(0x839BC0F0 + 968);
  const uint32_t objects = REX_LOAD_U32(0x839BC0F0 + 928);
  return objects && index < 8 ? objects + index * 4144 : 0;
}
// Watches the active camera object's view matrix (object + 512); 824187E0
// copies it into the scene camera block 839BC1D0 every update (log 231).
inline Native60CamSnapshot Native60CamSnap(uint8_t* base) {
  Native60CamSnapshot s{};
  const uint32_t object = Native60ActiveCameraObject(base);
  for (uint32_t i = 0; i < 16; ++i) s[48 + i] = REX_LOAD_U32(0x838FB650 + i * 4);
  if (!object) return s;
  for (uint32_t i = 0; i < 16; ++i) {
    s[i] = REX_LOAD_U32(object + 512 + i * 4);
    s[16 + i] = REX_LOAD_U32(object + (i < 8 ? 32 + i * 4 : 96 + (i - 8) * 4));
    s[32 + i] = REX_LOAD_U32(object + 192 + i * 4);
  }
  return s;
}
inline uint32_t Native60CamGroups(const Native60CamSnapshot& a, const Native60CamSnapshot& b) {
  uint32_t mask = 0;
  for (uint32_t i = 0; i < 64; ++i)
    if (a[i] != b[i]) mask |= 1u << (i / 16);
  return mask;
}
inline uint32_t Native60CameraModeNow(uint8_t* base) {
  const uint32_t index = REX_LOAD_U32(0x839BC0F0 + 968);
  const uint32_t objects = REX_LOAD_U32(0x839BC0F0 + 928);
  return objects && index < 8 ? REX_LOAD_U32(objects + index * 4144 + 3580) : 0;
}
// Watch list (Butt Battle, log 247): shared character timers still counting
// once per update during the match (action/knock-down durations).
constexpr std::array<uint32_t, 16> kNative60WatchAddresses = {
    0x833A2FC4, 0x833A30C8, 0x833A3210, 0x833A3314, 0x833A313C, 0x833A3388,
    0x833B3BDC, 0x833B3C8C, 0x833B3D3C, 0x838FCD14, 0x833B4338, 0x833B433C,
    0x833B4368, 0x833A2F48, 0x833A3298, 0x833B3B44};
using Native60WatchSnapshot = std::array<uint32_t, 16>;
inline Native60WatchSnapshot Native60WatchSnap(uint8_t* base) {
  Native60WatchSnapshot s;
  for (uint32_t i = 0; i < 16; ++i) s[i] = REX_LOAD_U32(kNative60WatchAddresses[i]);
  return s;
}
inline uint32_t Native60WatchMask(const Native60WatchSnapshot& a, const Native60WatchSnapshot& b) {
  uint32_t mask = 0;
  for (uint32_t i = 0; i < 16; ++i)
    if (a[i] != b[i]) mask |= 1u << i;
  return mask;
}
struct Native60PosWriter {
  uint64_t calls = 0, writes = 0, frames = 0, last_frame = ~0ull;
};
inline std::mutex native60_pos_mutex;
inline std::map<const char*, Native60PosWriter> native60_pos_writers;
inline std::map<std::tuple<const char*, uint32_t, uint32_t>, Native60PosWriter> native60_cam_writers;
inline thread_local int native60_pos_depth = 0;
inline thread_local std::array<bool, 66> native60_pos_child_wrote{};
inline thread_local std::array<uint32_t, 66> native60_cam_child_wrote{};
inline thread_local std::array<uint32_t, 66> native60_watch_child_wrote{};
inline std::map<std::pair<const char*, uint32_t>, Native60PosWriter> native60_watch_writers;
inline void Native60WriterCount(Native60PosWriter& w, bool write) {
  ++w.calls;
  if (!write) return;
  ++w.writes;
  const uint64_t frame = Doax2EngineFrameCount();
  if (frame != w.last_frame) {
    ++w.frames;
    w.last_frame = frame;
  }
}
inline void Native60PosRecord(const char* name, bool pos_write, uint32_t cam_groups, uint32_t mode) {
  std::lock_guard lock(native60_pos_mutex);
  Native60WriterCount(native60_pos_writers[name], pos_write);
  for (uint32_t g = 0; g < 4; ++g)
    if (cam_groups & (1u << g)) Native60WriterCount(native60_cam_writers[{name, mode, g}], true);
}
inline void Native60WatchRecord(const char* name, uint32_t mask) {
  if (!mask) return;
  std::lock_guard lock(native60_pos_mutex);
  for (uint32_t i = 0; i < 16; ++i)
    if (mask & (1u << i)) Native60WriterCount(native60_watch_writers[{name, i}], true);
}
inline std::map<uint32_t, uint64_t> native60_mode_updates;
void Native60CountModeUpdate(uint8_t* base) {
  std::lock_guard lock(native60_pos_mutex);
  ++native60_mode_updates[Native60CameraModeNow(base)];
}
void ReportNative60PosWriters() {
  std::lock_guard lock(native60_pos_mutex);
  std::string line;
  for (auto& [mode, updates] : native60_mode_updates)
    line += fmt::format(" [mode={} updates={}]", mode, updates);
  native60_mode_updates.clear();
  REXLOG_INFO("DOAX2 native60 camera mode updates (600 updates):{}", line);
  line.clear();
  for (auto& [name, w] : native60_pos_writers) {
    if (w.writes) line += fmt::format(" [{} calls={} writes={} frames={}]", name, w.calls,
                                      w.writes, w.frames);
    w = {};
  }
  if (!line.empty())
    REXLOG_INFO("DOAX2 native60 player position writers (600 updates):{}", line);
  line.clear();
  for (auto& [key, w] : native60_cam_writers) {
    if (w.writes) line += fmt::format(" [{} mode={} group={} writes={} frames={}]",
                                      std::get<0>(key), std::get<1>(key), std::get<2>(key),
                                      w.writes, w.frames);
    w = {};
  }
  if (!line.empty())
    REXLOG_INFO("DOAX2 native60 camera object matrix writers (600 updates):{}", line);
  line.clear();
  for (auto& [key, w] : native60_watch_writers) {
    if (w.writes) line += fmt::format(" [{} addr={:08X} writes={} frames={}]", key.first,
                                      kNative60WatchAddresses[key.second], w.writes, w.frames);
    w = {};
  }
  if (!line.empty())
    REXLOG_INFO("DOAX2 native60 watched timer writers (600 updates):{}", line);
}
Native60WriterProbeState Native60WriterProbeBegin(uint8_t* base) {
  Native60WriterProbeState state;
  if (!REXCVAR_GET(doax2_native60_counter_scan) || native60_pos_depth >= 64) return state;
  state.active = true;
  state.pos = Native60PosSnap(base);
  state.cam = Native60CamSnap(base);
  state.watch = Native60WatchSnap(base);
  state.depth = ++native60_pos_depth;
  native60_pos_child_wrote[state.depth] = false;
  native60_cam_child_wrote[state.depth] = 0;
  native60_watch_child_wrote[state.depth] = 0;
  return state;
}
void Native60WriterProbeEnd(uint8_t* base, const char* name, const Native60WriterProbeState& state) {
  if (!state.active) return;
  --native60_pos_depth;
  const bool wrote = Native60PosSnap(base) != state.pos;
  const uint32_t cam_groups = Native60CamGroups(Native60CamSnap(base), state.cam);
  Native60PosRecord(name, wrote && !native60_pos_child_wrote[state.depth],
                    cam_groups & ~native60_cam_child_wrote[state.depth],
                    Native60CameraModeNow(base));
  if (wrote) native60_pos_child_wrote[state.depth - 1] = true;
  native60_cam_child_wrote[state.depth - 1] |= cam_groups;
  const uint32_t watch_mask = Native60WatchMask(Native60WatchSnap(base), state.watch);
  Native60WatchRecord(name, watch_mask & ~native60_watch_child_wrote[state.depth]);
  native60_watch_child_wrote[state.depth - 1] |= watch_mask;
}
#define DOAX2_NATIVE60_POS_PROBE(name) \
  REX_EXTERN(__imp__##name); \
  REX_HOOK_RAW(name) { \
    if (!REXCVAR_GET(doax2_native60_counter_scan) || native60_pos_depth >= 64) { \
      __imp__##name(ctx, base); \
      return; \
    } \
    const auto native60_pos_before = Native60PosSnap(base); \
    const auto native60_cam_before = Native60CamSnap(base); \
    const auto native60_watch_before = Native60WatchSnap(base); \
    const int native60_depth = ++native60_pos_depth; \
    native60_pos_child_wrote[native60_depth] = false; \
    native60_cam_child_wrote[native60_depth] = 0; \
    native60_watch_child_wrote[native60_depth] = 0; \
    __imp__##name(ctx, base); \
    --native60_pos_depth; \
    const bool native60_wrote = Native60PosSnap(base) != native60_pos_before; \
    const uint32_t native60_cam_groups = Native60CamGroups(Native60CamSnap(base), native60_cam_before); \
    Native60PosRecord(#name, native60_wrote && !native60_pos_child_wrote[native60_depth], \
                      native60_cam_groups & ~native60_cam_child_wrote[native60_depth], \
                      Native60CameraModeNow(base)); \
    if (native60_wrote) native60_pos_child_wrote[native60_depth - 1] = true; \
    native60_cam_child_wrote[native60_depth - 1] |= native60_cam_groups; \
    { const uint32_t native60_watch_mask = Native60WatchMask(Native60WatchSnap(base), native60_watch_before); \
      Native60WatchRecord(#name, native60_watch_mask & ~native60_watch_child_wrote[native60_depth]); \
      native60_watch_child_wrote[native60_depth - 1] |= native60_watch_mask; } \
  }
DOAX2_NATIVE60_POS_PROBE(sub_8241EAE8)
DOAX2_NATIVE60_POS_PROBE(sub_8241EEE8)
DOAX2_NATIVE60_POS_PROBE(sub_82420028)
DOAX2_NATIVE60_POS_PROBE(sub_82420358)
DOAX2_NATIVE60_POS_PROBE(sub_82420440)
DOAX2_NATIVE60_POS_PROBE(sub_82420C50)
DOAX2_NATIVE60_POS_PROBE(sub_82421348)
DOAX2_NATIVE60_POS_PROBE(sub_82422CC8)
DOAX2_NATIVE60_POS_PROBE(sub_82423B48)
DOAX2_NATIVE60_POS_PROBE(sub_82424820)
DOAX2_NATIVE60_POS_PROBE(sub_82426C98)
DOAX2_NATIVE60_POS_PROBE(sub_82429CA8)
DOAX2_NATIVE60_POS_PROBE(sub_8242AD90)
DOAX2_NATIVE60_POS_PROBE(sub_8242D1B8)
DOAX2_NATIVE60_POS_PROBE(sub_8242F0D0)
DOAX2_NATIVE60_POS_PROBE(sub_82430E30)
DOAX2_NATIVE60_POS_PROBE(sub_82441148)
DOAX2_NATIVE60_POS_PROBE(sub_82441438)
DOAX2_NATIVE60_POS_PROBE(sub_82441A60)
DOAX2_NATIVE60_POS_PROBE(sub_82441B58)
DOAX2_NATIVE60_POS_PROBE(sub_82441EC8)
DOAX2_NATIVE60_POS_PROBE(sub_82447620)
DOAX2_NATIVE60_POS_PROBE(sub_82448320)
DOAX2_NATIVE60_POS_PROBE(sub_8244CAB8)
DOAX2_NATIVE60_POS_PROBE(sub_82454E38)
DOAX2_NATIVE60_POS_PROBE(sub_824585F8)
DOAX2_NATIVE60_POS_PROBE(sub_82458938)
DOAX2_NATIVE60_POS_PROBE(sub_824735E0)
DOAX2_NATIVE60_POS_PROBE(sub_82473718)
DOAX2_NATIVE60_POS_PROBE(sub_82473870)
DOAX2_NATIVE60_POS_PROBE(sub_824747D8)
DOAX2_NATIVE60_POS_PROBE(sub_82474A20)
DOAX2_NATIVE60_POS_PROBE(sub_82474F28)
DOAX2_NATIVE60_POS_PROBE(sub_824750E0)
DOAX2_NATIVE60_POS_PROBE(sub_82475280)
DOAX2_NATIVE60_POS_PROBE(sub_824788E8)
DOAX2_NATIVE60_POS_PROBE(sub_82483EA0)
DOAX2_NATIVE60_POS_PROBE(sub_8248A640)
DOAX2_NATIVE60_POS_PROBE(sub_8248A850)
DOAX2_NATIVE60_POS_PROBE(sub_8248A8F0)
DOAX2_NATIVE60_POS_PROBE(sub_8248BC00)
DOAX2_NATIVE60_POS_PROBE(sub_8248DF68)
DOAX2_NATIVE60_POS_PROBE(sub_8248E9E0)
DOAX2_NATIVE60_POS_PROBE(sub_8248F500)
DOAX2_NATIVE60_POS_PROBE(sub_8248FB60)
DOAX2_NATIVE60_POS_PROBE(sub_824908E0)
DOAX2_NATIVE60_POS_PROBE(sub_824B0490)
DOAX2_NATIVE60_POS_PROBE(sub_824B1D40)
DOAX2_NATIVE60_POS_PROBE(sub_824B1EA0)
DOAX2_NATIVE60_POS_PROBE(sub_824B1FC8)
DOAX2_NATIVE60_POS_PROBE(sub_824B25A0)
DOAX2_NATIVE60_POS_PROBE(sub_824B26B8)
DOAX2_NATIVE60_POS_PROBE(sub_824B27F0)
DOAX2_NATIVE60_POS_PROBE(sub_824B8D58)
DOAX2_NATIVE60_POS_PROBE(sub_824B91A0)
DOAX2_NATIVE60_POS_PROBE(sub_824B9BA0)
DOAX2_NATIVE60_POS_PROBE(sub_824BA0E0)
DOAX2_NATIVE60_POS_PROBE(sub_824BA2C0)
DOAX2_NATIVE60_POS_PROBE(sub_824BA360)
DOAX2_NATIVE60_POS_PROBE(sub_824BA480)
DOAX2_NATIVE60_POS_PROBE(sub_824BA508)
DOAX2_NATIVE60_POS_PROBE(sub_824BA6C8)
DOAX2_NATIVE60_POS_PROBE(sub_824BA758)
DOAX2_NATIVE60_POS_PROBE(sub_824BA820)
DOAX2_NATIVE60_POS_PROBE(sub_824BA998)
DOAX2_NATIVE60_POS_PROBE(sub_824BAA98)
DOAX2_NATIVE60_POS_PROBE(sub_824BAC88)
DOAX2_NATIVE60_POS_PROBE(sub_824BAD20)
DOAX2_NATIVE60_POS_PROBE(sub_824BB028)
DOAX2_NATIVE60_POS_PROBE(sub_824BB200)
DOAX2_NATIVE60_POS_PROBE(sub_824BB270)
DOAX2_NATIVE60_POS_PROBE(sub_824BB340)
DOAX2_NATIVE60_POS_PROBE(sub_824BB418)
DOAX2_NATIVE60_POS_PROBE(sub_824BB4E0)
DOAX2_NATIVE60_POS_PROBE(sub_824BB600)
DOAX2_NATIVE60_POS_PROBE(sub_824BB6D0)
DOAX2_NATIVE60_POS_PROBE(sub_824BB750)
DOAX2_NATIVE60_POS_PROBE(sub_824BB838)
DOAX2_NATIVE60_POS_PROBE(sub_824BB908)
DOAX2_NATIVE60_POS_PROBE(sub_824BBA30)
DOAX2_NATIVE60_POS_PROBE(sub_824BBB10)
DOAX2_NATIVE60_POS_PROBE(sub_824BBC10)
DOAX2_NATIVE60_POS_PROBE(sub_824BBC98)
DOAX2_NATIVE60_POS_PROBE(sub_824BD970)
DOAX2_NATIVE60_POS_PROBE(sub_824BE7D0)
DOAX2_NATIVE60_POS_PROBE(sub_824BFA58)
DOAX2_NATIVE60_POS_PROBE(sub_824C0098)
DOAX2_NATIVE60_POS_PROBE(sub_824C1160)
DOAX2_NATIVE60_POS_PROBE(sub_824C1208)
DOAX2_NATIVE60_POS_PROBE(sub_824C1958)
DOAX2_NATIVE60_POS_PROBE(sub_824F1560)
DOAX2_NATIVE60_POS_PROBE(sub_824FE718)
DOAX2_NATIVE60_POS_PROBE(sub_824FE830)
DOAX2_NATIVE60_POS_PROBE(sub_824FEC88)
DOAX2_NATIVE60_POS_PROBE(sub_824FED98)
DOAX2_NATIVE60_POS_PROBE(sub_824FEE70)
DOAX2_NATIVE60_POS_PROBE(sub_824FF338)
DOAX2_NATIVE60_POS_PROBE(sub_824FFAE0)
DOAX2_NATIVE60_POS_PROBE(sub_82501A18)
DOAX2_NATIVE60_POS_PROBE(sub_82502610)
DOAX2_NATIVE60_POS_PROBE(sub_825077C8)
DOAX2_NATIVE60_POS_PROBE(sub_825099F0)
DOAX2_NATIVE60_POS_PROBE(sub_82509F40)
DOAX2_NATIVE60_POS_PROBE(sub_8250A568)
DOAX2_NATIVE60_POS_PROBE(sub_8250A728)
DOAX2_NATIVE60_POS_PROBE(sub_8250BEB0)
DOAX2_NATIVE60_POS_PROBE(sub_8250D530)
DOAX2_NATIVE60_POS_PROBE(sub_8250D7A0)
DOAX2_NATIVE60_POS_PROBE(sub_8250DF88)
REX_EXTERN(__imp__sub_8250E260);
REX_HOOK_RAW(sub_8250E260) {
  Native60WriterProbeScope native60_probe_scope(base, "sub_8250E260");
  const uint32_t player = ctx.r3.u32;
  const bool scaled = Native60PoolsideScaled(base) && player < 4u;
  const uint32_t cd_addr = 0x83426FD0u + player * 116u + 75u;
  const int8_t before = scaled ? int8_t(REX_LOAD_U8(cd_addr)) : int8_t(0);
  __imp__sub_8250E260(ctx, base);
  if (scaled) {
    const int8_t after = int8_t(REX_LOAD_U8(cd_addr));
    const int8_t paced = doax2::PaceFlagsFootstepCooldown(before, after);
    if (paced != after) {
      REX_STORE_U8(cd_addr, uint8_t(paced));
    }
  }
}
DOAX2_NATIVE60_POS_PROBE(sub_8250E7A0)
DOAX2_NATIVE60_POS_PROBE(sub_8250EAB0)
DOAX2_NATIVE60_POS_PROBE(sub_8250F890)
DOAX2_NATIVE60_POS_PROBE(sub_8250FA38)
DOAX2_NATIVE60_POS_PROBE(sub_8250FC50)
DOAX2_NATIVE60_POS_PROBE(sub_8250FE28)
REX_EXTERN(__imp__sub_82510218);
REX_HOOK_RAW(sub_82510218) {
  struct Player {
    float last_x = 0, last_z = 0;
    std::array<float, 3> steps{};
    uint32_t steady = 0;
    bool carry = false;
    float carry_x = 0, carry_z = 0;
    float spread_x = 0, spread_z = 0;
    uint32_t spread_left = 0;
  };
  static std::array<Player, 4> players;
  static uint64_t fixes = 0, unwinds = 0, spreads = 0;
  const uint32_t player = ctx.r3.u32;
  const uint64_t flags = native60_flags_frame.load(std::memory_order_relaxed);
  const bool active = player < 4 && flags != ~0ull &&
                      Doax2EngineFrameCount() - flags <= 2;
  if (!active) {
    if (player < 4) players[player] = {};
    __imp__sub_82510218(ctx, base);
    return;
  }
  const auto rm_cfg = doax2::FlagsRootMotionConfig(Native60BeachFlagsScaled(base));
  Player& p = players[player];
  const uint32_t delta = 0x83426FD0 + player * 116;
  float x = Native60LoadFloat(base, delta), z = Native60LoadFloat(base, delta + 8);
  const float raw_x = x, raw_z = z;
  const float last = std::sqrt(p.last_x * p.last_x + p.last_z * p.last_z);
  bool steady_steps = last > 0;
  for (float s : p.steps)
    steady_steps = steady_steps && s >= rm_cfg.min_step && s <= rm_cfg.max_step &&
                   std::fabs(s - last) <= 0.4f * last;
  const float along = last > 0 ? (x * p.last_x + z * p.last_z) / (last * last) : 0.0f;
  bool record = true;
  if (p.carry) {
    p.carry = false;
    const float carried = p.carry_x * p.carry_x + p.carry_z * p.carry_z;
    const float catch_up = x * p.carry_x + z * p.carry_z;
    if (carried > 0 && catch_up > 1.5f * carried && catch_up < 3.0f * carried) {
      x -= p.carry_x;
      z -= p.carry_z;
      ++unwinds;
    }
    p.steady = 1;
  } else if (x == 0.0f && z == 0.0f && p.steady >= rm_cfg.min_steady_carry && steady_steps) {
    x = p.last_x;
    z = p.last_z;
    p.carry = true;
    p.carry_x = x;
    p.carry_z = z;
    p.steady = 0;
    record = false;
    if (++fixes <= 6 || fixes % 200 == 0)
      REXLOG_INFO("DOAX2 native60 root motion stall carried: player={} step=({:.4f},{:.4f}) "
                  "fixes={} unwinds={} spreads={}", player, x, z, fixes, unwinds, spreads);
  } else if (p.steady >= rm_cfg.min_steady_spread && steady_steps && !p.spread_left &&
             along > 1.6f && along < 2.6f) {
    p.spread_x = (x - p.last_x) / float(rm_cfg.spread_frames);
    p.spread_z = (z - p.last_z) / float(rm_cfg.spread_frames);
    p.spread_left = rm_cfg.spread_frames;
    x = p.last_x;
    z = p.last_z;
    p.steady = 0;
    record = false;
    if (++spreads <= 6 || spreads % 200 == 0)
      REXLOG_INFO("DOAX2 native60 root motion double step spread: player={} extra=({:.4f},{:.4f}) "
                  "spreads={}", player, p.spread_x * float(rm_cfg.spread_frames),
                  p.spread_z * float(rm_cfg.spread_frames), spreads);
  } else if (p.spread_left) {
    x += p.spread_x;
    z += p.spread_z;
    --p.spread_left;
  }
  if (record) {
    p.steps = {p.steps[1], p.steps[2], std::sqrt(x * x + z * z)};
    p.last_x = x;
    p.last_z = z;
    p.steady = std::min<uint32_t>(p.steady + 1, 1000);
  }
  if (x != raw_x) REX_STORE_U32(delta, std::bit_cast<uint32_t>(x));
  if (z != raw_z) REX_STORE_U32(delta + 8, std::bit_cast<uint32_t>(z));
  __imp__sub_82510218(ctx, base);
}
DOAX2_NATIVE60_POS_PROBE(sub_825103C0)
DOAX2_NATIVE60_POS_PROBE(sub_82511850)
DOAX2_NATIVE60_POS_PROBE(sub_82511AB8)
DOAX2_NATIVE60_POS_PROBE(sub_82511E00)
DOAX2_NATIVE60_POS_PROBE(sub_82511F00)
DOAX2_NATIVE60_POS_PROBE(sub_82511FA8)
DOAX2_NATIVE60_POS_PROBE(sub_82513058)
DOAX2_NATIVE60_POS_PROBE(sub_82513430)
DOAX2_NATIVE60_POS_PROBE(sub_82515748)
DOAX2_NATIVE60_POS_PROBE(sub_82515F30)
DOAX2_NATIVE60_POS_PROBE(sub_825160D0)
DOAX2_NATIVE60_POS_PROBE(sub_82517928)
DOAX2_NATIVE60_POS_PROBE(sub_82517DA8)
DOAX2_NATIVE60_POS_PROBE(sub_82517F48)
DOAX2_NATIVE60_POS_PROBE(sub_82518C50)
DOAX2_NATIVE60_POS_PROBE(sub_82519120)
DOAX2_NATIVE60_POS_PROBE(sub_82519728)
DOAX2_NATIVE60_POS_PROBE(sub_825359F0)
DOAX2_NATIVE60_POS_PROBE(sub_8255A248)
DOAX2_NATIVE60_POS_PROBE(sub_82561390)
DOAX2_NATIVE60_POS_PROBE(sub_82597038)
DOAX2_NATIVE60_POS_PROBE(sub_8259ABB0)
DOAX2_NATIVE60_POS_PROBE(sub_8259AE90)
DOAX2_NATIVE60_POS_PROBE(sub_8259B0D8)
DOAX2_NATIVE60_POS_PROBE(sub_8259B180)
DOAX2_NATIVE60_POS_PROBE(sub_8259B550)
DOAX2_NATIVE60_POS_PROBE(sub_825A4A68)
DOAX2_NATIVE60_POS_PROBE(sub_825A57F8)
DOAX2_NATIVE60_POS_PROBE(sub_825B3110)
DOAX2_NATIVE60_POS_PROBE(sub_825B3208)
DOAX2_NATIVE60_POS_PROBE(sub_825B33C0)
DOAX2_NATIVE60_POS_PROBE(sub_825B3498)
DOAX2_NATIVE60_POS_PROBE(sub_825B3680)
DOAX2_NATIVE60_POS_PROBE(sub_825B38B8)
DOAX2_NATIVE60_POS_PROBE(sub_825D3140)
DOAX2_NATIVE60_POS_PROBE(sub_825D3330)
DOAX2_NATIVE60_POS_PROBE(sub_825D4010)
DOAX2_NATIVE60_POS_PROBE(sub_825E7468)
DOAX2_NATIVE60_POS_PROBE(sub_825E9478)
DOAX2_NATIVE60_POS_PROBE(sub_825ECBE8)
DOAX2_NATIVE60_POS_PROBE(sub_825F06A8)
DOAX2_NATIVE60_POS_PROBE(sub_82611A50)
DOAX2_NATIVE60_POS_PROBE(sub_82612330)
DOAX2_NATIVE60_POS_PROBE(sub_82612850)
DOAX2_NATIVE60_POS_PROBE(sub_82627FB0)
DOAX2_NATIVE60_POS_PROBE(sub_8262DD90)
DOAX2_NATIVE60_POS_PROBE(sub_8263DB38)
DOAX2_NATIVE60_POS_PROBE(sub_8263F740)
DOAX2_NATIVE60_POS_PROBE(sub_82640500)
DOAX2_NATIVE60_POS_PROBE(sub_82641EF0)
DOAX2_NATIVE60_POS_PROBE(sub_826423C0)
DOAX2_NATIVE60_POS_PROBE(sub_82642510)
DOAX2_NATIVE60_POS_PROBE(sub_82642BD8)
DOAX2_NATIVE60_POS_PROBE(sub_82643918)
DOAX2_NATIVE60_POS_PROBE(sub_826439A0)
DOAX2_NATIVE60_POS_PROBE(sub_82643A38)
DOAX2_NATIVE60_POS_PROBE(sub_82643DD8)
DOAX2_NATIVE60_POS_PROBE(sub_82643EC8)
DOAX2_NATIVE60_POS_PROBE(sub_82643F50)
DOAX2_NATIVE60_POS_PROBE(sub_82643FC8)
DOAX2_NATIVE60_POS_PROBE(sub_82644288)
DOAX2_NATIVE60_POS_PROBE(sub_826445D0)
DOAX2_NATIVE60_POS_PROBE(sub_826446C8)
DOAX2_NATIVE60_POS_PROBE(sub_82644820)
DOAX2_NATIVE60_POS_PROBE(sub_82649218)
DOAX2_NATIVE60_POS_PROBE(sub_82660738)
DOAX2_NATIVE60_POS_PROBE(sub_82663E10)
DOAX2_NATIVE60_POS_PROBE(sub_8266CD40)
DOAX2_NATIVE60_POS_PROBE(sub_8266D4A8)
DOAX2_NATIVE60_POS_PROBE(sub_82675FE0)
DOAX2_NATIVE60_POS_PROBE(sub_826763E0)
DOAX2_NATIVE60_POS_PROBE(sub_82676EC8)
DOAX2_NATIVE60_POS_PROBE(sub_826770D0)
DOAX2_NATIVE60_POS_PROBE(sub_82677598)
DOAX2_NATIVE60_POS_PROBE(sub_826777C0)
DOAX2_NATIVE60_POS_PROBE(sub_82677B38)
DOAX2_NATIVE60_POS_PROBE(sub_82677FE0)
DOAX2_NATIVE60_POS_PROBE(sub_82678310)
DOAX2_NATIVE60_POS_PROBE(sub_826784D8)
DOAX2_NATIVE60_POS_PROBE(sub_826785B0)
DOAX2_NATIVE60_POS_PROBE(sub_82678688)
DOAX2_NATIVE60_POS_PROBE(sub_82678E50)
DOAX2_NATIVE60_POS_PROBE(sub_82678EB0)
DOAX2_NATIVE60_POS_PROBE(sub_826792A0)
DOAX2_NATIVE60_POS_PROBE(sub_82679438)
DOAX2_NATIVE60_POS_PROBE(sub_82679518)
DOAX2_NATIVE60_POS_PROBE(sub_826796F8)
DOAX2_NATIVE60_POS_PROBE(sub_82679E30)
DOAX2_NATIVE60_POS_PROBE(sub_82679F60)
DOAX2_NATIVE60_POS_PROBE(sub_8267A080)
DOAX2_NATIVE60_POS_PROBE(sub_8267A638)
DOAX2_NATIVE60_POS_PROBE(sub_8267A838)
DOAX2_NATIVE60_POS_PROBE(sub_8267A8B8)
DOAX2_NATIVE60_POS_PROBE(sub_8267A980)
DOAX2_NATIVE60_POS_PROBE(sub_8267AF70)
DOAX2_NATIVE60_POS_PROBE(sub_8267B0F0)
DOAX2_NATIVE60_POS_PROBE(sub_8267B638)
DOAX2_NATIVE60_POS_PROBE(sub_8267B6D0)
DOAX2_NATIVE60_POS_PROBE(sub_8267B730)
DOAX2_NATIVE60_POS_PROBE(sub_8267BAE0)
DOAX2_NATIVE60_POS_PROBE(sub_8267BBC0)
DOAX2_NATIVE60_POS_PROBE(sub_8267BCF0)
DOAX2_NATIVE60_POS_PROBE(sub_8267BF18)
DOAX2_NATIVE60_POS_PROBE(sub_8267C200)
DOAX2_NATIVE60_POS_PROBE(sub_8267C418)
DOAX2_NATIVE60_POS_PROBE(sub_8267C928)
DOAX2_NATIVE60_POS_PROBE(sub_8267CA70)
DOAX2_NATIVE60_POS_PROBE(sub_8267CDE8)
DOAX2_NATIVE60_POS_PROBE(sub_8267CF60)
DOAX2_NATIVE60_POS_PROBE(sub_8267D148)
DOAX2_NATIVE60_POS_PROBE(sub_8267D1C8)
DOAX2_NATIVE60_POS_PROBE(sub_8267D318)
DOAX2_NATIVE60_POS_PROBE(sub_8267D968)
DOAX2_NATIVE60_POS_PROBE(sub_8267DAD8)
DOAX2_NATIVE60_POS_PROBE(sub_8267E318)
DOAX2_NATIVE60_POS_PROBE(sub_8267E5C8)
DOAX2_NATIVE60_POS_PROBE(sub_8267E768)
DOAX2_NATIVE60_POS_PROBE(sub_8267E9A8)
DOAX2_NATIVE60_POS_PROBE(sub_8267EA88)
DOAX2_NATIVE60_POS_PROBE(sub_8267EC18)
DOAX2_NATIVE60_POS_PROBE(sub_8267EE00)
DOAX2_NATIVE60_POS_PROBE(sub_8267F3E8)
DOAX2_NATIVE60_POS_PROBE(sub_8267F968)
DOAX2_NATIVE60_POS_PROBE(sub_8267FE18)
DOAX2_NATIVE60_POS_PROBE(sub_82680918)
DOAX2_NATIVE60_POS_PROBE(sub_82680D88)
DOAX2_NATIVE60_POS_PROBE(sub_82680FB0)
DOAX2_NATIVE60_POS_PROBE(sub_82682948)
DOAX2_NATIVE60_POS_PROBE(sub_82682B00)
DOAX2_NATIVE60_POS_PROBE(sub_82682F60)
DOAX2_NATIVE60_POS_PROBE(sub_82683DB0)
DOAX2_NATIVE60_POS_PROBE(sub_82683EC8)
DOAX2_NATIVE60_POS_PROBE(sub_826843B0)
DOAX2_NATIVE60_POS_PROBE(sub_82684588)
DOAX2_NATIVE60_POS_PROBE(sub_82684760)
DOAX2_NATIVE60_POS_PROBE(sub_82685C68)
DOAX2_NATIVE60_POS_PROBE(sub_82685E60)
DOAX2_NATIVE60_POS_PROBE(sub_82686078)
DOAX2_NATIVE60_POS_PROBE(sub_826861B0)
DOAX2_NATIVE60_POS_PROBE(sub_826862B8)
DOAX2_NATIVE60_POS_PROBE(sub_82686338)
DOAX2_NATIVE60_POS_PROBE(sub_82686648)
DOAX2_NATIVE60_POS_PROBE(sub_82686780)
DOAX2_NATIVE60_POS_PROBE(sub_82686B10)
DOAX2_NATIVE60_POS_PROBE(sub_82686FF8)
DOAX2_NATIVE60_POS_PROBE(sub_826876D0)
DOAX2_NATIVE60_POS_PROBE(sub_826878E0)
DOAX2_NATIVE60_POS_PROBE(sub_82687DC0)
DOAX2_NATIVE60_POS_PROBE(sub_82688170)
DOAX2_NATIVE60_POS_PROBE(sub_82688268)
DOAX2_NATIVE60_POS_PROBE(sub_82688448)
DOAX2_NATIVE60_POS_PROBE(sub_826896A0)
DOAX2_NATIVE60_POS_PROBE(sub_826898E8)
DOAX2_NATIVE60_POS_PROBE(sub_82689D88)
DOAX2_NATIVE60_POS_PROBE(sub_82689F38)
DOAX2_NATIVE60_POS_PROBE(sub_8268A028)
DOAX2_NATIVE60_POS_PROBE(sub_8268A5B8)
DOAX2_NATIVE60_POS_PROBE(sub_8268A7C8)
DOAX2_NATIVE60_POS_PROBE(sub_8268AF70)
DOAX2_NATIVE60_POS_PROBE(sub_8268B6D8)
DOAX2_NATIVE60_POS_PROBE(sub_8268C320)
DOAX2_NATIVE60_POS_PROBE(sub_8268C498)
DOAX2_NATIVE60_POS_PROBE(sub_8268C618)
DOAX2_NATIVE60_POS_PROBE(sub_8268C7A0)
DOAX2_NATIVE60_POS_PROBE(sub_8268C8A8)
DOAX2_NATIVE60_POS_PROBE(sub_8268DA38)
DOAX2_NATIVE60_POS_PROBE(sub_8268DDC8)
DOAX2_NATIVE60_POS_PROBE(sub_8268DF20)
DOAX2_NATIVE60_POS_PROBE(sub_8268E0F8)
DOAX2_NATIVE60_POS_PROBE(sub_8268E1D0)
DOAX2_NATIVE60_POS_PROBE(sub_8268E290)
DOAX2_NATIVE60_POS_PROBE(sub_8268E4C0)
DOAX2_NATIVE60_POS_PROBE(sub_8268E6F8)
DOAX2_NATIVE60_POS_PROBE(sub_8268E858)
DOAX2_NATIVE60_POS_PROBE(sub_8268EB28)
DOAX2_NATIVE60_POS_PROBE(sub_8268EBC8)
DOAX2_NATIVE60_POS_PROBE(sub_8268ED60)
DOAX2_NATIVE60_POS_PROBE(sub_8268F768)
DOAX2_NATIVE60_POS_PROBE(sub_8268F930)
DOAX2_NATIVE60_POS_PROBE(sub_8268FA38)
DOAX2_NATIVE60_POS_PROBE(sub_8268FE80)
DOAX2_NATIVE60_POS_PROBE(sub_8268FF28)
DOAX2_NATIVE60_POS_PROBE(sub_826902C0)
DOAX2_NATIVE60_POS_PROBE(sub_82690438)
DOAX2_NATIVE60_POS_PROBE(sub_826906B0)
DOAX2_NATIVE60_POS_PROBE(sub_826911A0)
DOAX2_NATIVE60_POS_PROBE(sub_82691428)
DOAX2_NATIVE60_POS_PROBE(sub_82691CC0)
DOAX2_NATIVE60_POS_PROBE(sub_82691F38)
DOAX2_NATIVE60_POS_PROBE(sub_82691FE0)
DOAX2_NATIVE60_POS_PROBE(sub_826923A0)
DOAX2_NATIVE60_POS_PROBE(sub_826931C8)
DOAX2_NATIVE60_POS_PROBE(sub_826965F8)
DOAX2_NATIVE60_POS_PROBE(sub_82696FE0)
DOAX2_NATIVE60_POS_PROBE(sub_82697668)
DOAX2_NATIVE60_POS_PROBE(sub_82697850)
DOAX2_NATIVE60_POS_PROBE(sub_826982B8)
DOAX2_NATIVE60_POS_PROBE(sub_82699DA8)
DOAX2_NATIVE60_POS_PROBE(sub_8269A138)
DOAX2_NATIVE60_POS_PROBE(sub_8269A208)
DOAX2_NATIVE60_POS_PROBE(sub_8269A398)
DOAX2_NATIVE60_POS_PROBE(sub_8269A530)
DOAX2_NATIVE60_POS_PROBE(sub_8269AA10)
DOAX2_NATIVE60_POS_PROBE(sub_8269ADF8)
DOAX2_NATIVE60_POS_PROBE(sub_8269AF08)
DOAX2_NATIVE60_POS_PROBE(sub_8269B110)
DOAX2_NATIVE60_POS_PROBE(sub_8269B2A8)
DOAX2_NATIVE60_POS_PROBE(sub_8269B588)
DOAX2_NATIVE60_POS_PROBE(sub_8269B5B8)
DOAX2_NATIVE60_POS_PROBE(sub_8269BF60)
DOAX2_NATIVE60_POS_PROBE(sub_8269C2E8)
DOAX2_NATIVE60_POS_PROBE(sub_8269C4C8)
DOAX2_NATIVE60_POS_PROBE(sub_8269CBD0)
DOAX2_NATIVE60_POS_PROBE(sub_8269DAD0)
DOAX2_NATIVE60_POS_PROBE(sub_8269DC08)
DOAX2_NATIVE60_POS_PROBE(sub_8269E078)
DOAX2_NATIVE60_POS_PROBE(sub_8269E118)
DOAX2_NATIVE60_POS_PROBE(sub_8269E560)
DOAX2_NATIVE60_POS_PROBE(sub_8269E750)
DOAX2_NATIVE60_POS_PROBE(sub_8269E878)
DOAX2_NATIVE60_POS_PROBE(sub_8269ED40)
DOAX2_NATIVE60_POS_PROBE(sub_8269F298)
DOAX2_NATIVE60_POS_PROBE(sub_8269F9F0)
DOAX2_NATIVE60_POS_PROBE(sub_8269FBF8)
DOAX2_NATIVE60_POS_PROBE(sub_826A1560)
DOAX2_NATIVE60_POS_PROBE(sub_826A16A8)
DOAX2_NATIVE60_POS_PROBE(sub_826A1830)
DOAX2_NATIVE60_POS_PROBE(sub_826A1FD8)
DOAX2_NATIVE60_POS_PROBE(sub_826A4040)
DOAX2_NATIVE60_POS_PROBE(sub_826A43D8)
DOAX2_NATIVE60_POS_PROBE(sub_826A4630)
DOAX2_NATIVE60_POS_PROBE(sub_826A7180)
DOAX2_NATIVE60_POS_PROBE(sub_826A9B60)
DOAX2_NATIVE60_POS_PROBE(sub_826AC4C0)
DOAX2_NATIVE60_POS_PROBE(sub_826AD028)
DOAX2_NATIVE60_POS_PROBE(sub_826AD190)
DOAX2_NATIVE60_POS_PROBE(sub_826ADC70)
DOAX2_NATIVE60_POS_PROBE(sub_826ADF30)
DOAX2_NATIVE60_POS_PROBE(sub_826ADFC8)
DOAX2_NATIVE60_POS_PROBE(sub_826AEC08)
DOAX2_NATIVE60_POS_PROBE(sub_826AF238)
DOAX2_NATIVE60_POS_PROBE(sub_826AF880)
DOAX2_NATIVE60_POS_PROBE(sub_826BC838)
DOAX2_NATIVE60_POS_PROBE(sub_826BCBC8)
DOAX2_NATIVE60_POS_PROBE(sub_826BCE00)
DOAX2_NATIVE60_POS_PROBE(sub_826BD040)
DOAX2_NATIVE60_POS_PROBE(sub_826CCDA8)
DOAX2_NATIVE60_POS_PROBE(sub_826CCEE8)
DOAX2_NATIVE60_POS_PROBE(sub_826CD090)
DOAX2_NATIVE60_POS_PROBE(sub_826CD3F0)
DOAX2_NATIVE60_POS_PROBE(sub_826CDEF0)
DOAX2_NATIVE60_POS_PROBE(sub_826D1D98)
DOAX2_NATIVE60_POS_PROBE(sub_826DAD48)
DOAX2_NATIVE60_POS_PROBE(sub_826DBFA0)
DOAX2_NATIVE60_POS_PROBE(sub_826DC458)
DOAX2_NATIVE60_POS_PROBE(sub_826E2C18)
DOAX2_NATIVE60_POS_PROBE(sub_826E5EC0)
DOAX2_NATIVE60_POS_PROBE(sub_826EF868)
DOAX2_NATIVE60_POS_PROBE(sub_826F0540)

DOAX2_NATIVE60_POS_PROBE(sub_82410000)
DOAX2_NATIVE60_POS_PROBE(sub_82410048)
DOAX2_NATIVE60_POS_PROBE(sub_82410098)
DOAX2_NATIVE60_POS_PROBE(sub_824101B0)
DOAX2_NATIVE60_POS_PROBE(sub_824102F8)
DOAX2_NATIVE60_POS_PROBE(sub_82410408)
DOAX2_NATIVE60_POS_PROBE(sub_82410490)
DOAX2_NATIVE60_POS_PROBE(sub_82410520)
DOAX2_NATIVE60_POS_PROBE(sub_824105D0)
DOAX2_NATIVE60_POS_PROBE(sub_82410698)
DOAX2_NATIVE60_POS_PROBE(sub_82410778)
DOAX2_NATIVE60_POS_PROBE(sub_82410800)
DOAX2_NATIVE60_POS_PROBE(sub_82410928)
DOAX2_NATIVE60_POS_PROBE(sub_82410990)
DOAX2_NATIVE60_POS_PROBE(sub_82410A18)
DOAX2_NATIVE60_POS_PROBE(sub_82410A90)
DOAX2_NATIVE60_POS_PROBE(sub_82410AF8)
DOAX2_NATIVE60_POS_PROBE(sub_82410B68)
DOAX2_NATIVE60_POS_PROBE(sub_82410BD0)
DOAX2_NATIVE60_POS_PROBE(sub_82410BE0)
DOAX2_NATIVE60_POS_PROBE(sub_82410C50)
DOAX2_NATIVE60_POS_PROBE(sub_82410D20)
DOAX2_NATIVE60_POS_PROBE(sub_82410D68)
DOAX2_NATIVE60_POS_PROBE(sub_82410DC8)
DOAX2_NATIVE60_POS_PROBE(sub_82410E48)
// sub_824110C0 (photo shot) has its own hook (hires_photos).
// sub_82411360 (photo file write) has its own hook (hires_photos).
DOAX2_NATIVE60_POS_PROBE(sub_82411438)
DOAX2_NATIVE60_POS_PROBE(sub_82411690)
DOAX2_NATIVE60_POS_PROBE(sub_82411760)
DOAX2_NATIVE60_POS_PROBE(sub_824118A0)
DOAX2_NATIVE60_POS_PROBE(sub_824119C0)
DOAX2_NATIVE60_POS_PROBE(sub_82411AD8)
DOAX2_NATIVE60_POS_PROBE(sub_82411C10)
DOAX2_NATIVE60_POS_PROBE(sub_824122C8)
DOAX2_NATIVE60_POS_PROBE(sub_824123A0)
DOAX2_NATIVE60_POS_PROBE(sub_82412600)
DOAX2_NATIVE60_POS_PROBE(sub_82412AC8)
DOAX2_NATIVE60_POS_PROBE(sub_82412BA8)
DOAX2_NATIVE60_POS_PROBE(sub_82412C60)
DOAX2_NATIVE60_POS_PROBE(sub_82412DB0)
DOAX2_NATIVE60_POS_PROBE(sub_82412EA0)
DOAX2_NATIVE60_POS_PROBE(sub_82413080)
DOAX2_NATIVE60_POS_PROBE(sub_824130D8)
DOAX2_NATIVE60_POS_PROBE(sub_824131C0)
DOAX2_NATIVE60_POS_PROBE(sub_82413318)
DOAX2_NATIVE60_POS_PROBE(sub_82413378)
DOAX2_NATIVE60_POS_PROBE(sub_824133C0)
DOAX2_NATIVE60_POS_PROBE(sub_82413410)
DOAX2_NATIVE60_POS_PROBE(sub_82413460)
DOAX2_NATIVE60_POS_PROBE(sub_82413500)
DOAX2_NATIVE60_POS_PROBE(sub_82413548)
DOAX2_NATIVE60_POS_PROBE(sub_82413628)
DOAX2_NATIVE60_POS_PROBE(sub_82413678)
DOAX2_NATIVE60_POS_PROBE(sub_824136D8)
DOAX2_NATIVE60_POS_PROBE(sub_82413738)
DOAX2_NATIVE60_POS_PROBE(sub_824137C0)
DOAX2_NATIVE60_POS_PROBE(sub_82413958)
DOAX2_NATIVE60_POS_PROBE(sub_82413A10)
DOAX2_NATIVE60_POS_PROBE(sub_82413AD0)
DOAX2_NATIVE60_POS_PROBE(sub_82413C18)
DOAX2_NATIVE60_POS_PROBE(sub_82413D88)
DOAX2_NATIVE60_POS_PROBE(sub_82413E28)
DOAX2_NATIVE60_POS_PROBE(sub_82413ED0)
DOAX2_NATIVE60_POS_PROBE(sub_82414018)
DOAX2_NATIVE60_POS_PROBE(sub_82414090)
DOAX2_NATIVE60_POS_PROBE(sub_82414100)
DOAX2_NATIVE60_POS_PROBE(sub_82414168)
DOAX2_NATIVE60_POS_PROBE(sub_824141C0)
DOAX2_NATIVE60_POS_PROBE(sub_824143F8)
DOAX2_NATIVE60_POS_PROBE(sub_82414538)
DOAX2_NATIVE60_POS_PROBE(sub_82414618)
DOAX2_NATIVE60_POS_PROBE(sub_82414850)
DOAX2_NATIVE60_POS_PROBE(sub_82414A78)
DOAX2_NATIVE60_POS_PROBE(sub_82414EF0)
DOAX2_NATIVE60_POS_PROBE(sub_82414FC8)
DOAX2_NATIVE60_POS_PROBE(sub_824150B0)
DOAX2_NATIVE60_POS_PROBE(sub_82415120)
DOAX2_NATIVE60_POS_PROBE(sub_824151F8)
DOAX2_NATIVE60_POS_PROBE(sub_82415250)
DOAX2_NATIVE60_POS_PROBE(sub_82415380)
DOAX2_NATIVE60_POS_PROBE(sub_824153D0)
DOAX2_NATIVE60_POS_PROBE(sub_82415478)
DOAX2_NATIVE60_POS_PROBE(sub_82415558)
DOAX2_NATIVE60_POS_PROBE(sub_82415640)
DOAX2_NATIVE60_POS_PROBE(sub_82415738)
DOAX2_NATIVE60_POS_PROBE(sub_824157C8)
DOAX2_NATIVE60_POS_PROBE(sub_82415888)
DOAX2_NATIVE60_POS_PROBE(sub_82415930)
DOAX2_NATIVE60_POS_PROBE(sub_82415B20)
DOAX2_NATIVE60_POS_PROBE(sub_82415B78)
DOAX2_NATIVE60_POS_PROBE(sub_82415C48)
DOAX2_NATIVE60_POS_PROBE(sub_82415CE0)
DOAX2_NATIVE60_POS_PROBE(sub_82415DA8)
DOAX2_NATIVE60_POS_PROBE(sub_82415E18)
DOAX2_NATIVE60_POS_PROBE(sub_82415E88)
DOAX2_NATIVE60_POS_PROBE(sub_82416DD8)
DOAX2_NATIVE60_POS_PROBE(sub_82416FD8)
DOAX2_NATIVE60_POS_PROBE(sub_82417080)
DOAX2_NATIVE60_POS_PROBE(sub_82417150)
DOAX2_NATIVE60_POS_PROBE(sub_82417220)
DOAX2_NATIVE60_POS_PROBE(sub_82417270)
DOAX2_NATIVE60_POS_PROBE(sub_82417528)
DOAX2_NATIVE60_POS_PROBE(sub_82417638)
DOAX2_NATIVE60_POS_PROBE(sub_824176B8)
DOAX2_NATIVE60_POS_PROBE(sub_82417748)
DOAX2_NATIVE60_POS_PROBE(sub_82417988)
DOAX2_NATIVE60_POS_PROBE(sub_82417A58)
DOAX2_NATIVE60_POS_PROBE(sub_82417B28)
DOAX2_NATIVE60_POS_PROBE(sub_82417BF8)
DOAX2_NATIVE60_POS_PROBE(sub_82417D68)
DOAX2_NATIVE60_POS_PROBE(sub_82417E28)
DOAX2_NATIVE60_POS_PROBE(sub_824180E8)
DOAX2_NATIVE60_POS_PROBE(sub_82418C88)
DOAX2_NATIVE60_POS_PROBE(sub_82418D10)
DOAX2_NATIVE60_POS_PROBE(sub_82418DC0)
DOAX2_NATIVE60_POS_PROBE(sub_82418F70)
DOAX2_NATIVE60_POS_PROBE(sub_82419088)
DOAX2_NATIVE60_POS_PROBE(sub_824190F8)
DOAX2_NATIVE60_POS_PROBE(sub_82419218)
DOAX2_NATIVE60_POS_PROBE(sub_824195C8)
DOAX2_NATIVE60_POS_PROBE(sub_824199B0)
DOAX2_NATIVE60_POS_PROBE(sub_82419DF0)
DOAX2_NATIVE60_POS_PROBE(sub_82419F68)
DOAX2_NATIVE60_POS_PROBE(sub_8241A338)
DOAX2_NATIVE60_POS_PROBE(sub_8241A3A0)
DOAX2_NATIVE60_POS_PROBE(sub_8241A770)
DOAX2_NATIVE60_POS_PROBE(sub_8241ABD8)
DOAX2_NATIVE60_POS_PROBE(sub_8241B080)
DOAX2_NATIVE60_POS_PROBE(sub_8241D4A8)
DOAX2_NATIVE60_POS_PROBE(sub_8241D510)
DOAX2_NATIVE60_POS_PROBE(sub_8241E788)
DOAX2_NATIVE60_POS_PROBE(sub_8241E808)
DOAX2_NATIVE60_POS_PROBE(sub_8241EA40)
DOAX2_NATIVE60_POS_PROBE(sub_8241EDA0)
DOAX2_NATIVE60_POS_PROBE(sub_8241F070)
DOAX2_NATIVE60_POS_PROBE(sub_8241F098)
DOAX2_NATIVE60_POS_PROBE(sub_8241F0C0)
DOAX2_NATIVE60_POS_PROBE(sub_8241F0E8)
DOAX2_NATIVE60_POS_PROBE(sub_8241F308)
DOAX2_NATIVE60_POS_PROBE(sub_8241F3E0)
DOAX2_NATIVE60_POS_PROBE(sub_8241F4B8)
DOAX2_NATIVE60_POS_PROBE(sub_8241F5A8)
DOAX2_NATIVE60_POS_PROBE(sub_8241F668)
DOAX2_NATIVE60_POS_PROBE(sub_8241F888)
DOAX2_NATIVE60_POS_PROBE(sub_8241FBB0)
DOAX2_NATIVE60_POS_PROBE(sub_8241FFB0)
DOAX2_NATIVE60_POS_PROBE(sub_82420160)
DOAX2_NATIVE60_POS_PROBE(sub_824201B0)
DOAX2_NATIVE60_POS_PROBE(sub_82420200)
DOAX2_NATIVE60_POS_PROBE(sub_82420238)
DOAX2_NATIVE60_POS_PROBE(sub_82420308)
DOAX2_NATIVE60_POS_PROBE(sub_82420408)
DOAX2_NATIVE60_POS_PROBE(sub_82420610)
DOAX2_NATIVE60_POS_PROBE(sub_82420660)
DOAX2_NATIVE60_POS_PROBE(sub_824207B8)
DOAX2_NATIVE60_POS_PROBE(sub_82420A48)
DOAX2_NATIVE60_POS_PROBE(sub_82420AB0)
DOAX2_NATIVE60_POS_PROBE(sub_82420B10)
DOAX2_NATIVE60_POS_PROBE(sub_82420B38)
DOAX2_NATIVE60_POS_PROBE(sub_82420B68)
DOAX2_NATIVE60_POS_PROBE(sub_82420BF0)
DOAX2_NATIVE60_POS_PROBE(sub_82420C20)
DOAX2_NATIVE60_POS_PROBE(sub_82422878)
DOAX2_NATIVE60_POS_PROBE(sub_824228E0)
DOAX2_NATIVE60_POS_PROBE(sub_824229A8)
DOAX2_NATIVE60_POS_PROBE(sub_82422AB8)
DOAX2_NATIVE60_POS_PROBE(sub_82422C10)
DOAX2_NATIVE60_POS_PROBE(sub_82422F98)
DOAX2_NATIVE60_POS_PROBE(sub_824233E8)
DOAX2_NATIVE60_POS_PROBE(sub_82423A00)
DOAX2_NATIVE60_POS_PROBE(sub_82423AA0)
DOAX2_NATIVE60_POS_PROBE(sub_82423AC0)
DOAX2_NATIVE60_POS_PROBE(sub_82424070)
DOAX2_NATIVE60_POS_PROBE(sub_824240B0)
DOAX2_NATIVE60_POS_PROBE(sub_824240F8)
DOAX2_NATIVE60_POS_PROBE(sub_82424188)
DOAX2_NATIVE60_POS_PROBE(sub_82424228)
DOAX2_NATIVE60_POS_PROBE(sub_82424320)
DOAX2_NATIVE60_POS_PROBE(sub_82424340)
DOAX2_NATIVE60_POS_PROBE(sub_82424400)
DOAX2_NATIVE60_POS_PROBE(sub_824244D0)
DOAX2_NATIVE60_POS_PROBE(sub_82426F70)
DOAX2_NATIVE60_POS_PROBE(sub_82427318)
DOAX2_NATIVE60_POS_PROBE(sub_82427430)
DOAX2_NATIVE60_POS_PROBE(sub_82427D88)
DOAX2_NATIVE60_POS_PROBE(sub_82427E28)
DOAX2_NATIVE60_POS_PROBE(sub_824297D8)
DOAX2_NATIVE60_POS_PROBE(sub_82429AD8)
DOAX2_NATIVE60_POS_PROBE(sub_82429B48)
DOAX2_NATIVE60_POS_PROBE(sub_82429BA0)
DOAX2_NATIVE60_POS_PROBE(sub_82429BF8)
DOAX2_NATIVE60_POS_PROBE(sub_82429C50)
DOAX2_NATIVE60_POS_PROBE(sub_8242A518)
DOAX2_NATIVE60_POS_PROBE(sub_8242A608)
DOAX2_NATIVE60_POS_PROBE(sub_8242A680)
DOAX2_NATIVE60_POS_PROBE(sub_8242AA08)
DOAX2_NATIVE60_POS_PROBE(sub_8242ABC0)
DOAX2_NATIVE60_POS_PROBE(sub_8242B920)
DOAX2_NATIVE60_POS_PROBE(sub_8242C0A0)
DOAX2_NATIVE60_POS_PROBE(sub_8242C458)
DOAX2_NATIVE60_POS_PROBE(sub_8242C520)
DOAX2_NATIVE60_POS_PROBE(sub_8242C718)
DOAX2_NATIVE60_POS_PROBE(sub_8242C8F0)
DOAX2_NATIVE60_POS_PROBE(sub_8242C9F0)
DOAX2_NATIVE60_POS_PROBE(sub_8242CAB0)
DOAX2_NATIVE60_POS_PROBE(sub_8242CBD0)
DOAX2_NATIVE60_POS_PROBE(sub_8242CEF0)
DOAX2_NATIVE60_POS_PROBE(sub_8242E050)
DOAX2_NATIVE60_POS_PROBE(sub_8242E1C8)
DOAX2_NATIVE60_POS_PROBE(sub_8242F1E0)
DOAX2_NATIVE60_POS_PROBE(sub_8242F250)
DOAX2_NATIVE60_POS_PROBE(sub_824300C0)
DOAX2_NATIVE60_POS_PROBE(sub_82430208)
DOAX2_NATIVE60_POS_PROBE(sub_82432798)
DOAX2_NATIVE60_POS_PROBE(sub_82432818)
DOAX2_NATIVE60_POS_PROBE(sub_824328B8)
DOAX2_NATIVE60_POS_PROBE(sub_82432A58)
DOAX2_NATIVE60_POS_PROBE(sub_82432C58)
DOAX2_NATIVE60_POS_PROBE(sub_82432D80)
DOAX2_NATIVE60_POS_PROBE(sub_82432E90)
DOAX2_NATIVE60_POS_PROBE(sub_82433068)
DOAX2_NATIVE60_POS_PROBE(sub_82433138)
DOAX2_NATIVE60_POS_PROBE(sub_824332E8)
DOAX2_NATIVE60_POS_PROBE(sub_82433598)
DOAX2_NATIVE60_POS_PROBE(sub_82433C08)
DOAX2_NATIVE60_POS_PROBE(sub_82434838)
DOAX2_NATIVE60_POS_PROBE(sub_82434900)
DOAX2_NATIVE60_POS_PROBE(sub_82434C38)
DOAX2_NATIVE60_POS_PROBE(sub_82434EA0)
DOAX2_NATIVE60_POS_PROBE(sub_82434FF8)
DOAX2_NATIVE60_POS_PROBE(sub_82435280)
DOAX2_NATIVE60_POS_PROBE(sub_82435B40)
DOAX2_NATIVE60_POS_PROBE(sub_82435DB8)
DOAX2_NATIVE60_POS_PROBE(sub_82435F08)
DOAX2_NATIVE60_POS_PROBE(sub_824360B8)
DOAX2_NATIVE60_POS_PROBE(sub_82436408)
DOAX2_NATIVE60_POS_PROBE(sub_82436498)
DOAX2_NATIVE60_POS_PROBE(sub_82436598)
DOAX2_NATIVE60_POS_PROBE(sub_82436630)
DOAX2_NATIVE60_POS_PROBE(sub_824368A0)
DOAX2_NATIVE60_POS_PROBE(sub_82436968)
DOAX2_NATIVE60_POS_PROBE(sub_82436AB8)
DOAX2_NATIVE60_POS_PROBE(sub_82436BA0)
DOAX2_NATIVE60_POS_PROBE(sub_82436C80)
DOAX2_NATIVE60_POS_PROBE(sub_82436D50)
DOAX2_NATIVE60_POS_PROBE(sub_82437028)
DOAX2_NATIVE60_POS_PROBE(sub_82437118)
DOAX2_NATIVE60_POS_PROBE(sub_82437250)
DOAX2_NATIVE60_POS_PROBE(sub_82437308)
DOAX2_NATIVE60_POS_PROBE(sub_82437390)
DOAX2_NATIVE60_POS_PROBE(sub_82437498)
DOAX2_NATIVE60_POS_PROBE(sub_82437C60)
DOAX2_NATIVE60_POS_PROBE(sub_82437DE8)
DOAX2_NATIVE60_POS_PROBE(sub_82437E98)
DOAX2_NATIVE60_POS_PROBE(sub_82437EF0)
DOAX2_NATIVE60_POS_PROBE(sub_82437FC0)
DOAX2_NATIVE60_POS_PROBE(sub_82438140)
DOAX2_NATIVE60_POS_PROBE(sub_82438460)
DOAX2_NATIVE60_POS_PROBE(sub_82438580)
DOAX2_NATIVE60_POS_PROBE(sub_82438648)
DOAX2_NATIVE60_POS_PROBE(sub_824386F0)
DOAX2_NATIVE60_POS_PROBE(sub_82438758)
DOAX2_NATIVE60_POS_PROBE(sub_82439000)
DOAX2_NATIVE60_POS_PROBE(sub_8243B538)
DOAX2_NATIVE60_POS_PROBE(sub_8243C408)
DOAX2_NATIVE60_POS_PROBE(sub_8243C878)
DOAX2_NATIVE60_POS_PROBE(sub_8243CB18)
DOAX2_NATIVE60_POS_PROBE(sub_8243D378)
DOAX2_NATIVE60_POS_PROBE(sub_8243DCF8)
DOAX2_NATIVE60_POS_PROBE(sub_8243DF08)
DOAX2_NATIVE60_POS_PROBE(sub_8243E0B8)
DOAX2_NATIVE60_POS_PROBE(sub_8243E9D8)
DOAX2_NATIVE60_POS_PROBE(sub_8243F1D0)
DOAX2_NATIVE60_POS_PROBE(sub_8243F3C0)
DOAX2_NATIVE60_POS_PROBE(sub_8243F550)
DOAX2_NATIVE60_POS_PROBE(sub_8243F680)
DOAX2_NATIVE60_POS_PROBE(sub_8243F988)
DOAX2_NATIVE60_POS_PROBE(sub_8243FA18)
DOAX2_NATIVE60_POS_PROBE(sub_8243FC98)
DOAX2_NATIVE60_POS_PROBE(sub_8243FEC0)

DOAX2_NATIVE60_POS_PROBE(sub_82698670)
DOAX2_NATIVE60_POS_PROBE(sub_826987A0)
DOAX2_NATIVE60_POS_PROBE(sub_82699008)
DOAX2_NATIVE60_POS_PROBE(sub_826994C8)
DOAX2_NATIVE60_POS_PROBE(sub_82699514)
DOAX2_NATIVE60_POS_PROBE(sub_82699518)
DOAX2_NATIVE60_POS_PROBE(sub_826999F0)
DOAX2_NATIVE60_POS_PROBE(sub_82699A58)
DOAX2_NATIVE60_POS_PROBE(sub_82699C28)
DOAX2_NATIVE60_POS_PROBE(sub_82699CC0)
DOAX2_NATIVE60_POS_PROBE(sub_82699F60)
DOAX2_NATIVE60_POS_PROBE(sub_8269A338)
DOAX2_NATIVE60_POS_PROBE(sub_8269A520)
DOAX2_NATIVE60_POS_PROBE(sub_8269A738)
DOAX2_NATIVE60_POS_PROBE(sub_8269A748)
DOAX2_NATIVE60_POS_PROBE(sub_8269AA00)
DOAX2_NATIVE60_POS_PROBE(sub_8269AC80)
DOAX2_NATIVE60_POS_PROBE(sub_8269ACC0)
DOAX2_NATIVE60_POS_PROBE(sub_8269AE4C)
DOAX2_NATIVE60_POS_PROBE(sub_8269AE50)
DOAX2_NATIVE60_POS_PROBE(sub_8269AEC8)
DOAX2_NATIVE60_POS_PROBE(sub_8269B268)
DOAX2_NATIVE60_POS_PROBE(sub_8269B7A0)
DOAX2_NATIVE60_POS_PROBE(sub_8269B988)
DOAX2_NATIVE60_POS_PROBE(sub_8269B9A8)
DOAX2_NATIVE60_POS_PROBE(sub_8269BDD0)
DOAX2_NATIVE60_POS_PROBE(sub_8269C220)
DOAX2_NATIVE60_POS_PROBE(sub_8269CFC0)
DOAX2_NATIVE60_POS_PROBE(sub_8269D028)
DOAX2_NATIVE60_POS_PROBE(sub_8269D118)
DOAX2_NATIVE60_POS_PROBE(sub_8269D430)
DOAX2_NATIVE60_POS_PROBE(sub_8269D550)
DOAX2_NATIVE60_POS_PROBE(sub_8269DA70)
DOAX2_NATIVE60_POS_PROBE(sub_8269DE38)
DOAX2_NATIVE60_POS_PROBE(sub_8269F0A8)
DOAX2_NATIVE60_POS_PROBE(sub_8269F3A8)
DOAX2_NATIVE60_POS_PROBE(sub_8269F488)
DOAX2_NATIVE60_POS_PROBE(sub_8269FB38)
DOAX2_NATIVE60_POS_PROBE(sub_826A0AD0)
DOAX2_NATIVE60_POS_PROBE(sub_826A13E8)
DOAX2_NATIVE60_POS_PROBE(sub_826A14A8)
DOAX2_NATIVE60_POS_PROBE(sub_826A1BF8)
DOAX2_NATIVE60_POS_PROBE(sub_826A1CC8)
DOAX2_NATIVE60_POS_PROBE(sub_826A1E98)
DOAX2_NATIVE60_POS_PROBE(sub_826A2220)
DOAX2_NATIVE60_POS_PROBE(sub_826A2340)
DOAX2_NATIVE60_POS_PROBE(sub_826A2478)
DOAX2_NATIVE60_POS_PROBE(sub_826A2610)
DOAX2_NATIVE60_POS_PROBE(sub_826A2EF0)
DOAX2_NATIVE60_POS_PROBE(sub_826A32C8)
DOAX2_NATIVE60_POS_PROBE(sub_826A33B8)
inline uint64_t native60_slide_audio_origin = 0;
inline void Native60SlideAudioParamLog(const char* name, const PPCContext& ctx, uint8_t* base, bool floats) {
  if (!REXCVAR_GET(doax2_native60_counter_scan) || !Native60WaterSlideActive(base)) return;
  const uint64_t frame = Doax2EngineFrameCount();
  if (native60_slide_audio_origin == 0 || frame - native60_slide_audio_origin > 100000)
    native60_slide_audio_origin = frame;
  if ((frame - native60_slide_audio_origin) % 600 >= 90) return;
  static std::atomic<uint32_t> lines{0};
  if (lines.fetch_add(1) >= 20000) return;
  const uint32_t list = ctx.r4.u32;
  const uint32_t count = list >= 0x40000000 ? REX_LOAD_U8(list) : 0;
  const uint32_t items = count ? REX_LOAD_U32(list + 4) : 0;
  std::string values;
  for (uint32_t i = 0; i < count && i < 8 && items >= 0x40000000; ++i) {
    const uint32_t index = REX_LOAD_U8(items + i * 8);
    const uint32_t raw = REX_LOAD_U32(items + i * 8 + 4);
    if (floats)
      values += fmt::format(" {}={:.5g}", index, std::bit_cast<float>(raw));
    else
      values += fmt::format(" {}={:08X}", index, raw);
  }
  REXLOG_INFO("DOAX2 native60 slide audio {}: frame={} sim={} lr={:08X} obj={:08X} imm={} n={}{}",
              name, frame, native60_waterslide::phase3_sim_frame == frame ? 1 : 0, uint32_t(ctx.lr), ctx.r3.u32,
              floats ? ctx.r5.u32 & 0xFF : 0, count, values);
}
REX_EXTERN(__imp__sub_82715158);
REX_EXTERN(__imp__sub_82724E68);
REX_HOOK_RAW(sub_82715158) {
  Native60SlideAudioParamLog("vars", ctx, base, true);
  __imp__sub_82715158(ctx, base);
}
REX_HOOK_RAW(sub_82724E68) {
  Native60SlideAudioParamLog("fwd", ctx, base, false);
  __imp__sub_82724E68(ctx, base);
}
// Audio engine work (8273ACC0, once per update: 3D parameter update
// 8274A980 plus bank/stream/voice housekeeping). At 60 updates per second it
// ran twice as often as the original; Pool Slide's water voice turned robotic
// only at the doubled update rate (normal at 30 updates/s even in slow
// motion). Test: run it on alternate updates (30 per second) at tick 0.5.
// F6 toggles the pacing live (A/B).
REX_EXTERN(__imp__sub_8273ACC0);
REX_HOOK_RAW(sub_8273ACC0) {
  static constexpr bool pacing_on = false;
  static uint64_t last_frame = ~0ull;
  static bool ran_last = false;
  const uint64_t frame = Doax2EngineFrameCount();
  if (pacing_on && float(REXCVAR_GET(doax2_native60_tick_scale)) == 0.5f && frame != last_frame) {
    // Alternate by call (not frame parity) so a skipped engine frame never
    // stalls the audio work for two updates.
    last_frame = frame;
    if (ran_last) {
      ran_last = false;
      return;
    }
    ran_last = true;
  }
  static std::atomic<uint64_t> calls{0};
  const uint64_t n = ++calls;
  if (n <= 2 || n % 3600 == 0)
    REXLOG_INFO("DOAX2 native60 audio work: calls={} frame={} pacing={}", n, frame, pacing_on ? 1 : 0);
  __imp__sub_8273ACC0(ctx, base);
}
// Audio capture (diagnostics, Pool Slide robotic water sound): every mixed
// frame the title hands to XAudioSubmitRenderDriverFrame (827147F8; 6 channels
// x 256 samples, planar big-endian float, 48 kHz) while a slide session is
// active goes to logs/slide_audio_<n>.wav (interleaved little-endian float)
// plus logs/slide_audio_<n>.frames (u64 engine frame + u8 sim flag per audio
// frame) to line the audio up with the paced slide updates.
namespace native60_audio_capture {
inline std::mutex mutex;
inline FILE* wav = nullptr;
inline FILE* frames = nullptr;
inline uint32_t data_bytes = 0;
inline uint32_t inactive = 0;
inline uint32_t session = 0;
inline void WriteHeader(FILE* f, uint32_t bytes) {
  const uint16_t channels = 6, bits = 32, format = 3;
  const uint32_t rate = 48000, block = channels * bits / 8, byte_rate = rate * block;
  const uint32_t riff = 36 + bytes, fmt_size = 16;
  std::fseek(f, 0, SEEK_SET);
  std::fwrite("RIFF", 1, 4, f); std::fwrite(&riff, 4, 1, f); std::fwrite("WAVEfmt ", 1, 8, f);
  std::fwrite(&fmt_size, 4, 1, f); std::fwrite(&format, 2, 1, f); std::fwrite(&channels, 2, 1, f);
  std::fwrite(&rate, 4, 1, f); std::fwrite(&byte_rate, 4, 1, f);
  const uint16_t block16 = uint16_t(block);
  std::fwrite(&block16, 2, 1, f); std::fwrite(&bits, 2, 1, f);
  std::fwrite("data", 1, 4, f); std::fwrite(&bytes, 4, 1, f);
  std::fseek(f, 0, SEEK_END);
}
inline void Close() {
  if (!wav) return;
  WriteHeader(wav, data_bytes);
  std::fclose(wav);
  std::fclose(frames);
  REXLOG_INFO("DOAX2 native60 slide audio capture {} closed: {:.1f} s", session,
              double(data_bytes) / (48000.0 * 24.0));
  wav = frames = nullptr;
}
inline void Capture(uint8_t* base, uint32_t samples) {
  if (!REXCVAR_GET(doax2_native60_counter_scan)) return;
  const bool active = Native60WaterSlideActive(base);
  std::lock_guard lock(mutex);
  if (!active) {
    if (wav && ++inactive > 400) Close();
    return;
  }
  inactive = 0;
  if (!wav) {
    if (session >= 8) return;
    ++session;
    std::error_code log_ec;
    std::filesystem::create_directories("logs", log_ec);
    const std::string stem = fmt::format("logs/slide_audio_{}", session);
    wav = std::fopen((stem + ".wav").c_str(), "wb");
    frames = std::fopen((stem + ".frames").c_str(), "wb");
    if (!wav || !frames) {
      if (wav) std::fclose(wav);
      if (frames) std::fclose(frames);
      wav = frames = nullptr;
      return;
    }
    data_bytes = 0;
    WriteHeader(wav, 0);
    REXLOG_INFO("DOAX2 native60 slide audio capture {} opened at engine_frame={}", session,
                Doax2EngineFrameCount());
  }
  if (samples < 0x40000000) return;
  float out[256 * 6];
  for (uint32_t i = 0; i < 256; ++i)
    for (uint32_t c = 0; c < 6; ++c)
      out[i * 6 + c] = std::bit_cast<float>(REX_LOAD_U32(samples + (c * 256 + i) * 4));
  std::fwrite(out, sizeof(out), 1, wav);
  data_bytes += sizeof(out);
  const uint64_t frame = Doax2EngineFrameCount();
  const uint8_t sim = native60_waterslide::phase3_sim_frame == frame ? 1 : 0;
  std::fwrite(&frame, 8, 1, frames);
  std::fwrite(&sim, 1, 1, frames);
}
}
REX_EXTERN(__imp__sub_827147F8);
REX_HOOK_RAW(sub_827147F8) {
  if (ctx.r4.u32)
    native60_audio_capture::Capture(base, REX_LOAD_U32(ctx.r4.u32 - 8 + 28));
  __imp__sub_827147F8(ctx, base);
}
inline void Native60RareAudioLog(const char* name, const PPCContext& ctx, uint8_t* base) {
  if (!REXCVAR_GET(doax2_native60_counter_scan) || !Native60WaterSlideActive(base)) return;
  static std::atomic<uint32_t> lines{0};
  if (lines.fetch_add(1) >= 30000) return;
  const uint32_t back = REX_LOAD_U32(ctx.r1.u32);
  const uint32_t lr2 = back >= 0x40000000 ? REX_LOAD_U32(back - 8) : 0;
  const uint32_t back2 = back >= 0x40000000 ? REX_LOAD_U32(back) : 0;
  const uint32_t lr3 = back2 >= 0x40000000 ? REX_LOAD_U32(back2 - 8) : 0;
  const uint64_t frame = Doax2EngineFrameCount();
  REXLOG_INFO("DOAX2 native60 rare audio {}: frame={} sim={} tid={} lr={:08X} lr2={:08X} lr3={:08X} r3={:08X} r4={:08X} r5={:08X} r6={:08X} f1={:.4g}",
              name, frame, native60_waterslide::phase3_sim_frame == frame ? 1 : 0, uint32_t(gettid()), uint32_t(ctx.lr),
              lr2, lr3, ctx.r3.u32, ctx.r4.u32, ctx.r5.u32, ctx.r6.u32, ctx.f1.f64);
}
#define DOAX2_NATIVE60_RARE_AUDIO(name) \
  REX_EXTERN(__imp__##name); \
  REX_HOOK_RAW(name) { \
    Native60RareAudioLog(#name, ctx, base); \
    __imp__##name(ctx, base); \
  }
DOAX2_NATIVE60_RARE_AUDIO(sub_82713BF8)
DOAX2_NATIVE60_RARE_AUDIO(sub_82713F30)
DOAX2_NATIVE60_RARE_AUDIO(sub_82714068)
DOAX2_NATIVE60_RARE_AUDIO(sub_827142F0)
DOAX2_NATIVE60_RARE_AUDIO(sub_82714350)
DOAX2_NATIVE60_RARE_AUDIO(sub_827143B0)
DOAX2_NATIVE60_RARE_AUDIO(sub_82714478)
DOAX2_NATIVE60_RARE_AUDIO(sub_82714928)
DOAX2_NATIVE60_RARE_AUDIO(sub_82714A48)
DOAX2_NATIVE60_RARE_AUDIO(sub_827157B8)
DOAX2_NATIVE60_RARE_AUDIO(sub_82715F00)
DOAX2_NATIVE60_RARE_AUDIO(sub_82715F60)
DOAX2_NATIVE60_RARE_AUDIO(sub_827160E8)
DOAX2_NATIVE60_RARE_AUDIO(sub_82716160)
DOAX2_NATIVE60_RARE_AUDIO(sub_827163A8)
DOAX2_NATIVE60_RARE_AUDIO(sub_82716438)
DOAX2_NATIVE60_RARE_AUDIO(sub_827164B8)
DOAX2_NATIVE60_RARE_AUDIO(sub_827165C8)
DOAX2_NATIVE60_RARE_AUDIO(sub_82716790)
DOAX2_NATIVE60_RARE_AUDIO(sub_827181F8)
DOAX2_NATIVE60_RARE_AUDIO(sub_82718668)
DOAX2_NATIVE60_RARE_AUDIO(sub_82718688)
DOAX2_NATIVE60_RARE_AUDIO(sub_82718790)
DOAX2_NATIVE60_RARE_AUDIO(sub_82718888)
DOAX2_NATIVE60_RARE_AUDIO(sub_82718980)
DOAX2_NATIVE60_RARE_AUDIO(sub_827189B0)
DOAX2_NATIVE60_RARE_AUDIO(sub_82718AD0)
DOAX2_NATIVE60_RARE_AUDIO(sub_82718C50)
DOAX2_NATIVE60_RARE_AUDIO(sub_82718E70)
DOAX2_NATIVE60_RARE_AUDIO(sub_82718F20)
DOAX2_NATIVE60_RARE_AUDIO(sub_827191A0)
DOAX2_NATIVE60_RARE_AUDIO(sub_82719460)
DOAX2_NATIVE60_RARE_AUDIO(sub_82719530)
DOAX2_NATIVE60_RARE_AUDIO(sub_82719598)
DOAX2_NATIVE60_RARE_AUDIO(sub_827197D0)
DOAX2_NATIVE60_RARE_AUDIO(sub_827198A0)
DOAX2_NATIVE60_RARE_AUDIO(sub_82719918)
DOAX2_NATIVE60_RARE_AUDIO(sub_82719FB0)
DOAX2_NATIVE60_RARE_AUDIO(sub_8271A088)
DOAX2_NATIVE60_RARE_AUDIO(sub_8271A090)
DOAX2_NATIVE60_RARE_AUDIO(sub_8271A1D8)
DOAX2_NATIVE60_RARE_AUDIO(sub_8271A2E0)
DOAX2_NATIVE60_RARE_AUDIO(sub_8271A310)
DOAX2_NATIVE60_RARE_AUDIO(sub_8271A6C0)
DOAX2_NATIVE60_RARE_AUDIO(sub_8271E660)
DOAX2_NATIVE60_RARE_AUDIO(sub_8271EA18)
DOAX2_NATIVE60_RARE_AUDIO(sub_8271EC88)
DOAX2_NATIVE60_RARE_AUDIO(sub_8271EFE8)
DOAX2_NATIVE60_RARE_AUDIO(sub_8271F090)
DOAX2_NATIVE60_RARE_AUDIO(sub_8271F378)
DOAX2_NATIVE60_RARE_AUDIO(sub_8271F588)
DOAX2_NATIVE60_RARE_AUDIO(sub_8271F628)
DOAX2_NATIVE60_RARE_AUDIO(sub_8271F7E8)
DOAX2_NATIVE60_RARE_AUDIO(sub_8271F818)
DOAX2_NATIVE60_RARE_AUDIO(sub_8271F8E0)
DOAX2_NATIVE60_RARE_AUDIO(sub_8271F9D8)
DOAX2_NATIVE60_RARE_AUDIO(sub_82720830)
DOAX2_NATIVE60_RARE_AUDIO(sub_82720AB0)
DOAX2_NATIVE60_RARE_AUDIO(sub_82720B50)
DOAX2_NATIVE60_RARE_AUDIO(sub_82721BF8)
DOAX2_NATIVE60_RARE_AUDIO(sub_82721DB0)
DOAX2_NATIVE60_RARE_AUDIO(sub_82721FD8)
DOAX2_NATIVE60_RARE_AUDIO(sub_82722018)
DOAX2_NATIVE60_RARE_AUDIO(sub_82723728)
DOAX2_NATIVE60_RARE_AUDIO(sub_82723818)
DOAX2_NATIVE60_RARE_AUDIO(sub_827238E8)
DOAX2_NATIVE60_RARE_AUDIO(sub_82723AB0)
DOAX2_NATIVE60_RARE_AUDIO(sub_82723B00)
DOAX2_NATIVE60_RARE_AUDIO(sub_82723B68)
DOAX2_NATIVE60_RARE_AUDIO(sub_82723B80)
DOAX2_NATIVE60_RARE_AUDIO(sub_82723C58)
DOAX2_NATIVE60_RARE_AUDIO(sub_82723D50)
DOAX2_NATIVE60_RARE_AUDIO(sub_82723E28)
DOAX2_NATIVE60_RARE_AUDIO(sub_827249A0)
DOAX2_NATIVE60_RARE_AUDIO(sub_82724AC8)
DOAX2_NATIVE60_RARE_AUDIO(sub_82724B68)
DOAX2_NATIVE60_RARE_AUDIO(sub_82725148)
DOAX2_NATIVE60_RARE_AUDIO(sub_827274E0)
DOAX2_NATIVE60_RARE_AUDIO(sub_8273A9F8)
DOAX2_NATIVE60_RARE_AUDIO(sub_8273B178)
DOAX2_NATIVE60_RARE_AUDIO(sub_8273B1E0)
DOAX2_NATIVE60_RARE_AUDIO(sub_8273B280)
DOAX2_NATIVE60_RARE_AUDIO(sub_827473A0)
DOAX2_NATIVE60_RARE_AUDIO(sub_8274A310)
DOAX2_NATIVE60_RARE_AUDIO(sub_8274A3B8)
DOAX2_NATIVE60_RARE_AUDIO(sub_8274EB58)
DOAX2_NATIVE60_RARE_AUDIO(sub_82751120)
DOAX2_NATIVE60_RARE_AUDIO(sub_827511F0)
DOAX2_NATIVE60_RARE_AUDIO(sub_827512E8)
DOAX2_NATIVE60_RARE_AUDIO(sub_82751828)
DOAX2_NATIVE60_RARE_AUDIO(sub_82752138)
DOAX2_NATIVE60_RARE_AUDIO(sub_827524D8)
DOAX2_NATIVE60_RARE_AUDIO(sub_827527A8)
DOAX2_NATIVE60_RARE_AUDIO(sub_82752D10)
DOAX2_NATIVE60_RARE_AUDIO(sub_82755190)
DOAX2_NATIVE60_RARE_AUDIO(sub_827551D8)
DOAX2_NATIVE60_RARE_AUDIO(sub_82756958)
DOAX2_NATIVE60_RARE_AUDIO(sub_827569E0)
DOAX2_NATIVE60_RARE_AUDIO(sub_82756A48)
DOAX2_NATIVE60_RARE_AUDIO(sub_82756D88)
// Sound emitter play (82668CC8(emitter); sound = [emitter+176] +4/+8, the
// voice handle goes to emitter+52). Pool Slide (log 427, audio capture): at
// the first landing the same water loop was started on two consecutive
// updates (one slide-sim update and the in-between one), and both copies
// kept looping 16 ms apart (comb filter: the robotic water). A second start
// of the same sound on the same emitter one update after the first can only
// come from the extra 60 Hz update: skip it and keep the first voice.
// F6 toggles the dedupe live (A/B).
REX_EXTERN(__imp__sub_82668CC8);
REX_HOOK_RAW(sub_82668CC8) {
  static constexpr bool dedupe_on = false;
  const uint32_t emitter = ctx.r3.u32;
  const uint32_t info = emitter >= 0x40000000 ? REX_LOAD_U32(emitter + 176) : 0;
  const uint32_t bank = info >= 0x40000000 ? REX_LOAD_U32(info + 4) : 0;
  const uint32_t cue = info >= 0x40000000 ? REX_LOAD_U32(info + 8) : 0;
  const uint64_t frame = Doax2EngineFrameCount();
  struct Last { uint32_t emitter, bank, cue; uint64_t frame; };
  static std::mutex mutex;
  static std::array<Last, 32> recent{};
  static uint32_t next = 0;
  bool repeat = false;
  {
    std::lock_guard lock(mutex);
    for (const Last& l : recent)
      if (l.emitter == emitter && l.bank == bank && l.cue == cue && l.frame + 1 == frame) repeat = true;
    if (!repeat) {
      bool updated = false;
      for (Last& l : recent)
        if (l.emitter == emitter) { l = {emitter, bank, cue, frame}; updated = true; break; }
      if (!updated) recent[next++ % recent.size()] = {emitter, bank, cue, frame};
    }
  }
  const bool half = float(REXCVAR_GET(doax2_native60_tick_scale)) == 0.5f;
  const bool skip = repeat && half && dedupe_on;
  if (REXCVAR_GET(doax2_native60_counter_scan) && (Native60WaterSlideActive(base) || repeat)) {
    static std::atomic<uint32_t> lines{0};
    if (lines.fetch_add(1) < 4000) {
      const uint32_t back = REX_LOAD_U32(ctx.r1.u32);
      const uint32_t lr2 = back >= 0x40000000 ? REX_LOAD_U32(back - 8) : 0;
      const uint32_t back2 = back >= 0x40000000 ? REX_LOAD_U32(back) : 0;
      const uint32_t lr3 = back2 >= 0x40000000 ? REX_LOAD_U32(back2 - 8) : 0;
      const uint32_t back3 = back2 >= 0x40000000 ? REX_LOAD_U32(back2) : 0;
      const uint32_t lr4 = back3 >= 0x40000000 ? REX_LOAD_U32(back3 - 8) : 0;
      REXLOG_INFO("DOAX2 native60 emitter play: frame={} sim={} emitter={:08X} sound={:X}/{:X} handle={:08X} repeat={} skipped={} lr={:08X} lr2={:08X} lr3={:08X} lr4={:08X}",
                  frame, native60_waterslide::phase3_sim_frame == frame ? 1 : 0, emitter, bank, cue,
                  emitter >= 0x40000000 ? REX_LOAD_U32(emitter + 52) : 0, repeat ? 1 : 0, skip ? 1 : 0,
                  uint32_t(ctx.lr), lr2, lr3, lr4);
    }
  }
  if (skip) {
    ctx.r3.u64 = REX_LOAD_U32(emitter + 52);
    return;
  }
  __imp__sub_82668CC8(ctx, base);
}
// Sound event requests: 826676A0 / 82666DA0 (r3 = sound manager, r4 = event
// id, r5 = variant, f1 = volume) create a new sound object per request.
// Pool Slide (log 428): at each landing the same events (water loop 58/19,
// splashes) were requested on the slide-sim update AND the in-between 60 Hz
// update, spawning every sound twice 16 ms apart (robotic comb). A repeat of
// the same request one update later is skipped (the first handle is
// returned); a request repeated every update thus plays at 30/s as in the
// original. F6 toggles the dedupe live (A/B).
// Boot title voice ("Dead or Alive Xtreme 2") played twice after skipping
// the boot movies: log every sound request for 25 s after a movie starts or
// is skipped (experimental logging).
namespace native60_sound_events {
struct Last { uint32_t manager, event, variant, handle; uint64_t frame; };
inline std::mutex mutex;
inline std::array<Last, 64> recent{};
inline uint32_t next = 0;
template <typename F>
inline void Request(const char* name, PPCContext& ctx, uint8_t* base, F&& call) {
  const uint32_t manager = ctx.r3.u32, event = ctx.r4.u32, variant = ctx.r5.u32;
  const uint64_t frame = Doax2EngineFrameCount();
  const bool half = float(REXCVAR_GET(doax2_native60_tick_scale)) == 0.5f;
  bool repeat = false;
  uint32_t previous = 0;
  {
    std::lock_guard lock(mutex);
    for (const Last& l : recent)
      if (l.manager == manager && l.event == event && l.variant == variant && l.frame + 1 == frame) {
        repeat = true;
        previous = l.handle;
      }
  }
  const uint32_t lr = uint32_t(ctx.lr);
  const bool title_voice_repeat = lr == 0x824C0E10 && Doax2OnTitleVoiceRequest(int32_t(event));
  const bool skip = (repeat && half && event != 0xFFFFFFFFu) || title_voice_repeat;
  const double volume = ctx.f1.f64;
  if (skip) {
    ctx.r3.u64 = previous;
  } else {
    call();
    std::lock_guard lock(mutex);
    bool updated = false;
    for (Last& l : recent)
      if (l.manager == manager && l.event == event && l.variant == variant) {
        l = {manager, event, variant, ctx.r3.u32, frame};
        updated = true;
        break;
      }
    if (!updated) recent[next++ % recent.size()] = {manager, event, variant, ctx.r3.u32, frame};
  }
  if (Native60TransitionLogOn() && Doax2InBootAudioLogWindow()) {
    static std::atomic<uint32_t> boot_lines{0};
    if (boot_lines.fetch_add(1) < 400)
      REXLOG_INFO("DOAX2 boot sound {}: frame={} event={} variant={:X} vol={:.3g} repeat={} skipped={} "
                  "handle={:08X} lr={:08X}",
                  name, frame, int32_t(event), variant, volume, repeat ? 1 : 0, skip ? 1 : 0, ctx.r3.u32, lr);
  }
  if (REXCVAR_GET(doax2_native60_counter_scan) && (Native60WaterSlideActive(base) || skip)) {
    static std::atomic<uint32_t> lines{0};
    if (lines.fetch_add(1) < 6000)
      REXLOG_INFO("DOAX2 native60 sound event {}: frame={} sim={} event={} variant={:X} vol={:.3g} repeat={} skipped={} handle={:08X} lr={:08X}",
                  name, frame, native60_waterslide::phase3_sim_frame == frame ? 1 : 0, int32_t(event), variant, volume,
                  repeat ? 1 : 0, skip ? 1 : 0, ctx.r3.u32, lr);
  }
}
}
REX_EXTERN(__imp__sub_826676A0);
REX_EXTERN(__imp__sub_82666DA0);
REX_HOOK_RAW(sub_826676A0) {
  native60_sound_events::Request("826676A0", ctx, base, [&] { __imp__sub_826676A0(ctx, base); });
}
REX_HOOK_RAW(sub_82666DA0) {
  native60_sound_events::Request("82666DA0", ctx, base, [&] { __imp__sub_82666DA0(ctx, base); });
}
DOAX2_NATIVE60_POS_PROBE(sub_826A7F90)
DOAX2_NATIVE60_POS_PROBE(sub_826A8238)
DOAX2_NATIVE60_POS_PROBE(sub_826A8408)
DOAX2_NATIVE60_POS_PROBE(sub_826A8428)
DOAX2_NATIVE60_POS_PROBE(sub_826A8470)
DOAX2_NATIVE60_POS_PROBE(sub_826A8508)
DOAX2_NATIVE60_POS_PROBE(sub_826A8518)
DOAX2_NATIVE60_POS_PROBE(sub_826A8580)
DOAX2_NATIVE60_POS_PROBE(sub_826A8908)
DOAX2_NATIVE60_POS_PROBE(sub_826A89E8)
DOAX2_NATIVE60_POS_PROBE(sub_826A8DE0)
DOAX2_NATIVE60_POS_PROBE(sub_826A8EA8)
DOAX2_NATIVE60_POS_PROBE(sub_826A8F70)
DOAX2_NATIVE60_POS_PROBE(sub_826A8FF8)
DOAX2_NATIVE60_POS_PROBE(sub_826A90C0)
DOAX2_NATIVE60_POS_PROBE(sub_826A9338)
DOAX2_NATIVE60_POS_PROBE(sub_826A9508)
DOAX2_NATIVE60_POS_PROBE(sub_826A95D0)
DOAX2_NATIVE60_POS_PROBE(sub_826A9848)
DOAX2_NATIVE60_POS_PROBE(sub_826A99C8)
DOAX2_NATIVE60_POS_PROBE(sub_826A9A98)
DOAX2_NATIVE60_POS_PROBE(sub_826A9AF8)
DOAX2_NATIVE60_POS_PROBE(sub_826A9E28)
DOAX2_NATIVE60_POS_PROBE(sub_826A9F28)
DOAX2_NATIVE60_POS_PROBE(sub_826A9FE8)
DOAX2_NATIVE60_POS_PROBE(sub_826AA2C0)
DOAX2_NATIVE60_POS_PROBE(sub_826AA650)

namespace native60_flags {
static std::array<doax2::FlagsCpuTimerHold60, 2> cpu_timer_holds{};
static doax2::FlagsPayoutRollerCadence60 payout_roller{};
static doax2::FlagsStepHold60 payout_wait_hold{};
static thread_local bool banner_mid_valid = false;
static thread_local float banner_mid = 0.0f;
static thread_local uint32_t banner_game = 0u;
}

REX_EXTERN(__imp__sub_826AC790);
REX_HOOK_RAW(sub_826AC790) {
  Native60WriterProbeScope native60_probe_scope(base, "sub_826AC790");
  const uint32_t game = ctx.r3.u32;
  Native60NoteFiberContext(base, "826AC790 flags camera clock");
  Native60MarkBeachFlagsFrame();
  const bool scaled = Native60BeachFlagsScaled(base) && game >= 0x40000000u;
  const bool paused =
      doax2::FlagsIsPaused(REX_LOAD_U8(0x833B8515u), REX_LOAD_U8(0x833B4C68u));
  doax2::FlagsClockPreAdjust clock_pre{};
  if (scaled) {
    const uint32_t state = REX_LOAD_U32(game + 0u);
    const uint32_t next = REX_LOAD_U32(game + 4u);
    if (!paused) {
      if (state != 4u || next != 4u) {
        for (auto& h : native60_flags::cpu_timer_holds) {
          h.Reset();
        }
      }
      if (state != 6u || next != 6u) {
        native60_flags::payout_roller.Reset();
        native60_flags::payout_wait_hold.Reset();
      }
    }
    const float clock_a = Native60LoadFloat(base, game + 16u);
    const float clock_b = Native60LoadFloat(base, game + 20u);
    clock_pre = doax2::FlagsStateClockBegin(state, next, clock_a, clock_b, paused);
    if (clock_pre.clock_a) {
      REX_STORE_U32(game + 16u, std::bit_cast<uint32_t>(*clock_pre.clock_a));
    }
    if (clock_pre.clock_b) {
      REX_STORE_U32(game + 20u, std::bit_cast<uint32_t>(*clock_pre.clock_b));
    }
  } else {
    for (auto& h : native60_flags::cpu_timer_holds) {
      h.Reset();
    }
    native60_flags::payout_roller.Reset();
    native60_flags::payout_wait_hold.Reset();
  }
  native60_flags::banner_mid_valid = false;
  native60_flags::banner_mid = 0.0f;
  native60_flags::banner_game = game;
  Native60ObjectDeltaBegin(base, native60_flags_a, game);
  __imp__sub_826AC790(ctx, base);
  Native60ObjectDeltaEnd(base, native60_flags_a);
  if (scaled && !paused) {
    const float after_a = Native60LoadFloat(base, game + 16u);
    const float after_b = Native60LoadFloat(base, game + 20u);
    const auto clock_post = doax2::FlagsStateClockEnd(clock_pre, after_a, after_b);
    uint32_t corrected = 0u;
    if (clock_post.clock_a) {
      REX_STORE_U32(game + 16u, std::bit_cast<uint32_t>(*clock_post.clock_a));
      ++corrected;
    }
    if (clock_post.clock_b) {
      REX_STORE_U32(game + 20u, std::bit_cast<uint32_t>(*clock_post.clock_b));
      ++corrected;
    }
    if (native60_flags::banner_mid_valid) {
      const float banner_after = Native60LoadFloat(base, game + 164u);
      if (const auto paced =
              doax2::FlagsBannerTimerHalve60(native60_flags::banner_mid, banner_after)) {
        REX_STORE_U32(game + 164u, std::bit_cast<uint32_t>(*paced));
        ++corrected;
      }
    }
    static uint64_t calls = 0;
    if (corrected && (++calls <= 4 || calls % 600 == 0))
      REXLOG_INFO("DOAX2 native60 flags camera clock halved: calls={} "
                  "clock={} corrected={}", calls,
                  Native60LoadFloat(base, game + 16u), corrected);
  }
  native60_flags::banner_mid_valid = false;
  native60_flags::banner_game = 0u;
  Native60FlagsCameraDump(base);
}

float Native60FlagsGaugeDecay(uint8_t* base, float value) {
  constexpr uint32_t table = 0x821CB16C;
  if (value < Native60LoadFloat(base, 0x820BD90C))
    return Native60LoadFloat(base, table - 172);
  if (value < Native60LoadFloat(base, table + 13112))
    return Native60LoadFloat(base, 0x82064494);
  if (value < Native60LoadFloat(base, table + 0))
    return Native60LoadFloat(base, table + 13132);
  return Native60LoadFloat(base, table + 9604);
}

REX_EXTERN(__imp__sub_826AE108);
REX_HOOK_RAW(sub_826AE108) {
  const uint32_t game = ctx.r3.u32;
  Native60NoteFiberContext(base, "826AE108 flags race step");
  const bool scaled = Native60BeachFlagsScaled(base) && game >= 0x40000000u;
  const uint32_t runners = scaled ? REX_LOAD_U32(game + 32u) : 0u;
  std::array<bool, 2> tracked{};
  if (runners >= 0x40000000u) {
    for (uint32_t i = 0u; i < 2u; ++i) {
      const uint32_t runner = runners + i * 192u;
      if (REX_LOAD_U32(runner + 116u) != 0u) {
        tracked[i] = true;
        const uint32_t cur = REX_LOAD_U32(runner + 164u);
        if (const auto pre = native60_flags::cpu_timer_holds[i].Begin(cur)) {
          REX_STORE_U32(runner + 164u, *pre);
        }
      } else {
        native60_flags::cpu_timer_holds[i].Reset();
      }
    }
  }
  __imp__sub_826AE108(ctx, base);
  if (runners >= 0x40000000u) {
    for (uint32_t i = 0u; i < 2u; ++i) {
      if (!tracked[i]) {
        continue;
      }
      const uint32_t runner = runners + i * 192u;
      const uint32_t after = REX_LOAD_U32(runner + 164u);
      if (const auto post = native60_flags::cpu_timer_holds[i].End(after)) {
        REX_STORE_U32(runner + 164u, *post);
      }
    }
  }
}

REX_EXTERN(__imp__sub_826AFAE0);
REX_HOOK_RAW(sub_826AFAE0) {
  const uint32_t runner = ctx.r3.u32;
  Native60NoteFiberContext(base, "826AFAE0 flags gauge");
  if (!Native60BeachFlagsScaled(base) || runner < 0x40000000u) {
    __imp__sub_826AFAE0(ctx, base);
    return;
  }
  const bool cpu = REX_LOAD_U32(runner + 116u) != 0u;
  const float before = Native60LoadFloat(base, runner + 156u);
  const float decay = Native60FlagsGaugeDecay(base, before);
  __imp__sub_826AFAE0(ctx, base);
  const float after = Native60LoadFloat(base, runner + 156u);
  const float strength = float(REXCVAR_GET(doax2_native60_flags_cpu_strength));
  const float paced = doax2::PaceFlagsGauge60(before, after, decay, strength, cpu);
  if (std::isfinite(paced) && paced != after) {
    REX_STORE_U32(runner + 156u, std::bit_cast<uint32_t>(paced));
  }
  static uint64_t calls = 0;
  if (++calls <= 4 || calls % 1200 == 0)
    REXLOG_INFO("DOAX2 native60 flags gauge: calls={} cpu={} before={} "
                "after={}", calls, cpu, before,
                Native60LoadFloat(base, runner + 156u));
}

REX_EXTERN(__imp__sub_826AB1B8);
REX_HOOK_RAW(sub_826AB1B8) {
  Native60WriterProbeScope native60_probe_scope(base, "sub_826AB1B8");
  if (ctx.r3.u32 == doax2::kFlagsPayoutRollerAddr) {
    if (Native60BeachFlagsScaled(base)) {
      const uint32_t row_count = REX_LOAD_U32(doax2::kFlagsPayoutRollerAddr + 4u);
      const uint32_t row_idx = REX_LOAD_U32(doax2::kFlagsPayoutRollerAddr + 16u);
      if (native60_flags::payout_roller.ShouldSkipTick(row_idx, row_count, ctx.r4.u32)) {
        return;
      }
    } else {
      native60_flags::payout_roller.Reset();
    }
  }
  __imp__sub_826AB1B8(ctx, base);
}

REX_EXTERN(__imp__sub_826AB488);
REX_HOOK_RAW(sub_826AB488) {
  Native60WriterProbeScope native60_probe_scope(base, "sub_826AB488");
  const uint32_t game = ctx.r3.u32;
  if (game != doax2::kFlagsGameAddr || !Native60BeachFlagsScaled(base)) {
    native60_flags::payout_wait_hold.Reset();
    __imp__sub_826AB488(ctx, base);
    return;
  }
  const uint32_t sub = REX_LOAD_U32(doax2::kFlagsPayoutSubStateAddr);
  const bool track = (REX_LOAD_U32(game + 148u) == 0u) && (sub == 0u || sub == 2u);
  if (track) {
    const uint32_t cur = REX_LOAD_U32(doax2::kFlagsPayoutWaitTimerAddr);
    if (const auto pre = native60_flags::payout_wait_hold.Begin(cur)) {
      REX_STORE_U32(doax2::kFlagsPayoutWaitTimerAddr, *pre);
    }
  } else {
    native60_flags::payout_wait_hold.Reset();
  }
  __imp__sub_826AB488(ctx, base);
  if (track) {
    const uint32_t after = REX_LOAD_U32(doax2::kFlagsPayoutWaitTimerAddr);
    if (const auto post = native60_flags::payout_wait_hold.End(after)) {
      REX_STORE_U32(doax2::kFlagsPayoutWaitTimerAddr, *post);
    }
  }
}

// Region statistics: per-word change count and mean float delta per call,
// reported every 300 calls. Compared between 30 Hz and scaled 60 Hz runs,
// a field whose per-call delta is unchanged advances twice as fast.
struct Native60RegionStats {
  std::string name;
  uint32_t address = 0, words = 0;
  uint64_t calls = 0;
  std::vector<uint32_t> before;
  std::vector<uint32_t> changes;
  std::vector<double> delta_sum;
  void Begin(uint8_t* base, uint32_t addr, uint32_t size_words) {
    if (addr != address || size_words != words) {
      address = addr; words = size_words; calls = 0;
      changes.assign(words, 0); delta_sum.assign(words, 0.0);
    }
    before.resize(words);
    for (uint32_t i = 0; i < words; ++i) before[i] = REX_LOAD_U32(address + i * 4);
  }
  void End(uint8_t* base) {
    ++calls;
    for (uint32_t i = 0; i < words; ++i) {
      const uint32_t now = REX_LOAD_U32(address + i * 4);
      if (now == before[i]) continue;
      ++changes[i];
      const float d = std::bit_cast<float>(now) - std::bit_cast<float>(before[i]);
      if (std::isfinite(d) && std::fabs(d) < 1e4f) delta_sum[i] += d;
    }
    if (calls % 300 != 0) return;
    static uint32_t reports = 0;
    if (++reports <= 3000)
      for (uint32_t i = 0; i < words; ++i) {
        if (changes[i] < calls / 3) continue;
        const uint32_t value = REX_LOAD_U32(address + i * 4);
        REXLOG_INFO("DOAX2 native60 region: name={} addr={:08X} offset={} "
                    "calls={} changes={} mean_delta={:.6f} float={} int={} "
                    "step={}", name, address, i * 4, calls, changes[i],
                    delta_sum[i] / double(calls), std::bit_cast<float>(value),
                    int32_t(value), Native60LoadFloat(base, kNative60GameStep));
      }
    changes.assign(words, 0);
    delta_sum.assign(words, 0.0);
    calls = 0;
  }
};

// Beach Flags keyframed transforms. 826ACB20 indexes a 32-byte keyframe
// table with int(game clock +16) - 1 (clock <= 120) and 826ABE00/826AB800
// build a 4x4 matrix from that keyframe. With the clock advancing 0.5 per
// 60 Hz update the index changed every other update, so the result held
// for two frames and then jumped (runner hitch/double image). Evaluate the
// authored table at the fractional clock: build keyframes n and n+1 and
// blend the matrices by the fraction.
struct Native60FlagsKeyframe {
  bool active = false;
  float fraction = 0;
};
static thread_local Native60FlagsKeyframe native60_flags_keyframe;
void Native60BlendFlagsKeyframe(PPCContext& ctx, uint8_t* base,
                                void (*original)(PPCContext&, uint8_t*)) {
  const auto sample = native60_flags_keyframe;
  if (!sample.active || sample.fraction <= 0.0f) {
    original(ctx, base);
    return;
  }
  const uint32_t output = ctx.r3.u32;
  PPCContext next = ctx;
  next.r4.u64 = ctx.r4.u32 + 32;
  original(next, base);
  std::array<float, 16> upper{};
  for (uint32_t i = 0; i < 16; ++i)
    upper[i] = Native60LoadFloat(base, output + i * 4);
  // Authoritative invocation last so its register/stack effects remain.
  original(ctx, base);
  for (uint32_t i = 0; i < 16; ++i) {
    const float lower = Native60LoadFloat(base, output + i * 4);
    const float blended = lower + sample.fraction * (upper[i] - lower);
    if (std::isfinite(blended))
      REX_STORE_U32(output + i * 4, std::bit_cast<uint32_t>(blended));
  }
  static uint64_t calls = 0;
  if (++calls <= 4 || calls % 600 == 0)
    REXLOG_INFO("DOAX2 native60 flags keyframe blended: calls={} "
                "fraction={}", calls, sample.fraction);
}
REX_EXTERN(__imp__sub_826AB800);
REX_HOOK_RAW(sub_826AB800) {
  Native60BlendFlagsKeyframe(ctx, base, __imp__sub_826AB800);
}
REX_EXTERN(__imp__sub_826ABE00);
REX_HOOK_RAW(sub_826ABE00) {
  Native60BlendFlagsKeyframe(ctx, base, __imp__sub_826ABE00);
}

REX_EXTERN(__imp__sub_826ACB20);
REX_HOOK_RAW(sub_826ACB20) {
  const uint32_t game = ctx.r3.u32;
  const auto prior_keyframe = native60_flags_keyframe;
  native60_flags_keyframe = {};
  bool clamped_clock = false;
  float saved_clock = 0.0f;
  if (Native60BeachFlagsScaled(base) && game >= 0x40000000u) {
    const uint32_t state = REX_LOAD_U32(game + 0u);
    const float clock = Native60LoadFloat(base, game + 16u);
    const auto plan = doax2::FlagsKeyframeEvalPlan(state, clock);
    if (plan.clamp_clock_to_one) {
      saved_clock = clock;
      clamped_clock = true;
      REX_STORE_U32(game + 16u, std::bit_cast<uint32_t>(1.0f));
    } else if (plan.blend_active) {
      native60_flags_keyframe = {true, plan.fraction};
    }
  }
  static std::array<Native60RegionStats, 5> regions = {{
      {"flags_game"}, {"runner0"}, {"runner1"}, {"runner2"}, {"runner3"}}};
  const bool probe = REXCVAR_GET(doax2_native60_counter_scan) &&
                     game >= 0x40000000u;
  const uint32_t runners = probe ? REX_LOAD_U32(game + 32) : 0;
  // Measure update-to-update (previous call to this call) so changes made
  // anywhere in the frame are included.
  static bool begun = false;
  if (probe && begun) {
    regions[0].End(base);
    if (runners >= 0x40000000)
      for (uint32_t i = 0; i < 4; ++i) regions[1 + i].End(base);
  }
  begun = probe;
  // Pointer-follow probe: the runners' world transforms live behind
  // pointers in the runner records. For each runner, follow up to six
  // pointer-looking fields and track the first 512 bytes they point to.
  {
    static std::array<Native60RegionStats, 12> pointees;
    static std::array<uint32_t, 12> targets{};
    static bool pointees_begun = false;
    if (probe && runners >= 0x40000000) {
      if (pointees_begun)
        for (auto& stats : pointees) if (stats.words) stats.End(base);
      uint32_t slot = 0;
      for (uint32_t r = 0; r < 2 && slot < pointees.size(); ++r) {
        uint32_t found = 0;
        for (uint32_t off = 0; off < 192 && found < 6 && slot < pointees.size(); off += 4) {
          const uint32_t value = REX_LOAD_U32(runners + r * 192 + off);
          if (value < 0x40000000 || value >= 0xA0000000 || (value & 3)) continue;
          auto* memory = REX_KERNEL_MEMORY();
          auto* heap = memory ? memory->LookupHeap(value) : nullptr;
          rex::memory::HeapAllocationInfo info{};
          if (!heap || !heap->QueryRegionInfo(value, &info)) continue;
          const bool committed = (info.state & rex::memory::kMemoryAllocationCommit) != 0;
          const bool readable = (info.protect & rex::memory::kMemoryProtectRead) != 0;
          const uint32_t page_offset = value & (heap->page_size() - 1);
          if (!committed || !readable || info.region_size < page_offset + 512) continue;
          if (targets[slot] != value)
            pointees[slot].name = fmt::format("runner{}_ptr{}", r, off);
          targets[slot] = value;
          pointees[slot].Begin(base, value, 128);
          ++slot;
          ++found;
        }
      }
      pointees_begun = true;
    }
  }
  if (probe) {
    regions[0].Begin(base, game, 128);
    if (runners >= 0x40000000)
      for (uint32_t i = 0; i < 4; ++i)
        regions[1 + i].Begin(base, runners + i * 192, 48);
  }
  Native60ObjectDeltaBegin(base, native60_flags_b, game);
  __imp__sub_826ACB20(ctx, base);
  native60_flags_keyframe = prior_keyframe;
  if (clamped_clock) {
    REX_STORE_U32(game + 16u, std::bit_cast<uint32_t>(saved_clock));
  }
  if (game >= 0x40000000u && game == native60_flags::banner_game) {
    native60_flags::banner_mid = Native60LoadFloat(base, game + 164u);
    native60_flags::banner_mid_valid = true;
  }
  Native60ObjectDeltaEnd(base, native60_flags_b);
  // Stutter trace: per-update runner displacement (+32) while it changes,
  // 30 samples per line, first 240 moving updates of each session.
  if (probe && runners >= 0x40000000) {
    static std::string line0, line1, line2, line3, line4, line5, line6, line7;
    static uint32_t samples = 0, last_bits = 0;
    const uint32_t bits = REX_LOAD_U32(runners + 32);
    if (samples < 600 && (bits != last_bits || samples > 0) && bits != 0) {
      line0 += fmt::format(" {:.4f}", Native60LoadFloat(base, runners + 32));
      line1 += fmt::format(" {:.4f}", Native60LoadFloat(base, runners + 192 + 32));
      line2 += fmt::format(" {:.4f}", Native60LoadFloat(base, 0x839BC1D0 + 48));
      // Motion records (834271A0 + k*144): root position +0/+8, frame +52.
      line3 += fmt::format(" {:.4f}", Native60LoadFloat(base, 0x834271A0 + 0));
      line4 += fmt::format(" {:.4f}", Native60LoadFloat(base, 0x834271A0 + 2 * 144 + 0));
      line5 += fmt::format(" {:.2f}", Native60LoadFloat(base, 0x834271A0 + 52));
      line6 += fmt::format(" {:.4f}", Native60LoadFloat(base, 0x833B8520 + 12));
      line7 += fmt::format(" {:.4f}", Native60LoadFloat(base, 0x833B8520 + 20));
      if (++samples % 30 == 0) {
        REXLOG_INFO("DOAX2 native60 runner trace: runner0{}", line0);
        REXLOG_INFO("DOAX2 native60 runner trace: runner1{}", line1);
        REXLOG_INFO("DOAX2 native60 runner trace: camera_x{}", line2);
        REXLOG_INFO("DOAX2 native60 runner trace: record0_x{}", line3);
        REXLOG_INFO("DOAX2 native60 runner trace: record2_x{}", line4);
        REXLOG_INFO("DOAX2 native60 runner trace: record0_frame{}", line5);
        REXLOG_INFO("DOAX2 native60 runner trace: player0_x{}", line6);
        REXLOG_INFO("DOAX2 native60 runner trace: player0_z{}", line7);
        line6.clear();
        line7.clear();
        line0.clear();
        line1.clear();
        line2.clear();
        line3.clear();
        line4.clear();
        line5.clear();
      }
    }
    last_bits = bits;
  }
}

// Pose-camera sequencer 82430628 (camera mode 8: volleyball after-point
// poses, Beach Flags win/loss pose) drives the camera from a pose record
// (834271A0 + k*288): elapsed whole frames (+80) of total (+112). It blends
// integer camera keys and truncates the result (fctiwz) to integer units of
// ~0.01 before scaling, so at 30 Hz the camera moved one unit per frame. At
// 60 Hz the record's elapsed count only advances on the half-frame updates
// (frame n.5 -> elapsed n; frame n+1.0 -> still n, log 239), and a half
// unit is always truncated, so the camera stepped at 30 Hz behind a smooth
// 60 Hz pose (logs 233-241). On the in-between updates, evaluate the game's
// camera at elapsed+1 as well and set the camera outputs to the mean of
// the two neighbouring frames (the camera's own path at elapsed + 0.5).
// The real call (elapsed unchanged) runs last; counters are restored.
REX_EXTERN(__imp__sub_82430628);
REX_HOOK_RAW(sub_82430628) {
  Native60WriterProbeScope native60_probe_scope(base, "sub_82430628");
  const uint32_t object = ctx.r3.u32;
  std::array<uint32_t, 16> lagging{};
  uint32_t lagging_count = 0;
  if (float(REXCVAR_GET(doax2_native60_tick_scale)) == 0.5f && object >= 0x40000000) {
    for (uint32_t k = 0; k < 16; ++k) {
      const uint32_t record = 0x834271A0 + k * 288;
      const uint32_t total = REX_LOAD_U16(record + 112);
      if (total == 0 || total > 5000) continue;
      const int32_t elapsed = int32_t(REX_LOAD_U32(record + 80));
      const float frame = Native60LoadFloat(base, record + 76);
      if (!std::isfinite(frame) || elapsed < 0 || elapsed + 1 >= int32_t(total)) continue;
      const float nearest = std::round(frame);
      if (std::fabs(frame - nearest) > 0.25f || int32_t(nearest) - 1 != elapsed) continue;
      lagging[lagging_count++] = record;
    }
  }
  // Camera outputs written by 82430628 on the camera object.
  constexpr std::array<std::pair<uint32_t, uint32_t>, 2> kOutputs = {{{32, 128}, {256, 304}}};
  std::array<float, 36> next{};
  bool averaged = false;
  if (lagging_count) {
    for (uint32_t i = 0; i < lagging_count; ++i)
      REX_STORE_U32(lagging[i] + 80, REX_LOAD_U32(lagging[i] + 80) + 1);
    PPCContext probe = ctx;
    __imp__sub_82430628(probe, base);
    for (uint32_t i = 0; i < lagging_count; ++i)
      REX_STORE_U32(lagging[i] + 80, REX_LOAD_U32(lagging[i] + 80) - 1);
    uint32_t n = 0;
    for (auto [from, to] : kOutputs)
      for (uint32_t off = from; off < to; off += 4) next[n++] = Native60LoadFloat(base, object + off);
    averaged = true;
  }
  __imp__sub_82430628(ctx, base);
  uint32_t blended = 0;
  if (averaged) {
    uint32_t n = 0;
    for (auto [from, to] : kOutputs)
      for (uint32_t off = from; off < to; off += 4) {
        const float now = Native60LoadFloat(base, object + off);
        const float later = next[n++];
        if (!std::isfinite(now) || !std::isfinite(later) || now == later ||
            std::fabs(later - now) > 1.0f)
          continue;
        REX_STORE_U32(object + off, std::bit_cast<uint32_t>(0.5f * (now + later)));
        ++blended;
      }
    static uint64_t calls = 0;
    if (++calls <= 4 || calls % 600 == 0)
      REXLOG_INFO("DOAX2 native60 pose camera half frame: calls={} records={} blended_fields={}",
                  calls, lagging_count, blended);
  }
  if (REXCVAR_GET(doax2_native60_counter_scan)) {
    // Trace (diagnostics): 80 consecutive calls at the start of each pose.
    static uint64_t last_frame = 0, traced = 0;
    const uint64_t frame = Doax2EngineFrameCount();
    if (frame > last_frame + 30) traced = 0;
    last_frame = frame;
    if (traced++ < 80 && object >= 0x40000000)
      REXLOG_INFO("DOAX2 native60 pose camera trace: n={} engine_frame={} lagging={} "
                  "blended={} c32=({:.4f},{:.4f}) c96=({:.4f},{:.4f})",
                  traced, frame, lagging_count, blended,
                  Native60LoadFloat(base, object + 32), Native60LoadFloat(base, object + 36),
                  Native60LoadFloat(base, object + 96), Native60LoadFloat(base, object + 100));
  }
}

// Attack diagnosis: 8268DF20 attacks only while player +69 (hit window) is
// set and 8268DCF8 finds the hand sphere on the ball. Log window edges per
// player and every hand/ball test with its inputs and result.
void ReportNative60HitWindows(uint8_t* base) {
  static std::array<uint8_t, 4> last{};
  static std::array<uint64_t, 4> opened_at{};
  static uint64_t updates = 0, lines = 0;
  ++updates;
  for (uint32_t p = 0; p < 4; ++p) {
    const uint32_t state = 0x833B8520 + p * 152;
    const uint8_t window = REX_LOAD_U8(state + 69);
    if (window == last[p]) continue;
    if (window) opened_at[p] = updates;
    if (++lines <= 3000)
      REXLOG_INFO("DOAX2 native60 hit window: player={} {} after={} motion={} "
                  "f44={} f48={} f96={} ball_t={} ball=({:.3f},{:.3f},{:.3f}) "
                  "step={} update={}",
                  p, window ? "open" : "close",
                  window ? 0 : updates - opened_at[p],
                  REX_LOAD_U16(state + 64), Native60LoadFloat(base, state + 44),
                  Native60LoadFloat(base, state + 48),
                  Native60LoadFloat(base, state + 96),
                  Native60LoadFloat(base, kNative60Ball + 7364),
                  Native60LoadFloat(base, kNative60Ball + 0),
                  Native60LoadFloat(base, kNative60Ball + 4),
                  Native60LoadFloat(base, kNative60Ball + 8),
                  Native60LoadFloat(base, kNative60GameStep), updates);
    last[p] = window;
  }
}

REX_EXTERN(__imp__sub_8268DCF8);
REX_HOOK_RAW(sub_8268DCF8) {
  const uint32_t hand = ctx.r3.u32, ball = ctx.r4.u32, predicted = ctx.r5.u32;
  const double radius = ctx.f1.f64;
  std::array<float, 3> h{}, b{}, q{};
  for (uint32_t i = 0; i < 3; ++i) {
    h[i] = Native60LoadFloat(base, hand + i * 4);
    b[i] = Native60LoadFloat(base, ball + i * 4);
    q[i] = Native60LoadFloat(base, predicted + i * 4);
  }
  __imp__sub_8268DCF8(ctx, base);
  static uint64_t lines = 0;
  if (++lines <= 4000)
    REXLOG_INFO("DOAX2 native60 hand test: result={} radius={} "
                "hand=({:.3f},{:.3f},{:.3f}) ball=({:.3f},{:.3f},{:.3f}) "
                "aux=({:.3f},{:.3f},{:.3f}) ball_t={} step={}",
                ctx.r3.u32, radius, h[0], h[1], h[2], b[0], b[1], b[2],
                q[0], q[1], q[2], Native60LoadFloat(base, kNative60Ball + 7364),
                Native60LoadFloat(base, kNative60GameStep));
}

// Fixed per-update duration counters. With the base speed at 0.5, undo an
// exact +-1 change on alternate calls so the counter counts original 30 Hz
// frames. Each site keeps its own cadence; resets and jumps are untouched.
template <size_t N>
struct Native60HeldCounters {
  const char* name;
  std::array<uint32_t, N> addresses;
  std::array<bool, N> countdowns{};
  std::array<doax2::Native60HeldCounterSlot, N> slots{};
  bool slots_configured = false;
  uint64_t calls = 0, held = 0;
  bool Begin(uint8_t* base) {
    if (float(REXCVAR_GET(doax2_native60_tick_scale)) != 0.5f) return false;
    Native60NoteFiberContext(base, name);
    if (Native60InScriptFiber(base)) return false;
    if (!slots_configured) {
      for (size_t i = 0; i < N; ++i) slots[i].is_countdown = countdowns[i];
      slots_configured = true;
    }
    for (size_t i = 0; i < N; ++i) {
      if (const auto pre = slots[i].Begin(REX_LOAD_U32(addresses[i]))) {
        REX_STORE_U32(addresses[i], *pre);
      }
    }
    return true;
  }
  void End(uint8_t* base) {
    ++calls;
    for (size_t i = 0; i < N; ++i) {
      const auto res = slots[i].End(REX_LOAD_U32(addresses[i]));
      if (res.store) REX_STORE_U32(addresses[i], *res.store);
      if (res.held) ++held;
    }
    if (calls <= 4 || calls % 1800 == 0)
      REXLOG_INFO("DOAX2 native60 held counter: site={} calls={} held={} "
                  "value={}", name, calls, held,
                  int32_t(REX_LOAD_U32(addresses[0])));
  }
};

namespace native60_tug {
constexpr uint32_t kRopeObjAddr = 0x82E3AA70u;
constexpr uint32_t kRopePauseFlagAddr = 0x82E2DD3Cu;

enum class RopeCallMode : uint8_t {
  kNone = 0,
  kSim = 1,
  kHold = 2,
  kSettle = 3,
};

inline std::mutex rope_mutex;
inline doax2::TugRopeMidpointState60 rope_state;
inline thread_local RopeCallMode rope_mode = RopeCallMode::kNone;

struct RopeModeGuard {
  RopeCallMode prev;
  explicit RopeModeGuard(RopeCallMode next) : prev(rope_mode) { rope_mode = next; }
  ~RopeModeGuard() { rope_mode = prev; }
};

inline bool ValidGuestPtr(uint32_t ptr) {
  return ptr >= 0x40000000u && ptr < 0xA0000000u;
}

inline std::array<doax2::TugRopeNodeState, doax2::kTugRopeNodeCount> ReadRopeNodes(
    uint8_t* base, uint32_t nodes_addr) {
  std::array<doax2::TugRopeNodeState, doax2::kTugRopeNodeCount> out{};
  for (size_t i = 0; i < doax2::kTugRopeNodeCount; ++i) {
    const uint32_t node = nodes_addr + uint32_t(i) * 112u;
    for (uint32_t c = 0; c < 4u; ++c) {
      out[i].pos[c] = Native60LoadFloat(base, node + c * 4u);
      out[i].prev_pos[c] = Native60LoadFloat(base, node + 16u + c * 4u);
      out[i].vel[c] = Native60LoadFloat(base, node + 32u + c * 4u);
      out[i].prev_vel[c] = Native60LoadFloat(base, node + 48u + c * 4u);
    }
  }
  return out;
}

inline void WriteRopeNodes(
    uint8_t* base,
    uint32_t nodes_addr,
    const std::array<doax2::TugRopeNodeState, doax2::kTugRopeNodeCount>& nodes) {
  for (size_t i = 0; i < doax2::kTugRopeNodeCount; ++i) {
    const uint32_t node = nodes_addr + uint32_t(i) * 112u;
    for (uint32_t c = 0; c < 4u; ++c) {
      REX_STORE_U32(node + c * 4u, std::bit_cast<uint32_t>(nodes[i].pos[c]));
      REX_STORE_U32(node + 16u + c * 4u, std::bit_cast<uint32_t>(nodes[i].prev_pos[c]));
      REX_STORE_U32(node + 32u + c * 4u, std::bit_cast<uint32_t>(nodes[i].vel[c]));
      REX_STORE_U32(node + 48u + c * 4u, std::bit_cast<uint32_t>(nodes[i].prev_vel[c]));
    }
  }
}

inline void ReadRopePins(
    uint8_t* base,
    uint32_t nodes_addr,
    std::array<uint32_t, doax2::kTugRopeNodeCount>& pinned,
    std::array<std::array<float, 4>, doax2::kTugRopeNodeCount>& pin_pos) {
  for (size_t i = 0; i < doax2::kTugRopeNodeCount; ++i) {
    const uint32_t node = nodes_addr + uint32_t(i) * 112u;
    pinned[i] = REX_LOAD_U32(node + 96u);
    for (uint32_t c = 0; c < 4u; ++c) {
      pin_pos[i][c] = Native60LoadFloat(base, node + 80u + c * 4u);
    }
  }
}

inline void PaceFramesInState(uint8_t* base) {
  static doax2::TugStepHold60 frames_hold{false};
  if (!Native60TugScaled(base)) {
    frames_hold.Reset();
    return;
  }
  const uint32_t cur = REX_LOAD_U32(0x83957914u);
  if (const auto fix = frames_hold.ObserveIncrement(cur)) {
    REX_STORE_U32(0x83957914u, *fix);
  }
}
}

REX_EXTERN(__imp__sub_826A0F80);
REX_HOOK_RAW(sub_826A0F80) {
  Native60WriterProbeScope native60_probe_scope(base, "sub_826A0F80");
  Native60MarkTugOfWarFrame();
  __imp__sub_826A0F80(ctx, base);
}

REX_EXTERN(__imp__sub_8269FCE0);
REX_HOOK_RAW(sub_8269FCE0) {
  Native60WriterProbeScope native60_probe_scope(base, "sub_8269FCE0");
  Native60MarkTugOfWarFrame();
  native60_tug::PaceFramesInState(base);
  __imp__sub_8269FCE0(ctx, base);
  if (Native60TugScaled(base) && int32_t(REX_LOAD_U32(0x83952DD0u)) == 20) {
    REX_STORE_U32(0x83952DD0u, 40u);
  }
}

REX_EXTERN(__imp__sub_8269FF40);
REX_HOOK_RAW(sub_8269FF40) {
  Native60WriterProbeScope native60_probe_scope(base, "sub_8269FF40");
  Native60MarkTugOfWarFrame();
  native60_tug::PaceFramesInState(base);
  static doax2::TugStepHold60 ready_hold{true};
  if (!Native60TugScaled(base)) {
    ready_hold.Reset();
    __imp__sub_8269FF40(ctx, base);
    return;
  }
  const uint8_t sub_before = REX_LOAD_U8(0x83957912u);
  const uint32_t timer_before = REX_LOAD_U32(0x83957918u);
  if (sub_before == 2u) {
    if (const auto pre = ready_hold.Begin(timer_before)) {
      REX_STORE_U32(0x83957918u, *pre);
    }
  }
  __imp__sub_8269FF40(ctx, base);
  const uint8_t sub_after = REX_LOAD_U8(0x83957912u);
  const uint32_t timer_after = REX_LOAD_U32(0x83957918u);
  if (sub_before == 1u && sub_after == 2u && int32_t(timer_after) > 0) {
    REX_STORE_U32(0x83957918u, ready_hold.OnInitFallthroughDecrement(timer_after));
  } else if (sub_before == 2u) {
    if (const auto post = ready_hold.End(timer_after)) {
      REX_STORE_U32(0x83957918u, *post);
    }
  } else {
    ready_hold.Reset();
  }
}

REX_EXTERN(__imp__sub_826A02B0);
REX_HOOK_RAW(sub_826A02B0) {
  Native60WriterProbeScope native60_probe_scope(base, "sub_826A02B0");
  Native60MarkTugOfWarFrame();
  native60_tug::PaceFramesInState(base);
  static doax2::TugStepHold60 hud_delay_hold{true};
  if (!Native60TugScaled(base)) {
    hud_delay_hold.Reset();
    __imp__sub_826A02B0(ctx, base);
    return;
  }
  const int32_t delay_before = int32_t(REX_LOAD_U32(0x83952DD4u));
  const bool track = delay_before > 0;
  if (track) {
    if (const auto pre = hud_delay_hold.Begin(uint32_t(delay_before))) {
      REX_STORE_U32(0x83952DD4u, *pre);
    }
  } else {
    hud_delay_hold.Reset();
  }
  __imp__sub_826A02B0(ctx, base);
  if (track) {
    const int32_t delay_after = int32_t(REX_LOAD_U32(0x83952DD4u));
    if (delay_after >= 0) {
      if (const auto post = hud_delay_hold.End(uint32_t(delay_after))) {
        REX_STORE_U32(0x83952DD4u, *post);
      }
    } else {
      hud_delay_hold.Reset();
    }
  }
}

REX_EXTERN(__imp__sub_826A0450);
REX_HOOK_RAW(sub_826A0450) {
  Native60WriterProbeScope native60_probe_scope(base, "sub_826A0450");
  Native60MarkTugOfWarFrame();
  native60_tug::PaceFramesInState(base);
  __imp__sub_826A0450(ctx, base);
}

REX_EXTERN(__imp__sub_826A0608);
REX_HOOK_RAW(sub_826A0608) {
  Native60WriterProbeScope native60_probe_scope(base, "sub_826A0608");
  Native60MarkTugOfWarFrame();
  native60_tug::PaceFramesInState(base);
  static doax2::TugStepHold60 payout_hold{true};
  if (!Native60TugScaled(base)) {
    payout_hold.Reset();
    __imp__sub_826A0608(ctx, base);
    return;
  }
  const uint8_t sub_before = REX_LOAD_U8(0x83957912u);
  const uint8_t winner = REX_LOAD_U8(0x83957913u);
  const bool track = (sub_before == 1u && winner == 0u);
  if (track) {
    const uint32_t cur = REX_LOAD_U32(0x8341F984u);
    if (const auto pre = payout_hold.Begin(cur)) {
      REX_STORE_U32(0x8341F984u, *pre);
    }
  } else {
    payout_hold.Reset();
  }
  __imp__sub_826A0608(ctx, base);
  if (track) {
    const uint32_t after = REX_LOAD_U32(0x8341F984u);
    if (const auto post = payout_hold.End(after)) {
      REX_STORE_U32(0x8341F984u, *post);
    }
  }
}

REX_EXTERN(__imp__sub_826A0C48);
REX_HOOK_RAW(sub_826A0C48) {
  Native60WriterProbeScope native60_probe_scope(base, "sub_826A0C48");
  static doax2::TugStepHold60 splash_cd_hold{true};
  if (!Native60TugScaled(base)) {
    splash_cd_hold.Reset();
    __imp__sub_826A0C48(ctx, base);
    return;
  }
  const float vx_before = Native60LoadFloat(base, 0x839578D0u + 32u);
  const float vz_before = Native60LoadFloat(base, 0x839578D0u + 36u);
  const int32_t cd_before = int32_t(REX_LOAD_U32(0x839578D0u + 48u));
  const bool track_cd = cd_before > 0;
  if (track_cd) {
    if (const auto pre = splash_cd_hold.Begin(uint32_t(cd_before))) {
      REX_STORE_U32(0x839578D0u + 48u, *pre);
    }
  } else {
    splash_cd_hold.Reset();
  }
  __imp__sub_826A0C48(ctx, base);
  const float damp_30 = Native60LoadFloat(base, 0x82064468u);
  const float vx_after = Native60LoadFloat(base, 0x839578D0u + 32u);
  const float vz_after = Native60LoadFloat(base, 0x839578D0u + 36u);
  if (const auto pv = doax2::PaceTugFloatVelocityDamp(vx_before, vx_after, damp_30)) {
    REX_STORE_U32(0x839578D0u + 32u, std::bit_cast<uint32_t>(*pv));
  }
  if (const auto pv = doax2::PaceTugFloatVelocityDamp(vz_before, vz_after, damp_30)) {
    REX_STORE_U32(0x839578D0u + 36u, std::bit_cast<uint32_t>(*pv));
  }
  if (track_cd) {
    const int32_t cd_after = int32_t(REX_LOAD_U32(0x839578D0u + 48u));
    if (cd_after >= 0) {
      if (const auto post = splash_cd_hold.End(uint32_t(cd_after))) {
        REX_STORE_U32(0x839578D0u + 48u, *post);
      }
    } else {
      splash_cd_hold.Reset();
    }
  }
}

REX_EXTERN(__imp__sub_826A2580);
REX_HOOK_RAW(sub_826A2580) {
  Native60WriterProbeScope native60_probe_scope(base, "sub_826A2580");
  static std::array<doax2::TugMashBoostHold60, 4> mash_holds{};
  const uint32_t player = ctx.r3.u32 & 0xFFu;
  if (!Native60TugScaled(base) || player >= 4u) {
    if (player < 4u) mash_holds[player].Reset();
    __imp__sub_826A2580(ctx, base);
    return;
  }
  const uint32_t wrapper = 0x83957C80u + player * 64u;
  const uint32_t count_before = REX_LOAD_U32(wrapper + 36u);
  __imp__sub_826A2580(ctx, base);
  const uint32_t player_obj = REX_LOAD_U32(wrapper + 0u);
  if (!native60_tug::ValidGuestPtr(player_obj)) {
    mash_holds[player].Reset();
    return;
  }
  const uint8_t phase = REX_LOAD_U8(player_obj + 62u);
  const uint32_t count_after = REX_LOAD_U32(wrapper + 36u);
  const float speed_after = Native60LoadFloat(base, player_obj + 48u);
  if (const auto fix = mash_holds[player].Step(phase, count_before, count_after, speed_after)) {
    REX_STORE_U32(player_obj + 48u, std::bit_cast<uint32_t>(*fix));
  }
}

REX_EXTERN(__imp__sub_826A2818);
REX_HOOK_RAW(sub_826A2818) {
  Native60WriterProbeScope native60_probe_scope(base, "sub_826A2818");
  static std::array<doax2::TugAiCooldownHold60, 4> ai_holds{};
  const uint32_t player = ctx.r3.u32 & 0xFFu;
  if (!Native60TugScaled(base) || player >= 2u || REX_LOAD_U8(0x833B745Du) != 3u) {
    if (player < 4u) ai_holds[player].Reset();
    __imp__sub_826A2818(ctx, base);
    return;
  }
  const uint32_t ai_cd_addr = 0x8395792Cu + player * 16u;
  const uint32_t opp_wrapper = 0x83957C80u + (player == 0u ? 64u : 0u);
  const uint32_t opp_obj = REX_LOAD_U32(opp_wrapper + 0u);
  bool edge_active = false;
  if (native60_tug::ValidGuestPtr(opp_obj)) {
    const uint8_t opp_phase = REX_LOAD_U8(opp_obj + 62u);
    const uint8_t opp_prev_phase = REX_LOAD_U8(opp_wrapper + 42u);
    const uint8_t opp_sub69 = REX_LOAD_U8(opp_obj + 69u);
    const uint8_t opp_prev_sub69 = REX_LOAD_U8(opp_wrapper + 45u);
    edge_active = (opp_phase == 1u && opp_prev_phase != 1u) ||
                  (opp_phase == 2u && opp_sub69 == 2u && opp_prev_sub69 != 2u);
  }
  const int32_t cd_before = int32_t(REX_LOAD_U32(ai_cd_addr));
  if (const auto pre = ai_holds[player].Begin(cd_before, edge_active, true)) {
    REX_STORE_U32(ai_cd_addr, uint32_t(*pre));
  }
  __imp__sub_826A2818(ctx, base);
  const int32_t cd_after = int32_t(REX_LOAD_U32(ai_cd_addr));
  if (const auto post = ai_holds[player].End(cd_after)) {
    REX_STORE_U32(ai_cd_addr, uint32_t(*post));
  }
}

REX_EXTERN(__imp__sub_826A2B68);
REX_HOOK_RAW(sub_826A2B68) {
  Native60WriterProbeScope native60_probe_scope(base, "sub_826A2B68");
  static std::array<doax2::TugAiCooldownHold60, 4> clinch_holds{};
  const uint32_t player = ctx.r3.u32 & 0xFFu;
  if (!Native60TugScaled(base) || player >= 2u || REX_LOAD_U8(0x833B745Du) != 3u) {
    if (player < 4u) clinch_holds[player].Reset();
    __imp__sub_826A2B68(ctx, base);
    return;
  }
  const uint32_t ai_base = 0x8395792Cu + player * 16u;
  const int32_t anim_frame = int32_t(REX_LOAD_U32(0x834271A0u + player * 288u + 80u));
  const int32_t clinch_sub = int32_t(REX_LOAD_U32(ai_base + 8u));
  const int32_t cd_before = int32_t(REX_LOAD_U32(ai_base + 0u));
  const bool track = (anim_frame >= 50 && clinch_sub == 2 && cd_before > 0);
  if (track) {
    clinch_holds[player].Begin(cd_before, false, false);
  } else {
    clinch_holds[player].Reset();
  }
  __imp__sub_826A2B68(ctx, base);
  if (track) {
    const int32_t cd_after = int32_t(REX_LOAD_U32(ai_base + 0u));
    if (const auto post = clinch_holds[player].End(cd_after)) {
      REX_STORE_U32(ai_base + 0u, uint32_t(*post));
    }
  }
}

REX_EXTERN(__imp__sub_826A2670);
REX_HOOK_RAW(sub_826A2670) {
  Native60WriterProbeScope native60_probe_scope(base, "sub_826A2670");
  static std::array<doax2::TugCpuMashPacer60, 4> cpu_mash{};
  const uint32_t player = ctx.r3.u32 & 0xFFu;
  if (!Native60TugScaled(base) || player >= 4u) {
    if (player < 4u) cpu_mash[player].Reset();
    __imp__sub_826A2670(ctx, base);
    return;
  }
  const uint32_t wrapper = 0x83957C80u + player * 64u;
  const uint32_t ai_mash_addr = 0x83957930u + player * 16u;
  const uint32_t accum_before = REX_LOAD_U32(ai_mash_addr);
  const uint32_t count_before = REX_LOAD_U32(wrapper + 36u);
  __imp__sub_826A2670(ctx, base);
  const uint32_t player_obj = REX_LOAD_U32(wrapper + 0u);
  if (!native60_tug::ValidGuestPtr(player_obj)) {
    cpu_mash[player].Reset();
    return;
  }
  const uint8_t phase_after = REX_LOAD_U8(player_obj + 62u);
  const float speed_after = Native60LoadFloat(base, player_obj + 48u);
  if (const auto ov = cpu_mash[player].Step(phase_after, accum_before, count_before, speed_after)) {
    REX_STORE_U32(ai_mash_addr, ov->accum);
    REX_STORE_U32(wrapper + 36u, ov->count);
    REX_STORE_U32(player_obj + 48u, std::bit_cast<uint32_t>(ov->speed));
  }
}

REX_EXTERN(__imp__sub_826A3238);
REX_HOOK_RAW(sub_826A3238) {
  Native60WriterProbeScope native60_probe_scope(base, "sub_826A3238");
  const uint32_t player = ctx.r3.u32;
  if (!Native60TugScaled(base) || player >= 2u) {
    __imp__sub_826A3238(ctx, base);
    return;
  }
  const uint32_t ring = 0x83957960u + player * 200u;
  const uint32_t head = REX_LOAD_U32(ring + 192u);
  std::array<doax2::TugInputHistoryEntry, 16> entries{};
  for (uint32_t i = 0; i < 16u; ++i) {
    entries[i] = {
        REX_LOAD_U32(ring + i * 12u + 0u),
        REX_LOAD_U32(ring + i * 12u + 4u),
        REX_LOAD_U32(ring + i * 12u + 8u),
    };
  }
  ctx.r3.u64 = doax2::TugLookbackAgeMatch(
      entries, head, doax2::kTugLookbackMask, doax2::kTugLookbackMaxAge60);
}

REX_EXTERN(__imp__sub_825E9C58);
REX_HOOK_RAW(sub_825E9C58) {
  Native60WriterProbeScope native60_probe_scope(base, "sub_825E9C58");
  const bool active = float(REXCVAR_GET(doax2_native60_tick_scale)) == 0.5f &&
                      REX_LOAD_U32(0x834204BCu) != 0u && REX_LOAD_U32(0x833B7454u) == 3u;
  if (!active) {
    __imp__sub_825E9C58(ctx, base);
    return;
  }
  if (REX_LOAD_U8(0x83957910u) == 1u && REX_LOAD_U8(0x83957912u) == 1u) {
    std::lock_guard lock(native60_tug::rope_mutex);
    native60_tug::rope_state.Reset();
  }
  native60_tug::RopeModeGuard guard(native60_tug::RopeCallMode::kSettle);
  __imp__sub_825E9C58(ctx, base);
}

REX_EXTERN(__imp__sub_825E9E48);
REX_HOOK_RAW(sub_825E9E48) {
  Native60WriterProbeScope native60_probe_scope(base, "sub_825E9E48");
  if (!Native60TugScaled(base)) {
    std::lock_guard lock(native60_tug::rope_mutex);
    native60_tug::rope_state.Reset();
    __imp__sub_825E9E48(ctx, base);
    return;
  }
  if (REX_LOAD_U32(native60_tug::kRopePauseFlagAddr) != 0u) {
    __imp__sub_825E9E48(ctx, base);
    return;
  }
  const uint32_t cfg_addr = REX_LOAD_U32(native60_tug::kRopeObjAddr + 48u);
  const uint32_t nodes_addr = REX_LOAD_U32(native60_tug::kRopeObjAddr + 52u);
  if (!native60_tug::ValidGuestPtr(cfg_addr) || !native60_tug::ValidGuestPtr(nodes_addr) ||
      REX_LOAD_U32(cfg_addr + 20u) != doax2::kTugRopeNodeCount) {
    __imp__sub_825E9E48(ctx, base);
    return;
  }
  native60_tug::RopeCallMode next_mode = native60_tug::RopeCallMode::kSim;
  {
    std::lock_guard lock(native60_tug::rope_mutex);
    if (native60_tug::rope_state.IsHoldTick()) {
      next_mode = native60_tug::RopeCallMode::kHold;
    } else if (native60_tug::rope_state.has_sim) {
      native60_tug::WriteRopeNodes(base, nodes_addr, native60_tug::rope_state.cur_sim);
    }
  }
  native60_tug::RopeModeGuard guard(next_mode);
  __imp__sub_825E9E48(ctx, base);
}

REX_EXTERN(__imp__sub_825B1348);
REX_HOOK_RAW(sub_825B1348) {
  const auto mode = native60_tug::rope_mode;
  if (mode == native60_tug::RopeCallMode::kNone || ctx.r3.u32 != native60_tug::kRopeObjAddr) {
    __imp__sub_825B1348(ctx, base);
    return;
  }
  const uint32_t cfg_addr = REX_LOAD_U32(native60_tug::kRopeObjAddr + 48u);
  const uint32_t nodes_addr = REX_LOAD_U32(native60_tug::kRopeObjAddr + 52u);
  if (!native60_tug::ValidGuestPtr(cfg_addr) || !native60_tug::ValidGuestPtr(nodes_addr) ||
      REX_LOAD_U32(cfg_addr + 20u) != doax2::kTugRopeNodeCount) {
    __imp__sub_825B1348(ctx, base);
    return;
  }
  if (mode == native60_tug::RopeCallMode::kHold) {
    std::lock_guard lock(native60_tug::rope_mutex);
    if (native60_tug::rope_state.has_sim) {
      std::array<uint32_t, doax2::kTugRopeNodeCount> pinned{};
      std::array<std::array<float, 4>, doax2::kTugRopeNodeCount> pin_pos{};
      native60_tug::ReadRopePins(base, nodes_addr, pinned, pin_pos);
      native60_tug::WriteRopeNodes(base, nodes_addr, native60_tug::rope_state.cur_sim);
      for (size_t i = 0; i < doax2::kTugRopeNodeCount; ++i) {
        if (pinned[i] == 0u) continue;
        const uint32_t node = nodes_addr + uint32_t(i) * 112u;
        for (uint32_t c = 0; c < 4u; ++c) {
          REX_STORE_U32(node + c * 4u, std::bit_cast<uint32_t>(pin_pos[i][c]));
          REX_STORE_U32(node + 32u + c * 4u, 0u);
        }
      }
      native60_tug::rope_state.ConsumeHoldTick();
      return;
    }
  }
  const float game_step = Native60LoadFloat(base, kNative60GameStep);
  const float grav_orig = Native60LoadFloat(base, cfg_addr + 4u);
  const float damp_orig = Native60LoadFloat(base, cfg_addr + 8u);
  const auto comp = doax2::ComputeTugRopeCfgCompensation(grav_orig, damp_orig, game_step);
  if (comp) {
    REX_STORE_U32(cfg_addr + 4u, std::bit_cast<uint32_t>(comp->gravity));
    REX_STORE_U32(cfg_addr + 8u, std::bit_cast<uint32_t>(comp->damping));
  }
  __imp__sub_825B1348(ctx, base);
  if (comp) {
    REX_STORE_U32(cfg_addr + 4u, std::bit_cast<uint32_t>(grav_orig));
    REX_STORE_U32(cfg_addr + 8u, std::bit_cast<uint32_t>(damp_orig));
  }
  if (mode == native60_tug::RopeCallMode::kSim) {
    std::lock_guard lock(native60_tug::rope_mutex);
    const auto after_sim = native60_tug::ReadRopeNodes(base, nodes_addr);
    std::array<uint32_t, doax2::kTugRopeNodeCount> pinned{};
    std::array<std::array<float, 4>, doax2::kTugRopeNodeCount> pin_pos{};
    native60_tug::ReadRopePins(base, nodes_addr, pinned, pin_pos);
    native60_tug::rope_state.CommitSimStep(after_sim);
    const auto mid = native60_tug::rope_state.ComputeMidpointPositions(pinned, pin_pos);
    for (size_t i = 0; i < doax2::kTugRopeNodeCount; ++i) {
      const uint32_t node = nodes_addr + uint32_t(i) * 112u;
      for (uint32_t c = 0; c < 4u; ++c) {
        REX_STORE_U32(node + c * 4u, std::bit_cast<uint32_t>(mid[i][c]));
      }
    }
  } else if (mode == native60_tug::RopeCallMode::kSettle) {
    std::lock_guard lock(native60_tug::rope_mutex);
    native60_tug::rope_state.Reset();
  }
}

REX_EXTERN(__imp__sub_8242E3F8);
REX_HOOK_RAW(sub_8242E3F8) {
  Native60WriterProbeScope native60_probe_scope(base, "sub_8242E3F8");
  const bool scaled = Native60TugScaled(base);
  const float fov_before = scaled ? Native60LoadFloat(base, 0x83983EACu) : 0.0f;
  __imp__sub_8242E3F8(ctx, base);
  if (scaled) {
    const float step_30 = Native60LoadFloat(base, 0x823EC39Cu);
    const float fov_after = Native60LoadFloat(base, 0x83983EACu);
    if (const auto paced = doax2::PaceTugFallFovStep(fov_before, fov_after, step_30)) {
      REX_STORE_U32(0x83983EACu, std::bit_cast<uint32_t>(*paced));
    }
  }
}

REX_EXTERN(__imp__sub_8250DCF0);
REX_HOOK_RAW(sub_8250DCF0) {
  Native60WriterProbeScope native60_probe_scope(base, "sub_8250DCF0");
  const uint32_t player = ctx.r3.u32;
  const uint32_t layer = ctx.r4.u32;
  if (Native60PoolsideScaled(base) && player < 4u && native60_tug::ValidGuestPtr(layer)) {
    const uint8_t req = REX_LOAD_U8(0x8342CA10u + player);
    if (req != 0u) {
      REX_STORE_U16(layer + 44u, doax2::TugDoubleDurationU16(uint16_t(req)));
      REX_STORE_U8(layer + 49u, 1u);
      REX_STORE_U8(0x8342CA10u + player, 0u);
    } else if (REX_LOAD_U8(layer + 49u) != 0u) {
      const uint16_t dur = REX_LOAD_U16(layer + 44u);
      if (dur != 0u) {
        REX_STORE_U16(layer + 44u, doax2::TugDoubleDurationU16(dur));
      }
    }
  }
  __imp__sub_8250DCF0(ctx, base);
}

REX_EXTERN(__imp__sub_8250D5F8);
REX_HOOK_RAW(sub_8250D5F8) {
  Native60WriterProbeScope native60_probe_scope(base, "sub_8250D5F8");
  static std::array<doax2::TugStepHold60, 4> d5f8_holds = {{{true}, {true}, {true}, {true}}};
  const uint32_t player = ctx.r3.u32;
  if (!Native60PoolsideScaled(base) || player >= 4u) {
    if (player < 4u) d5f8_holds[player].Reset();
    __imp__sub_8250D5F8(ctx, base);
    return;
  }
  const uint32_t cd_addr = 0x83426FD0u + player * 116u + 96u;
  const uint16_t before = REX_LOAD_U16(cd_addr);
  if (const auto pre = d5f8_holds[player].Begin(uint32_t(before))) {
    REX_STORE_U16(cd_addr, uint16_t(*pre));
  }
  __imp__sub_8250D5F8(ctx, base);
  const uint16_t after = REX_LOAD_U16(cd_addr);
  if (const auto post = d5f8_holds[player].End(uint32_t(after))) {
    REX_STORE_U16(cd_addr, uint16_t(*post));
  }
}

REX_EXTERN(__imp__sub_825EEF00);
REX_HOOK_RAW(sub_825EEF00) {
  Native60WriterProbeScope native60_probe_scope(base, "sub_825EEF00");
  static std::mutex splash_mutex;
  static doax2::TugSplashHistory60 splash_history;
  if (!Native60PoolsideScaled(base)) {
    std::lock_guard lock(splash_mutex);
    splash_history.Reset();
    __imp__sub_825EEF00(ctx, base);
    return;
  }
  std::array<float, doax2::kTugSplashSlotCount> before_y{};
  for (size_t i = 0; i < doax2::kTugSplashSlotCount; ++i) {
    before_y[i] = Native60LoadFloat(base, 0x83DC8BF0u + uint32_t(i) * 4u);
  }
  const float water_y = Native60LoadFloat(base, 0x821E083Cu);
  std::array<float, doax2::kTugSplashSlotCount> prepared{};
  {
    std::lock_guard lock(splash_mutex);
    prepared = splash_history.Prepare(before_y, water_y);
  }
  for (size_t i = 0; i < doax2::kTugSplashSlotCount; ++i) {
    if (prepared[i] != before_y[i]) {
      REX_STORE_U32(0x83DC8BF0u + uint32_t(i) * 4u, std::bit_cast<uint32_t>(prepared[i]));
    }
  }
  __imp__sub_825EEF00(ctx, base);
  {
    std::lock_guard lock(splash_mutex);
    for (size_t i = 0; i < doax2::kTugSplashSlotCount; ++i) {
      const float after_y = Native60LoadFloat(base, 0x83DC8BF0u + uint32_t(i) * 4u);
      if (const auto restore = splash_history.ResolveUntouched(i, after_y)) {
        REX_STORE_U32(0x83DC8BF0u + uint32_t(i) * 4u, std::bit_cast<uint32_t>(*restore));
      }
    }
    splash_history.Commit();
  }
}

REX_EXTERN(__imp__sub_824DABF0);
REX_HOOK_RAW(sub_824DABF0) {
  const uint32_t params = ctx.r5.u32;
  const bool scaled = Native60PoolsideScaled(base) && native60_tug::ValidGuestPtr(params);
  uint16_t orig_frames = 0u;
  uint16_t orig_delay = 0u;
  if (scaled) {
    orig_frames = REX_LOAD_U16(params + 8u);
    orig_delay = REX_LOAD_U16(params + 10u);
    if (int16_t(orig_frames) > 0) {
      REX_STORE_U16(params + 8u, doax2::TugDoubleDurationU16(orig_frames));
    }
    if (int16_t(orig_delay) > 0) {
      REX_STORE_U16(params + 10u, doax2::TugDoubleDurationU16(orig_delay));
    }
  }
  __imp__sub_824DABF0(ctx, base);
  if (scaled) {
    REX_STORE_U16(params + 8u, orig_frames);
    REX_STORE_U16(params + 10u, orig_delay);
  }
}

REX_EXTERN(__imp__sub_824FF258);
REX_HOOK_RAW(sub_824FF258) {
  static doax2::TugStepHold60 card_hold{false};
  if (!Native60PoolsideScaled(base)) {
    card_hold.Reset();
    __imp__sub_824FF258(ctx, base);
    return;
  }
  const uint32_t cur = REX_LOAD_U32(0x834204CCu);
  card_hold.Begin(cur);
  __imp__sub_824FF258(ctx, base);
  const uint32_t after = REX_LOAD_U32(0x834204CCu);
  if (const auto post = card_hold.End(after)) {
    REX_STORE_U32(0x834204CCu, *post);
  }
}

namespace native60_tug {
inline void PaceTugBannerTick(
    PPCContext& ctx,
    uint8_t* base,
    void (*fn)(PPCContext&, uint8_t*)) {
  static std::array<doax2::TugBannerPairedHold60, 2> banner_holds{};
  if (!Native60PoolsideScaled(base)) {
    for (auto& h : banner_holds) {
      h.Reset();
    }
    fn(ctx, base);
    return;
  }
  const uint32_t obj = ctx.r3.u32;
  int slot = -1;
  if (obj == 0x82E25408u) {
    slot = 0;
  } else if (obj == 0x82E257A0u) {
    slot = 1;
  }
  if (slot < 0 || REX_LOAD_U8(0x833B74B1u) != 0u) {
    fn(ctx, base);
    return;
  }
  auto& hold = banner_holds[size_t(slot)];
  const int32_t elapsed_before = int32_t(REX_LOAD_U32(obj + 4u));
  const int32_t rem_before = int32_t(REX_LOAD_U32(obj + 8u));
  if (const auto pre = hold.Begin(elapsed_before, rem_before)) {
    REX_STORE_U32(obj + 8u, *pre);
  }
  fn(ctx, base);
  const uint32_t rem_after = REX_LOAD_U32(obj + 8u);
  const auto action = hold.End(rem_after);
  if (action.store_remaining) {
    REX_STORE_U32(obj + 8u, *action.store_remaining);
  }
  if (action.store_elapsed) {
    REX_STORE_U32(obj + 4u, uint32_t(*action.store_elapsed));
  }
}
}

REX_EXTERN(__imp__sub_824F3740);
REX_HOOK_RAW(sub_824F3740) {
  native60_tug::PaceTugBannerTick(ctx, base, __imp__sub_824F3740);
}

REX_EXTERN(__imp__sub_824F3890);
REX_HOOK_RAW(sub_824F3890) {
  native60_tug::PaceTugBannerTick(ctx, base, __imp__sub_824F3890);
}

REX_EXTERN(__imp__sub_824F40D0);
REX_HOOK_RAW(sub_824F40D0) {
  native60_tug::PaceTugBannerTick(ctx, base, __imp__sub_824F40D0);
}

REX_EXTERN(__imp__sub_826B2890);
REX_HOOK_RAW(sub_826B2890) {
  static doax2::TugWaterWipePacer60 wipe_pacer{};
  if (!Native60PoolsideScaled(base)) {
    wipe_pacer.Reset();
    __imp__sub_826B2890(ctx, base);
    return;
  }
  const uint32_t rem = REX_LOAD_U32(0x83961318u);
  const uint32_t total = REX_LOAD_U32(0x83961320u);
  const uint32_t sprite_idx = REX_LOAD_U32(0x83986BF4u);
  const bool paused = (REX_LOAD_U8(0x833B74B1u) != 0u);
  if (const auto doubled = wipe_pacer.Begin(rem, total, sprite_idx, paused)) {
    REX_STORE_U32(0x83961318u, *doubled);
    REX_STORE_U32(0x83961320u, *doubled);
  }
  __imp__sub_826B2890(ctx, base);
  const uint32_t rem_after = REX_LOAD_U32(0x83961318u);
  const uint32_t sprite_after = REX_LOAD_U32(0x83986BF4u);
  if (const auto restore = wipe_pacer.End(rem_after, sprite_after)) {
    REX_STORE_U32(0x83986BF4u, *restore);
  }
}

// Niki Marina jet controls (logs 281/282/283): 82631908(rec) runs once per
// update for every racer (records 834CD960 + 0x344*k) and smooths the
// controls with per-update constants, so at the 60 Hz update rate they
// respond twice as fast in real time (the "overturning" at 60 FPS):
// - +796 (int) steering eases toward the stick target by a fixed fraction
//   per update (rate at 821CB088 when growing, 82200B40 when easing back),
//   +780 = +796 * K; rebuilt here from a fractional state with the
//   per-update fraction 1 - sqrt(1 - rate) (same response per second).
// - +744 (shoulder lean) moves/decays by fixed amounts per update: halved.
// - +672/+676 (frames held, thresholds 30/80): held on alternate updates.
// - 82631818: +784 (int) throttle +[788] while accelerating, -8 otherwise
//   per update, +772/+776 derived: the step is halved (remainder carried).
// Bit 0/1 of +824 (forced values from +816/+820) are left untouched.
inline bool Native60JetControlsHalf() {
  return float(REXCVAR_GET(doax2_native60_tick_scale)) == 0.5f;
}
inline int Native60JetRecordIndex(uint32_t record) {
  if (record < 0x834CD960) return -1;
  const uint32_t offset = record - 0x834CD960;
  if (offset % 0x344 || offset / 0x344 >= 8) return -1;
  return int(offset / 0x344);
}
REX_HOOK_RAW(sub_82631818) {
  const uint32_t record = ctx.r3.u32;
  const int index = Native60JetRecordIndex(record);
  if (!Native60JetControlsHalf() || index < 0 || (REX_LOAD_U32(record + 824) & 1)) {
    __imp__sub_82631818(ctx, base);
    return;
  }
  static std::array<int32_t, 8> carry{};
  const int32_t before = int32_t(REX_LOAD_U32(record + 784));
  __imp__sub_82631818(ctx, base);
  const int32_t after = int32_t(REX_LOAD_U32(record + 784));
  const int32_t limit = int32_t(REX_LOAD_U32(record + 792));
  const int32_t total = after - before + carry[index];
  const int32_t half = total >= 0 ? total / 2 : -((-total + 1) / 2);
  carry[index] = total - half * 2;
  int32_t value = before + half;
  if (value < 0) value = 0;
  if (value > limit) value = limit;
  if (value == 0 || value == limit) carry[index] = 0;
  REX_STORE_U32(record + 784, uint32_t(value));
  REX_STORE_U32(record + 772, std::bit_cast<uint32_t>(float(value) * Native60LoadFloat(base, 0x823EBAEC)));
  if (limit) REX_STORE_U32(record + 776, std::bit_cast<uint32_t>(float(value) / float(limit)));
}
REX_HOOK_RAW(sub_82631908) {
  const uint32_t record = ctx.r3.u32;
  const int index = Native60JetRecordIndex(record);
  if (index == 0) {
    static uint64_t last_frame = 0;
    const uint64_t frame = Doax2EngineFrameCount();
    if (frame - last_frame > 120)
      REXLOG_INFO("DOAX2 native60 jet controls start: engine_frame={} tick_scale={}", frame,
                  float(REXCVAR_GET(doax2_native60_tick_scale)));
    last_frame = frame;
  }
  if (!Native60JetControlsHalf() || index < 0) {
    __imp__sub_82631908(ctx, base);
    return;
  }
  static std::array<double, 8> steer{};
  static std::array<bool, 8> hold{};
  static uint64_t calls = 0;
  const bool forced = (REX_LOAD_U32(record + 824) & 2) != 0;
  const int32_t before796 = int32_t(REX_LOAD_U32(record + 796));
  const float before744 = std::bit_cast<float>(REX_LOAD_U32(record + 744));
  const uint32_t before672 = REX_LOAD_U32(record + 672), before676 = REX_LOAD_U32(record + 676);
  __imp__sub_82631908(ctx, base);
  hold[index] = !hold[index];
  if (hold[index]) {
    REX_STORE_U32(record + 672, before672);
    REX_STORE_U32(record + 676, before676);
  }
  const float after744 = std::bit_cast<float>(REX_LOAD_U32(record + 744));
  const float mid744 = doax2::HalfNative60JetLean(before744, after744);
  if (std::isfinite(after744) && std::isfinite(before744))
    REX_STORE_U32(record + 744, std::bit_cast<uint32_t>(mid744));
  if (forced) {
    steer[index] = double(int32_t(REX_LOAD_U32(record + 796)));
    return;
  }
  const float stick = std::bit_cast<float>(REX_LOAD_U32(record + 740));
  const float target = doax2::ComputeNative60JetSteerTarget(
      stick, mid744, Native60LoadFloat(base, 0x821CE820),
      Native60LoadFloat(base, 0x821CD678), Native60LoadFloat(base, 0x823EBF24));
  const float rate = std::fabs(target) > float(std::abs(before796)) ? Native60LoadFloat(base, 0x821CB088)
                                                                      : Native60LoadFloat(base, 0x82200B40);
  const double round = double(Native60LoadFloat(base, 0x820BD90C));
  const auto step = doax2::StepNative60JetSteer(before796, steer[index], target, rate, round);
  if (!step) return;
  steer[index] = step->state;
  const int32_t value = step->value;
  REX_STORE_U32(record + 796, uint32_t(value));
  REX_STORE_U32(record + 780, std::bit_cast<uint32_t>(float(value) * Native60LoadFloat(base, 0x823EBF20)));
  if (++calls <= 4 || calls % 3600 == 0)
    REXLOG_INFO("DOAX2 native60 jet controls paced: calls={} racer={} steer {}->{} target={:.2f} rate={:.4f} round={:.3f}",
                calls, index, before796, value, target, rate, round);
}

REX_EXTERN(__imp__sub_82637B98);
REX_HOOK_RAW(sub_82637B98) {
  const uint32_t racer = ctx.r3.u32;
  const uint32_t caller = uint32_t(ctx.lr);
  const auto caller_cfg = doax2::JetSpeedCallerConfig(caller);
  if (!Native60JetControlsHalf() || !Native60JetRaceActive() || !racer || !caller_cfg) {
    __imp__sub_82637B98(ctx, base);
    return;
  }
  std::array<float, 3> raw_vel{};
  std::array<float, 3> prev_vel{};
  for (uint32_t i = 0; i < 3; ++i) {
    raw_vel[i] = Native60LoadFloat(base, racer + 1888u + 4u * i);
    prev_vel[i] = Native60LoadFloat(base, racer + caller_cfg->prev_vel_offset + 4u * i);
  }
  const auto fix = doax2::ComputeNative60JetVelocityFix(raw_vel, prev_vel, caller_cfg->freq);
  if (fix) {
    for (uint32_t i = 0; i < 3; ++i) {
      REX_STORE_U32(racer + 1888u + 4u * i, std::bit_cast<uint32_t>(fix->vel[i]));
      REX_STORE_U32(racer + 1904u + 4u * i, std::bit_cast<uint32_t>(fix->accel[i]));
    }
  }
  __imp__sub_82637B98(ctx, base);
  if (fix) {
    const float raw_speed = Native60LoadFloat(base, racer + 1852u);
    const float game_step = Native60LoadFloat(base, kNative60GameStep);
    if (const auto fixed_speed = doax2::CancelNative60JetSpeedGameStep(raw_speed, game_step)) {
      REX_STORE_U32(racer + 1852u, std::bit_cast<uint32_t>(*fixed_speed));
    }
    static uint64_t calls = 0;
    if (++calls <= 4 || calls % 36000 == 0) {
      REXLOG_INFO("DOAX2 native60 jet vel paced: calls={} lr={:08X} speed={:.2f} vspeed={:.2f}",
                  calls, caller, Native60LoadFloat(base, racer + 1852u),
                  Native60LoadFloat(base, racer + 1856u));
    }
  }
}

REX_EXTERN(__imp__sub_826329B0);
REX_HOOK_RAW(sub_826329B0) {
  if (!Native60JetControlsHalf() || !Native60JetRaceActive()) {
    __imp__sub_826329B0(ctx, base);
    return;
  }
  const uint32_t racer_base = REX_LOAD_U32(0x82B498D4u);
  const bool valid_base = racer_base >= 0x40000000u && racer_base < 0xA0000000u;
  std::array<float, 4> before1640{};
  if (valid_base) {
    for (uint32_t k = 0; k < 4; ++k) {
      before1640[k] = Native60LoadFloat(base, racer_base + 2528u * k + 1640u);
    }
  }
  __imp__sub_826329B0(ctx, base);
  if (!valid_base) return;
  for (uint32_t k = 0; k < 4; ++k) {
    const uint32_t racer = racer_base + 2528u * k;
    if (REX_LOAD_U32(racer + 1792u) == 0) continue;
    for (uint32_t i = 0; i < 3; ++i) {
      if (const auto h = doax2::HalfNative60JetOmegaComponent(
              Native60LoadFloat(base, racer + 224u + 4u * i))) {
        REX_STORE_U32(racer + 224u + 4u * i, std::bit_cast<uint32_t>(*h));
      }
      if (const auto h = doax2::HalfNative60JetOmegaComponent(
              Native60LoadFloat(base, racer + 256u + 4u * i))) {
        REX_STORE_U32(racer + 256u + 4u * i, std::bit_cast<uint32_t>(*h));
      }
    }
    if (const auto paced = doax2::PaceNative60JetBankRoll(
            before1640[k], Native60LoadFloat(base, racer + 1640u))) {
      REX_STORE_U32(racer + 1640u, std::bit_cast<uint32_t>(*paced));
    }
  }
  static uint64_t calls = 0;
  if (++calls <= 4 || calls % 3600 == 0) {
    REXLOG_INFO("DOAX2 native60 jet physics pre-step paced: calls={} base={:08X}",
                calls, racer_base);
  }
}

// Niki Marina water (logs 280/284): 82659568 is called once per update for
// each of the 4 water patches (834F7ED0 + 160*p) and runs the height-field
// step 826572A0, which reads buffer [(idx+1)&1] and writes buffer [idx]
// (patch +8/+12, 256x256 cells of 8 bytes, idx = 834F7EA8 toggles every
// update). Its update map has per-update constants (only the restoring
// term uses the game step) and a mode that flips sign every update; at 60
// updates per second that mode shows as an every-other-frame bob of the
// rider (player0+16 alternation correlates -0.80 with idx) and the camera
// following it, and the water animates twice as fast. Here the patch steps
// on alternate updates at the original step (1.0): after a step the new
// state S1 is kept host-side and the buffer the next update reads gets the
// midpoint of S0 and S1; on the skipped update S1 goes into the buffer the
// following step reads. Readers see S0, mid, S1, mid, ... (constant within
// an update since a step only writes the buffer not read that update).
namespace native60_water {
constexpr uint32_t kCells = 256 * 256;
constexpr uint32_t kWords = kCells * 2;
struct Patch {
  bool stepped = false;  // last call ran the step (next call is the skip)
  int32_t last_index = -1;
  std::vector<uint32_t> next;
};
inline std::array<Patch, 4> patches;
// Patches step on worker threads in parallel: per-thread flags, atomic
// counters, and no writes to shared globals (the game step 833B84CC is read
// by everything else; forcing it to 1.0 during a step leaked double speed
// into animations on other threads, log 287).
inline thread_local bool suppress = false;
inline std::atomic<uint64_t> steps{0}, skips{0}, resyncs{0};
}  // namespace native60_water
REX_HOOK_RAW(sub_82657020) {
  if (native60_water::suppress) return;
  __imp__sub_82657020(ctx, base);
}
REX_HOOK_RAW(sub_82657B60) {
  if (native60_water::suppress) return;
  __imp__sub_82657B60(ctx, base);
}
REX_HOOK_RAW(sub_826572A0) {
  if (native60_water::suppress) return;
  __imp__sub_826572A0(ctx, base);
}
REX_HOOK_RAW(sub_82659568) {
  using namespace native60_water;
  const uint32_t racer = ctx.r3.u32;
  // Same selection as 82659568: mode 2..5 -> table {2,3,0,1} + 834F7EBC.
  const bool active = Native60JetControlsHalf() && REX_LOAD_U32(0x833B7454) == 1 &&
                      REX_LOAD_U8(0x8342D1FA) != 0 && REX_LOAD_U8(0x833B74B1) == 0;
  const uint32_t mode = active ? REX_LOAD_U32(racer + 32) : 0;
  if (!active || mode < 2 || mode > 5) {
    __imp__sub_82659568(ctx, base);
    return;
  }
  static constexpr int32_t kTable[4] = {2, 3, 0, 1};
  const int32_t sum = kTable[mode - 2] + int32_t(REX_LOAD_U32(0x834F7EBC));
  const uint32_t index = uint32_t(((sum % 4) + 4) % 4);
  const uint32_t patch_address = 0x834F7ED0 + index * 160;
  Patch& patch = patches[index];
  const int32_t idx = int32_t(REX_LOAD_U32(0x834F7EA8)) & 1;
  const uint32_t write_buffer = REX_LOAD_U32(patch_address + 8 + uint32_t(idx) * 4);
  const uint32_t read_buffer = REX_LOAD_U32(patch_address + 8 + uint32_t(idx ^ 1) * 4);
  const bool sane = write_buffer >= 0x40000000 && read_buffer >= 0x40000000 &&
                    write_buffer != read_buffer;
  const bool in_sequence = sane && patch.last_index >= 0 && idx != patch.last_index;
  patch.last_index = idx;
  if (patch.stepped && in_sequence && patch.next.size() == kWords) {
    // Skipped update: store S1 where the next step reads it; leave the
    // reader buffer (midpoint) untouched. 826557B8 and the rest still run.
    std::memcpy(base + write_buffer, patch.next.data(), kWords * 4);
    patch.stepped = false;
    ++skips;
    // Run 82659568 with the step block (82657020 boundary, 826572A0 step,
    // 82657B60 wakes, patch +144 counter) suppressed.
    const uint32_t counter = REX_LOAD_U32(patch_address + 144);
    suppress = true;
    __imp__sub_82659568(ctx, base);
    suppress = false;
    REX_STORE_U32(patch_address + 144, counter);
    return;
  }
  if (patch.stepped && !in_sequence) ++resyncs;
  __imp__sub_82659568(ctx, base);
  if (!sane) return;
  // After the step: S0 in the read buffer, S1 in the write buffer.
  patch.next.resize(kWords);
  uint32_t* s1 = reinterpret_cast<uint32_t*>(base + write_buffer);
  const uint32_t* s0 = reinterpret_cast<const uint32_t*>(base + read_buffer);
  // The step's only game-step term is the restoring force on the second
  // float, (rest[+44] - a0) * step * K[821CD4D8]; at the original rate the
  // step is 1.0, so add the missing (1 - step) part here.
  const float rest = std::bit_cast<float>(REX_LOAD_U32(patch_address + 44));
  const float missing = (1.0f - Native60LoadFloat(base, 0x833B84CC)) * Native60LoadFloat(base, 0x821CD4D8);
  for (uint32_t i = 0; i < kWords; i += 2) {
    const float a0 = std::bit_cast<float>(std::byteswap(s0[i]));
    const float b0 = std::bit_cast<float>(std::byteswap(s0[i + 1]));
    const float a1 = std::bit_cast<float>(std::byteswap(s1[i]));
    const float b1 = std::bit_cast<float>(std::byteswap(s1[i + 1])) + (rest - a0) * missing;
    patch.next[i] = s1[i];
    patch.next[i + 1] = std::byteswap(std::bit_cast<uint32_t>(b1));
    s1[i] = std::byteswap(std::bit_cast<uint32_t>((a0 + a1) * 0.5f));
    s1[i + 1] = std::byteswap(std::bit_cast<uint32_t>((b0 + b1) * 0.5f));
  }
  patch.stepped = true;
  const uint64_t step_count = ++steps;
  if (step_count <= 4 || step_count % 3600 == 0)
    REXLOG_INFO("DOAX2 native60 jet water paced: steps={} skips={} resyncs={} patch={} idx={} "
                "buffers {:08X}/{:08X}",
                step_count, skips.load(), resyncs.load(), index, idx, write_buffer, read_buffer);
}

// Jet race state machine (logs 295/296): 82640B70(racer) runs once per
// update for each racer record 834D8CA0 + 44k (+16 state). +20 counts
// frames in the state in steps of 3 per update (90 per second at 30 Hz;
// thresholds 15/150/630: the intro ends at 630 = 210 updates, 7 s at 30
// but 3.5 s at 60), and in state 1 (READY/GO) +24 counts down by 3 per
// update with the digit +28 = +24/90 + 1 (race camera -> controls 2.94 s
// at 30, 1.57 s at 60). Halve both: steps of 1 and 2 alternately.
REX_HOOK_RAW(sub_82640B70) {
  const uint32_t racer = ctx.r3.u32;
  const bool half = float(REXCVAR_GET(doax2_native60_tick_scale)) == 0.5f;
  const uint32_t offset = racer - 0x834D8CA0;
  if (!half || racer < 0x834D8CA0 || offset % 44 || offset / 44 >= 4) {
    __imp__sub_82640B70(ctx, base);
    return;
  }
  const uint32_t k = offset / 44;
  static std::array<bool, 4> frame_parity{}, count_parity{};
  static uint64_t paced = 0;
  const int32_t state = int32_t(REX_LOAD_U32(racer + 16));
  const int32_t frames = int32_t(REX_LOAD_U32(racer + 20));
  const int32_t count = int32_t(REX_LOAD_U32(racer + 24));
  __imp__sub_82640B70(ctx, base);
  const int32_t state_after = int32_t(REX_LOAD_U32(racer + 16));
  if (state_after == state && int32_t(REX_LOAD_U32(racer + 20)) == frames + 3) {
    frame_parity[k] = !frame_parity[k];
    REX_STORE_U32(racer + 20, uint32_t(frames + (frame_parity[k] ? 1 : 2)));
  }
  if (state == 1 && state_after == 1 && int32_t(REX_LOAD_U32(racer + 24)) == count - 3) {
    count_parity[k] = !count_parity[k];
    const int32_t value = count - (count_parity[k] ? 1 : 2);
    REX_STORE_U32(racer + 24, uint32_t(value));
    int32_t digit = value / 3 / 30 + 1;
    if (digit > 3) digit = 3;
    if (digit < 0) digit = 0;
    REX_STORE_U32(racer + 28, uint32_t(digit));
  }
  if (++paced <= 4 || paced % 3600 == 0)
    REXLOG_INFO("DOAX2 native60 jet race state paced: calls={} racer={} state={} frames={} count={}",
                paced, k, state_after, int32_t(REX_LOAD_U32(racer + 20)),
                int32_t(REX_LOAD_U32(racer + 24)));
}

// Character model update 82513930(character) (log 308: writes the girls'
// rig matrices incl. the jet-ski steering pole via 82514BC8/825153A0). It
// steps three per-update blend counters with 30 Hz constants: +378 (u16)
// frames toward +376 with +372 = +378/+376, +400 (u8) +3 toward 30 / -10,
// +401 (u8) +5 toward 30 / -10. At 60 updates per second those blends ran
// twice as fast: the steering pole dropped 1.8 s before the girls' hands
// in the jet intro (logs 306/307). During the jet race the steps are
// halved (remainders carried).
REXCVAR_DECLARE(int32_t, doax2_girl_probe);
REX_HOOK_RAW(sub_82513930) {
  const uint32_t character = ctx.r3.u32;
  Native60NoteCharacter(character);
  if (REXCVAR_GET(doax2_girl_probe) == -1) {
    static std::set<uint32_t> dumped;
    static std::mutex m;
    std::lock_guard lock(m);
    if (dumped.size() < 8 && dumped.insert(character).second) {
      std::string text;
      for (uint32_t i = 0; i < 48; ++i) text += fmt::format(" {:X}", REX_LOAD_U32(character + i * 4));
      REXLOG_INFO("DOAX2 girl probe character {:08X} screen={}:{}", character,
                  int32_t(int8_t(REX_LOAD_U8(0x834BCFE0))), text);
    }
  }
  if (float(REXCVAR_GET(doax2_native60_tick_scale)) != 0.5f ||
      !(Native60JetRaceActive() || Native60VolleyballActive(base) ||
        Native60TugOfWarActive(base) || Native60ButtBattleActive(base) ||
        Native60PoolHoppingActive(base) || Native60BeachFlagsActive(base) ||
        Native60WaterSlideActive(base))) {
    __imp__sub_82513930(ctx, base);
    return;
  }
  struct Carry { int32_t frames = 0, blend_a = 0, blend_b = 0; };
  static std::mutex carry_mutex;
  static std::map<uint32_t, Carry> carries;
  static std::atomic<uint64_t> paced{0};
  const uint16_t total = REX_LOAD_U16(character + 376);
  const uint16_t frames = REX_LOAD_U16(character + 378);
  const uint8_t blend_a = REX_LOAD_U8(character + 400);
  const uint8_t blend_b = REX_LOAD_U8(character + 401);
  __imp__sub_82513930(ctx, base);
  std::lock_guard lock(carry_mutex);
  Carry& carry = carries[character];
  if (frames == 0) carry.frames = 0;
  auto halve = [](int32_t delta, int32_t& rest) {
    const int32_t sum = delta + rest;
    const int32_t half = sum >= 0 ? sum / 2 : -((-sum) / 2);
    rest = sum - half * 2;
    return half;
  };
  bool changed = false;
  const uint16_t frames_after = REX_LOAD_U16(character + 378);
  if (REX_LOAD_U16(character + 376) == total && frames_after == frames + 1) {
    const uint16_t value = uint16_t(frames + halve(1, carry.frames));
    REX_STORE_U16(character + 378, value);
    if (total)
      REX_STORE_U32(character + 372, std::bit_cast<uint32_t>(float(value) / float(total)));
    changed = true;
  }
  const int32_t a_delta = int32_t(REX_LOAD_U8(character + 400)) - int32_t(blend_a);
  if (a_delta) {
    int32_t value = blend_a + halve(a_delta, carry.blend_a);
    value = std::clamp(value, 0, 30);
    REX_STORE_U8(character + 400, uint8_t(value));
    changed = true;
  }
  const int32_t b_delta = int32_t(REX_LOAD_U8(character + 401)) - int32_t(blend_b);
  if (b_delta) {
    int32_t value = blend_b + halve(b_delta, carry.blend_b);
    value = std::clamp(value, 0, 30);
    REX_STORE_U8(character + 401, uint8_t(value));
    changed = true;
  }
  if (changed) {
    const uint64_t count = paced.fetch_add(1, std::memory_order_relaxed) + 1;
    if (count <= 6 || count % 3600 == 0)
      REXLOG_INFO("DOAX2 native60 character blend paced: calls={} character={:08X} frames {}->{} / {} "
                  "blendA {}->{} blendB {}->{}",
                  count, character, frames, REX_LOAD_U16(character + 378), total, blend_a,
                  REX_LOAD_U8(character + 400), blend_b, REX_LOAD_U8(character + 401));
  }
}

// Rider attachment smoothing (logs 318-320, F10 bursts 305/317): 825153A0
// (player) poses the jet-ski steering pole / rider attachment from the
// girl's bones in block 833B5310 + 2048p and keeps smoothed rotations that
// 8262C8C0 (slerp(a, b, t), t = weight of b) blends once per update with
// constant factors: +1792 = slerp(new, +1792, t) and +1856 likewise
// (retention t), +768 = slerp(+768, target, t) and +384 likewise (weight
// toward the target). At 60 updates per second the pole eased down in half
// the real time and left the girls' hands in the jet intro (bone easing
// 74 vs 143 samples). During the jet race the factors are converted to the
// same response per second: retention sqrt(t), weight 1 - sqrt(1 - t).
inline thread_local uint32_t native60_attachment_block = 0;
REX_HOOK_RAW(sub_825153A0) {
  const bool active = float(REXCVAR_GET(doax2_native60_tick_scale)) == 0.5f && Native60JetRaceActive();
  const uint32_t previous = native60_attachment_block;
  native60_attachment_block = active ? 0x833B5310 + ((ctx.r3.u32 & 0xFF) << 11) : 0;
  __imp__sub_825153A0(ctx, base);
  native60_attachment_block = previous;
}
REX_HOOK_RAW(sub_8262C8C0) {
  const uint32_t block = native60_attachment_block;
  if (block) {
    const uint32_t out = ctx.r3.u32;
    const uint32_t offset = out - block;
    const double t = ctx.f1.f64;
    static uint64_t converted = 0;
    if (t > 0.0 && t < 1.0) {
      if ((offset == 1792 || offset == 1856) && ctx.r5.u32 == out) {
        ctx.f1.f64 = double(float(std::sqrt(t)));
        if (++converted <= 4) REXLOG_INFO("DOAX2 native60 pole smoothing: retention {:.4f} -> {:.4f}", t, ctx.f1.f64);
      } else if ((offset == 768 || offset == 384) && ctx.r4.u32 == out) {
        ctx.f1.f64 = double(float(1.0 - std::sqrt(1.0 - t)));
        if (++converted <= 4) REXLOG_INFO("DOAX2 native60 pole smoothing: weight {:.4f} -> {:.4f}", t, ctx.f1.f64);
      }
    }
  }
  __imp__sub_8262C8C0(ctx, base);
}

// Per-jet update 82630458(record 834CD960 + 0x344k) (logs 322/323): frame
// counters with 30 Hz steps per update: +68 (frames in jet state, +3),
// +664 and +668 (+3; +664 reaches 480 when the girls grab the lowering
// steering pole at 5.3 s into the intro at 30, 2.7 s at 60), +728 (+3),
// +660 (+1), +720 and +88 (-1 countdowns). +604 (input history ring) is
// left alone. During the jet race each regular step is halved (1/2
// alternately for 3, carried remainder for 1); resets and jumps pass.
REX_HOOK_RAW(sub_82630458) {
  if (Native60IntroBisectSkip(base, 1)) return;
  const uint32_t record = ctx.r3.u32;
  const int index = Native60JetRecordIndex(record);
  if (!Native60JetControlsHalf() || index < 0) {
    __imp__sub_82630458(ctx, base);
    return;
  }
  struct Counter { uint32_t offset; int32_t step; };
  // +724 (-1 to 0) drives the rider/steering-pole blend in jet state 2
  // (82643028: body+104 = lerp by int(+724) * k): unpaced, the pole dropped
  // ~1.7 s early in the intro (logs 324-326).
  static constexpr std::array<Counter, 8> kCounters = {{{68, 3}, {664, 3}, {668, 3}, {728, 3},
                                                        {660, 1}, {720, -1}, {724, -1}, {88, -1}}};
  static std::array<std::array<int32_t, 8>, 8> carry{};
  std::array<int32_t, 8> before{};
  for (size_t i = 0; i < kCounters.size(); ++i)
    before[i] = int32_t(REX_LOAD_U32(record + kCounters[i].offset));
  __imp__sub_82630458(ctx, base);
  static uint64_t paced = 0;
  for (size_t i = 0; i < kCounters.size(); ++i) {
    const int32_t after = int32_t(REX_LOAD_U32(record + kCounters[i].offset));
    if (after - before[i] != kCounters[i].step) continue;
    const int32_t sum = kCounters[i].step + carry[index][i];
    const int32_t half = sum >= 0 ? sum / 2 : -((-sum) / 2);
    carry[index][i] = sum - half * 2;
    REX_STORE_U32(record + kCounters[i].offset, uint32_t(before[i] + half));
    ++paced;
  }
  if (paced && (paced <= 7 || paced % 20000 == 0))
    REXLOG_INFO("DOAX2 native60 jet counters paced: steps={} racer={} +68={} +664={} +668={}", paced, index,
                int32_t(REX_LOAD_U32(record + 68)), int32_t(REX_LOAD_U32(record + 664)),
                int32_t(REX_LOAD_U32(record + 668)));
}

// Rider update 82643028 (all racers): body record 834D99C0 + 208k, +132
// accumulates trunc(step * a + b) per update (a = 2, b = 1: 3 per update
// at 30, 2 at 60 = 1.33x real time, logs 322/323). Pace it to 1.5 per
// update (1 and 2 alternately) during the jet race.
REX_HOOK_RAW(sub_82643028) {
  if (Native60IntroBisectSkip(base, 2)) return;
  if (!Native60JetControlsHalf() || !Native60JetRaceActive()) {
    __imp__sub_82643028(ctx, base);
    return;
  }
  std::array<int32_t, 4> before{};
  for (uint32_t k = 0; k < 4; ++k) before[k] = int32_t(REX_LOAD_U32(0x834D99C0 + 208 * k + 132));
  __imp__sub_82643028(ctx, base);
  static std::array<bool, 4> parity{};
  for (uint32_t k = 0; k < 4; ++k) {
    const uint32_t address = 0x834D99C0 + 208 * k + 132;
    if (int32_t(REX_LOAD_U32(address)) - before[k] != 2) continue;
    parity[k] = !parity[k];
    REX_STORE_U32(address, uint32_t(before[k] + (parity[k] ? 1 : 2)));
  }
}

// Jet pole animation 82633FE0 (r3 = record [82B498D4] + 2528k): +1260 is
// the steering pole's animation frame, advanced by trunc(a * step + b)
// per update (3 at 30, 2 at 60 = 1.33x real time, so the pole lowers out
// of the girls' hands in the Niki Marina intro; it drives body+104 via
// 82643028). Pace it to 1.5 per update (1 and 2 alternately).
REX_HOOK_RAW(sub_82633FE0) {
  const uint32_t record = ctx.r3.u32;
  if (!Native60JetControlsHalf() || !Native60JetRaceActive() || !record) {
    __imp__sub_82633FE0(ctx, base);
    return;
  }
  // Two paths: +1260 += trunc(a * step + b), or (intro) +1252 += +1256
  // and +1260 = +1252. The rounded step is always 3 per call at 30 but 2
  // (sometimes 3, from step jitter) at 60, so every advance is replaced by
  // exactly 1.5 per call (1 and 2 alternately), the 30 FPS rate in real time.
  const float before60 = Native60LoadFloat(base, record + 1260);
  const float before52 = Native60LoadFloat(base, record + 1252);
  __imp__sub_82633FE0(ctx, base);
  const float after60 = Native60LoadFloat(base, record + 1260);
  const float after52 = Native60LoadFloat(base, record + 1252);
  static std::array<double, 8> carry60{}, carry52{};
  const uint32_t k = REX_LOAD_U32(record + 0) & 7;
  static std::atomic<uint32_t> logged{0};
  auto pace = [](double& carry, float before, float after) {
    (void)after;
    carry += 1.5;
    const double step = std::floor(carry);
    carry -= step;
    return before + float(step);
  };
  const float d52 = after52 - before52;
  if (d52 >= 1.0f && d52 <= 4.0f && d52 == std::floor(d52)) {
    const float paced = pace(carry52[k], before52, after52);
    REX_STORE_U32(record + 1252, std::bit_cast<uint32_t>(paced));
    if (after60 == after52) REX_STORE_U32(record + 1260, std::bit_cast<uint32_t>(paced));
    if (logged.fetch_add(1) < 8)
      REXLOG_INFO("DOAX2 native60 jet pole frame paced (+1252): racer={} {} -> {} (raw {})", k, before52, paced,
                  after52);
    return;
  }
  const float d60 = after60 - before60;
  if (!(d60 >= 1.0f && d60 <= 4.0f && d60 == std::floor(d60))) return;
  const float paced = pace(carry60[k], before60, after60);
  REX_STORE_U32(record + 1260, std::bit_cast<uint32_t>(paced));
  if (logged.fetch_add(1) < 8)
    REXLOG_INFO("DOAX2 native60 jet pole frame paced (+1260): racer={} {} -> {} (raw {})", k, before60, paced,
                after60);
}

// Niki Marina intro bisect (diagnostics, doax2_native60_intro_bisect): the
// selected group runs only on alternate updates while racer 0 is in race
// state 0 (intro). Whichever group brings the steering pole back in sync
// with the girls' hands contains the unpaced per-update logic.
inline bool Native60IntroBisectSkip(uint8_t* base, int group) {
  if (REXCVAR_GET(doax2_native60_intro_bisect) != group) return false;
  if (float(REXCVAR_GET(doax2_native60_tick_scale)) != 0.5f || !Native60JetRaceActive()) return false;
  if (REX_LOAD_U32(0x834D8CA0 + 16) != 0) return false;
  return (Doax2EngineFrameCount() & 1) != 0;
}
#define DOAX2_NATIVE60_BISECT_HOOK(name, group)                     \
  REX_EXTERN(__imp__##name);                                        \
  REX_HOOK_RAW(name) {                                              \
    if (Native60IntroBisectSkip(base, group)) return;                     \
    __imp__##name(ctx, base);                                       \
  }
DOAX2_NATIVE60_BISECT_HOOK(sub_8263B1A0, 3)
DOAX2_NATIVE60_BISECT_HOOK(sub_8263C310, 3)
DOAX2_NATIVE60_BISECT_HOOK(sub_82642E08, 4)
DOAX2_NATIVE60_BISECT_HOOK(sub_826448A8, 4)
DOAX2_NATIVE60_BISECT_HOOK(sub_8263D340, 4)
DOAX2_NATIVE60_BISECT_HOOK(sub_82638CE0, 4)
DOAX2_NATIVE60_BISECT_HOOK(sub_826328D8, 4)
DOAX2_NATIVE60_BISECT_HOOK(sub_82513158, 5)

REX_EXTERN(__imp__sub_8269A070);
REX_HOOK_RAW(sub_8269A070) {
  Native60WriterProbeScope native60_probe_scope(base, "sub_8269A070");
  static doax2::ButtPhaseTimerHold60 phase_hold{};
  const uint32_t game = ctx.r3.u32;
  const bool valid_game = (game == 0x83CAF200u);
  if (valid_game && REX_LOAD_U32(game) != 0u) {
    Native60MarkButtBattleFrame();
  }
  const bool scaled = valid_game && Native60ButtBattleScaled(base);
  const bool paused =
      REX_LOAD_U8(0x833B8515u) == 1u || REX_LOAD_U8(0x833B4C68u) == 1u;
  const int32_t phase_pre = valid_game ? int32_t(REX_LOAD_U32(game + 0x10u)) : 0;
  bool track_phase = false;
  if (!scaled) {
    phase_hold.Reset();
  } else if (!paused) {
    const uint32_t state_before = REX_LOAD_U32(game + 4u);
    const uint32_t next_state_before = REX_LOAD_U32(game + 8u);
    track_phase = true;
    if (state_before != next_state_before) {
      phase_hold.Reset();
    } else {
      uint32_t trigger_k = 0u;
      if (state_before == 1u) {
        trigger_k = 45u;
      } else if (state_before == 2u) {
        trigger_k = REX_LOAD_U32(game + 0x14u);
      } else if (state_before == 4u) {
        trigger_k = 49u;
      }
      if (const auto pre = phase_hold.Begin(state_before, uint32_t(phase_pre), trigger_k)) {
        REX_STORE_U32(game + 0x10u, *pre);
      }
    }
  }
  __imp__sub_8269A070(ctx, base);
  if (track_phase) {
    const uint32_t state_after = REX_LOAD_U32(game + 4u);
    const uint32_t phase_after = REX_LOAD_U32(game + 0x10u);
    if (const auto post = phase_hold.End(state_after, phase_after)) {
      REX_STORE_U32(game + 0x10u, *post);
    }
  }
  if (REXCVAR_GET(doax2_native60_counter_scan) && valid_game) {
    static const auto start = std::chrono::steady_clock::now();
    static std::array<uint32_t, 7> last{};
    static uint64_t lines = 0;
    const std::array<uint32_t, 7> now = {
        REX_LOAD_U32(game + 4),         REX_LOAD_U32(game + 128),
        REX_LOAD_U32(game + 132),       REX_LOAD_U32(game + 136),
        REX_LOAD_U32(game + 208 + 128), REX_LOAD_U32(game + 208 + 132),
        REX_LOAD_U32(game + 208 + 136)};
    if (now != last && ++lines <= 4000) {
      const double t = std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count();
      const uint32_t table = 0x82AC1CC8 + now[0] * 12;
      REXLOG_INFO("DOAX2 native60 butt battle timeline: t={:.3f} state={} p0=({},{},{}) "
                  "p1=({},{},{}) phase_pre={} phase_frames={} clock={} handlers={:08X}/{:08X}/{:08X} "
                  "tick_scale={} engine_frame={}",
                  t, now[0], now[1], now[2], now[3], now[4], now[5], now[6], phase_pre,
                  int32_t(REX_LOAD_U32(game + 0x10)), int32_t(REX_LOAD_U32(game + 0x70)),
                  REX_LOAD_U32(table), REX_LOAD_U32(table + 4), REX_LOAD_U32(table + 8),
                  float(REXCVAR_GET(doax2_native60_tick_scale)), Doax2EngineFrameCount());
      last = now;
    }
  }
}

REX_EXTERN(__imp__sub_8269D6D0);
REX_HOOK_RAW(sub_8269D6D0) {
  Native60WriterProbeScope native60_probe_scope(base, "sub_8269D6D0");
  static std::array<doax2::ButtInputBuffer16, 2> input_buffers{};
  const uint32_t game = ctx.r3.u32;
  const uint32_t player = ctx.r4.u32;
  if (game != 0x83CAF200u || !Native60ButtBattleScaled(base) ||
      REX_LOAD_U32(game + 4u) != 3u || player >= 2u) {
    for (auto& buf : input_buffers) {
      buf.Reset();
    }
    __imp__sub_8269D6D0(ctx, base);
    return;
  }
  const uint32_t buf_x = game + 644u + 32u * player;
  const uint32_t buf_y = game + 708u + 32u * player;
  auto& shadow = input_buffers[player];
  shadow.BeforeShift(int32_t(REX_LOAD_U32(buf_x)), int32_t(REX_LOAD_U32(buf_y)));
  __imp__sub_8269D6D0(ctx, base);
  const auto projected =
      shadow.AfterSample(int32_t(REX_LOAD_U32(buf_x)), int32_t(REX_LOAD_U32(buf_y)));
  if (projected) {
    REX_STORE_U32(buf_x + 28u, uint32_t(projected->first));
    REX_STORE_U32(buf_y + 28u, uint32_t(projected->second));
  }
}

REX_EXTERN(__imp__sub_8269B9C8);
REX_HOOK_RAW(sub_8269B9C8) {
  Native60WriterProbeScope native60_probe_scope(base, "sub_8269B9C8");
  static doax2::ButtFloatMidpointState60 float_state{};
  const uint32_t game = ctx.r3.u32;
  if (game != 0x83CAF200u || !Native60ButtBattleScaled(base)) {
    float_state.Reset();
    __imp__sub_8269B9C8(ctx, base);
    return;
  }
  const bool phys_enabled = (REX_LOAD_U32(game + 48u) != 0u);
  auto read_state = [base, game]() -> doax2::ButtFloatPhysicsState {
    return {
        Native60LoadFloat(base, game + 68u),
        Native60LoadFloat(base, game + 116u),
        Native60LoadFloat(base, game + 80u),
        Native60LoadFloat(base, game + 88u),
        Native60LoadFloat(base, game + 96u),
        Native60LoadFloat(base, game + 100u),
    };
  };
  auto write_state = [base, game](const doax2::ButtFloatPhysicsState& s) {
    REX_STORE_U32(game + 68u, std::bit_cast<uint32_t>(s.y));
    REX_STORE_U32(game + 116u, std::bit_cast<uint32_t>(s.vy));
    REX_STORE_U32(game + 80u, std::bit_cast<uint32_t>(s.rot_x));
    REX_STORE_U32(game + 88u, std::bit_cast<uint32_t>(s.rot_z));
    REX_STORE_U32(game + 96u, std::bit_cast<uint32_t>(s.vel_x));
    REX_STORE_U32(game + 100u, std::bit_cast<uint32_t>(s.vel_z));
  };
  const auto cur = read_state();
  float_state.SyncExternalState(cur, phys_enabled);
  if (!phys_enabled) {
    __imp__sub_8269B9C8(ctx, base);
    return;
  }
  if (float_state.IsHoldTick()) {
    write_state(float_state.ConsumeHoldTick());
    return;
  }
  doax2::ButtFloatPhysicsState sim_before = cur;
  if (const auto prepared = float_state.PrepareSimInput()) {
    sim_before = *prepared;
    write_state(sim_before);
  }
  __imp__sub_8269B9C8(ctx, base);
  const auto sim_after = read_state();
  write_state(float_state.CommitSimStep(sim_before, sim_after));
}

REX_EXTERN(__imp__sub_8269E7F0);
REX_HOOK_RAW(sub_8269E7F0) {
  Native60WriterProbeScope native60_probe_scope(base, "sub_8269E7F0");
  const uint32_t speed_ptr = ctx.r6.u32;
  const bool scaled = Native60ButtBattleScaled(base) && native60_tug::ValidGuestPtr(speed_ptr);
  int32_t orig_speed = 0;
  int32_t paced_speed = 0;
  if (scaled) {
    orig_speed = int32_t(REX_LOAD_U32(speed_ptr));
    paced_speed = doax2::ButtPaceYawStep(orig_speed);
    if (paced_speed != orig_speed) {
      REX_STORE_U32(speed_ptr, uint32_t(paced_speed));
    }
  }
  __imp__sub_8269E7F0(ctx, base);
  if (scaled && paced_speed != orig_speed) {
    if (int32_t(REX_LOAD_U32(speed_ptr)) == paced_speed) {
      REX_STORE_U32(speed_ptr, uint32_t(orig_speed));
    }
  }
}

REX_EXTERN(__imp__sub_8269E930);
REX_HOOK_RAW(sub_8269E930) {
  Native60WriterProbeScope native60_probe_scope(base, "sub_8269E930");
  static std::array<doax2::ButtStepHold60, 2> ai_cd_holds{};
  static std::array<doax2::ButtAiReactionEdge60, 2> reaction_edges{};
  const uint32_t game = ctx.r3.u32;
  if (game != 0x83CAF200u || !Native60ButtBattleScaled(base) ||
      REX_LOAD_U32(game + 24u) != 0u) {
    for (auto& h : ai_cd_holds) {
      h.Reset();
    }
    for (auto& r : reaction_edges) {
      r.Reset();
    }
    __imp__sub_8269E930(ctx, base);
    return;
  }
  std::array<bool, 2> track_cd{false, false};
  std::array<bool, 2> masked_opp_phase{false, false};
  std::array<uint32_t, 2> masked_addr{0u, 0u};
  for (uint32_t p = 0u; p < 2u; ++p) {
    const bool is_cpu = (REX_LOAD_U8(0x833B8520u + p * 152u) != 0u);
    if (!is_cpu) {
      ai_cd_holds[p].Reset();
      reaction_edges[p].Reset();
      continue;
    }
    const uint32_t cd_addr = game + 0x13Cu + p * 208u;
    const uint32_t cd_before = REX_LOAD_U32(cd_addr);
    track_cd[p] = true;
    if (const auto pre = ai_cd_holds[p].Begin(cd_before)) {
      REX_STORE_U32(cd_addr, *pre);
    }
    const uint32_t opp = p ^ 1u;
    const uint32_t opp_base = game + opp * 208u;
    const uint32_t opp_action_id = REX_LOAD_U32(opp_base + 128u);
    const uint32_t opp_action_phase = REX_LOAD_U32(opp_base + 136u);
    const int32_t opp_anim_frame = int32_t(REX_LOAD_U32(0x834271F0u + opp * 288u));
    if (reaction_edges[p].ShouldSuppressReaction(opp_action_id, opp_action_phase, opp_anim_frame)) {
      masked_opp_phase[p] = true;
      masked_addr[p] = opp_base + 136u;
      REX_STORE_U32(masked_addr[p], 0u);
    }
  }
  __imp__sub_8269E930(ctx, base);
  for (uint32_t p = 0u; p < 2u; ++p) {
    if (masked_opp_phase[p] && REX_LOAD_U32(masked_addr[p]) == 0u) {
      REX_STORE_U32(masked_addr[p], 1u);
    }
    if (track_cd[p]) {
      const uint32_t cd_addr = game + 0x13Cu + p * 208u;
      const uint32_t cd_after = REX_LOAD_U32(cd_addr);
      if (const auto post = ai_cd_holds[p].End(cd_after)) {
        REX_STORE_U32(cd_addr, *post);
      }
    }
  }
}

REX_EXTERN(__imp__sub_8269B7B0);
REX_HOOK_RAW(sub_8269B7B0) {
  Native60WriterProbeScope native60_probe_scope(base, "sub_8269B7B0");
  static doax2::ButtStepHold60 payout_hold{};
  static doax2::ButtOutroExitFadeEdge60 exit_fade_edge{};
  const uint32_t game = ctx.r3.u32;
  if (game != 0x83CAF200u || !Native60ButtBattleScaled(base)) {
    payout_hold.Reset();
    exit_fade_edge.Reset();
    __imp__sub_8269B7B0(ctx, base);
    return;
  }
  const uint32_t winner = (REX_LOAD_U32(game + 24u) == 1u) ? 1u : 0u;
  const uint32_t sub = REX_LOAD_U32(0x8341F9F8u);
  const bool track_payout = (winner == 0u && (sub == 0u || sub == 2u));
  if (track_payout) {
    const uint32_t cur = REX_LOAD_U32(0x8341F984u);
    if (const auto pre = payout_hold.Begin(cur)) {
      REX_STORE_U32(0x8341F984u, *pre);
    }
  } else {
    payout_hold.Reset();
  }
  const uint32_t anim_frame_addr = 0x834271F0u + winner * 288u;
  const uint32_t total_frames_addr = 0x83427210u + winner * 288u;
  const int32_t cur_frame = int32_t(REX_LOAD_U32(anim_frame_addr));
  const uint16_t total_frames = REX_LOAD_U16(total_frames_addr);
  const bool mask_exit_fade = exit_fade_edge.ShouldSuppressDuplicateFade(cur_frame, total_frames);
  const int32_t masked_frame = int32_t(total_frames) - 14;
  if (mask_exit_fade) {
    REX_STORE_U32(anim_frame_addr, uint32_t(masked_frame));
  }
  __imp__sub_8269B7B0(ctx, base);
  if (mask_exit_fade && int32_t(REX_LOAD_U32(anim_frame_addr)) == masked_frame) {
    REX_STORE_U32(anim_frame_addr, uint32_t(cur_frame));
  }
  if (track_payout) {
    const uint32_t after = REX_LOAD_U32(0x8341F984u);
    if (const auto post = payout_hold.End(after)) {
      REX_STORE_U32(0x8341F984u, *post);
    }
  }
}

REX_EXTERN(__imp__sub_82699EF0);
REX_HOOK_RAW(sub_82699EF0) {
  Native60WriterProbeScope native60_probe_scope(base, "sub_82699EF0");
  const uint32_t game = ctx.r3.u32;
  __imp__sub_82699EF0(ctx, base);
  if (game == 0x83CAF200u && REX_LOAD_U32(game) != 0u) {
    Native60MarkButtBattleFrame();
    if (Native60ButtBattleScaled(base)) {
      if (const auto doubled = doax2::ButtDoubleHudFadeMax(REX_LOAD_U32(game + 616u))) {
        REX_STORE_U32(game + 616u, *doubled);
      }
    }
  }
}

REX_EXTERN(__imp__sub_8269F5C8);
REX_HOOK_RAW(sub_8269F5C8) {
  Native60WriterProbeScope native60_probe_scope(base, "sub_8269F5C8");
  const uint32_t game = ctx.r3.u32;
  if (game == 0x83CAF200u && Native60ButtBattleScaled(base)) {
    if (const auto doubled = doax2::ButtDoubleHudFadeMax(REX_LOAD_U32(game + 616u))) {
      REX_STORE_U32(game + 616u, *doubled);
    }
  }
  __imp__sub_8269F5C8(ctx, base);
}

namespace native60_poolhop {
inline doax2::PoolStepHold60 clock_hold{false};
inline doax2::PoolStepHold60 banner_hold{true};
inline doax2::PoolPayoutWaitHold60 payout_wait_hold{};
inline doax2::PoolStepHold60 outro_hold{true};
inline doax2::PoolStepHold60 start_gate_hold{true};
inline doax2::PoolLandingLockHold60 landing_lock_hold{};
inline doax2::PoolRhythmBonusHold60 rhythm_bonus_hold{};
inline doax2::PoolStepHold60 ai_wait_hold{true};
inline std::array<doax2::PoolAnimFrameHold60, 2> anim_frame_holds{};
inline doax2::PoolCpuPadTriggerGuard60 cpu_pad_trigger_guard{};
inline doax2::PoolPadPacer60 pad_pacer{};
inline doax2::PoolStepHold60 hud_elapsed_hold{false};
inline doax2::PoolStepHold60 hud_alpha_hold{false};
inline doax2::PoolPopupPacer60 popup_pacer{};
inline doax2::PoolStepHold60 cam_timer_hold{true};
inline doax2::PoolTallyCadence60 tally_cadence{};

inline void ResetAll() {
  clock_hold.Reset();
  banner_hold.Reset();
  payout_wait_hold.Reset();
  outro_hold.Reset();
  start_gate_hold.Reset();
  landing_lock_hold.Reset();
  rhythm_bonus_hold.Reset();
  ai_wait_hold.Reset();
  for (auto& h : anim_frame_holds) {
    h.Reset();
  }
  cpu_pad_trigger_guard.Reset();
  pad_pacer.Reset();
  hud_elapsed_hold.Reset();
  hud_alpha_hold.Reset();
  popup_pacer.Reset();
  cam_timer_hold.Reset();
  tally_cadence.Reset();
}
}

REX_EXTERN(__imp__sub_82695940);
REX_HOOK_RAW(sub_82695940) {
  Native60WriterProbeScope native60_probe_scope(base, "sub_82695940");
  const uint32_t state = ctx.r3.u32;
  if (state == doax2::kPoolHopStateAddr && REX_LOAD_U32(0x8395759Cu) != 0u) {
    Native60MarkPoolHoppingFrame();
  }
  if (state != doax2::kPoolHopStateAddr || !Native60PoolHoppingScaled(base)) {
    native60_poolhop::ResetAll();
    __imp__sub_82695940(ctx, base);
    return;
  }
  const bool paused =
      REX_LOAD_U8(0x833B74B1u) != 0u && REX_LOAD_U32(0x83952DE0u) != 0u;
  native60_poolhop::clock_hold.Begin(REX_LOAD_U32(0x83957584u));
  uint32_t banner_before = 0u;
  bool payout_active_before = false;
  if (!paused) {
    banner_before = REX_LOAD_U32(0x839576D8u);
    if (const auto pre = native60_poolhop::banner_hold.Begin(banner_before)) {
      REX_STORE_U32(0x839576D8u, *pre);
    }
    payout_active_before = (REX_LOAD_U32(0x83957890u) != 0u);
    if (payout_active_before) {
      native60_poolhop::payout_wait_hold.Begin(REX_LOAD_U32(0x83957894u));
    } else {
      native60_poolhop::payout_wait_hold.Reset();
    }
  }
  __imp__sub_82695940(ctx, base);
  if (const auto post_clock = native60_poolhop::clock_hold.End(REX_LOAD_U32(0x83957584u))) {
    REX_STORE_U32(0x83957584u, *post_clock);
  }
  if (!paused) {
    const uint32_t banner_after = REX_LOAD_U32(0x839576D8u);
    if (banner_after == 31u && banner_before != 32u) {
      REX_STORE_U32(0x839576D8u,
                    native60_poolhop::banner_hold.OnInitFallthroughDecrement(banner_after));
    } else if (const auto post_banner = native60_poolhop::banner_hold.End(banner_after)) {
      REX_STORE_U32(0x839576D8u, *post_banner);
    }
    if (payout_active_before && REX_LOAD_U32(0x83957890u) != 0u) {
      if (const auto post_payout =
              native60_poolhop::payout_wait_hold.End(REX_LOAD_U32(0x83957894u))) {
        REX_STORE_U32(0x83957894u, *post_payout);
      }
    } else if (REX_LOAD_U32(0x83957890u) == 0u) {
      native60_poolhop::payout_wait_hold.Reset();
    }
  }
}

REX_EXTERN(__imp__sub_826966F0);
REX_HOOK_RAW(sub_826966F0) {
  Native60WriterProbeScope native60_probe_scope(base, "sub_826966F0");
  __imp__sub_826966F0(ctx, base);
  if (Native60PoolHoppingScaled(base)) {
    const uint32_t t = REX_LOAD_U32(0x83957588u);
    const uint32_t doubled = doax2::PoolDoublePhaseTimer(t);
    if (doubled != t) {
      REX_STORE_U32(0x83957588u, doubled);
    }
  }
}

REX_EXTERN(__imp__sub_82696D18);
REX_HOOK_RAW(sub_82696D18) {
  Native60WriterProbeScope native60_probe_scope(base, "sub_82696D18");
  __imp__sub_82696D18(ctx, base);
  if (Native60PoolHoppingScaled(base)) {
    const uint32_t t = REX_LOAD_U32(0x83957588u);
    const uint32_t doubled = doax2::PoolDoublePhaseTimer(t);
    if (doubled != t) {
      REX_STORE_U32(0x83957588u, doubled);
    }
  }
}

REX_EXTERN(__imp__sub_826973B8);
REX_HOOK_RAW(sub_826973B8) {
  Native60WriterProbeScope native60_probe_scope(base, "sub_826973B8");
  if (!Native60PoolHoppingScaled(base)) {
    native60_poolhop::outro_hold.Reset();
    __imp__sub_826973B8(ctx, base);
    return;
  }
  const uint32_t phase_before = REX_LOAD_U32(0x83957588u);
  const bool track_outro = (phase_before == 0u);
  if (track_outro) {
    if (const auto pre = native60_poolhop::outro_hold.Begin(REX_LOAD_U32(0x83957590u))) {
      REX_STORE_U32(0x83957590u, *pre);
    }
  } else {
    native60_poolhop::outro_hold.Reset();
  }
  __imp__sub_826973B8(ctx, base);
  if (track_outro) {
    if (const auto post = native60_poolhop::outro_hold.End(REX_LOAD_U32(0x83957590u))) {
      REX_STORE_U32(0x83957590u, *post);
    }
    const uint32_t phase_after = REX_LOAD_U32(0x83957588u);
    if (phase_after > 1u) {
      REX_STORE_U32(0x83957588u, doax2::PoolDoublePhaseTimer(phase_after));
    }
  }
}

REX_EXTERN(__imp__sub_82696C08);
REX_HOOK_RAW(sub_82696C08) {
  Native60WriterProbeScope native60_probe_scope(base, "sub_82696C08");
  const bool track_gate =
      Native60PoolHoppingScaled(base) && REX_LOAD_U32(0x83952DE4u) != 0u;
  if (track_gate) {
    if (const auto pre = native60_poolhop::start_gate_hold.Begin(REX_LOAD_U32(0x8395758Cu))) {
      REX_STORE_U32(0x8395758Cu, *pre);
    }
  } else {
    native60_poolhop::start_gate_hold.Reset();
  }
  __imp__sub_82696C08(ctx, base);
  if (track_gate) {
    if (const auto post = native60_poolhop::start_gate_hold.End(REX_LOAD_U32(0x8395758Cu))) {
      REX_STORE_U32(0x8395758Cu, *post);
    }
  }
}

REX_EXTERN(__imp__sub_826932E8);
REX_HOOK_RAW(sub_826932E8) {
  Native60WriterProbeScope native60_probe_scope(base, "sub_826932E8");
  const uint32_t p0 = ctx.r3.u32;
  if (p0 != 0x839575A0u || !Native60PoolHoppingScaled(base)) {
    native60_poolhop::landing_lock_hold.Reset();
    native60_poolhop::rhythm_bonus_hold.Reset();
    __imp__sub_826932E8(ctx, base);
    return;
  }
  const uint32_t before_72 = REX_LOAD_U32(p0 + 72u);
  const uint32_t before_60 = REX_LOAD_U32(p0 + 60u);
  const uint32_t before_48 = REX_LOAD_U32(p0 + 48u);
  const uint32_t before_52 = REX_LOAD_U32(p0 + 52u);
  native60_poolhop::landing_lock_hold.Begin(before_60);
  __imp__sub_826932E8(ctx, base);
  const uint32_t after_72 = REX_LOAD_U32(p0 + 72u);
  if (const auto doubled = doax2::PoolDoubleHoldThreshold(before_72, after_72)) {
    REX_STORE_U32(p0 + 72u, *doubled);
  }
  const auto lock_act = native60_poolhop::landing_lock_hold.End(REX_LOAD_U32(p0 + 60u));
  if (lock_act.store_lock) {
    REX_STORE_U32(p0 + 60u, *lock_act.store_lock);
  }
  if (lock_act.suppress_landing) {
    REX_STORE_U32(p0 + 48u, before_48);
    if (before_52 == 0u) {
      REX_STORE_U32(p0 + 52u, 0u);
    }
    ctx.r3.u64 = 0u;
  } else {
    const uint32_t after_52 = REX_LOAD_U32(p0 + 52u);
    if (const auto paced_52 = native60_poolhop::rhythm_bonus_hold.Step(before_52, after_52)) {
      REX_STORE_U32(p0 + 52u, *paced_52);
    }
  }
}

REX_EXTERN(__imp__sub_826979B8);
REX_HOOK_RAW(sub_826979B8) {
  Native60WriterProbeScope native60_probe_scope(base, "sub_826979B8");
  const bool scaled = Native60PoolHoppingScaled(base);
  const bool track_ai =
      scaled && REX_LOAD_U32(0x83952DE4u) != 0u && REX_LOAD_U32(0x8395758Cu) == 0u;
  if (track_ai) {
    if (const auto pre = native60_poolhop::ai_wait_hold.Begin(REX_LOAD_U32(0x83957664u))) {
      REX_STORE_U32(0x83957664u, *pre);
    }
  } else if (!scaled) {
    native60_poolhop::ai_wait_hold.Reset();
  }
  __imp__sub_826979B8(ctx, base);
  if (track_ai) {
    if (const auto post = native60_poolhop::ai_wait_hold.End(REX_LOAD_U32(0x83957664u))) {
      REX_STORE_U32(0x83957664u, *post);
    }
  }
}

REX_EXTERN(__imp__sub_826945A0);
REX_HOOK_RAW(sub_826945A0) {
  Native60WriterProbeScope native60_probe_scope(base, "sub_826945A0");
  const uint32_t player = ctx.r3.u32;
  __imp__sub_826945A0(ctx, base);
  if (Native60PoolHoppingScaled(base) &&
      (player == 0x839575A0u || player == 0x83957628u)) {
    const auto scaled = doax2::PoolScaleSnapInit(
        REX_LOAD_U32(player + 116u),
        Native60LoadFloat(base, player + 104u),
        Native60LoadFloat(base, player + 108u),
        Native60LoadFloat(base, player + 112u));
    if (scaled) {
      REX_STORE_U32(player + 116u, scaled->frames);
      REX_STORE_U32(player + 104u, std::bit_cast<uint32_t>(scaled->dx));
      REX_STORE_U32(player + 108u, std::bit_cast<uint32_t>(scaled->dy));
      REX_STORE_U32(player + 112u, std::bit_cast<uint32_t>(scaled->dz));
    }
  }
}

REX_EXTERN(__imp__sub_826948A0);
REX_HOOK_RAW(sub_826948A0) {
  Native60WriterProbeScope native60_probe_scope(base, "sub_826948A0");
  const uint32_t player = ctx.r3.u32;
  const int slot = (player == 0x839575A0u) ? 0 : (player == 0x83957628u) ? 1 : -1;
  if (slot < 0 || !Native60PoolHoppingScaled(base)) {
    if (!Native60PoolHoppingScaled(base)) {
      for (auto& h : native60_poolhop::anim_frame_holds) {
        h.Reset();
      }
      native60_poolhop::cpu_pad_trigger_guard.Reset();
    }
    __imp__sub_826948A0(ctx, base);
    return;
  }
  auto& hold = native60_poolhop::anim_frame_holds[size_t(slot)];
  if (const auto pre_len =
          hold.Begin(REX_LOAD_U32(player + 36u), REX_LOAD_U32(player + 32u))) {
    REX_STORE_U32(player + 32u, *pre_len);
  }
  __imp__sub_826948A0(ctx, base);
  const auto act = hold.End(REX_LOAD_U32(player + 36u), REX_LOAD_U32(player + 32u));
  if (act.restore_anim_len) {
    REX_STORE_U32(player + 32u, *act.restore_anim_len);
  }
  if (act.store_frame) {
    REX_STORE_U32(player + 36u, *act.store_frame);
  }
  if (slot == 1) {
    native60_poolhop::cpu_pad_trigger_guard.RecordP1AnimStep(act.held);
  }
}

REX_EXTERN(__imp__sub_82698838);
REX_HOOK_RAW(sub_82698838) {
  Native60WriterProbeScope native60_probe_scope(base, "sub_82698838");
  const bool scaled = Native60PoolHoppingScaled(base);
  const uint32_t pad = ctx.r4.u32;
  if (scaled && uint32_t(ctx.lr) == 0x82697BC8u) {
    if (native60_poolhop::cpu_pad_trigger_guard.ShouldSuppress(
            REX_LOAD_U16(0x83957644u), REX_LOAD_U32(0x8395764Cu))) {
      return;
    }
  }
  __imp__sub_82698838(ctx, base);
  if (scaled) {
    if (const auto slot = doax2::PoolPadSlotIndex(pad)) {
      native60_poolhop::pad_pacer.ResetSlot(*slot);
      if (const auto doubled = doax2::PoolDoublePadBlend(
              REX_LOAD_U32(pad + 144u), REX_LOAD_U32(pad + 148u))) {
        REX_STORE_U32(pad + 144u, *doubled);
        REX_STORE_U32(pad + 148u, *doubled);
      }
    }
  }
}

REX_EXTERN(__imp__sub_82698900);
REX_HOOK_RAW(sub_82698900) {
  Native60WriterProbeScope native60_probe_scope(base, "sub_82698900");
  const uint32_t pad = ctx.r4.u32;
  const auto slot = doax2::PoolPadSlotIndex(pad);
  if (!Native60PoolHoppingScaled(base) || !slot) {
    if (!Native60PoolHoppingScaled(base)) {
      native60_poolhop::pad_pacer.Reset();
    }
    __imp__sub_82698900(ctx, base);
    return;
  }
  const uint32_t mode_before = REX_LOAD_U32(pad + 104u);
  if (mode_before != 0u) {
    const uint32_t ripple_before = REX_LOAD_U32(0x8398548Cu);
    const auto pre = native60_poolhop::pad_pacer.BeginActive(
        *slot, mode_before, REX_LOAD_U32(pad + 80u), REX_LOAD_U32(pad + 92u));
    if (pre.pre_len) {
      REX_STORE_U32(pad + 92u, *pre.pre_len);
    }
    __imp__sub_82698900(ctx, base);
    const auto post = native60_poolhop::pad_pacer.EndActive(
        *slot, REX_LOAD_U32(pad + 104u), REX_LOAD_U32(pad + 80u), REX_LOAD_U32(pad + 92u));
    if (post.restore_len) {
      REX_STORE_U32(pad + 92u, *post.restore_len);
    }
    if (post.store_frame) {
      REX_STORE_U32(pad + 80u, *post.store_frame);
    }
    if (post.restore_ripple_count) {
      REX_STORE_U32(0x8398548Cu, ripple_before);
    }
    return;
  }
  static constexpr std::array<uint32_t, 6> kAmpOffsets = {128u, 132u, 136u, 112u, 116u, 120u};
  std::array<float, 6> amp_before{};
  for (size_t k = 0; k < 6u; ++k) {
    amp_before[k] = Native60LoadFloat(base, pad + kAmpOffsets[k]);
  }
  native60_poolhop::pad_pacer.BeginIdle(
      *slot, REX_LOAD_U32(pad + 80u), REX_LOAD_U32(pad + 84u), REX_LOAD_U32(pad + 88u),
      amp_before);
  __imp__sub_82698900(ctx, base);
  std::array<float, 6> amp_after{};
  for (size_t k = 0; k < 6u; ++k) {
    amp_after[k] = Native60LoadFloat(base, pad + kAmpOffsets[k]);
  }
  const auto post = native60_poolhop::pad_pacer.EndIdle(*slot, amp_after);
  for (size_t k = 0; k < 6u; ++k) {
    if (post.paced_amps[k] != amp_after[k]) {
      REX_STORE_U32(pad + kAmpOffsets[k], std::bit_cast<uint32_t>(post.paced_amps[k]));
    }
  }
  if (post.restore_counters) {
    REX_STORE_U32(pad + 80u, post.f80);
    REX_STORE_U32(pad + 84u, post.f84);
    REX_STORE_U32(pad + 88u, post.f88);
  }
}

REX_EXTERN(__imp__sub_826984E0);
REX_HOOK_RAW(sub_826984E0) {
  Native60WriterProbeScope native60_probe_scope(base, "sub_826984E0");
  if (!Native60PoolHoppingScaled(base)) {
    native60_poolhop::hud_elapsed_hold.Reset();
    native60_poolhop::hud_alpha_hold.Reset();
    __imp__sub_826984E0(ctx, base);
    return;
  }
  native60_poolhop::hud_elapsed_hold.Begin(REX_LOAD_U32(0x83957594u));
  native60_poolhop::hud_alpha_hold.Begin(uint32_t(REX_LOAD_U8(0x83957898u)));
  __imp__sub_826984E0(ctx, base);
  if (const auto post_elapsed =
          native60_poolhop::hud_elapsed_hold.End(REX_LOAD_U32(0x83957594u))) {
    REX_STORE_U32(0x83957594u, *post_elapsed);
  }
  if (const auto post_alpha =
          native60_poolhop::hud_alpha_hold.End(uint32_t(REX_LOAD_U8(0x83957898u)))) {
    REX_STORE_U8(0x83957898u, uint8_t(*post_alpha));
  }
}

REX_EXTERN(__imp__sub_82699578);
REX_HOOK_RAW(sub_82699578) {
  Native60WriterProbeScope native60_probe_scope(base, "sub_82699578");
  if (!Native60PoolHoppingScaled(base)) {
    __imp__sub_82699578(ctx, base);
    return;
  }
  std::array<uint32_t, doax2::kPoolHopPopupCount> age_before{};
  for (size_t i = 0; i < doax2::kPoolHopPopupCount; ++i) {
    age_before[i] = REX_LOAD_U32(0x83957710u + uint32_t(i) * doax2::kPoolHopPopupStride);
  }
  __imp__sub_82699578(ctx, base);
  for (size_t i = 0; i < doax2::kPoolHopPopupCount; ++i) {
    const uint32_t slot_addr = 0x83957710u + uint32_t(i) * doax2::kPoolHopPopupStride;
    if (age_before[i] == 0u && REX_LOAD_U32(slot_addr) != 0u) {
      std::array<float, 4> vel{};
      for (size_t c = 0; c < 4u; ++c) {
        vel[c] = Native60LoadFloat(base, slot_addr + 32u + uint32_t(c) * 4u);
      }
      const auto halved = doax2::PoolPopupPacer60::HalveSpawnVelocity(vel);
      for (size_t c = 0; c < 4u; ++c) {
        REX_STORE_U32(slot_addr + 32u + uint32_t(c) * 4u, std::bit_cast<uint32_t>(halved[c]));
      }
      native60_poolhop::popup_pacer.ResetSlot(i);
    }
  }
}

REX_EXTERN(__imp__sub_82699698);
REX_HOOK_RAW(sub_82699698) {
  Native60WriterProbeScope native60_probe_scope(base, "sub_82699698");
  if (!Native60PoolHoppingScaled(base)) {
    native60_poolhop::popup_pacer.Reset();
    __imp__sub_82699698(ctx, base);
    return;
  }
  std::array<uint32_t, doax2::kPoolHopPopupCount> age_before{};
  std::array<float, doax2::kPoolHopPopupCount> vy_before{};
  for (size_t i = 0; i < doax2::kPoolHopPopupCount; ++i) {
    const uint32_t slot_addr = 0x83957710u + uint32_t(i) * doax2::kPoolHopPopupStride;
    age_before[i] = REX_LOAD_U32(slot_addr);
    vy_before[i] = Native60LoadFloat(base, slot_addr + 36u);
    native60_poolhop::popup_pacer.BeginAge(i, age_before[i]);
  }
  __imp__sub_82699698(ctx, base);
  const float gravity_30 = Native60LoadFloat(base, 0x82E71C90u);
  for (size_t i = 0; i < doax2::kPoolHopPopupCount; ++i) {
    const uint32_t slot_addr = 0x83957710u + uint32_t(i) * doax2::kPoolHopPopupStride;
    const uint32_t age_after = REX_LOAD_U32(slot_addr);
    if (age_before[i] > 0u && age_before[i] < 30u && age_after > 0u) {
      const float vy_after = Native60LoadFloat(base, slot_addr + 36u);
      const float vy_paced =
          doax2::PoolPopupPacer60::PaceGravityVy(vy_before[i], vy_after, gravity_30);
      if (vy_paced != vy_after) {
        REX_STORE_U32(slot_addr + 36u, std::bit_cast<uint32_t>(vy_paced));
      }
    }
    if (const auto restore_age = native60_poolhop::popup_pacer.EndAge(i, age_after)) {
      REX_STORE_U32(slot_addr, *restore_age);
    }
  }
}

REX_EXTERN(__imp__sub_8242E268);
REX_HOOK_RAW(sub_8242E268) {
  Native60WriterProbeScope native60_probe_scope(base, "sub_8242E268");
  const bool scaled = Native60PoolHoppingScaled(base);
  const float fov_before = scaled ? Native60LoadFloat(base, 0x839578A0u) : 0.0f;
  __imp__sub_8242E268(ctx, base);
  if (scaled) {
    const float step_30 = float(std::bit_cast<double>(REX_LOAD_U64(0x823EB8F0u)));
    const float fov_after = Native60LoadFloat(base, 0x839578A0u);
    if (const auto paced = doax2::PoolPaceLinearStep(fov_before, fov_after, step_30)) {
      REX_STORE_U32(0x839578A0u, std::bit_cast<uint32_t>(*paced));
    }
  }
}

REX_EXTERN(__imp__sub_826992D0);
REX_HOOK_RAW(sub_826992D0) {
  Native60WriterProbeScope native60_probe_scope(base, "sub_826992D0");
  const bool scaled = Native60PoolHoppingScaled(base);
  float orbit_before = 0.0f;
  if (scaled) {
    orbit_before = Native60LoadFloat(base, 0x839578A4u);
    if (const auto pre = native60_poolhop::cam_timer_hold.Begin(REX_LOAD_U32(0x839576C8u))) {
      REX_STORE_U32(0x839576C8u, *pre);
    }
  } else {
    native60_poolhop::cam_timer_hold.Reset();
  }
  __imp__sub_826992D0(ctx, base);
  if (scaled) {
    const float step_30 = -Native60LoadFloat(base, 0x823EBD6Cu);
    const float orbit_after = Native60LoadFloat(base, 0x839578A4u);
    if (const auto paced = doax2::PoolPaceLinearStep(orbit_before, orbit_after, step_30)) {
      REX_STORE_U32(0x839578A4u, std::bit_cast<uint32_t>(*paced));
    }
    if (const auto post = native60_poolhop::cam_timer_hold.End(REX_LOAD_U32(0x839576C8u))) {
      REX_STORE_U32(0x839576C8u, *post);
    }
  }
}

REX_EXTERN(__imp__sub_826E36E8);
REX_HOOK_RAW(sub_826E36E8) {
  Native60WriterProbeScope native60_probe_scope(base, "sub_826E36E8");
  if (ctx.r3.u32 == 0x83975640u) {
    if (Native60PoolsideScaled(base)) {
      if (native60_poolhop::tally_cadence.ShouldSkipTick(REX_LOAD_U32(0x83975640u + 12u))) {
        return;
      }
    } else {
      native60_poolhop::tally_cadence.Reset();
    }
  }
  __imp__sub_826E36E8(ctx, base);
}

// Volleyball phase countdown/count-up 839528E4: 82688388 decrements it and
// ends the between-point/win sequence at zero (poses were cut at ~60% of
// their authored length in log 152); 826886D0 counts it up during play.
Native60HeldCounters<1> native60_phase_countdown{"82688388", {0x839528E4}, {true}};
Native60HeldCounters<1> native60_phase2_countdown{"826885F8", {0x839528E4}, {true}};
Native60HeldCounters<1> native60_phase_countup{"826886D0", {0x839528E4}};
REX_EXTERN(__imp__sub_82688388);
REX_HOOK_RAW(sub_82688388) {
  const bool active = native60_phase_countdown.Begin(base);
  __imp__sub_82688388(ctx, base);
  if (active) native60_phase_countdown.End(base);
}
REX_EXTERN(__imp__sub_826885F8);
REX_HOOK_RAW(sub_826885F8) {
  const bool active = native60_phase2_countdown.Begin(base);
  const bool pace_pulse = Native60VolleyScaled(base) &&
                          REX_LOAD_U8(doax2::kReplayPauseFlagAddr) != 1u;
  float step_before = 0.0f;
  float step_pre = 0.0f;
  if (pace_pulse) {
    step_before = Native60LoadFloat(base, doax2::kServePulseStepAddr);
    step_pre = doax2::ComputeServePulsePreStep(step_before);
    REX_STORE_U32(doax2::kServePulseStepAddr, std::bit_cast<uint32_t>(step_pre));
  }
  __imp__sub_826885F8(ctx, base);
  if (pace_pulse) {
    const float step_after = Native60LoadFloat(base, doax2::kServePulseStepAddr);
    const float step_final =
        doax2::ResolveServePulsePostStep(step_before, step_pre, step_after);
    if (step_final != step_after) {
      REX_STORE_U32(doax2::kServePulseStepAddr, std::bit_cast<uint32_t>(step_final));
    }
  }
  if (active) native60_phase2_countdown.End(base);
}
REX_EXTERN(__imp__sub_826886D0);
REX_HOOK_RAW(sub_826886D0) {
  const bool active = native60_phase_countup.Begin(base);
  __imp__sub_826886D0(ctx, base);
  if (active) native60_phase_countup.End(base);
}

// Volleyball phase machine 82687C20 (phase record 839528D8: +4 current,
// +8 requested, handler table 81AE4A10) increments frames-in-phase
// 839525B4 every update; phase handlers compare it with authored 30 Hz
// durations (intro 9.8 s originally, 6.8 s at 60 Hz in log 154).
// 82687B38 advances the match clock 839525C0 the same way.
Native60HeldCounters<1> native60_phase_frames{"82687C20", {0x839525B4}};
Native60HeldCounters<1> native60_match_clock{"82687B38", {0x839525C0}};
REX_EXTERN(__imp__sub_82687C20);
REX_HOOK_RAW(sub_82687C20) {
  Native60MarkMinigameUpdate();
  native60_volley_frame.store(Doax2EngineFrameCount(), std::memory_order_relaxed);
  const bool active = native60_phase_frames.Begin(base);
  const uint32_t phase_before = REX_LOAD_U32(0x839528D8 + 4);
  const uint32_t frames_before = REX_LOAD_U32(0x839525B4);
  __imp__sub_82687C20(ctx, base);
  if (active) native60_phase_frames.End(base);
  if (REXCVAR_GET(doax2_native60_counter_scan) &&
      REX_LOAD_U32(0x839528D8 + 4) != phase_before)
    REXLOG_INFO("DOAX2 native60 volley phase: {} -> {} after_frames={} "
                "match_phase={} engine_frame={}", int32_t(phase_before),
                int32_t(REX_LOAD_U32(0x839528D8 + 4)), int32_t(frames_before),
                REX_LOAD_U8(0x833B745D), Doax2EngineFrameCount());
}
REX_EXTERN(__imp__sub_82687B38);
REX_HOOK_RAW(sub_82687B38) {
  const bool active = native60_match_clock.Begin(base);
  __imp__sub_82687B38(ctx, base);
  if (active) native60_match_clock.End(base);
}

// Spikers start motion 504 late at 60 Hz (hit window at motion frame 23
// opens at ball time 38-39 originally, never before contact at 60 Hz).
// Log every volleyball motion start with its caller and the ball clock.
REX_EXTERN(__imp__sub_8268DAE8);
REX_HOOK_RAW(sub_8268DAE8) {
  const uint32_t state = ctx.r3.u32;
  const uint32_t motion = ctx.r4.u32 & 0xFFFF;
  const uint32_t player = state >= 0x833B8520 && state < 0x833B8520 + 4 * 152
                              ? (state - 0x833B8520) / 152 : 9;
  static uint64_t lines = 0;
  if (REXCVAR_GET(doax2_native60_counter_scan) && motion != 0xFFFF &&
      ++lines <= 6000)
    REXLOG_INFO("DOAX2 native60 motion start: player={} motion={} rate={} "
                "previous={} caller={:08X} ball_t={} planned_T={} "
                "ball_state={} step={} engine_frame={}",
                player, motion, ctx.f1.f64, REX_LOAD_U16(state + 64),
                uint32_t(ctx.lr), Native60LoadFloat(base, kNative60Ball + 7364),
                Native60LoadFloat(base, kNative60Ball + 7388),
                REX_LOAD_U8(kNative60Ball + 7378),
                Native60LoadFloat(base, kNative60GameStep),
                Doax2EngineFrameCount());
  if (player < 4) {
    native60_motion_start_update[player] = Doax2EngineFrameCount();
    native60_queue_target[player] = 0;
  }
  __imp__sub_8268DAE8(ctx, base);
}

// Spike slow motion. 8268B3D8 drives the controller at 83952998 (+1
// active, +2 frame counter, +4 duration, +8 current modifier published to
// the speed modifier 834262A4, +12 per-frame ramp, +16 end value): each
// call publishes +8, then counter++ and +8 += ramp until the duration. At
// 60 Hz the slow motion ramped and ended twice as fast (spikes looked too
// fast). With the base speed scaled, apply half the ramp per call and hold
// the counter on alternate calls so the authored duration is kept.
REX_EXTERN(__imp__sub_8268B3D8);
REX_HOOK_RAW(sub_8268B3D8) {
  constexpr uint32_t kSlowMotion = 0x83952998;
  constexpr uint32_t kSpeedModifier = 0x834262A4;
  Native60NoteFiberContext(base, "8268B3D8 slow motion");
  const bool scaled = float(REXCVAR_GET(doax2_native60_tick_scale)) == 0.5f &&
                      !Native60InScriptFiber(base);
  const uint8_t active_before = REX_LOAD_U8(kSlowMotion + 1);
  const uint16_t counter_before = REX_LOAD_U16(kSlowMotion + 2);
  const float value_before = Native60LoadFloat(base, kSlowMotion + 8);
  const float ramp_before = Native60LoadFloat(base, kSlowMotion + 12);
  __imp__sub_8268B3D8(ctx, base);
  if (!scaled) return;
  static doax2::Native60VolleySlowMoPacer pacer;
  const auto fix = pacer.PostCall(
      active_before, counter_before, value_before, ramp_before,
      REX_LOAD_U8(kSlowMotion + 1), REX_LOAD_U16(kSlowMotion + 2),
      REX_LOAD_U16(kSlowMotion + 4), Native60LoadFloat(base, kSlowMotion + 8),
      Native60LoadFloat(base, kSlowMotion + 12), Native60LoadFloat(base, kSpeedModifier));
  if (!fix) return;
  REX_STORE_U16(kSlowMotion + 2, fix->counter);
  REX_STORE_U32(kSlowMotion + 8, std::bit_cast<uint32_t>(fix->value));
  static uint64_t steps = 0;
  if (++steps <= 4 || steps % 600 == 0)
    REXLOG_INFO("DOAX2 native60 spike slow motion paced: steps={} "
                "counter={} duration={} modifier={}", steps,
                REX_LOAD_U16(kSlowMotion + 2), REX_LOAD_U16(kSlowMotion + 4),
                Native60LoadFloat(base, kSlowMotion + 8));
}

// Volleyball intro: 82689E58 advances intro step counter 839528C8 by one
// per call and 82689D88 ends each girl's step at 75 (150 for type 7), i.e.
// 2.5 s at 30 Hz. Results/final phase 82689370 waits on a 60-frame
// countdown at 8341F984 (decremented per call) and counts 839525BC.
Native60HeldCounters<1> native60_intro_step{"82689E58", {0x839528C8}};
Native60HeldCounters<2> native60_results{"82689370", {0x8341F984, 0x839525BC}, {true, false}};
REX_EXTERN(__imp__sub_82689E58);
REX_HOOK_RAW(sub_82689E58) {
  const bool active = native60_intro_step.Begin(base);
  const uint32_t step_before = REX_LOAD_U32(0x839528CC);
  const uint32_t count_before = REX_LOAD_U32(0x839528C8);
  __imp__sub_82689E58(ctx, base);
  if (active) native60_intro_step.End(base);
  // Diagnostic: log each intro step change with the count it ended at.
  if (REXCVAR_GET(doax2_native60_counter_scan) && step_before >= 0x82000000 &&
      REX_LOAD_U32(0x839528CC) >= 0x82000000 &&
      REX_LOAD_U32(0x839528CC) != step_before)
    REXLOG_INFO("DOAX2 native60 intro step: ended_at={} step_type={} "
                "next_type={} done={} engine_frame={}",
                int32_t(count_before), REX_LOAD_U8(step_before),
                REX_LOAD_U8(REX_LOAD_U32(0x839528CC)), ctx.r3.u32,
                Doax2EngineFrameCount());
}
REX_EXTERN(__imp__sub_82689370);
REX_HOOK_RAW(sub_82689370) {
  const uint32_t step_before = REX_LOAD_U32(0x8395059C);
  const uint32_t countdown_before = REX_LOAD_U32(0x8341F984);
  const bool active = native60_results.Begin(base);
  __imp__sub_82689370(ctx, base);
  if (active) native60_results.End(base);
  if (REXCVAR_GET(doax2_native60_counter_scan) &&
      REX_LOAD_U32(0x8395059C) != step_before)
    REXLOG_INFO("DOAX2 native60 results step: {} -> {} countdown={} "
                "frames={} done={} engine_frame={}",
                int32_t(step_before), int32_t(REX_LOAD_U32(0x8395059C)),
                int32_t(countdown_before), int32_t(REX_LOAD_U32(0x839525BC)),
                ctx.r3.u32, Doax2EngineFrameCount());
}

// Queued-motion probe: wrap every volleyball writer of player +66 and log
// which routine queued which motion, with the ball clock and the player's
// per-update frame counters (83947DB0 block) at that moment.
void ReportNative60Queue(uint8_t* base, const char* fn,
                         const std::array<uint16_t, 4>& before) {
  static uint64_t lines = 0;
  for (uint32_t p = 0; p < 4; ++p) {
    const uint32_t state = 0x833B8520 + p * 152;
    const uint16_t now = REX_LOAD_U16(state + 66);
    if (now == before[p] || now == 0xFFFF || ++lines > 6000) continue;
    REXLOG_INFO("DOAX2 native60 queue: fn={} player={} queued={} "
                "current={} frame={} ball_t={} planned_T={} ball_state={} "
                "state_frames={} motion_frames={} set_timer={} step={} "
                "ai_delay10={} ai_delay12={} ai_blend14={} engine_frame={}",
                fn, p, now, REX_LOAD_U16(state + 64),
                Native60LoadFloat(base, state + 96),
                Native60LoadFloat(base, kNative60Ball + 7364),
                Native60LoadFloat(base, kNative60Ball + 7388),
                REX_LOAD_U8(kNative60Ball + 7378),
                int32_t(REX_LOAD_U32(0x83947DB0 + 12 + 12 * p)),
                REX_LOAD_U16(0x83947DB0 + 18 + 12 * p),
                Native60LoadFloat(base, 0x8394E7FC),
                Native60LoadFloat(base, kNative60GameStep),
                REX_LOAD_U16(0x839525C8 + p * 92 + 10), REX_LOAD_U16(0x839525C8 + p * 92 + 12),
                REX_LOAD_U16(0x839525C8 + p * 92 + 14), Doax2EngineFrameCount());
  }
}
#define DOAX2_NATIVE60_QUEUE_PROBE(name)                                  \
  REX_EXTERN(__imp__##name);                                              \
  REX_HOOK_RAW(name) {                                                    \
    std::array<uint16_t, 4> before{};                                     \
    const bool probe = REXCVAR_GET(doax2_native60_counter_scan);          \
    if (probe)                                                            \
      for (uint32_t p = 0; p < 4; ++p)                                    \
        before[p] = REX_LOAD_U16(0x833B8520 + p * 152 + 66);              \
    __imp__##name(ctx, base);                                             \
    if (probe) ReportNative60Queue(base, #name, before);                  \
  }
DOAX2_NATIVE60_QUEUE_PROBE(sub_82678990)
DOAX2_NATIVE60_QUEUE_PROBE(sub_82679128)
REX_EXTERN(__imp__sub_8267FA40);
REX_HOOK_RAW(sub_8267FA40) {
  std::array<uint16_t, 4> queue_before{};
  const bool probe = REXCVAR_GET(doax2_native60_counter_scan);
  if (probe) {
    for (uint32_t p = 0; p < 4; ++p) {
      queue_before[p] = REX_LOAD_U16(0x833B8520 + p * 152 + 66);
    }
  }
  const uint32_t player = ctx.r3.u32;
  const bool scaled = Native60VolleyScaled(base) && player < 4u;
  static std::array<doax2::Native60PreHoldCounter, 4> wait_hold{};
  bool can_wait = false;
  uint32_t rec_addr = 0;
  doax2::Native60PreHoldPlan plan{};
  if (scaled) {
    rec_addr = doax2::kVolleyDemoAiBaseAddr + player * doax2::kVolleyDemoAiStride;
    const uint32_t script_ptr = REX_LOAD_U32(rec_addr);
    const uint32_t flag = REX_LOAD_U32(rec_addr + doax2::kVolleyDemoAiFlagOffset);
    can_wait = flag == 0u && script_ptr >= 0x82000000u && REX_LOAD_U32(script_ptr) == 0u;
    if (can_wait) {
      const int16_t wait_before =
          int16_t(REX_LOAD_U16(rec_addr + doax2::kVolleyDemoAiWaitOffset));
      plan = wait_hold[player].PrepareDecrement(
          int32_t(wait_before), int32_t(std::numeric_limits<int16_t>::max()));
      if (plan.held) {
        REX_STORE_U16(rec_addr + doax2::kVolleyDemoAiWaitOffset,
                      uint16_t(int16_t(plan.pre_value)));
      }
    }
  }
  __imp__sub_8267FA40(ctx, base);
  if (can_wait) {
    const int16_t wait_after =
        int16_t(REX_LOAD_U16(rec_addr + doax2::kVolleyDemoAiWaitOffset));
    const int32_t wait_final =
        wait_hold[player].CommitDecrement(plan, int32_t(wait_after));
    if (wait_final != int32_t(wait_after)) {
      REX_STORE_U16(rec_addr + doax2::kVolleyDemoAiWaitOffset,
                    uint16_t(int16_t(wait_final)));
    }
  }
  if (probe) ReportNative60Queue(base, "sub_8267FA40", queue_before);
}
REX_EXTERN(__imp__sub_82502880);
REX_HOOK_RAW(sub_82502880) {
  static doax2::ReplayRecordCadence cadence;
  const bool scaled = Native60VolleyScaled(base) && Native60VolleyballActive(base);
  if (!scaled) {
    cadence.Reset();
    __imp__sub_82502880(ctx, base);
    return;
  }
  const uint8_t paused_before = REX_LOAD_U8(doax2::kReplayPauseFlagAddr);
  const uint32_t count_before = REX_LOAD_U32(doax2::kReplayRecordedCountAddr);
  const bool hold = cadence.ShouldHoldRecord(paused_before, count_before);
  if (hold) REX_STORE_U8(doax2::kReplayPauseFlagAddr, 1u);
  __imp__sub_82502880(ctx, base);
  if (hold && REX_LOAD_U8(doax2::kReplayPauseFlagAddr) == 1u) {
    REX_STORE_U8(doax2::kReplayPauseFlagAddr, paused_before);
  }
}
REX_EXTERN(__imp__sub_82502ED8);
REX_HOOK_RAW(sub_82502ED8) {
  const bool scaled = Native60VolleyScaled(base);
  std::optional<doax2::ReplayPlaybackPlan> plan;
  if (scaled) {
    const float speed_before = Native60LoadFloat(base, doax2::kReplaySpeedAddr);
    const float ramp_step = Native60LoadFloat(base, doax2::kReplaySlowMoRampAddr);
    plan = doax2::ComputeReplayPlaybackStep(speed_before, ramp_step);
    if (plan) {
      REX_STORE_U32(doax2::kReplaySpeedAddr, std::bit_cast<uint32_t>(plan->pre_speed));
    }
  }
  __imp__sub_82502ED8(ctx, base);
  if (plan) {
    REX_STORE_U32(doax2::kReplaySpeedAddr, std::bit_cast<uint32_t>(plan->post_speed));
  }
}
REX_EXTERN(__imp__sub_82417358);
REX_HOOK_RAW(sub_82417358) {
  if (Native60VolleyCameraScaled(base)) {
    ctx.f4.f64 = double(doax2::PaceCameraSmoothDivisor(float(ctx.f4.f64)));
    ctx.f5.f64 = double(doax2::PaceCameraSmoothMaxStep(float(ctx.f5.f64)));
  }
  __imp__sub_82417358(ctx, base);
}
REX_EXTERN(__imp__sub_824173E0);
REX_HOOK_RAW(sub_824173E0) {
  if (Native60VolleyCameraScaled(base)) {
    ctx.f4.f64 = double(doax2::PaceCameraSmoothDivisor(float(ctx.f4.f64)));
    ctx.f5.f64 = double(doax2::PaceCameraSmoothMaxStep(float(ctx.f5.f64)));
  }
  __imp__sub_824173E0(ctx, base);
}
REX_EXTERN(__imp__sub_8242F530);
REX_HOOK_RAW(sub_8242F530) {
  const bool scaled = Native60VolleyScaled(base);
  const uint32_t cam_obj = ctx.r3.u32;
  float div68_before = 0.0f;
  float timer72_before = 0.0f;
  float ang88_before = 0.0f;
  if (scaled) {
    div68_before =
        Native60LoadFloat(base, doax2::kCamMode4StateAddr + doax2::kCamMode4DivisorOffset);
    timer72_before =
        Native60LoadFloat(base, doax2::kCamMode4StateAddr + doax2::kCamMode4TimerOffset);
    if (cam_obj != 0u) ang88_before = Native60LoadFloat(base, cam_obj + 88u);
  }
  __imp__sub_8242F530(ctx, base);
  if (!scaled) return;
  const float div68_after =
      Native60LoadFloat(base, doax2::kCamMode4StateAddr + doax2::kCamMode4DivisorOffset);
  if (auto paced68 = doax2::PaceLinearDeltaIfNear(div68_before, div68_after, -0.1f, 0.02f)) {
    REX_STORE_U32(doax2::kCamMode4StateAddr + doax2::kCamMode4DivisorOffset,
                  std::bit_cast<uint32_t>(*paced68));
    if (cam_obj != 0u) {
      const float p300 = Native60LoadFloat(base, cam_obj + 300u);
      if (auto adj = doax2::AdjustDividedCameraParam(p300, div68_after, *paced68)) {
        REX_STORE_U32(cam_obj + 300u, std::bit_cast<uint32_t>(*adj));
      }
    }
  }
  const float timer72_after =
      Native60LoadFloat(base, doax2::kCamMode4StateAddr + doax2::kCamMode4TimerOffset);
  if (auto paced72 = doax2::PaceLinearDeltaIfNear(timer72_before, timer72_after, 1.0f, 0.05f)) {
    REX_STORE_U32(doax2::kCamMode4StateAddr + doax2::kCamMode4TimerOffset,
                  std::bit_cast<uint32_t>(*paced72));
  }
  if (cam_obj != 0u) {
    const float damp_rate = Native60LoadFloat(base, doax2::kCamMode4AngleDampRateAddr);
    const float ang88_after = Native60LoadFloat(base, cam_obj + 88u);
    if (auto paced88 =
            doax2::PaceExponentialDampIfMatched(ang88_before, ang88_after, 1.0f - damp_rate)) {
      REX_STORE_U32(cam_obj + 88u, std::bit_cast<uint32_t>(*paced88));
    }
  }
}
#define DOAX2_NATIVE60_VOLLEY_PHASE_CD(name)                                      \
  REX_EXTERN(__imp__##name);                                                      \
  REX_HOOK_RAW(name) {                                                            \
    static doax2::Native60PostHoldCounter counter;                                \
    const bool scaled = Native60VolleyScaled(base);                               \
    int32_t before = 0;                                                           \
    uint32_t next_before = 0;                                                     \
    if (scaled) {                                                                 \
      before = int32_t(REX_LOAD_U32(doax2::kVolleyPhaseCountdownAddr));           \
      next_before = REX_LOAD_U32(doax2::kVolleyNextPhaseAddr);                    \
    } else {                                                                      \
      counter.Reset();                                                            \
    }                                                                             \
    __imp__##name(ctx, base);                                                     \
    if (!scaled) return;                                                          \
    const int32_t after = int32_t(REX_LOAD_U32(doax2::kVolleyPhaseCountdownAddr));\
    const uint32_t next_after = REX_LOAD_U32(doax2::kVolleyNextPhaseAddr);        \
    const int32_t paced =                                                         \
        doax2::PaceVolleyPhaseCountdown(counter, before, after, next_before, next_after); \
    if (paced != after) {                                                         \
      REX_STORE_U32(doax2::kVolleyPhaseCountdownAddr, uint32_t(paced));           \
    }                                                                             \
  }
DOAX2_NATIVE60_VOLLEY_PHASE_CD(sub_826888F0)
DOAX2_NATIVE60_VOLLEY_PHASE_CD(sub_82688BA0)
DOAX2_NATIVE60_VOLLEY_PHASE_CD(sub_82688DD8)
DOAX2_NATIVE60_VOLLEY_PHASE_CD(sub_826890F0)
#undef DOAX2_NATIVE60_VOLLEY_PHASE_CD
REX_EXTERN(__imp__sub_826F3C90);
REX_HOOK_RAW(sub_826F3C90) {
  static doax2::RumbleCadence cadence;
  const bool scaled = Native60VolleyScaled(base);
  if (!scaled) {
    cadence.Reset();
    __imp__sub_826F3C90(ctx, base);
    return;
  }
  const uint8_t paused = REX_LOAD_U8(doax2::kReplayPauseFlagAddr);
  const bool hold = cadence.ShouldHoldRumble(paused);
  std::array<doax2::RumbleChannelSnapshot, doax2::kRumbleTotalChannels> snap{};
  if (hold) {
    for (uint32_t p = 0; p < doax2::kRumblePlayerCount; ++p) {
      for (uint32_t c = 0; c < doax2::kRumbleChannelsPerPlayer; ++c) {
        const uint32_t idx = p * doax2::kRumbleChannelsPerPlayer + c;
        const uint32_t addr = doax2::kRumbleChannelBaseAddr +
                              p * doax2::kRumblePlayerStride +
                              c * doax2::kRumbleChannelStride;
        snap[idx].script_ptr = REX_LOAD_U32(addr);
        snap[idx].duration = REX_LOAD_U16(addr + 30u);
        snap[idx].left_motor = REX_LOAD_U16(addr + 32u);
        snap[idx].right_motor = REX_LOAD_U16(addr + 34u);
        snap[idx].active = REX_LOAD_U8(addr + 37u);
      }
    }
  }
  __imp__sub_826F3C90(ctx, base);
  if (hold) {
    for (uint32_t p = 0; p < doax2::kRumblePlayerCount; ++p) {
      for (uint32_t c = 0; c < doax2::kRumbleChannelsPerPlayer; ++c) {
        const uint32_t idx = p * doax2::kRumbleChannelsPerPlayer + c;
        if (!doax2::ShouldRestoreRumbleChannel(snap[idx])) continue;
        const uint32_t addr = doax2::kRumbleChannelBaseAddr +
                              p * doax2::kRumblePlayerStride +
                              c * doax2::kRumbleChannelStride;
        REX_STORE_U32(addr, snap[idx].script_ptr);
        REX_STORE_U16(addr + 30u, snap[idx].duration);
        REX_STORE_U16(addr + 32u, snap[idx].left_motor);
        REX_STORE_U16(addr + 34u, snap[idx].right_motor);
        REX_STORE_U8(addr + 37u, snap[idx].active);
      }
    }
  }
}
REX_EXTERN(__imp__sub_8268EE68);
REX_HOOK_RAW(sub_8268EE68) {
  static std::array<doax2::Native60PreHoldCounter, 4> delay_hold{};
  static std::array<doax2::Native60PostHoldCounter, 4> cd_hold{};
  static doax2::VolleyVoiceTauntGuard taunt_guard{};
  const uint32_t player = ctx.r3.u32;
  const bool scaled = Native60VolleyScaled(base) && player < 4u;
  if (!scaled) {
    __imp__sub_8268EE68(ctx, base);
    return;
  }
  const uint32_t state_addr =
      doax2::kVolleyVoiceStateBaseAddr + player * doax2::kVolleyVoiceStateStride;
  const int32_t delay_before =
      int32_t(REX_LOAD_U32(state_addr + doax2::kVolleyVoiceDelayOffset));
  const auto delay_plan = delay_hold[player].PrepareDecrement(delay_before);
  if (delay_plan.held) {
    REX_STORE_U32(state_addr + doax2::kVolleyVoiceDelayOffset,
                  uint32_t(delay_plan.pre_value));
  }
  const int32_t cd_before =
      int32_t(REX_LOAD_U32(state_addr + doax2::kVolleyVoiceCooldownOffset));
  const uint32_t phase_frames = REX_LOAD_U32(doax2::kVolleyPhaseFramesAddr);
  const bool suppress_taunt =
      taunt_guard.ShouldSuppressDuplicateTaunt(player, phase_frames);
  if (suppress_taunt) {
    REX_STORE_U32(doax2::kVolleyPhaseFramesAddr, phase_frames - 1u);
  }
  __imp__sub_8268EE68(ctx, base);
  if (suppress_taunt && REX_LOAD_U32(doax2::kVolleyPhaseFramesAddr) == phase_frames - 1u) {
    REX_STORE_U32(doax2::kVolleyPhaseFramesAddr, phase_frames);
  }
  const int32_t delay_after =
      int32_t(REX_LOAD_U32(state_addr + doax2::kVolleyVoiceDelayOffset));
  const int32_t delay_final = delay_hold[player].CommitDecrement(delay_plan, delay_after);
  if (delay_final != delay_after) {
    REX_STORE_U32(state_addr + doax2::kVolleyVoiceDelayOffset, uint32_t(delay_final));
  }
  const int32_t cd_after =
      int32_t(REX_LOAD_U32(state_addr + doax2::kVolleyVoiceCooldownOffset));
  const int32_t cd_final = cd_hold[player].StepDecrement(cd_before, cd_after);
  if (cd_final != cd_after) {
    REX_STORE_U32(state_addr + doax2::kVolleyVoiceCooldownOffset, uint32_t(cd_final));
  }
}
REX_EXTERN(__imp__sub_8268ABE8);
REX_HOOK_RAW(sub_8268ABE8) {
  static std::array<doax2::Native60PostHoldCounter, doax2::kHudBannerSlotCount> timer_hold{};
  const bool scaled = Native60VolleyScaled(base);
  std::array<int32_t, doax2::kHudBannerSlotCount> timer_before{};
  std::array<float, doax2::kHudBannerSlotCount> alpha_before{};
  if (scaled) {
    for (uint32_t k = 0; k < doax2::kHudBannerSlotCount; ++k) {
      const uint32_t slot = doax2::kHudBannerBaseAddr + k * doax2::kHudBannerStride;
      timer_before[k] = int32_t(REX_LOAD_U32(slot + doax2::kHudBannerTimerOffset));
      alpha_before[k] = Native60LoadFloat(base, slot + doax2::kHudBannerOpacityOffset);
    }
  }
  __imp__sub_8268ABE8(ctx, base);
  if (!scaled) return;
  for (uint32_t k = 0; k < doax2::kHudBannerSlotCount; ++k) {
    const uint32_t slot = doax2::kHudBannerBaseAddr + k * doax2::kHudBannerStride;
    const int32_t timer_after = int32_t(REX_LOAD_U32(slot + doax2::kHudBannerTimerOffset));
    const int32_t timer_final = timer_hold[k].StepDecrement(timer_before[k], timer_after);
    if (timer_final != timer_after) {
      REX_STORE_U32(slot + doax2::kHudBannerTimerOffset, uint32_t(timer_final));
    }
    const float alpha_after = Native60LoadFloat(base, slot + doax2::kHudBannerOpacityOffset);
    const float alpha_final = doax2::PaceHudBannerOpacity(alpha_before[k], alpha_after);
    if (alpha_final != alpha_after) {
      REX_STORE_U32(slot + doax2::kHudBannerOpacityOffset,
                    std::bit_cast<uint32_t>(alpha_final));
    }
  }
}
REX_EXTERN(__imp__sub_826871B8);
REX_HOOK_RAW(sub_826871B8) {
  const bool scaled = Native60VolleyScaled(base) &&
                      REX_LOAD_U8(doax2::kReplayPauseFlagAddr) != 1u;
  if (!scaled) {
    __imp__sub_826871B8(ctx, base);
    return;
  }
  constexpr uint32_t kBall = doax2::kVolleyBallAddr;
  const uint8_t state_before = REX_LOAD_U8(kBall + doax2::kVolleyBallStateOffset);
  const float grav_before = Native60LoadFloat(base, kBall + doax2::kVolleyBallGravOffset);
  const float damp_before = Native60LoadFloat(base, kBall + doax2::kVolleyBallSpinDampOffset);
  std::array<int32_t, 3> rot_before{};
  for (uint32_t i = 0; i < 3u; ++i) {
    rot_before[i] = int32_t(REX_LOAD_U32(kBall + doax2::kVolleyBallRotOffset + i * 4u));
  }
  const float grav_pre = doax2::PaceHalfFloat(grav_before);
  const float damp_pre = doax2::PaceBallSpinDamp(damp_before);
  REX_STORE_U32(kBall + doax2::kVolleyBallGravOffset, std::bit_cast<uint32_t>(grav_pre));
  REX_STORE_U32(kBall + doax2::kVolleyBallSpinDampOffset, std::bit_cast<uint32_t>(damp_pre));
  __imp__sub_826871B8(ctx, base);
  const float grav_after = Native60LoadFloat(base, kBall + doax2::kVolleyBallGravOffset);
  const float grav_final = doax2::RestoreIfUnchanged(grav_before, grav_pre, grav_after);
  if (grav_final != grav_after) {
    REX_STORE_U32(kBall + doax2::kVolleyBallGravOffset, std::bit_cast<uint32_t>(grav_final));
  }
  const float damp_after = Native60LoadFloat(base, kBall + doax2::kVolleyBallSpinDampOffset);
  const float damp_final = doax2::RestoreIfUnchanged(damp_before, damp_pre, damp_after);
  if (damp_final != damp_after) {
    REX_STORE_U32(kBall + doax2::kVolleyBallSpinDampOffset,
                  std::bit_cast<uint32_t>(damp_final));
  }
  if (state_before == 5u) {
    const float vx_after = Native60LoadFloat(base, kBall + doax2::kVolleyBallVelOffset);
    const float vz_after = Native60LoadFloat(base, kBall + doax2::kVolleyBallVelOffset + 8u);
    const float vx_paced = doax2::PaceDeadBallDragXZ(vx_after);
    const float vz_paced = doax2::PaceDeadBallDragXZ(vz_after);
    if (vx_paced != vx_after) {
      REX_STORE_U32(kBall + doax2::kVolleyBallVelOffset, std::bit_cast<uint32_t>(vx_paced));
    }
    if (vz_paced != vz_after) {
      REX_STORE_U32(kBall + doax2::kVolleyBallVelOffset + 8u,
                    std::bit_cast<uint32_t>(vz_paced));
    }
  } else if (state_before == 1u || state_before == 6u) {
    for (uint32_t i = 0; i < 3u; ++i) {
      const int32_t rot_after =
          int32_t(REX_LOAD_U32(kBall + doax2::kVolleyBallRotOffset + i * 4u));
      const int32_t rot_paced = doax2::PaceBallRotHalfStep(rot_before[i], rot_after);
      if (rot_paced != rot_after) {
        REX_STORE_U32(kBall + doax2::kVolleyBallRotOffset + i * 4u, uint32_t(rot_paced));
      }
    }
  }
}
REX_EXTERN(__imp__sub_82681760);
REX_HOOK_RAW(sub_82681760) {
  const bool scaled = Native60VolleyScaled(base) &&
                      REX_LOAD_U8(doax2::kReplayPauseFlagAddr) != 1u;
  if (!scaled) {
    __imp__sub_82681760(ctx, base);
    return;
  }
  constexpr uint32_t kBall = doax2::kVolleyBallAddr;
  const uint8_t pending_before = REX_LOAD_U8(kBall + doax2::kVolleyBallPendingStateOffset);
  const uint8_t state_before = REX_LOAD_U8(kBall + doax2::kVolleyBallStateOffset);
  const float damp_before = Native60LoadFloat(base, kBall + doax2::kVolleyBallSpinDampOffset);
  std::array<int32_t, 3> rot_before{};
  std::array<int32_t, 3> spin_before{};
  for (uint32_t i = 0; i < 3u; ++i) {
    rot_before[i] = int32_t(REX_LOAD_U32(kBall + doax2::kVolleyBallRotOffset + i * 4u));
    spin_before[i] = int32_t(REX_LOAD_U32(kBall + doax2::kVolleyBallSpinOffset + i * 4u));
  }
  const bool steady = pending_before == 255u;
  const bool pre_damp =
      steady && (state_before == 6u || state_before == 7u || state_before == 8u);
  const float damp_pre = pre_damp ? doax2::PaceBallSpinDamp(damp_before) : damp_before;
  if (pre_damp) {
    REX_STORE_U32(kBall + doax2::kVolleyBallSpinDampOffset, std::bit_cast<uint32_t>(damp_pre));
  }
  __imp__sub_82681760(ctx, base);
  if (pre_damp) {
    const float damp_after = Native60LoadFloat(base, kBall + doax2::kVolleyBallSpinDampOffset);
    const float damp_final = doax2::RestoreIfUnchanged(damp_before, damp_pre, damp_after);
    if (damp_final != damp_after) {
      REX_STORE_U32(kBall + doax2::kVolleyBallSpinDampOffset,
                    std::bit_cast<uint32_t>(damp_final));
    }
  }
  if (!steady) return;
  const uint8_t state_after = REX_LOAD_U8(kBall + doax2::kVolleyBallStateOffset);
  if (state_after == 1u || state_after == 2u || state_after == 3u) {
    for (uint32_t i = 0; i < 2u; ++i) {
      const int32_t rot_after =
          int32_t(REX_LOAD_U32(kBall + doax2::kVolleyBallRotOffset + i * 4u));
      const int32_t rot_paced = doax2::PaceBallRotHalfStep(rot_before[i], rot_after);
      if (rot_paced != rot_after) {
        REX_STORE_U32(kBall + doax2::kVolleyBallRotOffset + i * 4u, uint32_t(rot_paced));
      }
    }
  } else if (state_after == 5u) {
    for (uint32_t i = 0; i < 3u; ++i) {
      const int32_t spin_after =
          int32_t(REX_LOAD_U32(kBall + doax2::kVolleyBallSpinOffset + i * 4u));
      const int32_t spin_paced = doax2::PaceBallSpinLinearDecay(spin_before[i], spin_after);
      if (spin_paced != spin_after) {
        REX_STORE_U32(kBall + doax2::kVolleyBallSpinOffset + i * 4u, uint32_t(spin_paced));
      }
      const int32_t rot_after =
          int32_t(REX_LOAD_U32(kBall + doax2::kVolleyBallRotOffset + i * 4u));
      const int32_t rot_paced = doax2::PaceBallRotHalfStep(rot_before[i], rot_after);
      if (rot_paced != rot_after) {
        REX_STORE_U32(kBall + doax2::kVolleyBallRotOffset + i * 4u, uint32_t(rot_paced));
      }
    }
  } else if (state_after == 6u || state_after == 7u || state_after == 8u) {
    for (uint32_t i = 0; i < 3u; ++i) {
      const int32_t rot_after =
          int32_t(REX_LOAD_U32(kBall + doax2::kVolleyBallRotOffset + i * 4u));
      const int32_t rot_paced = doax2::PaceBallRotHalfStep(rot_before[i], rot_after);
      if (rot_paced != rot_after) {
        REX_STORE_U32(kBall + doax2::kVolleyBallRotOffset + i * 4u, uint32_t(rot_paced));
      }
    }
  }
}
REX_EXTERN(__imp__sub_82691088);
REX_HOOK_RAW(sub_82691088) {
  static doax2::VolleyPathPlayback60 path_playback;
  const uint32_t player = ctx.r3.u32;
  const bool scaled = Native60VolleyScaled(base) && player < 4u &&
                      REX_LOAD_U8(doax2::kReplayPauseFlagAddr) != 1u;
  if (!scaled) {
    __imp__sub_82691088(ctx, base);
    return;
  }
  const uint32_t path_addr = doax2::kVolleyPathBaseAddr + player * doax2::kVolleyPathStride;
  const uint32_t pos_addr = doax2::kVolleyPlayerPosBaseAddr +
                            player * doax2::kVolleyPlayerPosStride +
                            doax2::kVolleyPlayerPosOffset;
  const uint8_t active_before = REX_LOAD_U8(path_addr);
  const uint32_t idx_before = REX_LOAD_U32(path_addr + 4u);
  const uint32_t ptr_before = REX_LOAD_U32(path_addr + 8u);
  const std::array<float, 3> pos_before = {
      Native60LoadFloat(base, pos_addr),
      Native60LoadFloat(base, pos_addr + 4u),
      Native60LoadFloat(base, pos_addr + 8u),
  };
  __imp__sub_82691088(ctx, base);
  const uint8_t active_after = REX_LOAD_U8(path_addr);
  const uint32_t idx_after = REX_LOAD_U32(path_addr + 4u);
  const uint32_t ptr_after = REX_LOAD_U32(path_addr + 8u);
  const std::array<float, 3> pos_after = {
      Native60LoadFloat(base, pos_addr),
      Native60LoadFloat(base, pos_addr + 4u),
      Native60LoadFloat(base, pos_addr + 8u),
  };
  const auto res = path_playback.Step(player, active_before, idx_before, ptr_before, pos_before,
                                      active_after, idx_after, ptr_after, pos_after);
  if (res.write_pos) {
    REX_STORE_U32(pos_addr, std::bit_cast<uint32_t>(res.pos[0]));
    REX_STORE_U32(pos_addr + 4u, std::bit_cast<uint32_t>(res.pos[1]));
    REX_STORE_U32(pos_addr + 8u, std::bit_cast<uint32_t>(res.pos[2]));
  }
  if (res.restore_cursor) {
    REX_STORE_U32(path_addr + 4u, res.index);
    REX_STORE_U32(path_addr + 8u, res.ptr);
  }
}
REX_EXTERN(__imp__sub_826914B8);
REX_HOOK_RAW(sub_826914B8) {
  static doax2::Native60PreHoldCounter delay8_hold;
  static doax2::Native60PostHoldCounter count12_hold;
  const bool scaled = Native60VolleyScaled(base);
  const uint32_t player = ctx.r3.u32;
  const uint32_t speaker = REX_LOAD_U32(doax2::kVolleyIntroSpeakerAddr);
  if (!scaled || player != speaker) {
    __imp__sub_826914B8(ctx, base);
    return;
  }
  const int32_t val8_before = int32_t(REX_LOAD_U32(doax2::kVolleyIntroBanterAddr + 8u));
  const auto plan8 = delay8_hold.PrepareDecrement(val8_before);
  if (plan8.held) {
    REX_STORE_U32(doax2::kVolleyIntroBanterAddr + 8u, uint32_t(plan8.pre_value));
  }
  const int32_t val12_before = int32_t(REX_LOAD_U32(doax2::kVolleyIntroBanterAddr + 12u));
  __imp__sub_826914B8(ctx, base);
  const int32_t val8_after = int32_t(REX_LOAD_U32(doax2::kVolleyIntroBanterAddr + 8u));
  const int32_t val8_final = delay8_hold.CommitDecrement(plan8, val8_after);
  if (val8_final != val8_after) {
    REX_STORE_U32(doax2::kVolleyIntroBanterAddr + 8u, uint32_t(val8_final));
  }
  const int32_t val12_after = int32_t(REX_LOAD_U32(doax2::kVolleyIntroBanterAddr + 12u));
  const int32_t val12_final = count12_hold.StepIncrement(val12_before, val12_after);
  if (val12_final != val12_after) {
    REX_STORE_U32(doax2::kVolleyIntroBanterAddr + 12u, uint32_t(val12_final));
  }
}
REX_EXTERN(__imp__sub_82692BD8);
REX_HOOK_RAW(sub_82692BD8) {
  static std::array<doax2::Native60PostHoldCounter, 4> fidget_hold{};
  const uint32_t player = ctx.r3.u32;
  const bool scaled = Native60VolleyScaled(base) && player < 4u;
  if (!scaled) {
    __imp__sub_82692BD8(ctx, base);
    return;
  }
  const uint32_t cd_addr = doax2::kVolleyFidgetBaseAddr + player * doax2::kVolleyFidgetStride +
                           doax2::kVolleyFidgetCooldownOffset;
  const int16_t before = int16_t(REX_LOAD_U16(cd_addr));
  __imp__sub_82692BD8(ctx, base);
  const int16_t after = int16_t(REX_LOAD_U16(cd_addr));
  const int32_t final_val = fidget_hold[player].StepDecrement(int32_t(before), int32_t(after));
  if (final_val != int32_t(after)) {
    REX_STORE_U16(cd_addr, uint16_t(int16_t(final_val)));
  }
}
REX_EXTERN(__imp__sub_826752D0);
REX_HOOK_RAW(sub_826752D0) {
  static std::array<doax2::Native60PostHoldCounter, doax2::kVolleyFootprintSlotCount> fp_hold{};
  const bool scaled = Native60VolleyScaled(base);
  std::array<int32_t, doax2::kVolleyFootprintSlotCount> before{};
  if (scaled) {
    for (uint32_t i = 0; i < doax2::kVolleyFootprintSlotCount; ++i) {
      before[i] = int32_t(REX_LOAD_U32(doax2::kVolleyFootprintBaseAddr + i * 4u));
    }
  }
  __imp__sub_826752D0(ctx, base);
  if (!scaled) return;
  for (uint32_t i = 0; i < doax2::kVolleyFootprintSlotCount; ++i) {
    const uint32_t addr = doax2::kVolleyFootprintBaseAddr + i * 4u;
    const int32_t after = int32_t(REX_LOAD_U32(addr));
    const int32_t final_val = fp_hold[i].StepDecrement(before[i], after);
    if (final_val != after) {
      REX_STORE_U32(addr, uint32_t(final_val));
    }
  }
}
// Serve quality: 8268B890 advances the serve timer 8394E7F0 +12 by the game
// step from the toss and, once the press flag +16 is set, stores the quality
// +11 (thresholds passed, 0-4) that 82682610 turns into the serve's flight
// time (30 Hz log 008: 19 for every press; 60 Hz: 23). Diagnostics: log the
// serve block whenever the timer starts, the flag or the quality changes.
REX_EXTERN(__imp__sub_8268B890);
REX_HOOK_RAW(sub_8268B890) {
  const bool probe = REXCVAR_GET(doax2_native60_counter_scan);
  std::array<uint16_t, 4> before{};
  if (probe)
    for (uint32_t p = 0; p < 4; ++p) before[p] = REX_LOAD_U16(0x833B8520 + p * 152 + 66);
  constexpr uint32_t kServe = 0x8394E7F0;
  const float timer_before = Native60LoadFloat(base, kServe + 12);
  const uint8_t flag_before = REX_LOAD_U8(kServe + 16), quality_before = REX_LOAD_U8(kServe + 11);
  const uint8_t done_before = REX_LOAD_U8(kServe + 17);
  const uint32_t server = ctx.r3.u32 & 0xFF;
  // Serve press delay (60 Hz, default 1.5: user, log 018 - 3 was a notch too
  // lenient; presses ~1.5 early landed on grade 3, which clears). The player's press reaches the serve block
  // (flag +16, set by the serve plan) ~3 timer units earlier than at 30 Hz
  // (logs 013/014: timer 29.5-31.75 -> grades 1-3). At 30 Hz the same presses
  // arrived after the automatic grade (timer >= row +10, ~33.25), which sets
  // the flag itself and grades 4, the perfect serve (log 012). Hide the
  // player's flag from the grading until the timer has run the delay past the
  // press; the game then grades either the delayed press or its own automatic
  // serve, with its own animation timing (log 016: advancing the timer
  // instead sped the serve swing up and one missed). CPU serves untouched.
  static float press_seen_timer = -1.0f;
  if (!flag_before || done_before || timer_before <= 0.0f) press_seen_timer = -1.0f;
  const float press_delay = float(std::clamp(
      double(REXCVAR_GET(doax2_volley_serve_press_delay)), 0.0, 8.0));
  bool hidden = false;
  if (server == 0 && flag_before && !done_before && timer_before > 0.0f && press_delay > 0.0f &&
      float(REXCVAR_GET(doax2_native60_tick_scale)) == 0.5f) {
    if (press_seen_timer < 0.0f) press_seen_timer = timer_before;
    if (timer_before < press_seen_timer + press_delay) {
      REX_STORE_U8(kServe + 16, 0);
      hidden = true;
    }
  }
  __imp__sub_8268B890(ctx, base);
  if (hidden && !REX_LOAD_U8(kServe + 17)) REX_STORE_U8(kServe + 16, 1);
  if (hidden && REX_LOAD_U8(kServe + 17)) {
    static uint64_t auto_count = 0;
    if (++auto_count <= 200)
      REXLOG_INFO("DOAX2 volley serve press delayed into the automatic grade: press at timer {}, "
                  "graded at {} -> quality {}", press_seen_timer, timer_before,
                  REX_LOAD_U8(kServe + 11));
  } else if (server == 0 && flag_before && !done_before && REX_LOAD_U8(kServe + 17) &&
             press_seen_timer >= 0.0f) {
    static uint64_t delayed_count = 0;
    if (++delayed_count <= 200)
      REXLOG_INFO("DOAX2 volley serve press delayed: press at timer {}, graded at {} -> quality {}",
                  press_seen_timer, timer_before, REX_LOAD_U8(kServe + 11));
  }
  if (!probe) return;
  ReportNative60Queue(base, "sub_8268B890", before);
  const float timer = Native60LoadFloat(base, kServe + 12);
  const uint8_t flag = REX_LOAD_U8(kServe + 16), quality = REX_LOAD_U8(kServe + 11);
  if ((timer_before == 0.0f) == (timer == 0.0f) && flag == flag_before && quality == quality_before)
    return;
  static uint64_t lines = 0;
  if (++lines <= 2000)
    REXLOG_INFO("DOAX2 volley serve quality: type={} quality {}->{} press {}->{} done={} timer {}->{} "
                "ball_t={} step={} engine_frame={}",
                REX_LOAD_U8(kServe + 10), quality_before, quality, flag_before, flag,
                REX_LOAD_U8(kServe + 17), timer_before, timer,
                Native60LoadFloat(base, kNative60Ball + 7364),
                Native60LoadFloat(base, kNative60GameStep), Doax2EngineFrameCount());
}
// Serve launch 82682610: flight time = u16 +2 of the 8268EB28(type +10,
// quality +11, server) table entry (30 Hz log 010: 19 every serve, 60 Hz log
// 011: 23). Diagnostics: log the serve block at each launch.
REX_EXTERN(__imp__sub_82682610);
REX_HOOK_RAW(sub_82682610) {
  if (REXCVAR_GET(doax2_native60_counter_scan)) {
    constexpr uint32_t kServe = 0x8394E7F0;
    static uint64_t lines = 0;
    if (++lines <= 500)
      REXLOG_INFO("DOAX2 volley serve launch: type={} quality={} press={} done={} timer={} "
                  "b8={} b9={} server={} ball_t={} step={} engine_frame={}",
                  REX_LOAD_U8(kServe + 10), REX_LOAD_U8(kServe + 11), REX_LOAD_U8(kServe + 16),
                  REX_LOAD_U8(kServe + 17), Native60LoadFloat(base, kServe + 12),
                  REX_LOAD_U8(kServe + 8), REX_LOAD_U8(kServe + 9),
                  REX_LOAD_U8(kNative60Ball + 7381), Native60LoadFloat(base, kNative60Ball + 7364),
                  Native60LoadFloat(base, kNative60GameStep), Doax2EngineFrameCount());
  }
  __imp__sub_82682610(ctx, base);
}
DOAX2_NATIVE60_QUEUE_PROBE(sub_8268BEE8)
DOAX2_NATIVE60_QUEUE_PROBE(sub_8268C198)
DOAX2_NATIVE60_QUEUE_PROBE(sub_8268D9D8)
#undef DOAX2_NATIVE60_QUEUE_PROBE

REX_EXTERN(__imp__sub_82690970);
REX_HOOK_RAW(sub_82690970) {
  Native60WriterProbeScope native60_probe_scope(base, "sub_82690970");
  const uint32_t player = ctx.r3.u32 & 0xFFu;
  const bool scaled = player < 4u &&
                      float(REXCVAR_GET(doax2_native60_tick_scale)) == 0.5f &&
                      !Native60InScriptFiber(base);
  static std::array<doax2::Native60VolleyInterpState, 4> interp_states{};
  if (!scaled) {
    if (player < 4u) interp_states[player].Reset();
    __imp__sub_82690970(ctx, base);
    return;
  }
  const uint32_t state_addr = 0x833B8520u + player * 152u;
  const uint32_t move_addr = 0x83952B10u + player * 72u;
  const uint32_t ai_addr = 0x839525C8u + player * 92u;
  const uint32_t aux_addr = 0x8394E7C0u + player * 12u;
  const uint8_t mode = REX_LOAD_U8(state_addr + 62u);
  const uint8_t active_flag = REX_LOAD_U8(ai_addr + 9u);
  const uint16_t delay12 = REX_LOAD_U16(ai_addr + 12u);
  if ((mode != 2u && mode != 3u) || active_flag != 1u || delay12 == 0u) {
    interp_states[player].Reset();
    __imp__sub_82690970(ctx, base);
    return;
  }
  const float before_px = Native60LoadFloat(base, state_addr + 12u);
  const float before_pz = Native60LoadFloat(base, state_addr + 20u);
  const float before_cx = Native60LoadFloat(base, move_addr + 24u);
  const float before_cz = Native60LoadFloat(base, move_addr + 32u);
  const float before_ax = Native60LoadFloat(base, aux_addr + 0u);
  const float before_az = Native60LoadFloat(base, aux_addr + 8u);
  __imp__sub_82690970(ctx, base);
  const float raw_dx = Native60LoadFloat(base, move_addr + 48u);
  const float raw_dz = Native60LoadFloat(base, move_addr + 56u);
  if (const auto step = interp_states[player].ComputeStep(delay12, raw_dx, raw_dz)) {
    REX_STORE_U32(move_addr + 48u, std::bit_cast<uint32_t>(step->dx));
    REX_STORE_U32(move_addr + 56u, std::bit_cast<uint32_t>(step->dz));
    REX_STORE_U32(move_addr + 24u, std::bit_cast<uint32_t>(before_cx + step->dx));
    REX_STORE_U32(move_addr + 32u, std::bit_cast<uint32_t>(before_cz + step->dz));
    REX_STORE_U32(state_addr + 12u, std::bit_cast<uint32_t>(before_px + step->dx));
    REX_STORE_U32(state_addr + 20u, std::bit_cast<uint32_t>(before_pz + step->dz));
    REX_STORE_U32(aux_addr + 0u, std::bit_cast<uint32_t>(before_ax + step->dx));
    REX_STORE_U32(aux_addr + 8u, std::bit_cast<uint32_t>(before_az + step->dz));
  }
}

REX_EXTERN(__imp__sub_8268D258);
REX_HOOK_RAW(sub_8268D258) {
  std::array<uint16_t, 4> queue_before{};
  const bool probe = REXCVAR_GET(doax2_native60_counter_scan);
  if (probe)
    for (uint32_t p = 0; p < 4u; ++p)
      queue_before[p] = REX_LOAD_U16(0x833B8520u + p * 152u + 66u);
  const uint32_t player = ctx.r3.u32 & 0xFFu;
  const bool scaled = player < 4u &&
                      float(REXCVAR_GET(doax2_native60_tick_scale)) == 0.5f &&
                      !Native60InScriptFiber(base);
  const uint32_t state_addr = 0x833B8520u + player * 152u;
  const uint32_t vel_addr = 0x839529ACu + player * 4u;
  const uint32_t approach_addr = 0x839529D8u + player * 4u;
  const float before_x = scaled ? Native60LoadFloat(base, state_addr + 12u) : 0.0f;
  const float before_z = scaled ? Native60LoadFloat(base, state_addr + 20u) : 0.0f;
  const float before_vel = scaled ? Native60LoadFloat(base, vel_addr) : 0.0f;
  __imp__sub_8268D258(ctx, base);
  if (scaled) {
    const uint8_t post_state74 = REX_LOAD_U8(state_addr + 74u);
    if (post_state74 == 2u || post_state74 == 3u) {
      const float after_x = Native60LoadFloat(base, state_addr + 12u);
      if (const auto fixed_x = doax2::HalfVolleyBlockDelta(before_x, after_x)) {
        REX_STORE_U32(state_addr + 12u, std::bit_cast<uint32_t>(*fixed_x));
      }
      if (post_state74 == 3u) {
        const float after_vel = Native60LoadFloat(base, vel_addr);
        const float damp_30 = Native60LoadFloat(base, 0x82200800u);
        if (const auto paced_vel =
                doax2::PaceVolleyBlockFallDamping(before_vel, after_vel, damp_30)) {
          REX_STORE_U32(vel_addr, std::bit_cast<uint32_t>(*paced_vel));
        }
      }
      const float after_z = Native60LoadFloat(base, state_addr + 20u);
      const float step_30 = Native60LoadFloat(base, 0x821CD6D4u);
      const float limit_pos = Native60LoadFloat(base, 0x820B8E8Cu);
      const float limit_neg = Native60LoadFloat(base, 0x8228BBA8u);
      if (const auto approach = doax2::PaceVolleyBlockNetApproach(
              before_z, after_z, step_30, limit_pos, limit_neg)) {
        REX_STORE_U32(state_addr + 20u, std::bit_cast<uint32_t>(approach->z));
        REX_STORE_U32(approach_addr, approach->active);
      }
    }
  }
  if (probe) ReportNative60Queue(base, "sub_8268D258", queue_before);
}

REX_EXTERN(__imp__sub_8268D840);
REX_HOOK_RAW(sub_8268D840) {
  std::array<uint16_t, 4> queue_before{};
  const bool probe = REXCVAR_GET(doax2_native60_counter_scan);
  if (probe)
    for (uint32_t p = 0; p < 4u; ++p)
      queue_before[p] = REX_LOAD_U16(0x833B8520u + p * 152u + 66u);
  const uint32_t player = ctx.r3.u32 & 0xFFu;
  const bool scaled = player < 4u &&
                      float(REXCVAR_GET(doax2_native60_tick_scale)) == 0.5f &&
                      !Native60InScriptFiber(base);
  static std::array<doax2::Native60VolleyTurnCarry, 4> turn_carries{};
  __imp__sub_8268D840(ctx, base);
  if (scaled) {
    const uint32_t state_addr = 0x833B8520u + player * 152u;
    const uint16_t motion = REX_LOAD_U16(state_addr + 64u);
    if (motion >= 817u && motion <= 837u) {
      const uint32_t move_addr = 0x83952B10u + player * 72u;
      const int32_t full_step = int32_t(REX_LOAD_U32(move_addr + 64u));
      const uint32_t yaw_after = REX_LOAD_U32(state_addr + 24u);
      const uint32_t yaw_fixed = turn_carries[player].ApplyHalfStep(yaw_after, full_step);
      REX_STORE_U32(state_addr + 24u, yaw_fixed);
    } else {
      turn_carries[player].Reset();
    }
  } else if (player < 4u) {
    turn_carries[player].Reset();
  }
  if (probe) ReportNative60Queue(base, "sub_8268D840", queue_before);
}

REX_EXTERN(__imp__sub_8268E658);
REX_HOOK_RAW(sub_8268E658) {
  if (float(REXCVAR_GET(doax2_native60_tick_scale)) == 0.5f && !Native60InScriptFiber(base)) {
    const uint16_t raw_step = uint16_t(ctx.r5.u32 & 0xFFFFu);
    ctx.r5.u64 = doax2::HalfVolleyYawMaxStep(raw_step);
  }
  __imp__sub_8268E658(ctx, base);
}

REX_EXTERN(__imp__sub_82681368);
REX_HOOK_RAW(sub_82681368) {
  const uint32_t player = ctx.r3.u32 & 0xFFu;
  if (player >= 4u || float(REXCVAR_GET(doax2_native60_tick_scale)) != 0.5f ||
      Native60InScriptFiber(base)) {
    __imp__sub_82681368(ctx, base);
    return;
  }
  const uint32_t ring_base = 0x83948890u + player * 200u;
  std::array<doax2::VolleyInputHistoryEntry, 16> entries{};
  for (uint32_t i = 0; i < 16u; ++i) {
    const uint32_t entry_addr = ring_base + i * 12u;
    entries[i] = doax2::VolleyInputHistoryEntry{
        REX_LOAD_U32(entry_addr + 0u),
        REX_LOAD_U32(entry_addr + 4u),
        REX_LOAD_U32(entry_addr + 8u)};
  }
  const uint32_t head_index = REX_LOAD_U32(ring_base + 192u);
  const uint8_t cached_state = REX_LOAD_U8(0x83947DB0u + 8u + player * 12u);
  const uint32_t state_frames = REX_LOAD_U32(0x83947DB0u + 12u + player * 12u);
  const uint8_t cached_side = REX_LOAD_U8(0x83947DB0u + 0u);
  const uint8_t ball_side = REX_LOAD_U8(0x834A393Eu);
  const uint32_t side_frames = REX_LOAD_U32(0x83947DB0u + 4u);
  ctx.r3.u64 = doax2::QueryVolleyPreInput60(
      entries, head_index, cached_state, state_frames,
      cached_side, ball_side, side_frames, uint8_t(player & 1u));
}

REX_EXTERN(__imp__sub_82680C70);
REX_HOOK_RAW(sub_82680C70) {
  const uint32_t player = ctx.r3.u32 & 0xFFu;
  const bool scaled = player < 4u &&
                      float(REXCVAR_GET(doax2_native60_tick_scale)) == 0.5f &&
                      !Native60InScriptFiber(base);
  static std::array<doax2::Native60VolleyHoldTimer, 4> hold_timers{};
  if (!scaled) {
    if (player < 4u) hold_timers[player].Reset();
    __imp__sub_82680C70(ctx, base);
    return;
  }
  const uint32_t req_addr = 0x83948BB0u + player * 24u;
  const bool active_before =
      int32_t(REX_LOAD_U32(req_addr + 0u)) != -1 && REX_LOAD_U32(req_addr + 16u) != 0u;
  const uint32_t count_before = REX_LOAD_U32(req_addr + 20u);
  if (const auto pre = hold_timers[player].PreCall(active_before, count_before)) {
    REX_STORE_U32(req_addr + 20u, *pre);
  }
  __imp__sub_82680C70(ctx, base);
  const bool active_after =
      int32_t(REX_LOAD_U32(req_addr + 0u)) != -1 && REX_LOAD_U32(req_addr + 16u) != 0u;
  hold_timers[player].PostCall(active_after);
}

REX_EXTERN(__imp__sub_82693018);
REX_HOOK_RAW(sub_82693018) {
  const bool scaled = float(REXCVAR_GET(doax2_native60_tick_scale)) == 0.5f &&
                      !Native60InScriptFiber(base);
  static doax2::Native60VolleyDebouncePacer debounce_pacer;
  if (!scaled) {
    debounce_pacer.Reset();
    __imp__sub_82693018(ctx, base);
    return;
  }
  constexpr uint32_t kDebounce = 0x83952DC4u;
  const uint8_t touch_flag = REX_LOAD_U8(kNative60Ball + 7382u);
  const uint8_t touch_player = REX_LOAD_U8(kNative60Ball + 7381u);
  const uint8_t prev_player = REX_LOAD_U8(kDebounce + 0u);
  const uint16_t before = REX_LOAD_U16(kDebounce + 2u);
  const bool touch_processed =
      touch_flag != 0u && !(prev_player == touch_player && before < 3u);
  __imp__sub_82693018(ctx, base);
  const uint16_t after = REX_LOAD_U16(kDebounce + 2u);
  if (const auto fix = debounce_pacer.PostCall(touch_processed, before, after)) {
    REX_STORE_U16(kDebounce + 2u, *fix);
  }
}

REX_EXTERN(__imp__sub_82678BF0);
REX_HOOK_RAW(sub_82678BF0) {
  Native60WriterProbeScope native60_probe_scope(base, "sub_82678BF0");
  const uint32_t player = ctx.r3.u32;
  const bool scaled = player < 4u &&
                      float(REXCVAR_GET(doax2_native60_tick_scale)) == 0.5f &&
                      !Native60InScriptFiber(base);
  static std::array<doax2::Native60VolleyCrouchTimer, 4> crouch_timers{};
  if (!scaled) {
    if (player < 4u) crouch_timers[player].Reset();
    __imp__sub_82678BF0(ctx, base);
    return;
  }
  const uint32_t crouch_addr = 0x839525C8u + player * 92u + 64u;
  const uint32_t state_before = REX_LOAD_U32(crouch_addr + 4u);
  const uint32_t count_before = REX_LOAD_U32(crouch_addr + 8u);
  if (const auto pre = crouch_timers[player].PreCall(state_before, count_before)) {
    REX_STORE_U32(crouch_addr + 8u, *pre);
  }
  __imp__sub_82678BF0(ctx, base);
  const uint32_t state_after = REX_LOAD_U32(crouch_addr + 4u);
  const uint32_t count_after = REX_LOAD_U32(crouch_addr + 8u);
  if (const auto post = crouch_timers[player].PostCall(state_before, state_after, count_after)) {
    REX_STORE_U32(crouch_addr + 8u, *post);
  }
}

// Shared by the AI scheduler states 82679A30, 82679D28 and 826797F0, which
// all tick the same record's countdowns; one cadence per player.
struct Native60AiCountdowns {
  uint32_t player = 4;
  int active_slot = -1;
  uint16_t slot_before = 0;
  bool held_pre_bump = false;
  bool adjust_heading = false;
  uint32_t yaw_before = 0;
  uint32_t target_yaw = 0;
};
inline std::array<std::array<doax2::Native60VolleyAiCountdownSlot, 3>, 4>
    native60_ai_countdown_slots{};

Native60AiCountdowns Native60AiCountdownsBegin(uint8_t* base,
                                               uint32_t player,
                                               doax2::VolleyAiScheduler kind) {
  Native60AiCountdowns state;
  if (player >= 4u || float(REXCVAR_GET(doax2_native60_tick_scale)) != 0.5f)
    return state;
  Native60NoteFiberContext(base, "AI countdowns");
  if (Native60InScriptFiber(base)) return state;
  const uint32_t record = 0x839525C8u + player * 92u;
  const uint32_t plan = 0x83947E78u + player * 56u;
  const uint32_t plan_state = REX_LOAD_U32(plan + 8u);
  const uint16_t d10 = REX_LOAD_U16(record + 10u);
  const uint16_t d12 = REX_LOAD_U16(record + 12u);
  const uint16_t b14 = REX_LOAD_U16(record + 14u);
  const int slot = doax2::SelectVolleyAiActiveSlot(kind, plan_state, d10, d12, b14);
  if (slot < 0) return state;
  const std::array<uint16_t, 3> vals = {d10, d12, b14};
  const uint16_t before = vals[size_t(slot)];
  const auto decision =
      native60_ai_countdown_slots[player][size_t(slot)].PreCall(before, Doax2EngineFrameCount());
  state.player = player;
  state.active_slot = slot;
  state.slot_before = before;
  state.held_pre_bump = decision.hold;
  if (decision.pre_store) {
    REX_STORE_U16(record + 10u + uint32_t(slot) * 2u, *decision.pre_store);
  }
  if (kind == doax2::VolleyAiScheduler::k9A30 && plan_state == 4u && slot == 2) {
    state.adjust_heading = true;
    state.yaw_before = REX_LOAD_U32(0x833B8520u + player * 152u + 24u);
    state.target_yaw = REX_LOAD_U32(plan + 20u);
  }
  return state;
}
void Native60AiCountdownsEnd(uint8_t* base, const Native60AiCountdowns& state,
                             const char* site) {
  if (state.player >= 4u || state.active_slot < 0) return;
  const uint32_t record = 0x839525C8u + state.player * 92u;
  const uint32_t address = record + 10u + uint32_t(state.active_slot) * 2u;
  const uint16_t after = REX_LOAD_U16(address);
  if (const auto fix = native60_ai_countdown_slots[state.player][size_t(state.active_slot)]
                           .PostCall(state.slot_before, after, state.held_pre_bump)) {
    REX_STORE_U16(address, *fix);
  }
  if (state.adjust_heading) {
    const uint32_t paced_yaw = doax2::ComputeVolleyHeadingBlendYaw(
        state.yaw_before, state.target_yaw, state.slot_before, state.held_pre_bump);
    REX_STORE_U32(0x833B8520u + state.player * 152u + 24u, paced_yaw);
  }
  static uint64_t calls = 0;
  if (state.held_pre_bump && (++calls <= 6 || calls % 600 == 0))
    REXLOG_INFO("DOAX2 native60 AI countdown held: site={} player={} "
                "slot={} delay10={} delay12={} blend14={}", site, state.player,
                state.active_slot, REX_LOAD_U16(record + 10u), REX_LOAD_U16(record + 12u),
                REX_LOAD_U16(record + 14u));
}
#define DOAX2_NATIVE60_AI_STATE(name, label, kind)                              \
  REX_EXTERN(__imp__##name);                                                    \
  REX_HOOK_RAW(name) {                                                          \
    const auto countdowns = Native60AiCountdownsBegin(base, ctx.r3.u32, kind);  \
    std::array<uint16_t, 4> before{};                                           \
    const bool probe = REXCVAR_GET(doax2_native60_counter_scan);                \
    if (probe)                                                                  \
      for (uint32_t p = 0; p < 4; ++p)                                          \
        before[p] = REX_LOAD_U16(0x833B8520 + p * 152 + 66);                    \
    __imp__##name(ctx, base);                                                   \
    Native60AiCountdownsEnd(base, countdowns, label);                           \
    if (probe) ReportNative60Queue(base, #name, before);                        \
  }
DOAX2_NATIVE60_AI_STATE(sub_82679D28, "82679D28", doax2::VolleyAiScheduler::k9D28)
DOAX2_NATIVE60_AI_STATE(sub_826797F0, "826797F0", doax2::VolleyAiScheduler::k97F0)
#undef DOAX2_NATIVE60_AI_STATE

// Attack swing timer. 8268CAB0 increments the jump-frames byte 83950595
// (block 8395057C + 25) once per call while the attacker is airborne, and the
// CPU AI (8267D318 -> 8267D66C) queues the swing (546/548/558/560) once it
// reaches the character's delay from 8267EC18. At 60 Hz the swing came ~7-10
// ball units early and CPU spikes missed (logs 172/173). With the base speed
// scaled, hold the increment on alternate calls so it counts 30 Hz frames.
// Human spike input 82680768(player): while the spike is in attack state
// 1/2 (record 839525C8 + p*92 +56) and the spiker is airborne, an A press
// (game bits 0x300) sets +57 and starts swing 546/558/560 at once. 8268CAB0
// then takes the power +59 from the jump frames at that moment (1-5 frames:
// 0, 6-8: 1, 9-11: 2, 12: 3; 13 = automatic swing at 5); higher power is a
// stronger spike (launch speed 0.36 at 0 .. 0.62 at 3). 8268C320/8268D258
// test power 3 and 82685C68 power 4 (A pressed after the automatic swing
// started). Power 3 is the strong spike (user: strong hit, 1000 points), a
// single 30 Hz frame. Power 4 is not the 2000 bonus: 82683184 turns it into a
// steep smash (vy -0.4..-0.8) that hits the net when struck within ~0.6 of it
// (log 007), and the one that cleared paid no bonus. Note presses that started
// the swing so 8268CAB0 can apply doax2_volley_spike_power_leniency.
std::array<bool, 4> native60_spike_pressed{};

// Serve input 82680220(player): once the phase frames 839525B4 pass 2, the
// stick (82680AB8 bits) picks the aim and an A press (0x300) writes the serve
// entry to 838F7E78 + p*56 (+0 entry, +16 aim flags); after 300 frames the
// game serves for the player. Diagnostics: log each serve update where the
// entry changes or A goes down, to find what makes a serve strong.
REX_EXTERN(__imp__sub_82680220);
REX_HOOK_RAW(sub_82680220) {
  const uint32_t player = ctx.r3.u32 & 0xFF;
  if (!REXCVAR_GET(doax2_native60_counter_scan) || player >= 4) {
    __imp__sub_82680220(ctx, base);
    return;
  }
  const uint32_t serve = 0x838F7E78 + player * 56;
  const uint32_t entry_before = REX_LOAD_U32(serve), aim_before = REX_LOAD_U32(serve + 16);
  __imp__sub_82680220(ctx, base);
  static bool last_a = false;
  bool a_held = false;
  if (player == 0)
    if (rex::Runtime* runtime = rex::Runtime::instance())
      if (auto* input = dynamic_cast<rex::input::InputSystem*>(runtime->input_system())) {
        rex::input::X_INPUT_STATE pad{};
        a_held = input->GetState(0, &pad) == 0 && (uint16_t(pad.gamepad.buttons) & 0x1000);
      }
  const bool a_edge = player == 0 && a_held && !last_a;
  if (player == 0) last_a = a_held;
  const uint32_t entry = REX_LOAD_U32(serve), aim = REX_LOAD_U32(serve + 16);
  if (entry == entry_before && aim == aim_before && !a_edge) return;
  const uint32_t state = 0x833B8520 + player * 152;
  static uint64_t lines = 0;
  if (++lines <= 3000)
    REXLOG_INFO("DOAX2 volley serve input: player={} A_press={} entry {:08X}->{:08X} aim {:X}->{:X} "
                "phase_frames={} motion={} queued={} ball_t={} ball_state={} action={} engine_frame={}",
                player, a_edge ? 1 : 0, entry_before, entry, aim_before, aim,
                int32_t(REX_LOAD_U32(0x839525B4)), REX_LOAD_U16(state + 64), REX_LOAD_U16(state + 66),
                Native60LoadFloat(base, kNative60Ball + 7364), REX_LOAD_U8(kNative60Ball + 7378),
                REX_LOAD_U8(kNative60Ball + 7377), Doax2EngineFrameCount());
}
REX_EXTERN(__imp__sub_82680768);
REX_HOOK_RAW(sub_82680768) {
  const uint32_t player = ctx.r3.u32 & 0xFF;
  const uint8_t started_before = player < 4 ? REX_LOAD_U8(0x839525C8 + player * 92 + 57) : 1;
  __imp__sub_82680768(ctx, base);
  if (player < 4 && !started_before && REX_LOAD_U8(0x839525C8 + player * 92 + 57))
    native60_spike_pressed[player] = true;
}

// Rally hit input 82680548(player): an A press (game bits 0x300) or the soft
// group (0xC00, e.g. the 548 lob) picks the touch through 82680BE0 and writes
// a request {0, type, 0, 0, bits, 0} at 83948BB0 + p*24. Diagnostics: log
// each new request with the ball and the player's motion, to time rally
// spikes against the attack approach (471 -> 47x..49x).
REX_EXTERN(__imp__sub_82680548);
REX_HOOK_RAW(sub_82680548) {
  const uint32_t player = ctx.r3.u32 & 0xFF;
  if (!REXCVAR_GET(doax2_native60_counter_scan) || player >= 4) {
    __imp__sub_82680548(ctx, base);
    return;
  }
  const uint32_t request = 0x83948BB0 + player * 24;
  std::array<uint32_t, 6> before{};
  for (uint32_t i = 0; i < 6; ++i) before[i] = REX_LOAD_U32(request + i * 4);
  __imp__sub_82680548(ctx, base);
  bool changed = false;
  for (uint32_t i = 0; i < 6; ++i) changed |= REX_LOAD_U32(request + i * 4) != before[i];
  if (!changed) return;
  const uint32_t state = 0x833B8520 + player * 152;
  static uint64_t lines = 0;
  if (++lines <= 3000)
    REXLOG_INFO("DOAX2 volley rally press: player={} type={} bits={:X} touch={} motion={} queued={} "
                "approach={} ball_t={} planned_T={} ball_state={} action={} engine_frame={}",
                player, REX_LOAD_U32(request + 4), REX_LOAD_U32(request + 16),
                REX_LOAD_U8(0x839528FC + (player & 1) * 16 + 1), REX_LOAD_U16(state + 64),
                REX_LOAD_U16(state + 66), REX_LOAD_U8(state + 74),
                Native60LoadFloat(base, kNative60Ball + 7364),
                Native60LoadFloat(base, kNative60Ball + 7388), REX_LOAD_U8(kNative60Ball + 7378),
                REX_LOAD_U8(kNative60Ball + 7377), Doax2EngineFrameCount());
}

REX_EXTERN(__imp__sub_8268CAB0);
REX_HOOK_RAW(sub_8268CAB0) {
  constexpr uint32_t kJumpFrames = 0x83950595;
  Native60NoteFiberContext(base, "8268CAB0 jump frames");
  const bool scaled = float(REXCVAR_GET(doax2_native60_tick_scale)) == 0.5f &&
                      !Native60InScriptFiber(base);
  const uint8_t jump_before = REX_LOAD_U8(kJumpFrames);
  std::array<uint16_t, 4> before{};
  const bool probe = REXCVAR_GET(doax2_native60_counter_scan);
  if (probe)
    for (uint32_t p = 0; p < 4; ++p)
      before[p] = REX_LOAD_U16(0x833B8520 + p * 152 + 66);
  const uint32_t player = ctx.r3.u32 & 0xFF;
  const uint32_t record = 0x839525C8 + player * 92;
  const uint8_t attack_state_before = player < 4 ? REX_LOAD_U8(record + 56) : 0;
  static doax2::Native60VolleySpikeJumpPacer jump_pacer;
  bool held_increment = false;
  if (scaled && player < 4) {
    const uint8_t approach_before = REX_LOAD_U8(0x833B8520u + player * 152u + 74u);
    const bool will_increment =
        attack_state_before == 2u && (approach_before == 2u || approach_before == 3u);
    if (const auto pre = jump_pacer.PreCall(will_increment, jump_before)) {
      REX_STORE_U8(kJumpFrames, *pre);
      held_increment = true;
    }
  } else if (!scaled) {
    jump_pacer.Reset();
  }
  __imp__sub_8268CAB0(ctx, base);
  if (scaled && player < 4) {
    if (const auto restore =
            jump_pacer.PostCall(REX_LOAD_U8(kJumpFrames), REX_LOAD_U8(record + 56))) {
      REX_STORE_U8(kJumpFrames, *restore);
      held_increment = false;
    }
  }
  if (probe) ReportNative60Queue(base, "sub_8268CAB0", before);
  // Spike leniency: the swing the player started with A has just moved to
  // state 3 with its power from the jump frames; improve it by the cvar.
  if (player < 4 && native60_spike_pressed[player] &&
      REX_LOAD_U8(record + 56) != attack_state_before) {
    native60_spike_pressed[player] = false;
    const int32_t leniency = std::clamp(REXCVAR_GET(doax2_volley_spike_power_leniency), 0, 4);
    const uint8_t power = REX_LOAD_U8(record + 59);
    if (scaled && attack_state_before == 2 && REX_LOAD_U8(record + 56) == 3 && leniency > 0 &&
        power < 3) {
      const uint8_t eased = uint8_t(std::min(3, int32_t(power) + leniency));
      REX_STORE_U8(record + 59, eased);
      static uint64_t eased_count = 0;
      if (++eased_count <= 200)
        REXLOG_INFO("DOAX2 volley spike power eased: player={} power {} -> {} jump_frames={}",
                    player, power, eased, REX_LOAD_U8(kJumpFrames));
    }
  }
  // Smash diagnostics (diagnostic logging): every update a player's attack
  // state machine (record +56) is active, log its timer (+36) against the
  // window limits (+40/+44/+48), swing started (+57), power (+59), the jump
  // counter, approach step (+74), motion, and whether A is held on pad 1.
  if (probe && player < 4) {
    const uint8_t attack_state = REX_LOAD_U8(record + 56);
    if (attack_state != 0 || attack_state_before != 0) {
      bool a_held = false;
      if (rex::Runtime* runtime = rex::Runtime::instance())
        if (auto* input = dynamic_cast<rex::input::InputSystem*>(runtime->input_system())) {
          rex::input::X_INPUT_STATE pad{};
          a_held = input->GetState(0, &pad) == 0 && (uint16_t(pad.gamepad.buttons) & 0x1000);
        }
      const uint32_t state = 0x833B8520 + player * 152;
      static uint64_t lines = 0;
      if (++lines <= 30000)
        REXLOG_INFO("DOAX2 volley smash: player={} state={}->{} timer={:.3f} limits=({:.3f},{:.3f},{:.3f}) "
                    "started={} power={} jump_frames={}->{}{} approach={} motion={} A={} ball_t={} "
                    "engine_frame={}",
                    player, attack_state_before, attack_state, Native60LoadFloat(base, record + 36),
                    Native60LoadFloat(base, record + 40), Native60LoadFloat(base, record + 44),
                    Native60LoadFloat(base, record + 48), REX_LOAD_U8(record + 57),
                    REX_LOAD_U8(record + 59), jump_before, REX_LOAD_U8(kJumpFrames),
                    held_increment ? " (held)" : "", REX_LOAD_U8(state + 74),
                    REX_LOAD_U16(state + 64), a_held ? 1 : 0,
                    Native60LoadFloat(base, kNative60Ball + 7364), Doax2EngineFrameCount());
    }
  }
  // Every A press on pad 1 (once per update, on player 0's call), whatever the
  // state, so presses that start nothing show up too.
  if (probe && player == 0) {
    static bool last_a = false;
    bool a_held = false;
    if (rex::Runtime* runtime = rex::Runtime::instance())
      if (auto* input = dynamic_cast<rex::input::InputSystem*>(runtime->input_system())) {
        rex::input::X_INPUT_STATE pad{};
        a_held = input->GetState(0, &pad) == 0 && (uint16_t(pad.gamepad.buttons) & 0x1000);
      }
    if (a_held && !last_a) {
      static uint64_t presses = 0;
      if (++presses <= 3000) {
        std::string states;
        for (uint32_t p = 0; p < 4; ++p) {
          const uint32_t s = 0x833B8520 + p * 152;
          states += fmt::format(" p{}:attack={} motion={} queued={} approach={}", p,
                                REX_LOAD_U8(0x839525C8 + p * 92 + 56), REX_LOAD_U16(s + 64),
                                REX_LOAD_U16(s + 66), REX_LOAD_U8(s + 74));
        }
        REXLOG_INFO("DOAX2 volley A press: n={} ball_t={} planned_T={} ball_state={} action={}{} "
                    "engine_frame={}",
                    presses, Native60LoadFloat(base, kNative60Ball + 7364),
                    Native60LoadFloat(base, kNative60Ball + 7388), REX_LOAD_U8(kNative60Ball + 7378),
                    REX_LOAD_U8(kNative60Ball + 7377), states, Doax2EngineFrameCount());
      }
    }
    last_a = a_held;
  }
}

// Volleyball AI action scheduler 82679A30(player): the AI record at
// 839525C8 + p*92 holds u16 countdowns +10 (start the planned action from
// 83947E78 + p*56 + 24 at zero, e.g. the spike 14 updates into approach
// 471), +12 (secondary delay) and +14 (heading blend over n updates), each
// decremented once per call. At 60 Hz the spiker jumped at half the
// authored delay (log 167: caller 82679CB4, every set missed). Hold each
// decrement on alternate calls per player; never hold a 1 -> 0 step
// because the action fires on reaching zero.
REX_EXTERN(__imp__sub_82679A30);
REX_HOOK_RAW(sub_82679A30) {
  const auto countdowns =
      Native60AiCountdownsBegin(base, ctx.r3.u32, doax2::VolleyAiScheduler::k9A30);
  __imp__sub_82679A30(ctx, base);
  Native60AiCountdownsEnd(base, countdowns, "82679A30");
}

// Spike trigger probe. The AI queues the spike (504 etc.) through 82678FF0
// exactly once, 13 updates into approach motion 471 at 60 Hz (~14 motion
// frames originally), so the swing happens while the ball is still high.
// Deferring the queue (log 160) failed: the AI never re-issues it and it
// froze other motion changes. Instead dump every candidate per-player field
// when a spike is queued out of 471 to find the per-update trigger.
void DumpNative60SpikeTrigger(uint8_t* base, uint32_t player, uint32_t motion,
                              uint32_t caller) {
  static uint64_t dumps = 0;
  if (++dumps > 120) return;
  struct Block { const char* name; uint32_t address; uint32_t bytes; };
  const std::array<Block, 3> blocks = {{
      {"state", 0x833B8520 + player * 152, 152},
      {"ai", 0x839525C8 + player * 92, 92},
      {"aicount", 0x83947DE8 + player * 16, 16}}};
  const float frames = float(Doax2EngineFrameCount() -
                             native60_motion_start_update[player]);
  for (const auto& block : blocks) {
    std::string words;
    for (uint32_t off = 0; off < block.bytes; off += 2) {
      const uint16_t half = REX_LOAD_U16(block.address + off);
      if (half == 0 || half == 0xFFFF) continue;
      words += fmt::format(" {}:{}", off, half);
    }
    REXLOG_INFO("DOAX2 native60 spike trigger: player={} motion={} "
                "caller={:08X} updates_in_approach={} block={} halves{}",
                player, motion, caller, frames, block.name, words);
  }
}
REX_EXTERN(__imp__sub_82678FF0);
REX_HOOK_RAW(sub_82678FF0) {
  const uint32_t player = ctx.r3.u32;
  const uint32_t motion = ctx.r4.u32 & 0xFFFF;
  if (player < 4 && REXCVAR_GET(doax2_native60_counter_scan) &&
      (REX_LOAD_U16(0x833B8520 + player * 152 + 64) == 471 ||
       REX_LOAD_U16(0x833B8520 + player * 152 + 64) == 542 ||
       REX_LOAD_U16(0x833B8520 + player * 152 + 64) == 543) &&
      motion != 471 && motion != 0xFFFF)
    DumpNative60SpikeTrigger(base, player, motion, uint32_t(ctx.lr));
  std::array<uint16_t, 4> before{};
  const bool probe = REXCVAR_GET(doax2_native60_counter_scan);
  if (probe)
    for (uint32_t p = 0; p < 4; ++p)
      before[p] = REX_LOAD_U16(0x833B8520 + p * 152 + 66);
  __imp__sub_82678FF0(ctx, base);
  if (probe) ReportNative60Queue(base, "sub_82678FF0", before);
}



// Jet-ski race manager 826496A0 increments the intro/race clock 839865CC
// once per call and steps the girls' pre-race intro on fixed frame counts
// (e.g. == 30); the intro lasted 211 updates at both 30 and 60 Hz (logs
// 186/192), i.e. half the time at 60 Hz. Hold it on alternate calls.
Native60HeldCounters<1> native60_jet_clock{"826496A0", {0x839865CC}};
REX_EXTERN(__imp__sub_826496A0);
REX_HOOK_RAW(sub_826496A0) {
  Native60MarkMinigameUpdate();
  native60_jet_frame.store(Doax2EngineFrameCount(), std::memory_order_relaxed);
  const bool active = native60_jet_clock.Begin(base);
  __imp__sub_826496A0(ctx, base);
  if (active) native60_jet_clock.End(base);
}

Native60HeldCounters<4> native60_jet_race_timers{
    "82646CB0", {0x83CA4FD0u, 0x83CA4FD4u, 0x83CA4FD8u, 0x83CA4FDCu}};
REX_EXTERN(__imp__sub_82646CB0);
REX_HOOK_RAW(sub_82646CB0) {
  const bool active = native60_jet_race_timers.Begin(base);
  __imp__sub_82646CB0(ctx, base);
  if (active) native60_jet_race_timers.End(base);
}

// Screen/sequence manager 834BCFE0: 825A0FD8 advances +48 (total frames)
// and +52 (frames in state) by one per update; +52 is compared with the
// state duration (+56) and drives 825A16A0's transition curve. Intro steps
// and fades therefore ran at double speed.
Native60HeldCounters<2> native60_screen_frames{"825A0FD8",
                                               {0x834BD014, 0x834BD010}};
// Title music: the screen manager runs the current screen's update function
// from its descriptor table ([834BCFE0+68] + screen*36, +4); 825A0420 is the
// title menu. Returning to the title (quit, demo end, end of a girl's week)
// must stop the soundtrack so a new playlist starts when the game is entered
// again; the keep-song option ignores the game's own stops, so stop the host
// player when the title screen is entered. Screen changes are logged.
inline uint32_t Native60ScreenUpdateFunction(uint8_t* base) {
  constexpr uint32_t kManager = 0x834BCFE0;
  const int32_t screen = int8_t(REX_LOAD_U8(kManager + 0));
  const uint32_t table = REX_LOAD_U32(kManager + 68);
  if (screen < 0 || !table) return 0;
  return REX_LOAD_U32(table + uint32_t(screen) * 36 + 4);
}
// Title screen entry: 824C0B78 (called through a pointer) runs whenever the
// "Press Start" title appears - after the boot movies, quitting from the
// game, leaving or finishing the idle demo, the end of a girl's week - and
// requests the random title voice. Stop the soundtrack there (the keep-song
// option ignores the game's own stops on the way), so a new playlist starts
// when the game is entered again.
//
// Skipping the boot movies enters the title twice, 14 updates apart; the
// second voice request is dropped by the sound hook above. The entry itself
// must always run: the title code retries it every update until it does, and
// skipping it left the title unfinished so the idle demo movie looped.
REX_EXTERN(__imp__sub_824C0B78);
REX_HOOK_RAW(sub_824C0B78) {
  if (rex::audio::GetTitlePlaylistDiagnostics().playing) {
    rex::audio::StopTitlePlaylist();
    REXLOG_INFO("DOAX2 title screen entered: title music stopped");
  }
  REXLOG_INFO("DOAX2 title screen entered: lr={:08X}", uint32_t(ctx.lr));
  __imp__sub_824C0B78(ctx, base);
}

// The game's music fade-out + stop (82745140, 19 callers). Called from the
// title code (82590000-825A3000: 825A2028, 82591298, 82591DB0) it is the
// return to the title's "Press Start" screen, which the screen manager does
// not track; the stop that ends this fade is honored even with the keep-song
// option, so the song does not carry onto the title. Every call is logged
// with its caller.
REX_EXTERN(__imp__sub_82745140);
REX_HOOK_RAW(sub_82745140) {
  const uint32_t caller = uint32_t(ctx.lr);
  // Quit to the title from the game (log game-exp 002, 22:09:36): 826CE878
  // and 826CDB10 (next to 826CDA50, which runs the screen manager) fade out
  // together, then 824C0608; a scene change fades out from 8265E118 only.
  // Leaving the idle demo (it plays its own one-song playlist, faded in from
  // 8265FE18) fades out from 824C1160 (log game-exp 003, 22:12:22).
  const bool title = (caller >= 0x82590000 && caller < 0x825A3000) || caller == 0x826CE8A4 ||
                     caller == 0x826CDB54 || caller == 0x824C11A4;
  static uint32_t lines = 0;
  if (++lines <= 200) REXLOG_INFO("DOAX2 music fade-out: caller={:08X}{}", caller, title ? " (title)" : "");
  __imp__sub_82745140(ctx, base);
  // Let the game's own stop at the end of this fade go through (runtime
  // cvar; the keep option ignores the scene-change stops otherwise).
  if (title && rex::audio::GetTitlePlaylistDiagnostics().playing &&
      rex::cvar::SetFlagByName("xmp_keep_song_honor_next_stop", "true"))
    REXLOG_INFO("DOAX2 title screen: the music stops after this fade-out");
}
REX_EXTERN(__imp__sub_825A0FD8);
REX_HOOK_RAW(sub_825A0FD8) {
  {
    static uint32_t last_function = ~0u;
    const uint32_t function = Native60ScreenUpdateFunction(base);
    if (function != last_function) {
      static uint32_t lines = 0;
      if (++lines <= 200)
        REXLOG_INFO("DOAX2 screen: {} update={:08X}", int32_t(int8_t(REX_LOAD_U8(0x834BCFE0))), function);
      {
        // GPU Performance Test (vulkan_diag_cycle): run the phases only in game scenes, not on
        // the title screen (0) or the main menu (22), so the menus stay usable.
        const int32_t screen = int32_t(int8_t(REX_LOAD_U8(0x834BCFE0)));
        rex::cvar::SetFlagByName("vulkan_diag_cycle_armed",
                                 (screen != 0 && screen != 22) ? "true" : "false");
      }
      if (function == 0x825A0420 && rex::audio::GetTitlePlaylistDiagnostics().playing) {
        rex::audio::StopTitlePlaylist();
        REXLOG_INFO("DOAX2 title screen: title music stopped");
      }
      last_function = function;
    }
  }
  const bool active = native60_screen_frames.Begin(base);
  const uint32_t state_before = REX_LOAD_U32(0x834BCFE0 + 40);
  const uint32_t frames_before = REX_LOAD_U32(0x834BCFE0 + 52);
  __imp__sub_825A0FD8(ctx, base);
  if (active) native60_screen_frames.End(base);
  if (REXCVAR_GET(doax2_native60_counter_scan) &&
      REX_LOAD_U32(0x834BCFE0 + 40) != state_before)
    REXLOG_INFO("DOAX2 native60 screen state: {} -> {} after_frames={} "
                "duration={} engine_frame={}", int32_t(state_before),
                int32_t(REX_LOAD_U32(0x834BCFE0 + 40)), int32_t(frames_before),
                int32_t(REX_LOAD_U32(0x834BCFE0 + 56)), Doax2EngineFrameCount());
}

// Block touches are a discrete collision test: 82690160 checks each player
// body sphere (826902C0) against the ball and commits action 8 when it
// overlaps while approaching. The original sampled this at 30 Hz, i.e. at
// whole ball times; sampling every 60 Hz update catches grazes the original
// never saw, and opposing blockers touched 9 of 10 sets (logs 146/149/151;
// holding the match frame counters in log 151 did not change this). With
// the base speed scaled, run the test only at the original sample instants.
REX_EXTERN(__imp__sub_82690160);
REX_HOOK_RAW(sub_82690160) {
  static doax2::Native60VolleyBlockTouchGate block_gate;
  if (float(REXCVAR_GET(doax2_native60_tick_scale)) == 0.5f) {
    const float ball_time = Native60LoadFloat(base, kNative60Ball + 7364);
    if (!block_gate.ShouldSample(ball_time)) {
      static uint64_t skipped = 0;
      if (++skipped <= 4 || skipped % 1200 == 0)
        REXLOG_INFO("DOAX2 native60 block test deferred to 30 Hz instant: "
                    "skipped={} ball_t={}", skipped, ball_time);
      return;
    }
  } else {
    block_gate.Reset();
  }
  __imp__sub_82690160(ctx, base);
}

// 82682590(player, action, f1) commits the hitter's action code to ball
// +7376; the ball controller dispatches on it next update. Player state is
// 833B8520 + player * 152 (+64 current motion, +66 queued motion, +62 byte).
REX_EXTERN(__imp__sub_82682590);
REX_HOOK_RAW(sub_82682590) {
  const uint32_t player = ctx.r3.u32, action = ctx.r4.u32;
  const uint32_t state = 0x833B8520 + player * 152;
  const uint8_t pending = REX_LOAD_U8(kNative60Ball + 7376);
  static uint64_t commits = 0;
  const float flight_before = Native60LoadFloat(base, kNative60Ball + 7388);
  const float ball_t_before = Native60LoadFloat(base, kNative60Ball + 7364);
  if (++commits <= 2000)
    REXLOG_INFO("DOAX2 native60 ball commit: n={} player={} action={} "
                "pending_before={} motion={} queued={} arg={} ball_t={} "
                "caller={:08X} step={} plan88={} flight_before={} engine_frame={}",
                commits, player, action, pending,
                REX_LOAD_U16(state + 64), REX_LOAD_U16(state + 66), ctx.f1.f64,
                ball_t_before, uint32_t(ctx.lr), Native60LoadFloat(base, kNative60GameStep),
                player < 4 ? Native60LoadFloat(base, state + 88) : 0.0f, flight_before,
                Doax2EngineFrameCount());
  __imp__sub_82682590(ctx, base);
  // Squeezed set (issue seen at 60 Hz: a set planned at 4.6 frames instead of
  // ~24 because the setter met the pass late and the spiker's approach was
  // already under way; ball shot off). The commit copies the hitter's +88 into
  // the ball's planned flight 7388. When a hit plans a very short flight, dump
  // every player's motion, queue, approach and AI countdowns.
  const float flight = Native60LoadFloat(base, kNative60Ball + 7388);
  if (REXCVAR_GET(doax2_native60_counter_scan) && player < 4 && (action == 3 || action == 4) &&
      flight >= 1.0f && flight < 15.0f) {
    std::string players;
    for (uint32_t p = 0; p < 4; ++p) {
      const uint32_t s = 0x833B8520 + p * 152, ai = 0x839525C8 + p * 92;
      players += fmt::format(" p{}:motion={} queued={} frame={} approach={} plan88={} "
                             "delay10={} delay12={} blend14={} attack={}",
                             p, REX_LOAD_U16(s + 64), REX_LOAD_U16(s + 66),
                             Native60LoadFloat(base, s + 96), REX_LOAD_U8(s + 74),
                             Native60LoadFloat(base, s + 88), REX_LOAD_U16(ai + 10),
                             REX_LOAD_U16(ai + 12), REX_LOAD_U16(ai + 14), REX_LOAD_U8(ai + 56));
    }
    static uint64_t squeezed = 0;
    if (++squeezed <= 100)
      REXLOG_INFO("DOAX2 volley squeezed set: hitter={} action={} flight={} previous_flight={} "
                  "ball_t_at_hit={} ratio={:.3f} step={}{} engine_frame={}",
                  player, action, flight, flight_before, ball_t_before,
                  flight_before > 0 ? ball_t_before / flight_before : 0.0f,
                  Native60LoadFloat(base, kNative60GameStep), players, Doax2EngineFrameCount());
  }
}

REX_EXTERN(__imp__sub_82684B08);
REX_HOOK_RAW(sub_82684B08) {
  ReportNative60BallLaunch(base, "target_T", uint32_t(ctx.lr), float(ctx.f1.f64), ctx);
  __imp__sub_82684B08(ctx, base);
}
REX_EXTERN(__imp__sub_82684C30);
REX_HOOK_RAW(sub_82684C30) {
  ReportNative60BallLaunch(base, "target_speed", uint32_t(ctx.lr), float(ctx.f1.f64), ctx);
  __imp__sub_82684C30(ctx, base);
}
REX_EXTERN(__imp__sub_826836F8);
REX_HOOK_RAW(sub_826836F8) {
  ReportNative60BallLaunch(base, "826836F8", uint32_t(ctx.lr), 0.0f, ctx);
  __imp__sub_826836F8(ctx, base);
}
REX_EXTERN(__imp__sub_82684D80);
REX_HOOK_RAW(sub_82684D80) {
  // Velocity launch (f1..f3); runs every update while the ball is carried,
  // so log only when the caller changes.
  static uint32_t last_caller = 0;
  if (uint32_t(ctx.lr) != last_caller) {
    last_caller = uint32_t(ctx.lr);
    ReportNative60BallLaunch(base, "velocity", uint32_t(ctx.lr), 0.0f, ctx);
  }
  __imp__sub_82684D80(ctx, base);
}
REX_EXTERN(__imp__sub_82424558);
REX_HOOK_RAW(sub_82424558) {
  Native60WriterProbeScope native60_probe_scope(base, "sub_82424558");
  const uint32_t selected = Native60SelectedCameraObject(base);
  const uint32_t object = selected == ctx.r3.u32 ? selected : 0;
  const auto before = SnapshotNative60ObjectCamera(base, object);
  const uint32_t timer_before = object ? REX_LOAD_U32(object + 1944) : 0;
  const uint32_t gate_before = object ? REX_LOAD_U32(object + 1940) : 0;
  {
    Native60UnscaledStep unscaled(base);
    __imp__sub_82424558(ctx, base);
  }
  if (!object) return;
  const auto after = SnapshotNative60ObjectCamera(base, object);
  const uint32_t timer_after = REX_LOAD_U32(object + 1944);
  const uint32_t native_gate_after = REX_LOAD_U32(object + 1940);
  const bool correct = REXCVAR_GET(doax2_native60_mode3_gate_half) &&
                       IsNative60SceneObject(base, object) &&
                       REX_LOAD_U32(object + 3580) == 3;
  if (correct) {
    const auto corrected = doax2::HalfExpectedNativePhaseStep(
        std::bit_cast<float>(gate_before),
        std::bit_cast<float>(native_gate_after), -1.0f);
    if (corrected) {
      REX_STORE_U32(object + 1940, std::bit_cast<uint32_t>(*corrected));
      static thread_local uint64_t corrections = 0;
      ++corrections;
      if (corrections <= 8 || corrections % 120 == 0)
        REXLOG_INFO("DOAX2 native60 mode3 gate correction: calls={} "
                    "object={:08X} before={} native_after={} corrected_after={}; "
                    "original scene update still executed",
                    corrections, object,
                    std::bit_cast<float>(gate_before),
                    std::bit_cast<float>(native_gate_after), *corrected);
    }
  }
  const uint32_t gate_after = REX_LOAD_U32(object + 1940);
  static thread_local uint64_t calls = 0, decrements = 0, source_changes = 0;
  ++calls;
  decrements += std::bit_cast<float>(timer_after) <
                std::bit_cast<float>(timer_before);
  source_changes += before.source != after.source;
  if (calls <= 8 || calls % 120 == 0)
    REXLOG_INFO("DOAX2 native60 mode3 clock: calls={} decrements={} "
                "source_changes={} object={:08X} timer_before={} "
                "timer_after={} gate_before={} gate_after={}; read-only",
                calls, decrements, source_changes, object,
                std::bit_cast<float>(timer_before),
                std::bit_cast<float>(timer_after),
                std::bit_cast<float>(gate_before),
                std::bit_cast<float>(gate_after));
}
DOAX2_NATIVE60_CHILD_PROBE(sub_8252ABB0)
DOAX2_NATIVE60_CHILD_PROBE(sub_8252C068)
REX_EXTERN(__imp__sub_825C19C8);
REX_HOOK_RAW(sub_825C19C8) {
  const auto phase_before = SnapshotNative60Phase(base);
  const auto camera_before = SnapshotNative60Camera(base);
  const uint32_t native60_index_before_sub_825C19C8 = Native60SceneIndex(base);
  __imp__sub_825C19C8(ctx, base);
  Native60SceneIndexCheck(base, "sub_825C19C8", native60_index_before_sub_825C19C8);
  ReportNative60Camera(base, "sub_825C19C8", camera_before, 1);
  ReportNative60PhaseBoundary(base, "sub_825C19C8", phase_before);
}
DOAX2_NATIVE60_CHILD_PROBE(sub_8248D858)
DOAX2_NATIVE60_CHILD_PROBE(sub_82546280)
DOAX2_NATIVE60_CHILD_PROBE(sub_825C1E88)
DOAX2_NATIVE60_CHILD_PROBE(sub_825C2130)
DOAX2_NATIVE60_CHILD_PROBE(sub_8262D0F8)
DOAX2_NATIVE60_CHILD_PROBE(sub_82492000)
DOAX2_NATIVE60_CHILD_PROBE(sub_824894C0)
// Direct children of 825C19C8, which the automatic preview showed encloses
// the recurring manager's +1 phase change. If none accounts for that write,
// inspect this parent's four indirect dispatches next.
DOAX2_NATIVE60_CHILD_PROBE(sub_825C03E0)
DOAX2_NATIVE60_CHILD_PROBE(sub_826713D8)
DOAX2_NATIVE60_CHILD_PROBE(sub_825C2508)
DOAX2_NATIVE60_CHILD_PROBE(sub_827580E0)
DOAX2_NATIVE60_CHILD_PROBE(sub_825C3670)
DOAX2_NATIVE60_CHILD_PROBE(sub_825C32A8)
DOAX2_NATIVE60_CHILD_PROBE(sub_8266FBF8)
DOAX2_NATIVE60_CHILD_PROBE(sub_826696D0)
DOAX2_NATIVE60_CHILD_PROBE(sub_82667130)
DOAX2_NATIVE60_CHILD_PROBE(sub_82667B00)
DOAX2_NATIVE60_CHILD_PROBE(sub_826715F8)
DOAX2_NATIVE60_CHILD_PROBE(sub_825C93C8)
DOAX2_NATIVE60_CHILD_PROBE(sub_825AB408)
DOAX2_NATIVE60_CHILD_PROBE(sub_825C29A0)
DOAX2_NATIVE60_CHILD_PROBE(sub_825AB130)
DOAX2_NATIVE60_CHILD_PROBE(sub_82673698)
DOAX2_NATIVE60_CHILD_PROBE(sub_82538048)
#undef DOAX2_NATIVE60_CHILD_PROBE

REX_EXTERN(__imp__sub_825C27C8);
REX_HOOK_RAW(sub_825C27C8) {
  const auto native60_phase_before = SnapshotNative60Phase(base);
  if (REXCVAR_GET(doax2_native60_eval_probe)) {
    static thread_local uint64_t calls = 0;
    ++calls;
    if (calls == 1 || calls % 512 == 0) {
      // Exact index and table expression from the original function's
      // 825C27F8/825C2804 branch. Observe its two late virtual targets.
      const uint32_t slot = REX_LOAD_U8(0x833B745F);
      const uint32_t mapped = REX_LOAD_U8(0x833B851C + slot);
      const uint32_t index = mapped >= 44 ? slot : mapped * 2 + slot;
      const uint32_t object = REX_LOAD_U32(0x82B82CF8 + index * 4);
      const uint32_t vtable = REX_LOAD_U32(object);
      REXLOG_INFO("DOAX2 native60 825C27C8 dispatch: calls={} slot={} "
                  "mapped={} object={:08X} virtual_56={:08X} virtual_16={:08X}",
                  calls, slot, mapped, object, REX_LOAD_U32(vtable + 56),
                  REX_LOAD_U32(vtable + 16));
    }
  }
  const uint32_t native60_index_before_sub_825C27C8 = Native60SceneIndex(base);
  __imp__sub_825C27C8(ctx, base);
  Native60SceneIndexCheck(base, "sub_825C27C8", native60_index_before_sub_825C27C8);
  ReportNative60PhaseBoundary(base, "sub_825C27C8", native60_phase_before);
}

// 825C27C8 dispatches these as live virtual +16 updates. Unlike the older
// 825B0028 hypothesis, their absolute phase fields match the recurring
// evaluator managers observed in the automatic preview.
REX_EXTERN(__imp__sub_82606B98);
REX_HOOK_RAW(sub_82606B98) {
  constexpr uint32_t phase = 0x82E498AC;
  const uint32_t before = REXCVAR_GET(doax2_native60_phase_half)
      ? REX_LOAD_U32(phase) : 0;
  __imp__sub_82606B98(ctx, base);
  CorrectNative60PhaseField(base, "82606B98", phase, before);
}

REX_EXTERN(__imp__sub_82612778);
REX_HOOK_RAW(sub_82612778) {
  constexpr uint32_t phase_a = 0x82E4E0DC;
  constexpr uint32_t phase_b = 0x82E4E15C;
  const bool correction = REXCVAR_GET(doax2_native60_phase_half);
  const uint32_t before_a = correction ? REX_LOAD_U32(phase_a) : 0;
  const uint32_t before_b = correction ? REX_LOAD_U32(phase_b) : 0;
  __imp__sub_82612778(ctx, base);
  if (correction) {
    CorrectNative60PhaseField(base, "82612778.a", phase_a, before_a);
    CorrectNative60PhaseField(base, "82612778.b", phase_b, before_b);
  }
}

// The title-preview scene switches virtual +16 to 825E6900. Its three
// absolute manager phases are advanced directly from the same shared unit;
// the recurring 82E3AC68 manager is the second of these records.
REX_EXTERN(__imp__sub_825E6900);
REX_HOOK_RAW(sub_825E6900) {
  constexpr uint32_t phases[] = {0x82E3AC04, 0x82E3AC84, 0x82E3ACB8};
  const bool correction = REXCVAR_GET(doax2_native60_phase_half);
  uint32_t before[3]{};
  if (correction)
    for (size_t i = 0; i < 3; ++i) before[i] = REX_LOAD_U32(phases[i]);
  __imp__sub_825E6900(ctx, base);
  if (correction)
    for (size_t i = 0; i < 3; ++i)
      CorrectNative60PhaseField(base, "825E6900", phases[i], before[i]);
}

// These wrappers are observed runtime types. Identify the callback and its
// upload sources without reading shader buffers or interpreting them as bones.
REX_EXTERN(__imp__sub_825B3E10);
REX_EXTERN(__imp__sub_8248A348);
REX_HOOK_RAW(sub_8248A348) {
  const uint32_t slot = ctx.r3.u32;
  if (!REXCVAR_GET(doax2_render_queue_probe) || slot >= 4) {
    __imp__sub_8248A348(ctx, base); return;
  }
  const uint32_t source = 0x833A10D0u + 384u * slot;
  const auto read_float = [&](uint32_t address) {
    return std::bit_cast<float>(REX_LOAD_U32(address));
  };
  doax2::DeformationRecipe host;
  const bool supported = doax2::EvaluateDeformationRecipe(
      read_float(source + 224), read_float(source + 232),
      read_float(source + 4), read_float(source + 116), host);
  __imp__sub_8248A348(ctx, base);
  static thread_local uint64_t checked = 0, skipped = 0, mismatches = 0;
  static thread_local float maximum_error = 0;
  if (!supported) { ++skipped; return; }
  const uint32_t output = 0x833B4330u + 48u * slot;
  bool mismatch = false;
  for (size_t i = 0; i < 4; ++i)
    mismatch |= host.indices[i] != REX_LOAD_U32(output + 4u * i);
  for (size_t i = 0; i < 8; ++i) {
    const float original = read_float(output + 16u + 4u * i);
    const float error = std::abs(original - host.weights[i]);
    mismatch |= !std::isfinite(original) || error > 1e-6f * (1 + std::abs(original));
    if (std::isfinite(error) && error > maximum_error) maximum_error = error;
  }
  ++checked;
  if (mismatch) ++mismatches;
  if (checked == 1 || checked % 120 == 0 || (mismatch && mismatches == 1))
    REXLOG_INFO("DOAX2 deformation recipe: checked {}, skipped {}, mismatches {}, max error {}, slot {}, indices {} {} {} {}; host comparison only, original accumulator and output unchanged",
        checked, skipped, mismatches, maximum_error, slot,
        host.indices[0], host.indices[1], host.indices[2], host.indices[3]);
}
REX_HOOK_RAW(sub_825B3E10) {
  if (!REXCVAR_GET(doax2_render_queue_probe)) { __imp__sub_825B3E10(ctx, base); return; }
  const uint32_t object = ctx.r3.u32;
  // Both fields are consumed unconditionally by the original wrapper.
  const uint32_t callback = REX_LOAD_U32(object + 8);
  const uint32_t payload = REX_LOAD_U32(object + 12);
  shader_input_summary.Observe({0x825B3E10, static_cast<uint32_t>(ctx.lr), callback,
      std::hash<std::thread::id>{}(std::this_thread::get_id()), capture_epoch.load(),
      object, payload, ctx.r4.u32, 0});
  ShaderInputScope scope(callback);
  __imp__sub_825B3E10(ctx, base);
}
REX_EXTERN(__imp__sub_824B5F48);
REX_EXTERN(__imp__sub_824B7130);
REX_HOOK_RAW(sub_824B7130) {
  if (!REXCVAR_GET(doax2_render_queue_probe)) { __imp__sub_824B7130(ctx, base); return; }
  const uint32_t list = ctx.r3.u32, slot = ctx.r4.u32;
  const uint32_t model = ctx.r8.u32, resource = ctx.r6.u32;
  __imp__sub_824B7130(ctx, base);
  // The audited function appends its allocation and stores the tail at list+4.
  const uint32_t object = REX_LOAD_U32(list + 4);
  if (transient_registry.Add(object, slot, model, resource)) ++transient_created;
  else ++transient_rejected;
}
REX_EXTERN(__imp__sub_8275AE18);
REX_HOOK_RAW(sub_8275AE18) {
  // Invalidate before destructors run. This registry is observation-only.
  transient_registry.Retire();
  ++transient_retired;
  __imp__sub_8275AE18(ctx, base);
  // Destructors may themselves allocate temporary nodes.
  transient_registry.Retire();
}
REX_HOOK_RAW(sub_824B5F48) {
  if (!REXCVAR_GET(doax2_render_queue_probe)) { __imp__sub_824B5F48(ctx, base); return; }
  ShaderInputScope scope(0x824B5F48);
  DeformationDrawScope draw_scope;
  const auto* allocation = transient_registry.Find(ctx.r3.u32);
  if (allocation) ++transient_matched;
  else ++transient_missing;
  if (allocation && allocation->slot < 4) {
    // Both the geometry pointer and its layout are consumed by the original.
    const uint32_t geometry = REX_LOAD_U32(ctx.r4.u32 + 12);
    if (geometry && REX_LOAD_U32(geometry + 4) == 7) {
      const uint32_t source = 0x833A10D0u + 384u * allocation->slot;
      const auto read = [&](uint32_t a) { return std::bit_cast<float>(REX_LOAD_U32(a)); };
      auto& packet = deformation_draw;
      packet.object = ctx.r3.u32;
      packet.ticket = allocation->ticket;
      packet.valid = doax2::EvaluateDeformationRecipe(read(source + 224), read(source + 232),
          read(source + 4), read(source + 116), packet.recipe);
      // A reset can publish a default recipe without updating these inputs.
      // Do not pair stale host input with a different live selection table.
      const uint32_t table = 0x833B4330u + 48u * allocation->slot;
      for (size_t i = 0; i < 4; ++i)
        packet.valid &= packet.recipe.indices[i] == REX_LOAD_U32(table + 4u * i);
      packet.valid &= REX_LOAD_U32(packet.object + 16) == allocation->slot;
    }
  }
  if (deformation_draw.valid) ++deformation_draw_prepared;
  else ++deformation_draw_skipped;
  __imp__sub_824B5F48(ctx, base);
}
REX_EXTERN(__imp__sub_826FA7D0);
REX_HOOK_RAW(sub_826FA7D0) {
  if (pass_trace.active) {
    // Key by starting constant, not only by caller: one call site may upload
    // multiple ranges. Retain numeric labels, never dereference the source.
    geometry_input_summary.Observe({0x826FA7D0, static_cast<uint32_t>(ctx.lr), ctx.r4.u32,
        std::hash<std::thread::id>{}(std::this_thread::get_id()), capture_epoch.load(),
        ctx.r6.u32, ctx.r5.u32, ctx.r3.u32, 0});
  }
  if (shader_input_parent) {
    shader_input_summary.Observe({0x826FA7D0, static_cast<uint32_t>(ctx.lr), shader_input_parent,
        std::hash<std::thread::id>{}(std::this_thread::get_id()), capture_epoch.load(),
        ctx.r4.u32, ctx.r6.u32, ctx.r5.u32, 0});
  }
  __imp__sub_826FA7D0(ctx, base);
}
REX_EXTERN(__imp__sub_82703AD0);
REX_HOOK_RAW(sub_82703AD0) {
  if (shader_input_parent == 0x824B5F48) deformation_draw.Bind(ctx.r4.u32, ctx.r5.u32);
  if (pass_trace.active) {
    geometry_input_summary.Observe({0x82703AD0, static_cast<uint32_t>(ctx.lr), ctx.r4.u32,
        std::hash<std::thread::id>{}(std::this_thread::get_id()), capture_epoch.load(),
        ctx.r5.u32, ctx.r3.u32, 0, 0});
  }
  __imp__sub_82703AD0(ctx, base);
}

REX_EXTERN(__imp__sub_8258E778);
REX_HOOK_RAW(sub_8258E778) {
  const auto native60_phase_before = SnapshotNative60Phase(base);
  if (!REXCVAR_GET(doax2_render_queue_probe)) {
    __imp__sub_8258E778(ctx, base);
    ReportNative60PhaseBoundary(base, "sub_8258E778", native60_phase_before);
    return;
  }
  pass_trace.Begin();
  __imp__sub_8258E778(ctx, base);
  ReportNative60PhaseBoundary(base, "sub_8258E778", native60_phase_before);
  pass_trace.End();
  static thread_local uint64_t frames = 0;
  static thread_local bool reported_draws = false;
  ++frames;
  if (frames % 120 == 0 || (!reported_draws && pass_trace.draws)) {
    reported_draws |= pass_trace.draws != 0;
    REXLOG_INFO("DOAX2 pass trace: render call {}, draw calls {}, inline begins {}, boundary calls {}, dropped {}; root-thread CPU sequence only; not GPU completion or replay data",
                frames, pass_trace.draws, pass_trace.inline_draws, pass_trace.count, pass_trace.dropped);
    for (size_t i = 0; i < pass_trace.count; ++i) {
      const auto& e = pass_trace.events[i];
      REXLOG_INFO("DOAX2 pass boundary: order {}, fn {:08X}, caller {:08X}, r3-r10 {:08X} {:08X} {:08X} {:08X} {:08X} {:08X} {:08X} {:08X}, draws before {}, inline before {}",
                  i, e.function, e.caller, e.a0, e.a1, e.a2,
                  e.r6_to_r10[0], e.r6_to_r10[1], e.r6_to_r10[2],
                  e.r6_to_r10[3], e.r6_to_r10[4], e.draws_before, e.inline_before);
    }
  }
}

#define DOAX2_PASS_HOOK(name, address) \
  REX_EXTERN(__imp__##name); \
  REX_HOOK_RAW(name) { \
    RecordPassCall(address, ctx); \
    doax2_d3d_trace::Call(address, ctx, base); \
    const auto d3d_args = doax2_d3d_trace::Args::From(ctx); \
    __imp__##name(ctx, base); \
    doax2_d3d_trace::After(address, d3d_args, ctx, base); \
  }
DOAX2_PASS_HOOK(sub_82703438, 0x82703438)
DOAX2_PASS_HOOK(sub_82703768, 0x82703768)
DOAX2_PASS_HOOK(sub_82708CC0, 0x82708CC0)
#undef DOAX2_PASS_HOOK
// Shadow Quality (launcher): the shadow map pass is sub_8254F378 (binds the
// 1024x1024 shadow target, viewport, light constants) ... caster draws ...
// sub_8254FD08 (resolves the shadow textures); the depth clear is earlier
// (sub_8254F040). Off skips the caster draws: the cleared shadow map reads as
// fully lit.
static thread_local int doax2_shadow_pass_depth = 0;
REX_EXTERN(__imp__sub_8254F378);
REX_HOOK_RAW(sub_8254F378) {
  __imp__sub_8254F378(ctx, base);
  ++doax2_shadow_pass_depth;
}
REX_EXTERN(__imp__sub_8254FD08);
REX_HOOK_RAW(sub_8254FD08) {
  doax2_shadow_pass_depth = 0;
  __imp__sub_8254FD08(ctx, base);
}
// Diagnostics: surface creation (D3D CreateRenderTarget / depth surface).
REX_EXTERN(__imp__sub_826F6CA0);
REX_HOOK_RAW(sub_826F6CA0) {
  const uint32_t caller = static_cast<uint32_t>(ctx.lr);
  const uint32_t a[8] = {ctx.r3.u32, ctx.r4.u32, ctx.r5.u32, ctx.r6.u32,
                         ctx.r7.u32, ctx.r8.u32, ctx.r9.u32, ctx.r10.u32};
  __imp__sub_826F6CA0(ctx, base);
  if (REXCVAR_GET(doax2_surface_log)) {
    REXLOG_INFO("DOAX2 surface create: caller {:08X} r3-r10 {:08X} {:08X} {:08X} {:08X} {:08X} "
                "{:08X} {:08X} {:08X} -> {:08X}",
                caller, a[0], a[1], a[2], a[3], a[4], a[5], a[6], a[7], ctx.r3.u32);
  }
}
REX_EXTERN(__imp__sub_826FA358);
REX_HOOK_RAW(sub_826FA358) {
  if (doax2_shadow_pass_depth && REXCVAR_GET(doax2_shadow_quality) <= 0) {
    return;
  }
  pass_trace.Draw();
  doax2_d3d_trace::Call(doax2_d3d_trace::kDrawIndexed, ctx, base);
  bool supply = false;
  const uint32_t device = ctx.r3.u32;
  std::array<uint32_t, 8> saved{}, replacement{};
  if (shader_input_parent == 0x824B5F48 && static_cast<uint32_t>(ctx.lr) == 0x824B695C) {
    const auto* allocation = transient_registry.Find(deformation_draw.object);
    if (allocation && deformation_draw.Ready(allocation->ticket)) {
      std::array<float, 8> actual;
      for (size_t i = 0; i < 8; ++i) {
        saved[i] = REX_LOAD_U32(device + doax2::DeformationWeightOffset(i));
        actual[i] = std::bit_cast<float>(saved[i]);
        replacement[i] = std::bit_cast<uint32_t>(deformation_draw.recipe.weights[i]);
      }
      ++deformation_draw_checked;
      if (!deformation_draw.Matches(actual)) ++deformation_draw_mismatch;
      else supply = REXCVAR_GET(doax2_host_deformation_test);
    } else ++deformation_draw_incomplete;
  }
  if (supply) {
    for (size_t i = 0; i < 8; ++i) {
      deformation_changed_words += saved[i] != replacement[i];
      REX_STORE_U32(device + doax2::DeformationWeightOffset(i), replacement[i]);
    }
    REX_STORE_U64(device, REX_LOAD_U64(device) | doax2::kDeformationDirtyMask);
    // Restoring values also requires marking them dirty: the preceding draw
    // may have consumed/cleared these flags and later draws may reuse caches.
    const auto restore = [&]() {
      for (size_t i = 0; i < 8; ++i)
        REX_STORE_U32(device + doax2::DeformationWeightOffset(i), saved[i]);
      REX_STORE_U64(device, REX_LOAD_U64(device) | doax2::kDeformationDirtyMask);
    };
    try { __imp__sub_826FA358(ctx, base); }
    catch (...) { restore(); throw; }
    restore();
    ++deformation_draw_supplied;
    return;
  }
  __imp__sub_826FA358(ctx, base);
}

REX_EXTERN(__imp__sub_826F9E58);
REX_HOOK_RAW(sub_826F9E58) {
  pass_trace.InlineDraw();
  doax2_d3d_trace::Call(doax2_d3d_trace::kDrawUP, ctx, base);
  __imp__sub_826F9E58(ctx, base);
}

REX_EXTERN(__imp__sub_825B8AD8);
REX_EXTERN(__imp__sub_825B8810);
REX_HOOK_RAW(sub_825B8AD8) {
  if (!REXCVAR_GET(doax2_render_queue_probe)) {
    __imp__sub_825B8AD8(ctx, base);
    return;
  }
  const uint32_t caller = static_cast<uint32_t>(ctx.lr);
  const uint32_t manager = ctx.r3.u32, a1 = ctx.r4.u32, a2 = ctx.r5.u32;
  const uint32_t parent = capture_parent;
  CaptureParentScope scope(0x825B8AD8);
  hierarchy_packet.Begin(manager);
  __imp__sub_825B8AD8(ctx, base);
  const bool complete = hierarchy_packet.End();
  CaptureEdge(0x825B8AD8, caller, parent, manager, a1, a2, ctx.r3.u32);
  static thread_local uint64_t calls = 0, rejected = 0;
  ++calls;
  if (!complete) ++rejected;
  if (calls == 1 || calls % 120 == 0 || (!complete && rejected == 1)) {
    REXLOG_INFO("DOAX2 hierarchy packet: calls {}, rejected {}, latest manager {:08X}, nodes {}, complete {}; copied submission matrices only; no interpolation or resubmission",
                calls, rejected, manager, hierarchy_packet.size(), complete);
  }
}

REX_HOOK_RAW(sub_825B8810) {
  if (REXCVAR_GET(doax2_render_queue_probe) && hierarchy_packet.active()) {
    const uint32_t node = ctx.r3.u32;
    const uint32_t index = REX_LOAD_U32(node + 40);
    // Exact original target arithmetic and matrix input; no tree pre-walk and
    // no extra virtual calls. Observe each normal recursive invocation once.
    const uint32_t target = ctx.r4.u32 + index * 140u;
    doax2::MatrixBits matrix;
    for (uint32_t i = 0; i < 16; ++i) matrix[i] = REX_LOAD_U32(node + 64 + i * 4);
    hierarchy_packet.Add(node, target, matrix);
  }
  __imp__sub_825B8810(ctx, base);
}

REX_HOOK_RAW(sub_825ABAE0) {
  if (!REXCVAR_GET(doax2_render_queue_probe)) {
    __imp__sub_825ABAE0(ctx, base);
    return;
  }
  const auto check = CaptureInstanceUpload(ctx, base, false);
  __imp__sub_825ABAE0(ctx, base);
  VerifyInstanceUpload(ctx, base, check, false);
}

REX_HOOK_RAW(sub_825AC548) {
  if (!REXCVAR_GET(doax2_render_queue_probe)) {
    __imp__sub_825AC548(ctx, base);
    return;
  }
  const auto check = CaptureInstanceUpload(ctx, base, true);
  __imp__sub_825AC548(ctx, base);
  VerifyInstanceUpload(ctx, base, check, true);
}

REX_HOOK_RAW(sub_8275AAB0) {
  if (REXCVAR_GET(doax2_render_queue_probe)) ObserveInlineMatrices(ctx, base, 2);
  __imp__sub_8275AAB0(ctx, base);
}

REX_HOOK_RAW(sub_8275AB70) {
  if (REXCVAR_GET(doax2_render_queue_probe)) ObserveInlineMatrices(ctx, base, 3);
  __imp__sub_8275AB70(ctx, base);
}

REX_HOOK_RAW(sub_8275A800) {
  if (REXCVAR_GET(doax2_render_queue_probe)) {
    const uint32_t object = ctx.r3.u32;
    ObserveRenderType(ctx, base, object);
    const uint32_t table = REX_LOAD_U32(object);
    const uint32_t getter = REX_LOAD_U32(table + 28);
    uint32_t matrix = 0;
    // These exact leaf getters were disassembled. Other implementations need
    // classification; do not execute a virtual getter an extra time to probe it.
    if (getter == 0x827AB060) matrix = REX_LOAD_U32(object + 12);
    if (getter == 0x8248A848) matrix = object + 32;
    if (matrix) {
      doax2::MatrixBits values;
      for (size_t i = 0; i < values.size(); ++i) values[i] = REX_LOAD_U32(matrix + uint32_t(i * 4));
      render_history.Observe({object, table, matrix, REX_LOAD_U32(object + 8), 2}, values);
    }
  }
  __imp__sub_8275A800(ctx, base);
}

REX_HOOK_RAW(sub_8275BDD0) {
  if (REXCVAR_GET(doax2_render_queue_probe)) {
    const uint32_t object = ctx.r4.u32;
    ObserveRenderType(ctx, base, object);
    const uint32_t table = REX_LOAD_U32(object);
    // Known forwarding methods dereference object+4 as the render delegate.
    // Only inspect the child layout for the exact verified forwarding pair.
    if (REX_LOAD_U32(table + 16) == 0x82470660 &&
        REX_LOAD_U32(table + 20) == 0x8275EF00) {
      const uint32_t child = REX_LOAD_U32(object + 4);
      if (child) ObserveRenderType(ctx, base, child, true);
    }
  }
  __imp__sub_8275BDD0(ctx, base);
}

// Observe exactly the record fields consumed by this dispatcher. Do not read
// payload memory until callback-specific ownership and sizes are established.
// The original function still executes exactly once with its original context.
REX_HOOK_RAW(sub_827571F8) {
  if (REXCVAR_GET(doax2_render_queue_probe)) {
    struct Seen { uint32_t caller; uint32_t callback; };
    static thread_local std::array<Seen, 128> seen{};
    static thread_local size_t seen_count = 0;
    static thread_local uint64_t calls = 0;
    constexpr uint32_t starts[] = {116, 120, 124, 136, 128, 132};
    constexpr uint32_t ends[] = {24, 40, 56, 104, 72, 88};
    const uint32_t queue = ctx.r3.u32;
    const uint32_t caller = static_cast<uint32_t>(ctx.lr);
    // Bound diagnostic cost. All dereferenced fields are also read by the
    // original dispatcher; malformed ranges are skipped by the observer.
    size_t entries = 0;
    size_t enabled = 0;
    for (size_t list = 0; list < 6; ++list) {
      const uint32_t first = REX_LOAD_U32(queue + starts[list]);
      const uint32_t end = REX_LOAD_U32(queue + ends[list]);
      if (end < first || ((first | end) & 3) || end - first > 4096 * 4) continue;
      for (uint32_t at = first; at < end && entries < 4096; at += 4) {
        ++entries;
        const uint32_t record = REX_LOAD_U32(at);
        if (!(REX_LOAD_U16(record + 12) & 1)) continue;
        ++enabled;
        const uint32_t callback = REX_LOAD_U32(record + 4);
        bool known = false;
        for (size_t i = 0; i < seen_count; ++i) {
          known |= seen[i].caller == caller && seen[i].callback == callback;
        }
        if (known || seen_count == seen.size()) continue;
        seen[seen_count++] = {caller, callback};
        REXLOG_INFO("DOAX2 CPU render queue: caller {:08X}, list {}, callback {:08X}, payload {:08X}, record {:08X}; observation only",
                    caller, list, callback, REX_LOAD_U32(record + 8), record);
      }
    }
    if ((++calls % 120) == 0) {
      REXLOG_INFO("DOAX2 CPU render queue: {} dispatcher calls, {} entries / {} enabled in this invocation, {} distinct caller/callback pairs (capacity 128)",
                  calls, entries, enabled, seen_count);
    }
  }
  __imp__sub_827571F8(ctx, base);
}

REX_EXTERN(__imp__sub_8258C910);
REX_EXTERN(__imp__sub_8258E000);
REX_EXTERN(__imp__sub_8258E500);
REX_EXTERN(__imp__sub_8258E0D8);
REX_EXTERN(__imp__sub_8273C140);
REX_EXTERN(__imp__sub_826F90B0);
REX_EXTERN(__imp__sub_82754E68);
REX_EXTERN(__imp__sub_8273BCA0);
REX_EXTERN(__imp__sub_827033A8);
REX_EXTERN(__imp__sub_82704D00);
REX_EXTERN(__imp__sub_82705BC8);
REX_EXTERN(__imp__sub_82705D50);
REX_EXTERN(__imp__sub_82704B40);
REX_EXTERN(__imp__sub_82703B90);
REX_EXTERN(__imp__sub_82710F08);
REX_EXTERN(__imp__sub_827115F8);
REX_EXTERN(__imp__sub_82711270);
REX_EXTERN(__imp__sub_82711D60);
REX_EXTERN(__imp__sub_82704210);
REX_EXTERN(__imp__sub_82704C28);
REX_EXTERN(__imp__sub_8270AA18);
REX_EXTERN(__imp__sub_827008B8);

namespace {

struct StageTiming {
  uint64_t total_us = 0;
  uint64_t max_us = 0;
  uint64_t calls = 0;
};

StageTiming timing_begin_frame;
StageTiming timing_update;
StageTiming timing_render_present;
StageTiming timing_guest_present;
StageTiming timing_present_prepare;
StageTiming timing_present_flush;
StageTiming timing_present_queue;
StageTiming timing_present_swap;
StageTiming timing_swap_flush;
StageTiming timing_swap_buffer;
StageTiming timing_swap_surface;
StageTiming timing_swap_edram;
StageTiming timing_swap_fence;
StageTiming timing_swap_wait;
StageTiming timing_swap_retire;
StageTiming timing_swap_finalize;
uint64_t timing_frames = 0;
bool inside_guest_present = false;
double timing_channel_a_seconds = 0.0;
double timing_channel_b_seconds = 0.0;
double timing_channel_a_rate = 0.0;
double timing_channel_b_rate = 0.0;
uint64_t timing_channel_samples = 0;
double time_probe_channel_a_seconds = 0.0;
double time_probe_channel_b_seconds = 0.0;
double time_probe_channel_a_rate = 0.0;
double time_probe_channel_b_rate = 0.0;
double time_probe_common_delta = 0.0;
float time_probe_common_min = std::numeric_limits<float>::infinity();
float time_probe_common_max = -std::numeric_limits<float>::infinity();
uint64_t time_probe_channel_samples = 0;
uint64_t time_probe_frames = 0;

void RecordStage(StageTiming& timing,
                 std::chrono::steady_clock::time_point start) {
  const uint64_t elapsed_us = static_cast<uint64_t>(
      std::chrono::duration_cast<std::chrono::microseconds>(
          std::chrono::steady_clock::now() - start)
          .count());
  timing.total_us += elapsed_us;
  ++timing.calls;
  if (elapsed_us > timing.max_us) {
    timing.max_us = elapsed_us;
  }
}

void ResetStage(StageTiming& timing) { timing = {}; }

}  // namespace

// Keep the end-of-frame hook for frame-rate telemetry. Earlier diagnostics
// proved that 0x83484F40 is normally zero and is not DOAX2's 30 Hz policy, so
// this hook must not manufacture an additional wait.
REX_HOOK_RAW(sub_8258C910) {
  static uint64_t frame_count = 0;
  static auto rate_window_start = std::chrono::steady_clock::now();
  static uint64_t overlay_window_frames = 0;
  static auto overlay_window_start = rate_window_start;

  doax2_engine_frame_count.fetch_add(1, std::memory_order_relaxed);
  ++overlay_window_frames;
  const auto overlay_now = std::chrono::steady_clock::now();
  const double overlay_elapsed =
      std::chrono::duration<double>(overlay_now - overlay_window_start).count();
  if (overlay_elapsed >= 0.5) {
    doax2_engine_fps.store(double(overlay_window_frames) / overlay_elapsed,
                           std::memory_order_relaxed);
    overlay_window_frames = 0;
    overlay_window_start = overlay_now;
  }

  ++frame_count;
  static uint64_t rate_window_first_frame = 0;
  const auto now = std::chrono::steady_clock::now();
  const double elapsed = std::chrono::duration<double>(now - rate_window_start).count();
  const uint64_t rate_window_frames = frame_count - rate_window_first_frame;
  if (rate_window_frames >= 300 || elapsed >= 5.0) {
    if (elapsed > 0.0) {
      REXLOG_INFO("DOAX2 engine frame rate: {:.1f} FPS ({} frames / {:.2f} s)",
                  rate_window_frames / elapsed, rate_window_frames, elapsed);
    }
    if (REXCVAR_GET(doax2_engine_60fps)) {
      static uint64_t last_faults = 0, last_fault_us = 0;
      const uint64_t faults = rex::runtime::MMIOHandler::watch_fault_count();
      const uint64_t fault_us = rex::runtime::MMIOHandler::watch_fault_microseconds();
      REXLOG_INFO("DOAX2 memory watch faults: {:.1f} per frame, {:.2f} ms per frame",
                  double(faults - last_faults) / double(std::max<uint64_t>(rate_window_frames, 1)),
                  double(fault_us - last_fault_us) / 1000.0 /
                      double(std::max<uint64_t>(rate_window_frames, 1)));
      last_faults = faults;
      last_fault_us = fault_us;
    }
    rate_window_first_frame = frame_count;
    rate_window_start = now;
  }

  Doax2ProbeMusicSetting(base);

  __imp__sub_8258C910(ctx, base);
}

// The vblank-countdown experiment formerly hooked sub_82705B38 here. Runtime
// validation showed that the field is a signed relative semaphore (for
// example, -26 was observed as 4294967270), not a literal frame-count policy.
// More importantly, shortening it runs the entire fixed-step game loop twice
// as often. Keep the guest's original simulation and animation cadence intact;
// the 60 Hz implementation belongs at the renderer boundary.

// Stage telemetry identifies the remaining 30 Hz gate without changing game
// behavior. DOAX2 moves from 60 Hz in menus to 30 Hz in gameplay; measuring
// each top-level stage tells us whether the wait is in timing, simulation, or
// the guest presentation path.
REX_HOOK_RAW(sub_8258E000) {
  const auto start = std::chrono::steady_clock::now();
  __imp__sub_8258E000(ctx, base);
  if (REXCVAR_GET(doax2_engine_60fps)) {
    RecordStage(timing_begin_frame, start);
    // sub_8258E000 publishes two independently sampled timing channels. Keep
    // them observational here until their consumers have been classified.
    timing_channel_a_seconds +=
        std::bit_cast<float>(REX_LOAD_U32(0x834A2C08));
    timing_channel_a_rate +=
        std::bit_cast<float>(REX_LOAD_U32(0x834A2C0C));
    timing_channel_b_rate +=
        std::bit_cast<float>(REX_LOAD_U32(0x834A2C10));
    timing_channel_b_seconds +=
        std::bit_cast<float>(REX_LOAD_U32(0x834A2C14));
    ++timing_channel_samples;
  }
  if (REXCVAR_GET(doax2_time_source_probe)) {
    time_probe_channel_a_seconds += std::bit_cast<float>(REX_LOAD_U32(0x834A2C08));
    time_probe_channel_a_rate += std::bit_cast<float>(REX_LOAD_U32(0x834A2C0C));
    time_probe_channel_b_rate += std::bit_cast<float>(REX_LOAD_U32(0x834A2C10));
    time_probe_channel_b_seconds += std::bit_cast<float>(REX_LOAD_U32(0x834A2C14));
    ++time_probe_channel_samples;
  }
}

REX_HOOK_RAW(sub_8258E500) {
  const auto start = std::chrono::steady_clock::now();
  const auto native60_phase_before = SnapshotNative60Phase(base);
  const bool capture = REXCVAR_GET(doax2_render_queue_probe);
  if (capture) {
    if (capture_epoch.fetch_add(1) == 0)
      REXLOG_INFO("DOAX2 capture v1.3.25 enabled: optional same-phase host deformation consumption; no replay or timestep changes");
    render_history.Begin();
  }
  // 82E2DD44 is a statically initialized 1.0 with 24 static readers and no
  // static writers. Rewrite it before every update so an indirect writer
  // cannot silently restore it; log when the observed value was not ours.
  const float tick_scale = float(REXCVAR_GET(doax2_native60_tick_scale));
  static std::atomic<bool> config_logged{false};
  if (!config_logged.exchange(true))
    REXLOG_INFO("DOAX2 native60 config: engine_60fps={} tick_scale={} "
                "phase_half={} keyframe_half={} scene_timeline_half={} "
                "scene_counters_half={} mode3_gate_half={} "
                "preview_motion_half={} time_source_probe={}",
                REXCVAR_GET(doax2_engine_60fps), tick_scale,
                REXCVAR_GET(doax2_native60_phase_half),
                REXCVAR_GET(doax2_native60_keyframe_half),
                REXCVAR_GET(doax2_native60_scene_timeline_half),
                REXCVAR_GET(doax2_native60_scene_counters_half),
                REXCVAR_GET(doax2_native60_mode3_gate_half),
                REXCVAR_GET(doax2_native60_preview_motion_half),
                REXCVAR_GET(doax2_time_source_probe));
  static std::atomic<bool> options_logged{false};
  if (!options_logged.exchange(true)) {
    std::ifstream cmdline("/proc/self/cmdline", std::ios::binary);
    if (cmdline) {
      std::string options;
      std::string arg;
      bool first = true;
      while (std::getline(cmdline, arg, '\0')) {
        if (!first && !arg.empty() &&
            arg.find("_root=") == std::string::npos &&
            !arg.starts_with("--keybind_")) {
          options += arg;
          options += ' ';
        }
        first = false;
      }
      REXLOG_INFO("DOAX2 launch options: {}", options);
    }
  }
  const uint32_t native60_index_before_sub_8258E500 = Native60SceneIndex(base);
  __imp__sub_8258E500(ctx, base);
  Native60SceneIndexCheck(base, "sub_8258E500", native60_index_before_sub_8258E500);
  ReportNative60GameStep(base);
  ReportNative60PhaseBoundary(base, "sub_8258E500", native60_phase_before);
  if (capture) {
    const auto stats = render_history.End();
    static thread_local uint64_t frames = 0;
    if ((++frames % 120) == 0) {
      REXLOG_INFO("DOAX2 transform history v2: root frame {}, unique {}, repeated {}, ambiguous {}, dropped {}, adjacent address-tuples {}, changed {}; complete {}; observational only, lifetime identity unproven",
                  frames, stats.unique, stats.repeated, stats.ambiguous,
                  stats.dropped, stats.adjacent, stats.changed, stats.complete);
      ReportCapture();
    }
  }
  if (REXCVAR_GET(doax2_engine_60fps)) {
    RecordStage(timing_update, start);
  }
  if (REXCVAR_GET(doax2_time_source_probe)) {
    const float common_delta = std::bit_cast<float>(REX_LOAD_U32(0x82E2DD44));
    if (std::isfinite(common_delta)) {
      time_probe_common_delta += common_delta;
      time_probe_common_min = std::min(time_probe_common_min, common_delta);
      time_probe_common_max = std::max(time_probe_common_max, common_delta);
    }
    if ((++time_probe_frames % 120) == 0) {
      auto take = [](TimeProbeSite site) {
        return time_probe_calls[size_t(site)].exchange(0, std::memory_order_relaxed);
      };
      const uint64_t animation = take(TimeProbeSite::kAnimationKeyframe);
      const uint64_t procedural = take(TimeProbeSite::kProceduralPhase);
      const uint64_t camera_scene = take(TimeProbeSite::kCameraSceneTransform);
      const uint64_t effects = take(TimeProbeSite::kEffectOscillator);
      const uint64_t spring = take(TimeProbeSite::kSpringPhysics);
      const uint64_t gameplay = take(TimeProbeSite::kGameplayCountdowns);
      const uint64_t camera_publish = take(TimeProbeSite::kCameraPublish);
      const double samples = double(std::max<uint64_t>(time_probe_channel_samples, 1));
      REXLOG_INFO(
          "DOAX2 time-source census: frames 120, common unit 82E2DD44 avg/min/max {:.6f}/{:.6f}/{:.6f}; timing A value/rate {:.6f}/{:.2f}Hz, B value/rate {:.6f}/{:.2f}Hz; value units unresolved, observation only",
          time_probe_common_delta / 120.0, time_probe_common_min,
          time_probe_common_max, time_probe_channel_a_seconds / samples,
          time_probe_channel_a_rate / samples,
          time_probe_channel_b_seconds / samples,
          time_probe_channel_b_rate / samples);
      REXLOG_INFO(
          "DOAX2 time-source consumers: common_delta animation_keyframe(825A4550)={} procedural_phase(825B0028)={} camera_scene_candidate(825E04C8)={} effect_oscillator(82605298)={}; independent_fixed_step spring(825B7C08)={} gameplay_countdowns(8265E7B8)={}; camera_publish(82740E08)={}",
          animation, procedural, camera_scene, effects, spring, gameplay,
          camera_publish);
      time_probe_channel_a_seconds = time_probe_channel_b_seconds = 0.0;
      time_probe_channel_a_rate = time_probe_channel_b_rate = 0.0;
      time_probe_common_delta = 0.0;
      time_probe_common_min = std::numeric_limits<float>::infinity();
      time_probe_common_max = -std::numeric_limits<float>::infinity();
      time_probe_channel_samples = 0;
    }
  }
}

REX_HOOK_RAW(sub_8273C140) {
  const auto start = std::chrono::steady_clock::now();
  inside_guest_present = REXCVAR_GET(doax2_engine_60fps);
  __imp__sub_8273C140(ctx, base);
  inside_guest_present = false;
  if (REXCVAR_GET(doax2_engine_60fps)) {
    RecordStage(timing_guest_present, start);
  }
}

REX_HOOK_RAW(sub_8258E0D8) {
  const auto start = std::chrono::steady_clock::now();
  const uint32_t capture_caller = static_cast<uint32_t>(ctx.lr);
  __imp__sub_8258E0D8(ctx, base);
  if (REXCVAR_GET(doax2_native60_counter_scan)) {
    // Frame pacing histogram: wall time between guest presents.
    static auto last = std::chrono::steady_clock::now();
    static std::array<uint32_t, 6> buckets{};
    static uint32_t frames = 0;
    static double worst = 0;
    const auto now = std::chrono::steady_clock::now();
    const double ms = std::chrono::duration<double, std::milli>(now - last).count();
    last = now;
    const size_t bucket = ms < 12 ? 0 : ms < 15.5 ? 1 : ms < 18 ? 2 :
                          ms < 25 ? 3 : ms < 40 ? 4 : 5;
    ++buckets[bucket];
    worst = std::max(worst, ms);
    if (++frames == 300) {
      REXLOG_INFO("DOAX2 native60 frame pacing: <12ms={} 12-15.5={} "
                  "15.5-18={} 18-25={} 25-40={} >40={} worst={:.1f}ms",
                  buckets[0], buckets[1], buckets[2], buckets[3], buckets[4],
                  buckets[5], worst);
      buckets = {};
      frames = 0;
      worst = 0;
    }
  }
  if (REXCVAR_GET(doax2_render_queue_probe))
    CaptureEdge(0x8258E0D8, capture_caller, capture_parent, 0, 0, 0, 0);
  if (!REXCVAR_GET(doax2_engine_60fps)) {
    return;
  }

  RecordStage(timing_render_present, start);
  ++timing_frames;
  static uint64_t timing_window_first_frame = 0;
  static auto timing_window_start = std::chrono::steady_clock::now();
  const auto timing_now = std::chrono::steady_clock::now();
  const uint64_t timing_window_frames = timing_frames - timing_window_first_frame;
  if (timing_window_frames < 300 && timing_now - timing_window_start < std::chrono::seconds(5)) {
    return;
  }
  timing_window_first_frame = timing_frames;
  timing_window_start = timing_now;

  const double kWindowFrames = double(timing_window_frames);
  REXLOG_INFO(
      "DOAX2 frame stages (avg/max ms): timing {:.2f}/{:.2f}, update "
      "{:.2f}/{:.2f}, render+present {:.2f}/{:.2f}, guest present "
      "{:.2f}/{:.2f}",
      timing_begin_frame.total_us / (1000.0 * kWindowFrames),
      timing_begin_frame.max_us / 1000.0,
      timing_update.total_us / (1000.0 * kWindowFrames),
      timing_update.max_us / 1000.0,
      timing_render_present.total_us / (1000.0 * kWindowFrames),
      timing_render_present.max_us / 1000.0,
      timing_guest_present.total_us / (1000.0 * kWindowFrames),
      timing_guest_present.max_us / 1000.0);
  if (timing_channel_samples) {
    REXLOG_INFO(
        "DOAX2 engine timing channels (average): A {:.6f} s / {:.2f} Hz, "
        "B {:.6f} s / {:.2f} Hz ({} samples)",
        timing_channel_a_seconds / timing_channel_samples,
        timing_channel_a_rate / timing_channel_samples,
        timing_channel_b_seconds / timing_channel_samples,
        timing_channel_b_rate / timing_channel_samples,
        timing_channel_samples);
  }
  REXLOG_INFO(
      "DOAX2 guest-present internals (total/frame ms, max ms, calls): prepare "
      "{:.2f}/{:.2f}/{}, flush {:.2f}/{:.2f}/{}, queue {:.2f}/{:.2f}/{}, "
      "swap {:.2f}/{:.2f}/{}",
      timing_present_prepare.total_us / (1000.0 * kWindowFrames),
      timing_present_prepare.max_us / 1000.0, timing_present_prepare.calls,
      timing_present_flush.total_us / (1000.0 * kWindowFrames),
      timing_present_flush.max_us / 1000.0, timing_present_flush.calls,
      timing_present_queue.total_us / (1000.0 * kWindowFrames),
      timing_present_queue.max_us / 1000.0, timing_present_queue.calls,
      timing_present_swap.total_us / (1000.0 * kWindowFrames),
      timing_present_swap.max_us / 1000.0, timing_present_swap.calls);
  REXLOG_INFO(
      "DOAX2 swap internals A (total/frame ms, max ms, calls): flush "
      "{:.2f}/{:.2f}/{}, buffer {:.2f}/{:.2f}/{}, surface "
      "{:.2f}/{:.2f}/{}, edram {:.2f}/{:.2f}/{}",
      timing_swap_flush.total_us / (1000.0 * kWindowFrames),
      timing_swap_flush.max_us / 1000.0, timing_swap_flush.calls,
      timing_swap_buffer.total_us / (1000.0 * kWindowFrames),
      timing_swap_buffer.max_us / 1000.0, timing_swap_buffer.calls,
      timing_swap_surface.total_us / (1000.0 * kWindowFrames),
      timing_swap_surface.max_us / 1000.0, timing_swap_surface.calls,
      timing_swap_edram.total_us / (1000.0 * kWindowFrames),
      timing_swap_edram.max_us / 1000.0, timing_swap_edram.calls);
  REXLOG_INFO(
      "DOAX2 swap internals B (total/frame ms, max ms, calls): fence "
      "{:.2f}/{:.2f}/{}, wait {:.2f}/{:.2f}/{}, retire "
      "{:.2f}/{:.2f}/{}, finalize {:.2f}/{:.2f}/{}",
      timing_swap_fence.total_us / (1000.0 * kWindowFrames),
      timing_swap_fence.max_us / 1000.0, timing_swap_fence.calls,
      timing_swap_wait.total_us / (1000.0 * kWindowFrames),
      timing_swap_wait.max_us / 1000.0, timing_swap_wait.calls,
      timing_swap_retire.total_us / (1000.0 * kWindowFrames),
      timing_swap_retire.max_us / 1000.0, timing_swap_retire.calls,
      timing_swap_finalize.total_us / (1000.0 * kWindowFrames),
      timing_swap_finalize.max_us / 1000.0, timing_swap_finalize.calls);

  ResetStage(timing_begin_frame);
  ResetStage(timing_update);
  ResetStage(timing_render_present);
  ResetStage(timing_guest_present);
  ResetStage(timing_present_prepare);
  ResetStage(timing_present_flush);
  ResetStage(timing_present_queue);
  ResetStage(timing_present_swap);
  ResetStage(timing_swap_flush);
  ResetStage(timing_swap_buffer);
  ResetStage(timing_swap_surface);
  ResetStage(timing_swap_edram);
  ResetStage(timing_swap_fence);
  ResetStage(timing_swap_wait);
  ResetStage(timing_swap_retire);
  ResetStage(timing_swap_finalize);
  timing_channel_a_seconds = 0.0;
  timing_channel_b_seconds = 0.0;
  timing_channel_a_rate = 0.0;
  timing_channel_b_rate = 0.0;
  timing_channel_samples = 0;
}

#define DOAX2_PROFILE_PRESENT_HOOK(function_name, timing_bucket)        \
  REX_HOOK_RAW(function_name) {                                        \
    const bool profile = inside_guest_present;                         \
    const auto start = std::chrono::steady_clock::now();               \
    __imp__##function_name(ctx, base);                                  \
    if (profile) {                                                      \
      RecordStage(timing_bucket, start);                               \
    }                                                                  \
  }

#define DOAX2_PROFILE_PASS_HOOK(name, address) \
  REX_HOOK_RAW(name) { \
    RecordPassCall(address, ctx); \
    doax2_d3d_trace::Call(address, ctx, base); \
    const bool profile = inside_guest_present; \
    const auto start = std::chrono::steady_clock::now(); \
    __imp__##name(ctx, base); \
    if (profile) RecordStage(timing_present_prepare, start); \
  }
DOAX2_PROFILE_PASS_HOOK(sub_826F90B0, 0x826F90B0)
DOAX2_PROFILE_PASS_HOOK(sub_82754E68, 0x82754E68)
#undef DOAX2_PROFILE_PASS_HOOK
DOAX2_PROFILE_PRESENT_HOOK(sub_8273BCA0, timing_present_prepare)
DOAX2_PROFILE_PRESENT_HOOK(sub_827033A8, timing_present_flush)
DOAX2_PROFILE_PRESENT_HOOK(sub_82704D00, timing_present_queue)
DOAX2_PROFILE_PRESENT_HOOK(sub_82705BC8, timing_present_queue)
// Present (VdSwap): profiled like the other present stages, and the D3D
// trace's frame boundary.
REX_HOOK_RAW(sub_82705D50) {
  doax2_d3d_trace::Present(base);
  const bool profile = inside_guest_present;
  const auto start = std::chrono::steady_clock::now();
  __imp__sub_82705D50(ctx, base);
  if (profile) RecordStage(timing_present_swap, start);
}
// D3D BeginTiling: native renderer marker.
REX_EXTERN(__imp__sub_827088B8);
REX_HOOK_RAW(sub_827088B8) {
  const auto d3d_args = doax2_d3d_trace::Args::From(ctx);
  __imp__sub_827088B8(ctx, base);
  doax2_d3d_trace::After(doax2_d3d_trace::kBeginTiling, d3d_args, ctx, base);
}
// D3D ClearF: markers around it, so the GPU side can clear natively and skip
// the clear's rectangle draws.
REX_EXTERN(__imp__sub_826F86D0);
REX_HOOK_RAW(sub_826F86D0) {
  const auto d3d_args = doax2_d3d_trace::Args::From(ctx);
  const bool marked = doax2_d3d_trace::ClearBegin(ctx, base);
  __imp__sub_826F86D0(ctx, base);
  if (marked) doax2_d3d_trace::ClearEnd(d3d_args, ctx, base);
}
// D3D internal per-surface clear: only traced.
REX_EXTERN(__imp__sub_826F7BE8);
REX_HOOK_RAW(sub_826F7BE8) {
  doax2_d3d_trace::Call(doax2_d3d_trace::kClear, ctx, base);
  __imp__sub_826F7BE8(ctx, base);
}
DOAX2_PROFILE_PRESENT_HOOK(sub_82704B40, timing_swap_flush)
DOAX2_PROFILE_PRESENT_HOOK(sub_82703B90, timing_swap_buffer)
DOAX2_PROFILE_PRESENT_HOOK(sub_82710F08, timing_swap_surface)
DOAX2_PROFILE_PRESENT_HOOK(sub_827115F8, timing_swap_surface)
DOAX2_PROFILE_PRESENT_HOOK(sub_82711270, timing_swap_surface)
DOAX2_PROFILE_PRESENT_HOOK(sub_82711D60, timing_swap_edram)
DOAX2_PROFILE_PRESENT_HOOK(sub_82704210, timing_swap_fence)
DOAX2_PROFILE_PRESENT_HOOK(sub_82704C28, timing_swap_wait)
// D3D GPU wait step (inside the fence / ring buffer waits): the game busy-polls the GPU
// with a few no-op delays per check, which keeps a CPU core at full clock for most of every
// frame. On Android, after polling for a short time (short waits, such as the many syncs in
// the swimsuit menu, stay as fast as before), sleep briefly between checks (the step returns
// 1 while still waiting).
REX_EXTERN(__imp__sub_827054E8);
REX_HOOK_RAW(sub_827054E8) {
  __imp__sub_827054E8(ctx, base);
  if (ctx.r3.u32 == 1) {
#if defined(__x86_64__)
    _mm_pause();
#else
    std::this_thread::yield();
#endif
  }
}
DOAX2_PROFILE_PRESENT_HOOK(sub_8270AA18, timing_swap_retire)
DOAX2_PROFILE_PRESENT_HOOK(sub_827008B8, timing_swap_finalize)

#undef DOAX2_PROFILE_PRESENT_HOOK

// Jet-ski race diagnostics: per-update change statistics over the racer
// blocks found by the counter scan (4 records 0x344 apart at 834CDB00 and
// 4 records 0xA0 apart at 834F7E00). Update-to-update deltas, reported every
// 300 updates, for comparison between 60 Hz and the 30 Hz reference.
void ReportNative60StaticRegions(uint8_t* base) {
  struct Block { const char* name; uint32_t address; uint32_t words; };
  static const std::array<Block, 8> blocks = {{
      {"jet_racer0", 0x834CDB00, 209}, {"jet_racer1", 0x834CDE44, 209},
      {"jet_racer2", 0x834CE188, 209}, {"jet_racer3", 0x834CE4CC, 209},
      {"jet_rec0", 0x834F7E00, 40}, {"jet_rec1", 0x834F7EA0, 40},
      {"jet_rec2", 0x834F7F40, 40}, {"jet_rec3", 0x834F7FE0, 40}}};
  static std::array<Native60RegionStats, 8> stats;
  static bool begun = false;
  for (size_t i = 0; i < blocks.size(); ++i) {
    if (begun) stats[i].End(base);
    stats[i].name = blocks[i].name;
    stats[i].Begin(base, blocks[i].address, blocks[i].words);
  }
  begun = true;
}
