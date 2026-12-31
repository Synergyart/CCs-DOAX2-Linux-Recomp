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
  raw[108] = static_cast<std::uint8_t>((50104u >> 24) & 0xFFu);
  raw[109] = static_cast<std::uint8_t>((50104u >> 16) & 0xFFu);
  raw[110] = static_cast<std::uint8_t>((50104u >> 8) & 0xFFu);
  raw[111] = static_cast<std::uint8_t>(50104u & 0xFFu);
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
  raw[kVacationTimeSlotOffset] = 0xFF;
  raw[kVacationShadowTimeSlotOffset] = 0xFF;
  raw[kVacationActiveCharOffset] = kPartnerNone;
  for (int g = 0; g < kGirlCount; ++g) {
    raw[GirlLocationOffset(g)] = kLocationNone;
    raw[GirlPartnerOffset(g)] = kPartnerNone;
    raw[GirlHotelOffset(g)] = kHotelUnset;
    raw[GirlTicketsOffset(g)] = 0;
  }
  return raw;
}

SaveDocument MakeOpenSave(const std::filesystem::path& path, const std::vector<std::uint8_t>& raw) {
  {
    std::ofstream out(path, std::ios::binary);
    out.write(reinterpret_cast<const char*>(raw.data()), static_cast<std::streamsize>(raw.size()));
  }
  SaveDocument doc;
  std::string err;
  doc.Load(path, true, err);
  return doc;
}

int CountOtherGirlsAt(const SaveDocument& doc, int player, int partner, std::uint8_t loc) {
  int count = 0;
  for (int g = 0; g < kGirlCount; ++g) {
    if (g != player && g != partner && doc.GirlLocation(g) == loc) ++count;
  }
  return count;
}

