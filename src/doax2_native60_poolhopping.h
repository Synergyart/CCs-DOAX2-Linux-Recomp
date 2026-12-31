#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <optional>

namespace doax2 {

inline constexpr uint32_t kPoolHopStateAddr = 0x83952DE0u;
inline constexpr uint32_t kPoolHopLane0PadsAddr = 0x83952E40u;
inline constexpr uint32_t kPoolHopLane1PadsAddr = 0x839551E0u;
inline constexpr uint32_t kPoolHopPadStride = 160u;
inline constexpr size_t kPoolHopPadsPerLane = 57u;
inline constexpr size_t kPoolHopTotalPads = kPoolHopPadsPerLane * 2u;
inline constexpr size_t kPoolHopPopupCount = 8u;
inline constexpr uint32_t kPoolHopPopupStride = 48u;
inline constexpr uint32_t kPoolHopPayoutTriggerTick = 90u;

struct PoolStepHold60 {
  bool hold_at_zero = true;
  bool hold_next = true;
  bool initialized = false;
  uint32_t last_after = 0;
  uint32_t before = 0;
  bool hold_this_call = false;
  bool pre_bumped = false;
  bool held_last_call = false;

  void Reset() {
    hold_next = true;
    initialized = false;
    last_after = 0;
    before = 0;
    hold_this_call = false;
    pre_bumped = false;
    held_last_call = false;
  }

  std::optional<uint32_t> Begin(uint32_t current) {
    before = current;
    pre_bumped = false;
    held_last_call = false;
    if (hold_at_zero) {
      if (current == 0u) {
        initialized = false;
        hold_next = true;
        hold_this_call = false;
        return std::nullopt;
      }
      if (!initialized || current != last_after) {
        initialized = true;
        hold_next = true;
      }
      hold_this_call = hold_next;
      if (hold_this_call && current == 1u) {
        pre_bumped = true;
        return uint32_t(2u);
      }
      return std::nullopt;
    }
    if (!initialized || current != last_after) {
      initialized = true;
      hold_next = true;
    }
    hold_this_call = hold_next;
    return std::nullopt;
  }

  std::optional<uint32_t> End(uint32_t after) {
    held_last_call = false;
    if (hold_at_zero) {
      if (pre_bumped) {
        pre_bumped = false;
        if (after == before) {
          hold_next = false;
          last_after = before;
          held_last_call = true;
          return std::nullopt;
        }
        if (after == uint32_t(before + 1u)) {
          last_after = before;
          return before;
        }
        initialized = (after != 0u);
        hold_next = true;
        last_after = after;
        return std::nullopt;
      }
      if (before == 0u) {
        initialized = (after != 0u);
        hold_next = true;
        last_after = after;
        return std::nullopt;
      }
      const int32_t delta = int32_t(after - before);
      if (delta == -1) {
        hold_next = !hold_this_call;
        if (hold_this_call) {
          last_after = before;
          held_last_call = true;
          return before;
        }
        last_after = after;
        if (after == 0u) {
          initialized = false;
          hold_next = true;
        }
        return std::nullopt;
      }
      if (after != before) {
        initialized = (after != 0u);
        hold_next = true;
      }
      last_after = after;
      return std::nullopt;
    }
    const int32_t delta = int32_t(after - before);
    if (delta == 1 || delta == -1) {
      hold_next = !hold_this_call;
      if (hold_this_call) {
        last_after = before;
        held_last_call = true;
        return before;
      }
      last_after = after;
      return std::nullopt;
    }
    if (after != before) {
      hold_next = true;
    }
    last_after = after;
    return std::nullopt;
  }

  uint32_t OnInitFallthroughDecrement(uint32_t after) {
    const uint32_t restored = uint32_t(after + 1u);
    initialized = true;
    hold_next = false;
    last_after = restored;
    pre_bumped = false;
    held_last_call = true;
    return restored;
  }
};

struct PoolPayoutWaitHold60 {
  PoolStepHold60 step_hold{false};

  void Reset() {
    step_hold.Reset();
  }

  void Begin(uint32_t current) {
    step_hold.Begin(current);
  }

  std::optional<uint32_t> End(uint32_t after) {
    if (step_hold.before == kPoolHopPayoutTriggerTick &&
        after == kPoolHopPayoutTriggerTick + 1u) {
      step_hold.initialized = true;
      step_hold.hold_next = true;
      step_hold.last_after = after;
      step_hold.held_last_call = false;
      return std::nullopt;
    }
    return step_hold.End(after);
  }
};

struct PoolLandingLockHold60 {
  struct EndAction {
    std::optional<uint32_t> store_lock;
    bool suppress_landing = false;
  };

