#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <optional>

namespace doax2 {

struct VolleyInterpDelta {
  float dx;
  float dz;
};

struct Native60VolleyInterpState {
  uint16_t last_delay = 0;
  bool second_substep = false;

  void Reset() {
    last_delay = 0;
    second_substep = false;
  }

  std::optional<VolleyInterpDelta> ComputeStep(uint16_t delay12, float raw_dx, float raw_dz) {
    if (delay12 == 0u || !std::isfinite(raw_dx) || !std::isfinite(raw_dz)) {
      Reset();
      return std::nullopt;
    }
    float scale = 0.5f;
    if (delay12 != last_delay) {
      last_delay = delay12;
      second_substep = false;
      scale = 0.5f;
    } else if (!second_substep) {
      second_substep = true;
      scale = float(delay12) / float(2u * uint32_t(delay12) - 1u);
    } else {
      scale = 0.5f;
    }
    const float dx = raw_dx * scale;
    const float dz = raw_dz * scale;
    if (!std::isfinite(dx) || !std::isfinite(dz)) {
      return std::nullopt;
    }
    return VolleyInterpDelta{dx, dz};
  }
};

inline std::optional<float> HalfVolleyBlockDelta(float before, float after) {
  if (!std::isfinite(before) || !std::isfinite(after)) {
    return std::nullopt;
  }
  const float delta = after - before;
  if (!std::isfinite(delta) || delta == 0.0f) {
    return std::nullopt;
  }
  const float fixed = before + delta * 0.5f;
  if (!std::isfinite(fixed)) {
    return std::nullopt;
  }
  return fixed;
}

inline std::optional<float> PaceVolleyBlockFallDamping(float before_vel,
                                                       float after_vel,
                                                       float damp_30) {
  if (!std::isfinite(before_vel) || !std::isfinite(after_vel) || !std::isfinite(damp_30)) {
    return std::nullopt;
  }
  if (!(damp_30 > 0.0f && damp_30 <= 1.0f)) {
    return std::nullopt;
  }
  const float expected_after = float(double(before_vel) * double(damp_30));
  const float tol = 1e-6f * std::max(1.0f, std::fabs(before_vel));
  if (std::fabs(after_vel - expected_after) > tol) {
    return std::nullopt;
  }
  const float paced = float(double(before_vel) * std::sqrt(double(damp_30)));
  if (!std::isfinite(paced)) {
    return std::nullopt;
  }
  return paced;
}

struct VolleyNetApproachFix {
  float z;
  uint32_t active;
};

inline std::optional<VolleyNetApproachFix> PaceVolleyBlockNetApproach(float before_z,
                                                                      float after_z,
                                                                      float step_30,
                                                                      float limit_pos,
                                                                      float limit_neg) {
  if (!std::isfinite(before_z) || !std::isfinite(after_z) || !std::isfinite(step_30) ||
      !std::isfinite(limit_pos) || !std::isfinite(limit_neg)) {
    return std::nullopt;
  }
  if (!(step_30 > 0.0f) || after_z == before_z) {
    return std::nullopt;
  }
  const float delta = after_z - before_z;
  if (std::fabs(delta) > step_30 + 1e-4f) {
    return std::nullopt;
  }
  const float half_step = step_30 * 0.5f;
  if (delta > 0.0f) {
    const float next_z = before_z + half_step;
    if (next_z >= limit_pos) {
      return VolleyNetApproachFix{limit_pos, 0u};
    }
    return VolleyNetApproachFix{next_z, 1u};
  }
  const float next_z = before_z - half_step;
  if (next_z <= limit_neg) {
    return VolleyNetApproachFix{limit_neg, 0u};
  }
  return VolleyNetApproachFix{next_z, 1u};
}

struct VolleyInputHistoryEntry {
  uint32_t duration;
  uint32_t buttons;
  uint32_t edge;
};

inline uint32_t QueryVolleyPreInput60(const std::array<VolleyInputHistoryEntry, 16>& entries,
                                      uint32_t head_index,
                                      uint8_t cached_state,
                                      uint32_t state_frames,
                                      uint8_t cached_side,
                                      uint8_t ball_side,
                                      uint32_t side_frames,
                                      uint8_t player_side) {
  int32_t max_lookback = 0;
  if (cached_state != 0u) {
    max_lookback = state_frames >= 12u ? 12 : int32_t(state_frames);
  } else {
    if (cached_side == ball_side || ball_side != player_side) {
      return 0u;
    }
    max_lookback = side_frames >= 6u ? 6 : int32_t(side_frames);
  }
  if (max_lookback < 4) {
    return 0u;
  }
  uint32_t idx = head_index & 0xFu;
  int32_t skip = 4;
  for (int step = 0; step < 16; ++step) {
    const int32_t dur = int32_t(entries[idx].duration);
    if (dur <= 0) {
      return 0u;
    }
    if (skip < dur) {
      break;
    }
    skip -= dur;
    idx = (idx - 1u) & 0xFu;
  }
  if (skip >= int32_t(entries[idx].duration)) {
    return 0u;
  }
  int32_t age = (int32_t(entries[idx].duration) - skip) + 2;
  for (int step = 0; step < 16 && age <= max_lookback; ++step) {
    const uint32_t mask = entries[idx].edge & 0xF00u;
    if (mask != 0u) {
      return mask;
    }
    idx = (idx - 1u) & 0xFu;
    const int32_t dur = int32_t(entries[idx].duration);
    if (dur <= 0) {
      break;
    }
    age += dur;
  }
  return 0u;
}

struct Native60VolleyHoldTimer {
  bool tracking = false;
  bool next_is_hold = true;
  uint32_t expected_count = 0;

