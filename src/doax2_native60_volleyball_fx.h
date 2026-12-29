#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <optional>

namespace doax2 {

constexpr uint32_t kReplayRingStateAddr = 0x834205F0u;
constexpr uint32_t kReplayRecordedCountAddr = 0x834205F4u;
constexpr uint32_t kReplaySpeedAddr = 0x83420564u;
constexpr uint32_t kReplaySlowMoRampAddr = 0x82E71FE4u;
constexpr uint32_t kReplayCursorAddr = 0x833B8DBCu;
constexpr uint32_t kReplayPauseFlagAddr = 0x833B74B1u;

constexpr uint32_t kCamMode4StateAddr = 0x82E55900u;
constexpr uint32_t kCamMode4DivisorOffset = 68u;
constexpr uint32_t kCamMode4TimerOffset = 72u;
constexpr uint32_t kCamMode4AngleDampRateAddr = 0x823EC1B8u;
constexpr uint32_t kCamManualZoomBaseAddr = 0x83983E14u;
constexpr uint32_t kCamManualRollBaseAddr = 0x83983E34u;
constexpr uint32_t kCamManualSlotCount = 8u;
constexpr uint32_t kCamImpulsePtrOffset = 3096u;
constexpr uint32_t kCamImpulseCurScriptOffset = 3104u;
constexpr uint32_t kCamImpulseReqScriptOffset = 3108u;
constexpr uint32_t kCamImpulseChannelBaseOffset = 3152u;
constexpr uint32_t kCamImpulseChannelStride = 56u;
constexpr uint32_t kCamImpulseChannelCount = 6u;
constexpr uint32_t kCamImpulseScriptNone = 31u;

constexpr uint32_t kVolleyNextPhaseAddr = 0x839528E0u;
constexpr uint32_t kVolleyPhaseCountdownAddr = 0x839528E4u;

constexpr uint32_t kRumbleChannelBaseAddr = 0x8397A5B0u;
constexpr uint32_t kRumblePlayerStride = 120u;
constexpr uint32_t kRumbleChannelStride = 40u;
constexpr uint32_t kRumblePlayerCount = 4u;
constexpr uint32_t kRumbleChannelsPerPlayer = 3u;
constexpr uint32_t kRumbleTotalChannels = kRumblePlayerCount * kRumbleChannelsPerPlayer;

constexpr uint32_t kVolleyVoiceStateBaseAddr = 0x83952938u;
constexpr uint32_t kVolleyVoiceStateStride = 24u;
constexpr uint32_t kVolleyVoiceDelayOffset = 12u;
constexpr uint32_t kVolleyVoiceCooldownOffset = 16u;
constexpr uint32_t kVolleyPhaseFramesAddr = 0x839525B4u;
constexpr uint32_t kVolleyIdleTauntPeriod = 300u;

constexpr uint32_t kServePulseValueAddr = 0x8394E7F0u;
constexpr uint32_t kServePulseStepAddr = 0x8394E7F4u;

constexpr uint32_t kHudBannerBaseAddr = 0x83952738u;
constexpr uint32_t kHudBannerStride = 88u;
constexpr uint32_t kHudBannerSlotCount = 4u;
constexpr uint32_t kHudBannerTimerOffset = 64u;
constexpr uint32_t kHudBannerOpacityOffset = 80u;

constexpr uint32_t kVolleyBallAddr = 0x8394E878u;
constexpr uint32_t kVolleyBallVelOffset = 84u;
constexpr uint32_t kVolleyBallRotOffset = 96u;
constexpr uint32_t kVolleyBallSpinOffset = 108u;
constexpr uint32_t kVolleyBallGravOffset = 7352u;
constexpr uint32_t kVolleyBallSpinDampOffset = 7360u;
constexpr uint32_t kVolleyBallPendingStateOffset = 7376u;
constexpr uint32_t kVolleyBallStateOffset = 7378u;
constexpr float kDeadBallDragXZ30 = 0.98f;

constexpr uint32_t kVolleyPathBaseAddr = 0x83952AE0u;
constexpr uint32_t kVolleyPathStride = 12u;
constexpr uint32_t kVolleyPlayerPosBaseAddr = 0x833B8520u;
constexpr uint32_t kVolleyPlayerPosStride = 152u;
constexpr uint32_t kVolleyPlayerPosOffset = 12u;

constexpr uint32_t kVolleyIntroBanterAddr = 0x83986BDCu;
constexpr uint32_t kVolleyIntroSpeakerAddr = 0x83952DC0u;

constexpr uint32_t kVolleyFidgetBaseAddr = 0x83952C30u;
constexpr uint32_t kVolleyFidgetStride = 100u;
constexpr uint32_t kVolleyFidgetCooldownOffset = 96u;

constexpr uint32_t kVolleyDemoAiBaseAddr = 0x83948830u;
constexpr uint32_t kVolleyDemoAiStride = 24u;
constexpr uint32_t kVolleyDemoAiFlagOffset = 12u;
constexpr uint32_t kVolleyDemoAiWaitOffset = 22u;

constexpr uint32_t kVolleyFootprintBaseAddr = 0x83986900u;
constexpr uint32_t kVolleyFootprintPlayerCount = 4u;
constexpr uint32_t kVolleyFootprintLimbCount = 5u;
constexpr uint32_t kVolleyFootprintSlotCount =
    kVolleyFootprintPlayerCount * kVolleyFootprintLimbCount;

struct Native60PostHoldCounter {
  bool hold_next = true;
  int32_t last_seen = 0;
  bool initialized = false;

