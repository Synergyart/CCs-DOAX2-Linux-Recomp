#include "../sdk/rexglue-sdk/include/rex/graphics/occlusion_query_ring.h"

#include <array>
#include <cstdint>
#include <cstdio>
#include <cstdlib>

namespace {

void Check(bool condition, const char* message) {
  if (!condition) {
    std::fprintf(stderr, "FAIL: %s\n", message);
    std::exit(1);
  }
}

void TestFirstFrameFallbackAndDeferredCollection() {
  rex::graphics::OcclusionQueryRing ring(8);
  Check(ring.capacity() == 8, "capacity should match constructor argument");
  Check(!ring.has_active(), "ring starts without an active query");
  Check(ring.LatestSampleOr(0x1000, 42) == 42, "unseen address returns fallback");

  uint32_t slot = UINT32_MAX;
  uint64_t blocking = 99;
  Check(ring.TryAcquireSlot(slot, blocking) && slot == 0 && blocking == 0,
        "first slot acquires index 0 without blocking");
  ring.Begin(0x1000, slot);
  Check(ring.has_active() && ring.active().sample_count_address == 0x1000 &&
            ring.active().host_index == 0,
        "Begin tracks active address and host index");

  uint32_t ended_slot = UINT32_MAX;
  Check(ring.EndAsync(10, ended_slot) && ended_slot == 0, "EndAsync returns ended host slot");
  Check(!ring.has_active(), "EndAsync clears active query");
  Check(ring.pending_count() == 1, "EndAsync records pending entry");
  Check(!ring.HasCompleted(9), "submission 10 not completed at 9");
  Check(ring.LatestSampleOr(0x1000, 42) == 42, "before completion address still returns fallback");

  std::array<uint64_t, 8> readback = {};
  readback[0] = 12345;
  Check(ring.CollectCompleted(9, [&](uint32_t idx) { return readback[idx]; }) == 0,
        "no queries collected before submission completes");
  Check(ring.HasCompleted(10), "submission 10 ready at completed=10");
  Check(ring.CollectCompleted(10, [&](uint32_t idx) { return readback[idx]; }) == 1,
        "one query collected when submission 10 completes");
  Check(ring.pending_count() == 0, "pending queue empty after collection");
  Check(ring.LatestSampleOr(0x1000, 42) == 12345, "latest sample updated after collection");
}

void TestMultiAddressAndLatestWinsOrdering() {
  rex::graphics::OcclusionQueryRing ring(8);
  std::array<uint64_t, 8> readback = {};

  uint32_t s0 = 0, s1 = 0, s2 = 0;
  uint64_t blocking = 0;
  Check(ring.TryAcquireSlot(s0, blocking), "acquire slot s0");
  ring.Begin(0x2000, s0);
  uint32_t ended = 0;
  Check(ring.EndAsync(5, ended), "end slot s0 at submission 5");
  readback[s0] = 100;

  Check(ring.TryAcquireSlot(s1, blocking), "acquire slot s1");
  ring.Begin(0x3000, s1);
  Check(ring.EndAsync(6, ended), "end slot s1 at submission 6");
  readback[s1] = 200;

  Check(ring.TryAcquireSlot(s2, blocking), "acquire slot s2");
  ring.Begin(0x2000, s2);
  Check(ring.EndAsync(7, ended), "end slot s2 at submission 7");
  readback[s2] = 350;

  Check(ring.CollectCompleted(6, [&](uint32_t idx) { return readback[idx]; }) == 2,
        "submissions 5 and 6 collected together");
  Check(ring.LatestSampleOr(0x2000, 0) == 100, "address 0x2000 reflects submission 5");
  Check(ring.LatestSampleOr(0x3000, 0) == 200, "address 0x3000 reflects submission 6");
  Check(ring.pending_count() == 1, "submission 7 still pending");

  Check(ring.CollectCompleted(7, [&](uint32_t idx) { return readback[idx]; }) == 1,
        "submission 7 collected on next fence");
  Check(ring.LatestSampleOr(0x2000, 0) == 350, "newer submission overwrites older cached value");
  Check(ring.LatestSampleOr(0x3000, 0) == 200, "other address remains intact");
}

void TestWraparoundBlockingAndRecovery() {
  rex::graphics::OcclusionQueryRing ring(4);
  std::array<uint64_t, 4> readback = {10, 20, 30, 40};

  for (uint32_t i = 0; i < 4; ++i) {
    uint32_t slot = UINT32_MAX;
    uint64_t blocking = 99;
    Check(ring.TryAcquireSlot(slot, blocking) && slot == i && blocking == 0,
          "ring fills slots 0..3 cleanly");
    ring.Begin(0x4000 + i * 16, slot);
    uint32_t ended = UINT32_MAX;
    Check(ring.EndAsync(100 + i, ended) && ended == i, "EndAsync enqueues sequential submission");
  }

  uint32_t slot = UINT32_MAX;
  uint64_t blocking = 0;
  Check(!ring.TryAcquireSlot(slot, blocking) && blocking == 100,
        "full ring blocks on oldest pending submission 100");

  Check(ring.CollectCompleted(100, [&](uint32_t idx) { return readback[idx]; }) == 1,
        "completing submission 100 frees slot 0");
  Check(ring.TryAcquireSlot(slot, blocking) && slot == 0 && blocking == 0,
        "cursor wraps cleanly to slot 0 once freed");
  ring.Begin(0x4000, slot);
  uint32_t ended = UINT32_MAX;
  Check(ring.EndAsync(104, ended) && ended == 0, "reused slot 0 binds to submission 104");

  Check(!ring.TryAcquireSlot(slot, blocking) && blocking == 101,
        "next cursor index 1 blocks on submission 101");
  Check(ring.CollectCompleted(104, [&](uint32_t idx) { return readback[idx]; }) == 4,
        "draining through submission 104 empties ring");
  Check(ring.pending_count() == 0, "all pending entries drained");
  Check(ring.TryAcquireSlot(slot, blocking) && slot == 1,
        "after full drain cursor continues at index 1");
}

void TestClearActiveAndReset() {
  rex::graphics::OcclusionQueryRing ring(4);
  uint32_t slot = 0;
  uint64_t blocking = 0;
  Check(ring.TryAcquireSlot(slot, blocking), "acquire initial slot before ClearActive");
  ring.Begin(0x5000, slot);
  const auto cleared = ring.ClearActive();
  Check(cleared.valid && cleared.host_index == 0 && !ring.has_active(),
        "ClearActive returns and clears active state");
  uint32_t ended = 0;
  Check(!ring.EndAsync(1, ended), "EndAsync returns false when no query is active");

  Check(ring.TryAcquireSlot(slot, blocking) && slot == 1, "cursor advances to 1");
  ring.Begin(0x5000, slot);
  Check(ring.EndAsync(2, ended), "EndAsync succeeds after fresh Begin");
  Check(ring.CollectCompleted(2, [](uint32_t) { return uint64_t(777); }) == 1,
        "CollectCompleted reads back slot 1");
  Check(ring.LatestSampleOr(0x5000, 0) == 777, "LatestSampleOr reflects slot 1");

  ring.Reset();
  Check(!ring.has_active() && ring.pending_count() == 0, "Reset clears active and pending");
  Check(ring.LatestSampleOr(0x5000, 99) == 99, "Reset clears cached latest samples");
  Check(ring.TryAcquireSlot(slot, blocking) && slot == 0, "Reset resets ring cursor to 0");

  rex::graphics::OcclusionQueryRing empty_ring(0);
  blocking = 77;
  Check(!empty_ring.TryAcquireSlot(slot, blocking) && blocking == 0,
        "zero-capacity ring rejects acquisition without blocking submission");
}

}

int main() {
  TestFirstFrameFallbackAndDeferredCollection();
  TestMultiAddressAndLatestWinsOrdering();
  TestWraparoundBlockingAndRecovery();
  TestClearActiveAndReset();
  return 0;
}