  void Reset() {
    tracking = false;
    next_is_hold = true;
    expected_count = 0;
  }

  std::optional<uint32_t> PreCall(bool request_active, uint32_t current_count) {
    if (!request_active) {
      Reset();
      return std::nullopt;
    }
    if (!tracking || current_count != expected_count) {
      tracking = true;
      next_is_hold = true;
    }
    const bool hold = next_is_hold;
    next_is_hold = !next_is_hold;
    if (hold) {
      expected_count = current_count;
      return uint32_t(current_count - 1u);
    }
    expected_count = current_count + 1u;
    return std::nullopt;
  }

  void PostCall(bool request_active_after) {
    if (!request_active_after) {
      Reset();
    }
  }
};

struct Native60VolleyDebouncePacer {
  bool tracking = false;
  bool hold_next = true;
  uint16_t expected = 0;

  void Reset() {
    tracking = false;
    hold_next = true;
    expected = 0;
  }

  std::optional<uint16_t> PostCall(bool touch_processed, uint16_t before, uint16_t after) {
    if (touch_processed) {
      if (after == 1u) {
        tracking = true;
        hold_next = false;
        expected = 0u;
        return uint16_t(0u);
      }
      Reset();
      return std::nullopt;
    }
    if (after == before) {
      return std::nullopt;
    }
    if (after != uint16_t(before + 1u)) {
      Reset();
      return std::nullopt;
    }
    if (!tracking || before != expected) {
      tracking = true;
      hold_next = true;
    }
    const bool hold = hold_next;
    hold_next = !hold_next;
    if (hold) {
      expected = before;
      return before;
    }
    expected = after;
    return std::nullopt;
  }
};

struct Native60VolleyTurnCarry {
  int32_t carry = 0;

  void Reset() {
    carry = 0;
  }