  void Reset(bool start_held = true) {
    hold_next = start_held;
    last_seen = 0;
    initialized = false;
  }

  int32_t StepDecrement(int32_t before, int32_t after, bool allow_hold = true) {
    if (!allow_hold || before <= 0) {
      if (after <= 0) {
        hold_next = true;
      }
      last_seen = after;
      initialized = true;
      return after;
    }
    if (after != before - 1) {
      if (!initialized || after > before || after <= 0) {
        hold_next = true;
      }
      last_seen = after;
      initialized = true;
      return after;
    }
    if (!initialized || before > last_seen) {
      hold_next = true;
    }
    initialized = true;
    if (hold_next) {
      hold_next = false;
      last_seen = before;
      return before;
    }
    hold_next = true;
    last_seen = after;
    return after;
  }

  int32_t StepIncrement(int32_t before, int32_t after, bool allow_hold = true) {
    if (!allow_hold) {
      if (after == 0) {
        hold_next = true;
      }
      last_seen = after;
      initialized = true;
      return after;
    }
    if (after != before + 1) {
      if (!initialized || after < before || after == 0) {
        hold_next = true;
      }
      last_seen = after;
      initialized = true;
      return after;
    }
    if (!initialized || before < last_seen) {
      hold_next = true;
    }
    initialized = true;
    if (hold_next) {
      hold_next = false;
      last_seen = before;
      return before;
    }
    hold_next = true;
    last_seen = after;
    return after;
  }
};

struct Native60PreHoldPlan {
  bool held = false;
  int32_t original = 0;
  int32_t pre_value = 0;
};

struct Native60PreHoldCounter {
  bool start_held = true;
  bool hold_next = true;
  int32_t last_seen = 0;
  bool initialized = false;

  void Reset(bool initial_hold = true) {
    start_held = initial_hold;
    hold_next = initial_hold;
    last_seen = 0;
    initialized = false;
  }

  Native60PreHoldPlan PrepareDecrement(
      int32_t current,
      int32_t max_value = std::numeric_limits<int32_t>::max()) const {
    if (current <= 0) {
      return Native60PreHoldPlan{false, current, current};
    }
    const bool fresh = !initialized || current > last_seen;
    const bool should_hold = fresh ? start_held : hold_next;
    if (should_hold && current < max_value) {
      return Native60PreHoldPlan{true, current, current + 1};
    }
    return Native60PreHoldPlan{false, current, current};
  }

  int32_t CommitDecrement(const Native60PreHoldPlan& plan, int32_t after) {
    if (plan.held) {
      if (after == plan.original) {
        hold_next = false;
        last_seen = after;
        initialized = true;
        return after;
      }
      if (after == plan.pre_value) {
        return plan.original;
      }
      hold_next = start_held;
      last_seen = after;
      initialized = true;
      return after;
    }
    if (after == plan.original - 1) {
      hold_next = true;
      last_seen = after;
      initialized = true;
      return after;
    }
    if (after != plan.original) {
      hold_next = start_held;
      last_seen = after;
      initialized = true;
    }
    return after;
  }

  Native60PreHoldPlan PrepareIncrement(
      int32_t current,
      int32_t step = 1,
      int32_t min_value = std::numeric_limits<int32_t>::min()) const {
    if (step <= 0) {
      return Native60PreHoldPlan{false, current, current};
    }
    const bool fresh = !initialized || current < last_seen;
    const bool should_hold = fresh ? start_held : hold_next;
    if (should_hold && current >= min_value + step) {
      return Native60PreHoldPlan{true, current, current - step};
    }
    return Native60PreHoldPlan{false, current, current};
  }

