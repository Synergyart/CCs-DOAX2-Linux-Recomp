#include "doax2_mod_vfs.h"

#include <cctype>
#include <mutex>
#include <utility>
#include <vector>

#include <rex/filesystem.h>
#include <rex/filesystem/devices/null_device.h>
#include <rex/logging.h>
#include <rex/math.h>
#include <rex/memory/mapped_memory.h>
#include <rex/string.h>

#include "doax2_afs_catalog.h"

namespace doax2 {

using rex::X_STATUS;

namespace {

constexpr uint32_t kWriteAccessMask =
    rex::filesystem::FileAccess::kGenericWrite | rex::filesystem::FileAccess::kFileWriteData |
    rex::filesystem::FileAccess::kFileAppendData;

constexpr uint32_t kReadAccessMask =
    rex::filesystem::FileAccess::kGenericRead | rex::filesystem::FileAccess::kFileReadData;

std::string AsciiLower(std::string_view s) {
  std::string out;
  out.reserve(s.size());
  for (unsigned char c : s) {
    out.push_back(static_cast<char>(std::tolower(c)));
  }
  return out;
}

bool SplitSafeRelativeGuestPath(std::string_view raw, std::vector<std::string>& out_parts) {
  out_parts.clear();
  if (raw.empty()) {
    return false;
  }

  std::string normalized(raw);
  for (char& c : normalized) {
    if (c == '/') {
      c = '\\';
    }
  }

  for (const auto& part : rex::string::utf8_split_path(normalized)) {
    if (part.empty()) {
      continue;
    }
    if (part == "." || part == ".." || part.find(':') != std::string_view::npos) {
      out_parts.clear();
      return false;
    }
    out_parts.emplace_back(part);
  }
  return !out_parts.empty();
}

bool IsDisallowedLooseOverride(std::string_view leaf) {
  const std::string lower = AsciiLower(leaf);
  return lower.ends_with(".afs") || lower == "default.xex";
}

bool ReadExactFromHandle(rex::filesystem::FileHandle* handle, uint64_t offset,
                         std::span<uint8_t> dst) {
  if (!handle) {
    return false;
  }
  size_t total = 0;
  while (total < dst.size()) {
    size_t got = 0;
    if (!handle->Read(static_cast<size_t>(offset + total), dst.data() + total, dst.size() - total,
                      &got) ||
        got == 0) {
      return false;
    }
    total += got;
  }
  return true;
}

class VirtualAfsFile final : public rex::filesystem::File {
 public:
  VirtualAfsFile(uint32_t file_access, rex::filesystem::Entry* entry,
                 std::unique_ptr<rex::filesystem::FileHandle> base_handle,
                 std::shared_ptr<const VirtualAfsPlan> plan)
      : rex::filesystem::File(file_access, entry),
        base_handle_(std::move(base_handle)),
        plan_(std::move(plan)),
        mod_handles_(plan_->mod_files.size()) {}

  void Destroy() override { delete this; }

  rex::X_STATUS ReadSync(std::span<uint8_t> buffer, size_t byte_offset,
                         size_t* out_bytes_read) override {
    if (out_bytes_read) {
      *out_bytes_read = 0;
    }
    if (!(file_access_ & kReadAccessMask)) {
      return X_STATUS_ACCESS_DENIED;
    }
    if (buffer.empty()) {
      return X_STATUS_SUCCESS;
    }
    if (byte_offset >= plan_->total_size) {
      return X_STATUS_END_OF_FILE;
    }

    size_t read_count = 0;
    const BackingReadFn read_backing = [this](bool is_mod_file, uint32_t mod_index, uint64_t offset,
                                              std::span<uint8_t> dst) -> bool {
      std::lock_guard<std::mutex> lock(io_mutex_);
      if (!is_mod_file) {
        return ReadExactFromHandle(base_handle_.get(), offset, dst);
      }
      if (mod_index >= plan_->mod_files.size()) {
        return false;
      }
      if (!mod_handles_[mod_index]) {
        mod_handles_[mod_index] = rex::filesystem::FileHandle::OpenExisting(
            plan_->mod_files[mod_index], rex::filesystem::FileAccess::kFileReadData, false);
        if (!mod_handles_[mod_index]) {
          return false;
        }
      }
      return ReadExactFromHandle(mod_handles_[mod_index].get(), offset, dst);
    };

    if (!ReadVirtualAfsRange(*plan_, byte_offset, buffer, read_backing, &read_count)) {
      return X_STATUS_UNSUCCESSFUL;
    }
    if (out_bytes_read) {
      *out_bytes_read = read_count;
    }
    return X_STATUS_SUCCESS;
  }

