#include "generated/default/doax2_pch.h"
#include "doax2_money.h"

#include <algorithm>
#include <array>
#include <cstdint>
#include <utility>

#include <rex/cvar.h>
#include <rex/hook.h>
#include <rex/logging.h>

REXCVAR_DEFINE_INT32(doax2_money_multiplier, 1, "DOAX2",
                     "Multiplies casino and minigame winnings (1 = original; 10, 15, 20 or 100)");

namespace doax2_money {

constexpr uint32_t kMoney = 0x83986D9C;
constexpr int kGirls = 9;
constexpr uint32_t kCasinoCounter = 0x83A704F8;
constexpr uint32_t kRouletteChips = 0x82E22710;

inline thread_local int depth = 0;
inline uint32_t poker_pending_extra = 0;

inline uint32_t Multiplier() {
  return doax2::SanitizeMoneyMultiplier(REXCVAR_GET(doax2_money_multiplier));
}

template <typename F, typename G>
inline void Payout(const char* name, uint8_t* base, F&& call, G&& on_extra) {
  const uint32_t k = Multiplier();
  if (k == 1) {
    call();
    return;
  }
  std::array<uint32_t, kGirls> before{};
  for (int g = 0; g < kGirls; ++g) before[g] = REX_LOAD_U32(kMoney + g * 4);
  ++depth;
  call();
  --depth;
  if (depth) return;
  for (int g = 0; g < kGirls; ++g) {
    const uint32_t after = REX_LOAD_U32(kMoney + g * 4);
    const auto result = doax2::ComputeBoostedPayout(before[g], after, k);
    if (!result) continue;
    REX_STORE_U32(kMoney + g * 4, result->boosted);
    on_extra(result->extra);
    REXLOG_INFO("DOAX2 winnings x{} ({}): girl {} +{} -> +{}", k, name, g, result->gain,
                result->boosted - before[g]);
  }
}

template <typename F>
inline void Payout(const char* name, uint8_t* base, F&& call) {
  Payout(name, base, std::forward<F>(call), [](uint32_t) {});
}

inline void AdjustCounter(uint8_t* base, uint32_t offset, int64_t delta) {
  const auto update = doax2::ComputeCounterUpdate(
      int32_t(REX_LOAD_U32(kCasinoCounter + offset)),
      int32_t(REX_LOAD_U32(kCasinoCounter + offset + 4)), delta);
  REX_STORE_U32(kCasinoCounter + offset, update.target);
  REX_STORE_U32(kCasinoCounter + offset + 8, update.step);
}

template <typename F>
inline void BlackjackPayout(const char* name, uint8_t* base, uint32_t table, F&& call) {
  Payout(name, base, std::forward<F>(call), [base, table](uint32_t extra) {
    REX_STORE_U32(table + 1032, doax2::AddMoneyCapped(REX_LOAD_U32(table + 1032), extra));
    AdjustCounter(base, 4, extra);
  });
}

template <typename F>
inline void PokerPayout(const char* name, uint8_t* base, F&& call) {
  Payout(name, base, std::forward<F>(call), [base](uint32_t extra) {
    AdjustCounter(base, 4, extra);
    poker_pending_extra += extra;
  });
}

}

