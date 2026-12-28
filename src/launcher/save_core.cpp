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

}
