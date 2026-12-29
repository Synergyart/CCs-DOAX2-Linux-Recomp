#pragma once

#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <optional>

namespace doax2 {

constexpr uint32_t kJetSpeedCallerFrame = 0x82635D00u;
constexpr uint32_t kJetSpeedCallerSubstep = 0x82635BC0u;
constexpr uint32_t kJetPrevVelFrameOffset = 1088u;
constexpr uint32_t kJetPrevVelSubstepOffset = 1072u;
constexpr float kJetFrameFreq60 = 60.0f;
constexpr float kJetSubstepFreq60 = 240.0f;

struct JetSpeedCallerSpec {
  uint32_t prev_vel_offset;
  float freq;
};

struct JetVelocityFix {
  std::array<float, 3> vel;
  std::array<float, 3> accel;
};

struct JetSteerStepResult {
  double state;
  int32_t value;
};

inline std::optional<JetSpeedCallerSpec> JetSpeedCallerConfig(uint32_t caller_lr) {
  if (caller_lr == kJetSpeedCallerFrame) {
    return JetSpeedCallerSpec{kJetPrevVelFrameOffset, kJetFrameFreq60};
  }
  if (caller_lr == kJetSpeedCallerSubstep) {
    return JetSpeedCallerSpec{kJetPrevVelSubstepOffset, kJetSubstepFreq60};
  }
  return std::nullopt;
}

inline std::optional<JetVelocityFix> ComputeNative60JetVelocityFix(
    const std::array<float, 3>& raw_vel,
    const std::array<float, 3>& prev_vel,
    float freq) {
  if (!std::isfinite(freq) || !(freq > 0.0f)) {
    return std::nullopt;
  }
  JetVelocityFix out{};
  for (size_t i = 0; i < 3; ++i) {
    if (!std::isfinite(raw_vel[i]) || !std::isfinite(prev_vel[i])) {
      return std::nullopt;
    }
    const float v = raw_vel[i] * 2.0f;
    const float a = (v - prev_vel[i]) * freq;
    if (!std::isfinite(v) || !std::isfinite(a)) {
      return std::nullopt;
    }
    out.vel[i] = v;
    out.accel[i] = a;
  }
  return out;
}

inline std::optional<float> CancelNative60JetSpeedGameStep(float raw_speed, float game_step) {
  if (!std::isfinite(raw_speed) || !std::isfinite(game_step)) {
    return std::nullopt;
  }
  if (!(game_step > 0.0f)) {
    return std::nullopt;
  }
  const float fixed = raw_speed * 0.5f;
  if (!std::isfinite(fixed)) {
    return std::nullopt;
  }
  return fixed;
}

inline float HalfNative60JetLean(float before744, float after744) {
  if (std::isfinite(before744) && std::isfinite(after744)) {
    return before744 + (after744 - before744) * 0.5f;
  }
  return after744;
}

inline float ComputeNative60JetSteerTarget(float stick,
                                           float lean,
                                           float stick_weight,
                                           float lean_weight,
                                           float scale) {
  return float(float(std::fma(double(stick), double(stick_weight),
                              double(float(lean * lean_weight)))) *
               scale);
}

inline std::optional<JetSteerStepResult> StepNative60JetSteer(int32_t before796,
                                                               double prev_state,
                                                               float target,
                                                               float rate,
                                                               double round) {
  if (!std::isfinite(target) || !(rate > 0.0f && rate <= 1.0f) || !std::isfinite(round)) {
    return std::nullopt;
  }
  double state = prev_state;
  if (!std::isfinite(state) || std::fabs(state - double(before796)) >= 1.0) {
    state = double(before796);
  }
  const double original = double(before796) + (double(target) - double(before796)) * double(rate);
  const int32_t original_next = int32_t(original >= 0.0 ? original + round : original - round);
  if (original_next == before796) {
    return JetSteerStepResult{double(before796), before796};
  }
  const double response = double(rate);
  state += (double(target) - state) * (1.0 - std::sqrt(1.0 - response));
  int32_t value = int32_t(state >= 0.0 ? state + round : state - round);
  if ((original_next > before796 && value > original_next) ||
      (original_next < before796 && value < original_next)) {
    value = original_next;
    state = double(value);
  }
  return JetSteerStepResult{state, value};
}

inline float Native60JetBankRollScale() {
  return float((1.0 - std::sqrt(0.90)) / 0.10);
}

inline std::optional<float> PaceNative60JetBankRoll(float before, float after) {
  if (!std::isfinite(before) || !std::isfinite(after)) {
    return std::nullopt;
  }
  const float step = after - before;
  if (!std::isfinite(step)) {
    return std::nullopt;
  }
  const float paced = before + step * Native60JetBankRollScale();
  if (!std::isfinite(paced)) {
    return std::nullopt;
  }
  return paced;
}

inline std::optional<float> HalfNative60JetOmegaComponent(float value) {
  if (!std::isfinite(value)) {
    return std::nullopt;
  }
  const float halved = value * 0.5f;
  if (!std::isfinite(halved)) {
    return std::nullopt;
  }
  return halved;
}

inline std::optional<float> ResolveNative60PhysicsStepTarget(float current,
                                                             float original,
                                                             float tick_scale) {
  if (!std::isfinite(current) || !std::isfinite(original) || !std::isfinite(tick_scale)) {
    return std::nullopt;
  }
  const float halved = original * 0.5f;
  if (tick_scale == 0.5f) {
    if (std::fabs(current - original) <= 1e-7f) {
      return halved;
    }
    return std::nullopt;
  }
  if (std::fabs(current - halved) <= 1e-7f) {
    return original;
  }
  return std::nullopt;
}

}
