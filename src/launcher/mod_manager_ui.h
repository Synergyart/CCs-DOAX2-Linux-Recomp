#pragma once

#include <gdk/gdk.h>
#include <gtk/gtk.h>

#include <cstddef>
#include <filesystem>
#include <functional>
#include <string>
#include <vector>

#include "doax2_afs_catalog.h"
#include "launcher/config.h"
#include "launcher/draw.h"
#include "launcher/mod_core.h"
#include "launcher/mod_tools_ui.h"

namespace doax2_launcher {

class ModManagerUi {
 public:
  ModManagerUi() = default;
  ~ModManagerUi();

  ModManagerUi(const ModManagerUi&) = delete;
  ModManagerUi& operator=(const ModManagerUi&) = delete;

  void RefreshSummary(const std::filesystem::path& root, const Settings& settings);
  std::size_t ActiveCount() const { return enabled_count_; }
  void Open(const std::filesystem::path& root, const Settings& settings);
  void CycleFilter(int delta);
  void TriggerRescan(const std::filesystem::path& root, const Settings& settings);
  void OpenCreatorTools(const std::filesystem::path& root);
  bool IsModalOpen() const { return options_open_ || tools_modal_.IsOpen(); }
  bool IsTextEditing() const { return search_focused_ || tools_modal_.IsTextEditing(); }
  bool PrepareLaunchManifest(const std::filesystem::path& root, const Settings& settings,
                             std::filesystem::path& out_manifest, std::string& error);

  bool HandleScroll(double delta_y);
  bool HandleClickBeforeHit(int hit_id);
  bool HandleKey(guint keyval, const char* utf8_text, GtkWindow* parent, bool& leave_page);
  void Paint(DrawContext& ctx, const std::filesystem::path& root, Settings& settings,
             GtkWindow* parent, bool game_running,
             const std::function<void()>& persist_settings,
             const std::function<void()>& on_leave);

 private:
  enum class CategoryFilter : int {
    kAll = 0,
    kEnabled = 1,
    kTextures = 2,
    kAfs = 3,
    kLogic = 4,
    kShaders = 5
  };

  static bool MatchesCategory(const doax2_mods::ModEntry& mod, CategoryFilter filter);
  std::filesystem::path SelectedModDir() const;
  void Rescan(const std::filesystem::path& root, const Settings& settings,
              const std::string& select_id = {});
  void RebuildFilteredIndices();
  void LoadSelectedPreview();
  void SaveStateNow(const std::filesystem::path& root);
  void MoveMod(const std::filesystem::path& root, std::size_t scan_index, int delta);
  void DrawOptionsModal(DrawContext& ctx, const std::filesystem::path& root);
  void DrawInspector(DrawContext& ctx, const std::filesystem::path& root, GtkWindow* parent);

  doax2::AfsCatalog catalog_;
  doax2_mods::ModState state_;
  doax2_mods::ScanResult scan_;
  std::vector<std::size_t> filtered_;
  std::size_t enabled_count_ = 0;
  int selected_scan_index_ = -1;
  CategoryFilter filter_ = CategoryFilter::kAll;
  std::string search_;
  bool search_focused_ = false;
  int search_hit_ = -1;
  double list_scroll_ = 0.0;
  double list_max_scroll_ = 0.0;
  bool options_open_ = false;
  double options_scroll_ = 0.0;
  double options_max_scroll_ = 0.0;
  LoadedImage preview_image_;
  std::filesystem::path preview_loaded_path_;
  ModToolsModal tools_modal_;
  std::string note_;
  bool note_error_ = false;
};

}