  bool hold_next = true;
  bool initialized = false;
  uint32_t last_after = 0;
  uint32_t before = 0;
  bool hold_this_call = false;

  void Reset() {
    hold_next = true;
    initialized = false;
    last_after = 0;
    before = 0;
    hold_this_call = false;
  }

  void Begin(uint32_t current) {
    before = current;
    if (current == 0u) {
      initialized = false;
      hold_next = true;
      hold_this_call = false;
      return;
    }
    if (!initialized || current != last_after) {
      initialized = true;
      hold_next = true;
    }
    hold_this_call = hold_next;
  }

  EndAction End(uint32_t after) {
    EndAction action{};
    if (before == 0u) {
      initialized = (after != 0u);
      hold_next = true;
      last_after = after;
      return action;
    }
    const int32_t delta = int32_t(after - before);
    if (delta == -1) {
      hold_next = !hold_this_call;
      if (hold_this_call) {
        last_after = before;
        action.store_lock = before;
        action.suppress_landing = (after == 0u);
        return action;
      }
      last_after = after;
      if (after == 0u) {
        initialized = false;
        hold_next = true;
      }
      return action;
    }
    if (after != before) {
      initialized = (after != 0u);
      hold_next = true;
    }
    last_after = after;
    return action;
  }
};

struct PoolRhythmBonusHold60 {
  bool active = false;
  bool hold_next = true;
  uint32_t last_val = 0;

  void Reset() {
    active = false;
    hold_next = true;
    last_val = 0;
  }

  std::optional<uint32_t> Step(uint32_t before, uint32_t after) {
    if (before == 0u && after == 2u) {
      active = true;
      hold_next = true;
      last_val = 2u;
      return std::nullopt;
    }
    if (before > 0u && before <= 2u && after + 1u == before) {
      if (!active || before != last_val) {
        active = true;
        hold_next = true;
      }
      const bool hold = hold_next;
      hold_next = !hold_next;
      if (hold) {
        last_val = before;
        return before;
      }
      last_val = after;
      if (after == 0u) {
        Reset();
      }
      return std::nullopt;
    }
    if (after == 0u || after > 2u) {
      Reset();
    } else {
      active = true;
      hold_next = true;
      last_val = after;
    }
    return std::nullopt;
  }
};

inline std::optional<uint32_t> PoolDoubleHoldThreshold(uint32_t before, uint32_t after) {
  if (before == 0u && after == 4u) {
    return uint32_t(8u);
  }
  return std::nullopt;
}

struct PoolSnapScaleResult {
  uint32_t frames;
  float dx;
  float dy;
  float dz;
};

inline std::optional<PoolSnapScaleResult> PoolScaleSnapInit(
    uint32_t frames, float dx, float dy, float dz) {
  if (frames != 5u || !std::isfinite(dx) || !std::isfinite(dy) || !std::isfinite(dz)) {
    return std::nullopt;
  }
  return PoolSnapScaleResult{10u, 0.5f * dx, 0.5f * dy, 0.5f * dz};
}

inline uint32_t PoolDoublePhaseTimer(uint32_t val) {
  if (val <= 1u) {
    return val;
  }
  return val > 0x3FFFFFFFu ? 0x7FFFFFFFu : (val * 2u);
}

inline std::optional<uint32_t> PoolDoublePadBlend(uint32_t rem, uint32_t total) {
  if (rem == total && (total == 5u || total == 2u)) {
    return total * 2u;
  }
  return std::nullopt;
}

inline std::optional<uint16_t> PoolDoubleInlineTextOutDuration(
    uint32_t state, uint32_t counter, int16_t in_dur, int16_t out_dur) {
  if (state == 4u && counter == 1u && in_dur == 0 && out_dur == 15) {
    return uint16_t(30u);
  }
  return std::nullopt;
}

struct PoolAnimFrameHold60 {
  struct EndAction {
    std::optional<uint32_t> store_frame;
    std::optional<uint32_t> restore_anim_len;
    bool held = false;
  };

  PoolStepHold60 step_hold{false};
  bool pre_bumped_len = false;
  uint32_t orig_len = 0;

  void Reset() {
    step_hold.Reset();
    pre_bumped_len = false;
    orig_len = 0;
  }

  std::optional<uint32_t> Begin(uint32_t frame, uint32_t anim_len) {
    step_hold.Begin(frame);
    pre_bumped_len = false;
    orig_len = anim_len;
    if (step_hold.hold_this_call && anim_len >= 5u && frame + 1u == anim_len - 5u) {
      pre_bumped_len = true;
      return uint32_t(anim_len + 1u);
    }
    return std::nullopt;
  }

