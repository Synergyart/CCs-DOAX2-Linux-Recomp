#pragma once

#include <cstdint>

namespace doax2_mods {

inline constexpr uint32_t kGuestImageBase = 0x82000000u;
inline constexpr uint32_t kGuestImageEnd = 0x83E90000u;
inline constexpr uint32_t kGuestCodeBase = 0x82410000u;
inline constexpr uint32_t kGuestCodeEnd = 0x82A80000u;
inline constexpr uint32_t kGuestFuncTableBase = 0x83E90000u;
inline constexpr uint32_t kGuestFuncTableEnd = 0x84B90000u;
inline constexpr uint32_t kGuestMmioBase = 0x7F000000u;
inline constexpr uint32_t kGuestMmioEnd = 0x80000000u;
inline constexpr uint32_t kGuestNullGuardEnd = 0x00010000u;
inline constexpr uint32_t kGuestUiSlabTableBase = 0x82BFC8A0u;
inline constexpr uint32_t kGuestUiSlabSlotCount = 8u;
inline constexpr uint64_t kGuestUiSlabMaxTotalBytes = 96ull * 1024ull * 1024ull;

enum class WritePhase : uint8_t {
  kBootData = 0,
  kRuntimeTick = 1,
};

inline bool RangesOverlap(uint64_t a_lo, uint64_t a_hi, uint64_t b_lo, uint64_t b_hi) {
  return a_lo < b_hi && b_lo < a_hi;
}

inline bool IsGuestAddressBasicDenied(uint32_t addr, uint32_t size) {
  if (size == 0u || size > 64u) return true;
  const uint64_t lo = uint64_t(addr);
  const uint64_t hi = lo + uint64_t(size);
  if (hi > 0x100000000ull) return true;
  if (RangesOverlap(lo, hi, 0u, kGuestNullGuardEnd)) return true;
  if (RangesOverlap(lo, hi, kGuestMmioBase, kGuestMmioEnd)) return true;
  if (RangesOverlap(lo, hi, 0x80000000u, kGuestImageBase)) return true;
  if (RangesOverlap(lo, hi, kGuestFuncTableBase, kGuestFuncTableEnd)) return true;
  return false;
}

inline bool IsGuestReadAddressAllowed(uint32_t addr, uint32_t size) {
  return !IsGuestAddressBasicDenied(addr, size);
}

inline bool IsGuestWriteAddressAllowed(uint32_t addr, uint32_t size,
                                       WritePhase phase = WritePhase::kRuntimeTick) {
  if (IsGuestAddressBasicDenied(addr, size)) return false;
  const uint64_t lo = uint64_t(addr);
  const uint64_t hi = lo + uint64_t(size);
  if (RangesOverlap(lo, hi, kGuestCodeBase, kGuestCodeEnd)) return false;
  if (phase == WritePhase::kBootData) {
    return lo >= kGuestImageBase && hi <= kGuestImageEnd;
  }
  if (RangesOverlap(lo, hi, kGuestImageBase, kGuestCodeBase)) return false;
  return true;
}

inline bool IsGuestBootPatchAddressAllowed(uint32_t addr, uint32_t size) {
  return IsGuestWriteAddressAllowed(addr, size, WritePhase::kBootData);
}

inline bool IsGuestRdataBootAddress(uint32_t addr, uint32_t size) {
  if (!IsGuestBootPatchAddressAllowed(addr, size)) return false;
  const uint64_t lo = uint64_t(addr);
  const uint64_t hi = lo + uint64_t(size);
  return RangesOverlap(lo, hi, kGuestImageBase, kGuestCodeBase);
}

}
