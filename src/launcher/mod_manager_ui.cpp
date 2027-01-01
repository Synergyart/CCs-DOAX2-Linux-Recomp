#include "launcher/mod_manager_ui.h"

#include <gdk/gdkkeysyms.h>

#include <algorithm>
#include <cstdio>
#include <fstream>
#include <iterator>
#include <utility>

#include "doax2_paths.h"
#include "launcher/host.h"

namespace doax2_launcher {

namespace {

constexpr double kModRowH = 74.0;
constexpr double kModWheelStep = 148.0;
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

std::string ModManagerUi::MainButtonLabel(const Settings& settings) const {
  if (settings.mods_safe_mode) return "MODS (SAFE MODE)";
  if (settings.mods_enabled && enabled_count_ > 0) {
    return "MODS (" + FormatInt(static_cast<int>(enabled_count_)) + " ACTIVE)";
  }
  return "MODS";
}

void ModManagerUi::Open(const std::filesystem::path& root, const Settings& settings) {
  options_open_ = false;
  tools_modal_.Close();
  search_focused_ = false;
  note_.clear();
  note_error_ = false;
  Rescan(root, settings);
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
  const RectF card{220.0, 110.0, 1160.0, 680.0};
  BeginModalCard(ctx, card, [this] { options_open_ = false; });

  DrawText(cr, mod.name + " - OPTIONS", RectF{264.0, 132.0, 820.0, 48.0}, 30.0, true, kWhite,
           HAlign::kNear);
  DrawButton(ctx, RectF{1110.0, 132.0, 230.0, 50.0}, "CLOSE", 22.0,
             [this] { options_open_ = false; });

  const RectF view{264.0, 200.0, 1072.0, 486.0};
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
    if (i > 0) {
      SetSourceColor(cr, Color{70, 160, 210, 255});
      cairo_set_line_width(cr, 1.2);
      cairo_move_to(cr, view.x, ry);
      cairo_line_to(cr, view.x + view.w, ry);
      cairo_stroke(cr);
    }
    DrawSingleLine(cr, opt.label, RectF{view.x + 8.0, ry, 580.0, row_h}, 23.0, true, kWhite);
    const RectF ctrl{view.x + 620.0, ry + 11.0, 430.0, 52.0};
    std::string& cur_val = mod.option_values[opt.key];

    if (opt.type == "bool") {
      const bool on = (cur_val == "true" || cur_val == "1");
      DrawButton(ctx, RectF{ctrl.x + ctrl.w - 172.0, ctrl.y, 172.0, ctrl.h}, on ? "ON" : "OFF",
                 22.0,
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
      DrawSingleLine(cr, cur_val, ctrl, 20.0, false, kLightText);
    }
  }
  cairo_restore(cr);

  DrawButton(ctx, RectF{264.0, 710.0, 290.0, 56.0}, "RESET DEFAULTS", 21.0,
             [this, root, mod_idx] {
               if (mod_idx >= scan_.mods.size()) return;
               auto& m = scan_.mods[mod_idx];
               for (const auto& opt : m.options) {
                 m.option_values[opt.key] = opt.default_value;
               }
               state_.option_overrides.erase(m.id);
               SaveStateNow(root);
             });
}

void ModManagerUi::DrawInspector(DrawContext& ctx, const std::filesystem::path& root,
                                 GtkWindow* parent) {
  cairo_t* cr = ctx.cr;
  DrawPanel(cr, RectF{1000.0, 130.0, 560.0, 660.0});
  if (selected_scan_index_ < 0 || selected_scan_index_ >= static_cast<int>(scan_.mods.size())) {
    DrawText(cr, "Select a mod to view details, conflicts, and options.",
             RectF{1030.0, 320.0, 500.0, 180.0}, 22.0, false, kSoftText);
    return;
  }

  const std::size_t mod_idx = static_cast<std::size_t>(selected_scan_index_);
  auto& mod = scan_.mods[mod_idx];
  double y = 148.0;
  if (preview_image_.surface) {
    const RectF pic{1024.0, y, 512.0, 146.0};
    RoundedRectPath(cr, pic, 14.0);
    SetSourceColor(cr, Color{190, 4, 20, 52});
    cairo_fill(cr);
    DrawImageFit(cr, preview_image_, RectF{pic.x + 6.0, pic.y + 6.0, pic.w - 12.0, pic.h - 12.0});
    y += 158.0;
  }

  DrawSingleLine(cr, mod.name, RectF{1024.0, y, 512.0, 34.0}, 26.0, true, kWhite);
  y += 34.0;
  DrawSingleLine(cr,
                 "v" + mod.version + "  |  by " + mod.author + "  |  " +
                     std::to_string(mod.file_count) + " file(s)",
                 RectF{1024.0, y, 512.0, 26.0}, 16.5, false, kAccentLabel);
  y += 28.0;

  if (!mod.description.empty()) {
    const double desc_h = std::min(104.0, MeasureWrappedHeight(cr, mod.description, 17.5, false, 512.0) + 6.0);
    DrawText(cr, mod.description, RectF{1024.0, y, 512.0, desc_h}, 17.5, false, kLightText,
             HAlign::kNear, VAlign::kNear, false);
    y += desc_h + 10.0;
  }

  const double diag_top = y;
  const double diag_h = std::max(80.0, 706.0 - diag_top);
  const RectF diag_box{1024.0, diag_top, 512.0, diag_h};
  RoundedRectPath(cr, diag_box, 14.0);
  SetSourceColor(cr, Color{165, 6, 26, 66});
  cairo_fill(cr);
  RoundedRectPath(cr, diag_box, 14.0);
  SetSourceColor(cr, Color{95, 160, 210, 255});
  cairo_set_line_width(cr, 1.5);
  cairo_stroke(cr);

  double dy = diag_top + 10.0;
  const double diag_max = diag_top + diag_h - 10.0;
  if (mod.diagnostics.empty() && mod.conflicts.empty()) {
    DrawText(cr, "No conflicts or warnings detected.", RectF{1038.0, dy, 484.0, 32.0}, 17.5, false,
             kLime, HAlign::kNear, VAlign::kNear, false);
  } else {
    for (const auto& d : mod.diagnostics) {
      if (dy + 22.0 > diag_max) break;
      const Color col = d.level == doax2_mods::DiagLevel::kError ? kErrorText : kLime;
      const std::string line = "[" + d.code + "] " + d.message;
      const double lh = std::min(56.0, MeasureWrappedHeight(cr, line, 15.5, false, 484.0) + 4.0);
      DrawText(cr, line, RectF{1038.0, dy, 484.0, lh}, 15.5, false, col, HAlign::kNear,
               VAlign::kNear, false);
      dy += lh + 4.0;
    }
    for (const auto& c : mod.conflicts) {
      if (dy + 22.0 > diag_max) break;
      const std::string line = (c.current_wins ? "Overrides " : "Overridden by ") +
                               c.other_mod_id + " on " + c.target_key;
      DrawSingleLine(cr, line, RectF{1038.0, dy, 484.0, 22.0}, 15.0, false,
                     c.current_wins ? kSoftText : kErrorText);
      dy += 24.0;
    }
  }

  double bx = 1024.0;
  if (!mod.options.empty()) {
    DrawButton(ctx, RectF{bx, 720.0, 176.0, 52.0}, "OPTIONS...", 19.0,
               [this] {
                 options_scroll_ = 0.0;
                 options_open_ = true;
               },
               ButtonStyle::kSelected);
    bx += 186.0;
  }
  if (mod.has_native_so) {
    DrawButton(ctx, RectF{bx, 720.0, 172.0, 52.0},
               mod.native_so_trusted ? "REVOKE .SO" : "TRUST .SO...", 18.0,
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
    bx += 182.0;
  }
  DrawButton(ctx, RectF{bx, 720.0, std::max(140.0, 1536.0 - bx), 52.0}, "OPEN FOLDER", 18.0,
             [root, dir = mod.root_dir] { OpenFolder(root, dir); });
}

void ModManagerUi::Paint(DrawContext& ctx, const std::filesystem::path& root, Settings& settings,
                         const LoadedImage& logo, GtkWindow* parent, bool game_running,
                         const std::function<void()>& persist_settings,
                         const std::function<void()>& on_leave) {
  cairo_t* cr = ctx.cr;
  search_hit_ = -1;

  DrawLogo(cr, logo, 250.0);
  DrawText(cr, "MODS", RectF{286.0, 44.0, 150.0, 56.0}, 38.0, true, kWhite, HAlign::kNear);

  std::vector<std::string> profile_names;
  for (const auto& p : state_.profiles) profile_names.push_back(p.name);
  if (profile_names.empty()) profile_names.push_back("Default");
  DrawSelector(
      ctx, RectF{430.0, 46.0, 326.0, 54.0}, "Profile: " + state_.active_profile,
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

  DrawText(cr, "SAFE MODE", RectF{774.0, 46.0, 150.0, 54.0}, 20.0, true,
           settings.mods_safe_mode ? kLime : kSoftText, HAlign::kFar);
  DrawToggle(ctx, RectF{934.0, 46.0, 142.0, 54.0}, &settings.mods_safe_mode);

  const auto cat_btn = [&](double x, double w, const char* label, CategoryFilter f) {
    DrawButton(ctx, RectF{x, 48.0, w, 50.0}, label, 16.5,
               [this, f] {
                 filter_ = f;
                 list_scroll_ = 0.0;
                 RebuildFilteredIndices();
               },
               filter_ == f ? ButtonStyle::kSelected : ButtonStyle::kUnselected);
  };
  cat_btn(1094.0, 62.0, "ALL", CategoryFilter::kAll);
  cat_btn(1162.0, 56.0, "ON", CategoryFilter::kEnabled);
  cat_btn(1224.0, 66.0, "TEX", CategoryFilter::kTextures);
  cat_btn(1296.0, 68.0, "AFS", CategoryFilter::kAfs);
  cat_btn(1370.0, 92.0, "LOGIC", CategoryFilter::kLogic);
  cat_btn(1468.0, 92.0, "FX", CategoryFilter::kShaders);

  DrawPanel(cr, RectF{40.0, 130.0, 940.0, 660.0});
  const RectF search_box{60.0, 146.0, 556.0, 42.0};
  search_hit_ = AddHit(ctx, search_box, [this] { search_focused_ = true; });
  RoundedRectPath(cr, search_box, 14.0);
  SetSourceColor(cr, search_focused_ ? Color{230, 18, 84, 152} : Color{210, 6, 30, 74});
  cairo_fill(cr);
  RoundedRectPath(cr, search_box, 14.0);
  SetSourceColor(cr, search_focused_ ? kLime : Color{140, 160, 210, 255});
  cairo_set_line_width(cr, search_focused_ ? 2.5 : 1.8);
  cairo_stroke(cr);
  const std::string search_label =
      search_.empty() && !search_focused_ ? "Search mods by name, id, or author..."
                                          : (search_ + (search_focused_ ? "|" : ""));
  DrawSingleLine(cr, search_label,
                 RectF{search_box.x + 14.0, search_box.y, search_box.w - 28.0, search_box.h}, 18.0,
                 false, search_.empty() ? kSoftText : kWhite);

  DrawButton(ctx, RectF{628.0, 146.0, 142.0, 42.0}, "RESCAN", 18.0,
             [this, root, &settings] { Rescan(root, settings); });
  DrawBadge(cr, RectF{782.0, 150.0, 178.0, 34.0}, "#1 TOP WINS", kBadgeBg, kLightText);

  const RectF list_view{56.0, 200.0, 886.0, 576.0};
  list_max_scroll_ =
      std::max(0.0, static_cast<double>(filtered_.size()) * kModRowH - list_view.h);
  list_scroll_ = std::clamp(list_scroll_, 0.0, list_max_scroll_);

  if (filtered_.empty()) {
    const std::string empty_msg =
        scan_.mods.empty()
            ? ("No DOAX2 mods found in " + CompactModsPath(scan_.mods_dir, root) +
               ".\n\nPlace each mod folder (with mod.toml) inside that folder, or open "
               "CREATOR TOOLS to generate a Standard, Photo Studio Free-Cam, or Post-FX template.")
            : "No mods match the current search or category filter.";
    DrawText(cr, empty_msg, RectF{96.0, 310.0, 800.0, 240.0}, 22.0, false, kSoftText);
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
      RoundedRectPath(cr, rr, 14.0);
      Color bg = selected ? Color{215, 24, 102, 184} : Color{160, 6, 30, 76};
      if (row_hit == ctx.hover && !selected) bg = Lighter(bg, 0.14);
      SetSourceColor(cr, bg);
      cairo_fill(cr);
      RoundedRectPath(cr, rr, 14.0);
      SetSourceColor(cr, selected ? kWhite : Color{105, 160, 210, 255});
      cairo_set_line_width(cr, selected ? 2.2 : 1.4);
      cairo_stroke(cr);

      DrawText(cr, "#" + FormatInt(static_cast<int>(scan_idx) + 1),
               RectF{rr.x + 8.0, rr.y, 44.0, rr.h}, 18.0, true, kAccentLabel);

      DrawButton(ctx, RectF{rr.x + 54.0, rr.y + 6.0, 34.0, 26.0}, "\xE2\x96\xB2", 13.0,
                 [this, root, scan_idx] { MoveMod(root, scan_idx, -1); },
                 scan_idx > 0 ? ButtonStyle::kNormal : ButtonStyle::kUnselected);
      DrawButton(ctx, RectF{rr.x + 54.0, rr.y + 36.0, 34.0, 26.0}, "\xE2\x96\xBC", 13.0,
                 [this, root, scan_idx] { MoveMod(root, scan_idx, +1); },
                 scan_idx + 1 < scan_.mods.size() ? ButtonStyle::kNormal
                                                  : ButtonStyle::kUnselected);

      DrawSingleLine(cr, mod.name, RectF{rr.x + 100.0, rr.y + 4.0, 620.0, 30.0}, 21.0, true,
                     mod.valid ? kWhite : kErrorText);

      double bx = rr.x + 100.0;
      const double by = rr.y + 38.0;
      const auto emit_badge = [&](const std::string& text, Color bg_col, Color fg_col) {
        const double bw = std::max(54.0, static_cast<double>(text.size()) * 9.5 + 18.0);
        if (bx + bw > rr.x + 726.0) return;
        DrawBadge(cr, RectF{bx, by, bw, 23.0}, text, bg_col, fg_col);
        bx += bw + 6.0;
      };
      if (!mod.valid) {
        emit_badge("REJECTED", kDangerFill, kWhite);
      }
      if (!mod.conflicts.empty()) {
        emit_badge("CONFLICT (" + FormatInt(static_cast<int>(mod.conflicts.size())) + ")",
                   kWarnFill, kNavy);
      }
      if (mod.has_slab_warning) {
        emit_badge("SLAB WARN", kWarnFill, kNavy);
      }
      for (const auto badge : mod.badges) {
        const bool is_so = badge == doax2_mods::BadgeKind::kNativeSo;
        emit_badge(doax2_mods::BadgeLabel(badge), is_so ? kDangerFill : kBadgeBg, kWhite);
      }

      const RectF tog{rr.x + rr.w - 144.0, rr.y + 12.0, 130.0, 44.0};
      if (mod.valid) {
        DrawButton(ctx, tog, mod.enabled ? "ON" : "OFF", 21.0,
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
        DrawBadge(cr, tog, "BLOCKED", kDangerFill, kWhite);
      }
    }
    cairo_restore(cr);

    if (list_max_scroll_ > 0.0) {
      const RectF track{954.0, 238.0, 10.0, 500.0};
      SetSourceColor(cr, Color{70, 160, 210, 255});
      cairo_rectangle(cr, track.x, track.y, track.w, track.h);
      cairo_fill(cr);
      const double thumb_h =
          std::max(44.0, track.h * list_view.h / (list_view.h + list_max_scroll_));
      const double thumb_y = track.y + (track.h - thumb_h) * (list_scroll_ / list_max_scroll_);
      RoundedRectPath(cr, RectF{track.x - 2.0, thumb_y, track.w + 4.0, thumb_h}, 6.0);
      SetSourceColor(cr, Color{230, 200, 230, 255});
      cairo_fill(cr);
    }
  }

  DrawInspector(ctx, root, parent);

  DrawButton(ctx, RectF{40.0, 812.0, 190.0, 76.0}, "\xE2\x80\xB9  BACK", 28.0,
             [on_leave] {
               if (on_leave) on_leave();
             });
  DrawButton(ctx, RectF{244.0, 812.0, 250.0, 76.0}, "OPEN MODS FOLDER", 20.0,
             [root, &settings] {
               OpenFolder(root,
                          doax2::ResolveModsDir(settings.mods_dir, root, doax2::ResolveHomeDir()));
             });
  DrawButton(ctx, RectF{508.0, 812.0, 232.0, 76.0}, "CHOOSE FOLDER...", 19.0,
             [this, root, parent, &settings, persist_settings] {
               const auto chosen = ChooseModsFolderDialog(parent);
               if (!chosen.empty()) {
                 settings.mods_dir = CompactModsPath(chosen, root);
                 if (persist_settings) persist_settings();
                 Rescan(root, settings);
                 note_ = "Mods folder: " + settings.mods_dir;
                 note_error_ = false;
               }
             });
  const std::filesystem::path sel_dir =
      (selected_scan_index_ >= 0 && selected_scan_index_ < static_cast<int>(scan_.mods.size()))
          ? scan_.mods[static_cast<std::size_t>(selected_scan_index_)].root_dir
          : std::filesystem::path{};
  DrawButton(ctx, RectF{754.0, 812.0, 246.0, 76.0}, "ARCHIVE BROWSER", 20.0,
             [this, root, sel_dir] {
               tools_modal_.Open(ModToolsModal::Tab::kArchiveBrowser, root, sel_dir);
             });
  DrawButton(ctx, RectF{1014.0, 812.0, 232.0, 76.0}, "CREATOR TOOLS", 20.0,
             [this, root, sel_dir] {
               tools_modal_.Open(ModToolsModal::Tab::kCreatorTools, root, sel_dir);
             });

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
  DrawText(cr, footer_msg, RectF{1260.0, 812.0, 300.0, 76.0}, 16.5, footer_err,
           footer_err ? kErrorText : kSoftText, HAlign::kFar, VAlign::kCenter, false);

  DrawOptionsModal(ctx, root);
  tools_modal_.Paint(ctx, root, settings, parent, persist_settings,
                     [this, root, &settings](const std::filesystem::path& created_dir) {
                       const std::string target_id =
                           created_dir.empty() ? std::string{} : created_dir.filename().string();
                       Rescan(root, settings, target_id);
                     });
}

}