  int32_t CommitIncrement(const Native60PreHoldPlan& plan,
                          int32_t after,
                          int32_t step = 1) {
    if (plan.held) {
      if (after == plan.original) {
        hold_next = false;
        last_seen = after;
        initialized = true;
        return after;
      }
      if (after == plan.pre_value) {
        return plan.original;
      }
      hold_next = start_held;
      last_seen = after;
      initialized = true;
      return after;
    }
    if (after == plan.original + step) {
      hold_next = true;
      last_seen = after;
      initialized = true;
      return after;
    }
    if (after != plan.original) {
      hold_next = start_held;
      last_seen = after;
      initialized = true;
    }
    return after;
  }
};

struct Native60PreHoldU32Plan {
  bool held = false;
  uint32_t original = 0;
  uint32_t pre_value = 0;
};

struct Native60PreHoldPtr {
  bool hold_next = true;
  uint32_t last_seen = 0;
  bool initialized = false;

  void Reset() {
    hold_next = true;
    last_seen = 0;
    initialized = false;
  }

  Native60PreHoldU32Plan PrepareAdvance(uint32_t current,
                                        uint32_t step,
                                        bool can_hold) const {
    if (!can_hold || current < step) {
      return Native60PreHoldU32Plan{false, current, current};
    }
    const bool fresh = !initialized || current != last_seen;
    const bool should_hold = fresh ? true : hold_next;
    if (should_hold) {
      return Native60PreHoldU32Plan{true, current, current - step};
    }
    return Native60PreHoldU32Plan{false, current, current};
  }

  uint32_t CommitAdvance(const Native60PreHoldU32Plan& plan,
                         uint32_t after,
                         uint32_t step) {
    if (plan.held) {
      if (after == plan.original) {
        hold_next = false;
        last_seen = after;
        initialized = true;
        return after;
      }
      if (after == plan.pre_value) {
        return plan.original;
      }
      hold_next = true;
      last_seen = after;
      initialized = (after != 0u);
      return after;
    }
    if (after == plan.original + step) {
      hold_next = true;
      last_seen = after;
      initialized = true;
      return after;
    }
    if (after != plan.original) {
      hold_next = true;
      last_seen = after;
      initialized = (after != 0u);
    }
    return after;
  }
};

struct ReplayRecordCadence {
  bool hold_next = false;
  uint32_t last_count = 0;
  bool initialized = false;

  void Reset() {
    hold_next = false;
    last_count = 0;
    initialized = false;
  }