#define DOAX2_MONEY_PAYOUT(name)                                           \
  REX_EXTERN(__imp__##name);                                               \
  REX_HOOK_RAW(name) {                                                     \
    doax2_money::Payout(#name, base, [&] { __imp__##name(ctx, base); });   \
  }

#define DOAX2_BLACKJACK_PAYOUT(name)                                       \
  REX_EXTERN(__imp__##name);                                               \
  REX_HOOK_RAW(name) {                                                     \
    doax2_money::BlackjackPayout(#name, base, ctx.r3.u32,                  \
                                 [&] { __imp__##name(ctx, base); });       \
  }

#define DOAX2_POKER_PAYOUT(name)                                           \
  REX_EXTERN(__imp__##name);                                               \
  REX_HOOK_RAW(name) {                                                     \
    doax2_money::PokerPayout(#name, base, [&] { __imp__##name(ctx, base); }); \
  }

DOAX2_BLACKJACK_PAYOUT(sub_82435360)
DOAX2_BLACKJACK_PAYOUT(sub_82433740)
DOAX2_BLACKJACK_PAYOUT(sub_82433CD0)
DOAX2_MONEY_PAYOUT(sub_82455330)
DOAX2_POKER_PAYOUT(sub_82459010)
DOAX2_POKER_PAYOUT(sub_82459698)
DOAX2_POKER_PAYOUT(sub_8245D4E0)
DOAX2_POKER_PAYOUT(sub_8245DE40)

REX_EXTERN(__imp__sub_8245E628);
REX_HOOK_RAW(sub_8245E628) {
  const uint32_t win_before = REX_LOAD_U32(doax2_money::kCasinoCounter + 4);
  __imp__sub_8245E628(ctx, base);
  uint32_t& pending = doax2_money::poker_pending_extra;
  if (!pending || REX_LOAD_U32(doax2_money::kCasinoCounter + 4) >= win_before) return;
  const uint32_t moved = std::min(pending, REX_LOAD_U32(doax2_money::kCasinoCounter + 4));
  doax2_money::AdjustCounter(base, 4, -int64_t(moved));
  doax2_money::AdjustCounter(base, 16, moved);
  pending = 0;
}

REX_EXTERN(__imp__sub_8244B348);
REX_HOOK_RAW(sub_8244B348) {
  const uint32_t k = doax2_money::Multiplier();
  const uint32_t before = REX_LOAD_U32(doax2_money::kRouletteChips + 4);
  __imp__sub_8244B348(ctx, base);
  const uint32_t after = REX_LOAD_U32(doax2_money::kRouletteChips + 4);
  const auto result = doax2::ComputeBoostedPayout(before, after, k);
  if (!result) return;
  REX_STORE_U32(doax2_money::kRouletteChips + 4, result->boosted);
  REXLOG_INFO("DOAX2 winnings x{} (roulette): +{} -> +{}", k, result->gain,
              result->boosted - before);
}

DOAX2_MONEY_PAYOUT(sub_826A7748)

REX_EXTERN(__imp__sub_824F19F0);
REX_HOOK_RAW(sub_824F19F0) {
  const uint32_t k = doax2_money::Multiplier();
  if (k > 1) {
    const int32_t count = std::min<int32_t>(ctx.r7.s32, 4);
    for (int32_t i = 0; i < count; ++i) {
      const uint32_t address = ctx.r5.u32 + uint32_t(i) * 4;
      const int32_t amount = int32_t(REX_LOAD_U32(address));
      if (amount > 0) {
        REX_STORE_U32(address, doax2::ScaleMoneyCapped(uint32_t(amount), k));
      }
    }
    REXLOG_INFO("DOAX2 winnings x{} (payout screen, minigame {}): {} amounts", k, ctx.r3.s32, count);
  }
  __imp__sub_824F19F0(ctx, base);
}

REX_EXTERN(__imp__sub_82699980);
REX_HOOK_RAW(sub_82699980) {
  constexpr uint32_t kSoFar = 0x83952DE0 + 18652;
  const uint32_t k = doax2_money::Multiplier();
  const uint32_t so_far = REX_LOAD_U32(kSoFar);
  if (k > 1) {
    REX_STORE_U32(kSoFar, doax2::ScaleMoneyCapped(so_far, k));
  }
  __imp__sub_82699980(ctx, base);
  REX_STORE_U32(kSoFar, so_far);
}

REX_EXTERN(__imp__sub_826CAAA8);
REX_HOOK_RAW(sub_826CAAA8) {
  const uint32_t k = doax2_money::Multiplier();
  const int32_t amount = ctx.r3.s32;
  if (k > 1 && amount > 0 && doax2_money::depth == 0) {
    const uint32_t boosted = doax2::ScaleMoneyCapped(uint32_t(amount), k);
    ctx.r3.s64 = int64_t(boosted);
    REXLOG_INFO("DOAX2 winnings x{} (add money): +{} -> +{}", k, amount, boosted);
  }
  __imp__sub_826CAAA8(ctx, base);
}

#undef DOAX2_MONEY_PAYOUT
#undef DOAX2_BLACKJACK_PAYOUT
#undef DOAX2_POKER_PAYOUT
