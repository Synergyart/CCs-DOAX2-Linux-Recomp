#include <cstdint>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <memory>
#include <string>
#include <unistd.h>
#include <vector>

#include <rex/filesystem/devices/host_path_device.h>
#include <rex/filesystem/devices/null_device.h>
#include <rex/filesystem/vfs.h>
#include <rex/memory/mapped_memory.h>

#include "doax2_mod_vfs.h"

using rex::X_STATUS;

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
    data[i] = static_cast<uint8_t>((seed + i * 17u) & 0xFFu);
  }
  return data;
}

bool WriteBinaryFile(const std::filesystem::path& path, const std::vector<uint8_t>& bytes) {
  std::error_code ec;
  if (path.has_parent_path()) {
    std::filesystem::create_directories(path.parent_path(), ec);
  }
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

}

int main() {
  TempDirGuard temp("doax2_mod_vfs_test");
  const auto game_dir = temp.path / "game";
  const auto mods_dir = temp.path / "mods";

  const auto vanilla_song = MakePattern(1024, 0x10);
  const auto vanilla_bin = MakePattern(512, 0x20);
  const auto vanilla_xex = MakePattern(256, 0x30);
  const auto base_e0 = MakePattern(700, 0x40);
  const auto base_e1 = MakePattern(1300, 0x50);
  const auto base_footer = MakePattern(2 * 48, 0x60);
  const auto base_werone = BuildSyntheticAfs({base_e0, base_e1}, base_footer);

  Check(WriteBinaryFile(game_dir / "dat" / "sound" / "songs" / "BahaMen1.mp3", vanilla_song),
        "write vanilla song");
  Check(WriteBinaryFile(game_dir / "dat" / "test.bin", vanilla_bin), "write vanilla bin");
  Check(WriteBinaryFile(game_dir / "default.xex", vanilla_xex), "write vanilla default.xex");
  Check(WriteBinaryFile(game_dir / "werone.afs", base_werone), "write vanilla werone.afs");

  const auto mod_song = MakePattern(2222, 0xA1);
  const auto mod_extra = MakePattern(333, 0xB2);
  const auto bad_monolithic_afs = MakePattern(4096, 0xEE);
  const auto bad_xex = MakePattern(128, 0xDD);
  const auto mod_e0 = MakePattern(4500, 0xC3);

  const auto mod_song_path = mods_dir / "files" / "dat" / "sound" / "songs" / "BahaMen1.mp3";
  const auto mod_extra_path = mods_dir / "files" / "dat" / "custom_sub" / "extra.bin";
  const auto bad_afs_path = mods_dir / "files" / "werone.afs";
  const auto bad_xex_path = mods_dir / "files" / "default.xex";
  const auto mod_e0_path = mods_dir / "afs" / "werone" / "0000.tpr";

  Check(WriteBinaryFile(mod_song_path, mod_song), "write mod song");
  Check(WriteBinaryFile(mod_extra_path, mod_extra), "write mod extra file");
  Check(WriteBinaryFile(bad_afs_path, bad_monolithic_afs), "write disallowed monolithic afs");
  Check(WriteBinaryFile(bad_xex_path, bad_xex), "write disallowed default.xex");
  Check(WriteBinaryFile(mod_e0_path, mod_e0), "write mod afs entry 0");

  rex::filesystem::VirtualFileSystem vfs;
  auto host_dev = std::make_unique<rex::filesystem::HostPathDevice>(
      "\\Device\\Harddisk0\\Partition1", game_dir, true);
  Check(host_dev->Initialize(), "initial HostPathDevice initializes");
  Check(vfs.RegisterDevice(std::move(host_dev)), "register initial HostPathDevice");

  auto initial_null = std::make_unique<rex::filesystem::NullDevice>(
      "\\Device\\Harddisk0",
      std::initializer_list<std::string>{"\\Partition0", "\\Cache0", "\\Cache1"});
  Check(initial_null->Initialize(), "initial NullDevice initializes");
  Check(vfs.RegisterDevice(std::move(initial_null)), "register initial NullDevice");

  Check(vfs.RegisterSymbolicLink("d:", "\\Device\\Harddisk0\\Partition1"), "register d: symlink");
  Check(vfs.RegisterSymbolicLink("game:", "\\Device\\Harddisk0\\Partition1"),
        "register game: symlink");

  doax2::ModVfsConfig cfg;
  cfg.game_data_root = game_dir;
  cfg.loose_overrides["dat/sound/songs/BahaMen1.mp3"] = mod_song_path;
  cfg.loose_overrides["dat/custom_sub/extra.bin"] = mod_extra_path;
  cfg.loose_overrides["werone.afs"] = bad_afs_path;
  cfg.loose_overrides["default.xex"] = bad_xex_path;
  cfg.afs_overrides["werone.afs"].file_overrides[0] = mod_e0_path;

  Check(doax2::MountModOverlayVfs(&vfs, std::move(cfg)), "MountModOverlayVfs succeeds");

  auto* song_entry = vfs.ResolvePath("d:\\dat\\sound\\songs\\bahamen1.mp3");
  Check(song_entry != nullptr, "case-insensitive d: song resolves");
  if (song_entry) {
    Check(song_entry->size() == mod_song.size(), "overridden song reports modded size");
    Check(song_entry->can_map(), "overridden song can_map() == true for XmpApp");
    auto mapped = song_entry->OpenMapped(rex::memory::MappedMemory::Mode::kRead, 0, 0);
    Check(mapped != nullptr && mapped->size() == mod_song.size() &&
              std::memcmp(mapped->data(), mod_song.data(), mod_song.size()) == 0,
          "OpenMapped returns modded song bytes");
  }

  rex::filesystem::File* song_file = nullptr;
  rex::filesystem::FileAction action = rex::filesystem::FileAction::kDoesNotExist;
  const rex::X_STATUS song_open = vfs.OpenFile(
      nullptr, "game:\\DAT\\SOUND\\SONGS\\BAHAMEN1.MP3", rex::filesystem::FileDisposition::kOpen,
      rex::filesystem::FileAccess::kGenericRead, false, true, &song_file, &action);
  Check(song_open == X_STATUS_SUCCESS && song_file != nullptr &&
            action == rex::filesystem::FileAction::kOpened,
        "OpenFile opens modded song via game: without pruning");
  if (song_file) {
    std::vector<uint8_t> buf(mod_song.size());
    size_t read_n = 0;
    Check(song_file->ReadSync(buf, 0, &read_n) == X_STATUS_SUCCESS && read_n == mod_song.size() &&
              buf == mod_song,
          "OverlayHostFile::ReadSync returns modded bytes");
    size_t eof_n = 99;
    Check(song_file->ReadSync(buf, mod_song.size(), &eof_n) == X_STATUS_END_OF_FILE && eof_n == 0,
          "OverlayHostFile::ReadSync returns EOF at end");
    size_t write_n = 99;
    Check(song_file->WriteSync(buf, 0, &write_n) == X_STATUS_ACCESS_DENIED && write_n == 0,
          "OverlayHostFile::WriteSync returns ACCESS_DENIED");
    song_file->Destroy();
  }

  rex::filesystem::File* extra_file = nullptr;
  const rex::X_STATUS extra_open = vfs.OpenFile(
      nullptr, "d:\\dat\\custom_sub\\extra.bin", rex::filesystem::FileDisposition::kOpen,
      rex::filesystem::FileAccess::kGenericRead, false, true, &extra_file, &action);
  Check(extra_open == X_STATUS_SUCCESS && extra_file != nullptr,
        "OpenFile opens brand-new synthetic subdir loose override");
  if (extra_file) {
    std::vector<uint8_t> buf(mod_extra.size());
    size_t read_n = 0;
    Check(extra_file->ReadSync(buf, 0, &read_n) == X_STATUS_SUCCESS && read_n == mod_extra.size() &&
              buf == mod_extra,
          "brand-new loose override reads exact bytes");
    extra_file->Destroy();
  }

  rex::filesystem::File* vanilla_file = nullptr;
  const rex::X_STATUS vanilla_open = vfs.OpenFile(
      nullptr, "d:\\dat\\test.bin", rex::filesystem::FileDisposition::kOpen,
      rex::filesystem::FileAccess::kGenericRead, false, true, &vanilla_file, &action);
  Check(vanilla_open == X_STATUS_SUCCESS && vanilla_file != nullptr,
        "unmodified vanilla file opens cleanly");
  if (vanilla_file) {
    std::vector<uint8_t> buf(vanilla_bin.size());
    size_t read_n = 0;
    Check(vanilla_file->ReadSync(buf, 0, &read_n) == X_STATUS_SUCCESS && buf == vanilla_bin,
          "unmodified vanilla file serves vanilla bytes");
    vanilla_file->Destroy();
  }

  rex::filesystem::File* xex_file = nullptr;
  const rex::X_STATUS xex_open = vfs.OpenFile(
      nullptr, "d:\\default.xex", rex::filesystem::FileDisposition::kOpen,
      rex::filesystem::FileAccess::kGenericRead, false, true, &xex_file, &action);
  Check(xex_open == X_STATUS_SUCCESS && xex_file != nullptr, "default.xex opens");
  if (xex_file) {
    std::vector<uint8_t> buf(vanilla_xex.size());
    size_t read_n = 0;
    Check(xex_file->entry()->size() == vanilla_xex.size() &&
              xex_file->ReadSync(buf, 0, &read_n) == X_STATUS_SUCCESS && buf == vanilla_xex,
          "disallowed default.xex loose override rejected and vanilla served");
    xex_file->Destroy();
  }

  rex::filesystem::File* afs_file = nullptr;
  const rex::X_STATUS afs_open = vfs.OpenFile(
      nullptr, "d:\\werone.afs", rex::filesystem::FileDisposition::kOpen,
      rex::filesystem::FileAccess::kGenericRead, false, true, &afs_file, &action);
  Check(afs_open == X_STATUS_SUCCESS && afs_file != nullptr,
        "VirtualAfsEntry opens cleanly (monolithic loose werone.afs rejected)");
  if (afs_file) {
    const size_t total_sz = afs_file->entry()->size();
    Check(total_sz != bad_monolithic_afs.size() && total_sz > base_werone.size(),
          "Virtual AFS size reflects expanded fid 0, not rejected monolithic afs");

    std::vector<uint8_t> hdr(2048);
    size_t read_n = 0;
    Check(afs_file->ReadSync(hdr, 0, &read_n) == X_STATUS_SUCCESS && read_n == hdr.size(),
          "VirtualAfsFile reads header");
    Check(std::memcmp(hdr.data(), "AFS\0", 4) == 0 && ReadLe32(hdr.data() + 4) == 2,
          "VirtualAfsFile header magic and count intact");

    const uint32_t off0 = ReadLe32(hdr.data() + 8);
    const uint32_t sz0 = ReadLe32(hdr.data() + 12);
    const uint32_t off1 = ReadLe32(hdr.data() + 16);
    const uint32_t sz1 = ReadLe32(hdr.data() + 20);
    Check(sz0 == mod_e0.size(), "VirtualAfsFile fid 0 size updated");
    Check(off1 == AlignUp2048(off0 + sz0), "VirtualAfsFile fid 1 shifted cleanly on 2048B boundary");
    Check(sz1 == base_e1.size(), "VirtualAfsFile fid 1 size preserved");

    std::vector<uint8_t> got_e0(sz0);
    Check(afs_file->ReadSync(got_e0, off0, &read_n) == X_STATUS_SUCCESS && read_n == sz0 &&
              got_e0 == mod_e0,
          "VirtualAfsFile serves modded fid 0 payload");

    std::vector<uint8_t> got_e1(sz1);
    Check(afs_file->ReadSync(got_e1, off1, &read_n) == X_STATUS_SUCCESS && read_n == sz1 &&
              got_e1 == base_e1,
          "VirtualAfsFile serves untouched vanilla fid 1 payload");

    size_t eof_n = 99;
    Check(afs_file->ReadSync(hdr, total_sz, &eof_n) == X_STATUS_END_OF_FILE && eof_n == 0,
          "VirtualAfsFile returns EOF at total_size");
    size_t write_n = 99;
    Check(afs_file->WriteSync(hdr, 0, &write_n) == X_STATUS_ACCESS_DENIED && write_n == 0,
          "VirtualAfsFile rejects writes");
    afs_file->Destroy();
  }

  Check(ReadBinaryFile(game_dir / "werone.afs") == base_werone,
        "base game/werone.afs on disk was never modified");

  auto* cache_entry = vfs.ResolvePath("\\Device\\Harddisk0\\Cache0");
  Check(cache_entry != nullptr, "re-registered NullDevice resolves \\Device\\Harddisk0\\Cache0");

  if (g_failures != 0) {
    std::cerr << "FAILED: " << g_failures << " check(s)\n";
    return 1;
  }
  std::cout << "PASS: mod_vfs_test\n";
  return 0;
}