  bool ShouldHoldRecord(uint8_t paused, uint32_t recorded_count) {
    if (paused != 0u) {
      return false;
    }
    if (!initialized || recorded_count == 0u || recorded_count < last_count) {
      initialized = true;
      last_count = recorded_count;
      hold_next = true;
      return false;
    }
    last_count = recorded_count;
    const bool hold = hold_next;
    hold_next = !hold_next;
    return hold;
  }
};

struct ReplayPlaybackPlan {
  float pre_speed = 0.0f;
  float post_speed = 0.0f;
};

inline std::optional<ReplayPlaybackPlan> ComputeReplayPlaybackStep(float speed_before,
                                                                   float ramp_step) {
  if (!std::isfinite(speed_before) || !std::isfinite(ramp_step)) {
    return std::nullopt;
  }
  if (speed_before < 0.0f || speed_before > 1.0f || ramp_step < 0.0f || ramp_step > 0.49f) {
    return std::nullopt;
  }
  const float pre_speed = speed_before * 0.5f;
  if (pre_speed + ramp_step > 1.0f) {
    return std::nullopt;
  }
  const float post_speed = std::min(1.0f, speed_before + ramp_step * 0.5f);
  return ReplayPlaybackPlan{pre_speed, post_speed};
}

inline float PaceCameraSmoothDivisor(float divisor) {
  if (!std::isfinite(divisor) || divisor <= 1.0f) {
    return divisor;
  }
  const double d = double(divisor);
  const double radicand = 1.0 - (1.0 / d);
  if (!(radicand >= 0.0)) {
    return divisor;
  }
  const double paced = d * (1.0 + std::sqrt(radicand));
  if (!std::isfinite(paced) || paced > double(std::numeric_limits<float>::max())) {
    return std::numeric_limits<float>::max();
  }
  return float(paced);
}

inline float PaceCameraSmoothMaxStep(float max_step) {
  if (!std::isfinite(max_step) || max_step <= 0.0f) {
    return max_step;
  }
  return max_step * 0.5f;
}

inline std::optional<float> PaceLinearDeltaIfNear(float before,
                                                  float after,
                                                  float expected_delta,
                                                  float tolerance) {
  if (!std::isfinite(before) || !std::isfinite(after) || !std::isfinite(expected_delta) ||
      !std::isfinite(tolerance) || tolerance < 0.0f) {
    return std::nullopt;
  }
  const float delta = after - before;
  if (!std::isfinite(delta) || std::fabs(delta - expected_delta) > tolerance) {
    return std::nullopt;
  }
  const float paced = before + delta * 0.5f;
  if (!std::isfinite(paced)) {
    return std::nullopt;
  }
  return paced;
}

inline std::optional<float> AdjustDividedCameraParam(float divided_value,
                                                     float guest_divisor,
                                                     float paced_divisor) {
  if (!std::isfinite(divided_value) || !std::isfinite(guest_divisor) ||
      !std::isfinite(paced_divisor)) {
    return std::nullopt;
  }
  if (!(guest_divisor > 0.0f) || !(paced_divisor > 0.0f)) {
    return std::nullopt;
  }
  const double adjusted = double(divided_value) * (double(guest_divisor) / double(paced_divisor));
  if (!std::isfinite(adjusted)) {
    return std::nullopt;
  }
  return float(adjusted);
}

inline std::optional<float> PaceExponentialDampIfMatched(float before,
                                                         float after,
                                                         float decay_factor,
                                                         float rel_tol = 1e-3f) {
  if (!std::isfinite(before) || !std::isfinite(after) || !std::isfinite(decay_factor) ||
      !std::isfinite(rel_tol)) {
    return std::nullopt;
  }
  if (before == 0.0f || !(decay_factor > 0.0f && decay_factor < 1.0f)) {
    return std::nullopt;
  }
  const double expected = double(before) * double(decay_factor);
  const double tol = std::max(1e-6, std::fabs(expected) * double(rel_tol));
  if (std::fabs(double(after) - expected) > tol) {
    return std::nullopt;
  }
  const double paced = double(before) * std::sqrt(double(decay_factor));
  if (!std::isfinite(paced)) {
    return std::nullopt;
  }
  return float(paced);
}

struct CameraSwayPlan {
  bool active = false;
  bool hold_counter = false;
  int32_t orig_counter = 0;
  int32_t orig_duration = 0;
  int32_t pre_duration = 0;
};

struct CameraSwayCommit {
  int32_t counter = 0;
  int32_t duration = 0;
  bool write_counter = false;
  bool write_duration = false;
};

struct CameraSwayChannel60 {
  bool hold_next = true;
  int32_t last_counter = 0;
  int32_t last_duration = 0;
  bool initialized = false;

  void Reset() {
    hold_next = true;
    last_counter = 0;
    last_duration = 0;
    initialized = false;
  }

  CameraSwayPlan Prepare(int32_t counter, int32_t duration, bool reload_on_gt) const {
    if (duration <= 0 || counter < 0) {
      return CameraSwayPlan{false, false, counter, duration, duration};
    }
    const bool fresh = !initialized || duration != last_duration || counter < last_counter;
    const bool should_hold = fresh ? true : hold_next;
    const int32_t rem = duration - counter;
    if (rem >= 1) {
      const int32_t extra = should_hold ? rem : (rem - 1);
      if (extra > std::numeric_limits<int32_t>::max() - duration) {
        return CameraSwayPlan{false, false, counter, duration, duration};
      }
      return CameraSwayPlan{true, should_hold, counter, duration, duration + extra};
    }
    if (reload_on_gt && counter == duration && should_hold &&
        duration < std::numeric_limits<int32_t>::max()) {
      return CameraSwayPlan{true, true, counter, duration, duration + 1};
    }
    return CameraSwayPlan{false, false, counter, duration, duration};
  }

