#pragma once

#include <algorithm>
#include <cstdint>
#include <optional>

namespace doax2 {

inline constexpr uint32_t kMoneyMax = 99999999;

struct BoostedPayout {
  uint64_t gain = 0;
  uint32_t boosted = 0;
  uint32_t extra = 0;
};

struct CounterUpdate {
  uint32_t target = 0;
  uint32_t step = 0;
};

inline uint32_t SanitizeMoneyMultiplier(int32_t raw) {
  return raw == 10 || raw == 15 || raw == 20 || raw == 100 ? uint32_t(raw) : 1u;
}

inline uint32_t AddMoneyCapped(uint32_t value, uint32_t extra) {
  return uint32_t(std::min<uint64_t>(uint64_t(value) + extra, kMoneyMax));
}

inline uint32_t ScaleMoneyCapped(uint32_t value, uint32_t multiplier) {
  return uint32_t(std::min<uint64_t>(uint64_t(value) * multiplier, kMoneyMax));
}

inline std::optional<BoostedPayout> ComputeBoostedPayout(uint32_t before, uint32_t after,
                                                         uint32_t multiplier) {
  if (multiplier <= 1 || after <= before || after > kMoneyMax) return std::nullopt;
  const uint64_t gain = after - before;
  const uint32_t boosted =
      uint32_t(std::min<uint64_t>(uint64_t(before) + gain * multiplier, kMoneyMax));
  return BoostedPayout{gain, boosted, boosted - after};
}

inline CounterUpdate ComputeCounterUpdate(int32_t current_target, int32_t shown, int64_t delta) {
  const int64_t target = std::clamp<int64_t>(int64_t(current_target) + delta, 0, kMoneyMax);
  return CounterUpdate{uint32_t(target), uint32_t((int32_t(target) - shown) / 5)};
}

}
