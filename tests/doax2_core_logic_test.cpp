#include "../src/doax2_fmv_skip.h"
#include "../src/doax2_gimbal_fix.h"
#include "../src/doax2_money.h"
#include "../src/doax2_music_bridge.h"
#include "../src/doax2_paths.h"

#include <array>
#include <bit>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <filesystem>
#include <iostream>
#include <limits>

namespace {

void Check(bool condition, const char* message) {
  if (!condition) {
    std::cerr << "doax2_core_logic_test failed: " << message << '\n';
    std::exit(1);
  }
}

void TestBootAudioGuard() {
  Check(doax2::IsBootMovieName("game:\\movie\\NINJA_VI_HD.SFD"), "boot movie ninja_vi_hd");
  Check(doax2::IsBootMovieName("promotion_video.sfd"), "boot movie promotion_video");
  Check(doax2::IsBootMovieName("Opening_720p.sfd"), "boot movie opening");
  Check(!doax2::IsBootMovieName("ending_hitomi.sfd"), "non-boot movie rejected");

  doax2::BootAudioGuard guard;
  Check(!guard.InBootAudioLogWindow(1000), "no movie event yet");
  guard.OnMovieEvent(1000);
  Check(guard.InSoundStopLogWindow(10999), "stop log window active");
  Check(!guard.InSoundStopLogWindow(11000), "stop log window expired");
  Check(guard.InBootAudioLogWindow(25999), "boot log window active");
  Check(!guard.InBootAudioLogWindow(26000), "boot log window expired");

  const auto first_voice = guard.OnTitleVoiceRequest(2000);
  Check(!first_voice.skip, "first title voice allowed");
  const auto dup_voice = guard.OnTitleVoiceRequest(2500);
  Check(dup_voice.skip && dup_voice.elapsed_ms == 500, "duplicate voice within 3s skipped");
  Check(guard.ShouldSkipTitleSoundStop(4999, doax2::kTitleResetSoundStopCaller),
        "title reset stop skipped while voice playing after movie");
  Check(!guard.ShouldSkipTitleSoundStop(4999, 0x824C0000),
        "other sound stop caller not skipped");
  Check(!guard.ShouldSkipTitleSoundStop(5000, doax2::kTitleResetSoundStopCaller),
        "title reset stop allowed after 3s voice window");

  const auto next_voice = guard.OnTitleVoiceRequest(5000);
  Check(!next_voice.skip, "title voice allowed after 3s");
  Check(guard.ShouldSkipTitleSoundStop(7999, doax2::kTitleResetSoundStopCaller),
        "title reset stop skipped while movie window still < 10s");
  Check(!guard.ShouldSkipTitleSoundStop(11000, doax2::kTitleResetSoundStopCaller),
        "title reset stop allowed once movie window >= 10s");
}

void TestMusicVolumeBridge() {
  const auto bits = [](float f) { return std::bit_cast<uint32_t>(f); };
  doax2::MusicVolumeBridge bridge;

  Check(!bridge.Sample(bits(std::numeric_limits<float>::quiet_NaN()), bits(0.5f), 50),
        "NaN volume rejected");
  Check(!bridge.Sample(bits(-0.1f), bits(-0.1f), 0), "negative volume rejected");
  Check(!bridge.Sample(bits(1.1f), bits(1.1f), 100), "above-1 volume rejected");
  Check(!bridge.Sample(bits(0.5f), bits(0.6f), 50), "mirror mismatch rejected");
  Check(!bridge.Sample(bits(0.5f), bits(0.5f), 51), "percent mismatch rejected");
  Check(!bridge.Sample(bits(0.5f), bits(0.5f), 101), "percent > 100 rejected");

  for (int i = 0; i < 40; ++i) {
    Check(!bridge.Sample(bits(0.0f), bits(0.0f), 0), "zero baseline never latches early");
  }
  const auto changed = bridge.Sample(bits(0.5f), bits(0.5f), 50);
  Check(changed && changed->initial_latch && std::abs(changed->unit - 0.5f) < 1e-6f,
        "baseline change latches immediately");
  Check(!bridge.Sample(bits(0.5f), bits(0.5f), 50), "unchanged volume emits no update");
  Check(!bridge.Sample(bits(0.5f), bits(0.7f), 50), "incoherent post-latch spike ignored");

  const auto down = bridge.Sample(bits(0.23f), bits(0.23f), 23);
  Check(down && !down->initial_latch && std::abs(down->percent - 23.0f) < 1e-4f,
        "post-latch slider decrease emitted");
  const auto muted = bridge.Sample(bits(0.0f), bits(0.0f), 0);
  Check(muted && !muted->initial_latch && muted->unit == 0.0f, "post-latch mute emitted");

  doax2::MusicVolumeBridge steady_bridge;
  for (int i = 0; i < 29; ++i) {
    Check(!steady_bridge.Sample(bits(0.67f), bits(0.67f), 67),
          "steady nonzero waits 30 frames before latching");
  }
  const auto latched = steady_bridge.Sample(bits(0.67f), bits(0.67f), 67);
  Check(latched && latched->initial_latch && std::abs(latched->unit - 0.67f) < 1e-6f,
        "steady nonzero latches on frame 30");
}

void TestGimbalFix() {
  std::array<float, 4> sym{0.5f, 0.5f, 0.5f, 0.5f};
  Check(doax2::GimbalSumSquares(sym[0], sym[1]) == 0.5f, "exact 0.5 edge setup");
  Check(doax2::SnapGimbalQuaternion(sym), "exact edge snapped");
  Check(doax2::GimbalSumSquares(sym[0], sym[1]) < 0.5f, "snapped below 0.5");
  Check(sym[3] == sym[1] && sym[2] == sym[0], "symmetry preserved");
  Check(std::abs(sym[1] - 0.5f) < 1e-5f, "nudge is tiny");
  Check(!doax2::SnapGimbalQuaternion(sym), "already-snapped quaternion is a no-op");

  std::array<float, 4> asym{0.5f, 0.5f, 0.125f, 0.25f};
  Check(doax2::SnapGimbalQuaternion(asym), "asymmetric edge snapped");
  Check(asym[2] == 0.125f && asym[3] == 0.25f, "non-symmetric components untouched");

  std::array<float, 4> normal{0.4f, 0.5f, 0.4f, 0.5f};
  const auto saved = normal;
  Check(!doax2::SnapGimbalQuaternion(normal) && normal == saved, "non-edge untouched");
}

void TestMoneyMath() {
  Check(doax2::SanitizeMoneyMultiplier(10) == 10, "x10 allowed");
  Check(doax2::SanitizeMoneyMultiplier(15) == 15, "x15 allowed");
  Check(doax2::SanitizeMoneyMultiplier(20) == 20, "x20 allowed");
  Check(doax2::SanitizeMoneyMultiplier(100) == 100, "x100 allowed");
  for (int32_t bad : {-10, 0, 1, 2, 5, 50, 200}) {
    Check(doax2::SanitizeMoneyMultiplier(bad) == 1, "unsupported multiplier falls back to 1");
  }

  Check(!doax2::ComputeBoostedPayout(1000, 1500, 1), "multiplier 1 produces no boost");
  Check(!doax2::ComputeBoostedPayout(1000, 1000, 10), "zero gain ignored");
  Check(!doax2::ComputeBoostedPayout(1000, 800, 10), "purchase/loss ignored");
  Check(!doax2::ComputeBoostedPayout(1000, doax2::kMoneyMax + 1, 10), "out-of-range ignored");

  const auto win = doax2::ComputeBoostedPayout(1000, 1500, 10);
  Check(win && win->gain == 500 && win->boosted == 6000 && win->extra == 4500,
        "x10 payout calculation");

  const auto capped = doax2::ComputeBoostedPayout(50000000, 52000000, 100);
  Check(capped && capped->gain == 2000000 && capped->boosted == doax2::kMoneyMax &&
            capped->extra == doax2::kMoneyMax - 52000000,
        "x100 payout saturates without overflow");
  Check(doax2::AddMoneyCapped(doax2::kMoneyMax - 10, 500) == doax2::kMoneyMax,
        "AddMoneyCapped saturates");
  Check(doax2::ScaleMoneyCapped(5000000, 100) == doax2::kMoneyMax,
        "ScaleMoneyCapped saturates");

  const auto up = doax2::ComputeCounterUpdate(1000, 500, 500);
  Check(up.target == 1500 && int32_t(up.step) == 200, "counter up update");
  const auto low = doax2::ComputeCounterUpdate(100, 100, -500);
  Check(low.target == 0 && int32_t(low.step) == -20, "counter clamps at 0");
  const auto high = doax2::ComputeCounterUpdate(int32_t(doax2::kMoneyMax), 0, 500);
  Check(high.target == doax2::kMoneyMax, "counter clamps at kMoneyMax");
}

void TestPaths() {
  Check(doax2::ResolveInstallRootFrom("/opt/doax2/out/game", "/fallback") ==
            std::filesystem::path("/opt/doax2"),
        "out/game stripped to install root");
  Check(doax2::ResolveInstallRootFrom("/opt/doax2/bin", "/fallback") ==
            std::filesystem::path("/opt/doax2/bin"),
        "non-out/game kept");
  Check(doax2::ResolveInstallRootFrom({}, "/fallback") == std::filesystem::path("/fallback"),
        "empty exe_dir uses fallback");
  Check(doax2::ResolvePhotoFolder("/tmp/run/userdata", "/opt/doax2") ==
            std::filesystem::path("/tmp/run/photos"),
        "userdata parent receives photos");
  Check(doax2::ResolvePhotoFolder("/tmp/scratch", "/opt/doax2") ==
            std::filesystem::path("/tmp/scratch/photos"),
        "custom user_data_root receives photos");
  Check(doax2::ResolvePhotoFolder({}, "/opt/doax2") == std::filesystem::path("/opt/doax2/photos"),
        "empty user_data_root falls back to install root");
  Check(doax2::ResolveModsDir("", "/opt/doax2", "/tmp/fakehome") ==
            std::filesystem::path("/opt/doax2/mods"),
        "empty mods_dir defaults to install_root/mods");
  Check(doax2::ResolveModsDir("mods", "/opt/doax2", "/tmp/fakehome") ==
            std::filesystem::path("/opt/doax2/mods"),
        "mods resolves to install_root/mods");
  Check(doax2::ResolveModsDir("~/mods", "/opt/doax2", "/tmp/fakehome") ==
            std::filesystem::path("/tmp/fakehome/mods"),
        "~/mods expands with home_dir");
  Check(doax2::ResolveModsDir("~/mods/doax2", "/opt/doax2", "/tmp/fakehome") ==
            std::filesystem::path("/tmp/fakehome/mods/doax2"),
        "~/mods/doax2 expands with home_dir");
  Check(doax2::ResolveModsDir("~", "/opt/doax2", "/tmp/fakehome") ==
            std::filesystem::path("/tmp/fakehome"),
        "tilde alone expands to home_dir");
  Check(doax2::ResolveModsDir("portable", "/opt/doax2", "/tmp/fakehome") ==
            std::filesystem::path("/opt/doax2/mods"),
        "portable resolves to install_root/mods");
  Check(doax2::ResolveModsDir("custom_mods", "/opt/doax2", "/tmp/fakehome") ==
            std::filesystem::path("/opt/doax2/custom_mods"),
        "relative path resolves against install_root");
  Check(doax2::ResolveModsDir("/srv/doax2/mods", "/opt/doax2", "/tmp/fakehome") ==
            std::filesystem::path("/srv/doax2/mods"),
        "absolute path preserved");
  Check(doax2::ResolveModsDir("~/mods", "/opt/doax2", {}) ==
            std::filesystem::path("/opt/doax2/mods"),
        "empty home_dir falls back to install_root/mods");
}

}

int main() {
  TestBootAudioGuard();
  TestMusicVolumeBridge();
  TestGimbalFix();
  TestMoneyMath();
  TestPaths();
  std::cout << "doax2 core logic tests passed\n";
  return 0;
}
