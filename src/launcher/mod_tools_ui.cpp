#include "launcher/mod_tools_ui.h"

#include <gdk/gdkkeysyms.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <utility>
#include <vector>

#include "doax2_paths.h"
#include "launcher/host.h"

namespace doax2_launcher {

namespace {

constexpr double kRowH = 38.0;
constexpr double kWheelStep = 114.0;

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

bool HandleTextInputKey(guint keyval, const char* utf8_text, std::string& field, bool& focused,
                        std::size_t max_len, bool& text_changed) {
  text_changed = false;
  if (keyval == GDK_KEY_Left || keyval == GDK_KEY_Right || keyval == GDK_KEY_Up ||
      keyval == GDK_KEY_Down) {
    return true;
  }
  if (keyval == GDK_KEY_BackSpace) {
    if (!field.empty()) {
      field.pop_back();
      text_changed = true;
    }
    return true;
  }
  if (keyval == GDK_KEY_Return || keyval == GDK_KEY_KP_Enter) {
    focused = false;
    return true;
  }
  text_changed = AppendPrintableText(field, utf8_text, max_len);
  return text_changed;
}

int DrawTextInputBox(DrawContext& ctx, const RectF& box, const std::string& text,
                     const char* placeholder, bool focused, double font_size,
                     std::function<void()> on_focus, double right_pad = 14.0) {
  cairo_t* cr = ctx.cr;
  const int hit = AddHit(ctx, box, std::move(on_focus));
  DrawGlassWell(cr, box, 10.0, focused || hit == ctx.focus);
  const std::string shown = text.empty() && !focused ? std::string(placeholder)
                                                     : (text + (focused ? "|" : ""));
  DrawSingleLine(cr, shown,
                 RectF{box.x + 14.0, box.y, std::max(16.0, box.w - 14.0 - right_pad), box.h},
                 font_size, false, text.empty() ? kTextMuted : kTextPrimary, false);
  return hit;
}

void DrawArchiveRowBg(cairo_t* cr, const RectF& rr, bool selected, bool hovered, bool focused,
                      bool alt_row) {
  constexpr double kRadius = 8.0;
  RoundedRectPath(cr, rr, kRadius);
  if (selected) {
    SetVerticalGradient(cr, rr.y, rr.y + rr.h, WithAlpha(kPillBlueTop, 212),
                        WithAlpha(kPillBlueBot, 224));
  } else if (hovered || focused) {
    SetVerticalGradient(cr, rr.y, rr.y + rr.h, Color{176, 52, 72, 110}, Color{190, 32, 46, 76});
  } else {
    SetSourceColor(cr, alt_row ? Color{96, 28, 34, 52} : Color{56, 18, 24, 38});
  }
  cairo_fill(cr);

  if (selected || hovered || focused) {
    RoundedRectPath(cr, rr, kRadius);
    SetSourceColor(cr, selected ? kPillBlueRim : Color{190, 200, 224, 246});
    cairo_set_line_width(cr, selected ? 1.8 : 1.3);
    cairo_stroke(cr);
  }
  if (focused) {
    RoundedRectPath(cr, RectF{rr.x - 2.0, rr.y - 2.0, rr.w + 4.0, rr.h + 4.0}, kRadius + 2.0);
    SetSourceColor(cr, Color{112, 92, 198, 255});
    cairo_set_line_width(cr, 3.0);
    cairo_stroke(cr);
  }
}

}

void DrawModCompactArrowPill(DrawContext& ctx, const RectF& r, bool up, bool active,
                             std::function<void()> action) {
  cairo_t* cr = ctx.cr;
  const int id = AddHit(ctx, r, active ? std::move(action) : std::function<void()>{}, {}, active);
  const bool hover = active && (id == ctx.hover || id == ctx.focus);
  const double rad = std::min(r.w, r.h) * 0.46;
  RoundedRectPath(cr, RectF{r.x + 0.8, r.y + 2.2, r.w, r.h}, rad);
  SetSourceColor(cr, Color{68, 4, 8, 16});
  cairo_fill(cr);
  RoundedRectPath(cr, r, rad);
  if (hover) {
    SetVerticalGradient(cr, r.y, r.y + r.h, kPillBlueTop, kPillBlueBot);
  } else if (active) {
    SetVerticalGradient(cr, r.y, r.y + r.h, kPillSilverTop, kPillSilverBot);
  } else {
    SetVerticalGradient(cr, r.y, r.y + r.h, kPillSmokeTop, kPillSmokeBot);
  }
  cairo_fill(cr);
  cairo_save(cr);
  RoundedRectPath(cr, RectF{r.x + 1.0, r.y + 1.0, std::max(1.0, r.w - 2.0),
                            std::max(1.0, r.h - 2.0)},
                  std::max(1.0, rad - 1.0));
  cairo_clip(cr);
  SetVerticalGradient(cr, r.y, r.y + r.h * 0.50, Color{132, 255, 255, 255},
                      Color{12, 232, 244, 255});
  cairo_rectangle(cr, r.x, r.y, r.w, r.h * 0.50);
  cairo_fill(cr);
  cairo_restore(cr);
  RoundedRectPath(cr, r, rad);
  SetSourceColor(cr, hover ? kPillBlueRim : (active ? kPillSilverRimTop : Color{188, 200, 218, 236}));
  cairo_set_line_width(cr, hover ? 1.9 : 1.45);
  cairo_stroke(cr);
  if (id == ctx.focus) {
    RoundedRectPath(cr, RectF{r.x - 2.5, r.y - 2.5, r.w + 5.0, r.h + 5.0}, rad + 2.5);
    SetSourceColor(cr, Color{112, 92, 198, 255});
    cairo_set_line_width(cr, 3.0);
    cairo_stroke(cr);
  }
  const double cx = r.x + r.w * 0.5;
  const double cy = r.y + r.h * 0.5;
  const double tw = std::min(r.w, r.h) * 0.28;
  const double th = std::min(r.w, r.h) * 0.22;
  auto tri = [&](double ox, double oy) {
    cairo_new_path(cr);
    cairo_move_to(cr, cx + ox, cy + (up ? -th : th) + oy);
    cairo_line_to(cr, cx + tw + ox, cy + (up ? th : -th) + oy);
    cairo_line_to(cr, cx - tw + ox, cy + (up ? th : -th) + oy);
    cairo_close_path(cr);
  };
  tri(1.0, 1.4);
  SetSourceColor(cr, Color{180, 4, 8, 16});
  cairo_fill(cr);
  tri(0.0, 0.0);
  SetSourceColor(cr, active ? kTextPrimary : kTextMuted);
  cairo_fill(cr);
}

void ModToolsModal::Open(Tab initial_tab, const std::filesystem::path& root,
                         const std::filesystem::path& selected_mod_dir) {
  open_ = true;
  tab_ = initial_tab;
  root_ = root;
  selected_mod_dir_ = selected_mod_dir;
  search_focused_ = false;
  template_name_focused_ = false;
  note_.clear();
  note_error_ = false;
  ReloadCatalog(root);
}

void ModToolsModal::CycleTab(int delta) {
  if (!open_ || delta == 0) return;
  search_focused_ = false;
  template_name_focused_ = false;
  tab_ = (tab_ == Tab::kCreatorTools) ? Tab::kArchiveBrowser : Tab::kCreatorTools;
  if (tab_ == Tab::kArchiveBrowser && !catalog_loaded_ && !root_.empty()) {
    ReloadCatalog(root_);
  }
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
    bool changed = false;
    return HandleTextInputKey(keyval, utf8_text, template_name_, template_name_focused_, 48,
                              changed);
  }
  if (search_focused_) {
    bool changed = false;
    const bool handled =
        HandleTextInputKey(keyval, utf8_text, search_, search_focused_, 64, changed);
    if (changed) RebuildFilteredRows();
    return handled;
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

  DrawGlassCardHeader(cr, RectF{92.0, 126.0, 1416.0, 44.0}, "CREATE MOD TEMPLATE", 20.5,
                      HAlign::kNear);
  DrawGlassPanel(cr, RectF{92.0, 176.0, 1416.0, 84.0}, 12.0, 188);

  template_name_hit_ = DrawTextInputBox(
      ctx, RectF{112.0, 192.0, 470.0, 52.0}, template_name_,
      "Type new mod name (e.g. Photo Studio)...", template_name_focused_, 19.5, [this] {
        template_name_focused_ = true;
        search_focused_ = false;
      });

  DrawSelector(
      ctx, RectF{600.0, 192.0, 440.0, 52.0}, doax2_mods::ModTemplateKindLabel(template_kind_),
      [this](int dir) {
        int cur = static_cast<int>(template_kind_);
        StepOption(cur, std::vector<int>{0, 1, 2}, dir);
        template_kind_ = static_cast<doax2_mods::ModTemplateKind>(cur);
      },
      false);

  DrawGlassPill(ctx, RectF{1058.0, 192.0, 430.0, 52.0}, "CREATE TEMPLATE", 21.0,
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

  DrawGlassCardHeader(cr, RectF{92.0, 276.0, 1416.0, 44.0},
                      "TEXTURE DUMPER & RENDERER MOD SETTINGS", 20.5, HAlign::kNear);
  DrawGlassPanel(cr, RectF{92.0, 326.0, 1416.0, 432.0}, 12.0, 188);

  double y = 342.0;
  const double row_step = 82.0;

  DrawStyledText(cr, "Dump Seen Textures", RectF{116.0, y, 510.0, 50.0}, 22.0, TextStyle::kBold,
                 kTextPrimary, HAlign::kNear, VAlign::kCenter, true);
  DrawToggle(ctx, RectF{648.0, y, 172.0, 50.0}, &settings.mods_dump_textures);
  const auto dump_dir = settings.mods_dump_dir.empty()
                            ? (root / "textures-dump")
                            : std::filesystem::path(settings.mods_dump_dir);
  DrawGlassPill(ctx, RectF{844.0, y, 296.0, 50.0}, "OPEN DUMP FOLDER", 18.5,
                [root, dump_dir] { OpenFolder(root, dump_dir); }, ButtonStyle::kNormal);
  DrawGlassPill(ctx, RectF{1156.0, y, 328.0, 50.0}, "CHOOSE DUMP FOLDER...", 18.0,
                [this, parent, &settings, persist_settings] {
                  const auto chosen = PickFolderDialog(parent, "Choose texture dump folder");
                  if (!chosen.empty()) {
                    settings.mods_dump_dir = chosen.string();
                    if (persist_settings) persist_settings();
                    note_ = "Dump folder set to " + settings.mods_dump_dir;
                    note_error_ = false;
                  }
                },
                ButtonStyle::kNormal);
  y += row_step;

  DrawGlassDivider(cr, 114.0, 1486.0, y - 16.0);
  DrawStyledText(cr, "Texture Dump Format", RectF{116.0, y, 510.0, 50.0}, 22.0, TextStyle::kBold,
                 kTextPrimary, HAlign::kNear, VAlign::kCenter, true);
  const bool raw_dds = AsciiEqualsIgnoreCase(settings.mods_dump_format, "dds");
  DrawSelector(ctx, RectF{648.0, y, 420.0, 50.0}, raw_dds ? "Raw DDS" : "PNG (Auto DDS)",
               [&settings](int) {
                 settings.mods_dump_format =
                     AsciiEqualsIgnoreCase(settings.mods_dump_format, "dds") ? "png" : "dds";
               });
  y += row_step;

  DrawGlassDivider(cr, 114.0, 1486.0, y - 16.0);
  DrawStyledText(cr, "Apply Post-FX to Hi-Res Photos", RectF{116.0, y, 510.0, 50.0}, 22.0,
                 TextStyle::kBold, kTextPrimary, HAlign::kNear, VAlign::kCenter, true);
  DrawToggle(ctx, RectF{648.0, y, 172.0, 50.0}, &settings.mods_postfx_in_photos);
  y += row_step;

  DrawGlassDivider(cr, 114.0, 1486.0, y - 16.0);
  DrawStyledText(cr, "HD Texture VRAM Budget", RectF{116.0, y, 510.0, 50.0}, 22.0, TextStyle::kBold,
                 kTextPrimary, HAlign::kNear, VAlign::kCenter, true);
  DrawSelector(ctx, RectF{648.0, y, 420.0, 50.0}, FormatInt(settings.mods_vram_budget_mb) + " MB",
               [&settings](int dir) {
                 StepOption(settings.mods_vram_budget_mb,
                            std::vector<int>{512, 1024, 2048, 4096}, dir);
               });
  y += row_step;

  DrawGlassDivider(cr, 114.0, 1486.0, y - 16.0);
  DrawStyledText(cr, "Allow Native .so Plugins (Advanced)", RectF{116.0, y, 510.0, 50.0}, 22.0,
                 TextStyle::kBold, kTropicalCoral, HAlign::kNear, VAlign::kCenter, true);
  DrawGlassPill(
      ctx, RectF{648.0, y, 224.0, 50.0},
      settings.mods_allow_native_plugins ? "ENABLED" : "DISABLED", 19.5,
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
      settings.mods_allow_native_plugins ? ButtonStyle::kDanger : ButtonStyle::kUnselected);
  DrawStyledText(cr, "Requires per-file SHA-256 approval in Inspector",
                 RectF{892.0, y, 592.0, 50.0}, 16.5, TextStyle::kBoldItalic, kTextSecondary,
                 HAlign::kNear, VAlign::kCenter, true);
}

void ModToolsModal::PaintArchiveBrowser(
    DrawContext& ctx, const std::filesystem::path& root, GtkWindow* parent,
    const std::function<void(const std::filesystem::path&)>& on_mods_changed) {
  cairo_t* cr = ctx.cr;
  if (!catalog_loaded_) {
    DrawGlassWell(cr, RectF{160.0, 210.0, 1280.0, 360.0}, 14.0, false);
    DrawText(cr,
             "Archive index (userdata/cache/afs_catalog.tsv) has not been generated yet.\n\n"
             "Launch DOAX2 once (or run scripts/extract-afs-catalog.py) to index all 3,944 "
             "human-readable archive paths for 1-click extraction.",
             RectF{200.0, 252.0, 1200.0, 180.0}, 22.0, false, kTextSecondary);
    DrawGlassPill(ctx, RectF{640.0, 466.0, 320.0, 56.0}, "RESCAN INDEX", 21.0,
                  [this, root] { ReloadCatalog(root); }, ButtonStyle::kSelected);
    return;
  }

  double px = 92.0;
  const auto pill = [&](const std::string& label, int id, double w) {
    DrawGlassPill(ctx, RectF{px, 124.0, w, 38.0}, label, 15.5,
                  [this, id] {
                    partition_filter_ = id;
                    scroll_ = 0.0;
                    RebuildFilteredRows();
                  },
                  partition_filter_ == id ? ButtonStyle::kSelected : ButtonStyle::kNormal);
    px += w + 8.0;
  };
  pill("ALL", -1, 74.0);
  for (const auto& part : doax2::kAfsPartitions) {
    const std::string stem = StemFromArchive(part.archive_name);
    pill(stem, static_cast<int>(part.ptid), stem.size() >= 6 ? 114.0 : 96.0);
  }

  const RectF search_box{92.0, 172.0, 796.0, 44.0};
  search_hit_ = DrawTextInputBox(ctx, search_box, search_,
                                 "Search 3,944 AFS entries by path, name, or FID...",
                                 search_focused_, 18.5,
                                 [this] {
                                   search_focused_ = true;
                                   template_name_focused_ = false;
                                 },
                                 search_.empty() ? 14.0 : 106.0);
  if (!search_.empty()) {
    DrawGlassPill(ctx, RectF{search_box.x + search_box.w - 94.0, search_box.y + 6.0, 88.0, 32.0},
                  "CLEAR", 13.5,
                  [this] {
                    search_.clear();
                    search_focused_ = false;
                    scroll_ = 0.0;
                    RebuildFilteredRows();
                  },
                  ButtonStyle::kUnselected);
  }

  DrawStyledText(cr, std::to_string(filtered_indices_.size()) + " entries",
                 RectF{908.0, 172.0, 220.0, 44.0}, 18.5, TextStyle::kBold, kAccentLabel,
                 HAlign::kNear, VAlign::kCenter, true);
  if (!selected_mod_dir_.empty()) {
    DrawStyledText(cr, "Target Mod: " + selected_mod_dir_.filename().string(),
                   RectF{1136.0, 172.0, 372.0, 44.0}, 16.5, TextStyle::kBoldItalic, kTextSecondary,
                   HAlign::kFar, VAlign::kCenter, true);
  }

  const RectF table_well{92.0, 226.0, 1416.0, 468.0};
  DrawGlassWell(cr, table_well, 12.0, false);

  DrawStyledText(cr, "ARCHIVE", RectF{112.0, 230.0, 134.0, 28.0}, 14.5, TextStyle::kBold,
                 kAccentLabel, HAlign::kNear, VAlign::kCenter, true, 0.5);
  DrawStyledText(cr, "FID", RectF{252.0, 230.0, 74.0, 28.0}, 14.5, TextStyle::kBold, kAccentLabel,
                 HAlign::kNear, VAlign::kCenter, true, 0.5);
  DrawStyledText(cr, "READABLE PATH", RectF{334.0, 230.0, 932.0, 28.0}, 14.5, TextStyle::kBold,
                 kAccentLabel, HAlign::kNear, VAlign::kCenter, true, 0.5);
  DrawStyledText(cr, "SLAB CAP", RectF{1276.0, 230.0, 158.0, 28.0}, 14.5, TextStyle::kBold,
                 kAccentLabel, HAlign::kFar, VAlign::kCenter, true, 0.5);
  DrawGlassDivider(cr, 102.0, 1498.0, 260.0);

  const RectF view{102.0, 264.0, 1344.0, 422.0};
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
    DrawArchiveRowBg(cr, rr, selected, hit == ctx.hover, hit == ctx.focus, (idx % 2u) == 1u);

    const auto& row = all[filtered_indices_[idx]];
    const auto* part = doax2::FindAfsPartitionById(row.ptid);
    const std::string arch = part ? std::string(part->archive_name) : std::to_string(row.ptid);
    const std::uint32_t slab = doax2::GetAfsEntrySlabBudget(row.ptid, row.fid);
    DrawSingleLine(cr, arch, RectF{112.0, rr.y, 134.0, rr.h}, 16.5, true, kTextSecondary, false);
    DrawSingleLine(cr, FormatInt(row.fid), RectF{252.0, rr.y, 74.0, rr.h}, 16.5, true,
                   kTropicalGold, false);
    DrawSingleLine(cr, row.rel_path, RectF{334.0, rr.y, 932.0, rr.h}, 16.5, false, kTextPrimary,
                   false);
    DrawText(cr, FormatBytesShort(slab), RectF{1276.0, rr.y, 158.0, rr.h}, 15.5, false, kTextMuted,
             HAlign::kFar, VAlign::kCenter, false);
  }
  cairo_restore(cr);

  if (max_scroll_ > 0.0) {
    DrawModCompactArrowPill(ctx, RectF{1456.0, 266.0, 40.0, 32.0}, true, scroll_ > 0.5,
                            [this] { scroll_ = std::clamp(scroll_ - kRowH * 8.0, 0.0, max_scroll_); });
    DrawGlassScrollbar(ctx, RectF{1471.0, 306.0, 10.0, 336.0}, scroll_, max_scroll_, view.h);
    DrawModCompactArrowPill(ctx, RectF{1456.0, 650.0, 40.0, 32.0}, false, scroll_ + 0.5 < max_scroll_,
                            [this] { scroll_ = std::clamp(scroll_ + kRowH * 8.0, 0.0, max_scroll_); });
  }

  const bool can_extract =
      selected_row_ >= 0 && selected_row_ < static_cast<int>(filtered_indices_.size());
  DrawGlassPill(ctx, RectF{92.0, 708.0, 392.0, 52.0}, "EXTRACT TO SELECTED MOD", 18.5,
                [this, root, parent, on_mods_changed] {
                  ExtractSelectedRow(root, parent, true, on_mods_changed);
                },
                (can_extract && !selected_mod_dir_.empty()) ? ButtonStyle::kAccent
                                                            : ButtonStyle::kUnselected);
  DrawGlassPill(ctx, RectF{500.0, 708.0, 330.0, 52.0}, "EXTRACT TO FOLDER...", 18.5,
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
  root_ = root;
  search_hit_ = -1;
  template_name_hit_ = -1;

  const RectF card{64.0, 32.0, 1472.0, 796.0};
  BeginModalCard(ctx, card, [this] { Close(); }, 236);

  DrawGlassPill(ctx, RectF{92.0, 52.0, 290.0, 50.0}, "CREATOR TOOLS", 19.5,
                [this] {
                  tab_ = Tab::kCreatorTools;
                  search_focused_ = false;
                },
                tab_ == Tab::kCreatorTools ? ButtonStyle::kSelected : ButtonStyle::kNormal);
  DrawGlassPill(ctx, RectF{396.0, 52.0, 310.0, 50.0}, "ARCHIVE BROWSER", 19.5,
                [this, root] {
                  tab_ = Tab::kArchiveBrowser;
                  template_name_focused_ = false;
                  if (!catalog_loaded_) ReloadCatalog(root);
                },
                tab_ == Tab::kArchiveBrowser ? ButtonStyle::kSelected : ButtonStyle::kNormal);

  const XboxGlyph glyph_b = XboxGlyph::kB;
  DrawGlassPill(ctx, RectF{1278.0, 52.0, 230.0, 50.0}, "CLOSE", 20.0, [this] { Close(); },
                ButtonStyle::kNormal, false, {}, {}, &glyph_b);
  DrawGlassDivider(ctx.cr, 92.0, 1508.0, 114.0);

  if (tab_ == Tab::kCreatorTools) {
    PaintCreatorTools(ctx, root, settings, parent, persist_settings, on_mods_changed);
  } else {
    PaintArchiveBrowser(ctx, root, parent, on_mods_changed);
  }

  if (!note_.empty()) {
    const RectF note_box{92.0, 772.0, 1416.0, 40.0};
    if (note_error_) {
      RoundedRectPath(ctx.cr, note_box, 10.0);
      SetSourceColor(ctx.cr, Color{196, 124, 28, 42});
      cairo_fill(ctx.cr);
      RoundedRectPath(ctx.cr, note_box, 10.0);
      SetSourceColor(ctx.cr, Color{220, 255, 160, 168});
      cairo_set_line_width(ctx.cr, 1.4);
      cairo_stroke(ctx.cr);
    } else {
      DrawGlassWell(ctx.cr, note_box, 10.0, false);
    }
    DrawSingleLine(ctx.cr, note_,
                   RectF{note_box.x + 14.0, note_box.y, note_box.w - 28.0, note_box.h}, 16.5, true,
                   note_error_ ? kTextPrimary : kStatusOk, false);
  }

  DrawXboxLegendBar(
      ctx,
      {
          {XboxGlyph::kA, "Select", {}},
          {XboxGlyph::kB, "Close", [this] { Close(); }},
          {XboxGlyph::kLB, "Creator Tools", [this] { CycleTab(-1); }},
          {XboxGlyph::kRB, "Archive Browser", [this] { CycleTab(+1); }},
      },
      tab_ == Tab::kCreatorTools ? "Creator Tools" : "AFS Archive Browser");
}

}
