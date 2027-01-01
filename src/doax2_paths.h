#pragma once

#include <pwd.h>
#include <unistd.h>

#include <cstdlib>
#include <filesystem>
#include <string_view>

namespace doax2 {

inline std::filesystem::path ResolveInstallRootFrom(const std::filesystem::path& exe_dir,
                                                    const std::filesystem::path& fallback) {
  if (!exe_dir.empty()) {
    if (exe_dir.filename() == "game" && exe_dir.parent_path().filename() == "out") {
      return exe_dir.parent_path().parent_path();
    }
    return exe_dir;
  }
  return fallback;
}

inline std::filesystem::path ResolvePhotoFolder(const std::filesystem::path& user_data_root,
                                                const std::filesystem::path& install_root) {
  if (!user_data_root.empty()) {
    if (user_data_root.filename() == "userdata" && user_data_root.has_parent_path()) {
      return user_data_root.parent_path() / "photos";
    }
    return user_data_root / "photos";
  }
  return install_root / "photos";
}

inline std::filesystem::path ResolveHomeDir() {
  if (const char* env_home = std::getenv("HOME"); env_home && *env_home) {
    return std::filesystem::path(env_home);
  }
  struct passwd pw{};
  struct passwd* result = nullptr;
  char buf[4096];
  if (getpwuid_r(getuid(), &pw, buf, sizeof(buf), &result) == 0 && result && pw.pw_dir) {
    return std::filesystem::path(pw.pw_dir);
  }
  return {};
}

inline std::filesystem::path ResolveModsDir(std::string_view configured,
                                            const std::filesystem::path& install_root,
                                            const std::filesystem::path& home_dir) {
  const std::string_view raw = configured.empty() ? std::string_view("mods") : configured;
  if (raw == "portable") {
    return install_root / "mods";
  }
  if (raw == "~") {
    return home_dir.empty() ? (install_root / "mods") : home_dir;
  }
  if (raw.size() >= 2 && raw[0] == '~' && raw[1] == '/') {
    if (!home_dir.empty()) {
      return home_dir / std::filesystem::path(raw.substr(2));
    }
    return install_root / "mods";
  }
  const std::filesystem::path p(raw);
  if (p.is_absolute()) return p.lexically_normal();
  return (install_root / p).lexically_normal();
}

}
