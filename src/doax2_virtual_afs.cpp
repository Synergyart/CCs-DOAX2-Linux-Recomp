#include "doax2_virtual_afs.h"

#include <algorithm>
#include <array>
#include <cstring>
#include <fstream>
#include <limits>
#include <unordered_map>

#include "doax2_afs_catalog.h"

namespace doax2 {

namespace {

uint64_t AlignUp2048(uint64_t v) {
  return (v + (kAfsSectorSize - 1)) & ~(kAfsSectorSize - 1);
}

uint32_t ReadLe32(const uint8_t* src) {
  return static_cast<uint32_t>(src[0]) |
         (static_cast<uint32_t>(src[1]) << 8) |
         (static_cast<uint32_t>(src[2]) << 16) |
         (static_cast<uint32_t>(src[3]) << 24);
}

void WriteLe32(uint8_t* dst, uint32_t v) {
  dst[0] = static_cast<uint8_t>(v & 0xFFu);
  dst[1] = static_cast<uint8_t>((v >> 8) & 0xFFu);
  dst[2] = static_cast<uint8_t>((v >> 16) & 0xFFu);
  dst[3] = static_cast<uint8_t>((v >> 24) & 0xFFu);
}

uint16_t ResolveAliasTarget(uint16_t orig_fid, uint32_t count,
                            const std::unordered_map<uint16_t, uint16_t>& aliases,
                            bool& out_cycle) {
  out_cycle = false;
  std::array<uint16_t, 9> visited{};
  size_t visited_count = 0;
  visited[visited_count++] = orig_fid;

  uint16_t current = orig_fid;
  for (int depth = 0; depth < 8; ++depth) {
    auto alias_it = aliases.find(current);
    if (alias_it == aliases.end() || alias_it->second >= count) {
      return current;
    }
    const uint16_t next_fid = alias_it->second;
    const auto visited_end = visited.begin() + static_cast<std::ptrdiff_t>(visited_count);
    if (std::find(visited.begin(), visited_end, next_fid) != visited_end) {
      out_cycle = true;
      return orig_fid;
    }
    current = next_fid;
    visited[visited_count++] = current;
  }
  return current;
}

}

bool ParseBaseAfsToc(const std::filesystem::path& base_afs_path, std::vector<AfsBaseEntry>& out_entries,
                     std::vector<uint8_t>& out_footer, uint32_t& out_first_offset) {
  out_entries.clear();
  out_footer.clear();
  out_first_offset = 0;

  std::error_code ec;
  const uint64_t file_size = std::filesystem::file_size(base_afs_path, ec);
  if (ec || file_size < 16) {
    return false;
  }

  std::ifstream in(base_afs_path, std::ios::binary);
  if (!in) {
    return false;
  }

  uint8_t hdr[8]{};
  in.read(reinterpret_cast<char*>(hdr), 8);
  if (!in || std::memcmp(hdr, "AFS\0", 4) != 0) {
    return false;
  }

  const uint32_t count = ReadLe32(hdr + 4);
  if (count == 0 || count > 65536u) {
    return false;
  }

  const uint64_t toc_bytes = static_cast<uint64_t>(count) * 8ULL;
  if (8ULL + toc_bytes > file_size) {
    return false;
  }

  std::vector<uint8_t> toc_buf(static_cast<size_t>(toc_bytes));
  in.read(reinterpret_cast<char*>(toc_buf.data()), static_cast<std::streamsize>(toc_bytes));
  if (!in) {
    return false;
  }

  out_entries.resize(count);
  for (uint32_t i = 0; i < count; ++i) {
    const uint32_t off = ReadLe32(toc_buf.data() + i * 8);
    const uint32_t sz = ReadLe32(toc_buf.data() + i * 8 + 4);
    if (static_cast<uint64_t>(off) > file_size ||
        static_cast<uint64_t>(sz) > file_size - static_cast<uint64_t>(off)) {
      out_entries.clear();
      return false;
    }
    out_entries[i] = {off, sz};
  }

  const uint64_t min_header = AlignUp2048(8ULL + (static_cast<uint64_t>(count) + 1ULL) * 8ULL);
  if (out_entries[0].offset > 0) {
    out_first_offset = out_entries[0].offset;
  } else {
    out_first_offset = static_cast<uint32_t>(min_header);
  }

  auto try_read_footer_desc = [&](uint64_t desc_offset, uint32_t& f_off, uint32_t& f_sz) -> bool {
    if (desc_offset + 8ULL > file_size) {
      return false;
    }
    uint8_t desc[8]{};
    in.seekg(static_cast<std::streamoff>(desc_offset));
    in.read(reinterpret_cast<char*>(desc), 8);
    if (!in) {
      return false;
    }
    const uint32_t off = ReadLe32(desc);
    const uint32_t sz = ReadLe32(desc + 4);
    if (off == 0 || sz == 0) {
      return false;
    }
    if (static_cast<uint64_t>(off) > file_size ||
        static_cast<uint64_t>(sz) > file_size - static_cast<uint64_t>(off)) {
      return false;
    }
    f_off = off;
    f_sz = sz;
    return true;
  };

  uint32_t footer_off = 0;
  uint32_t footer_sz = 0;
  const uint64_t primary_desc = 8ULL + toc_bytes;
  bool has_footer = try_read_footer_desc(primary_desc, footer_off, footer_sz);
  if (!has_footer && out_first_offset >= 16u) {
    const uint64_t fallback_desc = static_cast<uint64_t>(out_first_offset) - 8ULL;
    if (fallback_desc > primary_desc) {
      has_footer = try_read_footer_desc(fallback_desc, footer_off, footer_sz);
    }
  }

  if (has_footer) {
    out_footer.resize(footer_sz);
    in.seekg(static_cast<std::streamoff>(footer_off));
    in.read(reinterpret_cast<char*>(out_footer.data()), static_cast<std::streamsize>(footer_sz));
    if (!in) {
      out_entries.clear();
      out_footer.clear();
      return false;
    }
  }

  return true;
}

bool BuildVirtualAfsPlan(uint8_t ptid, const std::vector<AfsBaseEntry>& base_entries,
                         const std::vector<uint8_t>& base_footer, uint32_t first_offset,
                         const AfsOverrideSpec& overrides, VirtualAfsPlan& out_plan,
                         std::string& out_error) {
  out_error.clear();
  out_plan = {};

  if (base_entries.empty() || base_entries.size() > 65536u) {
    out_error = "invalid base entry count";
    return false;
  }

  const uint32_t count = static_cast<uint32_t>(base_entries.size());
  const uint64_t min_header = AlignUp2048(8ULL + (static_cast<uint64_t>(count) + 1ULL) * 8ULL);
  const uint64_t header_size = std::max<uint64_t>(AlignUp2048(first_offset), min_header);
  if (header_size > std::numeric_limits<uint32_t>::max()) {
    out_error = "header overflow";
    return false;
  }

  out_plan.ptid = ptid;
  out_plan.entry_count = count;
  out_plan.header_bytes.assign(static_cast<size_t>(header_size), 0);
  std::memcpy(out_plan.header_bytes.data(), "AFS\0", 4);
  WriteLe32(out_plan.header_bytes.data() + 4, count);
  out_plan.footer_bytes = base_footer;

  out_plan.pieces.reserve(static_cast<size_t>(count) * 2 + 4);
  out_plan.pieces.push_back({0, header_size, VirtualAfsPiece::Kind::kHeader, 0, 0});

  std::unordered_map<std::string, uint32_t> mod_file_index_by_path;
  uint64_t cursor = header_size;

  for (uint32_t i = 0; i < count; ++i) {
    const uint16_t orig_fid = static_cast<uint16_t>(i);
    uint16_t resolved_fid = orig_fid;
    bool is_overridden = false;

    auto mod_it = overrides.file_overrides.find(orig_fid);
    if (mod_it != overrides.file_overrides.end()) {
      is_overridden = true;
    } else {
      bool cycle_detected = false;
      resolved_fid = ResolveAliasTarget(orig_fid, count, overrides.aliases, cycle_detected);
      if (cycle_detected) {
        out_plan.warnings.push_back({orig_fid, 0, 0, "cyclic afs alias ignored"});
      } else if (resolved_fid != orig_fid) {
        is_overridden = true;
      }

      mod_it = overrides.file_overrides.find(resolved_fid);
      if (mod_it != overrides.file_overrides.end()) {
        is_overridden = true;
      }
    }

    uint64_t entry_size = 0;
    if (mod_it != overrides.file_overrides.end()) {
      std::error_code ec;
      const auto fsz = std::filesystem::file_size(mod_it->second, ec);
      if (ec || fsz > std::numeric_limits<uint32_t>::max()) {
        out_error = "invalid mod file size";
        return false;
      }
      entry_size = fsz;

      auto [idx_it, inserted] = mod_file_index_by_path.try_emplace(
          mod_it->second.string(), static_cast<uint32_t>(out_plan.mod_files.size()));
      if (inserted) {
        out_plan.mod_files.push_back(mod_it->second);
      }
      const uint32_t mod_idx = idx_it->second;

      if (entry_size > 0) {
        out_plan.pieces.push_back(
            {cursor, cursor + entry_size, VirtualAfsPiece::Kind::kModFile, 0, mod_idx});
      }
    } else {
      entry_size = base_entries[resolved_fid].size;
      if (entry_size > 0) {
        out_plan.pieces.push_back({cursor, cursor + entry_size, VirtualAfsPiece::Kind::kBaseFile,
                                   base_entries[resolved_fid].offset, 0});
      }
    }

    if (cursor > std::numeric_limits<uint32_t>::max()) {
      out_error = "virtual afs exceeds 4gb 32-bit offset limit";
      return false;
    }
    WriteLe32(out_plan.header_bytes.data() + 8 + i * 8, static_cast<uint32_t>(cursor));
    WriteLe32(out_plan.header_bytes.data() + 12 + i * 8, static_cast<uint32_t>(entry_size));

    if (is_overridden) {
      const uint32_t slab = GetAfsEntrySlabBudget(ptid, orig_fid);
      if (slab > 0 && entry_size > slab) {
        out_plan.warnings.push_back({orig_fid, entry_size, slab, "exceeds fixed guest slab"});
      }
    }

    const uint64_t next_cursor = AlignUp2048(cursor + entry_size);
    if (next_cursor > cursor + entry_size) {
      out_plan.pieces.push_back(
          {cursor + entry_size, next_cursor, VirtualAfsPiece::Kind::kZeroPad, 0, 0});
    }
    cursor = next_cursor;
  }

  if (!out_plan.footer_bytes.empty()) {
    if (cursor > std::numeric_limits<uint32_t>::max() ||
        out_plan.footer_bytes.size() > std::numeric_limits<uint32_t>::max()) {
      out_error = "virtual afs footer exceeds 4gb limit";
      return false;
    }
    WriteLe32(out_plan.header_bytes.data() + 8 + count * 8, static_cast<uint32_t>(cursor));
    WriteLe32(out_plan.header_bytes.data() + 12 + count * 8,
              static_cast<uint32_t>(out_plan.footer_bytes.size()));
    out_plan.pieces.push_back(
        {cursor, cursor + out_plan.footer_bytes.size(), VirtualAfsPiece::Kind::kFooter, 0, 0});
    const uint64_t end_aligned = AlignUp2048(cursor + out_plan.footer_bytes.size());
    if (end_aligned > cursor + out_plan.footer_bytes.size()) {
      out_plan.pieces.push_back(
          {cursor + out_plan.footer_bytes.size(), end_aligned, VirtualAfsPiece::Kind::kZeroPad, 0, 0});
    }
    cursor = end_aligned;
  }

  out_plan.total_size = cursor;
  return true;
}

bool ReadVirtualAfsRange(const VirtualAfsPlan& plan, uint64_t byte_offset, std::span<uint8_t> buffer,
                         const BackingReadFn& read_backing, size_t* out_bytes_read) {
  if (out_bytes_read) {
    *out_bytes_read = 0;
  }
  if (byte_offset >= plan.total_size || buffer.empty()) {
    return byte_offset <= plan.total_size;
  }

  const size_t to_read =
      static_cast<size_t>(std::min<uint64_t>(buffer.size(), plan.total_size - byte_offset));
  size_t done = 0;
  while (done < to_read) {
    const uint64_t pos = byte_offset + done;
    auto it = std::upper_bound(
        plan.pieces.begin(), plan.pieces.end(), pos,
        [](uint64_t p, const VirtualAfsPiece& piece) { return p < piece.virtual_end; });
    if (it == plan.pieces.end() || pos < it->virtual_start) {
      return false;
    }
    const size_t chunk =
        static_cast<size_t>(std::min<uint64_t>(to_read - done, it->virtual_end - pos));
    const uint64_t rel = pos - it->virtual_start;
    auto dst = buffer.subspan(done, chunk);
    switch (it->kind) {
      case VirtualAfsPiece::Kind::kHeader:
        std::memcpy(dst.data(), plan.header_bytes.data() + rel, chunk);
        break;
      case VirtualAfsPiece::Kind::kFooter:
        std::memcpy(dst.data(), plan.footer_bytes.data() + rel, chunk);
        break;
      case VirtualAfsPiece::Kind::kZeroPad:
        std::memset(dst.data(), 0, chunk);
        break;
      case VirtualAfsPiece::Kind::kBaseFile:
        if (!read_backing || !read_backing(false, 0, it->source_offset + rel, dst)) {
          return false;
        }
        break;
      case VirtualAfsPiece::Kind::kModFile:
        if (!read_backing || !read_backing(true, it->mod_file_index, rel, dst)) {
          return false;
        }
        break;
    }
    done += chunk;
  }

  if (out_bytes_read) {
    *out_bytes_read = done;
  }
  return true;
}

}