  EndAction End(uint32_t frame_after, uint32_t anim_len_after) {
    EndAction action{};
    if (pre_bumped_len) {
      pre_bumped_len = false;
      if (anim_len_after == orig_len + 1u) {
        action.restore_anim_len = orig_len;
      }
    }
    action.store_frame = step_hold.End(frame_after);
    action.held = step_hold.held_last_call;
    return action;
  }
};

struct PoolCpuPadTriggerGuard60 {
  bool p1_held_prev_tick = false;
  bool fired_on_frame = false;
  uint16_t last_anim = 0;
  uint32_t last_frame = ~0u;

  void Reset() {
    p1_held_prev_tick = false;
    fired_on_frame = false;
    last_anim = 0;
    last_frame = ~0u;
  }

  void RecordP1AnimStep(bool held) {
    p1_held_prev_tick = held;
    if (!held) {
      fired_on_frame = false;
    }
  }

  bool ShouldSuppress(uint16_t anim_id, uint32_t anim_frame) {
    if (p1_held_prev_tick && fired_on_frame &&
        anim_id == last_anim && anim_frame == last_frame) {
      return true;
    }
    fired_on_frame = true;
    last_anim = anim_id;
    last_frame = anim_frame;
    return false;
  }
};

inline float PoolHalfStepDecay(float before, float after) {
  if (!std::isfinite(before) || !std::isfinite(after) || before == 0.0f) {
    return after;
  }
  const double ratio = double(after) / double(before);
  if (!std::isfinite(ratio) || !(ratio > 0.0 && ratio < 1.0)) {
    return after;
  }
  const float paced = float(double(before) * std::sqrt(ratio));
  return std::isfinite(paced) ? paced : after;
}

inline std::optional<size_t> PoolPadSlotIndex(uint32_t pad_addr) {
  if (pad_addr < kPoolHopLane0PadsAddr) {
    return std::nullopt;
  }
  const uint32_t rel = pad_addr - kPoolHopLane0PadsAddr;
  if ((rel % kPoolHopPadStride) != 0u) {
    return std::nullopt;
  }
  const size_t idx = size_t(rel / kPoolHopPadStride);
  if (idx >= kPoolHopTotalPads) {
    return std::nullopt;
  }
  return idx;
}

struct PoolPadPacer60 {
  struct ActivePreAction {
    std::optional<uint32_t> pre_len;
  };

  struct ActivePostAction {
    std::optional<uint32_t> store_frame;
    std::optional<uint32_t> restore_len;
    bool restore_ripple_count = false;
  };

  struct IdlePostAction {
    std::array<float, 6> paced_amps{};
    bool restore_counters = false;
    uint32_t f80 = 0;
    uint32_t f84 = 0;
    uint32_t f88 = 0;
  };

  struct Slot {
    uint32_t last_mode = ~0u;
    PoolStepHold60 active_hold{false};
    bool active_pre_bumped_len = false;
    uint32_t active_orig_len = 0;
    bool idle_hold_next = true;
    uint32_t idle_before_80 = 0;
    uint32_t idle_before_84 = 0;
    uint32_t idle_before_88 = 0;
    std::array<float, 6> idle_amp_before{};

    void Reset() {
      last_mode = ~0u;
      active_hold.Reset();
      active_pre_bumped_len = false;
      active_orig_len = 0;
      idle_hold_next = true;
      idle_before_80 = 0;
      idle_before_84 = 0;
      idle_before_88 = 0;
      idle_amp_before.fill(0.0f);
    }
  };

  std::array<Slot, kPoolHopTotalPads> slots{};

  void Reset() {
    for (auto& s : slots) {
      s.Reset();
    }
  }

  void ResetSlot(size_t idx) {
    if (idx < kPoolHopTotalPads) {
      slots[idx].Reset();
    }
  }

  ActivePreAction BeginActive(size_t idx, uint32_t mode, uint32_t frame, uint32_t len) {
    ActivePreAction out{};
    if (idx >= kPoolHopTotalPads) {
      return out;
    }
    auto& slot = slots[idx];
    if (slot.last_mode != mode) {
      slot.active_hold.Reset();
      slot.last_mode = mode;
    }
    slot.active_hold.Begin(frame);
    slot.active_pre_bumped_len = false;
    slot.active_orig_len = len;
    if (slot.active_hold.hold_this_call && len > 0u &&
        (frame + 1u == len || frame + 1u == len + 1u)) {
      slot.active_pre_bumped_len = true;
      out.pre_len = uint32_t(frame + 2u);
    }
    return out;
  }