  uint32_t ApplyHalfStep(uint32_t yaw_after_full_step, int32_t full_step) {
    const int64_t total = int64_t(full_step) + int64_t(carry);
    const int32_t half = int32_t(total / 2);
    carry = int32_t(total - int64_t(half) * 2);
    const int32_t undo = full_step - half;
    return uint32_t(yaw_after_full_step - uint32_t(undo));
  }
};

inline uint16_t HalfVolleyYawMaxStep(uint16_t max_step) {
  if (max_step == 0u || max_step >= 0x8000u) {
    return max_step;
  }
  const uint16_t halved = uint16_t(max_step >> 1);
  return halved > 0u ? halved : uint16_t(1u);
}

inline int32_t WrapVolleyYawDiff16(uint32_t cur_yaw, uint32_t target_yaw) {
  const uint32_t diff = (target_yaw - cur_yaw) & 0xFFFFu;
  return diff > 0x8000u ? int32_t(diff) - 65536 : int32_t(diff);
}

inline uint32_t ComputeVolleyHeadingBlendYaw(uint32_t cur_yaw,
                                             uint32_t target_yaw,
                                             uint16_t blend14,
                                             bool held_first_substep) {
  if (blend14 == 0u) {
    return cur_yaw;
  }
  const int32_t diff = WrapVolleyYawDiff16(cur_yaw, target_yaw);
  const uint32_t divisor =
      held_first_substep ? (2u * uint32_t(blend14)) : (2u * uint32_t(blend14) - 1u);
  const int32_t step = int32_t(float(diff) / float(divisor));
  return uint32_t(cur_yaw + uint32_t(step));
}

struct Native60VolleyCrouchTimer {
  bool tracking = false;
  bool hold_next = false;
  uint32_t expected_count = 0;

  void Reset() {
    tracking = false;
    hold_next = false;
    expected_count = 0;
  }

  std::optional<uint32_t> PreCall(uint32_t state, uint32_t count) {
    if (state != 2u) {
      Reset();
      return std::nullopt;
    }
    if (!tracking || count != expected_count) {
      tracking = true;
      hold_next = true;
    }
    const bool hold = hold_next;
    hold_next = !hold_next;
    if (hold) {
      expected_count = count;
      return uint32_t(count - 1u);
    }
    expected_count = count + 1u;
    return std::nullopt;
  }

  std::optional<uint32_t> PostCall(uint32_t state_before,
                                   uint32_t state_after,
                                   uint32_t count_after) {
    if (state_before != 2u && state_after == 2u && count_after == 1u) {
      tracking = true;
      hold_next = false;
      expected_count = 0u;
      return uint32_t(0u);
    }
    if (state_after != 2u) {
      Reset();
    }
    return std::nullopt;
  }
};

struct Native60VolleyBlockTouchGate {
  bool has_prev = false;
  float prev_ball_time = 0.0f;

  void Reset() {
    has_prev = false;
    prev_ball_time = 0.0f;
  }

  bool ShouldSample(float ball_time) {
    if (!std::isfinite(ball_time)) {
      Reset();
      return true;
    }
    const float cur_floor = std::floor(ball_time);
    if (!has_prev) {
      has_prev = true;
      prev_ball_time = ball_time;
      return ball_time == cur_floor || cur_floor >= 1.0f;
    }
    const float prev_floor = std::floor(prev_ball_time);
    if (ball_time < prev_ball_time) {
      prev_ball_time = ball_time;
      return ball_time == cur_floor || cur_floor >= 1.0f;
    }
    prev_ball_time = ball_time;
    return cur_floor > prev_floor;
  }
};

struct Native60VolleySpikeJumpPacer {
  bool tracking = false;
  bool hold_next = false;
  uint8_t expected = 0;
  bool pre_held = false;
  uint8_t before_val = 0;

  void Reset() {
    tracking = false;
    hold_next = false;
    expected = 0;
    pre_held = false;
    before_val = 0;
  }

  std::optional<uint8_t> PreCall(bool will_increment, uint8_t current) {
    pre_held = false;
    before_val = current;
    if (!will_increment) {
      if (current == 0u) {
        Reset();
      }
      return std::nullopt;
    }
    if (current == 0u || !tracking || current != expected) {
      tracking = true;
      hold_next = false;
    }
    const bool hold = hold_next;
    hold_next = !hold_next;
    if (hold && current > 0u) {
      pre_held = true;
      expected = current;
      return uint8_t(current - 1u);
    }
    expected = uint8_t(current + 1u);
    return std::nullopt;
  }

