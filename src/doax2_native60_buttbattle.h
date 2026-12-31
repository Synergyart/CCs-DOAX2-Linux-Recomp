#pragma once

#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <utility>

namespace doax2 {

struct ButtStepHold60 {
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

struct ButtPhaseTimerHold60 {
  uint32_t last_state = ~0u;
  uint32_t before_state = ~0u;
  bool hold_next = true;
  bool initialized = false;
  uint32_t last_after = 0;
  uint32_t before = 0;
  bool hold_this_call = false;
  bool pre_bumped = false;

  void Reset() {
    last_state = ~0u;
    before_state = ~0u;
    hold_next = true;
    initialized = false;
    last_after = 0;
    before = 0;
    hold_this_call = false;
    pre_bumped = false;
  }

  static bool IsCountdownState(uint32_t state) {
    return state == 1u || state == 2u || state == 4u;
  }

  std::optional<uint32_t> Begin(uint32_t state, uint32_t current, uint32_t trigger_k) {
    before_state = state;
    before = current;
    pre_bumped = false;
    hold_this_call = false;
    if (IsCountdownState(state)) {
      if (current == 0u) {
        last_state = state;
        initialized = false;
        hold_next = true;
        last_after = 0u;
        return std::nullopt;
      }
      if (!initialized || state != last_state || current != last_after) {
        last_state = state;
        initialized = true;
        hold_next = true;
      }
      hold_this_call = hold_next;
      if (hold_this_call &&
          (current == 1u || (trigger_k > 0u && current == uint32_t(trigger_k + 1u)))) {
        pre_bumped = true;
        return uint32_t(current + 1u);
      }
      return std::nullopt;
    }
    if (state == 3u) {
      if (!initialized || state != last_state || current != last_after) {
        last_state = state;
        initialized = true;
        hold_next = true;
      }
      hold_this_call = hold_next;
      return std::nullopt;
    }
    Reset();
    last_state = state;
    before_state = state;
    return std::nullopt;
  }

  std::optional<uint32_t> End(uint32_t state, uint32_t after) {
    if (state != before_state) {
      pre_bumped = false;
      hold_this_call = false;
      if (IsCountdownState(state)) {
        last_state = state;
        initialized = (after != 0u);
        hold_next = true;
        last_after = after;
      } else if (state == 3u) {
        last_state = state;
        initialized = true;
        hold_next = true;
        last_after = after;
      } else {
        Reset();
        last_state = state;
      }
      return std::nullopt;
    }
    if (IsCountdownState(state)) {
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
    if (state == 3u) {
      const int32_t delta = int32_t(after - before);
      if (delta == 1) {
        hold_next = !hold_this_call;
        if (hold_this_call) {
          last_after = before;
          return before;
        }
        last_after = after;
        return std::nullopt;
      }
      if (after != before) {
        initialized = true;
        hold_next = true;
      }
      last_after = after;
      return std::nullopt;
    }
    Reset();
    last_state = state;
    return std::nullopt;
  }
};

struct ButtInputBuffer16 {
  std::array<int32_t, 16> hist_x{};
  std::array<int32_t, 16> hist_y{};

  void Reset() {
    hist_x.fill(0);
    hist_y.fill(0);
  }

  void BeforeShift(int32_t guest_x0, int32_t guest_y0) {
    hist_x[0] = guest_x0;
    hist_y[0] = guest_y0;
    for (size_t i = 15u; i > 0u; --i) {
      hist_x[i] = hist_x[i - 1u];
      hist_y[i] = hist_y[i - 1u];
    }
    hist_x[0] = 0;
    hist_y[0] = 0;
  }

  std::optional<std::pair<int32_t, int32_t>> AfterSample(int32_t new_x0, int32_t new_y0) {
    hist_x[0] = new_x0;
    hist_y[0] = new_y0;
    for (size_t i = 0u; i < 8u; ++i) {
      if (hist_x[i] != 0 || hist_y[i] != 0) {
        return std::nullopt;
      }
    }
    for (size_t k = 8u; k < 16u; ++k) {
      if (hist_x[k] != 0 || hist_y[k] != 0) {
        return std::pair<int32_t, int32_t>{hist_x[k], hist_y[k]};
      }
    }
    return std::nullopt;
  }
};

struct ButtFloatPhysicsState {
  float y = 0.0f;
  float vy = 0.0f;
  float rot_x = 0.0f;
  float rot_z = 0.0f;
  float vel_x = 0.0f;
  float vel_z = 0.0f;

