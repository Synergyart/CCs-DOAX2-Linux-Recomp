#include "launcher/save_core.h"

#include <fcntl.h>
#include <unistd.h>

#include <algorithm>
#include <cerrno>
#include <cstdio>
#include <cstring>
#include <ctime>
#include <fstream>
#include <iterator>

#include "launcher/host.h"

namespace doax2_save {

namespace {

void AppendUtf8CodePoint(std::string& out, std::uint32_t cp) {
  if (cp <= 0x7F) {
    out.push_back(static_cast<char>(cp));
  } else if (cp <= 0x7FF) {
    out.push_back(static_cast<char>(0xC0 | (cp >> 6)));
    out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
  } else if (cp <= 0xFFFF) {
    out.push_back(static_cast<char>(0xE0 | (cp >> 12)));
    out.push_back(static_cast<char>(0x80 | ((cp >> 6) & 0x3F)));
    out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
  }
}

}

int ItemCategory(std::uint16_t id) {
  if (id >= 1 && id <= 311) return 0;
  if (id >= 312 && id <= 487) return 1;
  if (id >= 488 && id < kSaveItemCount) return 2;
  return -1;
}

bool IsNormalItem(std::uint16_t id) { return id < kSaveItemCount; }

std::string ItemName(std::uint16_t id) {
  if (id == 0xFFFF) return "(empty)";
  if (id < kSaveItemCount) return kSaveItemNames[id];
  return "Special entry (" + std::to_string(id) + ")";
}

std::string StateName(std::uint8_t state) {
  if (state == 0) return "In inventory";
  if (state >= 2 && state <= 4) return "Worn";
  if (state >= 10 && state <= 19) return "Present";
  return "Other (" + std::to_string(state) + ")";
}

std::vector<std::uint16_t> PickerItems(int category) {
  std::vector<std::uint16_t> ids;
  const int first = category == 0 ? 1 : category == 1 ? 312 : 488;
  const int last = category == 0 ? 311 : category == 1 ? 487 : kSaveItemCount - 1;
  for (int id = first; id <= last; ++id) ids.push_back(static_cast<std::uint16_t>(id));
  return ids;
}

std::vector<std::uint16_t> CollectionIds(int category) {
  std::vector<std::uint16_t> ids;
  if (category == 0) {
    for (std::uint16_t id = 1; id <= 311; ++id) ids.push_back(id);
  } else if (category == 1) {
    for (std::uint16_t id = 312; id <= 487; ++id) ids.push_back(id);
  } else if (category == 2) {
    ids.assign(std::begin(kSaveCollectionItems), std::end(kSaveCollectionItems));
  }
  return ids;
}

int NextCollectionStatus(int status, int delta) {
  static constexpr int kOrder[3] = {0, 1, 3};
  const int index = status == 3 ? 2 : status == 1 ? 1 : 0;
  return kOrder[(index + delta + 3) % 3];
}

std::size_t SlotOffset(int girl, int slot) {
  return kInventoryOffset + static_cast<std::size_t>(girl) * kInventoryStride +
         static_cast<std::size_t>(slot) * 8;
}

std::size_t CollectionByte(std::uint16_t id, int girl) {
  return kCollectionOffset + static_cast<std::size_t>(id) * 4 +
         static_cast<std::size_t>(girl < 4 ? 3 : girl < 8 ? 2 : 1);
}

std::size_t GirlLocationOffset(int girl) {
  return kGirlLocationOffset + static_cast<std::size_t>(girl) * kGirlStateStride;
}

std::size_t GirlPartnerOffset(int girl) {
  return kGirlPartnerOffset + static_cast<std::size_t>(girl) * kGirlStateStride;
}

std::size_t GirlHotelOffset(int girl) {
  return kGirlHotelOffset + static_cast<std::size_t>(girl) * kGirlStateStride;
}

std::size_t GirlTicketsOffset(int girl) {
  return kGirlTicketsOffset + static_cast<std::size_t>(girl) * kGirlStateStride;
}

int ActiveCharIdToGirl(std::uint8_t char_id) {
  if (char_id >= kActiveCharToGirlTableSize) return -1;
  const int girl = static_cast<int>(kActiveCharToGirlTable[char_id]);
  if (girl < 0 || girl >= kGirlCount) return -1;
  if (kGirlToActiveCharId[girl] != char_id) return -1;
  return girl;
}

std::uint8_t GirlToActiveCharId(int girl) {
  if (girl < 0 || girl >= kGirlCount) return kPartnerNone;
  return kGirlToActiveCharId[girl];
}

const char* TimeOfDayName(int time_of_day) {
  if (time_of_day < 0 || time_of_day >= kTimeOfDayCount) return "Unknown";
  return kTimeOfDayNames[time_of_day];
}

const char* MinigamePresetName(MinigamePreset preset) {
  switch (preset) {
    case MinigamePreset::kTugOfWar:
      return "Tug-of-War";
    case MinigamePreset::kButtBattle:
      return "Butt Battle";
    case MinigamePreset::kPoolHopping:
      return "Pool Hopping";
    case MinigamePreset::kWaterSlide:
      return "Water Slide";
    case MinigamePreset::kBeachFlags:
      return "Beach Flags";
    case MinigamePreset::kBeachVolleyball:
      return "Beach Volleyball";
    case MinigamePreset::kMarineRace:
      return "Marine Race";
    case MinigamePreset::kCasino:
      return "Casino";
  }
  return "Unknown";
}

const char* MinigamePresetLocationHint(MinigamePreset preset) {
  switch (preset) {
    case MinigamePreset::kTugOfWar:
      return "Tug-of-War -> Go to Pool";
    case MinigamePreset::kButtBattle:
      return "Butt Battle -> Go to Pool";
    case MinigamePreset::kPoolHopping:
      return "Pool Hopping -> Go to Pool";
    case MinigamePreset::kWaterSlide:
      return "Water Slide -> Go to Brilliant Jungle";
    case MinigamePreset::kBeachFlags:
      return "Beach Flags -> Go to Niki Beach";
    case MinigamePreset::kBeachVolleyball:
      return "Beach Volleyball -> Go to Niki Beach";
    case MinigamePreset::kMarineRace:
      return "Marine Race -> Go to Niki Marina";
    case MinigamePreset::kCasino:
      return "Casino -> Night Hotel -> Go to Casino";
  }
  return "";
}

std::filesystem::path FindRecompSaveFile(const std::filesystem::path& root) {
  namespace fs = std::filesystem;
  using doax2_launcher::FindChildCaseInsensitive;
  std::error_code ec;
  const fs::path userdata = FindChildCaseInsensitive(root, "userdata");
  if (userdata.empty()) return {};
  fs::path best;
  fs::file_time_type best_time{};
  for (auto it = fs::directory_iterator(userdata, ec); !ec && it != fs::directory_iterator();
       it.increment(ec)) {
    const fs::path title_dir = FindChildCaseInsensitive(it->path(), "544307D2");
    if (title_dir.empty()) continue;
    const fs::path type_dir = FindChildCaseInsensitive(title_dir, "00000001");
    if (type_dir.empty()) continue;
    const fs::path container_dir = FindChildCaseInsensitive(type_dir, "ups.dat");
    if (container_dir.empty()) continue;
    const fs::path file = FindChildCaseInsensitive(container_dir, "ups.dat");
    if (file.empty()) continue;
    std::error_code file_ec;
    if (!fs::is_regular_file(file, file_ec)) continue;
    const auto mtime = fs::last_write_time(file, file_ec);
    if (file_ec) continue;
    if (best.empty() || mtime > best_time) {
      best = file;
      best_time = mtime;
    }
  }
  return best;
}

bool BackupSaveToFolder(const std::filesystem::path& root,
                        const std::filesystem::path& destination_dir,
                        std::filesystem::path& created_path,
                        std::string& error) {
  namespace fs = std::filesystem;
  const fs::path source = root / "userdata";
  std::error_code ec;
  if (!fs::is_directory(source, ec)) {
    error = "There is no userdata folder to back up yet.";
    return false;
  }
  const std::time_t now = std::time(nullptr);
  std::tm local_tm{};
  localtime_r(&now, &local_tm);
  char name[96];
  std::snprintf(name, sizeof(name),
                "CCs-DOAX2-Linux-Recomp save backup %04d-%02d-%02d %02d-%02d-%02d",
                local_tm.tm_year + 1900, local_tm.tm_mon + 1, local_tm.tm_mday,
                local_tm.tm_hour, local_tm.tm_min, local_tm.tm_sec);
  const fs::path target = destination_dir / name;
  std::string copy_err;
  if (!doax2_launcher::CopyUserdataTree(source, target, copy_err)) {
    error = "The backup failed (" + copy_err + "). Check that the folder is writable.";
    return false;
  }
  created_path = target;
  return true;
}

void SaveDocument::Reset() {
  file.clear();
  recomp_save = false;
  original.clear();
  data.clear();
}

void SaveDocument::Discard() {
  if (IsOpen()) data = original;
}

std::uint8_t SaveDocument::U8(std::size_t at) const { return data[at]; }

std::uint16_t SaveDocument::U16(std::size_t at) const {
  return static_cast<std::uint16_t>((static_cast<std::uint16_t>(data[at]) << 8) | data[at + 1]);
}

std::uint32_t SaveDocument::U32(std::size_t at) const {
  return (static_cast<std::uint32_t>(data[at]) << 24) |
         (static_cast<std::uint32_t>(data[at + 1]) << 16) |
         (static_cast<std::uint32_t>(data[at + 2]) << 8) |
         static_cast<std::uint32_t>(data[at + 3]);
}

void SaveDocument::SetU8(std::size_t at, std::uint8_t v) { data[at] = v; }

void SaveDocument::SetU16(std::size_t at, std::uint16_t v) {
  data[at] = static_cast<std::uint8_t>(v >> 8);
  data[at + 1] = static_cast<std::uint8_t>(v);
}

void SaveDocument::SetU32(std::size_t at, std::uint32_t v) {
  for (int i = 0; i < 4; ++i) {
    data[at + static_cast<std::size_t>(i)] = static_cast<std::uint8_t>(v >> (24 - 8 * i));
  }
}

bool SaveDocument::Load(const std::filesystem::path& path, bool is_recomp, std::string& error) {
  std::ifstream in(path, std::ios::binary);
  if (!in) {
    error = "Could not read " + path.filename().string() + ".";
    return false;
  }
  std::vector<std::uint8_t> bytes((std::istreambuf_iterator<char>(in)),
                                  std::istreambuf_iterator<char>());
  if (!in.good() && !in.eof()) {
    error = "Could not read " + path.filename().string() + ".";
    return false;
  }
  if (bytes.size() != kSaveSize) {
    error = "That file is not a DOAX2 ups.dat (" + std::to_string(bytes.size()) +
            " bytes, expected 51,200). Open the ups.dat extracted from the CON, not the CON itself.";
    return false;
  }
  static constexpr std::size_t kValidatorFlagOffsets[5] = {87, 89, 93, 97, 101};
  for (const std::size_t off : kValidatorFlagOffsets) {
    if (bytes[off] > 1) {
      error = "That file is not a valid DOAX2 ups.dat (invalid header flag at offset " +
              std::to_string(off) + ").";
      return false;
    }
  }
  const std::uint32_t header_magic =
      (static_cast<std::uint32_t>(bytes[108]) << 24) |
      (static_cast<std::uint32_t>(bytes[109]) << 16) |
      (static_cast<std::uint32_t>(bytes[110]) << 8) |
      static_cast<std::uint32_t>(bytes[111]);
  if (header_magic != 50104u) {
    error = "That file is not a valid DOAX2 ups.dat (header value at offset 108 is " +
            std::to_string(header_magic) + ", expected 50104).";
    return false;
  }
  file = path;
  recomp_save = is_recomp;
  original = bytes;
  data = std::move(bytes);
  error.clear();
  return true;
}

bool SaveDocument::SaveAtomic(std::string& error) {
  if (!IsOpen()) {
    error = "No save file is open.";
    return false;
  }
  const std::filesystem::path temp = file.string() + ".editing";
  const int fd = open(temp.c_str(), O_WRONLY | O_CREAT | O_TRUNC, 0644);
  if (fd < 0) {
    error = "Could not write the save. Is the folder read-only?";
    return false;
  }
  std::size_t written = 0;
  bool write_ok = true;
  while (written < data.size()) {
    const ssize_t n = write(fd, data.data() + written, data.size() - written);
    if (n < 0) {
      if (errno == EINTR) continue;
      write_ok = false;
      break;
    }
    written += static_cast<std::size_t>(n);
  }
  if (write_ok && fsync(fd) != 0) write_ok = false;
  if (close(fd) != 0) write_ok = false;
  if (!write_ok) {
    std::error_code ec;
    std::filesystem::remove(temp, ec);
    error = "Could not write the save. Is the folder read-only?";
    return false;
  }
  if (rename(temp.c_str(), file.c_str()) != 0) {
    const int err = errno;
    std::error_code ec;
    std::filesystem::remove(temp, ec);
    error = "Could not replace the save (" + std::string(std::strerror(err)) + ").";
    return false;
  }
  original = data;
  error.clear();
  return true;
}

std::string SaveDocument::ProfileName() const {
  if (!IsOpen()) return {};
  std::string out;
  int chars = 0;
  for (std::size_t at = 8; at + 1 < kPlayTimeOffset && chars < 16; at += 2) {
    const std::uint16_t ch = U16(at);
    if (!ch) break;
    AppendUtf8CodePoint(out, ch);
    ++chars;
  }
  return out;
}

std::uint32_t SaveDocument::PlayTimeMs() const { return IsOpen() ? U32(kPlayTimeOffset) : 0; }

void SaveDocument::SetPlayTimeHms(std::uint32_t hours, std::uint32_t minutes,
                                  std::uint32_t seconds) {
  if (!IsOpen()) return;
  const std::uint32_t rest = U32(kPlayTimeOffset) % 1000;
  const std::uint64_t total =
      (static_cast<std::uint64_t>(hours) * 3600 + static_cast<std::uint64_t>(minutes) * 60 +
       seconds) *
          1000 +
      rest;
  SetU32(kPlayTimeOffset,
         static_cast<std::uint32_t>(std::min<std::uint64_t>(total, 0xFFFFFFFFull)));
}

std::uint32_t SaveDocument::Money(int girl) const {
  if (!IsOpen() || girl < 0 || girl >= kGirlCount) return 0;
  return U32(kMoneyOffset + static_cast<std::size_t>(girl) * 4);
}

void SaveDocument::SetMoney(int girl, std::uint32_t value) {
  if (!IsOpen() || girl < 0 || girl >= kGirlCount) return;
  SetU32(kMoneyOffset + static_cast<std::size_t>(girl) * 4, value);
}

std::uint8_t SaveDocument::MinigameTickets(int girl) const {
  if (!IsOpen() || girl < 0 || girl >= kGirlCount) return 0;
  return static_cast<std::uint8_t>(U8(GirlTicketsOffset(girl)) & kMinigameTicketAllMask);
}

bool SaveDocument::HasMinigameTicket(int girl, std::uint8_t mask) const {
  const std::uint8_t clean = static_cast<std::uint8_t>(mask & kMinigameTicketAllMask);
  if (clean == 0) return false;
  return (MinigameTickets(girl) & clean) == clean;
}

void SaveDocument::SetMinigameTickets(int girl, std::uint8_t bits) {
  if (!IsOpen() || girl < 0 || girl >= kGirlCount) return;
  const std::size_t at = GirlTicketsOffset(girl);
  const std::uint8_t old_val = U8(at);
  const std::uint8_t next_val = static_cast<std::uint8_t>((old_val & ~kMinigameTicketAllMask) |
                                                          (bits & kMinigameTicketAllMask));
  SetU8(at, next_val);
}

void SaveDocument::SetMinigameTicketBit(int girl, std::uint8_t bit, bool enabled) {
  if (!IsOpen() || girl < 0 || girl >= kGirlCount) return;
  const std::uint8_t clean = static_cast<std::uint8_t>(bit & kMinigameTicketAllMask);
  const std::uint8_t current = MinigameTickets(girl);
  const std::uint8_t next = enabled ? static_cast<std::uint8_t>(current | clean)
                                    : static_cast<std::uint8_t>(current & ~clean);
  SetMinigameTickets(girl, next);
}

void SaveDocument::UnlockAllMinigameTickets() {
  if (!IsOpen()) return;
  for (int g = 0; g < kGirlCount; ++g) {
    SetMinigameTickets(g, kMinigameTicketAllMask);
  }
}

std::uint8_t SaveDocument::GirlLocation(int girl) const {
  if (!IsOpen() || girl < 0 || girl >= kGirlCount) return kLocationNone;
  return U8(GirlLocationOffset(girl));
}

void SaveDocument::SetGirlLocation(int girl, std::uint8_t location) {
  if (!IsOpen() || girl < 0 || girl >= kGirlCount) return;
  SetU8(GirlLocationOffset(girl), location);
}

int SaveDocument::GirlPartner(int girl) const {
  if (!IsOpen() || girl < 0 || girl >= kGirlCount) return -1;
  const std::uint8_t p = U8(GirlPartnerOffset(girl));
  if (p >= static_cast<std::uint8_t>(kGirlCount) || static_cast<int>(p) == girl) return -1;
  return static_cast<int>(p);
}

void SaveDocument::SetSymmetricPartner(int girl_a, int girl_b) {
  if (!IsOpen() || girl_a < 0 || girl_a >= kGirlCount) return;
  if (girl_b >= 0 && (girl_b >= kGirlCount || girl_b == girl_a)) return;
  for (int g = 0; g < kGirlCount; ++g) {
    const std::uint8_t p = U8(GirlPartnerOffset(g));
    if (p == static_cast<std::uint8_t>(girl_a) ||
        (girl_b >= 0 && p == static_cast<std::uint8_t>(girl_b))) {
      SetU8(GirlPartnerOffset(g), kPartnerNone);
    }
  }
  SetU8(GirlPartnerOffset(girl_a), kPartnerNone);
  if (girl_b >= 0) {
    SetU8(GirlPartnerOffset(girl_a), static_cast<std::uint8_t>(girl_b));
    SetU8(GirlPartnerOffset(girl_b), static_cast<std::uint8_t>(girl_a));
  }
}

std::uint8_t SaveDocument::GirlHotel(int girl) const {
  if (!IsOpen() || girl < 0 || girl >= kGirlCount) return kHotelUnset;
  return U8(GirlHotelOffset(girl));
}

void SaveDocument::SetGirlHotel(int girl, std::uint8_t hotel_id) {
  if (!IsOpen() || girl < 0 || girl >= kGirlCount) return;
  SetU8(GirlHotelOffset(girl), hotel_id);
}

VacationState SaveDocument::InspectVacation() const {
  VacationState state;
  if (!IsOpen()) return state;
  for (int g = 0; g < kGirlCount; ++g) {
    state.minigame_tickets[g] = MinigameTickets(g);
  }
  const int raw_slot = static_cast<int>(static_cast<std::int8_t>(U8(kVacationTimeSlotOffset)));
  const int player = ActiveCharIdToGirl(U8(kVacationActiveCharOffset));
  state.time_slot = raw_slot;
  state.player_girl = player;
  if (raw_slot >= 0 && raw_slot <= kVacationTimeSlotMax) {
    state.day = raw_slot / kTimeOfDayCount + 1;
    state.time_of_day = raw_slot % kTimeOfDayCount;
    if (player >= 0 && player < kGirlCount) {
      state.active = true;
      state.partner_girl = GirlPartner(player);
      state.hotel_id = static_cast<int>(GirlHotel(player));
    }
  }
  return state;
}

bool SaveDocument::SetVacationDayTime(int day, int time_of_day, std::string& error) {
  if (!IsOpen()) {
    error = "No save file is open.";
    return false;
  }
  const VacationState state = InspectVacation();
  if (!state.active) {
    error =
        "No active vacation found in ups.dat. Start a vacation in-game and save once before "
        "changing the day or time.";
    return false;
  }
  if (day < kVacationDayMin || day > kVacationDayMax) {
    error = "Vacation day must be between 1 and 14.";
    return false;
  }
  if (time_of_day < 0 || time_of_day >= kTimeOfDayCount) {
    error = "Time of day must be Morning (0), Noon (1), Evening (2), or Night (3).";
    return false;
  }
  const int target_slot = (day - 1) * kTimeOfDayCount + time_of_day;
  const auto slot_byte = static_cast<std::uint8_t>(target_slot);
  SetU8(kVacationTimeSlotOffset, slot_byte);
  SetU8(kVacationShadowTimeSlotOffset, slot_byte);
  for (int i = 0; i < kScriptedEventCount; ++i) {
    if (static_cast<int>(kScriptedEventSlots[i]) <= target_slot) {
      SetU8(kScriptedEventFlagsOffset + static_cast<std::size_t>(i), 1);
    }
  }
  if (time_of_day == 3) {
    const std::uint8_t hotel = GirlHotel(state.player_girl);
    if (hotel < kHotelMin || hotel > kHotelMax) {
      SetGirlHotel(state.player_girl, kHotelMin);
    }
  }
  error.clear();
  return true;
}

bool SaveDocument::PrepareMinigame(MinigamePreset preset, std::string& summary,
                                   std::string& error) {
  summary.clear();
  if (!IsOpen()) {
    error = "No save file is open.";
    return false;
  }
  const VacationState state = InspectVacation();
  if (!state.active) {
    error =
        "No active vacation found in ups.dat. Start a vacation in-game and save once before "
        "preparing a minigame.";
    return false;
  }
  const int preset_idx = static_cast<int>(preset);
  if (preset_idx < 0 || preset_idx >= kMinigamePresetCount) {
    error = "Unknown minigame preset.";
    return false;
  }

  const int player = state.player_girl;
  const int safe_day = std::clamp(state.day, 2, 13);
  const int target_tod = preset == MinigamePreset::kCasino ? 3 : 1;
  if (!SetVacationDayTime(safe_day, target_tod, error)) return false;

  SetMinigameTickets(player, kMinigameTicketAllMask);

  int partner = state.partner_girl;
  if (preset == MinigamePreset::kBeachVolleyball) {
    if (partner < 0) {
      for (int g = 0; g < kGirlCount; ++g) {
        if (g != player && GirlLocation(g) != kLocationNikiBeach) {
          partner = g;
          break;
        }
      }
      if (partner < 0) {
        for (int g = 0; g < kGirlCount; ++g) {
          if (g != player) {
            partner = g;
            break;
          }
        }
      }
    }
    SetSymmetricPartner(player, partner);

    std::vector<int> at_beach;
    for (int g = 0; g < kGirlCount; ++g) {
      if (g != player && g != partner && GirlLocation(g) == kLocationNikiBeach) {
        at_beach.push_back(g);
      }
    }
    for (int g = 0; g < kGirlCount && at_beach.size() < 2; ++g) {
      if (g != player && g != partner && GirlLocation(g) != kLocationNikiBeach) {
        SetGirlLocation(g, kLocationNikiBeach);
        at_beach.push_back(g);
      }
    }
    for (std::size_t i = 2; i < at_beach.size(); ++i) {
      SetGirlLocation(at_beach[i], kLocationTranquilBeach);
    }
  } else {
    SetSymmetricPartner(player, partner);
    auto ensure_at_least_one_other = [&](std::uint8_t target_loc) {
      for (int g = 0; g < kGirlCount; ++g) {
        if (g != player && g != partner && GirlLocation(g) == target_loc) return;
      }
      for (int g = 0; g < kGirlCount; ++g) {
        if (g != player && g != partner) {
          SetGirlLocation(g, target_loc);
          return;
        }
      }
    };
    switch (preset) {
      case MinigamePreset::kTugOfWar:
      case MinigamePreset::kButtBattle:
      case MinigamePreset::kPoolHopping:
        ensure_at_least_one_other(kLocationPool);
        break;
      case MinigamePreset::kBeachFlags:
        ensure_at_least_one_other(kLocationNikiBeach);
        break;
      case MinigamePreset::kMarineRace:
        ensure_at_least_one_other(kLocationNikiMarina);
        break;
      case MinigamePreset::kCasino:
        if (Money(player) < kCasinoMinMoney) {
          SetMoney(player, kCasinoMinMoney);
        }
        break;
      case MinigamePreset::kWaterSlide:
      case MinigamePreset::kBeachVolleyball:
        break;
    }
  }

  summary = std::string("Prepared ") + MinigamePresetName(preset) + " for " + kGirlNames[player];
  if (preset == MinigamePreset::kBeachVolleyball && partner >= 0 && partner < kGirlCount) {
    summary += std::string(" with ") + kGirlNames[partner];
  }
  summary += " (Day " + std::to_string(safe_day) + ", " + TimeOfDayName(target_tod) + "). " +
             MinigamePresetLocationHint(preset);
  error.clear();
  return true;
}

void SaveDocument::ClearSlot(int girl, int slot) {
  const std::size_t at = SlotOffset(girl, slot);
  const std::uint8_t empty[8] = {0xFF, 0xFF, 0, 0, 0, 0xFF, 0, 0};
  std::copy(std::begin(empty), std::end(empty), data.begin() + static_cast<std::ptrdiff_t>(at));
}

int SaveDocument::OrderBase(int girl) const {
  for (int s = 0; s < kInventorySlots; ++s) {
    const std::size_t o = SlotOffset(girl, s);
    if (IsNormalItem(U16(o)) && U8(o + 5) == 0) return 0;
  }
  return 1;
}

bool SaveDocument::OrderValid(int base, std::uint8_t order) {
  return order >= base && order < base + kInventorySlots;
}

std::uint8_t SaveDocument::FreeOrder(int girl, int except_slot) const {
  const int base = OrderBase(girl);
  bool used[256] = {};
  for (int s = 0; s < kInventorySlots; ++s) {
    const std::size_t o = SlotOffset(girl, s);
    if (s != except_slot && IsNormalItem(U16(o))) used[U8(o + 5)] = true;
  }
  for (int order = base; order < base + kInventorySlots; ++order) {
    if (!used[order]) return static_cast<std::uint8_t>(order);
  }
  return static_cast<std::uint8_t>(base + kInventorySlots - 1);
}

int SaveDocument::FirstFreeSlot(int girl) const {
  for (int s = 0; s < kInventorySlots; ++s) {
    if (U16(SlotOffset(girl, s)) == 0xFFFF) return s;
  }
  return -1;
}

bool SaveDocument::InventoryNeedsRepair(int girl) const {
  for (int s = kInventorySlots; s < kSlotCount; ++s) {
    if (IsNormalItem(U16(SlotOffset(girl, s)))) return true;
  }
  const int base = OrderBase(girl);
  bool used[256] = {};
  for (int s = 0; s < kInventorySlots; ++s) {
    const std::size_t o = SlotOffset(girl, s);
    if (!IsNormalItem(U16(o))) continue;
    const std::uint8_t order = U8(o + 5);
    if (!OrderValid(base, order) || used[order]) return true;
    used[order] = true;
  }
  return false;
}

int SaveDocument::RepairInventory(int girl) {
  int left = 0;
  for (int s = kInventorySlots; s < kSlotCount; ++s) {
    const std::size_t from = SlotOffset(girl, s);
    if (!IsNormalItem(U16(from))) continue;
    const int to = FirstFreeSlot(girl);
    if (to < 0) {
      ++left;
      continue;
    }
    std::copy_n(data.begin() + static_cast<std::ptrdiff_t>(from), 8,
                data.begin() + static_cast<std::ptrdiff_t>(SlotOffset(girl, to)));
    SetU8(SlotOffset(girl, to) + 5, 0xFF);
    ClearSlot(girl, s);
  }
  const int base = OrderBase(girl);
  bool used[256] = {};
  std::vector<int> renumber;
  for (int s = 0; s < kInventorySlots; ++s) {
    const std::size_t o = SlotOffset(girl, s);
    if (!IsNormalItem(U16(o))) continue;
    const std::uint8_t order = U8(o + 5);
    if (OrderValid(base, order) && !used[order]) {
      used[order] = true;
    } else {
      renumber.push_back(s);
    }
  }
  int next = base;
  for (int s : renumber) {
    while (next < base + kInventorySlots - 1 && used[next]) ++next;
    used[next] = true;
    SetU8(SlotOffset(girl, s) + 5, static_cast<std::uint8_t>(next));
  }
  return left;
}

void SaveDocument::SetSlotItem(int girl, int slot, std::uint16_t id) {
  const std::size_t at = SlotOffset(girl, slot);
  if (U16(at) == 0xFFFF) {
    SetU16(at + 2, 0);
    SetU8(at + 4, 0);
    SetU8(at + 5, FreeOrder(girl, slot));
    SetU16(at + 6, 0);
  } else {
    const std::uint8_t state = U8(at + 4);
    if (state >= 2 && state <= 4 && ItemCategory(id) != ItemCategory(U16(at))) {
      SetU8(at + 4, 0);
    }
  }
  SetU16(at, id);
}

void SaveDocument::SetSlotState(int girl, int slot, std::uint8_t state) {
  const std::size_t at = SlotOffset(girl, slot);
  if (state >= 2 && state <= 4) {
    for (int s = 0; s < kSlotCount; ++s) {
      if (s != slot && U8(SlotOffset(girl, s) + 4) == state) {
        SetU8(SlotOffset(girl, s) + 4, 0);
      }
    }
  }
  SetU8(at + 4, state);
}

int SaveDocument::CollectionStatus(std::uint16_t id, int girl) const {
  return (U8(CollectionByte(id, girl)) >> ((girl % 4) * 2)) & 3;
}

void SaveDocument::SetCollectionStatus(std::uint16_t id, int girl, int status) {
  const std::size_t at = CollectionByte(id, girl);
  const int shift = (girl % 4) * 2;
  SetU8(at, static_cast<std::uint8_t>((U8(at) & ~(3 << shift)) | (status << shift)));
}

void UnlockAllMinigameTickets(SaveDocument& save) { save.UnlockAllMinigameTickets(); }

VacationState InspectVacation(const SaveDocument& save) { return save.InspectVacation(); }

bool SetVacationDayTime(SaveDocument& save, int day, int time_of_day, std::string* error_out) {
  std::string local_err;
  const bool ok = save.SetVacationDayTime(day, time_of_day, local_err);
  if (error_out) *error_out = local_err;
  return ok;
}

bool PrepareMinigame(SaveDocument& save, MinigamePreset preset, std::string* summary_out,
                     std::string* error_out) {
  std::string local_summary;
  std::string local_err;
  const bool ok = save.PrepareMinigame(preset, local_summary, local_err);
  if (summary_out) *summary_out = local_summary;
  if (error_out) *error_out = local_err;
  return ok;
}

}
