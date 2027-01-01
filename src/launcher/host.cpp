#define VK_NO_PROTOTYPES
#include "launcher/host.h"

#include <dlfcn.h>
#include <fcntl.h>
#include <signal.h>
#include <sys/wait.h>
#include <unistd.h>
#include <vulkan/vulkan.h>

#include <array>
#include <atomic>
#include <cctype>
#include <cerrno>
#include <charconv>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>

namespace doax2_launcher {

namespace {

bool IsPidAliveNonZombie(pid_t pid) {
  if (pid <= 0) return false;
  if (kill(pid, 0) != 0) return false;
  std::ifstream stat_file("/proc/" + std::to_string(pid) + "/stat");
  std::string line;
  if (!std::getline(stat_file, line)) return false;
  const std::size_t rparen = line.rfind(')');
  if (rparen == std::string::npos || rparen + 2 >= line.size()) return false;
  const char state = line[rparen + 2];
  return state != 'Z' && state != 'X';
}

}

bool AsciiEqualsIgnoreCase(std::string_view a, std::string_view b) {
  if (a.size() != b.size()) return false;
  for (std::size_t i = 0; i < a.size(); ++i) {
    if (std::tolower(static_cast<unsigned char>(a[i])) !=
        std::tolower(static_cast<unsigned char>(b[i]))) {
      return false;
    }
  }
  return true;
}

bool AsciiContainsIgnoreCase(std::string_view haystack, std::string_view needle) {
  if (needle.empty()) return true;
  if (needle.size() > haystack.size()) return false;
  for (std::size_t i = 0; i + needle.size() <= haystack.size(); ++i) {
    bool match = true;
    for (std::size_t j = 0; j < needle.size(); ++j) {
      if (std::tolower(static_cast<unsigned char>(haystack[i + j])) !=
          std::tolower(static_cast<unsigned char>(needle[j]))) {
        match = false;
        break;
      }
    }
    if (match) return true;
  }
  return false;
}

std::string TrimWhitespace(std::string_view input) {
  std::size_t start = 0;
  while (start < input.size() && std::isspace(static_cast<unsigned char>(input[start]))) {
    ++start;
  }
  std::size_t end = input.size();
  while (end > start && std::isspace(static_cast<unsigned char>(input[end - 1]))) {
    --end;
  }
  return std::string(input.substr(start, end - start));
}

int ParseInt(std::string_view text, int fallback) {
  const std::string trimmed = TrimWhitespace(text);
  if (trimmed.empty()) return fallback;
  int value = 0;
  const char* begin = trimmed.data();
  const char* end = begin + trimmed.size();
  const auto [ptr, ec] = std::from_chars(begin, end, value);
  if (ec != std::errc() || ptr != end) return fallback;
  return value;
}

bool ParseBool(std::string_view text, bool fallback) {
  const std::string trimmed = TrimWhitespace(text);
  if (trimmed == "true" || trimmed == "1") return true;
  if (trimmed == "false" || trimmed == "0") return false;
  return fallback;
}

std::string FormatInt(int value) {
  char buf[32];
  const auto [ptr, ec] = std::to_chars(buf, buf + sizeof(buf), value);
  if (ec != std::errc()) return "0";
  return std::string(buf, ptr);
}

std::filesystem::path ExecutablePath() {
  std::vector<char> buf(4096);
  for (;;) {
    const ssize_t len = readlink("/proc/self/exe", buf.data(), buf.size() - 1);
    if (len < 0) return {};
    if (static_cast<std::size_t>(len) < buf.size() - 1) {
      buf[static_cast<std::size_t>(len)] = '\0';
      return std::filesystem::path(buf.data());
    }
    buf.resize(buf.size() * 2);
  }
}

std::filesystem::path FindChildCaseInsensitive(const std::filesystem::path& dir,
                                               std::string_view name) {
  std::error_code ec;
  const auto exact = dir / std::string(name);
  if (std::filesystem::exists(exact, ec) && !ec) return exact;
  for (auto it = std::filesystem::directory_iterator(dir, ec);
       !ec && it != std::filesystem::directory_iterator(); it.increment(ec)) {
    if (AsciiEqualsIgnoreCase(it->path().filename().string(), name)) return it->path();
  }
  return {};
}

std::filesystem::path ResolveProjectRoot(const std::filesystem::path& exe_dir) {
  std::error_code ec;
  if (std::filesystem::is_regular_file(exe_dir / "out" / "game" / "doax2", ec) ||
      std::filesystem::is_directory(exe_dir / kGameFolder, ec) ||
      std::filesystem::is_directory(exe_dir / "userdata", ec) ||
      std::filesystem::is_directory(exe_dir / "config", ec)) {
    return exe_dir;
  }
  if (exe_dir.filename() == "public") {
    const auto build_dir = exe_dir.parent_path();
    const auto out_dir = build_dir.parent_path();
    const auto candidate_root = out_dir.parent_path();
    if (build_dir.filename() == "game" && out_dir.filename() == "out" &&
        std::filesystem::is_directory(candidate_root, ec)) {
      return candidate_root;
    }
    if (std::filesystem::is_regular_file(build_dir / "doax2", ec) &&
        std::filesystem::is_directory(candidate_root, ec)) {
      return candidate_root;
    }
  }
  return exe_dir;
}

std::filesystem::path FindGameDataRoot(const std::filesystem::path& root) {
  for (const char* folder : {kGameFolder, kAltGameFolder}) {
    const auto candidate_dir = FindChildCaseInsensitive(root, folder);
    if (candidate_dir.empty()) continue;
    const auto xex = FindChildCaseInsensitive(candidate_dir, "default.xex");
    std::error_code ec;
    if (!xex.empty() && std::filesystem::is_regular_file(xex, ec)) {
      return candidate_dir;
    }
  }
  return {};
}

std::filesystem::path FindGameExecutable(const std::filesystem::path& root,
                                         const std::filesystem::path& exe_dir) {
  std::error_code ec;
  const std::array<std::filesystem::path, 3> candidates = {
      root / "out" / "game" / "doax2",
      exe_dir / "doax2",
      exe_dir.parent_path() / "doax2",
  };
  for (const auto& candidate : candidates) {
    if (!candidate.empty() && std::filesystem::is_regular_file(candidate, ec)) {
      return candidate;
    }
  }
  return root / "out" / "game" / "doax2";
}

bool CopyUserdataTree(const std::filesystem::path& source,
                      const std::filesystem::path& target,
                      std::string& error) {
  namespace fs = std::filesystem;
  std::error_code ec;
  if (!fs::create_directories(target, ec) && !fs::is_directory(target, ec)) {
    error = ec.message();
    return false;
  }
  ec.clear();
  for (auto it = fs::recursive_directory_iterator(source, ec);
       !ec && it != fs::recursive_directory_iterator(); it.increment(ec)) {
    const fs::path relative = fs::relative(it->path(), source, ec);
    if (ec || relative.empty()) {
      error = ec.message();
      return false;
    }
    if (AsciiEqualsIgnoreCase(relative.begin()->string(), "cache")) {
      if (it->is_directory(ec)) it.disable_recursion_pending();
      ec.clear();
      continue;
    }
    const fs::path dest = target / relative;
    if (it->is_directory(ec)) {
      fs::create_directories(dest, ec);
    } else if (it->is_regular_file(ec)) {
      fs::create_directories(dest.parent_path(), ec);
      if (!ec) {
        fs::copy_file(it->path(), dest, fs::copy_options::overwrite_existing, ec);
      }
    }
    if (ec) {
      error = ec.message();
      return false;
    }
  }
  if (ec) {
    error = ec.message();
    return false;
  }
  return true;
}

bool BackupSaves(const std::filesystem::path& root) {
  namespace fs = std::filesystem;
  const fs::path source = root / "userdata";
  std::error_code ec;
  if (!fs::is_directory(source, ec)) return true;
  const fs::path backup = root / "save-backup";
  const fs::path staging = root / "save-backup.tmp";
  fs::remove_all(staging, ec);
  std::string copy_err;
  if (!CopyUserdataTree(source, staging, copy_err)) {
    fs::remove_all(staging, ec);
    return false;
  }
  fs::remove_all(backup, ec);
  if (!ec) fs::rename(staging, backup, ec);
  if (ec) {
    std::error_code cleanup_ec;
    fs::remove_all(staging, cleanup_ec);
    return false;
  }
  return true;
}

bool IsExecutableRunning(const std::filesystem::path& exe_path, pid_t tracked_pid) {
  if (IsPidAliveNonZombie(tracked_pid)) return true;
  std::error_code ec;
  if (exe_path.empty() || !std::filesystem::exists(exe_path, ec)) return false;
  for (auto it = std::filesystem::directory_iterator("/proc", ec);
       !ec && it != std::filesystem::directory_iterator(); it.increment(ec)) {
    const std::string pid_name = it->path().filename().string();
    if (pid_name.empty() || !std::isdigit(static_cast<unsigned char>(pid_name[0]))) continue;
    const pid_t pid = static_cast<pid_t>(ParseInt(pid_name, -1));
    if (!IsPidAliveNonZombie(pid)) continue;
    std::error_code link_ec;
    const auto target = std::filesystem::read_symlink(it->path() / "exe", link_ec);
    if (link_ec || target.empty()) continue;
    std::error_code eq_ec;
    if (std::filesystem::equivalent(target, exe_path, eq_ec) && !eq_ec) {
      return true;
    }
  }
  return false;
}

std::vector<VulkanGpuInfo> EnumerateVulkanGpus() {
  std::vector<VulkanGpuInfo> result;
  void* lib = dlopen("libvulkan.so.1", RTLD_LAZY | RTLD_LOCAL);
  if (!lib) lib = dlopen("libvulkan.so", RTLD_LAZY | RTLD_LOCAL);
  if (!lib) return result;

  auto create_instance = reinterpret_cast<PFN_vkCreateInstance>(dlsym(lib, "vkCreateInstance"));
  auto destroy_instance = reinterpret_cast<PFN_vkDestroyInstance>(dlsym(lib, "vkDestroyInstance"));
  auto enumerate_devices =
      reinterpret_cast<PFN_vkEnumeratePhysicalDevices>(dlsym(lib, "vkEnumeratePhysicalDevices"));
  auto get_properties = reinterpret_cast<PFN_vkGetPhysicalDeviceProperties>(
      dlsym(lib, "vkGetPhysicalDeviceProperties"));

  if (create_instance && destroy_instance && enumerate_devices && get_properties) {
    VkApplicationInfo app{};
    app.sType = VK_STRUCTURE_TYPE_APPLICATION_INFO;
    app.pApplicationName = "CCs-DOAX2-Linux-Recomp-Launcher";
    app.apiVersion = VK_API_VERSION_1_0;

    VkInstanceCreateInfo create{};
    create.sType = VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO;
    create.pApplicationInfo = &app;

    VkInstance instance = VK_NULL_HANDLE;
    if (create_instance(&create, nullptr, &instance) == VK_SUCCESS && instance != VK_NULL_HANDLE) {
      std::uint32_t count = 0;
      if (enumerate_devices(instance, &count, nullptr) == VK_SUCCESS && count > 0) {
        std::vector<VkPhysicalDevice> devices(count, VK_NULL_HANDLE);
        if (enumerate_devices(instance, &count, devices.data()) == VK_SUCCESS) {
          for (std::uint32_t i = 0; i < count; ++i) {
            VkPhysicalDeviceProperties props{};
            get_properties(devices[i], &props);
            props.deviceName[VK_MAX_PHYSICAL_DEVICE_NAME_SIZE - 1] = '\0';
            VulkanGpuInfo info;
            info.index = i;
            info.name = props.deviceName;
            info.discrete = props.deviceType == VK_PHYSICAL_DEVICE_TYPE_DISCRETE_GPU;
            info.integrated = props.deviceType == VK_PHYSICAL_DEVICE_TYPE_INTEGRATED_GPU;
            info.vendor_id = props.vendorID;
            info.device_id = props.deviceID;
            result.push_back(std::move(info));
          }
        }
      }
      destroy_instance(instance, nullptr);
    }
  }
  dlclose(lib);
  return result;
}

int FindAutoGpuIndex(const std::vector<VulkanGpuInfo>& gpus) {
  for (std::size_t i = 0; i < gpus.size(); ++i) {
    if (gpus[i].discrete) return static_cast<int>(i);
  }
  return gpus.empty() ? -1 : 0;
}

int MatchVulkanGpuIndex(const std::string& setting, const std::vector<VulkanGpuInfo>& gpus) {
  if (setting.empty() || AsciiEqualsIgnoreCase(setting, "auto")) return -1;
  const int numeric = ParseInt(setting, -1);
  if (numeric >= 0 && static_cast<std::size_t>(numeric) < gpus.size()) return numeric;
  for (std::size_t i = 0; i < gpus.size(); ++i) {
    if (AsciiEqualsIgnoreCase(gpus[i].name, setting)) return static_cast<int>(i);
  }
  for (std::size_t i = 0; i < gpus.size(); ++i) {
    if (AsciiContainsIgnoreCase(gpus[i].name, setting)) return static_cast<int>(i);
  }
  return -1;
}

std::string VulkanGpuSettingValueForIndex(int index, const std::vector<VulkanGpuInfo>& gpus) {
  if (index < 0 || static_cast<std::size_t>(index) >= gpus.size()) return "auto";
  const std::string& name = gpus[static_cast<std::size_t>(index)].name;
  int matches = 0;
  for (const auto& gpu : gpus) {
    if (AsciiEqualsIgnoreCase(gpu.name, name)) ++matches;
  }
  if (matches == 1 && !name.empty()) return name;
  return FormatInt(index);
}

std::string ShortGpuName(const std::string& name) {
  std::string out = name;
  static constexpr const char* kPrefixes[] = {"NVIDIA GeForce ", "AMD Radeon ", "Intel(R) ",
                                              "Intel "};
  for (const char* prefix : kPrefixes) {
    const std::size_t len = std::strlen(prefix);
    if (out.size() > len && AsciiEqualsIgnoreCase(std::string_view(out).substr(0, len), prefix)) {
      out.erase(0, len);
      break;
    }
  }
  return out;
}

std::string VulkanGpuDisplayLabel(const std::string& vulkan_gpu,
                                  const std::vector<VulkanGpuInfo>& gpus) {
  const int pinned = MatchVulkanGpuIndex(vulkan_gpu, gpus);
  if (pinned >= 0) {
    return "GPU" + FormatInt(pinned) + ": " +
           ShortGpuName(gpus[static_cast<std::size_t>(pinned)].name);
  }
  if (!vulkan_gpu.empty() && !AsciiEqualsIgnoreCase(vulkan_gpu, "auto")) {
    return vulkan_gpu;
  }
  const int auto_idx = FindAutoGpuIndex(gpus);
  if (auto_idx >= 0) {
    return "Auto (" + ShortGpuName(gpus[static_cast<std::size_t>(auto_idx)].name) + ")";
  }
  return "Auto";
}

std::string VulkanDeviceFlagValue(const std::string& vulkan_gpu,
                                  const std::vector<VulkanGpuInfo>& gpus) {
  if (vulkan_gpu.empty() || AsciiEqualsIgnoreCase(vulkan_gpu, "auto")) return {};
  const int matched = MatchVulkanGpuIndex(vulkan_gpu, gpus);
  if (matched >= 0) return FormatInt(matched);
  return vulkan_gpu;
}

void PrepareChildEnvironment() {
  setenv("LC_NUMERIC", "C", 1);
  unsetenv("NVPRESENT_ENABLE_SMOOTH_MOTION");
}

void SpawnDetached(const std::filesystem::path& cwd, const std::vector<std::string>& args) {
  if (args.empty()) return;
  const pid_t first = fork();
  if (first < 0) return;
  if (first == 0) {
    setsid();
    const pid_t second = fork();
    if (second == 0) {
      if (!cwd.empty()) {
        const int ignored = chdir(cwd.c_str());
        (void)ignored;
      }
      std::vector<char*> argv;
      argv.reserve(args.size() + 1);
      for (const auto& arg : args) argv.push_back(const_cast<char*>(arg.c_str()));
      argv.push_back(nullptr);
      execvp(argv[0], argv.data());
      _exit(127);
    }
    _exit(0);
  }
  int status = 0;
  waitpid(first, &status, 0);
}

void OpenFolder(const std::filesystem::path& root, const std::filesystem::path& folder) {
  std::error_code ec;
  std::filesystem::create_directories(folder, ec);
  SpawnDetached(root, {"xdg-open", folder.string()});
}

void OpenLogsFolder(const std::filesystem::path& root) {
  OpenFolder(root, root / "out" / "game" / "logs");
}

bool WriteFileAtomic(const std::filesystem::path& target, std::string_view content,
                     std::string& error) {
  std::error_code ec;
  if (target.has_parent_path()) {
    std::filesystem::create_directories(target.parent_path(), ec);
    if (ec) {
      error = "Could not create parent folder: " + ec.message();
      return false;
    }
  }
  static std::atomic<std::uint64_t> seq{0};
  const std::uint64_t tag = seq.fetch_add(1, std::memory_order_relaxed);
  const std::filesystem::path temp =
      target.string() + ".tmp." + std::to_string(getpid()) + "." + std::to_string(tag);
  const int fd = open(temp.c_str(), O_WRONLY | O_CREAT | O_EXCL | O_NOFOLLOW, 0644);
  if (fd < 0) {
    error = "Could not create temp file: " + std::string(std::strerror(errno));
    return false;
  }
  std::size_t written = 0;
  bool ok = true;
  while (written < content.size()) {
    const ssize_t n = write(fd, content.data() + written, content.size() - written);
    if (n < 0) {
      if (errno == EINTR) continue;
      ok = false;
      break;
    }
    written += static_cast<std::size_t>(n);
  }
  if (ok && fsync(fd) != 0) ok = false;
  if (close(fd) != 0) ok = false;
  if (!ok) {
    const int saved = errno;
    std::filesystem::remove(temp, ec);
    error = "Could not write file: " + std::string(std::strerror(saved));
    return false;
  }
  if (std::rename(temp.c_str(), target.c_str()) != 0) {
    const int saved = errno;
    std::filesystem::remove(temp, ec);
    error = "Could not replace file: " + std::string(std::strerror(saved));
    return false;
  }
  error.clear();
  return true;
}

pid_t SpawnGameProcess(const LaunchCommand& cmd) {
  const pid_t pid = fork();
  if (pid < 0) return -1;
  if (pid == 0) {
    if (chdir(cmd.working_dir.c_str()) != 0) _exit(126);
    PrepareChildEnvironment();
    std::vector<char*> argv;
    argv.reserve(cmd.args.size() + 1);
    for (const auto& arg : cmd.args) argv.push_back(const_cast<char*>(arg.c_str()));
    argv.push_back(nullptr);
    execv(cmd.executable.c_str(), argv.data());
    _exit(127);
  }
  return pid;
}

}
