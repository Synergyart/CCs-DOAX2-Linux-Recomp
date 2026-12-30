#pragma once

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>

#include "launcher/save_names.h"

namespace doax2_save {

inline constexpr std::size_t kSaveSize = 51200;
inline constexpr std::size_t kPlayTimeOffset = 0x70;
inline constexpr std::size_t kMoneyOffset = 26396;
inline constexpr std::size_t kInventoryOffset = 26436;
inline constexpr std::size_t kInventoryStride = 408;
inline constexpr int kSlotCount = 51;
inline constexpr int kInventorySlots = 48;
inline constexpr std::size_t kCollectionOffset = 34000;
inline constexpr std::uint32_t kMoneyMax = 9999999;
inline constexpr std::uint16_t kWrappingFirst = 706;
inline constexpr std::uint16_t kWrappingLast = 755;

inline constexpr std::size_t kGirlStateStride = 312;
inline constexpr std::size_t kGirlLocationOffset = 31461;
inline constexpr std::size_t kGirlPartnerOffset = 31462;
inline constexpr std::size_t kGirlClosenessOffset = 31469;
inline constexpr std::size_t kGirlHotelOffset = 31479;
inline constexpr std::size_t kGirlTicketsOffset = 31480;
inline constexpr std::size_t kGirlWatercraftOwnedOffset = 31488;
inline constexpr std::size_t kVacationTimeSlotOffset = 38951;
inline constexpr std::size_t kVacationShadowTimeSlotOffset = 38952;
inline constexpr std::size_t kVacationActiveCharOffset = 38953;
inline constexpr std::size_t kVacationLastGirlOffset = 38954;
inline constexpr std::size_t kScriptedEventFlagsOffset = 38958;
inline constexpr int kScriptedEventCount = 9;
inline constexpr std::size_t kCasinoTableLimitsOffset = 39010;
inline constexpr std::size_t kEquippedWatercraftOffset = 39035;

inline constexpr int kVacationDayMin = 1;
inline constexpr int kVacationDayMax = 14;
inline constexpr int kTimeOfDayCount = 4;
inline constexpr int kVacationTimeSlotMax = 55;
inline constexpr std::uint8_t kPartnerNone = 254;
inline constexpr std::uint8_t kLocationNikiBeach = 0;
inline constexpr std::uint8_t kLocationTranquilBeach = 1;
inline constexpr std::uint8_t kLocationBrilliantJungle = 2;
inline constexpr std::uint8_t kLocationBassIsland = 3;
inline constexpr std::uint8_t kLocationNikiMarina = 4;
inline constexpr std::uint8_t kLocationPool = 5;
inline constexpr std::uint8_t kLocationHotel = 11;
inline constexpr std::uint8_t kLocationNone = 14;
inline constexpr std::uint8_t kHotelUnset = 0;
inline constexpr std::uint8_t kHotelMin = 1;
inline constexpr std::uint8_t kHotelMax = 3;
inline constexpr std::uint32_t kCasinoMinMoney = 10000;

inline constexpr std::uint8_t kMinigameTicketButtBattle = 0x01;
inline constexpr std::uint8_t kMinigameTicketTugOfWar = 0x02;
inline constexpr std::uint8_t kMinigameTicketBeachFlags = 0x04;
inline constexpr std::uint8_t kMinigameTicketWaterSlide = 0x08;
inline constexpr std::uint8_t kMinigameTicketAllMask = 0x0F;
inline constexpr std::uint8_t kSwimsuitCompleteBit = 0x10;

inline constexpr int kActiveCharToGirlTableSize = 25;
inline constexpr std::uint8_t kActiveCharToGirlTable[kActiveCharToGirlTableSize] = {
    0, 0, 0, 0, 0, 1, 0, 2, 0, 0, 8, 0, 3, 4, 0, 6, 0, 0, 0, 0, 7, 5, 0, 0, 0};
inline constexpr std::uint8_t kGirlToActiveCharId[kGirlCount] = {
    1, 5, 7, 12, 13, 21, 15, 20, 10};
inline constexpr std::int8_t kScriptedEventSlots[kScriptedEventCount] = {
    0, 0, 0, 0, 0, 1, 2, 3, 0};
inline constexpr const char* kTimeOfDayNames[kTimeOfDayCount] = {
    "Morning", "Noon", "Evening", "Night"};

enum class MinigamePreset : int {
  kTugOfWar = 0,
  kButtBattle = 1,
  kPoolHopping = 2,
  kWaterSlide = 3,
  kBeachFlags = 4,
  kBeachVolleyball = 5,
  kMarineRace = 6,
  kCasino = 7,
};

inline constexpr int kMinigamePresetCount = 8;

struct VacationState {
  bool active = false;
  int time_slot = -1;
  int day = 0;
  int time_of_day = 0;
  int player_girl = -1;
  int partner_girl = -1;
  int hotel_id = 0;
  std::uint8_t minigame_tickets[kGirlCount] = {};
};

int ItemCategory(std::uint16_t id);
bool IsNormalItem(std::uint16_t id);
std::string ItemName(std::uint16_t id);
std::string StateName(std::uint8_t state);
std::vector<std::uint16_t> PickerItems(int category);
std::vector<std::uint16_t> CollectionIds(int category);
int NextCollectionStatus(int status, int delta);
std::size_t SlotOffset(int girl, int slot);
std::size_t CollectionByte(std::uint16_t id, int girl);
std::size_t GirlLocationOffset(int girl);
std::size_t GirlPartnerOffset(int girl);
std::size_t GirlHotelOffset(int girl);
std::size_t GirlTicketsOffset(int girl);
int ActiveCharIdToGirl(std::uint8_t char_id);
std::uint8_t GirlToActiveCharId(int girl);
const char* TimeOfDayName(int time_of_day);
const char* MinigamePresetName(MinigamePreset preset);
const char* MinigamePresetLocationHint(MinigamePreset preset);

std::filesystem::path FindRecompSaveFile(const std::filesystem::path& root);
bool BackupSaveToFolder(const std::filesystem::path& root,
                        const std::filesystem::path& destination_dir,
                        std::filesystem::path& created_path,
                        std::string& error);

class SaveDocument {
 public:
  std::filesystem::path file;
  bool recomp_save = false;
  std::vector<std::uint8_t> original;
  std::vector<std::uint8_t> data;