  CameraSwayCommit Commit(const CameraSwayPlan& plan,
                          int32_t counter_after,
                          int32_t duration_after) {
    if (!plan.active) {
      if (counter_after == 0) {
        hold_next = true;
      }
      last_counter = counter_after;
      last_duration = duration_after;
      initialized = (duration_after > 0);
      return CameraSwayCommit{counter_after, duration_after, false, false};
    }
    if (counter_after == plan.orig_counter && duration_after == plan.pre_duration) {
      return CameraSwayCommit{plan.orig_counter, plan.orig_duration, false, true};
    }
    if (counter_after == plan.orig_counter + 1 && duration_after == plan.pre_duration) {
      initialized = true;
      last_duration = plan.orig_duration;
      if (plan.hold_counter) {
        hold_next = false;
        last_counter = plan.orig_counter;
        return CameraSwayCommit{plan.orig_counter, plan.orig_duration, true, true};
      }
      hold_next = true;
      last_counter = counter_after;
      return CameraSwayCommit{counter_after, plan.orig_duration, false, true};
    }
    hold_next = true;
    last_counter = counter_after;
    last_duration = duration_after;
    initialized = (duration_after > 0);
    return CameraSwayCommit{counter_after, duration_after, false, false};
  }
};

inline float ScaleCountdownLerpStep(float before,
                                    float after,
                                    int32_t remaining_before,
                                    bool is_advance_frame) {
  if (!std::isfinite(before) || !std::isfinite(after) || remaining_before < 1) {
    return after;
  }
  const double scale =
      is_advance_frame ? (double(remaining_before) / double(2 * remaining_before - 1)) : 0.5;
  const double paced = double(before) + (double(after) - double(before)) * scale;
  return std::isfinite(paced) ? float(paced) : after;
}

inline int32_t PaceCameraImpulsePeriod(int32_t period) {
  if (period <= 0) {
    return period;
  }
  if (period > std::numeric_limits<int32_t>::max() / 2) {
    return std::numeric_limits<int32_t>::max();
  }
  return period * 2;
}

inline float PaceManualOrbitAxis(float before,
                                 float after,
                                 float min_val = -1.0f,
                                 float max_val = 1.0f,
                                 float boundary_snap_eps = 0.005f) {
  if (!std::isfinite(before) || !std::isfinite(after)) {
    return after;
  }
  if (after == before) {
    return after;
  }
  if ((after >= max_val || after <= min_val) && std::fabs(after - before) <= boundary_snap_eps) {
    return std::clamp(after, min_val, max_val);
  }
  const float paced = before + (after - before) * 0.5f;
  if (!std::isfinite(paced)) {
    return after;
  }
  return std::clamp(paced, min_val, max_val);
}

inline int32_t PaceVolleyPhaseCountdown(Native60PostHoldCounter& counter,
                                        int32_t before,
                                        int32_t after,
                                        uint32_t next_phase_before,
                                        uint32_t next_phase_after) {
  return counter.StepDecrement(before, after, next_phase_before == next_phase_after);
}

struct RumbleChannelSnapshot {
  uint32_t script_ptr = 0;
  uint16_t duration = 0;
  uint16_t left_motor = 0;
  uint16_t right_motor = 0;
  uint8_t active = 0;
};

inline bool ShouldRestoreRumbleChannel(const RumbleChannelSnapshot& before) {
  return before.active == 1u && before.script_ptr != 0u && before.duration != 0u;
}

struct RumbleCadence {
  bool hold_next = true;

  void Reset() {
    hold_next = true;
  }

  bool ShouldHoldRumble(uint8_t paused) {
    if (paused != 0u) {
      return false;
    }
    const bool hold = hold_next;
    hold_next = !hold_next;
    return hold;
  }
};

struct VolleyVoiceTauntGuard {
  std::array<uint32_t, 4> last_taunt_frame{};

  void Reset() {
    last_taunt_frame.fill(0u);
  }

