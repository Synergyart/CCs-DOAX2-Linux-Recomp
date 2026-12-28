#include <sys/wait.h>
#include <unistd.h>

#include <algorithm>
#include <clocale>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <string>
#include <string_view>
#include <vector>

#include "launcher/config.h"
#include "launcher/host.h"
#include "launcher/save_core.h"

namespace {

using namespace doax2_launcher;
using namespace doax2_save;

bool Require(bool cond, const char* msg) {
  if (!cond) {
    std::cerr << "FAIL: " << msg << '\n';
    return false;
  }
  return true;
}

bool HasArg(const LaunchCommand& cmd, std::string_view needle) {
  return std::find(cmd.args.begin(), cmd.args.end(), needle) != cmd.args.end();
}

bool HasPrefix(const LaunchCommand& cmd, std::string_view prefix) {
  return std::any_of(cmd.args.begin(), cmd.args.end(), [&](const std::string& arg) {
    return arg.rfind(prefix, 0) == 0;
  });
}

std::vector<std::uint8_t> MakeSyntheticSave() {
  std::vector<std::uint8_t> raw(kSaveSize, 0);
  raw[8] = 0;
  raw[9] = 'C';
  raw[10] = 0;
  raw[11] = 'C';
  for (int g = 0; g < kGirlCount; ++g) {
    for (int s = 0; s < kSlotCount; ++s) {
      const std::size_t off = SlotOffset(g, s);
      raw[off] = 0xFF;
      raw[off + 1] = 0xFF;
      raw[off + 5] = 0xFF;
    }
  }
  const std::size_t hidden = SlotOffset(0, 48);
  raw[hidden] = 0;
  raw[hidden + 1] = 5;
  raw[hidden + 5] = 1;
  const std::size_t slot0 = SlotOffset(0, 0);
  raw[slot0] = 0;
  raw[slot0 + 1] = 10;
  raw[slot0 + 4] = 2;
  raw[slot0 + 5] = 1;
  const std::size_t slot1 = SlotOffset(0, 1);
  raw[slot1] = 0;
  raw[slot1 + 1] = 11;
  raw[slot1 + 4] = 0;
  raw[slot1 + 5] = 1;
  return raw;
}

}

