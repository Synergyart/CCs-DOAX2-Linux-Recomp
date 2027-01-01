#pragma once

#include <cstdint>
#include <filesystem>
#include <functional>
#include <span>
#include <string>
#include <unordered_map>
#include <vector>

namespace doax2 {

inline constexpr uint64_t kAfsSectorSize = 2048;

struct AfsBaseEntry {
  uint32_t offset = 0;
  uint32_t size = 0;
};

struct AfsOverrideSpec {
  std::unordered_map<uint16_t, std::filesystem::path> file_overrides;
  std::unordered_map<uint16_t, uint16_t> aliases;
};

struct VirtualAfsPiece {
  enum class Kind : uint8_t { kHeader, kBaseFile, kModFile, kZeroPad, kFooter };
  uint64_t virtual_start = 0;
  uint64_t virtual_end = 0;
  Kind kind = Kind::kZeroPad;
  uint64_t source_offset = 0;
  uint32_t mod_file_index = 0;
};

struct VirtualAfsWarning {
  uint16_t fid = 0;
  uint64_t actual_bytes = 0;
  uint32_t slab_bytes = 0;
  std::string message;
};

struct VirtualAfsPlan {
  uint8_t ptid = 0;
  uint32_t entry_count = 0;
  uint64_t total_size = 0;
  std::vector<uint8_t> header_bytes;
  std::vector<uint8_t> footer_bytes;
  std::vector<std::filesystem::path> mod_files;
  std::vector<VirtualAfsPiece> pieces;
  std::vector<VirtualAfsWarning> warnings;
};

using BackingReadFn =
    std::function<bool(bool is_mod_file, uint32_t mod_index, uint64_t offset, std::span<uint8_t> dst)>;

bool ParseBaseAfsToc(const std::filesystem::path& base_afs_path, std::vector<AfsBaseEntry>& out_entries,
                     std::vector<uint8_t>& out_footer, uint32_t& out_first_offset);

bool BuildVirtualAfsPlan(uint8_t ptid, const std::vector<AfsBaseEntry>& base_entries,
                         const std::vector<uint8_t>& base_footer, uint32_t first_offset,
                         const AfsOverrideSpec& overrides, VirtualAfsPlan& out_plan,
                         std::string& out_error);

bool ReadVirtualAfsRange(const VirtualAfsPlan& plan, uint64_t byte_offset, std::span<uint8_t> buffer,
                         const BackingReadFn& read_backing, size_t* out_bytes_read);

}
