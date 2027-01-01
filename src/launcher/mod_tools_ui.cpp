#include "launcher/mod_tools_ui.h"

#include <gdk/gdkkeysyms.h>

#include <algorithm>
#include <cmath>
#include <vector>

#include "doax2_paths.h"
#include "launcher/host.h"

namespace doax2_launcher {

namespace {

constexpr double kRowH = 40.0;
constexpr double kWheelStep = 120.0;

std::filesystem::path PickFolderDialog(GtkWindow* parent, const char* title) {
  std::filesystem::path result;
  GtkFileChooserNative* native = gtk_file_chooser_native_new(
      title, parent, GTK_FILE_CHOOSER_ACTION_SELECT_FOLDER, "Select", "Cancel");
  if (gtk_native_dialog_run(GTK_NATIVE_DIALOG(native)) == GTK_RESPONSE_ACCEPT) {
    if (char* chosen = gtk_file_chooser_get_filename(GTK_FILE_CHOOSER(native))) {
      result = std::filesystem::path(chosen);
      g_free(chosen);
    }
  }
  g_object_unref(native);
  return result;
}

bool ConfirmNativePluginsDialog(GtkWindow* parent) {
  GtkWidget* dlg = gtk_message_dialog_new(
      parent, GTK_DIALOG_MODAL, GTK_MESSAGE_WARNING, GTK_BUTTONS_NONE,
      "Allowing native .so plugins lets approved mods run native Linux code inside DOAX2. "
      "Only approve .so files from sources you trust. Each plugin still requires individual "
      "SHA-256 approval before loading. Enable native plugin support?");
  gtk_window_set_title(GTK_WINDOW(dlg), "Native Plugin Security Warning");
  gtk_dialog_add_buttons(GTK_DIALOG(dlg), "Cancel", GTK_RESPONSE_CANCEL, "Enable",
                         GTK_RESPONSE_YES, nullptr);
  const gint resp = gtk_dialog_run(GTK_DIALOG(dlg));
  gtk_widget_destroy(dlg);
  return resp == GTK_RESPONSE_YES;
}

std::string FormatBytesShort(std::uint32_t bytes) {
  if (bytes == 0) return "Dynamic";
  if (bytes >= 1024u * 1024u) {
    char buf[32];
    std::snprintf(buf, sizeof(buf), "%.2f MB", static_cast<double>(bytes) / (1024.0 * 1024.0));
    return buf;
  }
  return FormatInt(static_cast<int>(bytes / 1024u)) + " KB";
}

std::string StemFromArchive(std::string_view archive_name) {
  const std::size_t dot = archive_name.rfind('.');
  return dot == std::string_view::npos ? std::string(archive_name)
                                       : std::string(archive_name.substr(0, dot));
}

bool AppendPrintableText(std::string& dst, const char* utf8_text, std::size_t max_len) {
  if (!utf8_text || !*utf8_text) return false;
  bool changed = false;
  for (const unsigned char* p = reinterpret_cast<const unsigned char*>(utf8_text); *p; ++p) {
    if (*p >= 0x20u && *p != 0x7Fu && dst.size() < max_len) {
      dst.push_back(static_cast<char>(*p));
      changed = true;
    }
  }
  return changed;
}

int DrawTextInputBox(DrawContext& ctx, const RectF& box, const std::string& text,
                     const char* placeholder, bool focused, double font_size,
                     std::function<void()> on_focus) {
  cairo_t* cr = ctx.cr;
  const int hit = AddHit(ctx, box, std::move(on_focus));
  RoundedRectPath(cr, box, 14.0);
  SetSourceColor(cr, focused ? Color{230, 18, 84, 152} : Color{210, 6, 30, 74});
  cairo_fill(cr);
  RoundedRectPath(cr, box, 14.0);
  SetSourceColor(cr, focused ? kLime : Color{140, 160, 210, 255});
  cairo_set_line_width(cr, focused ? 2.5 : 1.8);
  cairo_stroke(cr);
  const std::string shown = text.empty() && !focused ? std::string(placeholder)
                                                     : (text + (focused ? "|" : ""));
  DrawSingleLine(cr, shown, RectF{box.x + 14.0, box.y, box.w - 28.0, box.h}, font_size, false,
                 text.empty() ? kSoftText : kWhite);
  return hit;
}

}

void ModToolsModal::Open(Tab initial_tab, const std::filesystem::path& root,
                         const std::filesystem::path& selected_mod_dir) {
  open_ = true;
  tab_ = initial_tab;
  selected_mod_dir_ = selected_mod_dir;
  search_focused_ = false;
  template_name_focused_ = false;
  note_.clear();
  note_error_ = false;
  ReloadCatalog(root);
}

void ModToolsModal::ReloadCatalog(const std::filesystem::path& root) {
  const auto tsv = root / "userdata" / "cache" / "afs_catalog.tsv";
  catalog_loaded_ = catalog_.LoadFromTsv(tsv) && catalog_.size() > 0;
  RebuildFilteredRows();
}

void ModToolsModal::RebuildFilteredRows() {
  filtered_indices_.clear();
  const auto& all = catalog_.rows();
  const std::string query = TrimWhitespace(search_);
  for (std::size_t i = 0; i < all.size(); ++i) {
    const auto& row = all[i];
    if (partition_filter_ >= 0 && static_cast<int>(row.ptid) != partition_filter_) continue;
    if (!query.empty()) {
      const std::string fid_str = FormatInt(row.fid);
      if (!AsciiContainsIgnoreCase(row.rel_path, query) &&
          !AsciiContainsIgnoreCase(row.basename, query) &&
          fid_str.find(query) == std::string::npos) {
        continue;
      }
    }
    filtered_indices_.push_back(i);
  }
  if (selected_row_ >= static_cast<int>(filtered_indices_.size())) {
    selected_row_ = filtered_indices_.empty() ? -1 : 0;
  }
  scroll_ = std::clamp(scroll_, 0.0, std::max(0.0, max_scroll_));
}

bool ModToolsModal::HandleScroll(double delta_y) {
  if (!open_ || tab_ != Tab::kArchiveBrowser) return false;
  if (max_scroll_ <= 0.0) return false;
  scroll_ = std::clamp(scroll_ + delta_y * kWheelStep, 0.0, max_scroll_);
  return true;
}

bool ModToolsModal::HandleClickBeforeHit(int hit_id) {
  if (!open_) return false;
  if (search_focused_ && hit_id != search_hit_) search_focused_ = false;
  if (template_name_focused_ && hit_id != template_name_hit_) template_name_focused_ = false;
  return false;
}

bool ModToolsModal::HandleKey(guint keyval, const char* utf8_text) {
  if (!open_) return false;
  if (keyval == GDK_KEY_Escape) {
    if (search_focused_ || template_name_focused_) {
      search_focused_ = false;
      template_name_focused_ = false;
    } else {
      Close();
    }
    return true;
  }
  if (template_name_focused_) {
    if (keyval == GDK_KEY_BackSpace) {
      if (!template_name_.empty()) template_name_.pop_back();
      return true;
    }
    if (keyval == GDK_KEY_Return || keyval == GDK_KEY_KP_Enter) {
      template_name_focused_ = false;
      return true;
    }
    return AppendPrintableText(template_name_, utf8_text, 48);
  }
  if (search_focused_) {
    if (keyval == GDK_KEY_BackSpace) {
      if (!search_.empty()) {
        search_.pop_back();
        RebuildFilteredRows();
      }
      return true;
    }
    if (keyval == GDK_KEY_Return || keyval == GDK_KEY_KP_Enter) {
      search_focused_ = false;
      return true;
    }
    if (AppendPrintableText(search_, utf8_text, 64)) {
      RebuildFilteredRows();
      return true;
    }
  }
  return false;
}

void ModToolsModal::ExtractSelectedRow(
    const std::filesystem::path& root, GtkWindow* parent, bool into_selected_mod,
    const std::function<void(const std::filesystem::path&)>& on_mods_changed) {
  if (selected_row_ < 0 || selected_row_ >= static_cast<int>(filtered_indices_.size())) {
    note_ = "Select an archive entry first.";
    note_error_ = true;
    return;
  }
  const auto game_data = FindGameDataRoot(root);
  if (game_data.empty()) {
    note_ = "Game files not found in game/ or extracted game files here/.";
    note_error_ = true;
    return;
  }
  const auto& row = catalog_.rows()[filtered_indices_[static_cast<std::size_t>(selected_row_)]];
  const auto* part = doax2::FindAfsPartitionById(row.ptid);
  if (!part) {
    note_ = "Unknown archive partition.";
    note_error_ = true;
    return;
  }

  const std::string out_name =
      row.basename.empty() ? (FormatInt(row.fid) + ".bin") : row.basename;
  std::filesystem::path dest;
  if (into_selected_mod) {
    if (selected_mod_dir_.empty()) {
      note_ = "Select a mod in the Mods list first.";
      note_error_ = true;
      return;
    }
    dest = selected_mod_dir_ / "afs" / StemFromArchive(part->archive_name) / out_name;
  } else {
    const auto chosen = PickFolderDialog(parent, "Choose destination folder for extracted file");
    if (chosen.empty()) return;
    dest = chosen / out_name;
  }

  doax2::AfsExtractResult res;
  std::string err;
  if (doax2::ExtractVanillaAfsEntry(game_data, row.ptid, row.fid, dest, res, err)) {
    note_ = "Extracted " + out_name + " (" + std::to_string(res.bytes_written) + " B) to " +
            res.output_path.string();
    note_error_ = false;
    if (into_selected_mod && on_mods_changed) on_mods_changed({});
  } else {
    note_ = "Extract failed: " + err;
    note_error_ = true;
  }
}

void ModToolsModal::PaintCreatorTools(
    DrawContext& ctx, const std::filesystem::path& root, Settings& settings, GtkWindow* parent,
    const std::function<void()>& persist_settings,
    const std::function<void(const std::filesystem::path&)>& on_mods_changed) {
  cairo_t* cr = ctx.cr;
  DrawText(cr, "CREATE MOD TEMPLATE", RectF{120.0, 128.0, 500.0, 34.0}, 23.0, true, kAccentLabel,
           HAlign::kNear);

  template_name_hit_ = DrawTextInputBox(
      ctx, RectF{120.0, 170.0, 460.0, 52.0}, template_name_,
      "Type new mod name (e.g. Photo Studio)...", template_name_focused_, 20.0, [this] {
        template_name_focused_ = true;
        search_focused_ = false;
      });

  DrawSelector(
      ctx, RectF{600.0, 170.0, 430.0, 52.0}, doax2_mods::ModTemplateKindLabel(template_kind_),
      [this](int dir) {
        int cur = static_cast<int>(template_kind_);
        StepOption(cur, std::vector<int>{0, 1, 2}, dir);
        template_kind_ = static_cast<doax2_mods::ModTemplateKind>(cur);
      },
      false);

  DrawButton(ctx, RectF{1050.0, 170.0, 430.0, 52.0}, "CREATE TEMPLATE", 22.0,
             [this, root, &settings, on_mods_changed] {
               const auto mods_dir =
                   doax2::ResolveModsDir(settings.mods_dir, root, doax2::ResolveHomeDir());
               const std::string chosen_name =
                   template_name_.empty()
                       ? (template_kind_ == doax2_mods::ModTemplateKind::kPhotoStudio
                              ? "Photo Studio Free-Cam"
                              : (template_kind_ == doax2_mods::ModTemplateKind::kPostFx
                                     ? "Custom Post-FX Preset"
                                     : "My DOAX2 Mod"))
                       : template_name_;
               std::filesystem::path created;
               std::string err;
               if (doax2_mods::CreateModTemplate(mods_dir, chosen_name, created, err,
                                                 template_kind_)) {
                 note_ = "Created template at " + created.string();
                 note_error_ = false;
                 template_name_.clear();
                 template_name_focused_ = false;
                 if (on_mods_changed) on_mods_changed(created);
               } else {
                 note_ = err;
                 note_error_ = true;
               }
             },
             ButtonStyle::kAccent);

  SetSourceColor(cr, Color{80, 160, 210, 255});
  cairo_set_line_width(cr, 1.5);
  cairo_move_to(cr, 120.0, 244.0);
  cairo_line_to(cr, 1480.0, 244.0);
  cairo_stroke(cr);

  DrawText(cr, "TEXTURE DUMPER & RENDERER MOD SETTINGS", RectF{120.0, 258.0, 800.0, 34.0}, 23.0,
           true, kAccentLabel, HAlign::kNear);

  double y = 306.0;
  const double row_step = 74.0;

  DrawText(cr, "Dump Seen Textures", RectF{120.0, y, 520.0, 52.0}, 24.0, true, kWhite,
           HAlign::kNear);
  DrawToggle(ctx, RectF{660.0, y, 172.0, 52.0}, &settings.mods_dump_textures);
  const auto dump_dir = settings.mods_dump_dir.empty()
                            ? (root / "textures-dump")
                            : std::filesystem::path(settings.mods_dump_dir);
  DrawButton(ctx, RectF{860.0, y, 290.0, 52.0}, "OPEN DUMP FOLDER", 20.0,
             [root, dump_dir] { OpenFolder(root, dump_dir); });
  DrawButton(ctx, RectF{1170.0, y, 310.0, 52.0}, "CHOOSE DUMP FOLDER...", 19.0,
             [this, parent, &settings, persist_settings] {
               const auto chosen = PickFolderDialog(parent, "Choose texture dump folder");
               if (!chosen.empty()) {
                 settings.mods_dump_dir = chosen.string();
                 if (persist_settings) persist_settings();
                 note_ = "Dump folder set to " + settings.mods_dump_dir;
                 note_error_ = false;
               }
             });
  y += row_step;

  DrawText(cr, "Texture Dump Format", RectF{120.0, y, 520.0, 52.0}, 24.0, true, kWhite,
           HAlign::kNear);
  const bool raw_dds = AsciiEqualsIgnoreCase(settings.mods_dump_format, "dds");
  DrawSelector(ctx, RectF{660.0, y, 420.0, 52.0}, raw_dds ? "Raw DDS" : "PNG (Auto DDS)",
               [&settings](int) {
                 settings.mods_dump_format =
                     AsciiEqualsIgnoreCase(settings.mods_dump_format, "dds") ? "png" : "dds";
               });
  y += row_step;

  DrawText(cr, "Apply Post-FX to Hi-Res Photos", RectF{120.0, y, 520.0, 52.0}, 24.0, true, kWhite,
           HAlign::kNear);
  DrawToggle(ctx, RectF{660.0, y, 172.0, 52.0}, &settings.mods_postfx_in_photos);
  y += row_step;

  DrawText(cr, "HD Texture VRAM Budget", RectF{120.0, y, 520.0, 52.0}, 24.0, true, kWhite,
           HAlign::kNear);
  DrawSelector(ctx, RectF{660.0, y, 420.0, 52.0}, FormatInt(settings.mods_vram_budget_mb) + " MB",
               [&settings](int dir) {
                 StepOption(settings.mods_vram_budget_mb,
                            std::vector<int>{512, 1024, 2048, 4096}, dir);
               });
  y += row_step;

  DrawText(cr, "Allow Native .so Plugins (Advanced)", RectF{120.0, y, 520.0, 52.0}, 24.0, true,
           kErrorText, HAlign::kNear);
  DrawButton(ctx, RectF{660.0, y, 220.0, 52.0},
             settings.mods_allow_native_plugins ? "ENABLED" : "DISABLED", 21.0,
             [this, parent, &settings, persist_settings] {
               if (!settings.mods_allow_native_plugins) {
                 if (ConfirmNativePluginsDialog(parent)) {
                   settings.mods_allow_native_plugins = true;
                   if (persist_settings) persist_settings();
                   note_ = "Native .so plugin support enabled (per-file SHA-256 approval required).";
                   note_error_ = false;
                 }
               } else {
                 settings.mods_allow_native_plugins = false;
                 if (persist_settings) persist_settings();
                 note_ = "Native .so plugin support disabled.";
                 note_error_ = false;
               }
             },
             settings.mods_allow_native_plugins ? ButtonStyle::kAccent : ButtonStyle::kUnselected);
}

void ModToolsModal::PaintArchiveBrowser(
    DrawContext& ctx, const std::filesystem::path& root, GtkWindow* parent,
    const std::function<void(const std::filesystem::path&)>& on_mods_changed) {
  cairo_t* cr = ctx.cr;
  if (!catalog_loaded_) {
    DrawText(cr,
             "Archive index (userdata/cache/afs_catalog.tsv) has not been generated yet.\n\n"
             "Launch DOAX2 once (or run scripts/extract-afs-catalog.py) to index all 3,944 "
             "human-readable archive paths for 1-click extraction.",
             RectF{160.0, 260.0, 1280.0, 220.0}, 24.0, false, kLightText);
    DrawButton(ctx, RectF{640.0, 500.0, 320.0, 62.0}, "RESCAN INDEX", 24.0,
               [this, root] { ReloadCatalog(root); });
    return;
  }

  double px = 120.0;
  const auto pill = [&](const std::string& label, int id, double w) {
    DrawButton(ctx, RectF{px, 122.0, w, 38.0}, label, 16.0,
               [this, id] {
                 partition_filter_ = id;
                 scroll_ = 0.0;
                 RebuildFilteredRows();
               },
               partition_filter_ == id ? ButtonStyle::kSelected : ButtonStyle::kUnselected);
    px += w + 8.0;
  };
  pill("ALL", -1, 74.0);
  for (const auto& part : doax2::kAfsPartitions) {
    const std::string stem = StemFromArchive(part.archive_name);
    pill(stem, static_cast<int>(part.ptid), stem.size() >= 6 ? 114.0 : 96.0);
  }

  search_hit_ = DrawTextInputBox(ctx, RectF{120.0, 172.0, 740.0, 44.0}, search_,
                                 "Search 3,944 AFS entries by path, name, or FID...",
                                 search_focused_, 19.0, [this] {
                                   search_focused_ = true;
                                   template_name_focused_ = false;
                                 });

  DrawText(cr, std::to_string(filtered_indices_.size()) + " entries",
           RectF{880.0, 172.0, 220.0, 44.0}, 19.0, true, kAccentLabel, HAlign::kNear);

  DrawText(cr, "ARCHIVE", RectF{132.0, 224.0, 130.0, 28.0}, 15.5, true, kAccentLabel, HAlign::kNear);
  DrawText(cr, "FID", RectF{266.0, 224.0, 70.0, 28.0}, 15.5, true, kAccentLabel, HAlign::kNear);
  DrawText(cr, "READABLE PATH", RectF{344.0, 224.0, 910.0, 28.0}, 15.5, true, kAccentLabel,
           HAlign::kNear);
  DrawText(cr, "SLAB CAP", RectF{1264.0, 224.0, 160.0, 28.0}, 15.5, true, kAccentLabel,
           HAlign::kFar);

  const RectF view{120.0, 254.0, 1316.0, 468.0};
  const double total_h = static_cast<double>(filtered_indices_.size()) * kRowH;
  max_scroll_ = std::max(0.0, total_h - view.h);
  scroll_ = std::clamp(scroll_, 0.0, max_scroll_);

  const auto& all = catalog_.rows();
  const std::size_t first = static_cast<std::size_t>(std::floor(scroll_ / kRowH));
  const std::size_t visible = static_cast<std::size_t>(std::ceil(view.h / kRowH)) + 2;
  const std::size_t last = std::min(filtered_indices_.size(), first + visible);

  cairo_save(cr);
  cairo_rectangle(cr, view.x, view.y, view.w, view.h);
  cairo_clip(cr);
  for (std::size_t idx = first; idx < last; ++idx) {
    const double ry = view.y + static_cast<double>(idx) * kRowH - scroll_;
    const RectF rr{view.x, ry + 2.0, view.w, kRowH - 4.0};
    const bool selected = static_cast<int>(idx) == selected_row_;
    const int hit = AddHit(ctx, rr, [this, idx] { selected_row_ = static_cast<int>(idx); });
    const bool hover = hit == ctx.hover;
    RoundedRectPath(cr, rr, 10.0);
    SetSourceColor(cr, selected ? Color{210, 28, 114, 198}
                                : (hover ? Color{150, 24, 92, 164} : Color{110, 6, 30, 74}));
    cairo_fill(cr);

    const auto& row = all[filtered_indices_[idx]];
    const auto* part = doax2::FindAfsPartitionById(row.ptid);
    const std::string arch = part ? std::string(part->archive_name) : std::to_string(row.ptid);
    const std::uint32_t slab = doax2::GetAfsEntrySlabBudget(row.ptid, row.fid);
    DrawSingleLine(cr, arch, RectF{132.0, rr.y, 130.0, rr.h}, 17.5, true, kLightText);
    DrawSingleLine(cr, FormatInt(row.fid), RectF{266.0, rr.y, 70.0, rr.h}, 17.5, true, kLime);
    DrawSingleLine(cr, row.rel_path, RectF{344.0, rr.y, 910.0, rr.h}, 17.5, false, kWhite);
    DrawText(cr, FormatBytesShort(slab), RectF{1264.0, rr.y, 160.0, rr.h}, 16.5, false, kSoftText,
             HAlign::kFar, VAlign::kCenter, false);
  }
  cairo_restore(cr);

  if (max_scroll_ > 0.0) {
    const RectF track{1452.0, 294.0, 12.0, 388.0};
    SetSourceColor(cr, Color{70, 160, 210, 255});
    cairo_rectangle(cr, track.x, track.y, track.w, track.h);
    cairo_fill(cr);
    const double thumb_h = std::max(44.0, track.h * view.h / (view.h + max_scroll_));
    const double thumb_y = track.y + (track.h - thumb_h) * (scroll_ / max_scroll_);
    RoundedRectPath(cr, RectF{track.x - 2.0, thumb_y, track.w + 4.0, thumb_h}, 8.0);
    SetSourceColor(cr, Color{230, 200, 230, 255});
    cairo_fill(cr);
    DrawButton(ctx, RectF{1438.0, 254.0, 40.0, 34.0}, "\xE2\x96\xB2", 16.0, [this] {
      scroll_ = std::clamp(scroll_ - kRowH * 8.0, 0.0, max_scroll_);
    });
    DrawButton(ctx, RectF{1438.0, 688.0, 40.0, 34.0}, "\xE2\x96\xBC", 16.0, [this] {
      scroll_ = std::clamp(scroll_ + kRowH * 8.0, 0.0, max_scroll_);
    });
  }

  const bool can_extract =
      selected_row_ >= 0 && selected_row_ < static_cast<int>(filtered_indices_.size());
  DrawButton(
      ctx, RectF{120.0, 740.0, 390.0, 56.0}, "EXTRACT TO SELECTED MOD", 20.0,
      [this, root, parent, on_mods_changed] {
        ExtractSelectedRow(root, parent, true, on_mods_changed);
      },
      (can_extract && !selected_mod_dir_.empty()) ? ButtonStyle::kAccent
                                                  : ButtonStyle::kUnselected);
  DrawButton(
      ctx, RectF{526.0, 740.0, 340.0, 56.0}, "EXTRACT TO FOLDER...", 20.0,
      [this, root, parent, on_mods_changed] {
        ExtractSelectedRow(root, parent, false, on_mods_changed);
      },
      can_extract ? ButtonStyle::kNormal : ButtonStyle::kUnselected);
}

void ModToolsModal::Paint(
    DrawContext& ctx, const std::filesystem::path& root, Settings& settings, GtkWindow* parent,
    const std::function<void()>& persist_settings,
    const std::function<void(const std::filesystem::path&)>& on_mods_changed) {
  if (!open_) return;
  search_hit_ = -1;
  template_name_hit_ = -1;
  const RectF card{80.0, 40.0, 1440.0, 820.0};
  BeginModalCard(ctx, card, [this] { Close(); });

  DrawButton(ctx, RectF{120.0, 58.0, 290.0, 50.0}, "CREATOR TOOLS", 21.0,
             [this] { tab_ = Tab::kCreatorTools; },
             tab_ == Tab::kCreatorTools ? ButtonStyle::kSelected : ButtonStyle::kUnselected);
  DrawButton(ctx, RectF{426.0, 58.0, 310.0, 50.0}, "ARCHIVE BROWSER", 21.0,
             [this, root] {
               tab_ = Tab::kArchiveBrowser;
               if (!catalog_loaded_) ReloadCatalog(root);
             },
             tab_ == Tab::kArchiveBrowser ? ButtonStyle::kSelected : ButtonStyle::kUnselected);
  DrawButton(ctx, RectF{1240.0, 58.0, 240.0, 50.0}, "CLOSE", 22.0, [this] { Close(); });

  if (tab_ == Tab::kCreatorTools) {
    PaintCreatorTools(ctx, root, settings, parent, persist_settings, on_mods_changed);
  } else {
    PaintArchiveBrowser(ctx, root, parent, on_mods_changed);
  }

  if (!note_.empty()) {
    DrawSingleLine(ctx.cr, note_, RectF{120.0, 804.0, 1360.0, 40.0}, 18.0, true,
                   note_error_ ? kErrorText : kLime);
  }
}

}
