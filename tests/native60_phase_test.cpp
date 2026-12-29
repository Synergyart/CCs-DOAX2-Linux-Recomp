#include "../src/doax2_native60_phase.h"
#include "../src/doax2_native60_keyframe.h"
#include "../src/doax2_native60_jetski.h"

#include <array>
#include <cmath>
#include <cstdlib>
#include <iostream>
#include <limits>

static void Check(bool condition, const char* message) {
  if (!condition) {
    std::cerr << "native60 phase test failed: " << message << '\n';
    std::exit(1);
  }
}

int main() {
  const auto first = doax2::HalfNativePhaseStep(0.0f, 1.0f);
  Check(first && *first == 0.5f, "first 60-Hz phase step");
  const auto second = doax2::HalfNativePhaseStep(*first, *first + 1.0f);
  Check(second && *second == 1.0f, "two 60-Hz steps equal one native 30-Hz step");
  Check(!doax2::HalfNativePhaseStep(0.0f, std::numeric_limits<float>::infinity()),
        "nonfinite guest output rejected");
  Check(!doax2::HalfNativePhaseStep(std::numeric_limits<float>::quiet_NaN(), 1.0f),
        "nonfinite guest input rejected");
  const auto expected = doax2::HalfExpectedNativePhaseStep(10.0f, 11.0f, 1.0f);
  Check(expected && *expected == 10.5f, "verified unit advance halved");
  Check(!doax2::HalfExpectedNativePhaseStep(10.0f, 0.0f, 1.0f),
        "phase reset is not corrected");
  Check(!doax2::HalfExpectedNativePhaseStep(10.0f, 12.0f, 1.0f),
        "unrelated larger advance is not corrected");
  const auto countdown = doax2::HalfExpectedNativePhaseStep(
      900.0f, 899.0f, -1.0f);
  Check(countdown && *countdown == 899.5f,
        "verified scene countdown decrement halved");
  Check(!doax2::HalfExpectedNativePhaseStep(1.0f, 900.0f, -1.0f),
        "scene countdown reset is not corrected");
  doax2::Native60KeyframeCadence cadence;
  Check(cadence.Next(1, 10, 1) == 1, "first keyframe evaluation advances");
  Check(cadence.Next(1, 10, 1) == 0, "second keyframe evaluation holds integer tick");
  Check(cadence.Next(1, 10, 1) == 1, "third keyframe evaluation advances");
  Check(cadence.Next(2, 20, 1) == 1, "other manager has independent cadence");
  Check(cadence.Next(1, 11, 1) == 1, "replacement record resets cadence");
  Check(!cadence.Next(1, 11, 2), "unsupported integer step rejected");
  doax2::Native60SceneCounterCadence scene_cadence;
  Check(scene_cadence.Advance(100) == true, "first scene-counter tick advances");
  Check(scene_cadence.Advance(100) == false, "second scene-counter tick holds");
  Check(scene_cadence.Advance(100) == true, "third scene-counter tick advances");
  Check(scene_cadence.Advance(160) == true, "second scene record is independent");
  Check(!scene_cadence.Advance(0), "null scene record rejected");

  const auto frame_cfg = doax2::JetSpeedCallerConfig(doax2::kJetSpeedCallerFrame);
  Check(frame_cfg && frame_cfg->prev_vel_offset == 1088u && frame_cfg->freq == 60.0f,
        "jet frame speed caller spec");
  const auto sub_cfg = doax2::JetSpeedCallerConfig(doax2::kJetSpeedCallerSubstep);
  Check(sub_cfg && sub_cfg->prev_vel_offset == 1072u && sub_cfg->freq == 240.0f,
        "jet substep speed caller spec");
  Check(!doax2::JetSpeedCallerConfig(0x82000000u), "unknown jet speed caller rejected");

  const auto vel_frame = doax2::ComputeNative60JetVelocityFix(
      {9.0f, 1.5f, -4.0f}, {17.0f, 2.5f, -7.0f}, frame_cfg->freq);
  Check(vel_frame &&
            std::fabs(vel_frame->vel[0] - 18.0f) < 1e-6f &&
            std::fabs(vel_frame->vel[1] - 3.0f) < 1e-6f &&
            std::fabs(vel_frame->vel[2] + 8.0f) < 1e-6f &&
            std::fabs(vel_frame->accel[0] - 60.0f) < 1e-5f &&
            std::fabs(vel_frame->accel[1] - 30.0f) < 1e-5f &&
            std::fabs(vel_frame->accel[2] + 60.0f) < 1e-5f,
        "jet frame velocity and accel parity");
  const auto vel_sub = doax2::ComputeNative60JetVelocityFix(
      {9.5f, 0.0f, 0.0f}, {18.5f, 0.0f, 0.0f}, sub_cfg->freq);
  Check(vel_sub &&
            std::fabs(vel_sub->vel[0] - 19.0f) < 1e-6f &&
            std::fabs(vel_sub->accel[0] - 120.0f) < 1e-5f,
        "jet substep velocity and accel parity");
  Check(!doax2::ComputeNative60JetVelocityFix(
            {std::numeric_limits<float>::quiet_NaN(), 0.0f, 0.0f}, {0.0f, 0.0f, 0.0f}, 60.0f),
        "nonfinite jet velocity rejected");

  const auto speed_fixed = doax2::CancelNative60JetSpeedGameStep(134.0f, 0.5f);
  Check(speed_fixed && std::fabs(*speed_fixed - 67.0f) < 1e-6f,
        "jet speed game_step cancellation");
  Check(!doax2::CancelNative60JetSpeedGameStep(67.0f, 0.0f),
        "jet speed unchanged when game_step <= 0");
  Check(!doax2::CancelNative60JetSpeedGameStep(std::numeric_limits<float>::infinity(), 0.5f),
        "nonfinite jet speed rejected");

  const float mid744 = doax2::HalfNative60JetLean(0.2f, 0.3f);
  Check(std::fabs(mid744 - 0.25f) < 1e-6f, "jet lean step halved");
  const float target_mid = doax2::ComputeNative60JetSteerTarget(1.0f, mid744, 0.65f, 0.35f, 246.0f);
  const float target_raw = doax2::ComputeNative60JetSteerTarget(1.0f, 0.3f, 0.65f, 0.35f, 246.0f);
  Check(target_mid < target_raw && std::fabs(target_mid - (0.65f + 0.25f * 0.35f) * 246.0f) < 1e-4f,
        "jet steer target uses halved mid744");

  double steer_state = 0.0;
  int32_t steer_int = 0;
  const float steer_target = 159.9f;
  const float grow_rate = 0.14f;
  const auto s1 = doax2::StepNative60JetSteer(steer_int, steer_state, steer_target, grow_rate, 0.5);
  Check(s1.has_value(), "first 60-Hz steer step valid");
  const auto s2 = doax2::StepNative60JetSteer(s1->value, s1->state, steer_target, grow_rate, 0.5);
  Check(s2.has_value(), "second 60-Hz steer step valid");
  const double expected_30_step = double(steer_target) * double(grow_rate);
  Check(std::fabs(s2->state - expected_30_step) < 1e-6,
        "two 60-Hz steer steps equal one 30-Hz step without 1.3x boost");
  const auto stall = doax2::StepNative60JetSteer(157, 157.0, steer_target, grow_rate, 0.5);
  Check(stall && stall->value == 157 && stall->state == 157.0,
        "steer full lock stalls at 157 matching 30 Hz");

  float roll60 = 0.0f;
  const float roll_target = 0.78539816f;
  const float roll_after1 = roll60 + (roll_target - roll60) * 0.10f;
  const auto r1 = doax2::PaceNative60JetBankRoll(roll60, roll_after1);
  Check(r1.has_value(), "first 60-Hz bank roll step valid");
  const float roll_after2 = *r1 + (roll_target - *r1) * 0.10f;
  const auto r2 = doax2::PaceNative60JetBankRoll(*r1, roll_after2);
  Check(r2 && std::fabs(*r2 - roll_after1) < 1e-6f,
        "two 60-Hz bank roll steps equal one 30-Hz 0.10 step");
  Check(!doax2::PaceNative60JetBankRoll(0.0f, std::numeric_limits<float>::quiet_NaN()),
        "nonfinite bank roll rejected");

  const auto half_omega = doax2::HalfNative60JetOmegaComponent(-0.025f);
  Check(half_omega && std::fabs(*half_omega + 0.0125f) < 1e-7f, "omega component halved");
  Check(!doax2::HalfNative60JetOmegaComponent(std::numeric_limits<float>::infinity()),
        "nonfinite omega component rejected");

  constexpr float kStepOrig = 1.0f / 120.0f;
  constexpr float kHalfStepOrig = 1.0f / 240.0f;
  const auto step_apply = doax2::ResolveNative60PhysicsStepTarget(kStepOrig, kStepOrig, 0.5f);
  Check(step_apply && std::fabs(*step_apply - (1.0f / 240.0f)) < 1e-8f,
        "physics step applies 1/120 -> 1/240 at 0.5x");
  Check(!doax2::ResolveNative60PhysicsStepTarget(*step_apply, kStepOrig, 0.5f),
        "physics step does not re-halve");
  const auto step_restore = doax2::ResolveNative60PhysicsStepTarget(*step_apply, kStepOrig, 1.0f);
  Check(step_restore && std::fabs(*step_restore - kStepOrig) < 1e-8f,
        "physics step restores 1/240 -> 1/120 at 1.0x");
  Check(!doax2::ResolveNative60PhysicsStepTarget(kStepOrig, kStepOrig, 1.0f),
        "physics step untouched at 1.0x");

  const auto half_apply = doax2::ResolveNative60PhysicsStepTarget(kHalfStepOrig, kHalfStepOrig, 0.5f);
  Check(half_apply && std::fabs(*half_apply - (1.0f / 480.0f)) < 1e-8f,
        "physics half-step applies 1/240 -> 1/480 at 0.5x");
  Check(!doax2::ResolveNative60PhysicsStepTarget(*half_apply, kHalfStepOrig, 0.5f),
        "physics half-step does not re-halve");
  const auto half_restore = doax2::ResolveNative60PhysicsStepTarget(*half_apply, kHalfStepOrig, 1.0f);
  Check(half_restore && std::fabs(*half_restore - kHalfStepOrig) < 1e-8f,
        "physics half-step restores 1/480 -> 1/240 at 1.0x");
  Check(!doax2::ResolveNative60PhysicsStepTarget(kHalfStepOrig, kHalfStepOrig, 1.0f),
        "physics half-step untouched at 1.0x");
  return 0;
}