  rex::X_STATUS WriteSync(std::span<const uint8_t> buffer, size_t byte_offset,
                          size_t* out_bytes_written) override {
    (void)buffer;
    (void)byte_offset;
    if (out_bytes_written) {
      *out_bytes_written = 0;
    }
    return X_STATUS_ACCESS_DENIED;
  }

 private:
  std::unique_ptr<rex::filesystem::FileHandle> base_handle_;
  std::shared_ptr<const VirtualAfsPlan> plan_;
  std::vector<std::unique_ptr<rex::filesystem::FileHandle>> mod_handles_;
  std::mutex io_mutex_;
};

}

OverlayHostFile::OverlayHostFile(uint32_t file_access, rex::filesystem::Entry* entry,
                                 std::unique_ptr<rex::filesystem::FileHandle> handle)
    : rex::filesystem::File(file_access, entry), handle_(std::move(handle)) {}

void OverlayHostFile::Destroy() {
  delete this;
}

rex::X_STATUS OverlayHostFile::ReadSync(std::span<uint8_t> buffer, size_t byte_offset,
                                        size_t* out_bytes_read) {
  if (out_bytes_read) {
    *out_bytes_read = 0;
  }
  if (!(file_access_ & kReadAccessMask)) {
    return X_STATUS_ACCESS_DENIED;
  }
  if (buffer.empty()) {
    return X_STATUS_SUCCESS;
  }
  if (!handle_) {
    return X_STATUS_ACCESS_DENIED;
  }
  if (byte_offset >= entry_->size()) {
    return X_STATUS_END_OF_FILE;
  }

  size_t read_count = 0;
  if (!handle_->Read(byte_offset, buffer.data(), buffer.size(), &read_count)) {
    return X_STATUS_END_OF_FILE;
  }
  if (out_bytes_read) {
    *out_bytes_read = read_count;
  }
  return X_STATUS_SUCCESS;
}

rex::X_STATUS OverlayHostFile::WriteSync(std::span<const uint8_t> buffer, size_t byte_offset,
                                         size_t* out_bytes_written) {
  (void)buffer;
  (void)byte_offset;
  if (out_bytes_written) {
    *out_bytes_written = 0;
  }
  return X_STATUS_ACCESS_DENIED;
}

OverlayHostEntry::OverlayHostEntry(rex::filesystem::Device* device, rex::filesystem::Entry* parent,
                                   std::string_view path, std::filesystem::path host_path,
                                   const rex::filesystem::FileInfo& info)
    : rex::filesystem::Entry(device, parent, path), host_path_(std::move(host_path)) {
  create_timestamp_ = info.create_timestamp;
  access_timestamp_ = info.access_timestamp;
  write_timestamp_ = info.write_timestamp;
  if (info.type == rex::filesystem::FileInfo::Type::kDirectory) {
    attributes_ = rex::filesystem::kFileAttributeDirectory;
    size_ = 0;
    allocation_size_ = 0;
  } else {
    attributes_ = rex::filesystem::kFileAttributeNormal | rex::filesystem::kFileAttributeReadOnly;
    size_ = info.total_size;
    allocation_size_ = rex::round_up(info.total_size, device->bytes_per_sector());
  }
}

rex::X_STATUS OverlayHostEntry::Open(uint32_t desired_access, rex::filesystem::File** out_file) {
  if (!out_file) {
    return X_STATUS_INVALID_PARAMETER;
  }
  if (desired_access & kWriteAccessMask) {
    return X_STATUS_ACCESS_DENIED;
  }
  if (attributes_ & rex::filesystem::kFileAttributeDirectory) {
    std::unique_ptr<rex::filesystem::FileHandle> dir_handle;
    if (!host_path_.empty()) {
      dir_handle = rex::filesystem::FileHandle::OpenExisting(
          host_path_, rex::filesystem::FileAccess::kFileReadData, false);
    }
    *out_file = new OverlayHostFile(desired_access, this, std::move(dir_handle));
    return X_STATUS_SUCCESS;
  }

  auto handle = rex::filesystem::FileHandle::OpenExisting(
      host_path_, rex::filesystem::FileAccess::kFileReadData, false);
  if (!handle) {
    return X_STATUS_NO_SUCH_FILE;
  }
  *out_file = new OverlayHostFile(desired_access, this, std::move(handle));
  return X_STATUS_SUCCESS;
}

bool OverlayHostEntry::can_map() const {
  return (attributes_ & rex::filesystem::kFileAttributeDirectory) == 0 && !host_path_.empty();
}

std::unique_ptr<rex::memory::MappedMemory> OverlayHostEntry::OpenMapped(
    rex::memory::MappedMemory::Mode mode, size_t offset, size_t length) {
  if (!can_map() || mode != rex::memory::MappedMemory::Mode::kRead) {
    return nullptr;
  }
  return rex::memory::MappedMemory::Open(host_path_, rex::memory::MappedMemory::Mode::kRead, offset,
                                         length);
}

void OverlayHostEntry::AddChild(std::unique_ptr<rex::filesystem::Entry> child) {
  if (!child) {
    return;
  }
  auto global_lock = global_critical_region_.Acquire();
  for (auto& existing : children_) {
    if (existing->name().size() == child->name().size() &&
        rex::string::utf8_equal_case(existing->name(), child->name())) {
      existing = std::move(child);
      return;
    }
  }
  children_.push_back(std::move(child));
}

VirtualAfsEntry::VirtualAfsEntry(rex::filesystem::Device* device, rex::filesystem::Entry* parent,
                                 std::string_view path, std::filesystem::path base_afs_path,
                                 std::shared_ptr<const VirtualAfsPlan> plan,
                                 const rex::filesystem::FileInfo& base_info)
    : rex::filesystem::Entry(device, parent, path),
      base_afs_path_(std::move(base_afs_path)),
      plan_(std::move(plan)) {
  create_timestamp_ = base_info.create_timestamp;
  access_timestamp_ = base_info.access_timestamp;
  write_timestamp_ = base_info.write_timestamp;
  attributes_ = rex::filesystem::kFileAttributeNormal | rex::filesystem::kFileAttributeReadOnly;
  size_ = plan_ ? static_cast<size_t>(plan_->total_size) : 0;
  allocation_size_ = rex::round_up(size_, device->bytes_per_sector());
}

rex::X_STATUS VirtualAfsEntry::Open(uint32_t desired_access, rex::filesystem::File** out_file) {
  if (!out_file) {
    return X_STATUS_INVALID_PARAMETER;
  }
  if (desired_access & kWriteAccessMask) {
    return X_STATUS_ACCESS_DENIED;
  }
  if (!plan_) {
    return X_STATUS_UNSUCCESSFUL;
  }
  auto base_handle = rex::filesystem::FileHandle::OpenExisting(
      base_afs_path_, rex::filesystem::FileAccess::kFileReadData, false);
  if (!base_handle) {
    return X_STATUS_NO_SUCH_FILE;
  }
  *out_file = new VirtualAfsFile(desired_access, this, std::move(base_handle), plan_);
  return X_STATUS_SUCCESS;
}

ModOverlayDevice::ModOverlayDevice(std::string_view mount_path, ModVfsConfig config)
    : rex::filesystem::Device(mount_path), config_(std::move(config)) {}

void ModOverlayDevice::PopulateHostDirectory(OverlayHostEntry* parent_entry) {
  auto child_infos = rex::filesystem::ListFiles(parent_entry->host_path());
  for (const auto& info : child_infos) {
    const auto full_path = parent_entry->host_path() / info.name;
    const std::string guest_path =
        rex::string::utf8_join_guest_paths(parent_entry->path(), rex::path_to_utf8(info.name));
    auto child = std::make_unique<OverlayHostEntry>(this, parent_entry, guest_path, full_path, info);
    OverlayHostEntry* raw_child = child.get();
    parent_entry->AddChild(std::move(child));
    if (info.type == rex::filesystem::FileInfo::Type::kDirectory) {
      PopulateHostDirectory(raw_child);
    }
  }
}

bool ModOverlayDevice::Initialize() {
  rex::filesystem::FileInfo root_info{};
  if (!rex::filesystem::GetInfo(config_.game_data_root, &root_info) ||
      root_info.type != rex::filesystem::FileInfo::Type::kDirectory) {
    REXLOG_ERROR("ModOverlayDevice: game data root does not exist: {}",
                 config_.game_data_root.string());
    return false;
  }

  root_entry_ =
      std::make_unique<OverlayHostEntry>(this, nullptr, "", config_.game_data_root, root_info);
  PopulateHostDirectory(root_entry_.get());

  for (const auto& [archive_key, override_spec] : config_.afs_overrides) {
    if (override_spec.file_overrides.empty() && override_spec.aliases.empty()) {
      continue;
    }
    const AfsPartitionInfo* part = FindAfsPartitionByName(archive_key);
    if (!part) {
      REXLOG_WARN("ModOverlayDevice: unknown AFS archive key '{}', skipping", archive_key);
      continue;
    }
    rex::filesystem::Entry* existing = root_entry_->GetChild(part->archive_name);
    auto* base_entry = dynamic_cast<OverlayHostEntry*>(existing);
    if (!base_entry) {
      REXLOG_WARN("ModOverlayDevice: base AFS archive '{}' not found in game data root",
                  part->archive_name);
      continue;
    }

    const std::filesystem::path base_afs_path = base_entry->host_path();
    const std::string guest_path = base_entry->path();

    std::vector<AfsBaseEntry> base_entries;
    std::vector<uint8_t> base_footer;
    uint32_t first_offset = 0;
    if (!ParseBaseAfsToc(base_afs_path, base_entries, base_footer, first_offset)) {
      REXLOG_ERROR("ModOverlayDevice: failed to parse base AFS TOC '{}'", base_afs_path.string());
      continue;
    }

    auto plan = std::make_shared<VirtualAfsPlan>();
    std::string build_error;
    if (!BuildVirtualAfsPlan(part->ptid, base_entries, base_footer, first_offset, override_spec,
                             *plan, build_error)) {
      REXLOG_ERROR("ModOverlayDevice: failed to build Virtual AFS plan for '{}': {}",
                   part->archive_name, build_error);
      continue;
    }

    for (const auto& warning : plan->warnings) {
      REXLOG_WARN("VirtualAFS {} fid {}: {} ({} bytes, slab {} bytes); loading anyway",
                  part->archive_name, warning.fid, warning.message, warning.actual_bytes,
                  warning.slab_bytes);
    }

    rex::filesystem::FileInfo base_info{};
    rex::filesystem::GetInfo(base_afs_path, &base_info);

    auto vfs_entry = std::make_unique<VirtualAfsEntry>(this, root_entry_.get(), guest_path,
                                                       base_afs_path, std::move(plan), base_info);
    root_entry_->AddChild(std::move(vfs_entry));
  }

  auto ensure_parent_dir = [&](const std::vector<std::string>& parts,
                               const std::filesystem::path& host_parent) -> OverlayHostEntry* {
    OverlayHostEntry* cur = root_entry_.get();
    for (size_t i = 0; i + 1 < parts.size(); ++i) {
      rex::filesystem::Entry* next = cur->GetChild(parts[i]);
      if (next) {
        auto* existing_dir = dynamic_cast<OverlayHostEntry*>(next);
        if (!existing_dir || !(existing_dir->attributes() & rex::filesystem::kFileAttributeDirectory)) {
          return nullptr;
        }
        cur = existing_dir;
        continue;
      }
      rex::filesystem::FileInfo dir_info{};
      dir_info.type = rex::filesystem::FileInfo::Type::kDirectory;
      dir_info.name = rex::to_path(parts[i]);
      const std::string dir_guest_path =
          rex::string::utf8_join_guest_paths(cur->path(), parts[i]);
      auto dir_entry =
          std::make_unique<OverlayHostEntry>(this, cur, dir_guest_path, host_parent, dir_info);
      OverlayHostEntry* raw_dir = dir_entry.get();
      cur->AddChild(std::move(dir_entry));
      cur = raw_dir;
    }
    return cur;
  };

  for (const auto& [rel_guest_path, host_path] : config_.loose_overrides) {
    std::vector<std::string> parts;
    if (!SplitSafeRelativeGuestPath(rel_guest_path, parts)) {
      REXLOG_WARN("ModOverlayDevice: rejecting unsafe loose override path '{}'", rel_guest_path);
      continue;
    }
    if (IsDisallowedLooseOverride(parts.back())) {
      REXLOG_WARN(
          "ModOverlayDevice: rejecting disallowed loose override '{}' (use per-entry afs/ overrides)",
          rel_guest_path);
      continue;
    }

    rex::filesystem::FileInfo file_info{};
    if (!rex::filesystem::GetInfo(host_path, &file_info) ||
        file_info.type != rex::filesystem::FileInfo::Type::kFile) {
      REXLOG_WARN("ModOverlayDevice: loose override host file missing or not a file: '{}'",
                  host_path.string());
      continue;
    }

    OverlayHostEntry* parent_dir = ensure_parent_dir(parts, host_path.parent_path());
    if (!parent_dir) {
      REXLOG_WARN("ModOverlayDevice: parent path conflict for loose override '{}'", rel_guest_path);
      continue;
    }

    const std::string leaf_guest_path =
        rex::string::utf8_join_guest_paths(parent_dir->path(), parts.back());
    auto leaf_entry =
        std::make_unique<OverlayHostEntry>(this, parent_dir, leaf_guest_path, host_path, file_info);
    parent_dir->AddChild(std::move(leaf_entry));
  }

  return true;
}

void ModOverlayDevice::Dump(rex::string::StringBuffer* string_buffer) {
  auto global_lock = global_critical_region_.Acquire();
  if (root_entry_) {
    root_entry_->Dump(string_buffer, 0);
  }
}

rex::filesystem::Entry* ModOverlayDevice::ResolvePath(std::string_view path) {
  if (!root_entry_) {
    return nullptr;
  }
  return root_entry_->ResolvePath(path);
}

bool MountModOverlayVfs(rex::filesystem::VirtualFileSystem* vfs, ModVfsConfig config) {
  if (!vfs) {
    return false;
  }
  auto overlay =
      std::make_unique<ModOverlayDevice>("\\Device\\Harddisk0\\Partition1", std::move(config));
  if (!overlay->Initialize()) {
    return false;
  }
  vfs->UnregisterDevice("\\Device\\Harddisk0\\Partition1");
  vfs->UnregisterDevice("\\Device\\Harddisk0");
  if (!vfs->RegisterDevice(std::move(overlay))) {
    return false;
  }
  auto null_device = std::make_unique<rex::filesystem::NullDevice>(
      "\\Device\\Harddisk0",
      std::initializer_list<std::string>{"\\Partition0", "\\Cache0", "\\Cache1"});
  if (null_device->Initialize()) {
    vfs->RegisterDevice(std::move(null_device));
  }
  return true;
}

}
