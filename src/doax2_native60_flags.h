#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <optional>

namespace doax2 {

inline constexpr uint32_t kFlagsGameAddr = 0x8398A4A0u;
inline constexpr uint32_t kFlagsActiveFlagAddr = 0x8398A528u;
inline constexpr uint32_t kFlagsPayoutRollerAddr = 0x82E53B24u;
inline constexpr uint32_t kFlagsPayoutWaitTimerAddr = 0x8341F984u;
inline constexpr uint32_t kFlagsPayoutSubStateAddr = 0x8341F9F8u;
inline constexpr float kFlagsGaugeFloor = -0.01f;

inline bool FlagsIsPaused(uint8_t pause_a, uint8_t pause_b) {
  return pause_a == 1u || pause_b == 1u;
}

struct FlagsClockPreAdjust {
  std::optional<float> clock_a;
  std::optional<float> clock_b;
  bool transition = false;
  uint32_t next_state = 0;
};

struct FlagsClockPostAdjust {
  std::optional<float> clock_a;
  std::optional<float> clock_b;
};

inline FlagsClockPreAdjust FlagsStateClockBegin(
    uint32_t state, uint32_t next, float clock_a, float clock_b, bool paused) {
  FlagsClockPreAdjust out{};
  out.next_state = next;
  if (paused) {
    return out;
  }
  if (state != next) {
    out.transition = (next >= 1u && next <= 6u);
    return out;
  }
  if (state >= 1u && state <= 6u) {
    if (std::isfinite(clock_a)) {
      out.clock_a = float(double(clock_a) - 0.5);
    }
    if (state == 4u && std::isfinite(clock_b)) {
      out.clock_b = float(double(clock_b) - 0.5);
    }
  }
  return out;
}

inline FlagsClockPostAdjust FlagsStateClockEnd(
    const FlagsClockPreAdjust& pre, float after_a, float after_b) {
  FlagsClockPostAdjust out{};
  if (!pre.transition) {
    return out;
  }
  if (std::isfinite(after_a) && after_a == 1.0f) {
    out.clock_a = 0.5f;
  }
  if (pre.next_state == 4u && std::isfinite(after_b) && after_b == 1.0f) {
    out.clock_b = 0.5f;
  }
  return out;
}

struct FlagsStepHold60 {
  bool hold_next = true;
  bool initialized = false;
  uint32_t last_after = 0;
  uint32_t before = 0;
  bool hold_this_call = false;
  bool pre_bumped = false;

  void Reset() {
    hold_next = true;
    initialized = false;
    last_after = 0;
    before = 0;
    hold_this_call = false;
    pre_bumped = false;
  }

  std::optional<uint32_t> Begin(uint32_t current) {
    before = current;
    pre_bumped = false;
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

  std::optional<uint32_t> End(uint32_t after) {
    if (pre_bumped) {
      pre_bumped = false;
      if (after == before) {
        hold_next = false;
        last_after = before;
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
};

struct FlagsCpuTimerHold60 {
  bool hold_next = true;
  bool held_zero = false;

  void Reset() {
    hold_next = true;
    held_zero = false;
  }

  std::optional<uint32_t> Begin(uint32_t current) {
    held_zero = false;
    const bool hold = hold_next;
    hold_next = !hold_next;
    if (!hold) {
      return std::nullopt;
    }
    if (current == 0u) {
      held_zero = true;
      return uint32_t(2u);
    }
    if (current < 0xFFFFFFFFu) {
      return uint32_t(current + 1u);
    }
    return std::nullopt;
  }

  std::optional<uint32_t> End(uint32_t after) {
    if (held_zero) {
      held_zero = false;
      if (after == 1u) {
        return uint32_t(0u);
      }
    }
    return std::nullopt;
  }
};

inline float PaceFlagsGauge60(
    float before, float after, float decay, float cpu_strength, bool is_cpu) {
  if (!std::isfinite(before) || !std::isfinite(after) || !std::isfinite(decay) ||
      !(decay >= 0.0f)) {
    return after;
  }
  const float raw_decayed = std::max(kFlagsGaugeFloor, float(double(before) - double(decay)));
  float gain = float(double(after) - double(raw_decayed));
  if (!std::isfinite(gain) || gain < 1e-6f) {
    gain = 0.0f;
  }
  if (is_cpu && std::isfinite(cpu_strength) && cpu_strength > 0.0f &&
      cpu_strength != 1.0f && gain > 0.0f) {
    gain = float(double(gain) * double(cpu_strength));
  }
  const float paced_decayed =
      std::max(kFlagsGaugeFloor, float(double(before) - 0.5 * double(decay)));
  const float result = float(double(paced_decayed) + double(gain));
  return std::isfinite(result) ? result : after;
}

struct FlagsPayoutRollerCadence60 {
  bool hold_next = false;

  void Reset() {
    hold_next = false;
  }

  bool ShouldSkipTick(uint32_t row_idx, uint32_t row_count, uint32_t skip_flag) {
    if (skip_flag != 0u || row_idx >= row_count) {
      hold_next = false;
      return false;
    }
    const bool skip = hold_next;
    hold_next = !hold_next;
    return skip;
  }
};

inline std::optional<float> FlagsBannerTimerHalve60(float mid, float after) {
  if (!std::isfinite(mid) || !std::isfinite(after) || !(mid > 0.0f)) {
    return std::nullopt;
  }
  const double delta = double(mid) - double(after);
  if (std::fabs(delta - 1.0) > 1e-4) {
    return std::nullopt;
  }
  const float paced = float(double(mid) - 0.5);
  if (!std::isfinite(paced)) {
    return std::nullopt;
  }
  return paced;
}

struct FlagsKeyframePlan {
  bool blend_active = false;
  float fraction = 0.0f;
  bool clamp_clock_to_one = false;
};

inline FlagsKeyframePlan FlagsKeyframeEvalPlan(uint32_t state, float clock) {
  FlagsKeyframePlan plan{};
  if (state != 5u || !std::isfinite(clock)) {
    return plan;
  }
  if (clock < 1.0f) {
    plan.clamp_clock_to_one = true;
    return plan;
  }
  if (clock < 120.0f) {
    const float frac = clock - std::floor(clock);
    if (frac > 0.0f && frac < 1.0f) {
      plan.blend_active = true;
      plan.fraction = frac;
    }
  }
  return plan;
}

inline int8_t PaceFlagsFootstepCooldown(int8_t before, int8_t after) {
  if (before >= 0 && after == -15) {
    return int8_t(-30);
  }
  return after;
}

struct FlagsRootMotionParams {
  float min_step;
  float max_step;
  uint32_t min_steady_carry;
  uint32_t min_steady_spread;
  uint32_t spread_frames;
};

inline constexpr FlagsRootMotionParams FlagsRootMotionConfig(bool scaled_60hz) {
  if (scaled_60hz) {
    return FlagsRootMotionParams{0.01f, 0.15f, 6u, 4u, 16u};
  }
  return FlagsRootMotionParams{0.02f, 0.3f, 3u, 2u, 8u};
}

}
