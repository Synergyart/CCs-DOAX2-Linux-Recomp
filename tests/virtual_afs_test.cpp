#include <algorithm>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <string>
#include <unistd.h>
#include <vector>

#include "doax2_afs_catalog.h"
#include "doax2_virtual_afs.h"

namespace {

int g_failures = 0;

void Check(bool cond, const char* msg) {
  if (!cond) {
    std::cerr << "FAIL: " << msg << '\n';
    ++g_failures;
  }
}

struct TempDirGuard {
  std::filesystem::path path;
  explicit TempDirGuard(const char* tag) {
    path = std::filesystem::temp_directory_path() /
           (std::string(tag) + "_" + std::to_string(static_cast<long long>(::getpid())));
    std::error_code ec;
    std::filesystem::remove_all(path, ec);
    std::filesystem::create_directories(path, ec);
  }
  ~TempDirGuard() {
    std::error_code ec;
    std::filesystem::remove_all(path, ec);
  }
};

uint32_t ReadLe32(const uint8_t* p) {
  return static_cast<uint32_t>(p[0]) | (static_cast<uint32_t>(p[1]) << 8) |
         (static_cast<uint32_t>(p[2]) << 16) | (static_cast<uint32_t>(p[3]) << 24);
}

void WriteLe32(uint8_t* p, uint32_t v) {
  p[0] = static_cast<uint8_t>(v & 0xFFu);
  p[1] = static_cast<uint8_t>((v >> 8) & 0xFFu);
  p[2] = static_cast<uint8_t>((v >> 16) & 0xFFu);
  p[3] = static_cast<uint8_t>((v >> 24) & 0xFFu);
}

uint64_t AlignUp2048(uint64_t v) {
  return (v + 2047ULL) & ~2047ULL;
}

std::vector<uint8_t> MakePattern(size_t size, uint8_t seed) {
  std::vector<uint8_t> data(size);
  for (size_t i = 0; i < size; ++i) {
    data[i] = static_cast<uint8_t>((seed + i * 31u) & 0xFFu);
  }
  return data;
}

bool WriteBinaryFile(const std::filesystem::path& path, const std::vector<uint8_t>& bytes) {
  std::ofstream out(path, std::ios::binary | std::ios::trunc);
  if (!out) {
    return false;
  }
  if (!bytes.empty()) {
    out.write(reinterpret_cast<const char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
  }
  return static_cast<bool>(out);
}

std::vector<uint8_t> ReadBinaryFile(const std::filesystem::path& path) {
  std::ifstream in(path, std::ios::binary | std::ios::ate);
  if (!in) {
    return {};
  }
  const auto sz = in.tellg();
  if (sz < 0) {
    return {};
  }
  std::vector<uint8_t> out(static_cast<size_t>(sz));
  in.seekg(0);
  if (sz > 0) {
    in.read(reinterpret_cast<char*>(out.data()), sz);
  }
  return out;
}

std::vector<uint8_t> BuildSyntheticAfs(const std::vector<std::vector<uint8_t>>& payloads,
                                       const std::vector<uint8_t>& footer) {
  const uint32_t count = static_cast<uint32_t>(payloads.size());
  const uint64_t header_size = AlignUp2048(8ULL + (static_cast<uint64_t>(count) + 1ULL) * 8ULL);
  uint64_t total = header_size;
  for (const auto& p : payloads) {
    total += AlignUp2048(p.size());
  }
  if (!footer.empty()) {
    total += AlignUp2048(footer.size());
  }

  std::vector<uint8_t> afs(static_cast<size_t>(total), 0);
  std::memcpy(afs.data(), "AFS\0", 4);
  WriteLe32(afs.data() + 4, count);

  uint64_t cursor = header_size;
  for (uint32_t i = 0; i < count; ++i) {
    WriteLe32(afs.data() + 8 + i * 8, static_cast<uint32_t>(cursor));
    WriteLe32(afs.data() + 12 + i * 8, static_cast<uint32_t>(payloads[i].size()));
    if (!payloads[i].empty()) {
      std::memcpy(afs.data() + cursor, payloads[i].data(), payloads[i].size());
    }
    cursor = AlignUp2048(cursor + payloads[i].size());
  }
  if (!footer.empty()) {
    WriteLe32(afs.data() + 8 + count * 8, static_cast<uint32_t>(cursor));
    WriteLe32(afs.data() + 12 + count * 8, static_cast<uint32_t>(footer.size()));
    std::memcpy(afs.data() + cursor, footer.data(), footer.size());
  }
  return afs;
}

void TestVirtualAfsLayoutAndReads(const std::filesystem::path& root) {
  const auto p0 = MakePattern(2500, 0x11);
  const auto p1 = MakePattern(300, 0x22);
  const auto p2 = MakePattern(4100, 0x33);
  const auto footer = MakePattern(3 * 48, 0x77);
  const auto base_afs = BuildSyntheticAfs({p0, p1, p2}, footer);
  const auto base_path = root / "werone.afs";
  Check(WriteBinaryFile(base_path, base_afs), "write synthetic werone.afs");

  std::vector<doax2::AfsBaseEntry> entries;
  std::vector<uint8_t> parsed_footer;
  uint32_t first_offset = 0;
  Check(doax2::ParseBaseAfsToc(base_path, entries, parsed_footer, first_offset),
        "ParseBaseAfsToc succeeds");
  Check(entries.size() == 3, "ParseBaseAfsToc entry count == 3");
  Check(first_offset == 2048, "ParseBaseAfsToc first_offset == 2048");
  Check(entries[0].size == p0.size() && entries[1].size == p1.size() && entries[2].size == p2.size(),
        "ParseBaseAfsToc entry sizes match");
  Check(parsed_footer == footer, "ParseBaseAfsToc footer matches");

  const auto mod0 = MakePattern(100, 0xA1);
  const auto mod1 = MakePattern(5000, 0xB2);
  const auto mod0_path = root / "mod0.bin";
  const auto mod1_path = root / "mod1.bin";
  Check(WriteBinaryFile(mod0_path, mod0), "write mod0");
  Check(WriteBinaryFile(mod1_path, mod1), "write mod1");

  doax2::AfsOverrideSpec spec;
  spec.file_overrides[0] = mod0_path;
  spec.file_overrides[1] = mod1_path;

  doax2::VirtualAfsPlan plan;
  std::string err;
  Check(doax2::BuildVirtualAfsPlan(9, entries, parsed_footer, first_offset, spec, plan, err),
        "BuildVirtualAfsPlan succeeds");
  Check(plan.entry_count == 3, "entry_count preserved");
  Check(plan.warnings.empty(), "no slab warning for small overrides");
  Check(std::memcmp(plan.header_bytes.data(), "AFS\0", 4) == 0, "virtual header magic");
  Check(ReadLe32(plan.header_bytes.data() + 4) == 3, "virtual header count == 3");

  uint64_t adxf_offset = AlignUp2048(ReadLe32(plan.header_bytes.data() + 8));
  for (uint32_t i = 0; i < 3; ++i) {
    const uint32_t off = ReadLe32(plan.header_bytes.data() + 8 + i * 8);
    const uint32_t sz = ReadLe32(plan.header_bytes.data() + 12 + i * 8);
    Check(off == adxf_offset, "CRI ADXF summed offset matches TOC offset");
    Check((off % doax2::kAfsSectorSize) == 0, "TOC offset is 2048-byte aligned");
    adxf_offset += AlignUp2048(sz);
  }
  const uint32_t footer_off = ReadLe32(plan.header_bytes.data() + 8 + 3 * 8);
  const uint32_t footer_sz = ReadLe32(plan.header_bytes.data() + 12 + 3 * 8);
  Check(footer_off == adxf_offset, "footer immediately follows last padded entry");
  Check(footer_sz == footer.size(), "footer size preserved");
  Check(plan.total_size == AlignUp2048(footer_off + footer_sz), "total_size is 2048B aligned");

  const std::vector<std::vector<uint8_t>> mod_data = {mod0, mod1};
  const doax2::BackingReadFn reader = [&](bool is_mod, uint32_t idx, uint64_t off,
                                          std::span<uint8_t> dst) -> bool {
    const auto& src = is_mod ? mod_data[idx] : base_afs;
    if (off + dst.size() > src.size()) {
      return false;
    }
    std::memcpy(dst.data(), src.data() + off, dst.size());
    return true;
  };

  std::vector<uint8_t> full(static_cast<size_t>(plan.total_size), 0xCD);
  size_t bytes_read = 0;
  Check(doax2::ReadVirtualAfsRange(plan, 0, full, reader, &bytes_read),
        "ReadVirtualAfsRange full image");
  Check(bytes_read == full.size(), "full image bytes_read matches total_size");

  const uint32_t off0 = ReadLe32(full.data() + 8);
  const uint32_t off1 = ReadLe32(full.data() + 16);
  const uint32_t off2 = ReadLe32(full.data() + 24);
  Check(std::memcmp(full.data() + off0, mod0.data(), mod0.size()) == 0, "entry 0 bytes match mod0");
  Check(std::all_of(full.begin() + off0 + mod0.size(), full.begin() + off1,
                    [](uint8_t b) { return b == 0; }),
        "entry 0 zero-padded tail is all zero");
  Check(std::memcmp(full.data() + off1, mod1.data(), mod1.size()) == 0, "entry 1 bytes match mod1");
  Check(std::all_of(full.begin() + off1 + mod1.size(), full.begin() + off2,
                    [](uint8_t b) { return b == 0; }),
        "entry 1 zero-padded tail is all zero");
  Check(std::memcmp(full.data() + off2, p2.data(), p2.size()) == 0, "entry 2 bytes match vanilla p2");
  Check(std::memcmp(full.data() + footer_off, footer.data(), footer.size()) == 0,
        "footer bytes match");

  const uint64_t cross_off = off0 + 50;
  const size_t cross_len = static_cast<size_t>((off1 + 300) - cross_off);
  std::vector<uint8_t> cross(cross_len, 0xEE);
  size_t cross_read = 0;
  Check(doax2::ReadVirtualAfsRange(plan, cross_off, cross, reader, &cross_read),
        "cross-piece read succeeds");
  Check(cross_read == cross_len, "cross-piece bytes_read exact");
  Check(std::memcmp(cross.data(), full.data() + cross_off, cross_len) == 0,
        "cross-piece bytes match full image");

  std::vector<uint8_t> tail(256, 0xFF);
  size_t tail_read = 0;
  Check(doax2::ReadVirtualAfsRange(plan, plan.total_size - 17, tail, reader, &tail_read),
        "EOF clamped read succeeds");
  Check(tail_read == 17, "EOF clamped read returns 17 bytes");
  Check(!doax2::ReadVirtualAfsRange(plan, plan.total_size + 1, tail, reader, &tail_read),
        "read beyond EOF fails");
}

void TestAliasAndOversizeSlabWarning(const std::filesystem::path& root) {
  const auto p0 = MakePattern(1200, 0x41);
  const auto p1 = MakePattern(900, 0x52);
  const auto p2 = MakePattern(700, 0x63);
  const auto base_afs = BuildSyntheticAfs({p0, p1, p2}, {});
  const auto base_path = root / "chr_test.afs";
  Check(WriteBinaryFile(base_path, base_afs), "write chr_test.afs");

  std::vector<doax2::AfsBaseEntry> entries;
  std::vector<uint8_t> footer;
  uint32_t first_offset = 0;
  Check(doax2::ParseBaseAfsToc(base_path, entries, footer, first_offset), "parse chr_test.afs");

  doax2::AfsOverrideSpec alias_spec;
  alias_spec.aliases[2] = 0;

  doax2::VirtualAfsPlan alias_plan;
  std::string err;
  Check(doax2::BuildVirtualAfsPlan(4, entries, footer, first_offset, alias_spec, alias_plan, err),
        "zero-copy alias plan builds");
  Check(alias_plan.mod_files.empty(), "zero-copy alias requires zero mod files");
  Check(ReadLe32(alias_plan.header_bytes.data() + 12 + 2 * 8) == p0.size(),
        "aliased fid 2 adopts fid 0 size");

  const doax2::BackingReadFn base_reader = [&](bool is_mod, uint32_t, uint64_t off,
                                               std::span<uint8_t> dst) -> bool {
    if (is_mod || off + dst.size() > base_afs.size()) {
      return false;
    }
    std::memcpy(dst.data(), base_afs.data() + off, dst.size());
    return true;
  };
  const uint32_t fid2_off = ReadLe32(alias_plan.header_bytes.data() + 8 + 2 * 8);
  std::vector<uint8_t> fid2_buf(p0.size());
  size_t got = 0;
  Check(doax2::ReadVirtualAfsRange(alias_plan, fid2_off, fid2_buf, base_reader, &got),
        "read aliased fid 2");
  Check(got == p0.size() && fid2_buf == p0, "aliased fid 2 serves fid 0 payload");

  doax2::AfsOverrideSpec cycle_spec;
  cycle_spec.aliases[0] = 1;
  cycle_spec.aliases[1] = 0;
  doax2::VirtualAfsPlan cycle_plan;
  Check(doax2::BuildVirtualAfsPlan(4, entries, footer, first_offset, cycle_spec, cycle_plan, err),
        "cyclic alias plan finishes cleanly without hanging");
  Check(ReadLe32(cycle_plan.header_bytes.data() + 12) == p0.size(),
        "cyclic alias falls back to original fid 0");

  const auto oversize_cat = MakePattern(70 * 1024, 0x99);
  const auto oversize_path = root / "oversize.cat";
  Check(WriteBinaryFile(oversize_path, oversize_cat), "write oversize .cat");

  doax2::AfsOverrideSpec oversize_spec;
  oversize_spec.file_overrides[1] = oversize_path;
  doax2::VirtualAfsPlan oversize_plan;
  Check(doax2::BuildVirtualAfsPlan(4, entries, footer, first_offset, oversize_spec, oversize_plan,
                                   err),
        "oversize slab override still builds and loads");
  Check(oversize_plan.warnings.size() == 1, "oversize slab emits exactly 1 warning");
  if (!oversize_plan.warnings.empty()) {
    Check(oversize_plan.warnings[0].fid == 1, "oversize warning fid == 1");
    Check(oversize_plan.warnings[0].slab_bytes == 65536u, "oversize warning slab == 65536");
    Check(oversize_plan.warnings[0].actual_bytes == oversize_cat.size(),
          "oversize warning actual_bytes matches");
  }
  const uint32_t over_off = ReadLe32(oversize_plan.header_bytes.data() + 8 + 1 * 8);
  const uint32_t over_sz = ReadLe32(oversize_plan.header_bytes.data() + 12 + 1 * 8);
  Check(over_sz == oversize_cat.size(), "oversize entry TOC size preserved");
  std::vector<uint8_t> over_read(oversize_cat.size());
  const doax2::BackingReadFn over_reader = [&](bool is_mod, uint32_t, uint64_t off,
                                               std::span<uint8_t> dst) -> bool {
    const auto& src = is_mod ? oversize_cat : base_afs;
    if (off + dst.size() > src.size()) {
      return false;
    }
    std::memcpy(dst.data(), src.data() + off, dst.size());
    return true;
  };
  Check(doax2::ReadVirtualAfsRange(oversize_plan, over_off, over_read, over_reader, &got) &&
            got == oversize_cat.size() && over_read == oversize_cat,
        "oversize entry payload is served in full");
}

void TestCatalogAliasesAndExtractor(const std::filesystem::path& root) {
  Check(doax2::FindAfsPartitionByName("werone") != nullptr &&
            doax2::FindAfsPartitionByName("WERONE.AFS")->ptid == 9,
        "FindAfsPartitionByName supports stem and .afs case-insensitively");
  Check(doax2::FindAfsPartitionById(4)->archive_name == "chr.afs", "FindAfsPartitionById");
  Check(doax2::GetAfsEntrySlabBudget(4, 0) == 15728640u, "chr.afs even slab");
  Check(doax2::GetAfsEntrySlabBudget(4, 1) == 65536u, "chr.afs odd slab");
  Check(doax2::GetAfsEntrySlabBudget(4, 84) == 0u, "chr.afs hand bin no tight slab");
  Check(doax2::GetAfsEntrySlabBudget(8, 0) == 0u, "snd.afs dynamic slab == 0");

  const auto chr_pair = doax2::GetPairedAfsEntry(4, 0);
  Check(chr_pair.has_value() && chr_pair->ptid == 4 && chr_pair->fid == 1, "chr 0 pairs with 1");
  Check(!doax2::GetPairedAfsEntry(4, 84).has_value(), "chr 84 unpaired");
  const auto snd0 = doax2::GetPairedAfsEntry(8, 0);
  Check(snd0.has_value() && snd0->fid == 1, "snd 0 pairs with 1");
  Check(!doax2::GetPairedAfsEntry(8, 2).has_value(), "snd 2 stream bank unpaired");
  const auto snd5 = doax2::GetPairedAfsEntry(8, 5);
  const auto snd6 = doax2::GetPairedAfsEntry(8, 6);
  Check(snd5.has_value() && snd5->fid == 6 && snd6.has_value() && snd6->fid == 5,
        "snd 5 and 6 pair cleanly");

  const auto tsv_in = root / "in_catalog.tsv";
  {
    std::ofstream out(tsv_in);
    out << "9\t0\tdat/wear/vtn_tk_e_m_c/vtn_tk_e_m_c.tpr\n";
    out << "9\t1\tdat/wear/vtn_tk_e_m_c/vtn_tk_e_m_c.cat\n";
    out << "9\t2\tdat/wear/kas_a_01/kas_a_01.tpr\n";
    out << "4\t0\tdat/chr/kas/kas.tpr\n";
  }

  doax2::AfsCatalog cat;
  Check(cat.LoadFromTsv(tsv_in), "AfsCatalog::LoadFromTsv succeeds");
  Check(cat.size() == 4, "AfsCatalog size == 4");

  const auto tsv_out = root / "nested" / "saved_catalog.tsv";
  Check(cat.SaveToTsvAtomic(tsv_out), "AfsCatalog::SaveToTsvAtomic succeeds");
  doax2::AfsCatalog reloaded;
  Check(reloaded.LoadFromTsv(tsv_out) && reloaded.size() == 4, "AfsCatalog TSV round-trip");

  const auto p = reloaded.LookupPath(9, 1);
  Check(p.has_value() && *p == "dat/wear/vtn_tk_e_m_c/vtn_tk_e_m_c.cat", "LookupPath exact");

  const auto by_rel = reloaded.ResolveEntry("werone", "DAT\\WEAR\\VTN_TK_E_M_C\\VTN_TK_E_M_C.CAT");
  const auto by_base = reloaded.ResolveEntry("werone.afs", "VTN_TK_E_M_C.TPR");
  const auto by_num = reloaded.ResolveEntry("werone", "0002");
  const auto by_num_ext = reloaded.ResolveEntry("werone", "0001.cat");
  Check(by_rel.has_value() && by_rel->ptid == 9 && by_rel->fid == 1, "ResolveEntry by rel_path");
  Check(by_base.has_value() && by_base->ptid == 9 && by_base->fid == 0, "ResolveEntry by basename");
  Check(by_num.has_value() && by_num->ptid == 9 && by_num->fid == 2, "ResolveEntry by digits");
  Check(by_num_ext.has_value() && by_num_ext->ptid == 9 && by_num_ext->fid == 1,
        "ResolveEntry by digits.ext");

  std::string err;
  const auto good_alias =
      doax2::ParseAfsAliasPair(reloaded, "werone:vtn_tk_e_m_c.tpr", "werone.afs:kas_a_01.tpr", err);
  Check(good_alias.has_value() && good_alias->ptid == 9 && good_alias->target_fid == 0 &&
            good_alias->source_fid == 2,
        "ParseAfsAliasPair accepts same-archive alias");

  const auto cross_alias =
      doax2::ParseAfsAliasPair(reloaded, "werone:vtn_tk_e_m_c.tpr", "chr:kas.tpr", err);
  Check(!cross_alias.has_value() && !err.empty(), "ParseAfsAliasPair rejects cross-archive alias");

  const auto game_dir = root / "game_extract";
  std::filesystem::create_directories(game_dir);
  const auto e0 = MakePattern(1500, 0x10);
  const auto e1 = MakePattern(4200, 0x20);
  const auto base_werone = BuildSyntheticAfs({e0, e1}, MakePattern(96, 0x30));
  const auto werone_path = game_dir / "werone.afs";
  Check(WriteBinaryFile(werone_path, base_werone), "write base werone.afs for extraction");

  const auto extracted_path = root / "extracted" / "0001.cat";
  doax2::AfsExtractResult ext_res;
  Check(doax2::ExtractVanillaAfsEntry(game_dir, 9, 1, extracted_path, ext_res, err),
        "ExtractVanillaAfsEntry succeeds");
  Check(ext_res.bytes_written == e1.size(), "ExtractVanillaAfsEntry bytes_written exact");
  Check(ReadBinaryFile(extracted_path) == e1, "ExtractVanillaAfsEntry content matches");
  Check(ReadBinaryFile(werone_path) == base_werone, "ExtractVanillaAfsEntry leaves base AFS untouched");

  bool left_tmp = false;
  for (const auto& entry : std::filesystem::directory_iterator(extracted_path.parent_path())) {
    if (entry.path().filename().string().find(".tmp.") != std::string::npos) {
      left_tmp = true;
    }
  }
  Check(!left_tmp, "ExtractVanillaAfsEntry leaves no temp files behind");

  Check(!doax2::ExtractVanillaAfsEntry(game_dir, 9, 99, root / "bad.bin", ext_res, err),
        "ExtractVanillaAfsEntry rejects out-of-range fid");
}

}

int main() {
  TempDirGuard temp("doax2_virtual_afs_test");
  TestVirtualAfsLayoutAndReads(temp.path);
  TestAliasAndOversizeSlabWarning(temp.path);
  TestCatalogAliasesAndExtractor(temp.path);

  if (g_failures != 0) {
    std::cerr << "FAILED: " << g_failures << " check(s)\n";
    return 1;
  }
  std::cout << "PASS: virtual_afs_test\n";
  return 0;
}
