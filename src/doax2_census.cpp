#include "generated/default/doax2_pch.h"
#include "doax2_census.h"

#if defined(DOAX2_FUNC_CENSUS)
#include <bit>
#include <chrono>
#include <cstdio>
#include <filesystem>
#include <mutex>
#include <vector>

#include <rex/cvar.h>

REXCVAR_DECLARE(bool, doax2_engine_60fps);

namespace {

std::mutex census_mutex;

std::vector<Doax2CensusSlot*>& CensusSlots() {
  static std::vector<Doax2CensusSlot*> slots;
  return slots;
}

}

Doax2CensusSlot* Doax2CensusRegister(const char* name) {
  auto* slot = new Doax2CensusSlot;
  slot->name = name;
  std::lock_guard lock(census_mutex);
  CensusSlots().push_back(slot);
  return slot;
}

void DumpNative60Census(uint8_t* base) {
  static uint64_t updates = 0, window = 0;
  static std::vector<uint64_t> previous;
  static FILE* file = [] {
    std::error_code ec;
    std::filesystem::create_directories("out/game/logs", ec);
    return std::fopen(
        fmt::format("out/game/logs/doax2_census_{}fps_{}.csv",
                    REXCVAR_GET(doax2_engine_60fps) ? 60 : 30,
                    std::chrono::duration_cast<std::chrono::seconds>(
                        std::chrono::system_clock::now().time_since_epoch())
                        .count())
            .c_str(),
        "w");
  }();
  static const auto start = std::chrono::steady_clock::now();
  if (!file || ++updates % 30 != 0) return;
  const double seconds = std::chrono::duration<double>(
      std::chrono::steady_clock::now() - start).count();
  constexpr uint32_t scene = 0x839BC0F0;
  constexpr uint32_t kGameStep = 0x833B84CC;
  const uint32_t index = REX_LOAD_U32(scene + 968);
  const uint32_t objects = REX_LOAD_U32(scene + 928);
  const uint32_t object = objects && index < 8 ? objects + index * 4144 : 0;
  const uint32_t mode = object ? REX_LOAD_U32(object + 3580) : 0;
  std::lock_guard lock(census_mutex);
  auto& slots = CensusSlots();
  previous.resize(slots.size(), 0);
  ++window;
  std::fprintf(file, "W,%llu,%.3f,%llu,%g,%u,%08X\n",
               (unsigned long long)window, seconds,
               (unsigned long long)updates,
               std::bit_cast<float>(REX_LOAD_U32(kGameStep)), mode, objects);
  for (size_t i = 0; i < slots.size(); ++i) {
    const uint64_t now = slots[i]->calls.load(std::memory_order_relaxed);
    if (now != previous[i]) {
      std::fprintf(file, "F,%s,%llu\n", slots[i]->name,
                   (unsigned long long)(now - previous[i]));
    }
    previous[i] = now;
  }
  if (window % 20 == 0) std::fflush(file);
}
#else
void DumpNative60Census(uint8_t*) {}
#endif