  bool IsFinite() const {
    return std::isfinite(y) && std::isfinite(vy) && std::isfinite(rot_x) &&
           std::isfinite(rot_z) && std::isfinite(vel_x) && std::isfinite(vel_z);
  }
};

struct ButtFloatMidpointState60 {
  bool has_sim = false;
  bool next_is_hold = false;
  ButtFloatPhysicsState prev_sim{};
  ButtFloatPhysicsState cur_sim{};
  ButtFloatPhysicsState last_published{};

  void Reset() {
    has_sim = false;
    next_is_hold = false;
    prev_sim = {};
    cur_sim = {};
    last_published = {};
  }

  bool IsHoldTick() const {
    return has_sim && next_is_hold;
  }

  void SyncExternalState(const ButtFloatPhysicsState& cur, bool phys_enabled) {
    if (!phys_enabled || !cur.IsFinite()) {
      Reset();
      return;
    }
    if (!has_sim) {
      return;
    }
    if (std::fabs(cur.y - last_published.y) > 1e-5f ||
        std::fabs(cur.rot_x - last_published.rot_x) > 1e-5f ||
        std::fabs(cur.rot_z - last_published.rot_z) > 1e-5f) {
      Reset();
      return;
    }
    if (cur.vel_x != last_published.vel_x) {
      cur_sim.vel_x = cur.vel_x;
      last_published.vel_x = cur.vel_x;
    }
    if (cur.vel_z != last_published.vel_z) {
      cur_sim.vel_z = cur.vel_z;
      last_published.vel_z = cur.vel_z;
    }
    const float dvy = cur.vy - last_published.vy;
    if (dvy != 0.0f) {
      cur_sim.vy += dvy;
      last_published.vy = cur.vy;
    }
  }

  std::optional<ButtFloatPhysicsState> PrepareSimInput() const {
    if (!has_sim || next_is_hold) {
      return std::nullopt;
    }
    return cur_sim;
  }

  ButtFloatPhysicsState CommitSimStep(const ButtFloatPhysicsState& before,
                                      const ButtFloatPhysicsState& after) {
    if (!before.IsFinite() || !after.IsFinite()) {
      Reset();
      return after;
    }
    prev_sim = has_sim ? cur_sim : before;
    cur_sim = after;
    has_sim = true;
    next_is_hold = true;
    ButtFloatPhysicsState published = cur_sim;
    published.y = 0.5f * (prev_sim.y + cur_sim.y);
    published.rot_x = 0.5f * (prev_sim.rot_x + cur_sim.rot_x);
    published.rot_z = 0.5f * (prev_sim.rot_z + cur_sim.rot_z);
    last_published = published;
    return published;
  }

  ButtFloatPhysicsState ConsumeHoldTick() {
    next_is_hold = false;
    last_published = cur_sim;
    return cur_sim;
  }
};

inline int32_t ButtPaceYawStep(int32_t speed) {
  return speed > 1 ? (speed / 2) : speed;
}

struct ButtAiReactionEdge60 {
  uint32_t last_action_id = ~0u;
  bool consumed_frame1 = false;

  void Reset() {
    last_action_id = ~0u;
    consumed_frame1 = false;
  }

  bool ShouldSuppressReaction(uint32_t opp_action_id,
                              uint32_t opp_action_phase,
                              int32_t opp_anim_frame) {
    if (opp_action_phase != 1u || opp_anim_frame != 1) {
      consumed_frame1 = false;
      return false;
    }
    if (!consumed_frame1 || opp_action_id != last_action_id) {
      consumed_frame1 = true;
      last_action_id = opp_action_id;
      return false;
    }
    return true;
  }
};

inline std::optional<uint32_t> ButtDoubleHudFadeMax(uint32_t max_frames) {
  if (max_frames == 20u) {
    return 40u;
  }
  return std::nullopt;
}

struct ButtOutroExitFadeEdge60 {
  bool fired = false;

  void Reset() {
    fired = false;
  }

  bool ShouldSuppressDuplicateFade(int32_t cur_frame, uint16_t total_frames) {
    if (total_frames < 15u || cur_frame < int32_t(total_frames) - 15) {
      fired = false;
      return false;
    }
    if (cur_frame == int32_t(total_frames) - 15) {
      if (!fired) {
        fired = true;
        return false;
      }
      return true;
    }
    return false;
  }
};

}
