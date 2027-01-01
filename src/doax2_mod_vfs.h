#pragma once

#include <filesystem>
#include <memory>
#include <string>
#include <string_view>
#include <unordered_map>

#include <rex/filesystem/device.h>
#include <rex/filesystem/entry.h>
#include <rex/filesystem/file.h>
#include <rex/filesystem/vfs.h>

#include "doax2_virtual_afs.h"

namespace doax2 {

struct ModVfsConfig {
  std::filesystem::path game_data_root;
  std::unordered_map<std::string, std::filesystem::path> loose_overrides;
  std::unordered_map<std::string, AfsOverrideSpec> afs_overrides;
};

class OverlayHostFile final : public rex::filesystem::File {
 public:
  OverlayHostFile(uint32_t file_access, rex::filesystem::Entry* entry,
                  std::unique_ptr<rex::filesystem::FileHandle> handle);
  void Destroy() override;
  rex::X_STATUS ReadSync(std::span<uint8_t> buffer, size_t byte_offset,
                         size_t* out_bytes_read) override;
  rex::X_STATUS WriteSync(std::span<const uint8_t> buffer, size_t byte_offset,
                          size_t* out_bytes_written) override;

 private:
  std::unique_ptr<rex::filesystem::FileHandle> handle_;
};

class OverlayHostEntry final : public rex::filesystem::Entry {
 public:
  OverlayHostEntry(rex::filesystem::Device* device, rex::filesystem::Entry* parent,
                   std::string_view path, std::filesystem::path host_path,
                   const rex::filesystem::FileInfo& info);
  rex::X_STATUS Open(uint32_t desired_access, rex::filesystem::File** out_file) override;
  bool can_map() const override;
  std::unique_ptr<rex::memory::MappedMemory> OpenMapped(rex::memory::MappedMemory::Mode mode,
                                                        size_t offset, size_t length) override;
  void AddChild(std::unique_ptr<rex::filesystem::Entry> child);
  const std::filesystem::path& host_path() const { return host_path_; }

 private:
  std::filesystem::path host_path_;
};

class VirtualAfsEntry final : public rex::filesystem::Entry {
 public:
  VirtualAfsEntry(rex::filesystem::Device* device, rex::filesystem::Entry* parent,
                  std::string_view path, std::filesystem::path base_afs_path,
                  std::shared_ptr<const VirtualAfsPlan> plan,
                  const rex::filesystem::FileInfo& base_info);
  rex::X_STATUS Open(uint32_t desired_access, rex::filesystem::File** out_file) override;

 private:
  std::filesystem::path base_afs_path_;
  std::shared_ptr<const VirtualAfsPlan> plan_;
};

class ModOverlayDevice final : public rex::filesystem::Device {
 public:
  ModOverlayDevice(std::string_view mount_path, ModVfsConfig config);
  bool Initialize() override;
  void Dump(rex::string::StringBuffer* string_buffer) override;
  rex::filesystem::Entry* ResolvePath(std::string_view path) override;
  bool is_read_only() const override { return true; }
  const std::string& name() const override { return name_; }
  uint32_t attributes() const override { return 0; }
  uint32_t component_name_max_length() const override { return 255; }
  uint32_t total_allocation_units() const override { return 128 * 1024; }
  uint32_t available_allocation_units() const override { return 128 * 1024; }
  uint32_t sectors_per_allocation_unit() const override { return 1; }
  uint32_t bytes_per_sector() const override { return 0x200; }

 private:
  void PopulateHostDirectory(OverlayHostEntry* parent_entry);
  std::string name_ = "STFS";
  ModVfsConfig config_;
  std::unique_ptr<OverlayHostEntry> root_entry_;
};

bool MountModOverlayVfs(rex::filesystem::VirtualFileSystem* vfs, ModVfsConfig config);

}