int main() {
  namespace fs = std::filesystem;
  std::setlocale(LC_ALL, "es_AR.UTF-8");

  const fs::path tmp =
      fs::temp_directory_path() / ("doax2_launcher_core_test_" + std::to_string(getpid()));
  std::error_code ec;
  fs::remove_all(tmp, ec);

  auto cleanup = [&] {
    std::error_code clean_ec;
    fs::remove_all(tmp, clean_ec);
  };

  fs::create_directories(tmp / "config", ec);
  fs::create_directories(tmp / "out" / "game", ec);
  fs::create_directories(tmp / "game", ec);
  fs::create_directories(
      tmp / "userdata" / "E000000100000001" / "544307D2" / "00000001" / "UPS.DAT", ec);
  fs::create_directories(tmp / "userdata" / "CACHE", ec);
  fs::create_directories(tmp / "backups_out", ec);

  {
    std::ofstream(tmp / "out" / "game" / "doax2") << "stub";
    std::ofstream(tmp / "game" / "DEFAULT.XEX") << "stub";
    std::ofstream(tmp / "userdata" / "CACHE" / "skip.bin") << "skip";
    std::ofstream ini(tmp / "config" / "launcher.ini");
    ini << "# comment\r\n"
        << "width=2560\r\n"
        << "height=1440\r\n"
        << "renderer=1\r\n"
        << "resolution_scale=2\r\n"
        << "money_multiplier=999\r\n"
        << "unknown_custom_key=preserved\r\n";
  }

  Settings loaded = LoadSettings(tmp);
  if (!Require(loaded.width == 2560 && loaded.height == 1440 && loaded.scale == 2 &&
                   loaded.renderer == Renderer::kVulkanNative && loaded.money_multiplier == 1 &&
                   loaded.extra_keys["unknown_custom_key"] == "preserved",
               "ini load, renderer=1 migration, multiplier clamp, unknown key preservation")) {
    cleanup();
    return 1;
  }

  AssignKey(loaded, 0, 0, "F", "F");
  if (!Require(loaded.keys[0][0] == "F" && loaded.keys[2][0].empty(),
               "AssignKey steals duplicate binding")) {
    cleanup();
    return 1;
  }

  AssignPad(loaded, 0, 0, "b", PadFamily::kPlayStation);
  if (!Require(loaded.pad[0][0] == "b" && loaded.pad[1][0] == "a" &&
                   PadRemapValue(loaded) == "a=b;b=a;" &&
                   PadLabel("a", PadFamily::kPlayStation) == "Cross" &&
                   PadLabel("a", PadFamily::kNintendo) == "B" &&
                   PadLabel("", PadFamily::kXbox) == "-",
               "AssignPad swap, PadRemapValue, and PadLabel")) {
    cleanup();
    return 1;
  }

  loaded.vulkan_gpu = "0";
  loaded.money_multiplier = 20;
  if (!Require(SaveSettings(tmp, loaded), "ini save")) {
    cleanup();
    return 1;
  }
  Settings reloaded = LoadSettings(tmp);
  if (!Require(reloaded.vulkan_gpu == "0" && reloaded.money_multiplier == 20 &&
                   reloaded.pad[0][0] == "b" && reloaded.pad[1][0] == "a" &&
                   reloaded.extra_keys["unknown_custom_key"] == "preserved",
               "ini round-trip under es_AR.UTF-8")) {
    cleanup();
    return 1;
  }

  const std::vector<VulkanGpuInfo> fake_gpus = {
      {0, "NVIDIA GeForce RTX 5090", true, false, 0x10de, 0x2b85},
      {1, "NVIDIA GeForce RTX 3090", true, false, 0x10de, 0x2204},
  };
  if (!Require(FindAutoGpuIndex(fake_gpus) == 0 &&
                   MatchVulkanGpuIndex("rtx 3090", fake_gpus) == 1 &&
                   VulkanGpuDisplayLabel("auto", fake_gpus) == "Auto (RTX 5090)" &&
                   VulkanGpuDisplayLabel("1", fake_gpus) == "GPU1: RTX 3090" &&
                   VulkanDeviceFlagValue("auto", fake_gpus).empty() &&
                   VulkanDeviceFlagValue("NVIDIA GeForce RTX 3090", fake_gpus) == "1",
               "Vulkan GPU selection and label helpers")) {
    cleanup();
    return 1;
  }

  const auto detected_gpus = EnumerateVulkanGpus();
  const LaunchCommand cmd60 = BuildLaunchCommand(tmp, tmp, reloaded, fake_gpus);
  if (!Require(cmd60.error.empty() && HasArg(cmd60, "--gpu_backend=vulkan") &&
                   HasArg(cmd60, "--vulkan_allow_present_mode_immediate=false") &&
                   HasArg(cmd60, "--vulkan_allow_present_mode_fifo_relaxed=false") &&
                   HasArg(cmd60, "--vulkan_device=0") && HasArg(cmd60, "--gpu_native_tiling=true") &&
                   HasArg(cmd60, "--d3d12_doax2_incremental_resolve=true") &&
                   HasArg(cmd60, "--video_mode_refresh_rate=120") &&
                   HasArg(cmd60, "--doax2_native60_tick_scale=0.5") &&
                   HasArg(cmd60, "--doax2_money_multiplier=20") &&
                   HasArg(cmd60, "--keybind_x=None") && HasArg(cmd60, "--pad_remap=a=b;b=a;") &&
                   !HasPrefix(cmd60, "--render_target_path_d3d12=") &&
                   !HasPrefix(cmd60, "--d3d12_vsync="),
               "60 FPS Vulkan Native launch command")) {
    cleanup();
    return 1;
  }

  Settings s30 = reloaded;
  s30.frame_rate_mode = kMode30;
  s30.renderer = Renderer::kVulkanEmulated;
  s30.msaa_off = true;
  s30.vulkan_gpu = "auto";
  const LaunchCommand cmd30 = BuildLaunchCommand(tmp, tmp, s30, fake_gpus);
  if (!Require(cmd30.error.empty() && HasArg(cmd30, "--video_mode_refresh_rate=60") &&
                   HasArg(cmd30, "--doax2_engine_60fps=false") &&
                   HasArg(cmd30, "--gpu_native_tiling=false") &&
                   HasArg(cmd30, "--d3d12_doax2_incremental_resolve=false") &&
                   HasArg(cmd30, "--doax2_native_markers=true") &&
                   HasArg(cmd30, "--gpu_force_1x_msaa=true") &&
                   !HasPrefix(cmd30, "--doax2_native60_tick_scale=") &&
                   !HasPrefix(cmd30, "--vulkan_device="),
               "30 FPS Vulkan Emulated + msaa_off launch command")) {
    cleanup();
    return 1;
  }

  Settings bad_vsync = reloaded;
  bad_vsync.vsync = false;
  if (!Require(!BuildLaunchCommand(tmp, tmp, bad_vsync, fake_gpus).error.empty(),
               "60 FPS rejects vsync=false")) {
    cleanup();
    return 1;
  }

  const pid_t probe_child = fork();
  if (probe_child == 0) _exit(0);
  if (probe_child > 0) {
    for (int i = 0; i < 50 && IsExecutableRunning({}, probe_child); ++i) usleep(1000);
    int child_status = 0;
    const pid_t reaped = waitpid(probe_child, &child_status, 0);
    if (!Require(reaped == probe_child, "IsExecutableRunning does not steal waitpid")) {
      cleanup();
      return 1;
    }
  }

  const fs::path ups_path =
      tmp / "userdata" / "E000000100000001" / "544307D2" / "00000001" / "UPS.DAT" / "UPS.DAT";
  {
    const auto raw = MakeSyntheticSave();
    std::ofstream out(ups_path, std::ios::binary);
    out.write(reinterpret_cast<const char*>(raw.data()), static_cast<std::streamsize>(raw.size()));
  }

  fs::path manual_backup;
  std::string backup_err;
  if (!Require(BackupSaves(tmp) && !fs::exists(tmp / "save-backup" / "CACHE") &&
                   fs::exists(tmp / "save-backup" / "E000000100000001" / "544307D2" / "00000001" /
                              "UPS.DAT" / "UPS.DAT") &&
                   BackupSaveToFolder(tmp, tmp / "backups_out", manual_backup, backup_err) &&
                   !fs::exists(manual_backup / "CACHE") &&
                   fs::exists(manual_backup / "E000000100000001" / "544307D2" / "00000001" /
                              "UPS.DAT" / "UPS.DAT"),
               "BackupSaves and BackupSaveToFolder exclude cache case-insensitively")) {
    cleanup();
    return 1;
  }

  SaveDocument doc;
  std::string err;
  const fs::path found_save = FindRecompSaveFile(tmp);
  if (!Require(found_save == ups_path && doc.Load(found_save, true, err) &&
                   doc.ProfileName() == "CC" && doc.InventoryNeedsRepair(0),
               "SaveDocument case-insensitive discovery, load, profile, repair detection")) {
    cleanup();
    return 1;
  }
  doc.SetMoney(0, 1234567);
  doc.SetU32(kPlayTimeOffset, 777);
  doc.SetPlayTimeHms(12, 34, 56);
  doc.SetSlotState(0, 1, 2);
  for (int g = 0; g < kGirlCount; ++g) doc.SetCollectionStatus(1, g, 3);
  const int unplaced = doc.RepairInventory(0);
  if (!Require(unplaced == 0 && !doc.InventoryNeedsRepair(0) &&
                   doc.U8(SlotOffset(0, 0) + 4) == 0 && doc.U8(SlotOffset(0, 1) + 4) == 2 &&
                   doc.IsDirty() && doc.SaveAtomic(err) && !doc.IsDirty(),
               "SaveDocument repair, worn mutual exclusion, collections, atomic save")) {
    cleanup();
    return 1;
  }

  SaveDocument verify;
  if (!Require(verify.Load(ups_path, true, err) && verify.Money(0) == 1234567 &&
                   verify.PlayTimeMs() == (12u * 3600u + 34u * 60u + 56u) * 1000u + 777u &&
                   verify.CollectionStatus(1, 0) == 3 && verify.CollectionStatus(1, 8) == 3 &&
                   verify.U16(SlotOffset(0, 2)) == 5,
               "SaveDocument reload verification")) {
    cleanup();
    return 1;
  }

  cleanup();
  std::cout << "doax2_launcher_core_test PASSED (detected Vulkan GPUs: " << detected_gpus.size()
            << ")\n";
  return 0;
}
