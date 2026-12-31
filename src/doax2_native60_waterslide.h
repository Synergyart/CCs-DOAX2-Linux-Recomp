#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <numbers>
#include <optional>

namespace doax2 {

inline constexpr uint32_t kWaterSlideActiveFlagAddr = 0x834204BCu;
inline constexpr uint32_t kWaterSlideMinigameIdAddr = 0x833B7454u;
inline constexpr uint32_t kWaterSlideMinigameId = 4u;
inline constexpr uint32_t kWaterSlidePauseFlagAddr = 0x833B74B1u;
inline constexpr uint32_t kWaterSlideGlobalPauseAddr = 0x82E2DD3Cu;
inline constexpr uint32_t kWaterSlideFrameDivisorAddr = 0x82B85498u;

inline constexpr uint32_t kWaterSlideMgrAddr = 0x8395794Cu;
inline constexpr uint32_t kWaterSlideMgrPhaseOffset = 0u;
inline constexpr uint32_t kWaterSlideMgrSubStateOffset = 4u;
inline constexpr uint32_t kWaterSlideMgrTimerOffset = 8u;
inline constexpr uint32_t kWaterSlideMgrWinFlagOffset = 12u;

inline constexpr uint32_t kWaterSlideStateAddr = 0x83957D00u;
inline constexpr uint32_t kWaterSlideStateTrackSOffset = 48u;
inline constexpr uint32_t kWaterSlideStateTrackTOffset = 52u;
inline constexpr uint32_t kWaterSlideStateLeanMagOffset = 56u;
inline constexpr uint32_t kWaterSlideStateOnSlideOffset = 68u;

inline constexpr uint32_t kWaterSlideProxyPhysAddr = 0x83957D80u;
inline constexpr uint32_t kWaterSlideProxyCharAddr = 0x83957E00u;
inline constexpr uint32_t kWaterSlideProxyPosOffset = 0u;
inline constexpr uint32_t kWaterSlideProxyUpOffset = 64u;
inline constexpr uint32_t kWaterSlideProxyFwdOffset = 80u;
inline constexpr uint32_t kWaterSlideProxyRotOffset = 96u;

inline constexpr uint32_t kWaterSlidePlayer0Addr = 0x833B8520u;
inline constexpr uint32_t kWaterSlidePlayerPosOffset = 12u;
inline constexpr uint32_t kWaterSlidePlayerRotOffset = 32u;
inline constexpr uint32_t kWaterSlidePlayerAnimAOffset = 52u;
inline constexpr uint32_t kWaterSlidePlayerAnimBOffset = 54u;
inline constexpr uint32_t kWaterSlidePlayerAnimFlagAOffset = 56u;
inline constexpr uint32_t kWaterSlidePlayerAnimFlagBOffset = 57u;
inline constexpr uint32_t kWaterSlidePlayerPoseFrameAOffset = 116u;
inline constexpr uint32_t kWaterSlidePlayerPoseFrameBOffset = 120u;
inline constexpr uint32_t kWaterSlidePlayerPoseBlendOffset = 124u;

inline constexpr uint32_t kWaterSlidePayoutWaitTimerAddr = 0x8341F984u;
inline constexpr uint32_t kWaterSlidePayoutSubStateAddr = 0x8341F9F8u;

inline constexpr uint32_t kWaterSlideAudioStateAddr = 0x83957E80u;
inline constexpr uint32_t kWaterSlideAudioPrevLateralOffset = 28u;
inline constexpr uint32_t kWaterSlideAudioVoiceCooldownOffset = 32u;

inline constexpr uint32_t kWaterSlideChuteUvAddr = 0x839857D0u;
inline constexpr uint32_t kWaterSlideChuteUvMirrorAddr = 0x83C72C98u;
inline constexpr uint32_t kWaterSlideCausticsIndexAddr = 0x83985694u;
inline constexpr uint32_t kWaterSlideCausticsModulus = 40u;
inline constexpr uint32_t kWaterSlideRippleSimObjectAddr = 0x83C73630u;
inline constexpr uint32_t kWaterSlideCamCutBlendTimerAddr = 0x83983EC4u;

inline constexpr uint32_t kWaterSlidePadUseArrayAddr = 0x83426238u;
inline constexpr uint32_t kWaterSlidePadIndexAddr = 0x83426248u;
inline constexpr uint32_t kWaterSlidePadSingleAddr = 0x839848D8u;
inline constexpr uint32_t kWaterSlidePadArrayBaseAddr = 0x834A3508u;
inline constexpr uint32_t kWaterSlidePadStride = 44u;
inline constexpr uint32_t kWaterSlidePadEdgeOffset = 8u;
inline constexpr uint32_t kWaterSlidePadEdgeMask = 0x000F000Fu;

inline constexpr float kWaterSlideLeanLerpScale60 = 0.52786405f;
inline constexpr float kWaterSlideMaxTrackStepPerSim = 5.0f;

inline constexpr uint16_t kWaterSlideAnimIdle = 11292u;
inline constexpr uint16_t kWaterSlideAnimLeanFront = 11302u;
inline constexpr uint16_t kWaterSlideAnimLeanBack = 11303u;
inline constexpr uint16_t kWaterSlideAnimLeanLeft = 11304u;
inline constexpr uint16_t kWaterSlideAnimLeanRight = 11305u;
inline constexpr uint16_t kWaterSlideAnimNone = 0xFFFFu;

inline float WrapWaterSlideAngleDelta(float delta) {
  constexpr float kPi = std::numbers::pi_v<float>;
  constexpr float kTwoPi = 2.0f * kPi;
  if (!std::isfinite(delta)) return 0.0f;
  delta = std::fmod(delta + kPi, kTwoPi);
  if (delta < 0.0f) delta += kTwoPi;
  return delta - kPi;
}

inline float LerpWaterSlideAngle(float a, float b, float t) {
  return a + t * WrapWaterSlideAngleDelta(b - a);
}

inline std::array<float, 3> LerpNormalizedVec3(const std::array<float, 3>& a,
                                               const std::array<float, 3>& b,
                                               float t) {
  std::array<float, 3> out{
      a[0] + t * (b[0] - a[0]),
      a[1] + t * (b[1] - a[1]),
      a[2] + t * (b[2] - a[2]),
  };
  const float len_sq = out[0] * out[0] + out[1] * out[1] + out[2] * out[2];
  if (len_sq > 1e-12f) {
    const float inv = 1.0f / std::sqrt(len_sq);
    out[0] *= inv;
    out[1] *= inv;
    out[2] *= inv;
    return out;
  }
  const float b_sq = b[0] * b[0] + b[1] * b[1] + b[2] * b[2];
  if (b_sq > 1e-12f) {
    const float inv = 1.0f / std::sqrt(b_sq);
    return {b[0] * inv, b[1] * inv, b[2] * inv};
  }
  return b;
}

class WaterSlideStepHold60 {
 public:
  explicit constexpr WaterSlideStepHold60(bool count_up = false,
                                          uint32_t target_value = 0u,
                                          uint32_t guard_value = ~0u)
      : count_up_(count_up),
        target_value_(target_value),
        guard_value_(guard_value) {}

