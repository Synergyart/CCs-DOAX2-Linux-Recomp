#pragma once

#include <array>
#include <cstdint>
#include <filesystem>
#include <optional>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

namespace doax2 {

struct AfsPartitionInfo {
  uint8_t ptid;
  std::string_view archive_name;
  uint32_t entry_count;
  uint32_t default_slab_bytes;
  bool paired_tpr_cat;
  bool paired_xwb_xsb;
};

inline constexpr std::array<AfsPartitionInfo, 11> kAfsPartitions = {{
    {0, "spr.afs", 354, 18284544, false, false},
    {1, "avt.afs", 316, 2097152, false, false},
    {2, "stg.afs", 62, 39845888, false, false},
    {3, "boat.afs", 72, 15204352, false, false},
    {4, "chr.afs", 88, 15728640, true, false},
    {5, "itm.afs", 964, 2097152, true, false},
    {6, "cmn.afs", 1, 1048576, false, false},
    {7, "mot.afs", 756, 5242880, false, false},
    {8, "snd.afs", 651, 0, false, true},
    {9, "werone.afs", 336, 8388608, true, false},
    {10, "wertwo.afs", 344, 8388608, true, false},
}};

struct AfsEntryId {
  uint8_t ptid = 0;
  uint16_t fid = 0;
  bool operator==(const AfsEntryId&) const = default;
};

struct AfsCatalogRow {
  uint8_t ptid = 0;
  uint16_t fid = 0;
  std::string rel_path;
  std::string basename;
};

struct AfsAliasEntry {
  uint8_t ptid = 0;
  uint16_t target_fid = 0;
  uint16_t source_fid = 0;
};

struct AfsExtractResult {
  uint64_t bytes_written = 0;
  std::filesystem::path output_path;
};

const AfsPartitionInfo* FindAfsPartitionByName(std::string_view name);
const AfsPartitionInfo* FindAfsPartitionById(uint8_t ptid);
uint32_t GetAfsEntrySlabBudget(uint8_t ptid, uint16_t fid);
std::optional<AfsEntryId> GetPairedAfsEntry(uint8_t ptid, uint16_t fid);

class AfsCatalog {
 public:
  bool LoadFromGuestMemory(const uint8_t* guest_base);
  bool LoadFromTsv(const std::filesystem::path& tsv_path);
  bool SaveToTsvAtomic(const std::filesystem::path& tsv_path) const;
  std::optional<AfsEntryId> ResolveEntry(std::string_view archive_or_stem,
                                         std::string_view entry_spec) const;
  std::optional<std::string_view> LookupPath(uint8_t ptid, uint16_t fid) const;
  size_t size() const { return rows_.size(); }
  const std::vector<AfsCatalogRow>& rows() const { return rows_; }

 private:
  void RebuildIndex();
  std::vector<AfsCatalogRow> rows_;
  std::unordered_map<uint32_t, size_t> by_id_;
  std::unordered_map<std::string, AfsEntryId> by_rel_path_;
  std::unordered_map<std::string, AfsEntryId> by_archive_basename_;
};

std::optional<AfsAliasEntry> ParseAfsAliasPair(const AfsCatalog& catalog,
                                               std::string_view lhs_spec,
                                               std::string_view rhs_spec,
                                               std::string& error);

bool ExtractVanillaAfsEntry(const std::filesystem::path& game_data_root,
                            uint8_t ptid,
                            uint16_t fid,
                            const std::filesystem::path& output_path,
                            AfsExtractResult& out_result,
                            std::string& error);

}
