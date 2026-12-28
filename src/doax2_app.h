#pragma once

#include <clocale>
#include <filesystem>
#include <functional>
#include <initializer_list>
#include <optional>
#include <string>
#include <string_view>
#include <utility>

#include <rex/cvar.h>
#include <rex/filesystem.h>
#include <rex/rex_app.h>

#include "doax2_fps_telemetry.h"
#include "doax2_paths.h"

class Doax2App : public rex::ReXApp {
 public:
  using rex::ReXApp::ReXApp;

  static std::unique_ptr<rex::ui::WindowedApp> Create(
      rex::ui::WindowedAppContext& ctx) {
    return std::unique_ptr<Doax2App>(new Doax2App(ctx, "doax2",
        PPCImageConfig));
  }

  void OnConfigurePaths(rex::PathConfig& paths) override {
    std::setlocale(LC_NUMERIC, "C");
    const auto root = doax2::ResolveInstallRootFrom(
        rex::filesystem::GetExecutableFolder(), std::filesystem::current_path());
    if (paths.game_data_root.empty()) {
      std::error_code ec;
      for (const auto& candidate : {
               root / "extracted game files here",
               root / "game",
               std::filesystem::current_path() / "extracted game files here",
               std::filesystem::current_path() / "game",
           }) {
        if (std::filesystem::is_regular_file(
                rex::filesystem::ResolveCaseInsensitiveSegment(candidate, "default.xex"), ec)) {
          paths.game_data_root = candidate;
          break;
        }
      }
    }
    if (rex::cvar::GetFlagSource("user_data_root") == rex::cvar::Source::kDefault) {
      std::error_code ec;
      const auto portable_user = root / "userdata";
      if (std::filesystem::is_directory(portable_user, ec)) {
        paths.user_data_root = portable_user;
        if (rex::cvar::GetFlagSource("cache_root") == rex::cvar::Source::kDefault) {
          paths.cache_root = portable_user / "cache";
        }
      }
    }
  }

  void OnPreSetup(rex::RuntimeConfig& config) override {
    if (config.gpu_plugin.empty() &&
        rex::cvar::GetFlagSource("gpu_plugin") == rex::cvar::Source::kDefault) {
      config.gpu_plugin = "xenos";
      rex::cvar::SetFlagByName("gpu_plugin", "xenos");
    }
    ApplyDefaults({
        {"gpu_backend", "vulkan"},
        {"vulkan_allow_present_mode_immediate", "false"},
        {"vulkan_allow_present_mode_fifo_relaxed", "false"},
        {"present_ui_with_guest_frames", "true"},
        {"doax2_native_markers", "true"},
        {"doax2_music_volume_bridge", "true"},
    });
  }

  std::optional<rex::PathConfig> OnFinalizePaths(
      const rex::PathConfig& defaults,
      std::function<void(rex::PathConfig)> resume) override {
    (void)resume;
    ApplyDefaults({
        {"gpu_native_tiling", "true"},
        {"gpu_native_clears", "true"},
        {"gpu_native_transfer_elision", "true"},
        {"d3d12_doax2_incremental_resolve", "true"},
        {"execute_unclipped_draw_vs_on_cpu", "true"},
        {"execute_unclipped_draw_vs_on_cpu_with_scissor", "true"},
        {"gpu_allow_invalid_fetch_constants", "true"},
        {"gpu_display_locked_vblank", "true"},
        {"gpu_precise_vblank_timer", "true"},
        {"readback_resolve", "fast"},
        {"readback_resolve_frame_only", "true"},
    });
    return defaults;
  }

  void OnLoadXexImage(std::string& xex_image) override {
    if (xex_image != "game:\\default.xex") return;
    std::error_code ec;
    const auto matched =
        rex::filesystem::ResolveCaseInsensitiveSegment(game_data_root(), "default.xex");
    if (std::filesystem::is_regular_file(matched, ec)) {
      xex_image = "game:\\" + matched.filename().string();
    }
  }

  void OnPostSetup() override {
    SetGuestFrameStats([] {
      rex::ui::FrameStats stats;
      stats.fps = Doax2EngineFramesPerSecond();
      stats.frame_time_ms = stats.fps > 0.0 ? 1000.0 / stats.fps : 0.0;
      stats.frame_count = Doax2EngineFrameCount();
      return stats;
    });
  }

 private:
  static void ApplyDefaults(
      std::initializer_list<std::pair<std::string_view, std::string_view>> defaults) {
    for (const auto& [name, value] : defaults) {
      if (rex::cvar::GetFlagInfo(name) != nullptr &&
          rex::cvar::GetFlagSource(name) == rex::cvar::Source::kDefault) {
        rex::cvar::SetFlagByName(name, value);
      }
    }
  }
};
