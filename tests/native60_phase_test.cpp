#include "../src/doax2_native60_phase.h"
#include "../src/doax2_native60_keyframe.h"
#include "../src/doax2_native60_jetski.h"
#include "../src/doax2_native60_volleyball_gameplay.h"
#include "../src/doax2_native60_volleyball_fx.h"
#include "../src/doax2_native60_tugofwar.h"
#include "../src/doax2_native60_buttbattle.h"
#include "../src/doax2_native60_poolhopping.h"
#include "../src/doax2_native60_flags.h"
#include "../src/doax2_native60_waterslide.h"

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

  {
    doax2::Native60VolleyInterpState interp;
    float cur_x = 0.0f;
    float cur_z = 0.0f;
    const float target_x = 10.0f;
    const float target_z = -4.0f;
    for (uint16_t d = 10; d >= 1; --d) {
      for (int sub = 0; sub < 2; ++sub) {
        const float raw_dx = (target_x - cur_x) / float(d);
        const float raw_dz = (target_z - cur_z) / float(d);
        const auto step = interp.ComputeStep(d, raw_dx, raw_dz);
        Check(step.has_value(), "volley interp substep valid");
        cur_x += step->dx;
        cur_z += step->dz;
      }
      if (d == 6) {
        Check(std::fabs(cur_x - 5.0f) < 1e-4f && std::fabs(cur_z + 2.0f) < 1e-4f,
              "volley interp midpoint matches 30 Hz linear progress");
      }
    }
    Check(std::fabs(cur_x - target_x) < 1e-4f && std::fabs(cur_z - target_z) < 1e-4f,
          "volley interp reaches exact target without surge");
    Check(!interp.ComputeStep(0, 1.0f, 1.0f), "volley interp rejects zero delay");
    Check(!interp.ComputeStep(5, std::numeric_limits<float>::quiet_NaN(), 0.0f),
          "volley interp rejects NaN");
  }

  {
    const auto half_x = doax2::HalfVolleyBlockDelta(2.0f, 2.4f);
    Check(half_x && std::fabs(*half_x - 2.2f) < 1e-6f, "blocker x delta halved");
    Check(!doax2::HalfVolleyBlockDelta(2.0f, 2.0f), "zero blocker delta skipped");
    const float v0 = 0.12f;
    const auto v1 = doax2::PaceVolleyBlockFallDamping(v0, v0 * 0.95f, 0.95f);
    Check(v1.has_value(), "blocker first fall damping step valid");
    const auto v2 = doax2::PaceVolleyBlockFallDamping(*v1, (*v1) * 0.95f, 0.95f);
    Check(v2 && std::fabs(*v2 - v0 * 0.95f) < 1e-6f,
          "two 60 Hz blocker fall dampings match one 0.95 step");
    Check(!doax2::PaceVolleyBlockFallDamping(v0, v0, 0.95f),
          "undamped velocity not modified");
    const auto net_pos_mid =
        doax2::PaceVolleyBlockNetApproach(-0.40f, -0.35f, 0.07f, -0.35f, 0.35f);
    Check(net_pos_mid && std::fabs(net_pos_mid->z - (-0.365f)) < 1e-6f &&
              net_pos_mid->active == 1u,
          "blocker net approach keeps active flag when half-step has not reached limit");
    const auto net_pos_end =
        doax2::PaceVolleyBlockNetApproach(-0.365f, -0.35f, 0.07f, -0.35f, 0.35f);
    Check(net_pos_end && std::fabs(net_pos_end->z - (-0.35f)) < 1e-6f &&
              net_pos_end->active == 0u,
          "blocker net approach clamps and clears active on second half-step");
    const auto net_neg_mid =
        doax2::PaceVolleyBlockNetApproach(0.40f, 0.35f, 0.07f, -0.35f, 0.35f);
    Check(net_neg_mid && std::fabs(net_neg_mid->z - 0.365f) < 1e-6f &&
              net_neg_mid->active == 1u,
          "blocker negative-z net approach halved and stays active");
  }

  {
    std::array<doax2::VolleyInputHistoryEntry, 16> ring{};
    for (auto& e : ring) e = {999u, 0u};
    ring[2] = {4u, 0x100u};
    Check(doax2::QueryVolleyPreInput60(ring, 2u, 1u, 20u, 0u, 0u, 0u, 0u) == 0u,
          "newest 4 frames skipped at 60 Hz");
    ring[2] = {5u, 0x100u};
    Check(doax2::QueryVolleyPreInput60(ring, 2u, 1u, 20u, 0u, 0u, 0u, 0u) == 0x100u,
          "5-frame-old press visible after 4-frame skip");
    ring[2] = {14u, 0x200u};
    Check(doax2::QueryVolleyPreInput60(ring, 2u, 1u, 20u, 0u, 0u, 0u, 0u) == 0x200u,
          "14-frame-old press inside 200ms state lookback");
    ring[2] = {15u, 0x200u};
    Check(doax2::QueryVolleyPreInput60(ring, 2u, 1u, 20u, 0u, 0u, 0u, 0u) == 0u,
          "15-frame-old press outside 200ms state lookback");
    ring[0] = {2u, 0x400u};
    ring[1] = {6u, 0u};
    Check(doax2::QueryVolleyPreInput60(ring, 1u, 0u, 0u, 1u, 0u, 10u, 0u) == 0x400u,
          "side_frames cap 6 accepts 8-frame-old press across entries");
    ring[1] = {7u, 0u};
    Check(doax2::QueryVolleyPreInput60(ring, 1u, 0u, 0u, 1u, 0u, 10u, 0u) == 0u,
          "side_frames cap 6 rejects 9-frame-old press");
    Check(doax2::QueryVolleyPreInput60(ring, 1u, 1u, 3u, 0u, 0u, 0u, 0u) == 0u,
          "state_frames below 4 returns zero");
  }

  {
    doax2::Native60VolleyHoldTimer hold_timer;
    uint32_t count = 0u;
    int fired_frame = -1;
    for (int f = 1; f <= 12; ++f) {
      if (const auto pre = hold_timer.PreCall(true, count)) count = *pre;
      count += 1u;
      const bool fired = int32_t(count) >= 5;
      hold_timer.PostCall(!fired);
      if (fired) {
        fired_frame = f;
        break;
      }
    }
    Check(fired_frame == 10, "tap-vs-hold threshold triggers on 10th 60 Hz frame (166.7ms)");
    count = 0u;
    if (const auto pre = hold_timer.PreCall(true, count)) count = *pre;
    count += 1u;
    Check(count == 0u, "fresh request starts with hold parity reset");
    hold_timer.PostCall(false);
  }

  {
    doax2::Native60VolleyDebouncePacer debounce;
    uint16_t val = 10u;
    val = 1u;
    if (const auto fix = debounce.PostCall(true, 10u, val)) val = *fix;
    Check(val == 0u, "double-hit debounce holds touch frame at 0");
    for (int f = 1; f <= 5; ++f) {
      Check(val < 3u, "debounce active through 83.3ms");
      const uint16_t prev = val;
      val = uint16_t(val + 1u);
      if (const auto fix = debounce.PostCall(false, prev, val)) val = *fix;
    }
    Check(val == 3u, "double-hit debounce expires at frame 6 (100ms)");
  }

  {
    doax2::Native60VolleyTurnCarry turn;
    uint32_t yaw = 1000u;
    yaw = turn.ApplyHalfStep(yaw + 101u, 101);
    Check(yaw == 1050u, "first odd turn step halved");
    yaw = turn.ApplyHalfStep(yaw + 101u, 101);
    Check(yaw == 1101u, "two odd turn steps match exact 30 Hz step");
    yaw = turn.ApplyHalfStep(yaw - 101u, -101);
    yaw = turn.ApplyHalfStep(yaw - 101u, -101);
    Check(yaw == 1000u, "two negative odd turn steps match exact 30 Hz step");
    Check(doax2::HalfVolleyYawMaxStep(1820u) == 910u, "yaw max step 1820 halved");
    Check(doax2::HalfVolleyYawMaxStep(16384u) == 8192u, "yaw max step 16384 halved");
    Check(doax2::HalfVolleyYawMaxStep(1u) == 1u, "yaw max step 1 stays nonzero");
    Check(doax2::HalfVolleyYawMaxStep(0x8000u) == 0x8000u, "instant snap preserved");
    uint32_t blend_yaw = 65000u;
    const uint32_t target_yaw = 500u;
    for (uint16_t b = 5; b >= 1; --b) {
      blend_yaw = doax2::ComputeVolleyHeadingBlendYaw(blend_yaw, target_yaw, b, true);
      blend_yaw = doax2::ComputeVolleyHeadingBlendYaw(blend_yaw, target_yaw, b, false);
    }
    Check((blend_yaw & 0xFFFFu) == target_yaw,
          "heading blend wraps and lands on exact target yaw");
  }

  {
    doax2::Native60VolleyCrouchTimer crouch;
    uint32_t state = 1u;
    uint32_t count = 0u;
    state = 2u;
    count = 1u;
    if (const auto post = crouch.PostCall(1u, state, count)) count = *post;
    Check(count == 0u, "crouch entry holds initial increment");
    int exit_call = -1;
    for (int call = 2; call <= 310; ++call) {
      if (const auto pre = crouch.PreCall(state, count)) count = *pre;
      count += 1u;
      if (int32_t(count) > 150) {
        state = 3u;
      }
      if (const auto post = crouch.PostCall(2u, state, count)) count = *post;
      if (state == 3u) {
        exit_call = call;
        break;
      }
    }
    Check(exit_call == 302, "crouch timeout takes 302 calls at 60 Hz matching 151 at 30 Hz");
  }

  {
    doax2::Native60VolleyBlockTouchGate gate;
    Check(!gate.ShouldSample(0.5f), "block gate skips 0.5 on fresh launch");
    Check(gate.ShouldSample(1.0f), "block gate samples at 1.0");
    Check(!gate.ShouldSample(1.5f), "block gate skips 1.5");
    Check(gate.ShouldSample(2.0f), "block gate samples at 2.0");
    Check(!gate.ShouldSample(2.125f), "slow-mo fractional advance within integer skipped");
    Check(!gate.ShouldSample(2.95f), "slow-mo before floor boundary skipped");
    Check(gate.ShouldSample(3.15f), "slow-mo crossing floor boundary sampled");
    Check(!gate.ShouldSample(3.15f), "stationary ball time not resampled");
    Check(!gate.ShouldSample(0.5f), "reset to 0.5 deferred until 1.0");
    Check(gate.ShouldSample(1.0f), "post-reset 1.0 sampled");
    Check(gate.ShouldSample(0.0f), "reset to exact 0.0 sampled");
  }

  {
    doax2::Native60VolleySpikeJumpPacer pacer;
    uint8_t jf = 0u;
    std::array<uint8_t, 26> observed{};
    for (size_t i = 0; i < observed.size(); ++i) {
      if (const auto pre = pacer.PreCall(true, jf)) jf = *pre;
      jf = uint8_t(jf + 1u);
      observed[i] = jf;
      if (const auto restore = pacer.PostCall(jf, 2u)) jf = *restore;
    }
    Check(observed[0] == 1u && observed[1] == 1u && observed[22] == 12u &&
              observed[23] == 12u && observed[24] == 13u,
          "spike jump frames hold each tier for 2 frames including power-3 window 12");
    if (const auto restore = pacer.PostCall(jf, 3u)) jf = *restore;
    jf = 0u;
    if (const auto pre = pacer.PreCall(true, jf)) jf = *pre;
    Check(jf == 0u, "spike jump pacer resets cleanly for next jump");
  }

  {
    doax2::Native60VolleySlowMoPacer slowmo;
    uint8_t active = 0u;
    uint16_t counter = 0u;
    const uint16_t duration = 15u;
    float value = 1.0f;
    float ramp = 0.0f;
    int active_frames = 0;
    for (int f = 0; f < 40; ++f) {
      const uint8_t ab = active;
      const uint16_t cb = counter;
      const float vb = value;
      const float rb = ramp;
      if (f == 0) {
        active = 1u;
        counter = 0u;
        value = 0.25f;
        ramp = (1.0f - 0.25f) / 15.0f;
      }
      float published = 1.0f;
      if (active != 0u) {
        published = value;
        if (counter < duration) {
          counter = uint16_t(counter + 1u);
          value = float(value + ramp);
        } else {
          value = 1.0f;
          active = 0u;
        }
      }
      if (const auto fix = slowmo.PostCall(ab, cb, vb, rb, active, counter, duration, value, ramp,
                                           published)) {
        counter = fix->counter;
        value = fix->value;
      }
      if (active != 0u) ++active_frames;
    }
    Check(active_frames == 30 && std::fabs(value - 1.0f) < 1e-6f,
          "slow-motion ramp lasts exact 30 frames at 60 Hz including fresh Step 0");
  }

  {
    Check(doax2::SelectVolleyAiActiveSlot(doax2::VolleyAiScheduler::k9D28, 0u, 3u, 5u, 0u) == 0,
          "9D28 prioritizes delay10");
    Check(doax2::SelectVolleyAiActiveSlot(doax2::VolleyAiScheduler::k97F0, 0u, 3u, 5u, 0u) == 1,
          "97F0 state 0 prioritizes delay12");
    Check(doax2::SelectVolleyAiActiveSlot(doax2::VolleyAiScheduler::k9A30, 4u, 3u, 5u, 2u) == 2,
          "9A30 state 4 prioritizes blend14");
    doax2::Native60VolleyAiCountdownSlot slot;
    uint16_t cd = 1u;
    int zero_update = -1;
    for (uint64_t u = 100u; u < 105u; ++u) {
      const auto d = slot.PreCall(cd, u);
      const uint16_t before = cd;
      if (d.pre_store) cd = *d.pre_store;
      cd = uint16_t(cd - 1u);
      const bool hit_zero = (cd == 0u);
      if (const auto fix = slot.PostCall(before, cd, d.hold)) cd = *fix;
      if (hit_zero) {
        zero_update = int(u - 100u + 1u);
        break;
      }
    }
    Check(zero_update == 2, "AI countdown 1 -> 0 held on first frame and fires on second");
    cd = 3u;
    int steps = 0;
    for (uint64_t u = 200u; u < 210u && cd > 0u; ++u) {
      for (int dup = 0; dup < 2 && cd > 0u; ++dup) {
        const auto d = slot.PreCall(cd, u);
        const uint16_t before = cd;
        if (d.pre_store) cd = *d.pre_store;
        cd = uint16_t(cd - 1u);
        if (const auto fix = slot.PostCall(before, cd, d.hold)) cd = *fix;
      }
      ++steps;
    }
    Check(steps == 6 && cd == 0u,
          "AI countdown 3 takes exact 6 engine updates even with duplicate calls per update");
  }

  {
    doax2::Native60HeldCounterSlot cd_slot;
    cd_slot.is_countdown = true;
    uint32_t counter = 30u;
    int ticks = 0;
    while (counter > 0u && ticks < 100) {
      if (const auto pre = cd_slot.Begin(counter)) counter = *pre;
      counter -= 1u;
      const auto res = cd_slot.End(counter);
      if (res.store) counter = *res.store;
      ++ticks;
    }
    Check(ticks == 60 && counter == 0u,
          "held countdown 30 takes exact 60 frames including 1 -> 0 pre-hold");
    counter = 1u;
    if (const auto pre = cd_slot.Begin(counter)) counter = *pre;
    Check(counter == 2u, "countdown at 1 pre-bumped to 2 on held frame");
    const auto paused_res = cd_slot.End(counter);
    if (paused_res.store) counter = *paused_res.store;
    Check(counter == 1u && !paused_res.held,
          "paused frame restores pre-bumped 2 back to 1");
    if (const auto pre = cd_slot.Begin(counter)) counter = *pre;
    counter = 0u;
    const auto skip_res = cd_slot.End(counter);
    Check(!skip_res.store && counter == 0u, "skip zero write passes through pre-bumped countdown");
    doax2::Native60HeldCounterSlot up_slot;
    up_slot.is_countdown = false;
    uint32_t up = 0u;
    for (int i = 0; i < 6; ++i) {
      Check(!up_slot.Begin(up).has_value(), "count-up slot never pre-bumps");
      up += 1u;
      const auto res = up_slot.End(up);
      if (res.store) up = *res.store;
    }
    Check(up == 3u, "count-up slot advances 3 times in 6 frames");
  }
  {
    doax2::ReplayRecordCadence rec;
    int advances = 0;
    uint32_t count = 0;
    for (int f = 0; f < 600; ++f) {
      if (!rec.ShouldHoldRecord(0u, count)) {
        ++advances;
        if (count < 300u) ++count;
      }
    }
    Check(advances == 300 && count == 300u, "replay recording holds at exact 300 slots / 10s");
    Check(!rec.ShouldHoldRecord(1u, count), "paused frame does not hold replay record");
    Check(!rec.ShouldHoldRecord(0u, 0u) && rec.ShouldHoldRecord(0u, 1u),
          "replay record cadence resets on rally restart");

    float speed = 0.0f;
    const float ramp = 1.0f / 60.0f;
    float cursor = 0.0f;
    for (int f = 0; f < 120; ++f) {
      const auto plan = doax2::ComputeReplayPlaybackStep(speed, ramp);
      Check(plan.has_value(), "replay playback plan valid during slow-mo ramp");
      Check(plan->pre_speed + ramp <= 1.0f, "replay pre-speed avoids integer floor snap");
      cursor += plan->pre_speed;
      speed = plan->post_speed;
    }
    Check(std::fabs(speed - 1.0f) <= 1e-5f && std::fabs(cursor - 29.75f) <= 1e-2f,
          "replay slow-mo ramp reaches 1.0x in 2.00s");
    const float c0 = cursor;
    for (int f = 0; f < 60; ++f) {
      const auto plan = doax2::ComputeReplayPlaybackStep(speed, ramp);
      Check(plan.has_value(), "replay steady playback plan valid");
      cursor += plan->pre_speed;
      speed = plan->post_speed;
    }
    Check(std::fabs((cursor - c0) - 30.0f) <= 1e-4f,
          "replay steady playback advances exact 30 slots per 60 frames");
    Check(!doax2::ComputeReplayPlaybackStep(-0.1f, ramp).has_value() &&
              !doax2::ComputeReplayPlaybackStep(std::numeric_limits<float>::quiet_NaN(), ramp)
                   .has_value(),
          "replay playback rejects invalid speed inputs");
  }
  {
    Check(doax2::PaceCameraSmoothDivisor(1.0f) == 1.0f &&
              doax2::PaceCameraSmoothDivisor(0.5f) == 0.5f &&
              std::isnan(
                  doax2::PaceCameraSmoothDivisor(std::numeric_limits<float>::quiet_NaN())),
          "camera divisor edge cases preserved");
    for (float d : {2.0f, 5.0f, 10.0f, 30.0f, 100.0f, 1e6f}) {
      const float d60 = doax2::PaceCameraSmoothDivisor(d);
      Check(std::isfinite(d60), "camera divisor finite for large inputs");
      const double err30 = 1.0 - 1.0 / double(d);
      const double err60 = std::pow(1.0 - 1.0 / double(d60), 2.0);
      Check(std::fabs(err30 - err60) <= 1e-5, "two 60-Hz camera smooth steps match one 30-Hz step");
    }
    Check(std::fabs(doax2::PaceCameraSmoothMaxStep(0.4f) - 0.2f) <= 1e-6f &&
              doax2::PaceCameraSmoothMaxStep(0.0f) == 0.0f,
          "camera max step halved");

    const auto d68 = doax2::PaceLinearDeltaIfNear(3.0f, 2.9f, -0.1f, 0.02f);
    Check(d68.has_value() && std::fabs(*d68 - 2.95f) <= 1e-5f,
          "mode 4 camera divisor transition halved");
    const auto adj = doax2::AdjustDividedCameraParam(10.0f / 2.9f, 2.9f, *d68);
    Check(adj.has_value() && std::fabs(*adj - 10.0f / 2.95f) <= 1e-4f,
          "mode 4 camera divided param adjusted on same frame");
    Check(!doax2::PaceLinearDeltaIfNear(2.1f, 3.5f, -0.1f, 0.02f).has_value(),
          "mode 4 camera jump reset untouched");
    const float decay = 1.0f - 1.0f / 110.0f;
    float v60 = 1.0f;
    for (int i = 0; i < 2; ++i) {
      const auto p = doax2::PaceExponentialDampIfMatched(v60, v60 * decay, decay);
      Check(p.has_value(), "exponential damp matches expected decay");
      v60 = *p;
    }
    Check(std::fabs(v60 - decay) <= 1e-6f, "two 60-Hz exponential damp steps equal one 30-Hz step");

    doax2::CameraSwayChannel60 ch_b;
    int32_t counter = 0;
    int32_t dur = 3;
    float cur = 0.0f;
    int reloads = 0;
    for (int f = 0; f < 6; ++f) {
      const auto plan = ch_b.Prepare(counter, dur, false);
      const int32_t d_use = plan.active ? plan.pre_duration : dur;
      if (d_use > counter) cur += (1.0f - cur) / float(d_use - counter);
      int32_t c_after = counter + 1;
      int32_t d_after = d_use;
      if (c_after >= d_use) {
        c_after = 0;
        d_after = 4;
        ++reloads;
      }
      const auto com = ch_b.Commit(plan, c_after, d_after);
      counter = com.write_counter ? com.counter : c_after;
      dur = com.write_duration ? com.duration : d_after;
      Check(std::fabs(cur - float(f + 1) / 6.0f) <= 1e-5f,
            "camera sway channel B uniform 60-Hz linear motion");
    }
    Check(reloads == 1 && counter == 0 && dur == 4,
          "camera sway channel B reloads on exact final half-frame");

    doax2::CameraSwayChannel60 ch_a;
    counter = 0;
    dur = 3;
    cur = 0.0f;
    reloads = 0;
    for (int f = 0; f < 8; ++f) {
      const auto plan = ch_a.Prepare(counter, dur, true);
      const int32_t d_use = plan.active ? plan.pre_duration : dur;
      if (d_use > counter) cur += (1.0f - cur) / float(d_use - counter);
      int32_t c_after = counter + 1;
      int32_t d_after = d_use;
      if (c_after > d_use) {
        c_after = 0;
        d_after = 5;
        ++reloads;
      }
      const auto com = ch_a.Commit(plan, c_after, d_after);
      counter = com.write_counter ? com.counter : c_after;
      dur = com.write_duration ? com.duration : d_after;
    }
    Check(reloads == 1 && counter == 0 && dur == 5 && std::fabs(cur - 1.0f) <= 1e-5f,
          "camera sway channel A doubles duration and reloads cleanly");

    doax2::Native60PreHoldCounter ch_elapsed;
    ch_elapsed.Reset(false);
    int32_t elapsed = 0;
    int active_frames = 0;
    while (true) {
      const auto plan = ch_elapsed.PrepareIncrement(elapsed);
      const int32_t after = plan.pre_value + 1;
      const bool expired = after > 10;
      elapsed = ch_elapsed.CommitIncrement(plan, after);
      if (expired) break;
      ++active_frames;
    }
    Check(active_frames == 20, "camera impulse channel active for exact 2x duration");
    Check(doax2::PaceCameraImpulsePeriod(5) == 10 &&
              doax2::PaceCameraImpulsePeriod(std::numeric_limits<int32_t>::max()) ==
                  std::numeric_limits<int32_t>::max(),
          "camera impulse period doubled safely");

    doax2::Native60PreHoldPtr ptr_hold;
    uint32_t ptr = 0x82001000u;
    for (int f = 0; f < 10; ++f) {
      const auto plan = ptr_hold.PrepareAdvance(ptr, 4u, true);
      ptr = ptr_hold.CommitAdvance(plan, plan.pre_value + 4u, 4u);
    }
    Check(ptr == 0x82001000u + 20u, "camera impulse pointer advances at half rate");

    float axis = 0.0f;
    for (int f = 0; f < 80; ++f) {
      axis = doax2::PaceManualOrbitAxis(axis, std::min(1.0f, axis + 0.05f));
    }
    Check(std::fabs(axis - 1.0f) <= 1e-5f, "manual orbit axis reaches clamp without Zeno stall");
  }
  {
    doax2::Native60PostHoldCounter phase;
    int32_t val = 33;
    int ticks = 0;
    while (val > 0) {
      val = doax2::PaceVolleyPhaseCountdown(phase, val, val - 1, 4u, 4u);
      ++ticks;
    }
    Check(ticks == 66, "phase 4 countdown 33 takes exact 66 frames");
    Check(doax2::PaceVolleyPhaseCountdown(phase, 300, 0, 5u, 6u) == 0,
          "phase skip to zero passes through immediately");

    doax2::RumbleCadence rc;
    Check(rc.ShouldHoldRumble(0u) && !rc.ShouldHoldRumble(1u) && !rc.ShouldHoldRumble(0u) &&
              rc.ShouldHoldRumble(0u),
          "rumble cadence alternates on active frames and ignores pause");
    Check(doax2::ShouldRestoreRumbleChannel({0x82100000u, 10u, 1u, 1u, 1u}) &&
              !doax2::ShouldRestoreRumbleChannel({0x82100000u, 0u, 1u, 1u, 1u}),
          "rumble restore gate requires active non-zero duration");

    doax2::Native60PreHoldCounter delay;
    int32_t d = 6;
    int fired_at = -1;
    for (int f = 1; f <= 20; ++f) {
      const auto plan = delay.PrepareDecrement(d);
      if (plan.pre_value == 1) fired_at = f;
      d = delay.CommitDecrement(plan, plan.pre_value > 0 ? plan.pre_value - 1 : 0);
      if (fired_at != -1) break;
    }
    Check(fired_at == 12, "voice delay pre-hold fires on exact 2x frame");

    doax2::VolleyVoiceTauntGuard guard;
    Check(!guard.ShouldSuppressDuplicateTaunt(0u, 300u) &&
              guard.ShouldSuppressDuplicateTaunt(0u, 300u) &&
              !guard.ShouldSuppressDuplicateTaunt(0u, 301u) &&
              !guard.ShouldSuppressDuplicateTaunt(0u, 600u) &&
              guard.ShouldSuppressDuplicateTaunt(0u, 600u) &&
              !guard.ShouldSuppressDuplicateTaunt(0u, 0u) &&
              !guard.ShouldSuppressDuplicateTaunt(0u, 300u),
          "idle taunt guard suppresses duplicate 300-frame fires");
  }
  {
    const float pre = doax2::PaceHalfFloat(10.0f);
    Check(std::fabs(pre - 5.0f) <= 1e-6f &&
              std::fabs(doax2::RestoreIfUnchanged(10.0f, pre, pre) - 10.0f) <= 1e-6f &&
              std::fabs(doax2::RestoreIfUnchanged(10.0f, pre, -10.0f) - (-10.0f)) <= 1e-6f,
          "serve pulse halves step and preserves boundary flip");

    float alpha = 0.0f;
    for (int f = 0; f < 40; ++f) {
      alpha = doax2::PaceHudBannerOpacity(alpha, std::min(1.0f, alpha + 0.05f));
    }
    Check(std::fabs(alpha - 1.0f) <= 1e-5f, "HUD banner fade-in completes in exact 40 frames");
    for (int f = 0; f < 40; ++f) {
      alpha = doax2::PaceHudBannerOpacity(alpha, std::max(0.0f, alpha - 0.05f));
    }
    Check(std::fabs(alpha) <= 1e-5f, "HUD banner fade-out completes in exact 40 frames");

    float vx = 10.0f;
    for (int i = 0; i < 2; ++i) vx = doax2::PaceDeadBallDragXZ(vx * 0.98f);
    Check(std::fabs(vx - 10.0f * 0.98f) <= 1e-5f, "dead-ball drag sqrt(0.98) matches 30-Hz");
    Check(doax2::PaceBallRotHalfStep(1000, 2024) == 1512 &&
              doax2::PaceBallSpinLinearDecay(20, 12) == 16 &&
              doax2::PaceBallSpinLinearDecay(6, 0) == 2 &&
              doax2::PaceBallSpinLinearDecay(2, 0) == 0,
          "ball spin rotation half-step and linear decay exact");

    doax2::VolleyPathPlayback60 path;
    const std::array<std::array<float, 3>, 3> deltas = {{
        {{1.0f, 2.0f, -1.0f}},
        {{2.0f, 0.0f, 4.0f}},
        {{-3.0f, 1.0f, 2.0f}},
    }};
    std::array<float, 3> pos = {0.0f, 0.0f, 0.0f};
    uint32_t idx = 0;
    uint32_t ptr = 0x82900000u;
    int frames = 0;
    while (idx < 3u) {
      const auto pos_before = pos;
      const uint32_t idx_before = idx;
      const uint32_t ptr_before = ptr;
      for (size_t i = 0; i < 3; ++i) pos[i] += deltas[idx][i];
      ++idx;
      ptr += doax2::kVolleyPathStride;
      const auto res = path.Step(0u, 1u, idx_before, ptr_before, pos_before, 1u, idx, ptr, pos);
      pos = res.pos;
      idx = res.index;
      ptr = res.ptr;
      ++frames;
      if (frames == 1) {
        Check(std::fabs(pos[0] - 0.5f) <= 1e-5f && std::fabs(pos[1] - 1.0f) <= 1e-5f &&
                  std::fabs(pos[2] - (-0.5f)) <= 1e-5f,
              "scripted path interpolates exact midpoint on half-frame 0");
      }
    }
    Check(frames == 6 && std::fabs(pos[0]) <= 1e-5f && std::fabs(pos[1] - 3.0f) <= 1e-5f &&
              std::fabs(pos[2] - 5.0f) <= 1e-5f,
          "scripted path completes 3 keyframes in 6 smooth frames with zero drift");
  }
  {
    doax2::TugStepHold60 cd{true};
    uint32_t val = 90u;
    int ticks = 0;
    while (val > 0u && ticks < 250) {
      if (const auto pre = cd.Begin(val)) val = *pre;
      val -= 1u;
      if (const auto post = cd.End(val)) val = *post;
      ++ticks;
    }
    Check(ticks == 180 && val == 0u,
          "tug countdown 90 takes exact 180 frames including 1 -> 0 pre-hold");
    val = 60u;
    ticks = 0;
    while (val > 0u && ticks < 200) {
      if (const auto pre = cd.Begin(val)) val = *pre;
      val -= 1u;
      if (const auto post = cd.End(val)) val = *post;
      ++ticks;
    }
    Check(ticks == 120 && val == 0u, "tug reloaded countdown 60 takes exact 120 frames");
    val = 1u;
    if (const auto pre = cd.Begin(val)) val = *pre;
    Check(val == 2u, "tug countdown pre-bumps 1 -> 2 on held frame");
    if (const auto post = cd.End(val)) val = *post;
    Check(val == 1u, "tug countdown restores 2 -> 1 when game did not decrement");

    doax2::TugStepHold60 ready{true};
    uint32_t rval = 29u;
    rval = ready.OnInitFallthroughDecrement(rval);
    Check(rval == 30u, "tug READY-GO fallthrough restores initial count 30");
    int rticks = 1;
    while (rval > 0u && rticks < 100) {
      if (const auto pre = ready.Begin(rval)) rval = *pre;
      rval -= 1u;
      if (const auto post = ready.End(rval)) rval = *post;
      ++rticks;
    }
    Check(rticks == 60 && rval == 0u, "tug READY-GO countdown 30 takes exact 60 frames");

    doax2::TugStepHold60 up{false};
    uint32_t frames_in_state = 0u;
    int unlocked_frame = -1;
    for (int f = 0; f < 20; ++f) {
      if (f > 0) frames_in_state += 1u;
      if (const auto fix = up.ObserveIncrement(frames_in_state)) frames_in_state = *fix;
      if (frames_in_state > 5u) {
        unlocked_frame = f;
        break;
      }
    }
    Check(unlocked_frame == 12, "tug frames_in_state > 5 unlocks on exact 12th 60-Hz frame");

    doax2::TugMashBoostHold60 mash;
    uint32_t mash_cnt = 0u;
    float extra_anim = 0.0f;
    for (int f = 0; f < 24; ++f) {
      const uint32_t before_cnt = mash_cnt;
      float speed = 1.0f;
      if (f < 8) {
        mash_cnt += 1u;
        speed = 2.0f;
      }
      if (const auto fix = mash.Step(4u, before_cnt, mash_cnt, speed)) speed = *fix;
      extra_anim += (speed - 1.0f) * 0.5f;
    }
    Check(std::fabs(extra_anim - 8.0f) <= 1e-6f,
          "tug human 8 rapid mash presses yield exact +8.0 extra anim frames");
    Check(!mash.Step(0u, 8u, 8u, 1.0f).has_value() && mash.carry_ticks == 0,
          "tug human mash carry resets on phase exit");

    doax2::TugCpuMashPacer60 cpu_mash;
    uint32_t accum = 0u;
    uint32_t cpu_cnt = 0u;
    float cpu_extra = 0.0f;
    for (int f = 0; f < 20; ++f) {
      const uint32_t ab = accum;
      const uint32_t cb = cpu_cnt;
      accum += 12u;
      float speed = 1.0f;
      if (accum > 30u) {
        speed = 2.0f;
        cpu_cnt += 1u;
        accum %= 30u;
      }
      if (const auto ov = cpu_mash.Step(4u, ab, cb, speed)) {
        accum = ov->accum;
        cpu_cnt = ov->count;
        speed = ov->speed;
      }
      cpu_extra += (speed - 1.0f) * 0.5f;
    }
    Check(cpu_cnt == 3u && std::fabs(cpu_extra - 3.0f) <= 1e-6f,
          "tug CPU mash steps at exact 30 Hz and yields +1.0 extra anim frame per pulse");

    doax2::TugAiCooldownHold60 ai_cd;
    int32_t cd_val = 3;
    int idle_fires = 0;
    int first_idle_tick = -1;
    for (int f = 1; f <= 10; ++f) {
      if (const auto pre = ai_cd.Begin(cd_val, false, true)) cd_val = *pre;
      if (cd_val > 0) {
        cd_val -= 1;
      } else {
        ++idle_fires;
        if (first_idle_tick < 0) first_idle_tick = f;
      }
      if (const auto post = ai_cd.End(cd_val)) cd_val = *post;
    }
    Check(first_idle_tick == 8 && idle_fires == 2,
          "tug AI cooldown 3 fires first idle roll on tick 8 and paces cd==0 at 30 Hz");
    cd_val = 0;
    Check(!ai_cd.Begin(cd_val, true, true).has_value(),
          "tug AI 1-frame opponent edge never gated on held tick");

    std::array<doax2::TugInputHistoryEntry, 16> ring{};
    for (auto& e : ring) e = {999u, 0u};
    ring[4] = {1u, 0x4u};
    ring[5] = {12u, 0u};
    Check(doax2::TugLookbackAgeMatch(ring, 5u, doax2::kTugLookbackMask, 12) == 0x4u,
          "tug lookback matches 12-frame-old (200ms) press and returns full edge word");
    ring[5] = {13u, 0u};
    Check(doax2::TugLookbackAgeMatch(ring, 5u, doax2::kTugLookbackMask, 12) == 0u,
          "tug lookback rejects 13-frame-old press");
    ring[4] = {1u, 0x18u};
    ring[5] = {5u, 0u};
    Check(doax2::TugLookbackAgeMatch(ring, 5u, doax2::kTugLookbackMask, 12) == 0x18u,
          "tug lookback returns full edge word including upper bits");

    const auto rope_comp = doax2::ComputeTugRopeCfgCompensation(-0.02f, 0.90f, 0.5f);
    Check(rope_comp.has_value() && std::fabs(rope_comp->gravity * 0.5f - (-0.02f)) <= 1e-6f &&
              std::fabs(std::pow(rope_comp->damping, 1.0f / 0.5f) - 0.90f) <= 1e-5f,
          "tug rope cfg compensation cancels 0.5 game_step gravity and inverted powf exponent");
    Check(!doax2::ComputeTugRopeCfgCompensation(-0.02f, 0.90f, 1.0f).has_value(),
          "tug rope cfg compensation inactive at 1.0 game_step");

    doax2::TugRopeMidpointState60 rope;
    std::array<doax2::TugRopeNodeState, doax2::kTugRopeNodeCount> s0{};
    std::array<doax2::TugRopeNodeState, doax2::kTugRopeNodeCount> s1{};
    std::array<uint32_t, doax2::kTugRopeNodeCount> pinned{};
    std::array<std::array<float, 4>, doax2::kTugRopeNodeCount> pin_pos{};
    for (size_t i = 0; i < doax2::kTugRopeNodeCount; ++i) {
      s0[i].pos = {float(i), 0.0f, 0.0f, 1.0f};
      s1[i].pos = {float(i) + 2.0f, 4.0f, -2.0f, 1.0f};
    }
    pinned[0] = 1u;
    pinned[40] = 1u;
    pin_pos[0] = {10.0f, 1.0f, 2.0f, 1.0f};
    pin_pos[40] = {-10.0f, 1.0f, 2.0f, 1.0f};
    rope.CommitSimStep(s0);
    Check(rope.IsHoldTick(), "tug rope schedules hold tick after sim step");
    rope.ConsumeHoldTick();
    Check(!rope.IsHoldTick(), "tug rope consumes hold tick cleanly");
    rope.CommitSimStep(s1);
    const auto mid = rope.ComputeMidpointPositions(pinned, pin_pos);
    Check(std::fabs(mid[0][0] - 10.0f) <= 1e-6f && std::fabs(mid[40][0] + 10.0f) <= 1e-6f &&
              std::fabs(mid[20][0] - 21.0f) <= 1e-6f && std::fabs(mid[20][1] - 2.0f) <= 1e-6f &&
              std::fabs(mid[20][2] + 1.0f) <= 1e-6f,
          "tug rope midpoint averages free nodes and pins endpoints to live hand positions");

    const float fov0 = 0.78539816f;
    const auto fov1 = doax2::PaceTugFallFovStep(fov0, fov0 - doax2::kTugFallFovStep30);
    Check(fov1 && std::fabs((*fov1 - fov0) + doax2::kTugFallFovStep30 * 0.5f) <= 1e-7f,
          "tug fall FOV zoom step halved");
    Check(!doax2::PaceTugFallFovStep(fov0, 0.5f).has_value(),
          "tug fall FOV jump reset untouched");

    Check(doax2::TugDoubleDurationU16(0u) == 0u && doax2::TugDoubleDurationU16(15u) == 30u &&
              doax2::TugDoubleDurationU16(0x6000u) == 0x7FFFu,
          "tug u16 duration doubling clamps safely");

    float v_free = 1.0f;
    for (int i = 0; i < 2; ++i) {
      const auto pv = doax2::PaceTugFloatVelocityDamp(v_free, v_free * 0.8f);
      Check(pv.has_value(), "tug float free decay step valid");
      v_free = *pv;
    }
    Check(std::fabs(v_free - 0.8f) <= 1e-6f,
          "two 60-Hz tug float velocity damp steps match one 0.8f 30-Hz step");
    float v_forced = 0.5f;
    const float forcing = 0.3f;
    for (int i = 0; i < 2; ++i) {
      const float raw_after = (v_forced + forcing) * 0.8f;
      const auto pv = doax2::PaceTugFloatVelocityDamp(v_forced, raw_after);
      Check(pv.has_value(), "tug float forced damp step valid");
      v_forced = *pv;
    }
    Check(std::fabs(v_forced - (0.5f + forcing) * 0.8f) <= 1e-5f,
          "two 60-Hz tug float forced steps match one 30-Hz step exactly");

    doax2::TugSplashHistory60 splash;
    std::array<float, doax2::kTugSplashSlotCount> prev_y{};
    prev_y.fill(0.5f);
    prev_y[0] = 0.015f;
    auto prep0 = splash.Prepare(prev_y, 0.0f);
    Check(std::fabs(prep0[0] - 0.015f) <= 1e-6f, "tug splash first tick uses guest prev_y");
    splash.Commit();
    prev_y[0] = 0.007f;
    auto prep1 = splash.Prepare(prev_y, 0.0f);
    Check(std::fabs(prep1[0] - 0.015f) <= 1e-6f,
          "tug splash substitutes 2-tick-old y while descending above water");
    Check(splash.ResolveUntouched(0u, 0.015f).has_value() &&
              std::fabs(*splash.ResolveUntouched(0u, 0.015f) - 0.007f) <= 1e-6f,
          "tug splash restores untouched slot if skipped");
    splash.Commit();
    prev_y[0] = -0.001f;
    auto prep2 = splash.Prepare(prev_y, 0.0f);
    Check(std::fabs(prep2[0] + 0.001f) <= 1e-6f,
          "tug splash never substitutes once below water preventing double splash");

    doax2::TugStepHold60 card_hold{false};
    uint32_t card_frames = 0u;
    int card_ticks = 0;
    while (card_ticks < 700) {
      card_hold.Begin(card_frames);
      ++card_frames;
      ++card_ticks;
      const bool dismissed = (card_frames >= 300u);
      if (const auto post = card_hold.End(card_frames)) {
        card_frames = *post;
      }
      if (dismissed) {
        break;
      }
    }
    Check(card_ticks == 599,
          "tug controls card 300-frame auto-dismiss spans 599 60-Hz ticks");

    for (int32_t duration : {35, 90}) {
      doax2::TugBannerPairedHold60 banner;
      int32_t elapsed = 0;
      int32_t rem = duration;
      int visible_ticks = 0;
      int32_t prev_drawn_elapsed = -1;
      while (rem > 0 && visible_ticks < 300) {
        if (const auto pre = banner.Begin(elapsed, rem)) {
          rem = int32_t(*pre);
        }
        ++elapsed;
        --rem;
        Check(elapsed >= prev_drawn_elapsed,
              "tug banner elapsed stays monotonic during 60-Hz hold frames");
        prev_drawn_elapsed = elapsed;
        ++visible_ticks;
        const auto act = banner.End(uint32_t(rem));
        if (act.store_remaining) {
          rem = int32_t(*act.store_remaining);
        }
        if (act.store_elapsed) {
          elapsed = *act.store_elapsed;
        }
      }
      Check(visible_ticks == duration * 2 && elapsed == duration && rem == 0,
            "tug banner paired hold doubles duration while preserving elapsed/remaining lockstep");
    }

    doax2::TugWaterWipePacer60 wipe;
    uint32_t wipe_rem = 30u;
    uint32_t wipe_total = 30u;
    uint32_t wipe_sprite = 0u;
    int captures = 0;
    int wipe_ticks = 0;
    int sprite_advances = 0;
    while (wipe_rem > 0u && wipe_ticks < 200) {
      const bool paused = (wipe_ticks == 0 || wipe_ticks == 1);
      if (const auto d = wipe.Begin(wipe_rem, wipe_total, wipe_sprite, paused)) {
        wipe_rem = *d;
        wipe_total = *d;
      }
      if (!paused && wipe_rem == wipe_total) {
        ++captures;
      }
      const uint32_t prev_sprite = wipe_sprite;
      if (!paused) {
        --wipe_rem;
        wipe_sprite = (wipe_sprite + 1u) % 15u;
      }
      if (const auto restore = wipe.End(wipe_rem, wipe_sprite)) {
        wipe_sprite = *restore;
      }
      if (!paused && wipe_sprite != prev_sprite) {
        ++sprite_advances;
      }
      ++wipe_ticks;
    }
    Check(captures == 1 && wipe_ticks == 62 && wipe_total == 60u && sprite_advances == 30,
          "tug water wipe doubles smooth 60-Hz sweep, captures once, survives pause, and paces sprite sheet");
  }
  {
    doax2::ButtStepHold60 ai_cd{};
    uint32_t cd = 15u;
    int ticks = 0;
    while (cd > 0u && ticks < 50) {
      if (const auto pre = ai_cd.Begin(cd)) cd = *pre;
      cd -= 1u;
      if (const auto post = ai_cd.End(cd)) cd = *post;
      ++ticks;
    }
    Check(ticks == 30 && cd == 0u,
          "butt AI wait cooldown 15 takes exact 30 frames including 1 -> 0 pre-hold");
    cd = 1u;
    if (const auto pre = ai_cd.Begin(cd)) cd = *pre;
    Check(cd == 2u, "butt step hold pre-bumps 1 -> 2 on held frame");
    if (const auto post = ai_cd.End(cd)) cd = *post;
    Check(cd == 1u, "butt step hold restores 2 -> 1 when guest did not decrement");
    if (const auto pre = ai_cd.Begin(cd)) cd = *pre;
    cd = 0u;
    Check(!ai_cd.End(cd).has_value() && cd == 0u,
          "butt step hold passes through external zero clear");
    for (uint32_t payout_init : {90u, 60u}) {
      uint32_t pcd = payout_init;
      int pticks = 0;
      while (pcd > 0u && pticks < 250) {
        if (const auto pre = ai_cd.Begin(pcd)) pcd = *pre;
        pcd -= 1u;
        if (const auto post = ai_cd.End(pcd)) pcd = *post;
        ++pticks;
      }
      Check(pticks == int(payout_init * 2u) && pcd == 0u,
            "butt payout countdown takes exact 2x frames across reloads");
    }

    doax2::ButtPhaseTimerHold60 phase{};
    uint32_t timer = 90u;
    int cam_fires = 0;
    int cam_fire_tick = -1;
    int st1_ticks = 0;
    while (timer > 0u && st1_ticks < 220) {
      if (const auto pre = phase.Begin(1u, timer, 45u)) timer = *pre;
      timer -= 1u;
      if (timer == 45u) {
        ++cam_fires;
        cam_fire_tick = st1_ticks + 1;
      }
      if (const auto post = phase.End(1u, timer)) timer = *post;
      ++st1_ticks;
    }
    Check(st1_ticks == 180 && cam_fires == 1 && cam_fire_tick == 90 && timer == 0u,
          "butt state 1 countdown 90 takes 180 frames and fires ==45 once at tick 90");

    timer = 46u;
    phase.Reset();
    if (const auto pre = phase.Begin(1u, timer, 45u)) timer = *pre;
    Check(timer == 47u, "butt phase timer pre-bumps K+1 on hold tick");
    if (const auto post = phase.End(1u, timer)) timer = *post;
    Check(timer == 46u, "butt phase timer restores K+1 on early return without flipping parity");
    if (const auto pre = phase.Begin(1u, timer, 45u)) timer = *pre;
    Check(timer == 47u, "butt phase timer re-arms K+1 pre-bump after paused tick");
    timer -= 1u;
    Check(!phase.End(1u, timer).has_value() && timer == 46u,
          "butt phase timer consumes K+1 hold without firing K");
    Check(!phase.Begin(1u, timer, 45u).has_value(),
          "butt phase timer steps K+1 -> K on second tick");
    timer -= 1u;
    Check(!phase.End(1u, timer).has_value() && timer == 45u,
          "butt phase timer reaches K cleanly");

    timer = 46u;
    phase.Reset();
    if (const auto pre = phase.Begin(1u, timer, 45u)) timer = *pre;
    Check(!phase.End(2u, 64u).has_value(),
          "butt phase timer state skip during pre-bump cleanly transitions without restoring old timer");
    int st2_fires = 0;
    int st2_ticks = 0;
    timer = 64u;
    while (timer > 0u && st2_ticks < 200) {
      if (const auto pre = phase.Begin(2u, timer, 45u)) timer = *pre;
      timer -= 1u;
      if (timer == 45u) ++st2_fires;
      if (const auto post = phase.End(2u, timer)) timer = *post;
      ++st2_ticks;
    }
    Check(st2_ticks == 128 && st2_fires == 1 && timer == 0u,
          "butt state 2 countdown fires dynamic trigger_k exactly once");

    phase.Reset();
    uint32_t st3_timer = 0u;
    for (int f = 0; f < 20; ++f) {
      Check(!phase.Begin(3u, st3_timer, 0u).has_value(), "butt state 3 count-up never pre-bumps");
      st3_timer += 1u;
      if (const auto post = phase.End(3u, st3_timer)) st3_timer = *post;
    }
    Check(st3_timer == 10u, "butt state 3 count-up advances 10 times in 20 frames");

    Check(!phase.Begin(3u, st3_timer, 0u).has_value(), "butt state 3 before transition");
    Check(!phase.End(4u, 49u).has_value(),
          "butt state 3 -> 4 transition preserves 49 so ==49 does not double-fire");
    uint32_t st4_timer = 49u;
    int st4_fires = 0;
    int st4_ticks = 0;
    while (st4_timer > 0u && st4_ticks < 150) {
      if (const auto pre = phase.Begin(4u, st4_timer, 49u)) st4_timer = *pre;
      st4_timer -= 1u;
      if (st4_timer == 49u) ++st4_fires;
      if (const auto post = phase.End(4u, st4_timer)) st4_timer = *post;
      ++st4_ticks;
    }
    Check(st4_ticks == 98 && st4_fires == 0 && st4_timer == 0u,
          "butt state 4 finishes 49 -> 0 in 98 frames without re-firing ==49");
    Check(!phase.Begin(5u, 30u, 0u).has_value() && !phase.End(5u, 30u).has_value(),
          "butt state 5 resets phase timer cleanly");

    doax2::ButtInputBuffer16 ibuf{};
    std::array<int32_t, 8> gx{};
    std::array<int32_t, 8> gy{};
    auto guest_shift_and_sample = [&](int32_t nx, int32_t ny) {
      ibuf.BeforeShift(gx[0], gy[0]);
      for (size_t i = 7u; i > 0u; --i) {
        gx[i] = gx[i - 1u];
        gy[i] = gy[i - 1u];
      }
      gx[0] = nx;
      gy[0] = ny;
      if (const auto proj = ibuf.AfterSample(gx[0], gy[0])) {
        gx[7] = proj->first;
        gy[7] = proj->second;
      }
    };
    auto guest_scan = [&]() -> std::pair<int32_t, int32_t> {
      for (size_t i = 0u; i < 8u; ++i) {
        if (gx[i] != 0) return {gx[i], 0};
        if (gy[i] != 0) return {0, gy[i]};
      }
      return {0, 0};
    };
    guest_shift_and_sample(1, 0);
    Check(guest_scan().first == 1, "butt input buffer captures human edge on tick 0");
    for (int t = 1; t < 16; ++t) {
      guest_shift_and_sample(0, 0);
      Check(guest_scan().first == 1, "butt input buffer retains edge across all 16 ticks (267ms)");
    }
    guest_shift_and_sample(0, 0);
    Check(guest_scan().first == 0 && guest_scan().second == 0,
          "butt input buffer expires edge on tick 16");
    ibuf.Reset();
    gx.fill(0);
    gy.fill(0);
    guest_shift_and_sample(1, 0);
    for (int t = 1; t < 10; ++t) guest_shift_and_sample(0, 0);
    Check(gx[7] == 1 && gx[0] == 0, "butt input buffer projects aged edge only into slot 7");
    gx[0] = -1;
    Check(guest_scan().first == -1, "butt CPU slot-0 injection wins priority over projected slot 7");
    guest_shift_and_sample(0, 0);
    Check(gx[1] == -1 && gx[7] == 0,
          "butt BeforeShift syncs CPU slot-0 injection and stops projecting older slot 7");

    doax2::ButtFloatMidpointState60 flt{};
    doax2::ButtFloatPhysicsState st{0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f};
    auto step_float_sim = [](const doax2::ButtFloatPhysicsState& in) {
      doax2::ButtFloatPhysicsState out = in;
      out.vy = in.vy * 0.95f + (0.10f - in.y) * 0.12f;
      out.y = in.y + out.vy;
      out.vel_x = (in.vel_x + 0.01f) * 0.8f;
      out.rot_x = in.rot_x + 0.001f;
      out.vel_z = (in.vel_z - 0.01f) * 0.8f;
      out.rot_z = in.rot_z - 0.001f;
      return out;
    };
    flt.SyncExternalState(st, true);
    Check(!flt.IsHoldTick(), "butt float starts with sim tick");
    const auto sim0 = step_float_sim(st);
    st = flt.CommitSimStep(st, sim0);
    Check(std::fabs(st.y - 0.5f * sim0.y) <= 1e-6f &&
              std::fabs(st.rot_x - 0.5f * sim0.rot_x) <= 1e-6f,
          "butt float sim tick publishes exact visual midpoint");
    st.vy += 0.005f;
    flt.SyncExternalState(st, true);
    Check(flt.IsHoldTick(), "butt float schedules hold tick after sim tick");
    st = flt.ConsumeHoldTick();
    Check(std::fabs(st.y - sim0.y) <= 1e-6f &&
              std::fabs(st.vy - (sim0.vy + 0.005f)) <= 1e-6f,
          "butt float hold tick publishes endpoint and preserves pre-hold vy impulse");
    st.vy += 0.010f;
    st.vel_x = 0.0f;
    st.vel_z = 0.0f;
    flt.SyncExternalState(st, true);
    const auto prep = flt.PrepareSimInput();
    Check(prep.has_value() && std::fabs(prep->vy - (sim0.vy + 0.015f)) <= 1e-6f &&
              prep->vel_x == 0.0f && prep->vel_z == 0.0f,
          "butt float conserves both vy impulses and syncs external velX/velZ zeroing");
    st.y = -0.25f;
    flt.SyncExternalState(st, true);
    Check(!flt.has_sim && !flt.IsHoldTick(),
          "butt float detects external platform reset and resets cleanly");
    flt.CommitSimStep(st, step_float_sim(st));
    flt.SyncExternalState(st, false);
    Check(!flt.has_sim, "butt float resets when float_phys_en == 0");

    Check(doax2::ButtPaceYawStep(2730) == 1365 && doax2::ButtPaceYawStep(1) == 1 &&
              doax2::ButtPaceYawStep(0) == 0 && doax2::ButtPaceYawStep(-10) == -10,
          "butt yaw speed halves 2730 -> 1365 and preserves <= 1");

    std::array<doax2::ButtAiReactionEdge60, 2> edges{};
    Check(!edges[0].ShouldSuppressReaction(10u, 1u, 0) &&
              !edges[0].ShouldSuppressReaction(10u, 1u, 1) &&
              edges[0].ShouldSuppressReaction(10u, 1u, 1) &&
              !edges[0].ShouldSuppressReaction(11u, 1u, 1) &&
              edges[0].ShouldSuppressReaction(11u, 1u, 1) &&
              !edges[0].ShouldSuppressReaction(11u, 1u, 2) &&
              !edges[0].ShouldSuppressReaction(11u, 1u, 1) &&
              !edges[1].ShouldSuppressReaction(10u, 1u, 1) &&
              edges[1].ShouldSuppressReaction(10u, 1u, 1),
          "butt AI reaction edge allows exactly one frame-1 roll per attack for 1P and CPU-vs-CPU");

    Check(doax2::ButtDoubleHudFadeMax(20u) == 40u &&
              !doax2::ButtDoubleHudFadeMax(40u).has_value() &&
              !doax2::ButtDoubleHudFadeMax(0u).has_value(),
          "butt HUD fade max doubles 20 -> 40 once");

    doax2::ButtOutroExitFadeEdge60 outro{};
    Check(!outro.ShouldSuppressDuplicateFade(104, 120u) &&
              !outro.ShouldSuppressDuplicateFade(105, 120u) &&
              outro.ShouldSuppressDuplicateFade(105, 120u) &&
              !outro.ShouldSuppressDuplicateFade(106, 120u) &&
              !outro.ShouldSuppressDuplicateFade(0, 120u) &&
              !outro.ShouldSuppressDuplicateFade(105, 120u) &&
              outro.ShouldSuppressDuplicateFade(105, 120u) &&
              !outro.ShouldSuppressDuplicateFade(0, 10u),
          "butt State 5 exit-fade edge suppresses duplicate total-15 tick and re-arms across matches");
  }
  {
    doax2::PoolStepHold60 cd{true};
    uint32_t val = 15u;
    int ticks = 0;
    while (val > 0u && ticks < 50) {
      if (const auto pre = cd.Begin(val)) val = *pre;
      val -= 1u;
      if (const auto post = cd.End(val)) val = *post;
      ++ticks;
    }
    Check(ticks == 30 && val == 0u,
          "pool countdown 15 takes exact 30 frames including 1 -> 0 pre-hold");
    val = 1u;
    if (const auto pre = cd.Begin(val)) val = *pre;
    Check(val == 2u, "pool countdown pre-bumps 1 -> 2 on held frame");
    if (const auto post = cd.End(val)) val = *post;
    Check(val == 1u, "pool countdown restores 2 -> 1 when guest does not decrement");

    doax2::PoolStepHold60 banner{true};
    uint32_t bval = 31u;
    bval = banner.OnInitFallthroughDecrement(bval);
    Check(bval == 32u, "pool banner fallthrough restores 31 -> 32");
    int bticks = 1;
    while (bval > 0u && bticks < 100) {
      if (const auto pre = banner.Begin(bval)) bval = *pre;
      bval -= 1u;
      if (const auto post = banner.End(bval)) bval = *post;
      ++bticks;
    }
    Check(bticks == 64 && bval == 0u, "pool 32-frame banner takes exact 64 frames");

    doax2::PoolStepHold60 up{false};
    uint32_t clock = 0u;
    for (int i = 0; i < 30; ++i) {
      up.Begin(clock);
      clock += 1u;
      if (const auto post = up.End(clock)) clock = *post;
    }
    Check(clock == 15u, "pool count-up advances 15 times in 30 frames");

    doax2::PoolPayoutWaitHold60 payout{};
    uint32_t pt = 0u;
    int fire90_count = 0;
    int fire90_tick = -1;
    for (int f = 1; f <= 200; ++f) {
      payout.Begin(pt);
      if (pt == 90u) {
        ++fire90_count;
        fire90_tick = f;
      }
      pt += 1u;
      if (const auto post = payout.End(pt)) pt = *post;
    }
    Check(fire90_count == 1 && fire90_tick == 181,
          "pool payout wait fires ==90 once at exact 2x tick 181");

    doax2::PoolLandingLockHold60 lock{};
    uint32_t lval = 10u;
    int pre_input_ticks = 0;
    int land_fires = 0;
    int land_tick = -1;
    for (int f = 1; f <= 30 && lval > 0u; ++f) {
      if (lval == 1u) ++pre_input_ticks;
      lock.Begin(lval);
      lval -= 1u;
      bool landed = (lval == 0u);
      const auto act = lock.End(lval);
      if (act.store_lock) lval = *act.store_lock;
      if (act.suppress_landing) landed = false;
      if (landed) {
        ++land_fires;
        land_tick = f;
      }
    }
    Check(pre_input_ticks == 2 && land_fires == 1 && land_tick == 20 && lval == 0u,
          "pool landing lock spans exact 2x ticks with 2-tick ==1 pre-input window and single landing");

    doax2::PoolRhythmBonusHold60 rhythm{};
    uint32_t rval = 0u;
    rval = 2u;
    if (const auto fix = rhythm.Step(0u, rval)) rval = *fix;
    Check(rval == 2u, "pool rhythm bonus accepts fresh 0 -> 2 init");
    std::array<uint32_t, 5> observed_rhythm{};
    for (size_t i = 0; i < observed_rhythm.size(); ++i) {
      observed_rhythm[i] = rval;
      const uint32_t rb = rval;
      if (rval > 0u) rval -= 1u;
      if (const auto fix = rhythm.Step(rb, rval)) rval = *fix;
      Check(rval <= 2u, "pool rhythm bonus never exceeds 2 avoiding srw underflow");
    }
    Check(observed_rhythm[0] == 2u && observed_rhythm[1] == 2u &&
              observed_rhythm[2] == 1u && observed_rhythm[3] == 1u &&
              observed_rhythm[4] == 0u,
          "pool rhythm bonus holds 2 for 2 ticks and 1 for 2 ticks strictly in {2,1,0}");

    Check(doax2::PoolDoubleHoldThreshold(0u, 4u) == 8u &&
              !doax2::PoolDoubleHoldThreshold(4u, 3u).has_value() &&
              !doax2::PoolDoubleHoldThreshold(0u, 1u).has_value(),
          "pool hold threshold doubles 0 -> 4 to 8 and ignores other transitions");

    const auto snap = doax2::PoolScaleSnapInit(5u, 2.0f, -1.0f, 4.0f);
    Check(snap.has_value() && snap->frames == 10u &&
              std::fabs(snap->dx - 1.0f) <= 1e-6f &&
              std::fabs(snap->dy + 0.5f) <= 1e-6f &&
              std::fabs(snap->dz - 2.0f) <= 1e-6f &&
              !doax2::PoolScaleSnapInit(10u, 1.0f, 0.0f, 0.0f).has_value() &&
              !doax2::PoolScaleSnapInit(5u, std::numeric_limits<float>::quiet_NaN(), 0.0f, 0.0f)
                   .has_value(),
          "pool snap init scales 5 -> 10 and halves delta cleanly");

    Check(doax2::PoolDoublePhaseTimer(200u) == 400u &&
              doax2::PoolDoublePhaseTimer(15u) == 30u &&
              doax2::PoolDoublePhaseTimer(1u) == 1u &&
              doax2::PoolDoublePhaseTimer(0u) == 0u,
          "pool phase timer doubles > 1 and preserves solo-fall 1");

    Check(doax2::PoolDoublePadBlend(5u, 5u) == 10u &&
              doax2::PoolDoublePadBlend(2u, 2u) == 4u &&
              !doax2::PoolDoublePadBlend(10u, 10u).has_value() &&
              !doax2::PoolDoublePadBlend(4u, 5u).has_value(),
          "pool pad blend doubles 5 -> 10 and 2 -> 4 once");

    Check(doax2::PoolDoubleInlineTextOutDuration(4u, 1u, 0, 15) == 30u &&
              !doax2::PoolDoubleInlineTextOutDuration(4u, 1u, 0, 30).has_value() &&
              !doax2::PoolDoubleInlineTextOutDuration(4u, 2u, 0, 15).has_value(),
          "pool inline text out duration doubles 15 -> 30 once");

    doax2::PoolAnimFrameHold60 anim_hold{};
    uint32_t af = 0u;
    uint32_t alen = 10u;
    int finish_tick = -1;
    for (int f = 1; f <= 20; ++f) {
      if (const auto pre = anim_hold.Begin(af, alen)) alen = *pre;
      af += 1u;
      const bool finished = (af == alen - 5u);
      if (finished) {
        finish_tick = f;
        af = 0u;
        alen = 12u;
      }
      const auto act = anim_hold.End(af, alen);
      if (act.restore_anim_len) alen = *act.restore_anim_len;
      if (act.store_frame) af = *act.store_frame;
      if (finished) break;
    }
    Check(finish_tick == 10 && alen == 12u && af == 0u,
          "pool anim frame hold pre-bumps anim_len at len-5 and finishes on exact 2x tick");

    doax2::PoolCpuPadTriggerGuard60 trig{};
    trig.RecordP1AnimStep(false);
    Check(!trig.ShouldSuppress(8708u, 12u), "pool CPU pad trigger allows first frame_12 hit");
    trig.RecordP1AnimStep(true);
    Check(trig.ShouldSuppress(8708u, 12u), "pool CPU pad trigger suppresses held frame_12 repeat");
    trig.RecordP1AnimStep(false);
    Check(!trig.ShouldSuppress(8708u, 12u), "pool CPU pad trigger re-arms after frame advances");

    float amp = 1.0f;
    for (int i = 0; i < 2; ++i) {
      amp = doax2::PoolHalfStepDecay(amp, amp * 0.94f);
    }
    Check(std::fabs(amp - 0.94f) <= 1e-6f, "two 60-Hz pad idle decay steps equal one 30-Hz step");
    float neg_amp = -0.5f;
    for (int i = 0; i < 2; ++i) {
      neg_amp = doax2::PoolHalfStepDecay(neg_amp, neg_amp * 0.90f);
    }
    Check(std::fabs(neg_amp - (-0.45f)) <= 1e-6f &&
              doax2::PoolHalfStepDecay(0.0f, 0.0f) == 0.0f,
          "pad idle decay handles negative amplitudes and zero cleanly");

    Check(doax2::PoolPadSlotIndex(doax2::kPoolHopLane0PadsAddr) == 0u &&
              doax2::PoolPadSlotIndex(doax2::kPoolHopLane0PadsAddr + 56u * 160u) == 56u &&
              doax2::PoolPadSlotIndex(doax2::kPoolHopLane1PadsAddr) == 57u &&
              doax2::PoolPadSlotIndex(doax2::kPoolHopLane1PadsAddr + 56u * 160u) == 113u &&
              !doax2::PoolPadSlotIndex(doax2::kPoolHopLane0PadsAddr - 160u).has_value() &&
              !doax2::PoolPadSlotIndex(doax2::kPoolHopLane1PadsAddr + 57u * 160u).has_value() &&
              !doax2::PoolPadSlotIndex(doax2::kPoolHopLane0PadsAddr + 4u).has_value(),
          "pool pad slot index covers lane0 0..56 and lane1 57..113 and rejects OOB/misaligned");

    doax2::PoolPadPacer60 pad_pacer{};
    uint32_t pmode = 2u;
    uint32_t pframe = 0u;
    uint32_t plen = 4u;
    uint32_t ripples = 0u;
    int active_ticks = 0;
    while (pmode != 0u && active_ticks < 20) {
      const uint32_t r_before = ripples;
      const auto pre = pad_pacer.BeginActive(57u, pmode, pframe, plen);
      if (pre.pre_len) plen = *pre.pre_len;
      pframe += 1u;
      if (pframe == plen || pframe == plen + 1u) {
        pframe = 0u;
        pmode = 0u;
        plen = 180u;
      }
      if (pframe == 1u) ++ripples;
      const auto post = pad_pacer.EndActive(57u, pmode, pframe, plen);
      if (post.restore_len) plen = *post.restore_len;
      if (post.store_frame) pframe = *post.store_frame;
      if (post.restore_ripple_count) ripples = r_before;
      ++active_ticks;
    }
    Check(active_ticks == 8 && pmode == 0u && plen == 180u && ripples == 1u,
          "pool pad active mode takes exact 2x ticks, transitions cleanly to idle, and deduplicates ripples");

    std::array<float, 6> amps = {1.0f, -1.0f, 0.5f, 0.25f, -0.25f, 0.1f};
    uint32_t f80 = 0u, f84 = 10u, f88 = 0u;
    for (int t = 0; t < 2; ++t) {
      pad_pacer.BeginIdle(57u, f80, f84, f88, amps);
      std::array<float, 6> after_amps{};
      for (size_t k = 0; k < 6u; ++k) after_amps[k] = amps[k] * 0.96f;
      f80 += 1u;
      f88 += 1u;
      const auto post = pad_pacer.EndIdle(57u, after_amps);
      amps = post.paced_amps;
      if (post.restore_counters) {
        f80 = post.f80;
        f84 = post.f84;
        f88 = post.f88;
      }
    }
    Check(f80 == 1u && f88 == 1u && std::fabs(amps[0] - 0.96f) <= 1e-6f &&
              std::fabs(amps[1] + 0.96f) <= 1e-6f,
          "pool pad idle mode holds counters on odd tick and matches exact 30-Hz decay in 2 ticks");

    const auto lin_pos = doax2::PoolPaceLinearStep(1.0f, 1.04f, 0.04f);
    const auto lin_neg = doax2::PoolPaceLinearStep(1.0f, 0.98f, -0.02f);
    Check(lin_pos && std::fabs(*lin_pos - 1.02f) <= 1e-6f &&
              lin_neg && std::fabs(*lin_neg - 0.99f) <= 1e-6f &&
              !doax2::PoolPaceLinearStep(1.0f, 0.0f, 0.04f).has_value(),
          "pool linear camera step halves positive/negative steps and skips resets");

    doax2::PoolPopupPacer60 popup{};
    const auto v0_60 = doax2::PoolPopupPacer60::HalveSpawnVelocity({0.0f, 0.10f, 0.0f, 0.0f});
    Check(std::fabs(v0_60[1] - 0.05f) <= 1e-6f, "pool popup halves spawn velocity");
    float py30 = 0.0f, vy30 = 0.10f;
    const float g30 = 0.01f;
    for (int f = 0; f < 29; ++f) {
      py30 += vy30;
      vy30 -= g30;
      if (vy30 < 0.0f) vy30 = 0.0f;
    }
    float py60 = 0.0f, vy60 = v0_60[1];
    uint32_t page = 1u;
    int visible_ticks = 0;
    for (int f = 0; f < 80; ++f) {
      if (page == 0u) break;
      const uint32_t ab = page;
      const float vb = vy60;
      popup.BeginAge(0u, ab);
      if (page == 30u) {
        page = 0u;
      } else {
        page += 1u;
        py60 += vy60;
        vy60 -= g30;
        if (vy60 < 0.0f) vy60 = 0.0f;
        vy60 = doax2::PoolPopupPacer60::PaceGravityVy(vb, vy60, g30);
        ++visible_ticks;
      }
      if (const auto fix = popup.EndAge(0u, page)) page = *fix;
    }
    Check(visible_ticks == 58 && page == 0u && std::fabs(py60 - py30) < 0.03f,
          "pool popup draws exact 58 frames and matches 30-Hz apex height without premature clamp");

    doax2::PoolTallyCadence60 tally{};
    int tally_runs = 0;
    for (int f = 0; f < 20; ++f) {
      if (!tally.ShouldSkipTick(1u)) ++tally_runs;
    }
    Check(tally_runs == 10 && !tally.ShouldSkipTick(0u) && !tally.ShouldSkipTick(1u),
          "pool payout tally runs at exact 30-Hz cadence and resets when inactive");
  }
  {
    Check(doax2::FlagsIsPaused(1u, 0u) && doax2::FlagsIsPaused(0u, 1u) &&
              !doax2::FlagsIsPaused(0u, 0u) && !doax2::FlagsIsPaused(2u, 0u),
          "flags pause check matches guest byte==1 predicates");

    {
      const auto p0 = doax2::FlagsStateClockBegin(0u, 0u, 0.0f, 0.0f, false);
      Check(!p0.clock_a && !p0.clock_b && !p0.transition,
            "flags state 0 leaves state clocks untouched");
      const auto paused = doax2::FlagsStateClockBegin(2u, 2u, 5.0f, 0.0f, true);
      Check(!paused.clock_a && !paused.clock_b && !paused.transition,
            "flags paused tick skips pre-subtract and transition post-correct");

      uint32_t state = 1u;
      uint32_t next = 2u;
      float c16 = 240.5f;
      float c20 = 0.0f;
      int false_start_enable_tick = -1;
      int ready_end_tick = -1;
      const float ready_limit = 90.0f;
      for (int tick = 1; tick <= 200; ++tick) {
        const auto pre = doax2::FlagsStateClockBegin(state, next, c16, c20, false);
        if (pre.clock_a) c16 = *pre.clock_a;
        if (pre.clock_b) c20 = *pre.clock_b;
        if (state != next) {
          c16 = 0.0f;
          state = next;
        }
        if (c16 > 20.0f && false_start_enable_tick < 0) {
          false_start_enable_tick = tick;
        }
        c16 += 1.0f;
        if (c16 > ready_limit && ready_end_tick < 0) {
          ready_end_tick = tick;
          next = 4u;
        }
        const auto post = doax2::FlagsStateClockEnd(pre, c16, c20);
        if (post.clock_a) c16 = *post.clock_a;
        if (post.clock_b) c20 = *post.clock_b;
        if (ready_end_tick > 0) break;
      }
      Check(false_start_enable_tick == 43 && ready_end_tick == 181,
            "flags state 2 false-start unlocks at exact 700ms (tick 43) and READY ends at tick 181");

      state = 2u;
      next = 4u;
      c16 = 90.5f;
      c20 = 0.0f;
      int fast_start_ticks = 0;
      for (int tick = 1; tick <= 30; ++tick) {
        const auto pre = doax2::FlagsStateClockBegin(state, next, c16, c20, false);
        if (pre.clock_a) c16 = *pre.clock_a;
        if (pre.clock_b) c20 = *pre.clock_b;
        if (state != next) {
          c16 = 0.0f;
          c20 = 0.0f;
          state = next;
        }
        c16 += 1.0f;
        c20 += 1.0f;
        if (c16 <= 10.0f) ++fast_start_ticks;
        const auto post = doax2::FlagsStateClockEnd(pre, c16, c20);
        if (post.clock_a) c16 = *post.clock_a;
        if (post.clock_b) c20 = *post.clock_b;
      }
      Check(fast_start_ticks == 20 && std::fabs(c16 - 15.0f) <= 1e-6f &&
                std::fabs(c20 - 15.0f) <= 1e-6f,
            "flags state 4 fast-start window lasts exact 20 ticks (333.3ms) and both clocks track 0.5x");

      state = 6u;
      next = 6u;
      c16 = 0.0f;
      int exit_tick = -1;
      for (int tick = 1; tick <= 40; ++tick) {
        const auto pre = doax2::FlagsStateClockBegin(state, next, c16, 0.0f, false);
        if (pre.clock_a) c16 = *pre.clock_a;
        c16 += 1.0f;
        if (c16 > 15.0f) {
          exit_tick = tick;
          break;
        }
      }
      Check(exit_tick == 31, "flags state 6 post-reset exit fade finishes at tick 31 (516.7ms)");
    }

    {
      float banner = 20.0f;
      int visible_ticks = 0;
      while (banner > 0.0f && visible_ticks < 100) {
        const float mid = banner;
        banner -= 1.0f;
        ++visible_ticks;
        if (const auto paced = doax2::FlagsBannerTimerHalve60(mid, banner)) {
          banner = *paced;
        }
      }
      Check(visible_ticks == 40 && std::fabs(banner) <= 1e-6f,
            "flags GO!! 20-frame banner displays for exact 40 frames (666.7ms)");
      Check(!doax2::FlagsBannerTimerHalve60(0.0f, 0.0f).has_value() &&
                !doax2::FlagsBannerTimerHalve60(20.0f, 90.0f).has_value() &&
                !doax2::FlagsBannerTimerHalve60(std::numeric_limits<float>::quiet_NaN(), 0.0f)
                     .has_value(),
            "flags banner timer rejects zero, overwritten, and nonfinite inputs");
    }

    {
      for (uint32_t delay : {0u, 1u, 2u, 5u}) {
        doax2::FlagsCpuTimerHold60 cpu_hold{};
        uint32_t timer = delay;
        int impulses = 0;
        const int total_ticks = int((delay + 1u) * 2u * 5u);
        for (int t = 0; t < total_ticks; ++t) {
          if (const auto pre = cpu_hold.Begin(timer)) timer = *pre;
          if (timer > 0u) {
            timer -= 1u;
          } else {
            timer = delay;
          }
          if (timer == 0u) ++impulses;
          if (const auto post = cpu_hold.End(timer)) timer = *post;
        }
        Check(impulses == 5,
              "flags CPU timer hold delivers exact 1 impulse per 2*(D+1) ticks including D=0 and D=1");
      }
      doax2::FlagsCpuTimerHold60 cpu_hold{};
      const auto p0 = cpu_hold.Begin(0u);
      Check(p0 && *p0 == 2u, "flags CPU timer hold pre-stores 2 on held zero tick");
      const auto r0 = cpu_hold.End(1u);
      Check(r0 && *r0 == 0u, "flags CPU timer hold restores 0 after held zero decrement");
      Check(!cpu_hold.Begin(0u).has_value(), "flags CPU timer hold unholds next zero reroll tick");
    }

    {
      const float g_bound = doax2::PaceFlagsGauge60(0.495f, 0.480f, 0.015f, 1.0f, false);
      Check(std::fabs(g_bound - 0.4875f) <= 1e-6f,
            "flags gauge human decay below 0.5 boundary avoids tier jump");

      float h60 = 1.0f;
      h60 = doax2::PaceFlagsGauge60(h60, h60 - 0.10f + 0.60f, 0.10f, 1.0f, false);
      h60 = doax2::PaceFlagsGauge60(h60, h60 - 0.10f, 0.10f, 1.0f, false);
      Check(std::fabs(h60 - 1.50f) <= 1e-6f,
            "flags human gauge press + decay across 2 ticks matches exact 30-Hz step");

      float c60 = 1.0f;
      c60 = doax2::PaceFlagsGauge60(c60, c60 - 0.10f + 0.40f, 0.10f, 1.0f, true);
      c60 = doax2::PaceFlagsGauge60(c60, c60 - 0.10f, 0.10f, 1.0f, true);
      Check(std::fabs(c60 - 1.30f) <= 1e-6f,
            "flags CPU gauge impulse + decay across 2 ticks matches exact 30-Hz parity at strength 1.0");

      const float c_scaled =
          doax2::PaceFlagsGauge60(1.0f, 1.0f - 0.10f + 0.40f, 0.10f, 0.85f, true);
      Check(std::fabs(c_scaled - (1.0f - 0.05f + 0.40f * 0.85f)) <= 1e-6f,
            "flags CPU gauge strength scales only discrete gain and preserves half decay");

      const float floor_idle = doax2::PaceFlagsGauge60(-0.01f, -0.01f, 0.015f, 1.0f, false);
      const float floor_press =
          doax2::PaceFlagsGauge60(-0.01f, -0.01f + 0.60f, 0.015f, 1.0f, false);
      Check(std::fabs(floor_idle - (-0.01f)) <= 1e-6f &&
                std::fabs(floor_press - 0.59f) <= 1e-6f,
            "flags gauge preserves -0.01 floor clamp on idle and impulse ticks");
    }

    {
      for (uint32_t st : {0u, 1u, 2u, 3u, 4u, 6u}) {
        const auto plan = doax2::FlagsKeyframeEvalPlan(st, 10.5f);
        Check(!plan.blend_active && !plan.clamp_clock_to_one,
              "flags keyframe blender inactive outside state 5");
      }
      const auto clamp_plan = doax2::FlagsKeyframeEvalPlan(5u, 0.5f);
      Check(!clamp_plan.blend_active && clamp_plan.clamp_clock_to_one,
            "flags keyframe blender clamps state 5 clock < 1.0 preventing OOB read");
      const auto int_plan = doax2::FlagsKeyframeEvalPlan(5u, 1.0f);
      Check(!int_plan.blend_active && !int_plan.clamp_clock_to_one,
            "flags keyframe blender skips blend on integer clock");
      const auto half_plan = doax2::FlagsKeyframeEvalPlan(5u, 1.5f);
      Check(half_plan.blend_active && std::fabs(half_plan.fraction - 0.5f) <= 1e-6f &&
                !half_plan.clamp_clock_to_one,
            "flags keyframe blender activates at fractional state 5 clock");
      const auto end_plan = doax2::FlagsKeyframeEvalPlan(5u, 120.0f);
      Check(!end_plan.blend_active && !end_plan.clamp_clock_to_one,
            "flags keyframe blender stops at clock >= 120.0");
    }

    {
      doax2::FlagsPayoutRollerCadence60 roller{};
      int runs = 0;
      for (int f = 0; f < 20; ++f) {
        if (!roller.ShouldSkipTick(0u, 3u, 0u)) ++runs;
      }
      Check(runs == 10, "flags payout roller steps at exact 30-Hz cadence");
      Check(!roller.ShouldSkipTick(0u, 3u, 0u) && !roller.ShouldSkipTick(0u, 3u, 1u),
            "flags payout roller lets skip flag pass immediately even on held tick");
      Check(!roller.ShouldSkipTick(3u, 3u, 0u) && !roller.ShouldSkipTick(0u, 3u, 0u),
            "flags payout roller resets cadence when completed");

      doax2::FlagsStepHold60 wait_hold{};
      for (uint32_t init : {90u, 60u}) {
        uint32_t cd = init;
        int ticks = 0;
        while (cd > 0u && ticks < 250) {
          if (const auto pre = wait_hold.Begin(cd)) cd = *pre;
          cd -= 1u;
          if (const auto post = wait_hold.End(cd)) cd = *post;
          ++ticks;
        }
        Check(ticks == int(init * 2u) && cd == 0u,
              "flags payout wait countdown spans exact 2x ticks across 90 and 60 reloads");
      }
      uint32_t cd = 1u;
      if (const auto pre = wait_hold.Begin(cd)) cd = *pre;
      Check(cd == 2u, "flags payout wait pre-bumps 1 -> 2 on held frame");
      if (const auto post = wait_hold.End(cd)) cd = *post;
      Check(cd == 1u, "flags payout wait restores 2 -> 1 on early return");
    }

    {
      int8_t cd = doax2::PaceFlagsFootstepCooldown(1, -15);
      Check(cd == -30, "flags footstep cooldown doubles fresh -15 contact to -30");
      int cooldown_ticks = 0;
      while (cd < 0 && cooldown_ticks < 60) {
        const int8_t before = cd;
        cd = int8_t(cd + 1);
        cd = doax2::PaceFlagsFootstepCooldown(before, cd);
        ++cooldown_ticks;
      }
      Check(cooldown_ticks == 30 && cd == 0,
            "flags footstep cooldown spans exact 30 ticks (0.50s) without re-arming at -15");
      Check(doax2::PaceFlagsFootstepCooldown(0, 3) == 3,
            "flags footstep non-contact bitmask unchanged");

      const auto cfg60 = doax2::FlagsRootMotionConfig(true);
      const auto cfg30 = doax2::FlagsRootMotionConfig(false);
      Check(std::fabs(cfg60.min_step - 0.01f) <= 1e-6f &&
                std::fabs(cfg60.max_step - 0.15f) <= 1e-6f &&
                cfg60.min_steady_carry == 6u && cfg60.min_steady_spread == 4u &&
                cfg60.spread_frames == 16u &&
                std::fabs(cfg30.min_step - 0.02f) <= 1e-6f &&
                std::fabs(cfg30.max_step - 0.3f) <= 1e-6f &&
                cfg30.min_steady_carry == 3u && cfg30.min_steady_spread == 2u &&
                cfg30.spread_frames == 8u,
            "flags root-motion smoother config matches 60-Hz and 30-Hz thresholds");
    }

    {
      doax2::WaterSlideStepHold60 intro_hold{false, 0u, 100u};
      uint32_t timer = 200u;
      int ticks = 0;
      int flash_hits = 0;
      int flash_tick = -1;
      int end_hits = 0;
      while (timer > 0u && ticks < 500) {
        if (const auto pre = intro_hold.Begin(timer)) timer = *pre;
        timer -= 1u;
        if (timer == 100u) {
          ++flash_hits;
          flash_tick = ticks + 1;
        }
        if (timer == 0u) ++end_hits;
        if (const auto post = intro_hold.End(timer)) timer = *post;
        ++ticks;
      }
      Check(ticks == 400 && flash_hits == 1 && flash_tick == 200 && end_hits == 1,
            "waterslide phase 1 intro countdown spans 400 ticks with single flash at tick 200");

      doax2::WaterSlideStepHold60 ready_hold{false, 0u, ~0u};
      timer = 90u;
      ticks = 0;
      end_hits = 0;
      while (timer > 0u && ticks < 250) {
        if (const auto pre = ready_hold.Begin(timer)) timer = *pre;
        timer -= 1u;
        if (timer == 0u) ++end_hits;
        if (const auto post = ready_hold.End(timer)) timer = *post;
        ++ticks;
      }
      Check(ticks == 180 && end_hits == 1,
            "waterslide phase 2 ready countdown spans 180 ticks");

      doax2::WaterSlideStepHold60 drop_hold{false, 0u, 15u};
      timer = 60u;
      ticks = 0;
      int fade_hits = 0;
      int fade_tick = -1;
      end_hits = 0;
      while (timer > 0u && ticks < 200) {
        if (const auto pre = drop_hold.Begin(timer)) timer = *pre;
        timer -= 1u;
        if (timer == 15u) {
          ++fade_hits;
          fade_tick = ticks + 1;
        }
        if (timer == 0u) ++end_hits;
        if (const auto post = drop_hold.End(timer)) timer = *post;
        ++ticks;
      }
      Check(ticks == 120 && fade_hits == 1 && fade_tick == 90 && end_hits == 1,
            "waterslide phase 4 wipeout countdown spans 120 ticks with single fade at tick 90");

      doax2::WaterSlideStepHold60 payout_hold{false, 0u, ~0u};
      for (uint32_t init : {90u, 60u}) {
        uint32_t cd = init;
        int cd_ticks = 0;
        while (cd > 0u && cd_ticks < 250) {
          if (const auto pre = payout_hold.Begin(cd)) cd = *pre;
          cd -= 1u;
          if (const auto post = payout_hold.End(cd)) cd = *post;
          ++cd_ticks;
        }
        Check(cd_ticks == int(init * 2u) && cd == 0u,
              "waterslide phase 7 payout wait holds exact 2x ticks across 90 and 60 reloads");
      }
      uint32_t early = 1u;
      if (const auto pre = payout_hold.Begin(early)) early = *pre;
      Check(early == 2u, "waterslide countdown pre-bumps 1 to 2 on held frame");
      if (const auto post = payout_hold.End(early)) early = *post;
      Check(early == 1u, "waterslide countdown restores 2 to 1 on early return");
      const auto retry = payout_hold.Begin(early);
      Check(retry && *retry == 2u,
            "waterslide countdown re-arms 1 to 2 hold after early return");

      doax2::WaterSlideStepHold60 exit_hold{true, 15u, ~0u};
      uint32_t up = 0u;
      int up_ticks = 0;
      int exit_hits = 0;
      while (up < 15u && up_ticks < 60) {
        if (const auto pre = exit_hold.Begin(up)) up = *pre;
        up += 1u;
        if (up >= 15u) ++exit_hits;
        if (const auto post = exit_hold.End(up)) up = *post;
        ++up_ticks;
      }
      Check(up_ticks == 30 && up == 15u && exit_hits == 1,
            "waterslide phase 7 exit count-up spans exact 30 ticks with single exit trigger");

      doax2::WaterSlideStepHold60 cut_hold{false, 0u, ~0u};
      uint32_t cut = 8u;
      for (int i = 0; i < 4; ++i) {
        if (const auto pre = cut_hold.Begin(cut)) cut = *pre;
        cut -= 1u;
        if (const auto post = cut_hold.End(cut)) cut = *post;
      }
      Check(cut == 6u, "waterslide camera cut blend ticks down to 6 after 4 frames");
      if (const auto pre = cut_hold.Begin(cut)) cut = *pre;
      cut = 8u;
      Check(!cut_hold.End(cut).has_value(),
            "waterslide camera cut blend reset on hold frame is preserved");
      int cut_ticks = 0;
      while (cut > 0u && cut_ticks < 40) {
        if (const auto pre = cut_hold.Begin(cut)) cut = *pre;
        cut -= 1u;
        if (const auto post = cut_hold.End(cut)) cut = *post;
        ++cut_ticks;
      }
      Check(cut_ticks == 16 && cut == 0u,
            "waterslide camera cut blend spans exact 16 frames after cut reset");

      doax2::WaterSlideStepHold60 voice_hold{false, 0u, ~0u};
      uint32_t voice_cd = 0u;
      Check(!voice_hold.Begin(voice_cd).has_value(),
            "waterslide audio voice cooldown passes through at 0");
      voice_cd = 29u;
      Check(!voice_hold.End(voice_cd).has_value(),
            "waterslide audio voice cooldown preserves fresh 29 reload from 0");
      int voice_ticks = 0;
      while (voice_cd > 0u && voice_ticks < 100) {
        if (const auto pre = voice_hold.Begin(voice_cd)) voice_cd = *pre;
        voice_cd -= 1u;
        if (const auto post = voice_hold.End(voice_cd)) voice_cd = *post;
        ++voice_ticks;
      }
      Check(voice_ticks == 58 && voice_cd == 0u,
            "waterslide audio voice cooldown spans 58 ticks after initial 30->29 trigger");
    }

    {
      doax2::WaterSlideHalfRateGate gate{};
      Check(gate.ShouldRun(10u) && !gate.ShouldRun(11u) &&
                gate.ShouldRun(12u) && !gate.ShouldRun(13u),
            "waterslide half-rate gate alternates run/skip on consecutive frames");
      Check(gate.ShouldRun(20u),
            "waterslide half-rate gate resets to run after frame gap");

      doax2::WaterSlidePadEdgeLatch latch{};
      latch.Latch(0xFFF00004u);
      Check(latch.Pending() == 0x00000004u,
            "waterslide pad latch masks directional edge bits only");
      Check(latch.ApplyForSim(0u) == 0x00040004u && latch.Pending() == 0u,
            "waterslide pad latch promotes D-pad edge to analog nibble and clears");
      latch.Latch(0x00080000u);
      Check(latch.ApplyForSim(0x00000010u) == 0x00080018u && latch.Pending() == 0u,
            "waterslide pad latch promotes analog stick edge to D-pad nibble without dropping current bits");
    }

    {
      doax2::WaterSlidePoseInterpolator interp{};
      auto make_pose = [](float s, float yaw, uint8_t on_slide, uint16_t anim_a) {
        doax2::WaterSlidePoseSnapshot p{};
        p.on_slide = on_slide;
        p.anim_a = anim_a;
        p.anim_b = doax2::kWaterSlideAnimNone;
        p.track_s = s;
        p.track_t = s * 0.25f;
        p.player_pos = {s, s * 0.5f, -s};
        p.player_rot = {0.0f, yaw, 0.0f};
        p.player_pose = {s * 2.0f, 0.0f, 0.0f};
        p.phys_pos = {s, 0.0f, 0.0f};
        p.phys_up = {0.0f, 1.0f, 0.0f};
        p.phys_fwd = {1.0f, 0.0f, 0.0f};
        p.phys_rot = {0.0f, yaw, 0.0f};
        p.char_pos = {s, 0.1f, 0.0f};
        p.char_up = {0.0f, 1.0f, 0.0f};
        p.char_fwd = {1.0f, 0.0f, 0.0f};
        p.char_rot = {0.0f, yaw, 0.0f};
        return p;
      };

      std::array<float, 6> timeline{};
      interp.OnSimStep(make_pose(0.0f, 0.0f, 1u, doax2::kWaterSlideAnimLeanFront));
      Check(!interp.CanInterpolate(),
            "waterslide interpolator requires two samples before midpointing");
      timeline[0] = interp.Current().track_s;
      interp.OnSimStep(make_pose(1.0f, 0.2f, 1u, doax2::kWaterSlideAnimLeanFront));
      Check(interp.CanInterpolate(), "waterslide interpolator active on second valid step");
      timeline[1] = interp.Midpoint().track_s;
      timeline[2] = interp.Current().track_s;
      interp.OnSimStep(make_pose(2.0f, 0.4f, 1u, doax2::kWaterSlideAnimLeanFront));
      timeline[3] = interp.Midpoint().track_s;
      timeline[4] = interp.Current().track_s;
      interp.OnSimStep(make_pose(3.0f, 0.6f, 1u, doax2::kWaterSlideAnimLeanFront));
      timeline[5] = interp.Midpoint().track_s;
      Check(std::fabs(timeline[0] - 0.0f) <= 1e-6f &&
                std::fabs(timeline[1] - 0.5f) <= 1e-6f &&
                std::fabs(timeline[2] - 1.0f) <= 1e-6f &&
                std::fabs(timeline[3] - 1.5f) <= 1e-6f &&
                std::fabs(timeline[4] - 2.0f) <= 1e-6f &&
                std::fabs(timeline[5] - 2.5f) <= 1e-6f,
            "waterslide pose interpolator outputs strictly monotonic 0.5, 1.0, 1.5, 2.0, 2.5 sequence");

      doax2::WaterSlidePoseInterpolator wrap_interp{};
      auto a = make_pose(10.0f, 3.0f, 1u, doax2::kWaterSlideAnimLeanFront);
      auto b = make_pose(11.0f, -3.0f, 1u, doax2::kWaterSlideAnimLeanFront);
      a.phys_up = {1.0f, 0.0f, 0.0f};
      b.phys_up = {0.0f, 1.0f, 0.0f};
      wrap_interp.OnSimStep(a);
      wrap_interp.OnSimStep(b);
      const auto mid = wrap_interp.Midpoint();
      const float expected_yaw = 3.0f + 0.5f * doax2::WrapWaterSlideAngleDelta(-6.0f);
      Check(std::fabs(mid.player_rot[1] - expected_yaw) <= 1e-5f &&
                std::fabs(std::fabs(mid.player_rot[1]) - std::numbers::pi_v<float>) < 0.05f,
            "waterslide Euler midpoint takes shortest arc across +-pi");
      const float up_len = std::sqrt(mid.phys_up[0] * mid.phys_up[0] +
                                     mid.phys_up[1] * mid.phys_up[1] +
                                     mid.phys_up[2] * mid.phys_up[2]);
      Check(std::fabs(up_len - 1.0f) <= 1e-5f,
            "waterslide vector midpoint renormalizes up/fwd basis vectors");

      auto air = make_pose(12.0f, -2.9f, 0u, doax2::kWaterSlideAnimLeanFront);
      wrap_interp.OnSimStep(air);
      Check(!wrap_interp.CanInterpolate(),
            "waterslide interpolator rejects on_slide discontinuity");

      doax2::WaterSlidePoseInterpolator jump_interp{};
      jump_interp.OnSimStep(make_pose(10.0f, 0.0f, 1u, doax2::kWaterSlideAnimLeanFront));
      jump_interp.OnSimStep(make_pose(16.0f, 0.0f, 1u, doax2::kWaterSlideAnimLeanFront));
      Check(!jump_interp.CanInterpolate(),
            "waterslide interpolator rejects track discontinuity >= 5.0");

      doax2::WaterSlidePoseInterpolator anim_interp{};
      auto p1 = make_pose(1.0f, 0.0f, 1u, doax2::kWaterSlideAnimLeanFront);
      auto p2 = make_pose(2.0f, 0.0f, 1u, doax2::kWaterSlideAnimLeanBack);
      p1.player_pose = {10.0f, 0.0f, 0.0f};
      p2.player_pose = {2.0f, 0.0f, 0.0f};
      anim_interp.OnSimStep(p1);
      anim_interp.OnSimStep(p2);
      const auto anim_mid = anim_interp.Midpoint();
      Check(std::fabs(anim_mid.track_s - 1.5f) <= 1e-6f &&
                std::fabs(anim_mid.player_pose[0] - 2.0f) <= 1e-6f,
            "waterslide interpolator preserves exact pose frame on anim quadrant change");
    }

    {
      const auto tumble = doax2::ScalePhase4TumbleDelta({0.1f, 0.0f, 3.1f},
                                                        {0.2f, 0.0f, -3.0831853f});
      Check(tumble.has_value() && std::fabs((*tumble)[0] - 0.15f) <= 1e-5f &&
                std::fabs((*tumble)[1]) <= 1e-6f &&
                std::fabs((*tumble)[2] - 3.15f) <= 1e-4f,
            "waterslide phase 4 tumble halver halves small spin deltas including +-pi wrap");
      Check(!doax2::ScalePhase4TumbleDelta({0.1f, 0.2f, 0.3f}, {0.1f, 0.2f, 0.3f}).has_value(),
            "waterslide phase 4 tumble halver ignores unchanged rotation");

      auto sim_native_lean = [](const doax2::WaterSlideLeanPose& cur, float tx, float tz) {
        const auto vc = doax2::DecodeWaterSlideLeanVec(cur);
        const float nx = vc[0] + 0.2f * (tx - vc[0]);
        const float nz = vc[1] + 0.2f * (tz - vc[1]);
        const float len = std::hypot(nx, nz);
        doax2::WaterSlideLeanPose out{};
        out.magnitude = len;
        if (std::fabs(nx) <= 1e-6f) {
          out.anim_a = (nz >= 0.0f) ? doax2::kWaterSlideAnimLeanFront : doax2::kWaterSlideAnimLeanBack;
          out.anim_b = doax2::kWaterSlideAnimNone;
          out.flag_a = 1u;
          out.frame_a = 30.0f * len;
          out.blend = 0.0f;
        } else {
          out.anim_a = (nz >= 0.0f) ? doax2::kWaterSlideAnimLeanFront : doax2::kWaterSlideAnimLeanBack;
          out.anim_b = (nx >= 0.0f) ? doax2::kWaterSlideAnimLeanRight : doax2::kWaterSlideAnimLeanLeft;
          out.flag_a = 2u;
          out.flag_b = 2u;
          out.frame_a = 30.0f * len;
          out.frame_b = 30.0f * len;
          out.blend = std::atan2(std::fabs(nx), std::fabs(nz)) * (2.0f / std::numbers::pi_v<float>);
        }
        return out;
      };
      doax2::WaterSlideLeanPose lean{};
      lean.magnitude = 0.0f;
      lean.anim_a = doax2::kWaterSlideAnimIdle;
      lean.anim_b = doax2::kWaterSlideAnimNone;
      const auto ref30 = sim_native_lean(lean, 0.0f, 1.0f);
      auto step1_raw = sim_native_lean(lean, 0.0f, 1.0f);
      const auto step1 = doax2::ScalePhase4LeanLerp(lean, step1_raw);
      Check(step1.has_value(), "waterslide phase 4 lean scaler active on first 60-Hz step");
      auto step2_raw = sim_native_lean(*step1, 0.0f, 1.0f);
      const auto step2 = doax2::ScalePhase4LeanLerp(*step1, step2_raw);
      Check(step2.has_value() &&
                std::fabs(step2->magnitude - ref30.magnitude) <= 1e-5f &&
                std::fabs(step2->frame_a - ref30.frame_a) <= 1e-4f,
            "waterslide phase 4 two 60-Hz lean steps match one 30-Hz 0.2 lerp");

      doax2::WaterSlideLeanPose diag{};
      diag.magnitude = 0.5f;
      diag.anim_a = doax2::kWaterSlideAnimLeanFront;
      diag.anim_b = doax2::kWaterSlideAnimLeanRight;
      diag.flag_a = 2u;
      diag.flag_b = 2u;
      diag.frame_a = 15.0f;
      diag.frame_b = 15.0f;
      diag.blend = std::atan2(0.3f, 0.4f) * (2.0f / std::numbers::pi_v<float>);
      const auto diag30 = sim_native_lean(diag, 0.0f, 1.0f);
      const auto d1 = doax2::ScalePhase4LeanLerp(diag, sim_native_lean(diag, 0.0f, 1.0f));
      Check(d1.has_value(), "waterslide phase 4 2D diagonal lean step 1 succeeds");
      const auto d2 = doax2::ScalePhase4LeanLerp(*d1, sim_native_lean(*d1, 0.0f, 1.0f));
      Check(d2.has_value() &&
                std::fabs(d2->magnitude - diag30.magnitude) <= 1e-5f &&
                std::fabs(d2->blend - diag30.blend) <= 1e-5f,
            "waterslide phase 4 two 60-Hz 2D diagonal lean steps match one 30-Hz step");
    }

    {
      const auto uv1 = doax2::HalveWrappedUnitScroll(0.500f, 0.498f);
      Check(uv1.has_value() && std::fabs(*uv1 - 0.499f) <= 1e-6f,
            "waterslide chute UV scroll halves normal decrement");
      const auto uv_wrap1 = doax2::HalveWrappedUnitScroll(0.001f, 0.999f);
      Check(uv_wrap1.has_value() && std::fabs(*uv_wrap1 - 0.0f) <= 1e-6f,
            "waterslide chute UV scroll halves wraparound to 0.0");
      const auto uv_wrap2 = doax2::HalveWrappedUnitScroll(0.000f, 0.998f);
      Check(uv_wrap2.has_value() && std::fabs(*uv_wrap2 - 0.999f) <= 1e-6f,
            "waterslide chute UV scroll halves wraparound from 0.0 to 0.999");
      Check(!doax2::HalveWrappedUnitScroll(0.1f, 0.5f).has_value(),
            "waterslide chute UV scroll ignores large discontinuity");

      doax2::WaterSlideCausticsHold60 caustics{};
      uint32_t idx = 0u;
      int advances = 0;
      for (int f = 0; f < 80; ++f) {
        const uint32_t before = idx;
        idx = (idx + 1u) % 40u;
        if (const auto held = caustics.Pace(before, idx)) {
          idx = *held;
        } else {
          ++advances;
        }
      }
      Check(advances == 40 && idx == 0u,
            "waterslide caustics index advances 40 times in 80 60-Hz ticks");

      Check(doax2::ScaleAudioFadeFrames60(0u) == 0u &&
                doax2::ScaleAudioFadeFrames60(5u) == 10u &&
                doax2::ScaleAudioFadeFrames60(15u) == 30u &&
                doax2::ScaleAudioFadeFrames60(0x4000u) == 0x4000u,
            "waterslide audio fade duration doubler scales 5->10 and 15->30 safely");
    }
  }
  return 0;
}