bool PartnersAreSymmetric(const SaveDocument& doc) {
  for (int g = 0; g < kGirlCount; ++g) {
    const int p = doc.GirlPartner(g);
    if (p >= 0 && doc.GirlPartner(p) != g) return false;
  }
  return true;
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

  {
    const fs::path bad_path = tmp / "header_validate_ups.dat";
    static constexpr std::size_t kFlagOffsets[5] = {87, 89, 93, 97, 101};
    auto valid_ones = MakeSyntheticSave();
    for (const std::size_t off : kFlagOffsets) {
      valid_ones[off] = 1;
    }
    {
      std::ofstream out(bad_path, std::ios::binary);
      out.write(reinterpret_cast<const char*>(valid_ones.data()),
                static_cast<std::streamsize>(valid_ones.size()));
    }
    SaveDocument ok_doc;
    std::string val_err;
    if (!Require(ok_doc.Load(bad_path, true, val_err) && ok_doc.IsOpen() && val_err.empty(),
                 "SaveDocument::Load accepts valid header flags (1) and magic 50104")) {
      cleanup();
      return 1;
    }

    for (const std::size_t off : kFlagOffsets) {
      auto bad_flag = MakeSyntheticSave();
      bad_flag[off] = 2;
      {
        std::ofstream out(bad_path, std::ios::binary);
        out.write(reinterpret_cast<const char*>(bad_flag.data()),
                  static_cast<std::streamsize>(bad_flag.size()));
      }
      SaveDocument bad_doc;
      val_err.clear();
      if (!Require(!bad_doc.Load(bad_path, true, val_err) && !bad_doc.IsOpen() && !val_err.empty(),
                   "SaveDocument::Load rejects invalid header flag byte > 1")) {
        cleanup();
        return 1;
      }
    }

    for (const std::uint32_t bad_magic : {0u, 50103u, 50105u}) {
      auto bad_magic_raw = MakeSyntheticSave();
      bad_magic_raw[108] = static_cast<std::uint8_t>((bad_magic >> 24) & 0xFFu);
      bad_magic_raw[109] = static_cast<std::uint8_t>((bad_magic >> 16) & 0xFFu);
      bad_magic_raw[110] = static_cast<std::uint8_t>((bad_magic >> 8) & 0xFFu);
      bad_magic_raw[111] = static_cast<std::uint8_t>(bad_magic & 0xFFu);
      {
        std::ofstream out(bad_path, std::ios::binary);
        out.write(reinterpret_cast<const char*>(bad_magic_raw.data()),
                  static_cast<std::streamsize>(bad_magic_raw.size()));
      }
      SaveDocument bad_doc;
      val_err.clear();
      if (!Require(!bad_doc.Load(bad_path, true, val_err) && !bad_doc.IsOpen() && !val_err.empty(),
                   "SaveDocument::Load rejects header magic != 50104")) {
        cleanup();
        return 1;
      }
    }
  }

  for (int g = 0; g < kGirlCount; ++g) {
    const std::uint8_t cid = GirlToActiveCharId(g);
    if (!Require(cid < kActiveCharToGirlTableSize && kActiveCharToGirlTable[cid] == g &&
                     ActiveCharIdToGirl(cid) == g,
                 "ActiveCharIdToGirl and GirlToActiveCharId exact 0x82BE4B58 mapping")) {
      cleanup();
      return 1;
    }
  }
  if (!Require(ActiveCharIdToGirl(0) == -1 && ActiveCharIdToGirl(2) == -1 &&
                   ActiveCharIdToGirl(24) == -1 && ActiveCharIdToGirl(25) == -1 &&
                   ActiveCharIdToGirl(254) == -1 && ActiveCharIdToGirl(255) == -1 &&
                   GirlToActiveCharId(-1) == kPartnerNone &&
                   GirlToActiveCharId(kGirlCount) == kPartnerNone,
               "ActiveCharIdToGirl rejects unmapped and sentinel character IDs")) {
    cleanup();
    return 1;
  }

  {
    const fs::path inactive_path = tmp / "inactive_ups.dat";
    SaveDocument inactive = MakeOpenSave(inactive_path, MakeSyntheticSave());
    const std::vector<std::uint8_t> snapshot = inactive.data;
    const VacationState st = InspectVacation(inactive);
    std::string summary;
    std::string prep_err;
    if (!Require(!st.active && st.time_slot == -1 && st.player_girl == -1 &&
                     !PrepareMinigame(inactive, MinigamePreset::kTugOfWar, &summary, &prep_err) &&
                     !prep_err.empty() && inactive.data == snapshot &&
                     !SetVacationDayTime(inactive, 2, 1, &prep_err) && !prep_err.empty() &&
                     inactive.data == snapshot,
                 "Refuses inactive vacation (time_slot == -1) with zero mutation")) {
      cleanup();
      return 1;
    }

    auto raw_unmapped = MakeSyntheticSave();
    raw_unmapped[kVacationTimeSlotOffset] = 4;
    raw_unmapped[kVacationShadowTimeSlotOffset] = 4;
    raw_unmapped[kVacationActiveCharOffset] = 0;
    SaveDocument unmapped = MakeOpenSave(inactive_path, raw_unmapped);
    const std::vector<std::uint8_t> unmapped_snap = unmapped.data;
    if (!Require(!InspectVacation(unmapped).active &&
                     !PrepareMinigame(unmapped, MinigamePreset::kCasino, &summary, &prep_err) &&
                     !prep_err.empty() && unmapped.data == unmapped_snap &&
                     !SetVacationDayTime(unmapped, 3, 2, &prep_err) &&
                     unmapped.data == unmapped_snap,
                 "Refuses unmapped active character ID with zero mutation")) {
      cleanup();
      return 1;
    }

    auto raw_oob = MakeSyntheticSave();
    raw_oob[kVacationTimeSlotOffset] = 56;
    raw_oob[kVacationShadowTimeSlotOffset] = 56;
    raw_oob[kVacationActiveCharOffset] = GirlToActiveCharId(1);
    SaveDocument oob = MakeOpenSave(inactive_path, raw_oob);
    if (!Require(!InspectVacation(oob).active &&
                     !PrepareMinigame(oob, MinigamePreset::kPoolHopping, &summary, &prep_err) &&
                     !SetVacationDayTime(oob, 2, 1, &prep_err),
                 "Refuses out-of-range time_slot > 55")) {
      cleanup();
      return 1;
    }
  }

  {
    const fs::path ticket_path = tmp / "tickets_ups.dat";
    auto raw = MakeSyntheticSave();
    for (int g = 0; g < kGirlCount; ++g) {
      raw[31480 + static_cast<std::size_t>(g) * 312] =
          static_cast<std::uint8_t>(0x10u | ((g % 3 == 0) ? 0xA0u : 0x00u));
    }
    SaveDocument tdoc = MakeOpenSave(ticket_path, raw);
    tdoc.SetMinigameTicketBit(1, kMinigameTicketTugOfWar, true);
    tdoc.SetMinigameTicketBit(1, kMinigameTicketWaterSlide, true);
    if (!Require(tdoc.U8(31480 + 1 * 312) == (0x10 | 0x02 | 0x08) &&
                     tdoc.MinigameTickets(1) == (0x02 | 0x08) &&
                     tdoc.HasMinigameTicket(1, kMinigameTicketTugOfWar) &&
                     !tdoc.HasMinigameTicket(1, kMinigameTicketButtBattle),
                 "Per-girl ticket bit write preserves bit 0x10 at exact offset 31480 + g*312")) {
      cleanup();
      return 1;
    }
    tdoc.SetMinigameTicketBit(1, kMinigameTicketTugOfWar, false);
    if (!Require(tdoc.U8(31480 + 1 * 312) == (0x10 | 0x08),
                 "Clearing one ticket bit preserves bit 0x10 and other ticket bits")) {
      cleanup();
      return 1;
    }
    UnlockAllMinigameTickets(tdoc);
    for (int g = 0; g < kGirlCount; ++g) {
      const std::uint8_t expected =
          static_cast<std::uint8_t>(0x10u | ((g % 3 == 0) ? 0xA0u : 0x00u) | 0x0Fu);
      if (!Require(tdoc.U8(31480 + static_cast<std::size_t>(g) * 312) == expected &&
                       tdoc.MinigameTickets(g) == kMinigameTicketAllMask,
                   "UnlockAllMinigameTickets preserves bit 0x10 and upper bits for all 9 girls")) {
        cleanup();
        return 1;
      }
    }
  }

  {
    const fs::path sched_path = tmp / "schedule_ups.dat";
    auto raw = MakeSyntheticSave();
    raw[kVacationTimeSlotOffset] = 0;
    raw[kVacationShadowTimeSlotOffset] = 0;
    raw[kVacationActiveCharOffset] = GirlToActiveCharId(5);
    raw[GirlHotelOffset(5)] = 0;
    SaveDocument sdoc = MakeOpenSave(sched_path, raw);
    const std::vector<std::uint8_t> snap = sdoc.data;
    std::string dt_err;
    if (!Require(!SetVacationDayTime(sdoc, 0, 1, &dt_err) && sdoc.data == snap &&
                     !SetVacationDayTime(sdoc, 15, 1, &dt_err) && sdoc.data == snap &&
                     !SetVacationDayTime(sdoc, 2, -1, &dt_err) && sdoc.data == snap &&
                     !SetVacationDayTime(sdoc, 2, 4, &dt_err) && sdoc.data == snap,
                 "SetVacationDayTime rejects out-of-range day and time_of_day without mutation")) {
      cleanup();
      return 1;
    }

    if (!Require(SetVacationDayTime(sdoc, 1, 0, &dt_err) &&
                     sdoc.U8(38951) == 0 && sdoc.U8(38952) == 0 &&
                     sdoc.U8(38958) == 1 && sdoc.U8(38962) == 1 && sdoc.U8(38966) == 1 &&
                     sdoc.U8(38963) == 0 && sdoc.U8(38964) == 0 && sdoc.U8(38965) == 0 &&
                     sdoc.GirlHotel(5) == 0,
                 "SetVacationDayTime Day 1 Morning marks slot 0 scripted events only")) {
      cleanup();
      return 1;
    }

    if (!Require(SetVacationDayTime(sdoc, 1, 1, &dt_err) &&
                     sdoc.U8(38951) == 1 && sdoc.U8(38952) == 1 &&
                     sdoc.U8(38963) == 1 && sdoc.U8(38964) == 0 && sdoc.U8(38965) == 0,
                 "SetVacationDayTime Day 1 Noon marks slot 1 event consumed")) {
      cleanup();
      return 1;
    }

    if (!Require(SetVacationDayTime(sdoc, 4, 3, &dt_err) &&
                     sdoc.U8(38951) == 15 && sdoc.U8(38952) == 15 &&
                     sdoc.GirlHotel(5) == 1 && sdoc.U8(31479 + 5 * 312) == 1 &&
                     sdoc.U8(38964) == 1 && sdoc.U8(38965) == 1,
                 "SetVacationDayTime Night syncs shadow slot, consumes events, ensures hotel >= 1")) {
      cleanup();
      return 1;
    }

    sdoc.SetGirlHotel(5, 3);
    if (!Require(SetVacationDayTime(sdoc, 14, 3, &dt_err) &&
                     sdoc.U8(38951) == 55 && sdoc.U8(38952) == 55 &&
                     sdoc.GirlHotel(5) == 3 &&
                     InspectVacation(sdoc).day == 14 && InspectVacation(sdoc).time_of_day == 3,
                 "SetVacationDayTime preserves existing hotel 1..3 and supports Day 14 Night")) {
      cleanup();
      return 1;
    }
  }

  {
    const fs::path partner_path = tmp / "partner_ups.dat";
    auto raw = MakeSyntheticSave();
    raw[GirlPartnerOffset(0)] = 2;
    raw[GirlPartnerOffset(2)] = 0;
    raw[GirlPartnerOffset(1)] = 3;
    raw[GirlPartnerOffset(3)] = 1;
    raw[GirlPartnerOffset(4)] = 1;
    raw[GirlPartnerOffset(5)] = 0;
    raw[GirlPartnerOffset(6)] = 7;
    raw[GirlPartnerOffset(7)] = 6;
    SaveDocument pdoc = MakeOpenSave(partner_path, raw);
    pdoc.SetSymmetricPartner(0, 1);
    if (!Require(pdoc.GirlPartner(0) == 1 && pdoc.GirlPartner(1) == 0 &&
                     pdoc.U8(31462 + 0 * 312) == 1 && pdoc.U8(31462 + 1 * 312) == 0 &&
                     pdoc.U8(31462 + 2 * 312) == kPartnerNone &&
                     pdoc.U8(31462 + 3 * 312) == kPartnerNone &&
                     pdoc.U8(31462 + 4 * 312) == kPartnerNone &&
                     pdoc.U8(31462 + 5 * 312) == kPartnerNone &&
                     pdoc.GirlPartner(6) == 7 && pdoc.GirlPartner(7) == 6 &&
                     PartnersAreSymmetric(pdoc),
                 "SetSymmetricPartner breaks old and stale 3rd-girl links while preserving unrelated pairs")) {
      cleanup();
      return 1;
    }
  }

  auto make_active_raw = [](int player, int day, int tod, int partner, std::uint8_t hotel,
                            std::uint32_t money) {
    auto raw = MakeSyntheticSave();
    const std::uint8_t slot = static_cast<std::uint8_t>((day - 1) * 4 + tod);
    raw[kVacationTimeSlotOffset] = slot;
    raw[kVacationShadowTimeSlotOffset] = slot;
    raw[kVacationActiveCharOffset] = GirlToActiveCharId(player);
    raw[GirlHotelOffset(player)] = hotel;
    raw[GirlTicketsOffset(player)] = kSwimsuitCompleteBit;
    for (int i = 0; i < 4; ++i) {
      raw[kMoneyOffset + static_cast<std::size_t>(player) * 4 + static_cast<std::size_t>(i)] =
          static_cast<std::uint8_t>(money >> (24 - 8 * i));
    }
    if (partner >= 0) {
      raw[GirlPartnerOffset(player)] = static_cast<std::uint8_t>(partner);
      raw[GirlPartnerOffset(partner)] = static_cast<std::uint8_t>(player);
    }
    return raw;
  };

  const fs::path preset_path = tmp / "preset_ups.dat";
  std::string summary;
  std::string prep_err;

  {
    SaveDocument d = MakeOpenSave(preset_path, make_active_raw(1, 1, 0, -1, 1, 500));
    if (!Require(PrepareMinigame(d, MinigamePreset::kTugOfWar, &summary, &prep_err) &&
                     d.U8(38951) == 5 && d.U8(38952) == 5 &&
                     d.U8(31480 + 1 * 312) == (kSwimsuitCompleteBit | kMinigameTicketAllMask) &&
                     CountOtherGirlsAt(d, 1, -1, kLocationPool) >= 1 &&
                     PartnersAreSymmetric(d) && d.U8(38965) == 1 &&
                     summary.find("Pool") != std::string::npos,
                 "PrepareMinigame kTugOfWar clamps Day 1 -> Day 2 Noon, unlocks tickets, places Pool opponent")) {
      cleanup();
      return 1;
    }
  }

  {
    SaveDocument d = MakeOpenSave(preset_path, make_active_raw(2, 14, 3, 6, 2, 500));
    if (!Require(PrepareMinigame(d, MinigamePreset::kButtBattle, &summary, &prep_err) &&
                     d.U8(38951) == 49 && d.U8(38952) == 49 &&
                     d.U8(31480 + 2 * 312) == (kSwimsuitCompleteBit | kMinigameTicketAllMask) &&
                     d.GirlPartner(2) == 6 && d.GirlPartner(6) == 2 &&
                     CountOtherGirlsAt(d, 2, 6, kLocationPool) >= 1 &&
                     summary.find("Pool") != std::string::npos,
                 "PrepareMinigame kButtBattle clamps Day 14 -> Day 13 Noon and preserves partner")) {
      cleanup();
      return 1;
    }
  }

  {
    SaveDocument d = MakeOpenSave(preset_path, make_active_raw(3, 5, 3, -1, 1, 500));
    if (!Require(PrepareMinigame(d, MinigamePreset::kPoolHopping, &summary, &prep_err) &&
                     d.U8(38951) == 17 && d.U8(38952) == 17 &&
                     d.U8(31480 + 3 * 312) == (kSwimsuitCompleteBit | kMinigameTicketAllMask) &&
                     CountOtherGirlsAt(d, 3, -1, kLocationPool) >= 1 &&
                     summary.find("Pool") != std::string::npos,
                 "PrepareMinigame kPoolHopping sets Daytime Noon and preserves bit 0x10")) {
      cleanup();
      return 1;
    }
  }

  {
    SaveDocument d = MakeOpenSave(preset_path, make_active_raw(4, 6, 2, 0, 1, 500));
    if (!Require(PrepareMinigame(d, MinigamePreset::kWaterSlide, &summary, &prep_err) &&
                     d.U8(38951) == 21 && d.U8(38952) == 21 &&
                     d.HasMinigameTicket(4, kMinigameTicketWaterSlide) &&
                     (d.U8(31480 + 4 * 312) & kSwimsuitCompleteBit) != 0 &&
                     d.GirlPartner(4) == 0 && d.GirlPartner(0) == 4 &&
                     summary.find("Brilliant Jungle") != std::string::npos,
                 "PrepareMinigame kWaterSlide unlocks Water Slide ticket and preserves bit 0x10")) {
      cleanup();
      return 1;
    }
  }

  {
    SaveDocument d = MakeOpenSave(preset_path, make_active_raw(6, 7, 0, -1, 1, 500));
    if (!Require(PrepareMinigame(d, MinigamePreset::kBeachFlags, &summary, &prep_err) &&
                     d.U8(38951) == 25 && d.U8(38952) == 25 &&
                     d.HasMinigameTicket(6, kMinigameTicketBeachFlags) &&
                     (d.U8(31480 + 6 * 312) & kSwimsuitCompleteBit) != 0 &&
                     CountOtherGirlsAt(d, 6, -1, kLocationNikiBeach) >= 1 &&
                     summary.find("Niki Beach") != std::string::npos,
                 "PrepareMinigame kBeachFlags unlocks ticket and places Niki Beach opponent")) {
      cleanup();
      return 1;
    }
  }

  {
    auto raw = make_active_raw(0, 4, 2, -1, 1, 500);
    raw[GirlPartnerOffset(5)] = 1;
    SaveDocument d = MakeOpenSave(preset_path, raw);
    if (!Require(PrepareMinigame(d, MinigamePreset::kBeachVolleyball, &summary, &prep_err) &&
                     d.U8(38951) == 13 && d.U8(38952) == 13 &&
                     d.GirlPartner(0) >= 0 && d.GirlPartner(d.GirlPartner(0)) == 0 &&
                     PartnersAreSymmetric(d) &&
                     CountOtherGirlsAt(d, 0, d.GirlPartner(0), kLocationNikiBeach) == 2 &&
                     (d.U8(31480 + 0 * 312) & kSwimsuitCompleteBit) != 0,
                 "PrepareMinigame kBeachVolleyball assigns symmetric partner and exact 2 opponents from empty beach")) {
      cleanup();
      return 1;
    }

    auto raw_crowded = make_active_raw(0, 4, 1, 1, 1, 500);
    for (int g = 2; g < kGirlCount; ++g) {
      raw_crowded[GirlLocationOffset(g)] = kLocationNikiBeach;
    }
    raw_crowded[GirlPartnerOffset(8)] = 1;
    SaveDocument dc = MakeOpenSave(preset_path, raw_crowded);
    if (!Require(PrepareMinigame(dc, MinigamePreset::kBeachVolleyball, &summary, &prep_err) &&
                     dc.GirlPartner(0) == 1 && dc.GirlPartner(1) == 0 &&
                     dc.U8(GirlPartnerOffset(8)) == kPartnerNone &&
                     PartnersAreSymmetric(dc) &&
                     CountOtherGirlsAt(dc, 0, 1, kLocationNikiBeach) == 2 &&
                     dc.GirlLocation(4) == kLocationTranquilBeach &&
                     dc.GirlLocation(8) == kLocationTranquilBeach,
                 "PrepareMinigame kBeachVolleyball trims crowded Niki Beach to exact 2 opponents and fixes stale link")) {
      cleanup();
      return 1;
    }
  }

  {
    SaveDocument d = MakeOpenSave(preset_path, make_active_raw(7, 8, 2, -1, 1, 500));
    if (!Require(PrepareMinigame(d, MinigamePreset::kMarineRace, &summary, &prep_err) &&
                     d.U8(38951) == 29 && d.U8(38952) == 29 &&
                     CountOtherGirlsAt(d, 7, -1, kLocationNikiMarina) >= 1 &&
                     (d.U8(31480 + 7 * 312) & kSwimsuitCompleteBit) != 0 &&
                     summary.find("Niki Marina") != std::string::npos,
                 "PrepareMinigame kMarineRace sets Daytime Noon and places Niki Marina opponent")) {
      cleanup();
      return 1;
    }
  }

  {
    SaveDocument d1 = MakeOpenSave(preset_path, make_active_raw(8, 1, 0, 3, 0, 50));
    if (!Require(PrepareMinigame(d1, MinigamePreset::kCasino, &summary, &prep_err) &&
                     d1.U8(38951) == 7 && d1.U8(38952) == 7 &&
                     d1.GirlHotel(8) == 1 && d1.Money(8) == kCasinoMinMoney &&
                     d1.GirlPartner(8) == 3 && d1.GirlPartner(3) == 8 &&
                     (d1.U8(31480 + 8 * 312) & kSwimsuitCompleteBit) != 0 &&
                     summary.find("Casino") != std::string::npos,
                 "PrepareMinigame kCasino bumps Night, hotel 0->1, money < 10000->10000")) {
      cleanup();
      return 1;
    }

    SaveDocument d2 = MakeOpenSave(preset_path, make_active_raw(8, 6, 1, 3, 3, 250000));
    if (!Require(PrepareMinigame(d2, MinigamePreset::kCasino, &summary, &prep_err) &&
                     d2.U8(38951) == 23 && d2.U8(38952) == 23 &&
                     d2.GirlHotel(8) == 3 && d2.Money(8) == 250000 &&
                     d2.SaveAtomic(err),
                 "PrepareMinigame kCasino preserves hotel 1..3 and money >= 10000 and saves atomically")) {
      cleanup();
      return 1;
    }

    SaveDocument d2_reload;
    if (!Require(d2_reload.Load(preset_path, true, err), "Reload saved Casino preset")) {
      cleanup();
      return 1;
    }
    const VacationState st2 = InspectVacation(d2_reload);
    if (!Require(st2.active && st2.day == 6 && st2.time_of_day == 3 && st2.time_slot == 23 &&
                     st2.player_girl == 8 && st2.partner_girl == 3 && st2.hotel_id == 3 &&
                     st2.minigame_tickets[8] == kMinigameTicketAllMask &&
                     d2_reload.U8(31480 + 8 * 312) == (kSwimsuitCompleteBit | kMinigameTicketAllMask) &&
                     d2_reload.Money(8) == 250000 && PartnersAreSymmetric(d2_reload),
                 "Atomic save/load round-trip preserves vacation state under es_AR.UTF-8")) {
      cleanup();
      return 1;
    }
  }

  cleanup();
  std::cout << "doax2_launcher_core_test PASSED (detected Vulkan GPUs: " << detected_gpus.size()
            << ")\n";
  return 0;
}
