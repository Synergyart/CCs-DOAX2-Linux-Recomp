#include "doax2_afs_catalog.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <cctype>
#include <cerrno>
#include <charconv>
#include <cstring>
#include <fcntl.h>
#include <fstream>
#include <unistd.h>

namespace doax2 {

namespace {

std::atomic<uint64_t> g_atomic_tmp_counter{0};

uint32_t ReadBe32(const uint8_t* p) {
  return (static_cast<uint32_t>(p[0]) << 24) |
         (static_cast<uint32_t>(p[1]) << 16) |
         (static_cast<uint32_t>(p[2]) << 8) |
         static_cast<uint32_t>(p[3]);
}

uint32_t ReadLe32(const uint8_t* p) {
  return static_cast<uint32_t>(p[0]) |
         (static_cast<uint32_t>(p[1]) << 8) |
         (static_cast<uint32_t>(p[2]) << 16) |
         (static_cast<uint32_t>(p[3]) << 24);
}

std::string AsciiLower(std::string_view s) {
  std::string out;
  out.reserve(s.size());
  for (unsigned char c : s) {
    out.push_back(static_cast<char>(std::tolower(c)));
  }
  return out;
}

std::string_view TrimAscii(std::string_view s) {
  while (!s.empty() && std::isspace(static_cast<unsigned char>(s.front()))) {
    s.remove_prefix(1);
  }
  while (!s.empty() && std::isspace(static_cast<unsigned char>(s.back()))) {
    s.remove_suffix(1);
  }
  return s;
}

bool AsciiEqualIgnoreCase(std::string_view a, std::string_view b) {
  if (a.size() != b.size()) {
    return false;
  }
  for (size_t i = 0; i < a.size(); ++i) {
    if (std::tolower(static_cast<unsigned char>(a[i])) !=
        std::tolower(static_cast<unsigned char>(b[i]))) {
      return false;
    }
  }
  return true;
}

std::string NormalizeRelPath(std::string_view raw) {
  std::string rel(raw);
  for (char& c : rel) {
    if (c == '\\') {
      c = '/';
    }
  }
  if (rel.size() >= 3 && (rel[0] == 'D' || rel[0] == 'd') && rel[1] == ':' && rel[2] == '/') {
    rel.erase(0, 3);
  }
  while (!rel.empty() && rel.front() == '/') {
    rel.erase(0, 1);
  }
  return rel;
}

std::string ExtractBasename(std::string_view rel) {
  const size_t slash = rel.find_last_of('/');
  if (slash == std::string_view::npos) {
    return std::string(rel);
  }
  return std::string(rel.substr(slash + 1));
}

uint32_t PackEntryKey(uint8_t ptid, uint16_t fid) {
  return (static_cast<uint32_t>(ptid) << 16) | static_cast<uint32_t>(fid);
}

std::string MakeArchiveBasenameKey(uint8_t ptid, std::string_view lower_base) {
  std::string key = std::to_string(ptid);
  key.push_back(':');
  key.append(lower_base);
  return key;
}

std::filesystem::path FindCaseInsensitiveFile(const std::filesystem::path& dir,
                                              std::string_view filename) {
  std::error_code ec;
  const auto exact = dir / filename;
  if (std::filesystem::is_regular_file(exact, ec)) {
    return exact;
  }
  for (const auto& entry : std::filesystem::directory_iterator(dir, ec)) {
    if (!entry.is_regular_file(ec)) {
      continue;
    }
    if (AsciiEqualIgnoreCase(entry.path().filename().string(), filename)) {
      return entry.path();
    }
  }
  return {};
}

bool WriteAllFd(int fd, const char* data, size_t len) {
  size_t written = 0;
  while (written < len) {
    const ssize_t n = ::write(fd, data + written, len - written);
    if (n < 0) {
      if (errno == EINTR) {
        continue;
      }
      return false;
    }
    written += static_cast<size_t>(n);
  }
  return true;
}

int OpenUniqueTempFile(const std::filesystem::path& target, std::filesystem::path& out_tmp) {
  const pid_t pid = ::getpid();
  for (int attempt = 0; attempt < 64; ++attempt) {
    const uint64_t seq = g_atomic_tmp_counter.fetch_add(1, std::memory_order_relaxed);
    std::filesystem::path candidate = target;
    candidate += ".tmp." + std::to_string(static_cast<long long>(pid)) + "." + std::to_string(seq);
    const int fd = ::open(candidate.c_str(), O_WRONLY | O_CREAT | O_EXCL | O_NOFOLLOW, 0644);
    if (fd >= 0) {
      out_tmp = std::move(candidate);
      return fd;
    }
    if (errno != EEXIST) {
      return -1;
    }
  }
  return -1;
}

}

const AfsPartitionInfo* FindAfsPartitionByName(std::string_view name) {
  const std::string_view trimmed = TrimAscii(name);
  if (trimmed.empty()) {
    return nullptr;
  }
  for (const auto& part : kAfsPartitions) {
    if (AsciiEqualIgnoreCase(trimmed, part.archive_name)) {
      return &part;
    }
    const std::string_view stem = part.archive_name.substr(0, part.archive_name.size() - 4);
    if (AsciiEqualIgnoreCase(trimmed, stem)) {
      return &part;
    }
  }
  return nullptr;
}

const AfsPartitionInfo* FindAfsPartitionById(uint8_t ptid) {
  if (ptid < kAfsPartitions.size()) {
    return &kAfsPartitions[ptid];
  }
  return nullptr;
}

uint32_t GetAfsEntrySlabBudget(uint8_t ptid, uint16_t fid) {
  const AfsPartitionInfo* part = FindAfsPartitionById(ptid);
  if (!part || fid >= part->entry_count) {
    return 0;
  }
  switch (ptid) {
    case 0:
      if (fid == 0 || fid == 1) {
        return 18284544u;
      }
      if (fid == 2) {
        return 106496u;
      }
      if (fid == 3 || fid == 4) {
        return 2396160u;
      }
      return 0u;
    case 2:
      if (fid == 0) {
        return 37748736u;
      }
      if (fid == 15) {
        return 0u;
      }
      return 39845888u;
    case 4:
      if (fid >= 84) {
        return 0u;
      }
      return (fid & 1u) == 0 ? 15728640u : 65536u;
    case 5:
      return (fid & 1u) == 0 ? 2097152u : 65536u;
    case 8:
      return 0u;
    case 9:
    case 10:
      return (fid & 1u) == 0 ? 8388608u : 1048576u;
    default:
      return part->default_slab_bytes;
  }
}

std::optional<AfsEntryId> GetPairedAfsEntry(uint8_t ptid, uint16_t fid) {
  const AfsPartitionInfo* part = FindAfsPartitionById(ptid);
  if (!part || fid >= part->entry_count) {
    return std::nullopt;
  }
  if (part->paired_tpr_cat) {
    if (ptid == 4 && fid >= 84) {
      return std::nullopt;
    }
    const uint16_t partner = static_cast<uint16_t>(fid ^ 1u);
    if (partner < part->entry_count) {
      return AfsEntryId{ptid, partner};
    }
    return std::nullopt;
  }
  if (part->paired_xwb_xsb) {
    if (fid == 0) {
      return AfsEntryId{ptid, 1};
    }
    if (fid == 1) {
      return AfsEntryId{ptid, 0};
    }
    if (fid < 5) {
      return std::nullopt;
    }
    const uint16_t partner = (fid & 1u) != 0 ? static_cast<uint16_t>(fid + 1u)
                                             : static_cast<uint16_t>(fid - 1u);
    if (partner < part->entry_count) {
      return AfsEntryId{ptid, partner};
    }
  }
  return std::nullopt;
}

bool AfsCatalog::LoadFromGuestMemory(const uint8_t* guest_base) {
  if (!guest_base) {
    return false;
  }
  constexpr uint32_t kIdTableVa = 0x82B855D8u;
  constexpr uint32_t kPathTableVa = 0x82B32EB0u;
  constexpr uint32_t kImageMinVa = 0x82000000u;
  constexpr uint32_t kImageMaxVa = 0x83E88000u;
  constexpr size_t kTotalEntries = 3944;

  std::vector<AfsCatalogRow> parsed;
  parsed.reserve(kTotalEntries);

  for (size_t i = 0; i < kTotalEntries; ++i) {
    const uint32_t id_word = ReadBe32(guest_base + kIdTableVa + i * 4);
    const uint8_t ptid = static_cast<uint8_t>(id_word >> 24);
    const uint16_t fid = static_cast<uint16_t>(id_word & 0xFFFFu);
    const AfsPartitionInfo* part = FindAfsPartitionById(ptid);
    if (!part || fid >= part->entry_count) {
      return false;
    }

    const uint32_t str_va = ReadBe32(guest_base + kPathTableVa + i * 4);
    if (str_va < kImageMinVa || str_va >= kImageMaxVa - 4) {
      return false;
    }
    const char* raw_ptr = reinterpret_cast<const char*>(guest_base + str_va);
    const size_t max_len = std::min<size_t>(255, kImageMaxVa - str_va);
    const size_t len = strnlen(raw_ptr, max_len);
    std::string rel = NormalizeRelPath(std::string_view(raw_ptr, len));
    std::string base = ExtractBasename(rel);
    parsed.push_back({ptid, fid, std::move(rel), std::move(base)});
  }

  rows_ = std::move(parsed);
  RebuildIndex();
  return true;
}

bool AfsCatalog::LoadFromTsv(const std::filesystem::path& tsv_path) {
  std::ifstream in(tsv_path);
  if (!in) {
    return false;
  }

  std::vector<AfsCatalogRow> parsed;
  std::string line;
  while (std::getline(in, line)) {
    if (!line.empty() && line.back() == '\r') {
      line.pop_back();
    }
    if (line.empty()) {
      continue;
    }
    const size_t tab1 = line.find('\t');
    if (tab1 == std::string::npos) {
      return false;
    }
    const size_t tab2 = line.find('\t', tab1 + 1);
    if (tab2 == std::string::npos) {
      return false;
    }

    uint32_t ptid_val = 0;
    uint32_t fid_val = 0;
    const auto r1 = std::from_chars(line.data(), line.data() + tab1, ptid_val);
    const auto r2 = std::from_chars(line.data() + tab1 + 1, line.data() + tab2, fid_val);
    if (r1.ec != std::errc{} || r1.ptr != line.data() + tab1 ||
        r2.ec != std::errc{} || r2.ptr != line.data() + tab2) {
      return false;
    }
    if (ptid_val >= kAfsPartitions.size() || fid_val >= kAfsPartitions[ptid_val].entry_count) {
      return false;
    }

    std::string rel = NormalizeRelPath(std::string_view(line).substr(tab2 + 1));
    if (rel.empty()) {
      return false;
    }
    std::string base = ExtractBasename(rel);
    parsed.push_back({static_cast<uint8_t>(ptid_val), static_cast<uint16_t>(fid_val),
                      std::move(rel), std::move(base)});
  }

  if (parsed.empty()) {
    return false;
  }

  rows_ = std::move(parsed);
  RebuildIndex();
  return true;
}

bool AfsCatalog::SaveToTsvAtomic(const std::filesystem::path& tsv_path) const {
  std::error_code ec;
  if (tsv_path.has_parent_path()) {
    std::filesystem::create_directories(tsv_path.parent_path(), ec);
    if (ec) {
      return false;
    }
  }

  std::string content;
  content.reserve(rows_.size() * 48);
  for (const auto& row : rows_) {
    content.append(std::to_string(row.ptid));
    content.push_back('\t');
    content.append(std::to_string(row.fid));
    content.push_back('\t');
    content.append(row.rel_path);
    content.push_back('\n');
  }

  std::filesystem::path tmp_path;
  const int fd = OpenUniqueTempFile(tsv_path, tmp_path);
  if (fd < 0) {
    return false;
  }

  const bool wrote = WriteAllFd(fd, content.data(), content.size());
  const bool synced = wrote && (::fsync(fd) == 0);
  const bool closed = (::close(fd) == 0);
  if (!synced || !closed) {
    std::filesystem::remove(tmp_path, ec);
    return false;
  }

  std::filesystem::rename(tmp_path, tsv_path, ec);
  if (ec) {
    std::filesystem::remove(tmp_path, ec);
    return false;
  }
  return true;
}

void AfsCatalog::RebuildIndex() {
  by_id_.clear();
  by_rel_path_.clear();
  by_archive_basename_.clear();

  by_id_.reserve(rows_.size());
  by_rel_path_.reserve(rows_.size());
  by_archive_basename_.reserve(rows_.size());

  for (size_t i = 0; i < rows_.size(); ++i) {
    const auto& row = rows_[i];
    const AfsEntryId id{row.ptid, row.fid};
    by_id_[PackEntryKey(row.ptid, row.fid)] = i;
    by_rel_path_[AsciiLower(row.rel_path)] = id;
    by_archive_basename_[MakeArchiveBasenameKey(row.ptid, AsciiLower(row.basename))] = id;
  }
}

std::optional<AfsEntryId> AfsCatalog::ResolveEntry(std::string_view archive_or_stem,
                                                   std::string_view entry_spec) const {
  const AfsPartitionInfo* part = FindAfsPartitionByName(archive_or_stem);
  if (!part) {
    return std::nullopt;
  }

  const std::string_view trimmed = TrimAscii(entry_spec);
  if (trimmed.empty()) {
    return std::nullopt;
  }

  const std::string normalized = NormalizeRelPath(trimmed);
  if (normalized.empty()) {
    return std::nullopt;
  }
  const std::string lower = AsciiLower(normalized);

  if (auto it = by_rel_path_.find(lower); it != by_rel_path_.end()) {
    if (it->second.ptid == part->ptid) {
      return it->second;
    }
  }

  if (lower.find('/') != std::string::npos) {
    return std::nullopt;
  }

  const std::string key = MakeArchiveBasenameKey(part->ptid, lower);
  if (auto it = by_archive_basename_.find(key); it != by_archive_basename_.end()) {
    return it->second;
  }

  std::string_view stem = lower;
  if (const size_t dot = stem.find('.'); dot != std::string_view::npos) {
    stem = stem.substr(0, dot);
  }
  if (stem.empty()) {
    return std::nullopt;
  }

  uint32_t fid_val = 0;
  const auto res = std::from_chars(stem.data(), stem.data() + stem.size(), fid_val);
  if (res.ec != std::errc{} || res.ptr != stem.data() + stem.size() ||
      fid_val >= part->entry_count) {
    return std::nullopt;
  }
  return AfsEntryId{part->ptid, static_cast<uint16_t>(fid_val)};
}

std::optional<std::string_view> AfsCatalog::LookupPath(uint8_t ptid, uint16_t fid) const {
  auto it = by_id_.find(PackEntryKey(ptid, fid));
  if (it == by_id_.end()) {
    return std::nullopt;
  }
  return std::string_view(rows_[it->second].rel_path);
}

std::optional<AfsAliasEntry> ParseAfsAliasPair(const AfsCatalog& catalog,
                                               std::string_view lhs_spec,
                                               std::string_view rhs_spec,
                                               std::string& error) {
  error.clear();
  const auto split_spec = [](std::string_view s)
      -> std::optional<std::pair<std::string_view, std::string_view>> {
    const std::string_view trimmed = TrimAscii(s);
    const size_t colon = trimmed.find(':');
    if (colon == std::string_view::npos || colon == 0 || colon + 1 >= trimmed.size()) {
      return std::nullopt;
    }
    return std::pair<std::string_view, std::string_view>{
        TrimAscii(trimmed.substr(0, colon)), TrimAscii(trimmed.substr(colon + 1))};
  };

  const auto lhs = split_spec(lhs_spec);
  const auto rhs = split_spec(rhs_spec);
  if (!lhs || !rhs) {
    error = "alias must use archive:entry syntax";
    return std::nullopt;
  }
  const auto target = catalog.ResolveEntry(lhs->first, lhs->second);
  const auto source = catalog.ResolveEntry(rhs->first, rhs->second);
  if (!target || !source) {
    error = "unknown archive or entry in alias";
    return std::nullopt;
  }
  if (target->ptid != source->ptid) {
    error = "cross-archive afs alias is not supported";
    return std::nullopt;
  }
  return AfsAliasEntry{target->ptid, target->fid, source->fid};
}

bool ExtractVanillaAfsEntry(const std::filesystem::path& game_data_root,
                            uint8_t ptid,
                            uint16_t fid,
                            const std::filesystem::path& output_path,
                            AfsExtractResult& out_result,
                            std::string& error) {
  error.clear();
  out_result = {};

  const AfsPartitionInfo* part = FindAfsPartitionById(ptid);
  if (!part || fid >= part->entry_count) {
    error = "invalid archive partition or entry id";
    return false;
  }
  const std::filesystem::path afs_path = FindCaseInsensitiveFile(game_data_root, part->archive_name);
  if (afs_path.empty()) {
    error = "base afs archive not found";
    return false;
  }

  std::error_code ec;
  const uint64_t afs_size = std::filesystem::file_size(afs_path, ec);
  if (ec || afs_size < 16) {
    error = "failed to stat base afs archive";
    return false;
  }

  std::ifstream in(afs_path, std::ios::binary);
  if (!in) {
    error = "failed to open base afs archive";
    return false;
  }

  uint8_t hdr[8]{};
  in.read(reinterpret_cast<char*>(hdr), 8);
  if (!in || std::memcmp(hdr, "AFS\0", 4) != 0) {
    error = "invalid afs header magic";
    return false;
  }
  const uint32_t count = ReadLe32(hdr + 4);
  if (fid >= count) {
    error = "entry id out of range";
    return false;
  }

  const uint64_t toc_offset = 8ULL + static_cast<uint64_t>(fid) * 8ULL;
  if (toc_offset + 8ULL > afs_size) {
    error = "afs toc exceeds archive bounds";
    return false;
  }

  uint8_t toc[8]{};
  in.seekg(static_cast<std::streamoff>(toc_offset));
  in.read(reinterpret_cast<char*>(toc), 8);
  if (!in) {
    error = "failed to read afs toc entry";
    return false;
  }
  const uint64_t entry_offset = ReadLe32(toc);
  const uint64_t entry_size = ReadLe32(toc + 4);
  if (entry_offset > afs_size || entry_size > afs_size - entry_offset) {
    error = "afs entry exceeds archive bounds";
    return false;
  }

  if (output_path.has_parent_path()) {
    std::filesystem::create_directories(output_path.parent_path(), ec);
    if (ec) {
      error = "failed to create output directory";
      return false;
    }
  }

  std::filesystem::path tmp_path;
  const int out_fd = OpenUniqueTempFile(output_path, tmp_path);
  if (out_fd < 0) {
    error = "failed to create temporary output file";
    return false;
  }

  in.seekg(static_cast<std::streamoff>(entry_offset));
  std::array<char, 65536> buf{};
  uint64_t remaining = entry_size;
  while (remaining > 0) {
    const size_t chunk = static_cast<size_t>(std::min<uint64_t>(remaining, buf.size()));
    in.read(buf.data(), static_cast<std::streamsize>(chunk));
    if (!in || static_cast<size_t>(in.gcount()) != chunk) {
      ::close(out_fd);
      std::filesystem::remove(tmp_path, ec);
      error = "failed reading afs entry payload";
      return false;
    }
    if (!WriteAllFd(out_fd, buf.data(), chunk)) {
      ::close(out_fd);
      std::filesystem::remove(tmp_path, ec);
      error = "failed writing extracted payload";
      return false;
    }
    remaining -= chunk;
  }

  const bool synced = (::fsync(out_fd) == 0);
  const bool closed = (::close(out_fd) == 0);
  if (!synced || !closed) {
    std::filesystem::remove(tmp_path, ec);
    error = "failed flushing extracted payload";
    return false;
  }

  std::filesystem::rename(tmp_path, output_path, ec);
  if (ec) {
    std::filesystem::remove(tmp_path, ec);
    error = "failed finalizing extracted file";
    return false;
  }

  out_result.bytes_written = entry_size;
  out_result.output_path = output_path;
  return true;
}

}
