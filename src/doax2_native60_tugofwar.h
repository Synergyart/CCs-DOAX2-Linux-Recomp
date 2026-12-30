#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <optional>

namespace doax2 {

inline constexpr float kTugFallFovStep30 = 0.00069813174f;
inline constexpr float kTugFloatVelocityDamp30 = 0.8f;
inline constexpr size_t kTugRopeNodeCount = 41u;
inline constexpr uint32_t kTugLookbackMask = 0xCu;
inline constexpr int32_t kTugLookbackMaxAge60 = 12;
inline constexpr size_t kTugSplashSlotCount = 30u;

struct TugStepHold60 {
  bool countdown = true;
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
    if (countdown) {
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
    if (countdown) {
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
    const int32_t delta = int32_t(after - before);
    if (delta == 1 || delta == -1) {
      hold_next = !hold_this_call;
      if (hold_this_call) {
        last_after = before;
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

  std::optional<uint32_t> ObserveIncrement(uint32_t current) {
    if (current == 0u || !initialized ||
        (current != last_after && current != uint32_t(last_after + 1u))) {
      initialized = true;
      hold_next = true;
      last_after = current;
      return std::nullopt;
    }
    if (current == uint32_t(last_after + 1u)) {
      const bool hold = hold_next;
      hold_next = !hold_next;
      if (hold) {
        return last_after;
      }
      last_after = current;
      return std::nullopt;
    }
    return std::nullopt;
  }

  uint32_t OnInitFallthroughDecrement(uint32_t after) {
    const uint32_t restored = uint32_t(after + 1u);
    initialized = true;
    hold_next = false;
    last_after = restored;
    pre_bumped = false;
    return restored;
  }
};

struct TugMashBoostHold60 {
  int32_t carry_ticks = 0;

  void Reset() {
    carry_ticks = 0;
  }

  std::optional<float> Step(uint8_t phase,
                            uint32_t count_before,
                            uint32_t count_after,
                            float speed_after) {
    if ((phase != 4u && phase != 5u) || count_after == 0u || !std::isfinite(speed_after)) {
      Reset();
      return std::nullopt;
    }
    if (count_before == 0u) {
      carry_ticks = 0;
    }
    if (count_after > count_before && speed_after > 1.5f) {
      const int32_t credit = int32_t(std::min<uint32_t>(count_after - count_before, 8u));
      carry_ticks = std::min<int32_t>(carry_ticks + credit, 8);
      return std::nullopt;
    }
    if (speed_after > 1.5f) {
      if (carry_ticks > 0) {
        --carry_ticks;
        return std::nullopt;
      }
      return 1.0f;
    }
    if (carry_ticks > 0) {
      --carry_ticks;
      return 2.0f;
    }
    return std::nullopt;
  }
};

struct TugCpuMashOverride {
  uint32_t accum;
  uint32_t count;
  float speed;
};

struct TugCpuMashPacer60 {
  bool active_phase = false;
  bool hold_next = false;
  bool last_pulsed = false;

  void Reset() {
    active_phase = false;
    hold_next = false;
    last_pulsed = false;
  }

  std::optional<TugCpuMashOverride> Step(uint8_t phase_after,
                                         uint32_t accum_before,
                                         uint32_t count_before,
                                         float speed_after) {
    if (phase_after != 4u && phase_after != 5u) {
      Reset();
      return std::nullopt;
    }
    if (!active_phase) {
      active_phase = true;
      hold_next = false;
      last_pulsed = false;
    }
    const bool hold = hold_next;
    hold_next = !hold_next;
    if (!hold) {
      last_pulsed = std::isfinite(speed_after) && speed_after > 1.5f;
      return std::nullopt;
    }
    return TugCpuMashOverride{accum_before, count_before, last_pulsed ? 2.0f : 1.0f};
  }
};

struct TugAiCooldownHold60 {
  bool hold_next = true;
  bool initialized = false;
  int32_t last_cd = 0;
  int32_t before_cd = 0;
  bool hold_this_call = false;
  bool idle_gated = false;

  void Reset() {
    hold_next = true;
    initialized = false;
    last_cd = 0;
    before_cd = 0;
    hold_this_call = false;
    idle_gated = false;
  }

  std::optional<int32_t> Begin(int32_t cd, bool edge_active, bool allow_idle_gate) {
    before_cd = cd;
    idle_gated = false;
    if (cd < 0) {
      Reset();
      return std::nullopt;
    }
    if (cd == 0) {
      if (!allow_idle_gate || edge_active) {
        initialized = false;
        hold_next = true;
        hold_this_call = false;
        return std::nullopt;
      }
      if (!initialized || last_cd != 0) {
        initialized = true;
        hold_next = true;
      }
      hold_this_call = hold_next;
      hold_next = !hold_next;
      last_cd = 0;
      if (hold_this_call) {
        idle_gated = true;
        return 1;
      }
      return std::nullopt;
    }
    if (!initialized || cd != last_cd) {
      initialized = true;
      hold_next = true;
    }
    hold_this_call = hold_next;
    return std::nullopt;
  }

  std::optional<int32_t> End(int32_t after_cd) {
    if (idle_gated) {
      idle_gated = false;
      if (after_cd == 1) {
        last_cd = 0;
        return 0;
      }
      last_cd = after_cd;
      if (after_cd != 0) {
        initialized = true;
        hold_next = true;
      }
      return std::nullopt;
    }
    if (before_cd > 0 && after_cd == before_cd - 1) {
      hold_next = !hold_this_call;
      if (hold_this_call) {
        last_cd = before_cd;
        return before_cd;
      }
      last_cd = after_cd;
      return std::nullopt;
    }
    if (after_cd != before_cd) {
      initialized = true;
      hold_next = true;
    }
    last_cd = after_cd;
    return std::nullopt;
  }
};

struct TugInputHistoryEntry {
  uint32_t duration;
  uint32_t buttons;
  uint32_t edge;
};

inline uint32_t TugLookbackAgeMatch(const std::array<TugInputHistoryEntry, 16>& entries,
                                    uint32_t head,
                                    uint32_t mask = kTugLookbackMask,
                                    int32_t max_age = kTugLookbackMaxAge60) {
  if (max_age < 0) {
    return 0u;
  }
  uint32_t idx = head & 0xFu;
  int32_t age = int32_t(entries[idx].duration) - 1;
  if (age > max_age) {
    return 0u;
  }
  for (int step = 0; step < 16; ++step) {
    if ((entries[idx].edge & mask) != 0u) {
      return entries[idx].edge;
    }
    idx = (idx - 1u) & 0xFu;
    const int32_t dur = int32_t(entries[idx].duration);
    if (dur <= 0) {
      break;
    }
    age += dur;
    if (age > max_age) {
      break;
    }
  }
  return 0u;
}

struct TugRopeCfgCompensation {
  float gravity;
  float damping;
};

inline std::optional<TugRopeCfgCompensation> ComputeTugRopeCfgCompensation(float gravity_orig,
                                                                           float damping_orig,
                                                                           float game_step) {
  if (!std::isfinite(gravity_orig) || !std::isfinite(damping_orig) || !std::isfinite(game_step)) {
    return std::nullopt;
  }
  if (!(game_step > 0.0f && game_step < 1.0f)) {
    return std::nullopt;
  }
  if (!(damping_orig > 0.0f && damping_orig <= 1.0f)) {
    return std::nullopt;
  }
  const float comp_gravity = float(double(gravity_orig) / double(game_step));
  const float comp_damping = float(std::pow(double(damping_orig), double(game_step)));
  if (!std::isfinite(comp_gravity) || !std::isfinite(comp_damping)) {
    return std::nullopt;
  }
  return TugRopeCfgCompensation{comp_gravity, comp_damping};
}

struct TugRopeNodeState {
  std::array<float, 4> pos{};
  std::array<float, 4> prev_pos{};
  std::array<float, 4> vel{};
  std::array<float, 4> prev_vel{};
};

struct TugRopeMidpointState60 {
  bool has_sim = false;
  bool next_is_hold = false;
  std::array<TugRopeNodeState, kTugRopeNodeCount> prev_sim{};
  std::array<TugRopeNodeState, kTugRopeNodeCount> cur_sim{};

  void Reset() {
    has_sim = false;
    next_is_hold = false;
  }

  bool IsHoldTick() const {
    return has_sim && next_is_hold;
  }

  void CommitSimStep(const std::array<TugRopeNodeState, kTugRopeNodeCount>& after_sim) {
    if (!has_sim) {
      prev_sim = after_sim;
    } else {
      prev_sim = cur_sim;
    }
    cur_sim = after_sim;
    has_sim = true;
    next_is_hold = true;
  }

  void ConsumeHoldTick() {
    next_is_hold = false;
  }

  std::array<std::array<float, 4>, kTugRopeNodeCount> ComputeMidpointPositions(
      const std::array<uint32_t, kTugRopeNodeCount>& pinned,
      const std::array<std::array<float, 4>, kTugRopeNodeCount>& pin_pos) const {
    std::array<std::array<float, 4>, kTugRopeNodeCount> out{};
    for (size_t i = 0; i < kTugRopeNodeCount; ++i) {
      if (pinned[i] != 0u) {
        out[i] = pin_pos[i];
      } else {
        for (size_t c = 0; c < 4; ++c) {
          const float a = prev_sim[i].pos[c];
          const float b = cur_sim[i].pos[c];
          out[i][c] = (std::isfinite(a) && std::isfinite(b)) ? (0.5f * (a + b)) : b;
        }
      }
    }
    return out;
  }
};

inline std::optional<float> PaceTugFallFovStep(float before,
                                               float after,
                                               float step_30 = kTugFallFovStep30) {
  if (!std::isfinite(before) || !std::isfinite(after) || !std::isfinite(step_30) ||
      !(step_30 > 0.0f)) {
    return std::nullopt;
  }
  const float delta = after - before;
  if (std::fabs(delta + step_30) > 1e-6f) {
    return std::nullopt;
  }
  const float paced = float(double(before) - double(step_30) * 0.5);
  if (!std::isfinite(paced)) {
    return std::nullopt;
  }
  return paced;
}

inline uint16_t TugDoubleDurationU16(uint16_t duration) {
  if (duration == 0u) {
    return 0u;
  }
  const uint32_t doubled = uint32_t(duration) * 2u;
  return doubled > 0x7FFFu ? uint16_t(0x7FFFu) : uint16_t(doubled);
}

inline std::optional<float> PaceTugFloatVelocityDamp(float before,
                                                     float after,
                                                     float damp_30 = kTugFloatVelocityDamp30) {
  if (!std::isfinite(before) || !std::isfinite(after) || !std::isfinite(damp_30)) {
    return std::nullopt;
  }
  if (!(damp_30 > 0.0f && damp_30 <= 1.0f)) {
    return std::nullopt;
  }
  const double a = std::sqrt(double(damp_30));
  const float paced = float((a * double(before) + double(after)) / (a + 1.0));
  if (!std::isfinite(paced)) {
    return std::nullopt;
  }
  return paced;
}

inline constexpr bool IsTugSplashBoneSlot(size_t slot) {
  if (slot >= kTugSplashSlotCount) {
    return false;
  }
  const size_t bone = slot % 15u;
  return bone <= 3u || bone == 9u;
}

struct TugSplashHistory60 {
  bool has_prev2 = false;
  std::array<float, kTugSplashSlotCount> prev2_y{};
  std::array<float, kTugSplashSlotCount> prev1_y{};
  std::array<bool, kTugSplashSlotCount> substituted{};

  void Reset() {
    has_prev2 = false;
    substituted.fill(false);
  }

  std::array<float, kTugSplashSlotCount> Prepare(
      const std::array<float, kTugSplashSlotCount>& guest_prev_y,
      float water_y) {
    std::array<float, kTugSplashSlotCount> out = guest_prev_y;
    substituted.fill(false);
    if (has_prev2 && std::isfinite(water_y)) {
      for (size_t i = 0; i < kTugSplashSlotCount; ++i) {
        if (!IsTugSplashBoneSlot(i)) {
          continue;
        }
        const float y1 = guest_prev_y[i];
        const float y2 = prev2_y[i];
        if (std::isfinite(y1) && std::isfinite(y2) && y1 > water_y && y2 > y1) {
          out[i] = y2;
          substituted[i] = true;
        }
      }
    }
    prev1_y = guest_prev_y;
    return out;
  }

  std::optional<float> ResolveUntouched(size_t slot, float after_y) const {
    if (slot >= kTugSplashSlotCount || !substituted[slot]) {
      return std::nullopt;
    }
    if (after_y == prev2_y[slot]) {
      return prev1_y[slot];
    }
    return std::nullopt;
  }

  void Commit() {
    prev2_y = prev1_y;
    has_prev2 = true;
    substituted.fill(false);
  }
};

struct TugBannerPairedHold60 {
  struct EndAction {
    std::optional<uint32_t> store_remaining;
    std::optional<int32_t> store_elapsed;
  };

  TugStepHold60 rem_hold{true};
  int32_t elapsed_before = 0;
  int32_t rem_before = 0;
  bool tracking = false;
  bool was_pre_bumped = false;

  void Reset() {
    rem_hold.Reset();
    elapsed_before = 0;
    rem_before = 0;
    tracking = false;
    was_pre_bumped = false;
  }

  std::optional<uint32_t> Begin(int32_t elapsed, int32_t remaining) {
    elapsed_before = elapsed;
    rem_before = remaining;
    was_pre_bumped = false;
    if (remaining <= 0 || elapsed < 0) {
      rem_hold.Reset();
      tracking = false;
      return std::nullopt;
    }
    tracking = true;
    const auto pre = rem_hold.Begin(uint32_t(remaining));
    was_pre_bumped = rem_hold.pre_bumped;
    return pre;
  }

  EndAction End(uint32_t rem_after) {
    EndAction action{};
    if (!tracking) {
      return action;
    }
    tracking = false;
    const auto post = rem_hold.End(rem_after);
    if (post) {
      action.store_remaining = *post;
      action.store_elapsed = elapsed_before;
    } else if (was_pre_bumped && rem_after == uint32_t(rem_before)) {
      action.store_elapsed = elapsed_before;
    }
    was_pre_bumped = false;
    return action;
  }
};

struct TugWaterWipePacer60 {
  bool active = false;
  uint32_t expected_total = 0;
  bool sprite_hold_next = false;
  uint32_t sprite_before = 0;
  bool track_sprite = false;

  void Reset() {
    active = false;
    expected_total = 0;
    sprite_hold_next = false;
    sprite_before = 0;
    track_sprite = false;
  }

  std::optional<uint32_t> Begin(
      uint32_t rem, uint32_t total, uint32_t sprite_idx, bool paused) {
    track_sprite = false;
    if (rem == 0u || total == 0u) {
      Reset();
      return std::nullopt;
    }
    std::optional<uint32_t> doubled;
    if (rem == total && (!active || total != expected_total)) {
      const uint32_t scaled = (total > 0x3FFFFFFFu) ? 0x7FFFFFFFu : (total * 2u);
      active = true;
      expected_total = scaled;
      sprite_hold_next = false;
      doubled = scaled;
    }
    if (!paused) {
      sprite_before = sprite_idx;
      track_sprite = true;
    }
    return doubled;
  }

  std::optional<uint32_t> End(uint32_t rem_after, uint32_t sprite_after) {
    std::optional<uint32_t> restore_sprite;
    if (track_sprite) {
      track_sprite = false;
      if (sprite_after != sprite_before) {
        if (sprite_hold_next) {
          restore_sprite = sprite_before;
          sprite_hold_next = false;
        } else {
          sprite_hold_next = true;
        }
      }
    }
    if (rem_after == 0u) {
      active = false;
      expected_total = 0;
      sprite_hold_next = false;
    }
    return restore_sprite;
  }
};

}
