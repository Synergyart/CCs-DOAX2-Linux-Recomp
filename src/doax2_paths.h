#pragma once

#include <filesystem>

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

}
