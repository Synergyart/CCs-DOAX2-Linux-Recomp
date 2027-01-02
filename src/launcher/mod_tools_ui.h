#pragma once

#include <gdk/gdk.h>
#include <gtk/gtk.h>

#include <filesystem>
#include <functional>
#include <string>
#include <vector>

#include "doax2_afs_catalog.h"
#include "launcher/config.h"
#include "launcher/draw.h"
#include "launcher/mod_core.h"

namespace doax2_launcher {

void DrawModCompactArrowPill(DrawContext& ctx, const RectF& r, bool up, bool active,
                             std::function<void()> action);

class ModToolsModal {
 public:
  enum class Tab { kCreatorTools, kArchiveBrowser };

  bool IsOpen() const { return open_; }
  bool IsTextEditing() const { return open_ && (search_focused_ || template_name_focused_); }
  void Open(Tab initial_tab, const std::filesystem::path& root,
            const std::filesystem::path& selected_mod_dir);
  void CycleTab(int delta);
  void Close() {
    open_ = false;
    search_focused_ = false;
    template_name_focused_ = false;
  }

  bool HandleScroll(double delta_y);
  bool HandleClickBeforeHit(int hit_id);
  bool HandleKey(guint keyval, const char* utf8_text);
  void Paint(DrawContext& ctx, const std::filesystem::path& root, Settings& settings,
             GtkWindow* parent, const std::function<void()>& persist_settings,
             const std::function<void(const std::filesystem::path&)>& on_mods_changed);

 private:
  void ReloadCatalog(const std::filesystem::path& root);
  void RebuildFilteredRows();
  void ExtractSelectedRow(const std::filesystem::path& root, GtkWindow* parent,
                          bool into_selected_mod,
                          const std::function<void(const std::filesystem::path&)>& on_mods_changed);
  void PaintCreatorTools(DrawContext& ctx, const std::filesystem::path& root, Settings& settings,
                         GtkWindow* parent, const std::function<void()>& persist_settings,
                         const std::function<void(const std::filesystem::path&)>& on_mods_changed);
  void PaintArchiveBrowser(
      DrawContext& ctx, const std::filesystem::path& root, GtkWindow* parent,
      const std::function<void(const std::filesystem::path&)>& on_mods_changed);

  bool open_ = false;
  Tab tab_ = Tab::kCreatorTools;
  std::filesystem::path root_;
  doax2::AfsCatalog catalog_;
  bool catalog_loaded_ = false;
  int partition_filter_ = -1;
  std::string search_;
  bool search_focused_ = false;
  int search_hit_ = -1;
  std::vector<std::size_t> filtered_indices_;
  int selected_row_ = -1;
  double scroll_ = 0.0;
  double max_scroll_ = 0.0;
  std::filesystem::path selected_mod_dir_;
  std::string template_name_;
  bool template_name_focused_ = false;
  int template_name_hit_ = -1;
  doax2_mods::ModTemplateKind template_kind_ = doax2_mods::ModTemplateKind::kStandard;
  std::string note_;
  bool note_error_ = false;
};

}