  std::optional<uint32_t> Begin(uint32_t current) {
    if (count_up_) {
      if (current >= target_value_) {
        Reset();
        return std::nullopt;
      }
      if (!has_last_ || current != last_after_) {
        hold_next_ = true;
      }
      active_ = true;
      holding_ = hold_next_;
      hold_next_ = !hold_next_;
      before_ = current;
      if (holding_ && current + 1u == target_value_ && current > 0u) {
        pre_ = current - 1u;
        return pre_;
      }
      pre_ = current;
      return std::nullopt;
    }

    if (current == 0u) {
      Reset();
      return std::nullopt;
    }
    if (!has_last_ || current != last_after_) {
      hold_next_ = true;
    }
    active_ = true;
    holding_ = hold_next_;
    hold_next_ = !hold_next_;
    before_ = current;
    if (holding_ && (current == 1u ||
                     (guard_value_ != ~0u && current == guard_value_ + 1u))) {
      pre_ = current + 1u;
      return pre_;
    }
    pre_ = current;
    return std::nullopt;
  }

  std::optional<uint32_t> End(uint32_t after) {
    if (!active_) {
      return std::nullopt;
    }
    active_ = false;
    if (!holding_) {
      last_after_ = after;
      has_last_ = true;
      return std::nullopt;
    }
    holding_ = false;
    if (count_up_) {
      if (after == pre_ + 1u || (pre_ != before_ && after == pre_)) {
        last_after_ = before_;
        has_last_ = true;
        return before_;
      }
      last_after_ = after;
      has_last_ = true;
      hold_next_ = true;
      return std::nullopt;
    }
    if (after == pre_ - 1u || (pre_ != before_ && after == pre_)) {
      last_after_ = before_;
      has_last_ = true;
      return before_;
    }
    last_after_ = after;
    has_last_ = true;
    hold_next_ = true;
    return std::nullopt;
  }

