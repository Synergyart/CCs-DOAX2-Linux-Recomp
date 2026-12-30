#include "../src/doax2_native60_phase.h"
#include "../src/doax2_native60_keyframe.h"
#include "../src/doax2_native60_jetski.h"
#include "../src/doax2_native60_volleyball_gameplay.h"
#include "../src/doax2_native60_volleyball_fx.h"
#include "../src/doax2_native60_tugofwar.h"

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
    for (auto& e : ring) e = {999u, 0u, 0u};
    ring[2] = {4u, 0x100u, 0x100u};
    Check(doax2::QueryVolleyPreInput60(ring, 2u, 1u, 20u, 0u, 0u, 0u, 0u) == 0u,
          "newest 4 frames skipped at 60 Hz");
    ring[2] = {5u, 0x100u, 0x100u};
    Check(doax2::QueryVolleyPreInput60(ring, 2u, 1u, 20u, 0u, 0u, 0u, 0u) == 0x100u,
          "5-frame-old press visible after 4-frame skip");
    ring[2] = {14u, 0x200u, 0x200u};
    Check(doax2::QueryVolleyPreInput60(ring, 2u, 1u, 20u, 0u, 0u, 0u, 0u) == 0x200u,
          "14-frame-old press inside 200ms state lookback");
    ring[2] = {15u, 0x200u, 0x200u};
    Check(doax2::QueryVolleyPreInput60(ring, 2u, 1u, 20u, 0u, 0u, 0u, 0u) == 0u,
          "15-frame-old press outside 200ms state lookback");
    ring[0] = {2u, 0x400u, 0x400u};
    ring[1] = {6u, 0u, 0u};
    Check(doax2::QueryVolleyPreInput60(ring, 1u, 0u, 0u, 1u, 0u, 10u, 0u) == 0x400u,
          "side_frames cap 6 accepts 8-frame-old press across entries");
    ring[1] = {7u, 0u, 0u};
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
    const float pre = doax2::ComputeServePulsePreStep(10.0f);
    Check(std::fabs(pre - 5.0f) <= 1e-6f &&
              std::fabs(doax2::ResolveServePulsePostStep(10.0f, pre, pre) - 10.0f) <= 1e-6f &&
              std::fabs(doax2::ResolveServePulsePostStep(10.0f, pre, -10.0f) - (-10.0f)) <= 1e-6f,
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
    for (auto& e : ring) e = {999u, 0u, 0u};
    ring[4] = {1u, 0x4u, 0x4u};
    ring[5] = {12u, 0u, 0u};
    Check(doax2::TugLookbackAgeMatch(ring, 5u, doax2::kTugLookbackMask, 12) == 0x4u,
          "tug lookback matches 12-frame-old (200ms) press and returns full edge word");
    ring[5] = {13u, 0u, 0u};
    Check(doax2::TugLookbackAgeMatch(ring, 5u, doax2::kTugLookbackMask, 12) == 0u,
          "tug lookback rejects 13-frame-old press");
    ring[4] = {1u, 0x18u, 0x18u};
    ring[5] = {5u, 0u, 0u};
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
  return 0;
}