  bool ShouldSuppressDuplicateTaunt(uint32_t player, uint32_t phase_frames) {
    if (player >= last_taunt_frame.size()) {
      return false;
    }
    if (phase_frames == 0u || phase_frames < last_taunt_frame[player]) {
      last_taunt_frame[player] = 0u;
      return false;
    }
    if ((phase_frames % kVolleyIdleTauntPeriod) != 0u) {
      return false;
    }
    if (phase_frames == last_taunt_frame[player]) {
      return true;
    }
    last_taunt_frame[player] = phase_frames;
    return false;
  }
};

inline float ComputeServePulsePreStep(float step) {
  if (!std::isfinite(step)) {
    return step;
  }
  return step * 0.5f;
}

inline float ResolveServePulsePostStep(float before_step, float pre_step, float after_step) {
  if (!std::isfinite(before_step) || !std::isfinite(pre_step) || !std::isfinite(after_step)) {
    return after_step;
  }
  if (after_step == pre_step) {
    return before_step;
  }
  return after_step;
}

inline float PaceHudBannerOpacity(float before, float after, float full_step = 0.05f) {
  if (!std::isfinite(before) || !std::isfinite(after) || !std::isfinite(full_step) ||
      !(full_step > 0.0f)) {
    return after;
  }
  const float delta = after - before;
  if (delta == 0.0f || std::fabs(delta) > full_step + 1e-3f) {
    return after;
  }
  const float half_step = full_step * 0.5f;
  if (delta > 0.0f) {
    const float step = (after >= 1.0f) ? half_step : (delta * 0.5f);
    return std::clamp(before + step, 0.0f, 1.0f);
  }
  const float step = (after <= 0.0f) ? half_step : (-delta * 0.5f);
  return std::clamp(before - step, 0.0f, 1.0f);
}

inline float PaceHalfFloat(float value) {
  if (!std::isfinite(value)) {
    return value;
  }
  return value * 0.5f;
}

inline float RestoreIfUnchanged(float before, float pre_written, float after) {
  if (std::isfinite(after) && after == pre_written) {
    return before;
  }
  return after;
}

inline float PaceDeadBallDragXZ(float vel_after) {
  if (!std::isfinite(vel_after) || vel_after == 0.0f) {
    return vel_after;
  }
  const double paced = double(vel_after) / std::sqrt(double(kDeadBallDragXZ30));
  return std::isfinite(paced) ? float(paced) : vel_after;
}

inline float PaceBallSpinDamp(float damp) {
  if (!std::isfinite(damp) || !(damp > 0.0f && damp < 1.0f)) {
    return damp;
  }
  return float(std::sqrt(double(damp)));
}

inline int32_t PaceBallRotHalfStep(int32_t before, int32_t after) {
  const int64_t delta = int64_t(after) - int64_t(before);
  return int32_t(int64_t(before) + (delta / 2));
}

inline int32_t PaceBallSpinLinearDecay(int32_t before_low16, int32_t after_spin) {
  const int32_t masked_before = before_low16 & 0xFFFF;
  if (masked_before <= 0 || after_spin >= masked_before) {
    return after_spin;
  }
  const int32_t drop = masked_before - after_spin;
  if (drop > 8) {
    return after_spin;
  }
  return std::max<int32_t>(0, masked_before - std::min<int32_t>(4, drop));
}

struct VolleyPathStepResult {
  std::array<float, 3> pos{};
  uint32_t index = 0;
  uint32_t ptr = 0;
  bool write_pos = false;
  bool restore_cursor = false;
};

struct VolleyPathPlayback60 {
  struct Slot {
    bool hold_next = true;
    uint32_t expected_idx = 0;
    uint32_t expected_ptr = 0;
    bool tracking = false;
  };

  std::array<Slot, 4> slots{};

  void Reset() {
    for (auto& slot : slots) {
      slot = Slot{};
    }
  }

  VolleyPathStepResult Step(uint32_t player,
                            uint8_t active_before,
                            uint32_t idx_before,
                            uint32_t ptr_before,
                            const std::array<float, 3>& pos_before,
                            uint8_t active_after,
                            uint32_t idx_after,
                            uint32_t ptr_after,
                            const std::array<float, 3>& pos_after) {
    if (player >= slots.size()) {
      return VolleyPathStepResult{pos_after, idx_after, ptr_after, false, false};
    }
    Slot& slot = slots[player];
    if (active_before == 0u || active_after == 0u || idx_after != idx_before + 1u ||
        ptr_after != ptr_before + kVolleyPathStride) {
      slot = Slot{};
      return VolleyPathStepResult{pos_after, idx_after, ptr_after, false, false};
    }
    if (!slot.tracking || slot.expected_idx != idx_before || slot.expected_ptr != ptr_before) {
      slot.hold_next = true;
      slot.tracking = true;
    }
    std::array<float, 3> mid{};
    for (size_t i = 0; i < 3; ++i) {
      if (std::isfinite(pos_before[i]) && std::isfinite(pos_after[i])) {
        mid[i] = pos_before[i] + (pos_after[i] - pos_before[i]) * 0.5f;
      } else {
        mid[i] = pos_after[i];
      }
    }
    if (slot.hold_next) {
      slot.hold_next = false;
      slot.expected_idx = idx_before;
      slot.expected_ptr = ptr_before;
      return VolleyPathStepResult{mid, idx_before, ptr_before, true, true};
    }
    slot.hold_next = true;
    slot.expected_idx = idx_after;
    slot.expected_ptr = ptr_after;
    return VolleyPathStepResult{mid, idx_after, ptr_after, true, false};
  }
};

}
