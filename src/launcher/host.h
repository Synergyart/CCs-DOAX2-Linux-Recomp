#pragma once

#include <sys/types.h>

#include <cstdint>
#include <filesystem>
#include <string>
#include <string_view>
#include <vector>

namespace doax2_launcher {

inline constexpr const char* kGameFolder = "extracted game files here";
inline constexpr const char* kAltGameFolder = "game";

struct VulkanGpuInfo {
  std::uint32_t index = 0;
  std::string name;
  bool discrete = false;
  bool integrated = false;
  std::uint32_t vendor_id = 0;
  std::uint32_t device_id = 0;
};

struct LaunchCommand {
  std::filesystem::path executable;
  std::filesystem::path working_dir;
  std::vector<std::string> args;
  std::string error;
};

bool AsciiEqualsIgnoreCase(std::string_view a, std::string_view b);
bool AsciiContainsIgnoreCase(std::string_view haystack, std::string_view needle);
std::string TrimWhitespace(std::string_view input);
int ParseInt(std::string_view text, int fallback);
bool ParseBool(std::string_view text, bool fallback);
std::string FormatInt(int value);

std::filesystem::path ExecutablePath();
std::filesystem::path FindChildCaseInsensitive(const std::filesystem::path& dir,
                                               std::string_view name);
std::filesystem::path ResolveProjectRoot(const std::filesystem::path& exe_dir);
std::filesystem::path FindGameDataRoot(const std::filesystem::path& root);
std::filesystem::path FindGameExecutable(const std::filesystem::path& root,
                                         const std::filesystem::path& exe_dir);

bool CopyUserdataTree(const std::filesystem::path& source,
                      const std::filesystem::path& target,
                      std::string& error);
bool BackupSaves(const std::filesystem::path& root);
bool IsExecutableRunning(const std::filesystem::path& exe_path, pid_t tracked_pid);

std::vector<VulkanGpuInfo> EnumerateVulkanGpus();
int FindAutoGpuIndex(const std::vector<VulkanGpuInfo>& gpus);
int MatchVulkanGpuIndex(const std::string& setting, const std::vector<VulkanGpuInfo>& gpus);
std::string VulkanGpuSettingValueForIndex(int index, const std::vector<VulkanGpuInfo>& gpus);
std::string ShortGpuName(const std::string& name);
std::string VulkanGpuDisplayLabel(const std::string& vulkan_gpu,
                                  const std::vector<VulkanGpuInfo>& gpus);
std::string VulkanDeviceFlagValue(const std::string& vulkan_gpu,
                                  const std::vector<VulkanGpuInfo>& gpus);

void PrepareChildEnvironment();
void SpawnDetached(const std::filesystem::path& cwd, const std::vector<std::string>& args);
void OpenFolder(const std::filesystem::path& root, const std::filesystem::path& folder);
void OpenLogsFolder(const std::filesystem::path& root);
bool WriteFileAtomic(const std::filesystem::path& target, std::string_view content,
                     std::string& error);
pid_t SpawnGameProcess(const LaunchCommand& cmd);

}
