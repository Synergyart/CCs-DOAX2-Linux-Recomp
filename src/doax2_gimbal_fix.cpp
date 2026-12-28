#include "generated/default/doax2_pch.h"
#include "doax2_fps_telemetry.h"
#include "doax2_gimbal_fix.h"

#include <array>
#include <atomic>
#include <bit>
#include <cstdint>
#include <string>

#include <rex/cvar.h>
#include <rex/hook.h>
#include <rex/logging.h>

REXCVAR_DECLARE(std::string, doax2_spike_trace);

REXCVAR_DEFINE_BOOL(doax2_fix_gimbal_flip, true, "DOAX2",
                    "Fix one-frame model flips (floatie standing upright in relax scenes): snap "
                    "animation rotations that sit exactly on the 90-degree edge to the game's special case");

namespace {

void ApplyGimbalFix(uint8_t* base, uint32_t address) {
  std::array<float, 4> q{
      std::bit_cast<float>(REX_LOAD_U32(address)),
      std::bit_cast<float>(REX_LOAD_U32(address + 4)),
      std::bit_cast<float>(REX_LOAD_U32(address + 8)),
      std::bit_cast<float>(REX_LOAD_U32(address + 12)),
  };
  if (!doax2::SnapGimbalQuaternion(q)) return;
  REX_STORE_U32(address, std::bit_cast<uint32_t>(q[0]));
  REX_STORE_U32(address + 4, std::bit_cast<uint32_t>(q[1]));
  REX_STORE_U32(address + 8, std::bit_cast<uint32_t>(q[2]));
  REX_STORE_U32(address + 12, std::bit_cast<uint32_t>(q[3]));
  static std::atomic<uint64_t> snapped{0};
  const uint64_t n = snapped.fetch_add(1) + 1;
  if (n <= 3 || n % 10000 == 0) {
    REXLOG_INFO("DOAX2 gimbal flip fix: snapped rotation (count {})", n);
  }
}

}

REX_EXTERN(__imp__sub_825A4E78);
REX_HOOK_RAW(sub_825A4E78) {
  const bool trace = !REXCVAR_GET(doax2_spike_trace).empty() && int8_t(REX_LOAD_U8(0x834BCFE0)) == 7;
  const uint32_t out = ctx.r3.u32, r4 = ctx.r4.u32, r6 = ctx.r6.u32;
  const double t = ctx.f1.f64;
  const uint64_t lr = ctx.lr;
  __imp__sub_825A4E78(ctx, base);
  if (uint32_t(lr) == 0x825A5A9C && REXCVAR_GET(doax2_fix_gimbal_flip)) {
    ApplyGimbalFix(base, out);
  }
  static uint64_t lines = 0;
  if (trace && ++lines <= 6000) {
    const float x = std::bit_cast<float>(REX_LOAD_U32(out));
    const float y = std::bit_cast<float>(REX_LOAD_U32(out + 4));
    const float z = std::bit_cast<float>(REX_LOAD_U32(out + 8));
    REXLOG_INFO("DOAX2 sampler: frame={} lr={:08X} r4={:08X} r6={} t={:.6f} q={:08X} {:08X} {:08X} {:08X} "
                "f30={:.3e} f29={:.3e}",
                Doax2EngineFrameCount(), uint32_t(lr), r4, r6, t, REX_LOAD_U32(out), REX_LOAD_U32(out + 4),
                REX_LOAD_U32(out + 8), REX_LOAD_U32(out + 12), 1.0f - 2.0f * doax2::GimbalSumSquares(x, y),
                1.0f - 2.0f * doax2::GimbalSumSquares(x, z));
  }
}