  void Reset() {
    hold_next_ = true;
    active_ = false;
    holding_ = false;
    has_last_ = false;
    before_ = 0u;
    pre_ = 0u;
    last_after_ = 0u;
  }

 private:
  bool count_up_ = false;
  uint32_t target_value_ = 0u;
  uint32_t guard_value_ = ~0u;
  bool hold_next_ = true;
  bool active_ = false;
  bool holding_ = false;
  bool has_last_ = false;
  uint32_t before_ = 0u;
  uint32_t pre_ = 0u;
  uint32_t last_after_ = 0u;
};

class WaterSlideHalfRateGate {
 public:
  bool ShouldRun(uint64_t frame) {
    if (last_frame_ == ~0ull || frame != last_frame_ + 1u) {
      run_next_ = true;
    }
    last_frame_ = frame;
    const bool run = run_next_;
    run_next_ = !run_next_;
    return run;
  }

  void Reset() {
    last_frame_ = ~0ull;
    run_next_ = true;
  }

 private:
  uint64_t last_frame_ = ~0ull;
  bool run_next_ = true;
};

class WaterSlidePadEdgeLatch {
 public:
  void Latch(uint32_t edge_bits) {
    latched_ |= (edge_bits & kWaterSlidePadEdgeMask);
  }

  uint32_t ApplyForSim(uint32_t current_edge_bits) {
    const uint32_t pending = latched_;
    latched_ = 0u;
    if (pending == 0u) return current_edge_bits;
    const uint32_t promoted =
        pending | ((pending & 0x000F0000u) >> 16u) | ((pending & 0x0000000Fu) << 16u);
    return current_edge_bits | (promoted & kWaterSlidePadEdgeMask);
  }

  uint32_t Pending() const { return latched_; }

  void Reset() { latched_ = 0u; }

