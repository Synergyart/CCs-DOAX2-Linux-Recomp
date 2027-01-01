#pragma once

#include <array>
#include <cstddef>
#include <filesystem>
#include <map>
#include <string>
#include <vector>

#include "launcher/host.h"

namespace doax2_launcher {

inline constexpr int kMode30 = 30;
inline constexpr int kMode60 = 65;

enum class Renderer { kVulkanEmulated = 0, kVulkanNative = 2 };
enum class PadFamily { kNone, kXbox, kPlayStation, kNintendo, kOther };

struct KeyAction {
  const char* id;
  const char* label;
  const char* primary;
  const char* secondary;
};

inline constexpr KeyAction kKeyActions[] = {
    {"a", "A", "Space", ""},
    {"b", "B", "Backspace", ""},
    {"x", "X", "F", ""},
    {"y", "Y", "R", ""},
    {"left_shoulder", "LB", "Q", ""},
    {"right_shoulder", "RB", "E", ""},
    {"left_trigger", "LT", "Z", ""},
    {"right_trigger", "RT", "C", ""},
    {"back", "Back", "Tab", ""},
    {"start", "Start", "Return", ""},
    {"lstick_press", "LS click", "V", ""},
    {"rstick_press", "RS click", "H", ""},
    {"lstick_up", "LS up", "W", ""},
    {"lstick_down", "LS down", "S", ""},
    {"lstick_left", "LS left", "A", ""},
    {"lstick_right", "LS right", "D", ""},
    {"rstick_up", "RS up", "I", ""},
    {"rstick_down", "RS down", "K", ""},
    {"rstick_left", "RS left", "J", ""},
    {"rstick_right", "RS right", "L", ""},
    {"dpad_up", "D-pad up", "Up", ""},
    {"dpad_down", "D-pad down", "Down", ""},
    {"dpad_left", "D-pad left", "Left", ""},
    {"dpad_right", "D-pad right", "Right", ""},
};

inline constexpr std::size_t kKeyActionCount = std::size(kKeyActions);

struct Settings {
  int width = 1280;
  int height = 720;
  int scale = 1;
  int anisotropic = 3;
  bool native_2x_msaa = true;
  bool msaa_off = false;
  Renderer renderer = Renderer::kVulkanNative;
  bool vsync = true;
  bool fullscreen = false;
  int frame_rate_mode = kMode60;
  int post_process_aa = 0;
  bool shadows = true;
  bool fps_overlay = false;
  bool diagnostics = false;
  bool keep_song = false;
  bool hires_photos = true;
  bool photo_fxaa = false;
  bool photo_supersample = false;
  int money_multiplier = 1;
  bool keyboard = true;
  std::string vulkan_gpu = "auto";
  bool mods_enabled = false;
  bool mods_safe_mode = false;
  std::string mods_dir = "mods";
  std::string mods_profile = "Default";
  bool mods_allow_native_plugins = false;
  bool mods_dump_textures = false;
  std::string mods_dump_dir;
  std::string mods_dump_format = "png";
  bool mods_postfx_in_photos = true;
  int mods_vram_budget_mb = 1024;
  std::array<std::array<std::string, 2>, kKeyActionCount> keys = [] {
    std::array<std::array<std::string, 2>, kKeyActionCount> defaults;
    for (std::size_t i = 0; i < kKeyActionCount; ++i) {
      defaults[i] = {kKeyActions[i].primary, kKeyActions[i].secondary};
    }
    return defaults;
  }();
  std::array<std::array<std::string, 2>, kKeyActionCount> pad = [] {
    std::array<std::array<std::string, 2>, kKeyActionCount> defaults;
    for (std::size_t i = 0; i < kKeyActionCount; ++i) {
      defaults[i] = {kKeyActions[i].id, ""};
    }
    return defaults;
  }();
  std::map<std::string, std::string> extra_keys;
};

Settings LoadSettings(const std::filesystem::path& root);
bool SaveSettings(const std::filesystem::path& root, const Settings& s);

const char* PostProcessAAName(int setting);
std::string KeybindValue(const std::array<std::string, 2>& keys);
std::string PadRemapValue(const Settings& s);
std::string PadLabel(const std::string& id, PadFamily family);
std::string AssignKey(Settings& s, std::size_t action, int slot, const std::string& runtime_name,
                      const std::string& display_label);
std::string AssignPad(Settings& s, std::size_t action, int slot, const std::string& id,
                      PadFamily family);

LaunchCommand BuildLaunchCommand(const std::filesystem::path& root,
                                 const std::filesystem::path& exe_dir,
                                 const Settings& s,
                                 const std::vector<VulkanGpuInfo>& gpus,
                                 const std::filesystem::path& active_mods_manifest = {});

}