  std::optional<uint8_t> PostCall(uint8_t after, uint8_t attack_state_after) {
    if (pre_held && after == uint8_t(before_val - 1u)) {
      hold_next = true;
      pre_held = false;
      return before_val;
    }
    const bool was_pre_held = pre_held;
    pre_held = false;
    if (attack_state_after != 2u) {
      Reset();
    } else if (!was_pre_held && after == 0u) {
      Reset();
    }
    return std::nullopt;
  }
};

struct VolleySlowMoCorrection {
  uint16_t counter;
  float value;
};

struct Native60VolleySlowMoPacer {
  bool hold = false;

  void Reset() {
    hold = false;
  }

  std::optional<VolleySlowMoCorrection> PostCall(uint8_t active_before,
                                                 uint16_t counter_before,
                                                 float value_before,
                                                 float ramp_before,
                                                 uint8_t active_after,
                                                 uint16_t counter_after,
                                                 uint16_t duration_after,
                                                 float value_after,
                                                 float ramp_after,
                                                 float published_modifier) {
    if (active_after == 0u) {
      hold = false;
      return std::nullopt;
    }
    if ((active_before == 0u || counter_before != 0u) && counter_after == 1u &&
        duration_after > 0u) {
      if (std::isfinite(published_modifier) && std::isfinite(ramp_after) &&
          std::isfinite(value_after) &&
          value_after == float(published_modifier + ramp_after)) {
        hold = true;
        return VolleySlowMoCorrection{0u, float(published_modifier + ramp_after * 0.5f)};
      }
      hold = false;
      return std::nullopt;
    }
    if (active_before != 0u && counter_after == uint16_t(counter_before + 1u) &&
        std::isfinite(value_before) && std::isfinite(ramp_before) &&
        std::isfinite(value_after) && value_after == float(value_before + ramp_before)) {
      hold = !hold;
      return VolleySlowMoCorrection{
          hold ? counter_before : counter_after,
          float(value_before + ramp_before * 0.5f)};
    }
    if (counter_after != counter_before || value_after != value_before) {
      hold = false;
    }
    return std::nullopt;
  }
};

enum class VolleyAiScheduler : uint8_t {
  k9D28 = 0,
  k97F0 = 1,
  k9A30 = 2,
};

inline int SelectVolleyAiActiveSlot(VolleyAiScheduler kind,
                                    uint32_t plan_state,
                                    uint16_t delay10,
                                    uint16_t delay12,
                                    uint16_t blend14) {
  if (kind == VolleyAiScheduler::k9D28) {
    if (delay10 != 0u) return 0;
    if (delay12 != 0u) return 1;
    return -1;
  }
  switch (plan_state) {
    case 0:
    case 1:
      if (delay12 != 0u) return 1;
      if (delay10 != 0u) return 0;
      return -1;
    case 2:
      return delay12 != 0u ? 1 : -1;
    case 3:
      if (delay10 != 0u) return 0;
      if (delay12 != 0u) return 1;
      return -1;
    case 4:
      if (kind != VolleyAiScheduler::k9A30) return -1;
      if (blend14 != 0u) return 2;
      if (delay10 != 0u) return 0;
      if (delay12 != 0u) return 1;
      return -1;
    default:
      return -1;
  }
}

struct VolleyAiCountdownDecision {
  bool hold;
  std::optional<uint16_t> pre_store;
};

struct Native60VolleyAiCountdownSlot {
  bool active = false;
  bool hold_next = true;
  uint16_t expected = 0;
  uint64_t last_seen_update = ~0ull;
  uint64_t last_advance_update = ~0ull;

  void Reset() {
    active = false;
    hold_next = true;
    expected = 0;
    last_seen_update = ~0ull;
    last_advance_update = ~0ull;
  }