 private:
  uint32_t latched_ = 0u;
};

struct WaterSlidePoseSnapshot {
  uint8_t on_slide = 0u;
  uint16_t anim_a = 0u;
  uint16_t anim_b = 0u;
  float track_s = 0.0f;
  float track_t = 0.0f;
  std::array<float, 3> player_pos{};
  std::array<float, 3> player_rot{};
  std::array<float, 3> player_pose{};
  std::array<float, 3> phys_pos{};
  std::array<float, 3> phys_up{};
  std::array<float, 3> phys_fwd{};
  std::array<float, 3> phys_rot{};
  std::array<float, 3> char_pos{};
  std::array<float, 3> char_up{};
  std::array<float, 3> char_fwd{};
  std::array<float, 3> char_rot{};
};

inline bool IsFiniteVec3(const std::array<float, 3>& v) {
  return std::isfinite(v[0]) && std::isfinite(v[1]) && std::isfinite(v[2]);
}

inline bool IsFiniteWaterSlidePose(const WaterSlidePoseSnapshot& p) {
  return std::isfinite(p.track_s) && std::isfinite(p.track_t) &&
         IsFiniteVec3(p.player_pos) && IsFiniteVec3(p.player_rot) &&
         IsFiniteVec3(p.player_pose) && IsFiniteVec3(p.phys_pos) &&
         IsFiniteVec3(p.phys_up) && IsFiniteVec3(p.phys_fwd) &&
         IsFiniteVec3(p.phys_rot) && IsFiniteVec3(p.char_pos) &&
         IsFiniteVec3(p.char_up) && IsFiniteVec3(p.char_fwd) &&
         IsFiniteVec3(p.char_rot);
}

class WaterSlidePoseInterpolator {
 public:
  void OnSimStep(const WaterSlidePoseSnapshot& sim) {
    if (has_curr_) {
      prev_ = curr_;
      has_prev_ = true;
    }
    curr_ = sim;
    has_curr_ = true;
    midpoint_active_ = false;
  }

  bool CanInterpolate() const {
    if (!has_prev_ || !has_curr_) return false;
    if (prev_.on_slide != curr_.on_slide) return false;
    if (!IsFiniteWaterSlidePose(prev_) || !IsFiniteWaterSlidePose(curr_)) return false;
    if (std::fabs(curr_.track_s - prev_.track_s) >= kWaterSlideMaxTrackStepPerSim) return false;
    return true;
  }

  WaterSlidePoseSnapshot Midpoint() const {
    if (!CanInterpolate()) return curr_;
    WaterSlidePoseSnapshot out = curr_;
    auto lerp_vec = [](const std::array<float, 3>& a, const std::array<float, 3>& b) {
      return std::array<float, 3>{
          0.5f * (a[0] + b[0]),
          0.5f * (a[1] + b[1]),
          0.5f * (a[2] + b[2]),
      };
    };
    auto lerp_rot = [](const std::array<float, 3>& a, const std::array<float, 3>& b) {
      return std::array<float, 3>{
          LerpWaterSlideAngle(a[0], b[0], 0.5f),
          LerpWaterSlideAngle(a[1], b[1], 0.5f),
          LerpWaterSlideAngle(a[2], b[2], 0.5f),
      };
    };
    out.track_s = 0.5f * (prev_.track_s + curr_.track_s);
    out.track_t = 0.5f * (prev_.track_t + curr_.track_t);
    out.player_pos = lerp_vec(prev_.player_pos, curr_.player_pos);
    out.player_rot = lerp_rot(prev_.player_rot, curr_.player_rot);
    if (prev_.anim_a == curr_.anim_a && prev_.anim_b == curr_.anim_b) {
      out.player_pose = lerp_vec(prev_.player_pose, curr_.player_pose);
    }
    out.phys_pos = lerp_vec(prev_.phys_pos, curr_.phys_pos);
    out.phys_up = LerpNormalizedVec3(prev_.phys_up, curr_.phys_up, 0.5f);
    out.phys_fwd = LerpNormalizedVec3(prev_.phys_fwd, curr_.phys_fwd, 0.5f);
    out.phys_rot = lerp_rot(prev_.phys_rot, curr_.phys_rot);
    out.char_pos = lerp_vec(prev_.char_pos, curr_.char_pos);
    out.char_up = LerpNormalizedVec3(prev_.char_up, curr_.char_up, 0.5f);
    out.char_fwd = LerpNormalizedVec3(prev_.char_fwd, curr_.char_fwd, 0.5f);
    out.char_rot = lerp_rot(prev_.char_rot, curr_.char_rot);
    return out;
  }

  const WaterSlidePoseSnapshot& Current() const { return curr_; }
  bool HasCurrent() const { return has_curr_; }
  bool MidpointActive() const { return midpoint_active_; }
  void SetMidpointActive(bool active) { midpoint_active_ = active; }

