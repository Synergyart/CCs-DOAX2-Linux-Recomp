#pragma once

#include <filesystem>
#include <functional>
#include <memory>
#include <string>
#include <utility>
#include <vector>

#include "launcher/config.h"
#include "launcher/draw.h"
#include "launcher/input_controller.h"

namespace doax2_launcher {

enum class Page { kMain, kSettings, kGraphics, kInput, kPhotos, kSaveEditor, kMods };

struct InfoPopup {
  std::string title;
  std::string text;
};

struct PageEnv {
  const std::filesystem::path& root;
  Settings& settings;
  const std::vector<std::pair<int, int>>& modes;
  const std::vector<VulkanGpuInfo>& gpus;
  const LoadedImage& logo;
  const LoadedImage& controller;
  const LoadedImage& example_supersample;
  const LoadedImage& example_fxaa;
  const std::string& status;
  bool status_error = false;
  InputController& input;
  std::function<void(Page)> navigate;
  std::function<void()> launch_game;
  std::function<void()> open_save_editor;
  std::function<void()> open_mods;
  std::string mods_button_label;
  std::function<void()> persist_settings;
  std::function<void()> queue_redraw;
};

void PaintMain(DrawContext& ctx, const PageEnv& env);
void PaintSettings(DrawContext& ctx, const PageEnv& env);
void PaintPhotos(DrawContext& ctx, const PageEnv& env);
void PaintGraphics(DrawContext& ctx, const PageEnv& env);
void PaintInput(DrawContext& ctx, const PageEnv& env);
void DrawInfoPopupOverlay(DrawContext& ctx, std::unique_ptr<InfoPopup>& info);

}
