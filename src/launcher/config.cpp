#include "launcher/config.h"

#include <algorithm>
#include <fstream>
#include <utility>

#include "doax2_paths.h"
#include "launcher/host.h"

namespace doax2_launcher {

namespace {

std::map<std::string, std::string> ReadIni(const std::filesystem::path& path) {
  std::map<std::string, std::string> values;
  std::ifstream input(path);
  std::string line;
  while (std::getline(input, line)) {
    if (!line.empty() && line.back() == '\r') line.pop_back();
    if (line.empty() || line[0] == '#') continue;
    const std::size_t sep = line.find('=');
    if (sep == std::string::npos) continue;
    values[line.substr(0, sep)] = line.substr(sep + 1);
  }
  return values;
}

void ParsePair(const std::string& raw, std::array<std::string, 2>& out) {
  const std::size_t comma = raw.find(',');
  out[0] = raw.substr(0, comma);
  out[1] = comma == std::string::npos ? "" : raw.substr(comma + 1);
}

}

Settings LoadSettings(const std::filesystem::path& root) {
  Settings s;
  auto values = ReadIni(root / "config" / "launcher.ini");

  auto take_int = [&](const char* key, int fallback) {
    auto it = values.find(key);
    if (it == values.end()) return fallback;
    const int parsed = ParseInt(it->second, fallback);
    values.erase(it);
    return parsed;
  };
  auto take_bool = [&](const char* key, bool fallback) {
    auto it = values.find(key);
    if (it == values.end()) return fallback;
    const bool parsed = ParseBool(it->second, fallback);
    values.erase(it);
    return parsed;
  };
  auto take_str = [&](const char* key, std::string fallback) {
    auto it = values.find(key);
    if (it == values.end()) return fallback;
    std::string val = std::move(it->second);
    values.erase(it);
    return val;
  };

  s.width = std::clamp(take_int("width", s.width), 640, 4095);
  s.height = std::clamp(take_int("height", s.height), 480, 4095);
  s.scale = std::clamp(take_int("resolution_scale", s.scale), 1, 4);
  s.anisotropic = std::clamp(take_int("anisotropic_override", s.anisotropic), -1, 5);
  s.native_2x_msaa = take_bool("native_2x_msaa", s.native_2x_msaa);
  s.msaa_off = take_bool("msaa_off", s.msaa_off);
  const int raw_renderer = take_int("renderer", static_cast<int>(Renderer::kVulkanNative));
  s.renderer = raw_renderer == static_cast<int>(Renderer::kVulkanEmulated)
                   ? Renderer::kVulkanEmulated
                   : Renderer::kVulkanNative;
  s.vsync = take_bool("vsync", s.vsync);
  s.fullscreen = take_bool("fullscreen", s.fullscreen);
  s.frame_rate_mode = take_int("frame_rate_mode", s.frame_rate_mode) == kMode30 ? kMode30 : kMode60;
  s.post_process_aa = std::clamp(take_int("post_process_aa", s.post_process_aa), 0, 2);
  s.shadows = take_bool("shadows", s.shadows);
  s.fps_overlay = take_bool("fps_overlay", s.fps_overlay);
  s.diagnostics = take_bool("diagnostics", s.diagnostics);
  s.keep_song = take_bool("keep_song", s.keep_song);
  s.hires_photos = take_bool("hires_photos", s.hires_photos);
  s.photo_fxaa = take_bool("photo_fxaa", s.photo_fxaa);
  s.photo_supersample = take_bool("photo_supersample", s.photo_supersample);
  s.money_multiplier = take_int("money_multiplier", s.money_multiplier);
  if (s.money_multiplier != 10 && s.money_multiplier != 15 && s.money_multiplier != 20 &&
      s.money_multiplier != 100) {
    s.money_multiplier = 1;
  }
  s.keyboard = take_bool("keyboard", s.keyboard);
  const std::string gpu = TrimWhitespace(take_str("vulkan_gpu", s.vulkan_gpu));
  s.vulkan_gpu = gpu.empty() ? "auto" : gpu;
  s.mods_enabled = take_bool("mods_enabled", s.mods_enabled);
  s.mods_safe_mode = take_bool("mods_safe_mode", s.mods_safe_mode);
  const std::string mods_dir = TrimWhitespace(take_str("mods_dir", s.mods_dir));
  s.mods_dir = mods_dir.empty() ? "mods" : mods_dir;
  const std::string mods_profile = TrimWhitespace(take_str("mods_profile", s.mods_profile));
  s.mods_profile = mods_profile.empty() ? "Default" : mods_profile;
  s.mods_allow_native_plugins =
      take_bool("mods_allow_native_plugins", s.mods_allow_native_plugins);
  s.mods_dump_textures = take_bool("mods_dump_textures", s.mods_dump_textures);
  s.mods_dump_dir = TrimWhitespace(take_str("mods_dump_dir", s.mods_dump_dir));
  const std::string dump_fmt = TrimWhitespace(take_str("mods_dump_format", s.mods_dump_format));
  s.mods_dump_format = AsciiEqualsIgnoreCase(dump_fmt, "dds") ? "dds" : "png";
  s.mods_postfx_in_photos = take_bool("mods_postfx_in_photos", s.mods_postfx_in_photos);
  s.mods_vram_budget_mb =
      std::clamp(take_int("mods_vram_budget_mb", s.mods_vram_budget_mb), 256, 8192);

  for (std::size_t i = 0; i < kKeyActionCount; ++i) {
    if (auto it = values.find(std::string("key_") + kKeyActions[i].id); it != values.end()) {
      ParsePair(it->second, s.keys[i]);
      values.erase(it);
    }
    if (auto it = values.find(std::string("pad_") + kKeyActions[i].id); it != values.end()) {
      ParsePair(it->second, s.pad[i]);
      values.erase(it);
    }
  }

  s.extra_keys = std::move(values);
  return s;
}

bool SaveSettings(const std::filesystem::path& root, const Settings& s) {
  std::error_code ec;
  std::filesystem::create_directories(root / "config", ec);
  const auto target = root / "config" / "launcher.ini";
  const auto temp = root / "config" / "launcher.ini.tmp";
  {
    std::ofstream output(temp, std::ios::trunc | std::ios::binary);
    if (!output) return false;
    auto bool_str = [](bool value) { return value ? "true" : "false"; };
    output << "# CCs-DOAX2-Linux-Recomp launcher settings\n"
           << "width=" << FormatInt(s.width) << '\n'
           << "height=" << FormatInt(s.height) << '\n'
           << "resolution_scale=" << FormatInt(s.scale) << '\n'
           << "anisotropic_override=" << FormatInt(s.anisotropic) << '\n'
           << "native_2x_msaa=" << bool_str(s.native_2x_msaa) << '\n'
           << "renderer=" << FormatInt(static_cast<int>(s.renderer)) << '\n'
           << "msaa_off=" << bool_str(s.msaa_off) << '\n'
           << "vsync=" << bool_str(s.vsync) << '\n'
           << "fullscreen=" << bool_str(s.fullscreen) << '\n'
           << "frame_rate_mode=" << FormatInt(s.frame_rate_mode == kMode30 ? kMode30 : kMode60)
           << '\n'
           << "post_process_aa=" << FormatInt(s.post_process_aa) << '\n'
           << "shadows=" << bool_str(s.shadows) << '\n'
           << "fps_overlay=" << bool_str(s.fps_overlay) << '\n'
           << "diagnostics=" << bool_str(s.diagnostics) << '\n'
           << "keep_song=" << bool_str(s.keep_song) << '\n'
           << "hires_photos=" << bool_str(s.hires_photos) << '\n'
           << "photo_fxaa=" << bool_str(s.photo_fxaa) << '\n'
           << "photo_supersample=" << bool_str(s.photo_supersample) << '\n'
           << "money_multiplier=" << FormatInt(s.money_multiplier) << '\n'
           << "keyboard=" << bool_str(s.keyboard) << '\n'
           << "vulkan_gpu=" << (s.vulkan_gpu.empty() ? "auto" : s.vulkan_gpu) << '\n'
           << "mods_enabled=" << bool_str(s.mods_enabled) << '\n'
           << "mods_safe_mode=" << bool_str(s.mods_safe_mode) << '\n'
           << "mods_dir=" << (s.mods_dir.empty() ? "mods" : s.mods_dir) << '\n'
           << "mods_profile=" << (s.mods_profile.empty() ? "Default" : s.mods_profile) << '\n'
           << "mods_allow_native_plugins=" << bool_str(s.mods_allow_native_plugins) << '\n'
           << "mods_dump_textures=" << bool_str(s.mods_dump_textures) << '\n'
           << "mods_dump_dir=" << s.mods_dump_dir << '\n'
           << "mods_dump_format="
           << (AsciiEqualsIgnoreCase(s.mods_dump_format, "dds") ? "dds" : "png") << '\n'
           << "mods_postfx_in_photos=" << bool_str(s.mods_postfx_in_photos) << '\n'
           << "mods_vram_budget_mb=" << FormatInt(std::clamp(s.mods_vram_budget_mb, 256, 8192))
           << '\n';
    for (std::size_t i = 0; i < kKeyActionCount; ++i) {
      output << "key_" << kKeyActions[i].id << '=' << s.keys[i][0] << ',' << s.keys[i][1] << '\n';
    }
    for (std::size_t i = 0; i < kKeyActionCount; ++i) {
      output << "pad_" << kKeyActions[i].id << '=' << s.pad[i][0] << ',' << s.pad[i][1] << '\n';
    }
    for (const auto& [k, v] : s.extra_keys) {
      output << k << '=' << v << '\n';
    }
    output.flush();
    if (!output.good()) {
      std::filesystem::remove(temp, ec);
      return false;
    }
  }
  std::filesystem::rename(temp, target, ec);
  if (ec) {
    std::filesystem::remove(temp, ec);
    return false;
  }
  return true;
}

const char* PostProcessAAName(int setting) {
  switch (setting) {
    case 1:
      return "fxaa";
    case 2:
      return "fxaa_extreme";
    default:
      return "none";
  }
}

std::string KeybindValue(const std::array<std::string, 2>& keys) {
  std::string value;
  for (const auto& key : keys) {
    if (!key.empty()) {
      if (!value.empty()) value += ',';
      value += key;
    }
  }
  return value.empty() ? "None" : value;
}

std::string PadRemapValue(const Settings& s) {
  std::string value;
  for (std::size_t i = 0; i < kKeyActionCount; ++i) {
    if (s.pad[i][0] == kKeyActions[i].id && s.pad[i][1].empty()) continue;
    value += kKeyActions[i].id;
    value += '=';
    bool first = true;
    for (const auto& source : s.pad[i]) {
      if (!source.empty()) {
        if (!first) value += ',';
        value += source;
        first = false;
      }
    }
    value += ';';
  }
  return value;
}

std::string PadLabel(const std::string& id, PadFamily family) {
  if (id.empty()) return "-";
  struct Names {
    const char* id;
    const char* playstation;
    const char* nintendo;
  };
  static constexpr Names kNames[] = {
      {"a", "Cross", "B"},
      {"b", "Circle", "A"},
      {"x", "Square", "Y"},
      {"y", "Triangle", "X"},
      {"left_shoulder", "L1", "L"},
      {"right_shoulder", "R1", "R"},
      {"left_trigger", "L2", "ZL"},
      {"right_trigger", "R2", "ZR"},
      {"back", "Share", "Minus"},
      {"start", "Options", "Plus"},
      {"lstick_press", "L3", nullptr},
      {"rstick_press", "R3", nullptr},
  };
  if (family == PadFamily::kPlayStation || family == PadFamily::kNintendo) {
    for (const auto& names : kNames) {
      if (id == names.id) {
        const char* mapped =
            family == PadFamily::kPlayStation ? names.playstation : names.nintendo;
        if (mapped) return mapped;
      }
    }
  }
  for (const auto& action : kKeyActions) {
    if (id == action.id) return action.label;
  }
  return id;
}

std::string AssignKey(Settings& s, std::size_t action, int slot, const std::string& runtime_name,
                      const std::string& display_label) {
  std::string moved_from;
  for (std::size_t i = 0; i < kKeyActionCount; ++i) {
    for (auto& key : s.keys[i]) {
      if (key == runtime_name &&
          !(i == action && &key == &s.keys[i][static_cast<std::size_t>(slot)])) {
        key.clear();
        if (i != action) moved_from = kKeyActions[i].label;
      }
    }
  }
  s.keys[action][static_cast<std::size_t>(slot)] = runtime_name;
  std::string note = display_label + " is now " + kKeyActions[action].label + ".";
  if (!moved_from.empty()) note += " It was removed from " + moved_from + ".";
  return note;
}

std::string AssignPad(Settings& s, std::size_t action, int slot, const std::string& id,
                      PadFamily family) {
  std::string& box = s.pad[action][static_cast<std::size_t>(slot)];
  const std::string previous = box;
  std::string note = PadLabel(id, family) + " now does " + kKeyActions[action].label + ".";
  for (std::size_t i = 0; i < kKeyActionCount; ++i) {
    for (auto& other : s.pad[i]) {
      if (other == id && &other != &box) {
        other = previous;
        if (i != action) {
          if (previous.empty()) {
            note += std::string(" It was removed from ") + kKeyActions[i].label + ".";
          } else {
            note += " " + PadLabel(previous, family) + " now does " + kKeyActions[i].label + ".";
          }
        }
      }
    }
  }
  box = id;
  return note;
}

LaunchCommand BuildLaunchCommand(const std::filesystem::path& root,
                                 const std::filesystem::path& exe_dir,
                                 const Settings& s,
                                 const std::vector<VulkanGpuInfo>& gpus,
                                 const std::filesystem::path& active_mods_manifest) {
  LaunchCommand cmd;
  const bool native60 = s.frame_rate_mode == kMode60;
  if (native60 && !s.vsync) {
    cmd.error = "60 FPS needs Guest V-Sync: turn it on in Graphics Settings.";
    return cmd;
  }
  const auto game_exe = FindGameExecutable(root, exe_dir);
  std::error_code ec;
  if (!std::filesystem::is_regular_file(game_exe, ec)) {
    cmd.error = "out/game/doax2 is missing: build or extract the game first.";
    return cmd;
  }
  const auto game_data = FindGameDataRoot(root);
  if (game_data.empty()) {
    cmd.error =
        "Game files not found: extract your disc into \"extracted game files here\" (or \"game\").";
    return cmd;
  }

  const auto bool_str = [](bool value) -> std::string { return value ? "true" : "false"; };
  const bool native_renderer = s.renderer == Renderer::kVulkanNative;

  cmd.executable = game_exe;
  cmd.working_dir = root;
  auto& args = cmd.args;
  args.push_back(game_exe.string());
  args.push_back("--game_data_root=" + game_data.string());
  args.push_back("--user_data_root=" + (root / "userdata").string());
  args.push_back("--gpu_plugin=xenos");
  args.push_back("--gpu_backend=vulkan");
  args.push_back("--vulkan_allow_present_mode_immediate=false");
  args.push_back("--vulkan_allow_present_mode_fifo_relaxed=false");
  const std::string gpu_flag = VulkanDeviceFlagValue(s.vulkan_gpu, gpus);
  if (!gpu_flag.empty()) {
    args.push_back("--vulkan_device=" + gpu_flag);
  }
  args.push_back("--window_width=" + FormatInt(s.width));
  args.push_back("--window_height=" + FormatInt(s.height));
  args.push_back("--video_mode_width=" + FormatInt(s.width));
  args.push_back("--video_mode_height=" + FormatInt(s.height));
  args.push_back("--resolution_scale=" + FormatInt(s.scale));
  args.push_back("--anisotropic_override=" + FormatInt(s.anisotropic));
  args.push_back("--native_2x_msaa=" + bool_str(s.native_2x_msaa));
  args.push_back("--doax2_native_markers=" + bool_str(native_renderer || s.msaa_off));
  args.push_back("--gpu_force_1x_msaa=" + bool_str(s.msaa_off));
  args.push_back("--gpu_native_tiling=" + bool_str(native_renderer));
  args.push_back("--gpu_native_clears=" + bool_str(native_renderer));
  args.push_back("--gpu_native_transfer_elision=" + bool_str(native_renderer));
  args.push_back("--d3d12_doax2_incremental_resolve=" + bool_str(native_renderer));
  args.push_back("--vsync=" + bool_str(s.vsync));
  args.push_back("--video_mode_refresh_rate=" + std::string(native60 ? "120" : "60"));
  args.push_back("--vblank_counter_rate_multiplier=1");
  args.push_back("--doax2_engine_60fps=" + bool_str(native60));
  args.push_back("--doax2_shadow_quality=" + std::string(s.shadows ? "3" : "0"));
  args.push_back("--doax2_music_volume_bridge=true");
  args.push_back("--gpu_allow_invalid_fetch_constants=true");
  args.push_back("--fullscreen=" + bool_str(s.fullscreen));
  args.push_back("--doax2_fps_overlay=" + bool_str(s.fps_overlay));
  args.push_back("--swap_post_effect=" + std::string(PostProcessAAName(s.post_process_aa)));
  args.push_back("--execute_unclipped_draw_vs_on_cpu=true");
  args.push_back("--execute_unclipped_draw_vs_on_cpu_with_scissor=true");
  args.push_back("--gpu_display_locked_vblank=true");
  args.push_back("--gpu_precise_vblank_timer=true");
  args.push_back("--present_ui_with_guest_frames=true");
  args.push_back("--doax2_native60_counter_scan=" + bool_str(s.diagnostics));
  args.push_back("--xmp_keep_song_across_playlists=" + bool_str(s.keep_song));
  args.push_back("--readback_resolve=fast");
  args.push_back("--readback_resolve_frame_only=true");
  args.push_back("--hires_resolve_capture=" + bool_str(s.hires_photos));
  args.push_back("--hires_resolve_capture_aspect=1.5");
  args.push_back("--hires_resolve_capture_fxaa=" + bool_str(s.photo_fxaa));
  args.push_back("--hires_resolve_capture_supersample=" + bool_str(s.photo_supersample));
  args.push_back("--doax2_hires_photos=" + bool_str(s.hires_photos));
  args.push_back("--doax2_money_multiplier=" + FormatInt(s.money_multiplier));
  args.push_back("--mnk_mode=" + bool_str(s.keyboard));
  args.push_back("--mnk_mouse=false");
  for (std::size_t i = 0; i < kKeyActionCount; ++i) {
    args.push_back(std::string("--keybind_") + kKeyActions[i].id + "=" + KeybindValue(s.keys[i]));
  }
  if (const std::string remap = PadRemapValue(s); !remap.empty()) {
    args.push_back("--pad_remap=" + remap);
  }
  if (native60) {
    args.push_back("--doax2_native60_tick_scale=0.5");
    args.push_back("--doax2_native60_menu_transition_scale=2");
    args.push_back("--doax2_native60_menu_window_scale=4");
    args.push_back("--doax2_native60_menu_repeat_scale=2");
  }
  const bool run_mods = s.mods_enabled && !s.mods_safe_mode && !active_mods_manifest.empty();
  args.push_back("--doax2_mods_enabled=" + bool_str(run_mods));
  if (run_mods) {
    const auto resolved_mods =
        doax2::ResolveModsDir(s.mods_dir, root, doax2::ResolveHomeDir());
    args.push_back("--doax2_mods_dir=" + resolved_mods.string());
    args.push_back("--doax2_mods_manifest=" + active_mods_manifest.string());
    args.push_back("--doax2_mods_allow_native_plugins=" +
                   bool_str(s.mods_allow_native_plugins));
    args.push_back("--doax2_mods_postfx_in_photos=" +
                   bool_str(s.mods_postfx_in_photos));
    args.push_back("--doax2_mods_vram_budget_mb=" +
                   FormatInt(std::clamp(s.mods_vram_budget_mb, 256, 8192)));
  }
  if (s.mods_dump_textures) {
    const auto dump_dir = s.mods_dump_dir.empty()
                              ? (root / "textures-dump")
                              : std::filesystem::path(s.mods_dump_dir);
    args.push_back("--doax2_mods_dump_textures=true");
    args.push_back("--doax2_mods_dump_dir=" + dump_dir.string());
    args.push_back(std::string("--doax2_mods_dump_format=") +
                   (AsciiEqualsIgnoreCase(s.mods_dump_format, "dds") ? "dds" : "png"));
  }
  return cmd;
}

}