  void Reset() {
    has_prev_ = false;
    has_curr_ = false;
    midpoint_active_ = false;
    prev_ = {};
    curr_ = {};
  }

 private:
  WaterSlidePoseSnapshot prev_{};
  WaterSlidePoseSnapshot curr_{};
  bool has_prev_ = false;
  bool has_curr_ = false;
  bool midpoint_active_ = false;
};

inline std::optional<std::array<float, 3>> ScalePhase4TumbleDelta(
    const std::array<float, 3>& before,
    const std::array<float, 3>& after) {
  if (!IsFiniteVec3(before) || !IsFiniteVec3(after)) return std::nullopt;
  std::array<float, 3> out = before;
  bool changed = false;
  for (size_t i = 0; i < 3; ++i) {
    const float delta = WrapWaterSlideAngleDelta(after[i] - before[i]);
    if (std::fabs(delta) > 1e-7f && std::fabs(delta) < 1.0f) {
      out[i] = before[i] + 0.5f * delta;
      changed = true;
    } else {
      out[i] = after[i];
    }
  }
  if (!changed) return std::nullopt;
  return out;
}

struct WaterSlideLeanPose {
  float magnitude = 0.0f;
  uint16_t anim_a = kWaterSlideAnimIdle;
  uint16_t anim_b = kWaterSlideAnimNone;
  uint8_t flag_a = 1u;
  uint8_t flag_b = 0u;
  float frame_a = 0.0f;
  float frame_b = 0.0f;
  float blend = 0.0f;
};

inline std::array<float, 2> DecodeWaterSlideLeanVec(const WaterSlideLeanPose& pose) {
  if (!std::isfinite(pose.magnitude) || pose.magnitude <= 0.0f) {
    return {0.0f, 0.0f};
  }
  const float len = pose.magnitude;
  if (pose.anim_b == kWaterSlideAnimNone) {
    switch (pose.anim_a) {
      case kWaterSlideAnimLeanFront:
        return {0.0f, len};
      case kWaterSlideAnimLeanBack:
        return {0.0f, -len};
      case kWaterSlideAnimLeanRight:
        return {len, 0.0f};
      case kWaterSlideAnimLeanLeft:
        return {-len, 0.0f};
      default:
        return {0.0f, 0.0f};
    }
  }
  const float blend = std::isfinite(pose.blend) ? std::clamp(pose.blend, 0.0f, 1.0f) : 0.0f;
  const float theta = blend * (std::numbers::pi_v<float> * 0.5f);
  const float sx = (pose.anim_b == kWaterSlideAnimLeanRight) ? 1.0f : -1.0f;
  const float sz = (pose.anim_a == kWaterSlideAnimLeanFront) ? 1.0f : -1.0f;
  return {sx * len * std::sin(theta), sz * len * std::cos(theta)};
}

inline std::optional<WaterSlideLeanPose> ScalePhase4LeanLerp(
    const WaterSlideLeanPose& before,
    const WaterSlideLeanPose& after) {
  if (!std::isfinite(before.magnitude) || !std::isfinite(after.magnitude)) {
    return std::nullopt;
  }
  const auto vb = DecodeWaterSlideLeanVec(before);
  const auto va = DecodeWaterSlideLeanVec(after);
  const float dx = va[0] - vb[0];
  const float dz = va[1] - vb[1];
  if (dx * dx + dz * dz <= 1e-12f) {
    return std::nullopt;
  }
  const float nx = vb[0] + kWaterSlideLeanLerpScale60 * dx;
  const float nz = vb[1] + kWaterSlideLeanLerpScale60 * dz;
  const float nlen = std::hypot(nx, nz);

  auto clip_len_for = [&](uint16_t anim) -> float {
    if (after.magnitude > 1e-6f) {
      if (after.anim_a == anim && std::isfinite(after.frame_a)) {
        return after.frame_a / after.magnitude;
      }
      if (after.anim_b == anim && std::isfinite(after.frame_b)) {
        return after.frame_b / after.magnitude;
      }
    }
    if (before.magnitude > 1e-6f) {
      if (before.anim_a == anim && std::isfinite(before.frame_a)) {
        return before.frame_a / before.magnitude;
      }
      if (before.anim_b == anim && std::isfinite(before.frame_b)) {
        return before.frame_b / before.magnitude;
      }
    }
    if (after.magnitude > 1e-6f && std::isfinite(after.frame_a)) {
      return after.frame_a / after.magnitude;
    }
    if (before.magnitude > 1e-6f && std::isfinite(before.frame_a)) {
      return before.frame_a / before.magnitude;
    }
    return 0.0f;
  };

  WaterSlideLeanPose out = after;
  out.magnitude = nlen;
  if (nlen <= 1e-6f) {
    out.magnitude = 0.0f;
    out.anim_a = kWaterSlideAnimIdle;
    out.anim_b = kWaterSlideAnimNone;
    out.flag_a = 1u;
    out.frame_a = 0.0f;
    out.frame_b = 0.0f;
    out.blend = 0.0f;
    return out;
  }

  constexpr float kAxisEps = 1e-6f;
  if (std::fabs(nx) <= kAxisEps) {
    out.anim_a = (nz >= 0.0f) ? kWaterSlideAnimLeanFront : kWaterSlideAnimLeanBack;
    out.anim_b = kWaterSlideAnimNone;
    out.flag_a = 1u;
    out.frame_a = clip_len_for(out.anim_a) * nlen;
    out.blend = 0.0f;
    return out;
  }
  if (std::fabs(nz) <= kAxisEps) {
    out.anim_a = (nx >= 0.0f) ? kWaterSlideAnimLeanRight : kWaterSlideAnimLeanLeft;
    out.anim_b = kWaterSlideAnimNone;
    out.flag_a = 1u;
    out.frame_a = clip_len_for(out.anim_a) * nlen;
    out.blend = 0.0f;
    return out;
  }

  out.anim_a = (nz >= 0.0f) ? kWaterSlideAnimLeanFront : kWaterSlideAnimLeanBack;
  out.anim_b = (nx >= 0.0f) ? kWaterSlideAnimLeanRight : kWaterSlideAnimLeanLeft;
  out.flag_a = 2u;
  out.flag_b = 2u;
  out.frame_a = clip_len_for(out.anim_a) * nlen;
  out.frame_b = clip_len_for(out.anim_b) * nlen;
  out.blend = std::atan2(std::fabs(nx), std::fabs(nz)) * (2.0f / std::numbers::pi_v<float>);
  return out;
}

inline std::optional<float> HalveWrappedUnitScroll(float before, float after) {
  if (!std::isfinite(before) || !std::isfinite(after)) return std::nullopt;
  float delta = after - before;
  if (delta > 0.5f) delta -= 1.0f;
  if (delta < -0.5f) delta += 1.0f;
  if (std::fabs(delta) <= 1e-7f || std::fabs(delta) > 0.1f) return std::nullopt;
  float paced = before + 0.5f * delta;
  while (paced < 0.0f) paced += 1.0f;
  while (paced >= 1.0f) paced -= 1.0f;
  return paced;
}

class WaterSlideCausticsHold60 {
 public:
  std::optional<uint32_t> Pace(uint32_t before, uint32_t after) {
    if (before >= kWaterSlideCausticsModulus ||
        after != (before + 1u) % kWaterSlideCausticsModulus) {
      Reset();
      return std::nullopt;
    }
    const bool hold = hold_next_;
    hold_next_ = !hold_next_;
    if (hold) return before;
    return std::nullopt;
  }

  void Reset() { hold_next_ = true; }

 private:
  bool hold_next_ = true;
};

inline uint32_t ScaleAudioFadeFrames60(uint32_t frames) {
  if (frames == 0u || frames >= 0x4000u) return frames;
  return frames * 2u;
}

}