  VolleyAiCountdownDecision PreCall(uint16_t current, uint64_t engine_update) {
    if (current == 0u) {
      Reset();
      return VolleyAiCountdownDecision{false, std::nullopt};
    }
    if (!active || current != expected) {
      active = true;
      hold_next = true;
      last_seen_update = ~0ull;
      last_advance_update = ~0ull;
    }
    const bool same_update = (last_seen_update == engine_update);
    const bool adv_too_soon =
        (last_advance_update != ~0ull && engine_update < last_advance_update + 2u);
    const bool hold = same_update || adv_too_soon || hold_next;
    if (hold) {
      if (!same_update) {
        last_seen_update = engine_update;
        hold_next = false;
      }
      expected = current;
      const uint16_t bumped = current < 0xFFFFu ? uint16_t(current + 1u) : current;
      return VolleyAiCountdownDecision{true, bumped};
    }
    last_seen_update = engine_update;
    last_advance_update = engine_update;
    hold_next = true;
    expected = uint16_t(current - 1u);
    if (expected == 0u) {
      active = false;
    }
    return VolleyAiCountdownDecision{false, std::nullopt};
  }

  std::optional<uint16_t> PostCall(uint16_t before, uint16_t after, bool held_pre_bump) {
    if (held_pre_bump && before < 0xFFFFu && after == uint16_t(before + 1u)) {
      hold_next = true;
      expected = before;
      return before;
    }
    if (after == 0u) {
      active = false;
      hold_next = true;
      expected = 0u;
    }
    return std::nullopt;
  }
};

struct HeldCounterEndResult {
  std::optional<uint32_t> store;
  bool held;
};

struct Native60HeldCounterSlot {
  bool is_countdown = false;
  bool hold_next = true;
  bool initialized = false;
  uint32_t last_after = 0;
  uint32_t before = 0;
  bool hold_this_call = false;
  bool pre_bumped = false;

  std::optional<uint32_t> Begin(uint32_t current) {
    before = current;
    pre_bumped = false;
    if (is_countdown) {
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
    hold_this_call = hold_next;
    return std::nullopt;
  }

  HeldCounterEndResult End(uint32_t after) {
    if (is_countdown) {
      if (pre_bumped) {
        pre_bumped = false;
        if (after == before) {
          hold_next = !hold_this_call;
          last_after = before;
          return HeldCounterEndResult{std::nullopt, true};
        }
        if (after == uint32_t(before + 1u)) {
          last_after = before;
          return HeldCounterEndResult{before, false};
        }
        initialized = (after != 0u);
        hold_next = true;
        last_after = after;
        return HeldCounterEndResult{std::nullopt, false};
      }
      if (before == 0u) {
        initialized = (after != 0u);
        hold_next = true;
        last_after = after;
        return HeldCounterEndResult{std::nullopt, false};
      }
      const int32_t delta = int32_t(after - before);
      if (delta == -1) {
        hold_next = !hold_this_call;
        if (hold_this_call) {
          last_after = before;
          return HeldCounterEndResult{before, true};
        }
        last_after = after;
        if (after == 0u) {
          initialized = false;
          hold_next = true;
        }
        return HeldCounterEndResult{std::nullopt, false};
      }
      if (after != before) {
        initialized = (after != 0u);
        hold_next = true;
      }
      last_after = after;
      return HeldCounterEndResult{std::nullopt, false};
    }
    const int32_t delta = int32_t(after - before);
    if (delta == 1 || delta == -1) {
      hold_next = !hold_this_call;
      if (hold_this_call) {
        last_after = before;
        return HeldCounterEndResult{before, true};
      }
      last_after = after;
      return HeldCounterEndResult{std::nullopt, false};
    }
    if (after != before) {
      hold_next = true;
    }
    last_after = after;
    return HeldCounterEndResult{std::nullopt, false};
  }
};

}