  ActivePostAction EndActive(
      size_t idx, uint32_t mode_after, uint32_t frame_after, uint32_t len_after) {
    ActivePostAction out{};
    if (idx >= kPoolHopTotalPads) {
      return out;
    }
    auto& slot = slots[idx];
    if (slot.active_pre_bumped_len) {
      slot.active_pre_bumped_len = false;
      if (mode_after != 0u && len_after == uint32_t(slot.active_hold.before + 2u)) {
        out.restore_len = slot.active_orig_len;
      }
    }
    if (mode_after == 0u) {
      slot.active_hold.Reset();
      slot.last_mode = 0u;
      slot.idle_hold_next = true;
      return out;
    }
    if (const auto restore = slot.active_hold.End(frame_after)) {
      out.store_frame = *restore;
      out.restore_ripple_count = true;
    }
    return out;
  }

  void BeginIdle(size_t idx,
                 uint32_t f80,
                 uint32_t f84,
                 uint32_t f88,
                 const std::array<float, 6>& amp_before) {
    if (idx >= kPoolHopTotalPads) {
      return;
    }
    auto& slot = slots[idx];
    if (slot.last_mode != 0u) {
      slot.active_hold.Reset();
      slot.last_mode = 0u;
      slot.idle_hold_next = true;
    }
    slot.idle_before_80 = f80;
    slot.idle_before_84 = f84;
    slot.idle_before_88 = f88;
    slot.idle_amp_before = amp_before;
  }

  IdlePostAction EndIdle(size_t idx, const std::array<float, 6>& amp_after) {
    IdlePostAction out{};
    if (idx >= kPoolHopTotalPads) {
      out.paced_amps = amp_after;
      return out;
    }
    auto& slot = slots[idx];
    for (size_t k = 0; k < 6u; ++k) {
      out.paced_amps[k] = PoolHalfStepDecay(slot.idle_amp_before[k], amp_after[k]);
    }
    out.restore_counters = slot.idle_hold_next;
    slot.idle_hold_next = !slot.idle_hold_next;
    out.f80 = slot.idle_before_80;
    out.f84 = slot.idle_before_84;
    out.f88 = slot.idle_before_88;
    return out;
  }
};

inline std::optional<float> PoolPaceLinearStep(
    float before, float after, float expected_step_30) {
  if (!std::isfinite(before) || !std::isfinite(after) ||
      !std::isfinite(expected_step_30) || expected_step_30 == 0.0f) {
    return std::nullopt;
  }
  const double delta = double(after) - double(before);
  const double tol = std::max(1e-5, std::fabs(double(expected_step_30)) * 0.05);
  if (std::fabs(delta - double(expected_step_30)) > tol) {
    return std::nullopt;
  }
  const float paced = float(double(before) + 0.5 * delta);
  if (!std::isfinite(paced)) {
    return std::nullopt;
  }
  return paced;
}

struct PoolPopupPacer60 {
  std::array<PoolStepHold60, kPoolHopPopupCount> age_holds{{
      {false}, {false}, {false}, {false}, {false}, {false}, {false}, {false},
  }};

  void Reset() {
    for (auto& h : age_holds) {
      h.Reset();
    }
  }

  void ResetSlot(size_t idx) {
    if (idx < kPoolHopPopupCount) {
      age_holds[idx].Reset();
    }
  }

  static std::array<float, 4> HalveSpawnVelocity(const std::array<float, 4>& vel) {
    std::array<float, 4> out = vel;
    for (size_t i = 0; i < 4u; ++i) {
      if (std::isfinite(out[i])) {
        out[i] *= 0.5f;
      }
    }
    return out;
  }

  static float PaceGravityVy(float before_vy, float after_vy, float gravity_30) {
    if (!std::isfinite(before_vy) || !std::isfinite(gravity_30) || !(gravity_30 > 0.0f)) {
      return after_vy;
    }
    if (before_vy <= 0.0f) {
      return after_vy;
    }
    const float paced = float(double(before_vy) - 0.25 * double(gravity_30));
    if (!std::isfinite(paced)) {
      return after_vy;
    }
    return paced < 0.0f ? 0.0f : paced;
  }

  void BeginAge(size_t idx, uint32_t age) {
    if (idx >= kPoolHopPopupCount) {
      return;
    }
    if (age == 0u) {
      age_holds[idx].Reset();
      return;
    }
    age_holds[idx].Begin(age);
  }

  std::optional<uint32_t> EndAge(size_t idx, uint32_t age_after) {
    if (idx >= kPoolHopPopupCount) {
      return std::nullopt;
    }
    if (age_after == 0u) {
      age_holds[idx].Reset();
      return std::nullopt;
    }
    return age_holds[idx].End(age_after);
  }
};

struct PoolTallyCadence60 {
  bool hold_next = false;

  void Reset() {
    hold_next = false;
  }

  bool ShouldSkipTick(uint32_t active_flag) {
    if (active_flag == 0u) {
      hold_next = false;
      return false;
    }
    const bool skip = hold_next;
    hold_next = !hold_next;
    return skip;
  }
};

}
