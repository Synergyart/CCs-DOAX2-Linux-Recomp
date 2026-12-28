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

int ItemCategory(std::uint16_t id);
bool IsNormalItem(std::uint16_t id);
std::string ItemName(std::uint16_t id);
std::string StateName(std::uint8_t state);
std::vector<std::uint16_t> PickerItems(int category);
std::vector<std::uint16_t> CollectionIds(int category);
int NextCollectionStatus(int status, int delta);
std::size_t SlotOffset(int girl, int slot);
std::size_t CollectionByte(std::uint16_t id, int girl);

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

}
