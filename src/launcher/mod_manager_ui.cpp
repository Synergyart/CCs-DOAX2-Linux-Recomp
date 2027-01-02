#include "launcher/mod_manager_ui.h"

#include <gdk/gdkkeysyms.h>

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <iterator>
#include <utility>

#include "doax2_paths.h"
#include "launcher/host.h"

namespace doax2_launcher {

namespace {

constexpr double kModRowH = 72.0;
constexpr double kModWheelStep = 144.0;
constexpr int kMaxPreviewDim = 2048;

std::filesystem::path ChooseModsFolderDialog(GtkWindow* parent) {
  std::filesystem::path result;
  GtkFileChooserNative* native = gtk_file_chooser_native_new(
      "Choose Mods Folder", parent, GTK_FILE_CHOOSER_ACTION_SELECT_FOLDER, "Select", "Cancel");
  if (gtk_native_dialog_run(GTK_NATIVE_DIALOG(native)) == GTK_RESPONSE_ACCEPT) {
    if (char* chosen = gtk_file_chooser_get_filename(GTK_FILE_CHOOSER(native))) {
      result = std::filesystem::path(chosen);
      g_free(chosen);
    }
  }
  g_object_unref(native);
  return result;
}

std::string CompactModsPath(const std::filesystem::path& path, const std::filesystem::path& root) {
  std::error_code ec;
  const auto default_dir = std::filesystem::weakly_canonical(root / "mods", ec);
  const auto norm_path = std::filesystem::weakly_canonical(path, ec);
  if (!default_dir.empty() && !norm_path.empty() && norm_path == default_dir) {
    return "mods";
  }
  const auto home = doax2::ResolveHomeDir();
  if (!home.empty()) {
    const std::string p = path.string();
    const std::string h = home.string();
    if (p == h) return "~";
    if (p.size() > h.size() && p.compare(0, h.size(), h) == 0 && p[h.size()] == '/') {
      return "~" + p.substr(h.size());
    }
  }
  return path.string();
}

bool ConfirmApproveNativePlugin(GtkWindow* parent, const doax2_mods::ModEntry& mod) {
  std::string body = "Mod \"" + mod.name + "\" contains native Linux .so plugin code:\n\n";
  for (const auto& [rel, sha] : mod.native_so_sha256) {
    body += rel + "\nSHA-256: " + sha.substr(0, 24) + "...\n";
  }
  body += "\nNative plugins execute arbitrary native code inside DOAX2. Only approve plugins from "
          "trusted authors. Any change to the .so file automatically revokes trust.";
  GtkWidget* dlg = gtk_message_dialog_new(parent, GTK_DIALOG_MODAL, GTK_MESSAGE_WARNING,
                                          GTK_BUTTONS_NONE, "%s", body.c_str());
  gtk_window_set_title(GTK_WINDOW(dlg), "Approve Native .so Plugin");
  gtk_dialog_add_buttons(GTK_DIALOG(dlg), "Cancel", GTK_RESPONSE_CANCEL, "Approve SHA-256",
                         GTK_RESPONSE_YES, nullptr);
  const gint resp = gtk_dialog_run(GTK_DIALOG(dlg));
  gtk_widget_destroy(dlg);
  return resp == GTK_RESPONSE_YES;
}

LoadedImage LoadBoundedPreview(const std::filesystem::path& path) {
  LoadedImage out;
  if (path.empty()) return out;
  std::ifstream in(path, std::ios::binary);
  if (!in) return out;
  std::vector<std::uint8_t> bytes((std::istreambuf_iterator<char>(in)),
                                  std::istreambuf_iterator<char>());
  if (bytes.empty() || bytes.size() > 2u * 1024u * 1024u) return out;
  GdkPixbuf* pixbuf = DecodePixbuf(bytes.data(), bytes.size());
  if (!pixbuf) return out;
  const int w = gdk_pixbuf_get_width(pixbuf);
  const int h = gdk_pixbuf_get_height(pixbuf);
  if (w > 0 && h > 0 && w <= kMaxPreviewDim && h <= kMaxPreviewDim) {
    out.width = w;
    out.height = h;
    out.surface = gdk_cairo_surface_create_from_pixbuf(pixbuf, 1, nullptr);
  }
  g_object_unref(pixbuf);
  return out;
}

void DrawGlassListRow(cairo_t* cr, const RectF& rr, double radius, bool selected, bool hovered,
                      bool focused) {
  RoundedRectPath(cr, rr, radius);
  if (selected) {
    SetVerticalGradient(cr, rr.y, rr.y + rr.h, WithAlpha(kPillBlueTop, 214),
                        WithAlpha(kPillBlueBot, 224));
  } else if (hovered || focused) {
    SetVerticalGradient(cr, rr.y, rr.y + rr.h, Color{186, 54, 72, 108}, Color{198, 34, 48, 76});
  } else {
    SetVerticalGradient(cr, rr.y, rr.y + rr.h, Color{154, 38, 46, 66}, Color{176, 24, 30, 46});
  }
  cairo_fill(cr);

  cairo_save(cr);
  RoundedRectPath(cr, RectF{rr.x + 1.0, rr.y + 1.0, std::max(1.0, rr.w - 2.0),
                            std::max(1.0, rr.h - 2.0)},
                  std::max(1.0, radius - 1.0));
  cairo_clip(cr);
  SetVerticalGradient(cr, rr.y, rr.y + rr.h * 0.48,
                      Color{static_cast<std::uint8_t>(selected ? 92 : (hovered ? 50 : 28)), 255,
                            255, 255},
                      Color{0, 232, 244, 255});
  cairo_rectangle(cr, rr.x, rr.y, rr.w, rr.h * 0.48);
  cairo_fill(cr);
  cairo_restore(cr);

  RoundedRectPath(cr, rr, radius);
  if (selected) {
    SetSourceColor(cr, kPillBlueRim);
    cairo_set_line_width(cr, 2.0);
  } else if (hovered || focused) {
    SetSourceColor(cr, Color{216, 206, 232, 252});
    cairo_set_line_width(cr, 1.7);
  } else {
    SetSourceColor(cr, Color{134, 206, 220, 240});
    cairo_set_line_width(cr, 1.25);
  }
  cairo_stroke(cr);

  if (focused) {
    RoundedRectPath(cr, RectF{rr.x - 2.5, rr.y - 2.5, rr.w + 5.0, rr.h + 5.0}, radius + 2.5);
    SetSourceColor(cr, Color{112, 92, 198, 255});
    cairo_set_line_width(cr, 3.5);
    cairo_stroke(cr);
  }
}

void DrawPreviewFrame(cairo_t* cr, const RectF& pic, const LoadedImage& img) {
  constexpr double kRadius = 10.0;
  RoundedRectPath(cr, RectF{pic.x + 1.0, pic.y + 4.0, pic.w, pic.h}, kRadius);
  SetSourceColor(cr, Color{76, 4, 8, 16});
  cairo_fill(cr);

  cairo_save(cr);
  RoundedRectPath(cr, pic, kRadius);
  cairo_clip(cr);
  SetVerticalGradient(cr, pic.y, pic.y + pic.h, Color{220, 20, 26, 40}, Color{236, 12, 16, 26});
  cairo_rectangle(cr, pic.x, pic.y, pic.w, pic.h);
  cairo_fill(cr);

  if (img.surface && img.width > 0 && img.height > 0) {
    const double pad = 4.0;
    const double iw = static_cast<double>(img.width);
    const double ih = static_cast<double>(img.height);
    const double fit = std::min((pic.w - pad * 2.0) / iw, (pic.h - pad * 2.0) / ih);
    const double dw = iw * fit;
    const double dh = ih * fit;
    DrawImageFit(cr, img, RectF{pic.x + (pic.w - dw) * 0.5, pic.y + (pic.h - dh) * 0.5, dw, dh});
  }

  SetVerticalGradient(cr, pic.y, pic.y + pic.h * 0.34, Color{62, 255, 255, 255},
                      Color{0, 232, 244, 255});
  cairo_rectangle(cr, pic.x, pic.y, pic.w, pic.h * 0.34);
  cairo_fill(cr);
  cairo_restore(cr);

  RoundedRectPath(cr, RectF{pic.x - 0.8, pic.y - 0.8, pic.w + 1.6, pic.h + 1.6}, kRadius + 0.8);
  SetSourceColor(cr, kGlassBorderOuter);
  cairo_set_line_width(cr, 1.3);
  cairo_stroke(cr);

  RoundedRectPath(cr, pic, kRadius);
  SetVerticalGradient(cr, pic.y, pic.y + pic.h, Color{248, 250, 255, 255},
                      Color{202, 198, 214, 234});
  cairo_set_line_width(cr, 2.0);
  cairo_stroke(cr);
}

}

ModManagerUi::~ModManagerUi() { preview_image_.Reset(); }

void ModManagerUi::RefreshSummary(const std::filesystem::path& root, const Settings& settings) {
  catalog_.LoadFromTsv(root / "userdata" / "cache" / "afs_catalog.tsv");
  state_ = doax2_mods::LoadModState(root);
  if (!settings.mods_profile.empty() && doax2_mods::FindProfile(state_, settings.mods_profile)) {
    state_.active_profile = settings.mods_profile;
  }
  const auto mods_dir = doax2::ResolveModsDir(settings.mods_dir, root, doax2::ResolveHomeDir());
  scan_ = doax2_mods::DiscoverMods(mods_dir, state_, catalog_, true);
  doax2_mods::AnalyzeConflictsAndDiagnostics(scan_, catalog_, true);
  enabled_count_ = 0;
  for (const auto& m : scan_.mods) {
    if (m.enabled && m.valid) ++enabled_count_;
  }
}

std::filesystem::path ModManagerUi::SelectedModDir() const {
  if (selected_scan_index_ >= 0 && selected_scan_index_ < static_cast<int>(scan_.mods.size())) {
    return scan_.mods[static_cast<std::size_t>(selected_scan_index_)].root_dir;
  }
  return {};
}

void ModManagerUi::Open(const std::filesystem::path& root, const Settings& settings) {
  options_open_ = false;
  tools_modal_.Close();
  search_focused_ = false;
  note_.clear();
  note_error_ = false;
  Rescan(root, settings);
}

void ModManagerUi::CycleFilter(int delta) {
  if (delta == 0) return;
  if (tools_modal_.IsOpen()) {
    tools_modal_.CycleTab(delta);
    return;
  }
  if (options_open_) return;
  constexpr int kFilterCount = 6;
  int idx = static_cast<int>(filter_);
  idx = (idx + (delta % kFilterCount) + kFilterCount) % kFilterCount;
  filter_ = static_cast<CategoryFilter>(idx);
  list_scroll_ = 0.0;
  RebuildFilteredIndices();
}

void ModManagerUi::TriggerRescan(const std::filesystem::path& root, const Settings& settings) {
  if (options_open_ || tools_modal_.IsOpen()) return;
  Rescan(root, settings);
  note_ = "Rescanned: " + std::to_string(scan_.mods.size()) + " mod(s) found.";
  note_error_ = false;
}

void ModManagerUi::OpenCreatorTools(const std::filesystem::path& root) {
  if (options_open_ || tools_modal_.IsOpen()) return;
  search_focused_ = false;
  tools_modal_.Open(ModToolsModal::Tab::kCreatorTools, root, SelectedModDir());
}

void ModManagerUi::Rescan(const std::filesystem::path& root, const Settings& settings,
                          const std::string& select_id) {
  std::string keep_id = select_id;
  if (keep_id.empty() && selected_scan_index_ >= 0 &&
      selected_scan_index_ < static_cast<int>(scan_.mods.size())) {
    keep_id = scan_.mods[static_cast<std::size_t>(selected_scan_index_)].id;
  }
  RefreshSummary(root, settings);
  selected_scan_index_ = -1;
  for (std::size_t i = 0; i < scan_.mods.size(); ++i) {
    if (!keep_id.empty() && scan_.mods[i].id == keep_id) {
      selected_scan_index_ = static_cast<int>(i);
      break;
    }
  }
  if (selected_scan_index_ < 0 && !scan_.mods.empty()) {
    selected_scan_index_ = 0;
  }
  RebuildFilteredIndices();
  LoadSelectedPreview();
}

bool ModManagerUi::MatchesCategory(const doax2_mods::ModEntry& mod, CategoryFilter filter) {
  switch (filter) {
    case CategoryFilter::kEnabled:
      return mod.enabled;
    case CategoryFilter::kTextures:
      return mod.has_textures;
    case CategoryFilter::kAfs:
      return mod.has_afs || mod.has_files;
    case CategoryFilter::kLogic:
      return mod.has_patches || mod.has_scripts;
    case CategoryFilter::kShaders:
      return mod.has_postfx || mod.has_guest_shaders;
    case CategoryFilter::kAll:
      return true;
  }
  return true;
}

void ModManagerUi::RebuildFilteredIndices() {
  filtered_.clear();
  const std::string q = TrimWhitespace(search_);
  for (std::size_t i = 0; i < scan_.mods.size(); ++i) {
    const auto& mod = scan_.mods[i];
    if (!MatchesCategory(mod, filter_)) continue;
    if (!q.empty() && !AsciiContainsIgnoreCase(mod.name, q) &&
        !AsciiContainsIgnoreCase(mod.id, q) && !AsciiContainsIgnoreCase(mod.author, q)) {
      continue;
    }
    filtered_.push_back(i);
  }
  list_scroll_ = std::clamp(list_scroll_, 0.0, std::max(0.0, list_max_scroll_));
}

void ModManagerUi::LoadSelectedPreview() {
  std::filesystem::path wanted;
  if (selected_scan_index_ >= 0 && selected_scan_index_ < static_cast<int>(scan_.mods.size())) {
    wanted = scan_.mods[static_cast<std::size_t>(selected_scan_index_)].preview_path;
  }
  if (wanted == preview_loaded_path_) return;
  preview_image_.Reset();
  preview_loaded_path_ = wanted;
  if (!wanted.empty()) {
    preview_image_ = LoadBoundedPreview(wanted);
  }
}

void ModManagerUi::SaveStateNow(const std::filesystem::path& root) {
  doax2_mods::SyncProfileFromScan(state_, scan_);
  enabled_count_ = 0;
  for (const auto& m : scan_.mods) {
    if (m.enabled && m.valid) ++enabled_count_;
  }
  std::string err;
  if (!doax2_mods::SaveModState(root, state_, err)) {
    note_ = "Could not save config/mods.toml: " + err;
    note_error_ = true;
  }
}

void ModManagerUi::MoveMod(const std::filesystem::path& root, std::size_t scan_index, int delta) {
  const int target = static_cast<int>(scan_index) + delta;
  if (target < 0 || target >= static_cast<int>(scan_.mods.size())) return;
  std::swap(scan_.mods[scan_index], scan_.mods[static_cast<std::size_t>(target)]);
  if (selected_scan_index_ == static_cast<int>(scan_index)) {
    selected_scan_index_ = target;
  } else if (selected_scan_index_ == target) {
    selected_scan_index_ = static_cast<int>(scan_index);
  }
  doax2_mods::AnalyzeConflictsAndDiagnostics(scan_, catalog_, true);
  SaveStateNow(root);
  RebuildFilteredIndices();
}

bool ModManagerUi::PrepareLaunchManifest(const std::filesystem::path& root,
                                         const Settings& settings,
                                         std::filesystem::path& out_manifest,
                                         std::string& error) {
  out_manifest.clear();
  error.clear();
  if (!settings.mods_enabled || settings.mods_safe_mode) {
    return true;
  }
  RefreshSummary(root, settings);
  return doax2_mods::WriteActiveModsManifest(root, scan_, state_,
                                             settings.mods_allow_native_plugins, out_manifest,
                                             error);
}

bool ModManagerUi::HandleScroll(double delta_y) {
  if (tools_modal_.IsOpen()) return tools_modal_.HandleScroll(delta_y);
  if (options_open_) {
    if (options_max_scroll_ <= 0.0) return false;
    options_scroll_ = std::clamp(options_scroll_ + delta_y * 90.0, 0.0, options_max_scroll_);
    return true;
  }
  if (list_max_scroll_ <= 0.0) return false;
  list_scroll_ = std::clamp(list_scroll_ + delta_y * kModWheelStep, 0.0, list_max_scroll_);
  return true;
}

bool ModManagerUi::HandleClickBeforeHit(int hit_id) {
  if (tools_modal_.IsOpen()) return tools_modal_.HandleClickBeforeHit(hit_id);
  if (search_focused_ && hit_id != search_hit_) search_focused_ = false;
  return false;
}

bool ModManagerUi::HandleKey(guint keyval, const char* utf8_text, GtkWindow*, bool& leave_page) {
  leave_page = false;
  if (tools_modal_.IsOpen()) return tools_modal_.HandleKey(keyval, utf8_text);
  if (options_open_) {
    if (keyval == GDK_KEY_Escape) {
      options_open_ = false;
      return true;
    }
    return false;
  }
  if (search_focused_) {
    if (keyval == GDK_KEY_Escape || keyval == GDK_KEY_Return || keyval == GDK_KEY_KP_Enter) {
      search_focused_ = false;
      return true;
    }
    if (keyval == GDK_KEY_Left || keyval == GDK_KEY_Right || keyval == GDK_KEY_Up ||
        keyval == GDK_KEY_Down) {
      return true;
    }
    if (keyval == GDK_KEY_BackSpace) {
      if (!search_.empty()) {
        search_.pop_back();
        RebuildFilteredIndices();
      }
      return true;
    }
    if (utf8_text && *utf8_text) {
      bool changed = false;
      for (const unsigned char* p = reinterpret_cast<const unsigned char*>(utf8_text); *p; ++p) {
        if (*p >= 0x20u && *p != 0x7Fu && search_.size() < 48) {
          search_.push_back(static_cast<char>(*p));
          changed = true;
        }
      }
      if (changed) {
        RebuildFilteredIndices();
        return true;
      }
    }
  }
  if (keyval == GDK_KEY_Escape) {
    leave_page = true;
    return true;
  }
  return false;
}

void ModManagerUi::DrawOptionsModal(DrawContext& ctx, const std::filesystem::path& root) {
  if (!options_open_ || selected_scan_index_ < 0 ||
      selected_scan_index_ >= static_cast<int>(scan_.mods.size())) {
    options_open_ = false;
    return;
  }
  const std::size_t mod_idx = static_cast<std::size_t>(selected_scan_index_);
  auto& mod = scan_.mods[mod_idx];
  cairo_t* cr = ctx.cr;
  const RectF card{200.0, 90.0, 1200.0, 720.0};
  BeginModalCard(ctx, card, [this] { options_open_ = false; }, 236);

  DrawGlassCardHeader(cr, RectF{224.0, 110.0, 904.0, 54.0}, mod.name + " - OPTIONS", 23.0,
                      HAlign::kNear, std::to_string(mod.options.size()) + " option(s)");
  const XboxGlyph glyph_b = XboxGlyph::kB;
  DrawGlassPill(ctx, RectF{1144.0, 110.0, 232.0, 54.0}, "CLOSE", 20.0,
                [this] { options_open_ = false; }, ButtonStyle::kNormal, false, {}, {}, &glyph_b);

  const RectF well{224.0, 180.0, 1152.0, 526.0};
  DrawGlassWell(cr, well, 12.0, false);

  const RectF view{240.0, 192.0, 1100.0, 502.0};
  const double row_h = 74.0;
  options_max_scroll_ = std::max(0.0, static_cast<double>(mod.options.size()) * row_h - view.h);
  options_scroll_ = std::clamp(options_scroll_, 0.0, options_max_scroll_);

  cairo_save(cr);
  cairo_rectangle(cr, view.x, view.y, view.w, view.h);
  cairo_clip(cr);
  for (std::size_t i = 0; i < mod.options.size(); ++i) {
    const auto& opt = mod.options[i];
    const double ry = view.y + static_cast<double>(i) * row_h - options_scroll_;
    if (ry + row_h < view.y || ry > view.y + view.h) continue;
    if (i > 0) DrawGlassDivider(cr, view.x, view.x + view.w, ry);
    DrawSingleLine(cr, opt.label, RectF{view.x + 10.0, ry, 600.0, row_h}, 22.0, true, kTextPrimary,
                   true);
    const RectF ctrl{view.x + 634.0, ry + 11.0, 446.0, 52.0};
    std::string& cur_val = mod.option_values[opt.key];

    if (opt.type == "bool") {
      const bool on = (cur_val == "true" || cur_val == "1");
      DrawGlassPill(ctx, RectF{ctrl.x + ctrl.w - 172.0, ctrl.y, 172.0, ctrl.h}, on ? "ON" : "OFF",
                    21.0,
                    [this, root, mod_idx, key = opt.key, on] {
                      if (mod_idx >= scan_.mods.size()) return;
                      auto& m = scan_.mods[mod_idx];
                      const std::string next = on ? "false" : "true";
                      m.option_values[key] = next;
                      state_.option_overrides[m.id][key] = next;
                      SaveStateNow(root);
                    },
                    on ? ButtonStyle::kAccent : ButtonStyle::kUnselected);
    } else if (opt.type == "choice" && !opt.choices.empty()) {
      DrawSelector(
          ctx, ctrl, cur_val.empty() ? opt.choices.front() : cur_val,
          [this, root, mod_idx, key = opt.key, choices = opt.choices](int dir) {
            if (mod_idx >= scan_.mods.size()) return;
            auto& m = scan_.mods[mod_idx];
            std::string v = m.option_values[key];
            StepOption(v, choices, dir);
            m.option_values[key] = v;
            state_.option_overrides[m.id][key] = v;
            SaveStateNow(root);
          },
          false);
    } else if (opt.type == "int") {
      const int v = ParseInt(cur_val, opt.min_val);
      DrawSelector(
          ctx, ctrl, FormatInt(v),
          [this, root, mod_idx, opt](int dir) {
            if (mod_idx >= scan_.mods.size()) return;
            auto& m = scan_.mods[mod_idx];
            const int cur = ParseInt(m.option_values[opt.key], opt.min_val);
            const int next = std::clamp(cur + dir * opt.step_val, opt.min_val, opt.max_val);
            const std::string s = FormatInt(next);
            m.option_values[opt.key] = s;
            state_.option_overrides[m.id][opt.key] = s;
            SaveStateNow(root);
          },
          false);
    } else if (opt.type == "float") {
      DrawSelector(
          ctx, ctrl, cur_val,
          [this, root, mod_idx, opt](int dir) {
            if (mod_idx >= scan_.mods.size()) return;
            auto& m = scan_.mods[mod_idx];
            const double cur = std::strtod(m.option_values[opt.key].c_str(), nullptr);
            const double next =
                std::clamp(cur + static_cast<double>(dir) * opt.float_step, opt.float_min,
                           opt.float_max);
            char buf[32];
            std::snprintf(buf, sizeof(buf), "%.2f", next);
            m.option_values[opt.key] = buf;
            state_.option_overrides[m.id][opt.key] = buf;
            SaveStateNow(root);
          },
          false);
    } else {
      DrawSingleLine(cr, cur_val, ctrl, 20.0, false, kTextSecondary, true);
    }
  }
  cairo_restore(cr);

  DrawGlassScrollbar(ctx, RectF{1354.0, 196.0, 10.0, 494.0}, options_scroll_, options_max_scroll_,
                     view.h);

  DrawGlassPill(ctx, RectF{224.0, 728.0, 276.0, 52.0}, "RESET DEFAULTS", 19.5,
                [this, root, mod_idx] {
                  if (mod_idx >= scan_.mods.size()) return;
                  auto& m = scan_.mods[mod_idx];
                  for (const auto& opt : m.options) {
                    m.option_values[opt.key] = opt.default_value;
                  }
                  state_.option_overrides.erase(m.id);
                  SaveStateNow(root);
                },
                ButtonStyle::kNormal);

  DrawStyledText(cr, "Changes save automatically to config/mods.toml",
                 RectF{520.0, 728.0, 856.0, 52.0}, 17.0, TextStyle::kBoldItalic, kTextSecondary,
                 HAlign::kFar, VAlign::kCenter, true);

  DrawXboxLegendBar(ctx,
                    {
                        {XboxGlyph::kA, "Adjust", {}},
                        {XboxGlyph::kB, "Close", [this] { options_open_ = false; }},
                    },
                    mod.name);
}

void ModManagerUi::DrawInspector(DrawContext& ctx, const std::filesystem::path& root,
                                 GtkWindow* parent) {
  cairo_t* cr = ctx.cr;
  std::string header_right;
  if (selected_scan_index_ >= 0 && selected_scan_index_ < static_cast<int>(scan_.mods.size())) {
    const auto& sel = scan_.mods[static_cast<std::size_t>(selected_scan_index_)];
    header_right = !sel.valid ? "BLOCKED" : (sel.enabled ? "ACTIVE" : "INACTIVE");
  }
  DrawGlassCardHeader(cr, RectF{1000.0, 108.0, 560.0, 52.0}, "MOD INSPECTOR", 24.0, HAlign::kNear,
                      header_right);
  DrawGlassPanel(cr, RectF{1000.0, 168.0, 560.0, 600.0}, 14.0);

  if (selected_scan_index_ < 0 || selected_scan_index_ >= static_cast<int>(scan_.mods.size())) {
    DrawGlassWell(cr, RectF{1020.0, 192.0, 520.0, 554.0}, 12.0, false);
    DrawText(cr, "Select a mod to view preview art, metadata, conflicts, SHA-256 trust, and options.",
             RectF{1050.0, 360.0, 460.0, 160.0}, 20.0, false, kTextSecondary);
    return;
  }

  const std::size_t mod_idx = static_cast<std::size_t>(selected_scan_index_);
  auto& mod = scan_.mods[mod_idx];
  double y = 184.0;
  if (preview_image_.surface) {
    DrawPreviewFrame(cr, RectF{1020.0, y, 520.0, 164.0}, preview_image_);
    y += 176.0;
  }

  DrawSingleLine(cr, mod.name, RectF{1020.0, y, 520.0, 32.0}, 24.5, true,
                 mod.valid ? kTextPrimary : kErrorText, true);
  y += 32.0;
  DrawSingleLine(cr,
                 "v" + mod.version + "  |  by " + mod.author + "  |  " +
                     std::to_string(mod.file_count) + " file(s)",
                 RectF{1020.0, y, 520.0, 24.0}, 16.0, false, kAccentLabel, true);
  y += 28.0;
  DrawGlassDivider(cr, 1020.0, 1540.0, y);
  y += 10.0;

  if (!mod.description.empty()) {
    const double max_desc = preview_image_.surface ? 88.0 : 126.0;
    const double desc_text_h =
        std::min(max_desc, MeasureWrappedHeight(cr, mod.description, 16.5, false, 496.0) + 4.0);
    const RectF desc_well{1020.0, y, 520.0, desc_text_h + 18.0};
    DrawGlassWell(cr, desc_well, 10.0, false);
    DrawText(cr, mod.description,
             RectF{desc_well.x + 12.0, desc_well.y + 9.0, desc_well.w - 24.0, desc_text_h}, 16.5,
             false, kTextSecondary, HAlign::kNear, VAlign::kNear, false);
    y += desc_well.h + 10.0;
  }

  const double actions_y = 702.0;
  const double diag_top = y;
  const double diag_h = std::max(72.0, actions_y - 12.0 - diag_top);
  const RectF diag_box{1020.0, diag_top, 520.0, diag_h};
  DrawGlassWell(cr, diag_box, 10.0, false);

  cairo_save(cr);
  RoundedRectPath(cr, diag_box, 10.0);
  cairo_clip(cr);

  double dy = diag_top + 10.0;
  const double diag_max = diag_top + diag_h - 10.0;
  DrawStyledText(cr, "DIAGNOSTICS & TRUST", RectF{1034.0, dy, 492.0, 20.0}, 13.5, TextStyle::kBold,
                 kAccentLabel, HAlign::kNear, VAlign::kCenter, true, 0.5);
  dy += 24.0;
  DrawGlassDivider(cr, 1034.0, 1526.0, dy);
  dy += 8.0;

  if (mod.has_native_so && dy + 22.0 <= diag_max) {
    const std::string trust_line =
        mod.native_so_trusted ? "Native .so Plugin: SHA-256 APPROVED"
                              : "Native .so Plugin: UNTRUSTED (Approval Required)";
    DrawSingleLine(cr, trust_line, RectF{1034.0, dy, 492.0, 22.0}, 15.0, true,
                   mod.native_so_trusted ? kStatusOk : kTropicalCoral, false);
    dy += 23.0;
    for (const auto& [rel, sha] : mod.native_so_sha256) {
      if (dy + 19.0 > diag_max) break;
      const std::string fp = rel + "  [" + sha.substr(0, std::min<std::size_t>(16, sha.size())) +
                             "...]";
      DrawSingleLine(cr, fp, RectF{1034.0, dy, 492.0, 19.0}, 14.0, false, kTextMuted, false);
      dy += 20.0;
    }
    dy += 4.0;
  }

  if (mod.diagnostics.empty() && mod.conflicts.empty()) {
    if (dy + 22.0 <= diag_max) {
      DrawSingleLine(cr, "No conflicts or warnings detected.", RectF{1034.0, dy, 492.0, 24.0}, 16.0,
                     false, kStatusOk, false);
    }
  } else {
    for (const auto& d : mod.diagnostics) {
      if (dy + 20.0 > diag_max) break;
      const Color col = d.level == doax2_mods::DiagLevel::kError
                            ? kErrorText
                            : (d.level == doax2_mods::DiagLevel::kWarning ? kTropicalGold
                                                                          : kStatusOk);
      const std::string line = "[" + d.code + "] " + d.message;
      const double lh = std::min(50.0, MeasureWrappedHeight(cr, line, 15.0, false, 492.0) + 4.0);
      DrawText(cr, line, RectF{1034.0, dy, 492.0, lh}, 15.0, false, col, HAlign::kNear,
               VAlign::kNear, false);
      dy += lh + 4.0;
    }
    for (const auto& c : mod.conflicts) {
      if (dy + 20.0 > diag_max) break;
      const std::string line = (c.current_wins ? "Overrides " : "Overridden by ") +
                               c.other_mod_id + " on " + c.target_key;
      DrawSingleLine(cr, line, RectF{1034.0, dy, 492.0, 21.0}, 14.5, false,
                     c.current_wins ? kTextSecondary : kErrorText, false);
      dy += 22.0;
    }
  }
  cairo_restore(cr);

  const int btn_count = 1 + (!mod.options.empty() ? 1 : 0) + (mod.has_native_so ? 1 : 0);
  const double gap = 12.0;
  const double total_w = 520.0;
  const double btn_w = (total_w - gap * static_cast<double>(btn_count - 1)) / btn_count;
  const double btn_font = btn_count == 3 ? 16.5 : 18.0;
  double bx = 1020.0;

  if (!mod.options.empty()) {
    DrawGlassPill(ctx, RectF{bx, actions_y, btn_w, 50.0}, "OPTIONS", btn_font,
                  [this] {
                    options_scroll_ = 0.0;
                    options_open_ = true;
                  },
                  ButtonStyle::kSelected);
    bx += btn_w + gap;
  }
  if (mod.has_native_so) {
    DrawGlassPill(ctx, RectF{bx, actions_y, btn_w, 50.0},
                  mod.native_so_trusted ? "UNTRUST .SO" : "TRUST .SO", btn_font,
                  [this, root, parent, mod_idx] {
                    if (mod_idx >= scan_.mods.size()) return;
                    auto& m = scan_.mods[mod_idx];
                    if (m.native_so_trusted) {
                      doax2_mods::RevokeModNativePlugins(state_, m);
                      m.native_so_trusted = false;
                      SaveStateNow(root);
                      note_ = "Revoked native plugin trust for " + m.name;
                      note_error_ = false;
                    } else if (ConfirmApproveNativePlugin(parent, m)) {
                      doax2_mods::ApproveModNativePlugins(state_, m);
                      m.native_so_trusted = true;
                      SaveStateNow(root);
                      note_ = "Approved SHA-256 trust for " + m.name;
                      note_error_ = false;
                    }
                  },
                  mod.native_so_trusted ? ButtonStyle::kUnselected : ButtonStyle::kAccent);
    bx += btn_w + gap;
  }
  DrawGlassPill(ctx, RectF{bx, actions_y, std::max(140.0, 1540.0 - bx), 50.0}, "OPEN FOLDER",
                btn_font, [root, dir = mod.root_dir] { OpenFolder(root, dir); },
                ButtonStyle::kNormal);
}

void ModManagerUi::Paint(DrawContext& ctx, const std::filesystem::path& root, Settings& settings,
                         GtkWindow* parent, bool game_running,
                         const std::function<void()>& persist_settings,
                         const std::function<void()>& on_leave) {
  cairo_t* cr = ctx.cr;
  search_hit_ = -1;

  DrawSubPageChrome(ctx, "MOD MANAGER", on_leave);

  std::vector<std::string> profile_names;
  for (const auto& p : state_.profiles) profile_names.push_back(p.name);
  if (profile_names.empty()) profile_names.push_back("Default");
  DrawSelector(
      ctx, RectF{916.0, 27.0, 392.0, 50.0}, "Profile: " + state_.active_profile,
      [this, root, &settings, profile_names, persist_settings](int dir) {
        std::string next = state_.active_profile;
        StepOption(next, profile_names, dir);
        state_.active_profile = next;
        if (next == "Vanilla" || next == "HD Pack" || next == "Photo Mode") {
          const auto* prof = doax2_mods::FindProfile(state_, next);
          if (prof && prof->order.empty() && prof->enabled.empty()) {
            doax2_mods::ApplyProfilePreset(state_, scan_, next);
          }
        }
        settings.mods_profile = next;
        settings.mods_enabled = (next != "Vanilla");
        std::string err;
        doax2_mods::SaveModState(root, state_, err);
        if (persist_settings) persist_settings();
        Rescan(root, settings);
      },
      false);

  DrawGlassPill(ctx, RectF{1324.0, 27.0, 236.0, 50.0},
                settings.mods_safe_mode ? "SAFE MODE: ON" : "SAFE MODE: OFF", 17.5,
                [this, &settings, persist_settings] {
                  settings.mods_safe_mode = !settings.mods_safe_mode;
                  if (persist_settings) persist_settings();
                  note_ = settings.mods_safe_mode ? "Safe Mode enabled: all mods bypassed on launch."
                                                  : "Safe Mode disabled.";
                  note_error_ = false;
                },
                settings.mods_safe_mode ? ButtonStyle::kDanger : ButtonStyle::kUnselected);

  const std::string list_right_label =
      settings.mods_safe_mode
          ? ("SAFE MODE  |  " + std::to_string(scan_.mods.size()) + " FOUND")
          : (FormatInt(static_cast<int>(enabled_count_)) + " ACTIVE  |  " +
             std::to_string(scan_.mods.size()) + " FOUND");
  DrawGlassCardHeader(cr, RectF{40.0, 108.0, 940.0, 52.0}, "INSTALLED MODS", 24.0, HAlign::kNear,
                      list_right_label);
  DrawGlassPanel(cr, RectF{40.0, 168.0, 940.0, 600.0}, 14.0);

  const auto cat_btn = [&](double x, double w, const char* label, CategoryFilter f) {
    DrawGlassPill(ctx, RectF{x, 182.0, w, 38.0}, label, 15.5,
                  [this, f] {
                    filter_ = f;
                    list_scroll_ = 0.0;
                    RebuildFilteredIndices();
                  },
                  filter_ == f ? ButtonStyle::kSelected : ButtonStyle::kNormal);
  };
  cat_btn(58.0, 82.0, "ALL", CategoryFilter::kAll);
  cat_btn(148.0, 114.0, "ENABLED", CategoryFilter::kEnabled);
  cat_btn(270.0, 122.0, "TEXTURES", CategoryFilter::kTextures);
  cat_btn(400.0, 84.0, "AFS", CategoryFilter::kAfs);
  cat_btn(492.0, 102.0, "LOGIC", CategoryFilter::kLogic);
  cat_btn(602.0, 118.0, "SHADERS", CategoryFilter::kShaders);

  const XboxGlyph glyph_x = XboxGlyph::kX;
  DrawGlassPill(ctx, RectF{786.0, 182.0, 176.0, 38.0}, "RESCAN", 16.0,
                [this, root, &settings] { TriggerRescan(root, settings); }, ButtonStyle::kNormal,
                false, {}, {}, &glyph_x);

  const RectF search_box{58.0, 230.0, 716.0, 42.0};
  search_hit_ = AddHit(ctx, search_box, [this] { search_focused_ = true; });
  DrawGlassWell(cr, search_box, 10.0, search_focused_);
  const std::string search_label =
      search_.empty() && !search_focused_ ? "Search mods by name, id, or author..."
                                          : (search_ + (search_focused_ ? "|" : ""));
  const double search_text_w = search_.empty() ? (search_box.w - 28.0) : (search_box.w - 124.0);
  DrawSingleLine(cr, search_label,
                 RectF{search_box.x + 14.0, search_box.y, search_text_w, search_box.h}, 17.5, false,
                 search_.empty() ? kTextMuted : kTextPrimary, false);
  if (!search_.empty()) {
    DrawGlassPill(ctx, RectF{search_box.x + search_box.w - 94.0, search_box.y + 5.0, 88.0, 32.0},
                  "CLEAR", 13.5,
                  [this] {
                    search_.clear();
                    search_focused_ = false;
                    list_scroll_ = 0.0;
                    RebuildFilteredIndices();
                  },
                  ButtonStyle::kUnselected);
  }

  DrawBadge(cr, RectF{786.0, 234.0, 176.0, 34.0}, "#1 TOP WINS", kBadgeBg, kTextPrimary);
  DrawGlassDivider(cr, 56.0, 964.0, 281.0);

  const RectF list_view{56.0, 288.0, 886.0, 468.0};
  list_max_scroll_ =
      std::max(0.0, static_cast<double>(filtered_.size()) * kModRowH - list_view.h);
  list_scroll_ = std::clamp(list_scroll_, 0.0, list_max_scroll_);

  if (filtered_.empty()) {
    DrawGlassWell(cr, RectF{72.0, 320.0, 876.0, 380.0}, 12.0, false);
    const std::string empty_msg =
        scan_.mods.empty()
            ? ("No DOAX2 mods found in " + CompactModsPath(scan_.mods_dir, root) +
               ".\n\nPlace each mod folder (with mod.toml) inside that folder, or open "
               "CREATOR TOOLS to generate a Standard, Photo Studio Free-Cam, or Post-FX template.")
            : "No mods match the current search or category filter.";
    DrawText(cr, empty_msg, RectF{112.0, 380.0, 796.0, 240.0}, 20.5, false, kTextSecondary);
  } else {
    cairo_save(cr);
    cairo_rectangle(cr, list_view.x, list_view.y, list_view.w, list_view.h);
    cairo_clip(cr);
    for (std::size_t vis = 0; vis < filtered_.size(); ++vis) {
      const double ry = list_view.y + static_cast<double>(vis) * kModRowH - list_scroll_;
      if (ry + kModRowH < list_view.y || ry > list_view.y + list_view.h) continue;
      const std::size_t scan_idx = filtered_[vis];
      auto& mod = scan_.mods[scan_idx];
      const RectF rr{list_view.x, ry + 3.0, list_view.w, kModRowH - 6.0};
      const bool selected = static_cast<int>(scan_idx) == selected_scan_index_;
      const int row_hit = AddHit(ctx, rr, [this, scan_idx] {
        selected_scan_index_ = static_cast<int>(scan_idx);
        LoadSelectedPreview();
      });
      DrawGlassListRow(cr, rr, 12.0, selected, row_hit == ctx.hover, row_hit == ctx.focus);

      DrawStyledText(cr, "#" + FormatInt(static_cast<int>(scan_idx) + 1),
                     RectF{rr.x + 8.0, rr.y, 44.0, rr.h}, 18.0, TextStyle::kBoldItalic,
                     selected ? kTropicalGold : kAccentLabel, HAlign::kCenter, VAlign::kCenter,
                     true);

      DrawModCompactArrowPill(ctx, RectF{rr.x + 54.0, rr.y + 6.0, 34.0, 25.0}, true, scan_idx > 0,
                              [this, root, scan_idx] { MoveMod(root, scan_idx, -1); });
      DrawModCompactArrowPill(ctx, RectF{rr.x + 54.0, rr.y + 35.0, 34.0, 25.0}, false,
                              scan_idx + 1 < scan_.mods.size(),
                              [this, root, scan_idx] { MoveMod(root, scan_idx, +1); });

      DrawSingleLine(cr, mod.name, RectF{rr.x + 100.0, rr.y + 5.0, 626.0, 27.0}, 20.5, true,
                     mod.valid ? kTextPrimary : kErrorText, true);

      double bx = rr.x + 100.0;
      const double by = rr.y + 37.0;
      const auto emit_badge = [&](const std::string& text, Color bg_col, Color fg_col) {
        const double bw = std::max(52.0, MeasureTextWidth(cr, text, 13.0, TextStyle::kBold) + 20.0);
        if (bx + bw > rr.x + 732.0) return;
        DrawBadge(cr, RectF{bx, by, bw, 22.0}, text, bg_col, fg_col);
        bx += bw + 6.0;
      };
      if (!mod.valid) emit_badge("REJECTED", kDangerFill, kTextPrimary);
      if (!mod.conflicts.empty()) {
        emit_badge("CONFLICT (" + FormatInt(static_cast<int>(mod.conflicts.size())) + ")",
                   kWarnFill, kNavy);
      }
      if (mod.has_slab_warning) emit_badge("SLAB WARN", kWarnFill, kNavy);
      for (const auto badge : mod.badges) {
        const bool is_so = badge == doax2_mods::BadgeKind::kNativeSo;
        const Color bg_col = is_so
                                 ? (mod.native_so_trusted ? Color{215, 44, 146, 56} : kDangerFill)
                                 : kBadgeBg;
        emit_badge(doax2_mods::BadgeLabel(badge), bg_col, kTextPrimary);
      }

      const RectF tog{rr.x + rr.w - 140.0, rr.y + 11.0, 126.0, 44.0};
      if (mod.valid) {
        DrawGlassPill(ctx, tog, mod.enabled ? "ON" : "OFF", 20.0,
                      [this, root, &settings, persist_settings, scan_idx] {
                        auto& m = scan_.mods[scan_idx];
                        m.enabled = !m.enabled;
                        if (m.enabled) {
                          settings.mods_enabled = true;
                          if (persist_settings) persist_settings();
                        }
                        doax2_mods::AnalyzeConflictsAndDiagnostics(scan_, catalog_, true);
                        SaveStateNow(root);
                        RebuildFilteredIndices();
                      },
                      mod.enabled ? ButtonStyle::kAccent : ButtonStyle::kUnselected);
      } else {
        DrawBadge(cr, tog, "BLOCKED", kDangerFill, kTextPrimary);
      }
    }
    cairo_restore(cr);

    DrawGlassScrollbar(ctx, RectF{954.0, 292.0, 10.0, 460.0}, list_scroll_, list_max_scroll_,
                       list_view.h);
  }

  DrawInspector(ctx, root, parent);

  const XboxGlyph glyph_b = XboxGlyph::kB;
  const XboxGlyph glyph_y = XboxGlyph::kY;
  DrawGlassPill(ctx, RectF{40.0, 780.0, 178.0, 52.0}, "\xE2\x80\xB9  BACK", 21.0,
                [on_leave] { if (on_leave) on_leave(); }, ButtonStyle::kNormal, false, {}, {},
                &glyph_b);
  DrawGlassPill(ctx, RectF{230.0, 780.0, 232.0, 52.0}, "OPEN MODS FOLDER", 17.5,
                [root, &settings] {
                  OpenFolder(root,
                             doax2::ResolveModsDir(settings.mods_dir, root,
                                                   doax2::ResolveHomeDir()));
                },
                ButtonStyle::kNormal);
  DrawGlassPill(ctx, RectF{474.0, 780.0, 220.0, 52.0}, "CHOOSE FOLDER...", 17.5,
                [this, root, parent, &settings, persist_settings] {
                  const auto chosen = ChooseModsFolderDialog(parent);
                  if (!chosen.empty()) {
                    settings.mods_dir = CompactModsPath(chosen, root);
                    if (persist_settings) persist_settings();
                    Rescan(root, settings);
                    note_ = "Mods folder: " + settings.mods_dir;
                    note_error_ = false;
                  }
                },
                ButtonStyle::kNormal);
  const std::filesystem::path sel_dir = SelectedModDir();
  DrawGlassPill(ctx, RectF{706.0, 780.0, 234.0, 52.0}, "ARCHIVE BROWSER", 17.5,
                [this, root, sel_dir] {
                  tools_modal_.Open(ModToolsModal::Tab::kArchiveBrowser, root, sel_dir);
                },
                ButtonStyle::kNormal);
  DrawGlassPill(ctx, RectF{952.0, 780.0, 244.0, 52.0}, "CREATOR TOOLS", 17.5,
                [this, root] { OpenCreatorTools(root); }, ButtonStyle::kSelected, false, {}, {},
                &glyph_y);

  std::string footer_msg = note_;
  bool footer_err = note_error_;
  if (footer_msg.empty() && game_running) {
    footer_msg = "Game is running: mod changes apply on next launch.";
    footer_err = true;
  } else if (footer_msg.empty() && scan_.ignored_non_doax2_dirs > 0) {
    footer_msg = "Ignored " + std::to_string(scan_.ignored_non_doax2_dirs) +
                 " non-DOAX2 folder(s) in " + CompactModsPath(scan_.mods_dir, root);
  } else if (footer_msg.empty()) {
    footer_msg = "Folder: " + CompactModsPath(scan_.mods_dir, root);
  }
  const RectF footer_rect{1210.0, 780.0, 350.0, 52.0};
  if (footer_err) {
    RoundedRectPath(cr, footer_rect, 14.0);
    SetVerticalGradient(cr, footer_rect.y, footer_rect.y + footer_rect.h, Color{218, 152, 34, 52},
                        Color{230, 108, 22, 36});
    cairo_fill(cr);
    RoundedRectPath(cr, footer_rect, 14.0);
    SetSourceColor(cr, Color{234, 255, 168, 174});
    cairo_set_line_width(cr, 1.8);
    cairo_stroke(cr);
  } else {
    DrawGlassPanel(cr, footer_rect, 14.0, 212);
  }
  DrawStyledText(cr, footer_msg,
                 RectF{footer_rect.x + 14.0, footer_rect.y, footer_rect.w - 28.0, footer_rect.h},
                 footer_err ? 15.0 : 16.0, footer_err ? TextStyle::kBold : TextStyle::kBoldItalic,
                 footer_err ? kTextPrimary : kLightText, HAlign::kCenter, VAlign::kCenter, true);

  if (!options_open_ && !tools_modal_.IsOpen()) {
    DrawXboxLegendBar(
        ctx,
        {
            {XboxGlyph::kA, "Select", {}},
            {XboxGlyph::kB, "Back", on_leave},
            {XboxGlyph::kLB, "Prev Filter", [this] { CycleFilter(-1); }},
            {XboxGlyph::kRB, "Next Filter", [this] { CycleFilter(+1); }},
            {XboxGlyph::kX, "Rescan", [this, root, &settings] { TriggerRescan(root, settings); }},
            {XboxGlyph::kY, "Creator Tools", [this, root] { OpenCreatorTools(root); }},
        },
        "Profile: " + state_.active_profile);
  }

  DrawOptionsModal(ctx, root);
  tools_modal_.Paint(ctx, root, settings, parent, persist_settings,
                     [this, root, &settings](const std::filesystem::path& created_dir) {
                       const std::string target_id =
                           created_dir.empty() ? std::string{} : created_dir.filename().string();
                       Rescan(root, settings, target_id);
                     });
}

}