  bool IsOpen() const { return data.size() == kSaveSize; }
  bool IsDirty() const { return IsOpen() && data != original; }

  void Reset();
  void Discard();

  std::uint8_t U8(std::size_t at) const;
  std::uint16_t U16(std::size_t at) const;
  std::uint32_t U32(std::size_t at) const;
  void SetU8(std::size_t at, std::uint8_t v);
  void SetU16(std::size_t at, std::uint16_t v);
  void SetU32(std::size_t at, std::uint32_t v);

  bool Load(const std::filesystem::path& path, bool is_recomp, std::string& error);
  bool SaveAtomic(std::string& error);

  std::string ProfileName() const;
  std::uint32_t PlayTimeMs() const;
  void SetPlayTimeHms(std::uint32_t hours, std::uint32_t minutes, std::uint32_t seconds);
  std::uint32_t Money(int girl) const;
  void SetMoney(int girl, std::uint32_t value);

  std::uint8_t MinigameTickets(int girl) const;
  bool HasMinigameTicket(int girl, std::uint8_t mask) const;
  void SetMinigameTickets(int girl, std::uint8_t bits);
  void SetMinigameTicketBit(int girl, std::uint8_t bit, bool enabled);
  void UnlockAllMinigameTickets();

  std::uint8_t GirlLocation(int girl) const;
  void SetGirlLocation(int girl, std::uint8_t location);
  int GirlPartner(int girl) const;
  void SetSymmetricPartner(int girl_a, int girl_b);
  std::uint8_t GirlHotel(int girl) const;
  void SetGirlHotel(int girl, std::uint8_t hotel_id);

  VacationState InspectVacation() const;
  bool SetVacationDayTime(int day, int time_of_day, std::string& error);
  bool PrepareMinigame(MinigamePreset preset, std::string& summary, std::string& error);

  void ClearSlot(int girl, int slot);
  int OrderBase(int girl) const;
  static bool OrderValid(int base, std::uint8_t order);
  std::uint8_t FreeOrder(int girl, int except_slot) const;
  int FirstFreeSlot(int girl) const;
  bool InventoryNeedsRepair(int girl) const;
  int RepairInventory(int girl);
  void SetSlotItem(int girl, int slot, std::uint16_t id);
  void SetSlotState(int girl, int slot, std::uint8_t state);

  int CollectionStatus(std::uint16_t id, int girl) const;
  void SetCollectionStatus(std::uint16_t id, int girl, int status);
};

void UnlockAllMinigameTickets(SaveDocument& save);
VacationState InspectVacation(const SaveDocument& save);
bool SetVacationDayTime(SaveDocument& save, int day, int time_of_day,
                        std::string* error_out = nullptr);
bool PrepareMinigame(SaveDocument& save, MinigamePreset preset,
                     std::string* summary_out = nullptr, std::string* error_out = nullptr);

}
