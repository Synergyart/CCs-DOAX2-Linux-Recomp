#include "launcher/pages.h"

#include <algorithm>
#include <array>
#include <string>
#include <utility>
#include <vector>

#include "launcher/host.h"
#include "launcher/save_core.h"
#include "launcher_assets_data.h"

namespace doax2_launcher {

namespace {

std::string FormatZackDollars(std::uint32_t value) {
  const std::string raw = std::to_string(value);
  std::string out;
  const std::size_t n = raw.size();
  for (std::size_t i = 0; i < n; ++i) {
    if (i > 0 && (n - i) % 3 == 0) out.push_back(',');
    out.push_back(raw[i]);
  }
  return out;
}

std::string TopRightSystemStatus(const PageEnv& env) {
  const bool is60 = env.settings.frame_rate_mode == kMode60;
  const std::string fps = is60 ? "60 FPS" : "30 FPS";
  const std::string renderer =
      env.settings.renderer == Renderer::kVulkanNative ? "Vulkan Native" : "Vulkan Emulated";
  return fps + "  \xE2\x80\xA2  " + renderer + "  \xE2\x80\xA2  " + doax2_launcher_assets::kVersion;
}

std::string ShortModsSummary(const PageEnv& env) {
  if (env.settings.mods_safe_mode) return "Safe Mode";
  if (env.settings.mods_enabled && env.active_mod_count > 0) {
    return FormatInt(static_cast<int>(env.active_mod_count)) +
           (env.active_mod_count == 1 ? " Mod Active" : " Mods Active");
  }
  return "Vanilla";
}

void PaintSubPage(DrawContext& ctx, const PageEnv& env, const char* title, const char* card_title,
                  const std::string& header_right, const std::vector<Row>& rows,
                  const RowStyle& style, double header_y, double header_h) {
  auto navigate = env.navigate;
  auto go_home = [navigate] { navigate(Page::kMain); };
  DrawSubPageChrome(ctx, title, go_home, TopRightSystemStatus(env));

  const double panel_x = 110.0;
  const double panel_w = 1380.0;
  DrawGlassCardHeader(ctx.cr, RectF{panel_x, header_y, panel_w, header_h}, card_title,
                      header_h >= 54.0 ? 25.0 : 22.0, HAlign::kNear, header_right);

  const double panel_y = header_y + header_h + 10.0;
  const double pad_v = rows.size() >= 8 ? 10.0 : 12.0;
  const double panel_h = style.height * static_cast<double>(rows.size()) + pad_v * 2.0;
  DrawGlassPanel(ctx.cr, RectF{panel_x, panel_y, panel_w, panel_h}, 14.0);
  DrawRows(ctx, rows, panel_y + pad_v, style, panel_x, panel_w);

  const XboxGlyph back_glyph = XboxGlyph::kB;
  DrawGlassPill(ctx, RectF{panel_x, 778.0, 260.0, 54.0}, "\xE2\x80\xB9  BACK", 24.0, go_home,
                ButtonStyle::kNormal, false, {}, {}, &back_glyph);
  DrawStyledText(ctx.cr, "Changes save automatically to config/launcher.ini",
                 RectF{panel_x + 280.0, 778.0, panel_w - 280.0, 54.0}, 18.5,
                 TextStyle::kBoldItalic, kTextSecondary, HAlign::kFar, VAlign::kCenter, true);

  DrawXboxLegendBar(
      ctx,
      {
          {XboxGlyph::kA, "Toggle / Step", {}},
          {XboxGlyph::kB, "Back to Island", go_home},
          {XboxGlyph::kDpad, "Navigate", {}},
      },
      "CC's DOAX2 Linux Recomp");
}

void DrawBindBox(DrawContext& ctx, const PageEnv& env, const RectF& r, std::size_t action, int slot,
                 bool pad) {
  cairo_t* cr = ctx.cr;
  Settings* settings = &env.settings;
  InputController* input = &env.input;
  auto persist = env.persist_settings;
  auto redraw = env.queue_redraw;
  const int id = AddHit(
      ctx, r,
      [input, settings, persist, redraw, action, slot, pad] {
        input->BeginCapture(action, slot, pad, *settings, persist, redraw);
      },
      [input, settings, persist, action, slot, pad] {
        (pad ? settings->pad : settings->keys)[action][static_cast<std::size_t>(slot)].clear();
        input->SetNote(std::string(kKeyActions[action].label) +
                       (pad ? " button cleared." : " key cleared."));
        persist();
      });
  const bool capturing = env.input.IsCapturingSlot(action, slot, pad);
  const bool active = (id == ctx.hover || id == ctx.focus);
  const std::string& bind =
      (pad ? env.settings.pad : env.settings.keys)[action][static_cast<std::size_t>(slot)];
  const double rad = r.h * 0.5;

  Color top = capturing     ? kPlayGreenTop
              : bind.empty() ? Color{180, 22, 30, 48}
                             : Color{208, 56, 94, 152};
  Color bot = capturing     ? kPlayGreenBot
              : bind.empty() ? Color{196, 14, 20, 34}
                             : Color{220, 28, 56, 108};
  if (active && !capturing) {
    top = Lighter(kPillBlueTop, 0.08);
    bot = kPillBlueBot;
  }
  FillGlassRect(cr, r, rad, top, bot, r.h * 0.48, 96, 36);

  RoundedRectPath(cr, r, rad);
  SetSourceColor(cr, (capturing || active) ? kTextPrimary : WithAlpha(kGlassBorderRim, 168));
  cairo_set_line_width(cr, (capturing || active) ? 2.4 : 1.5);
  cairo_stroke(cr);

  const std::string text = capturing ? (pad ? "Press button" : "Press key")
                           : pad     ? PadLabel(bind, env.input.Family())
                                     : KeyLabel(bind);
  const Color fg =
      capturing ? kTextPrimary : bind.empty() ? Color{210, 188, 206, 232} : kTextPrimary;
  DrawStyledText(cr, text, r, (pad && capturing) ? 15.0 : 17.5, TextStyle::kBold, fg,
                 HAlign::kCenter, VAlign::kCenter, !bind.empty() || capturing);
}

void DrawControllerStatus(cairo_t* cr, InputController& input, const RectF& r) {
  const bool connected = input.PollConnected();
  const char* name = input.Family() == PadFamily::kXbox          ? "Xbox"
                     : input.Family() == PadFamily::kPlayStation ? "PlayStation"
                     : input.Family() == PadFamily::kNintendo    ? "Switch"
                                                                 : "Connected";
  const double rad = r.h * 0.5;
  RoundedRectPath(cr, r, rad);
  SetVerticalGradient(cr, r.y, r.y + r.h, connected ? kPlayGreenTop : kDangerTop,
                      connected ? kPlayGreenBot : kDangerBot);
  cairo_fill(cr);
  RoundedRectPath(cr, r, rad);
  SetSourceColor(cr, WithAlpha(kGlassBorderRim, 224));
  cairo_set_line_width(cr, 2.0);
  cairo_stroke(cr);
  DrawStyledText(cr, connected ? name : "Not found", r, 19.5, TextStyle::kBold, kTextPrimary,
                 HAlign::kCenter, VAlign::kCenter, true);
}

struct MainPreviewCopy {
  const char* header;
  std::string line1;
  std::string line2;
};

MainPreviewCopy BuildMainPreviewCopy(int section, const PageEnv& env) {
  const bool is60 = env.settings.frame_rate_mode == kMode60;
  const std::string res = FormatInt(env.settings.width) + "x" + FormatInt(env.settings.height);
  const std::string scale = FormatInt(env.settings.scale) + "x Scale";
  switch (section) {
    case 1:
      return {"GRAPHICS & VULKAN",
              res + "  \xE2\x80\xA2  " + scale + "  \xE2\x80\xA2  " +
                  (env.settings.fullscreen ? "Fullscreen" : "Windowed"),
              (env.settings.renderer == Renderer::kVulkanNative ? "Vulkan Native" : "Vulkan Emulated") +
                  std::string("  \xE2\x80\xA2  GPU: ") +
                  VulkanGpuDisplayLabel(env.settings.vulkan_gpu, env.gpus)};
    case 2:
      return {"GAMEPLAY & AUDIO",
              std::string("Music: ") + (env.settings.keep_song ? "Continuous" : "Original") +
                  "  \xE2\x80\xA2  Winnings: " +
                  (env.settings.money_multiplier == 1
                       ? "Normal"
                       : FormatInt(env.settings.money_multiplier) + "x"),
              std::string("FPS Overlay: ") + (env.settings.fps_overlay ? "ON" : "OFF") +
                  "  \xE2\x80\xA2  Diagnostics: " + (env.settings.diagnostics ? "ON" : "OFF")};
    case 3:
      return {"HI-RES PHOTO STUDIO",
              std::string("PC PNG Capture: ") + (env.settings.hires_photos ? "Enabled" : "Off"),
              std::string("Photo FXAA: ") + (env.settings.photo_fxaa ? "ON" : "OFF") +
                  "  \xE2\x80\xA2  Supersample: " + (env.settings.photo_supersample ? "ON" : "OFF")};
    case 4:
      return {"XBOX 360 & KEYBOARD",
              std::string("Keyboard Controls: ") + (env.settings.keyboard ? "Enabled" : "Disabled"),
              "Full Xbox 360 / PlayStation / Switch gamepad remapping"};
    case 5: {
      if (env.vacation.active && env.vacation.player_girl >= 0 &&
          env.vacation.player_girl < doax2_save::kGirlCount) {
        return {"VACATION SAVE DATA",
                std::string(doax2_save::kGirlNames[env.vacation.player_girl]) + "  \xE2\x80\xA2  Day " +
                    std::to_string(env.vacation.day) + " " +
                    doax2_save::TimeOfDayName(env.vacation.time_of_day),
                "Zack Dollars: " + FormatZackDollars(env.vacation.money) +
                    "  \xE2\x80\xA2  Edit Girls, Collections & Vacation"};
      }
      return {"VACATION SAVE DATA", "Edit ups.dat Inventory, Collections & Minigames",
              "Automatic backups saved to save-backup on startup"};
    }
    case 6:
      return {"MODS & ARCHIVES",
              "Profile: " + env.settings.mods_profile + "  \xE2\x80\xA2  " + ShortModsSummary(env),
              "Manage textures, AFS overrides, shaders & creator templates"};
    default: {
      if (env.vacation.active && env.vacation.player_girl >= 0 &&
          env.vacation.player_girl < doax2_save::kGirlCount) {
        return {"NEW ZACK ISLAND",
                std::string("Active Vacation: ") +
                    doax2_save::kGirlNames[env.vacation.player_girl] + "  \xE2\x80\xA2  Day " +
                    std::to_string(env.vacation.day) + " " +
                    doax2_save::TimeOfDayName(env.vacation.time_of_day),
                "Zack Dollars: " + FormatZackDollars(env.vacation.money) + "  \xE2\x80\xA2  " +
                    (is60 ? "Native 60 FPS Ready" : "Classic 30 FPS Ready")};
      }
      return {"NEW ZACK ISLAND",
              is60 ? "Native 60 FPS  \xE2\x80\xA2  Linux Vulkan Recompilation"
                   : "Classic 30 FPS  \xE2\x80\xA2  Linux Vulkan Recompilation",
              res + "  \xE2\x80\xA2  " + scale + "  \xE2\x80\xA2  " + ShortModsSummary(env)};
    }
  }
}

}

void PaintMain(DrawContext& ctx, const PageEnv& env) {
  cairo_t* cr = ctx.cr;
  Settings* settings = &env.settings;
  auto persist = env.persist_settings;
  auto navigate = env.navigate;
  const bool is60 = settings->frame_rate_mode == kMode60;

  DrawDriftwoodPlaque(cr, RectF{28.0, 16.0, 458.0, 82.0}, "DOAX2", "LINUX RECOMP", "CC's", false);

  const int primary_girl = std::clamp(env.vacation.player_girl, 0, doax2_save::kGirlCount - 1);
  const int partner_girl =
      (env.vacation.partner_girl >= 0 && env.vacation.partner_girl < doax2_save::kGirlCount)
          ? env.vacation.partner_girl
          : (primary_girl == 1 ? 5 : 1);
  const RectF primary_oval{50.0, 78.0, 82.0, 100.0};
  const RectF partner_oval{140.0, 94.0, 62.0, 76.0};
  const int p1_hit = AddHit(ctx, primary_oval, env.open_save_editor, {}, false);
  const int p2_hit = AddHit(ctx, partner_oval, env.open_save_editor, {}, false);
  const bool portrait_hover = (p1_hit == ctx.hover || p2_hit == ctx.hover);
  DrawPortraitBubble(cr, primary_oval, ctx.portraits, primary_girl, portrait_hover);
  DrawPortraitBubble(cr, partner_oval, ctx.portraits, partner_girl, portrait_hover);

  const std::string girl_line =
      env.vacation.active ? std::string(doax2_save::kGirlNames[primary_girl]) : "New Zack Island";
  const std::string partner_line =
      env.vacation.active
          ? (env.vacation.partner_girl >= 0 && env.vacation.partner_girl < doax2_save::kGirlCount
                 ? std::string("Partner: ") + doax2_save::kGirlNames[env.vacation.partner_girl]
                 : std::string("Solo Vacation"))
          : "Click portraits for Save Editor";
  DrawStyledText(cr, girl_line, RectF{212.0, 108.0, 268.0, 30.0}, 20.0, TextStyle::kBoldItalic,
                 kTextPrimary, HAlign::kNear, VAlign::kCenter, true);
  DrawStyledText(cr, partner_line, RectF{212.0, 136.0, 268.0, 24.0}, 15.0, TextStyle::kBold,
                 kTextSecondary, HAlign::kNear, VAlign::kCenter, true);

  const std::string status_top =
      env.vacation.active
          ? ("Day " + std::to_string(env.vacation.day) + " " +
             doax2_save::TimeOfDayName(env.vacation.time_of_day) + "  \xE2\x80\xA2  " +
             (is60 ? "60 FPS" : "30 FPS"))
          : ((is60 ? std::string("60 FPS") : std::string("30 FPS")) + "  \xE2\x80\xA2  " +
             (settings->renderer == Renderer::kVulkanNative ? "Vulkan Native" : "Vulkan Emulated"));
  const std::string status_sub = std::string(doax2_launcher_assets::kVersion) + "  \xE2\x80\xA2  " +
                                 VulkanGpuDisplayLabel(settings->vulkan_gpu, env.gpus) +
                                 "  \xE2\x80\xA2  " + ShortModsSummary(env);
  DrawStyledText(cr, status_top, RectF{1044.0, 18.0, 512.0, 44.0}, 32.0,
                 TextStyle::kExtraBoldItalic, kTextPrimary, HAlign::kFar, VAlign::kCenter, true,
                 0.4);
  DrawStyledText(cr, status_sub, RectF{1044.0, 64.0, 512.0, 30.0}, 18.0, TextStyle::kBoldItalic,
                 kTextSecondary, HAlign::kFar, VAlign::kCenter, true, 0.2);

  std::string mod_badge;
  Color mod_badge_bg{};
  if (settings->mods_safe_mode) {
    mod_badge = "SAFE MODE";
    mod_badge_bg = kDangerFill;
  } else if (settings->mods_enabled && env.active_mod_count > 0) {
    mod_badge = FormatInt(static_cast<int>(env.active_mod_count)) + " ACTIVE";
    mod_badge_bg = kGreen;
  } else {
    mod_badge = "VANILLA";
    mod_badge_bg = kPillSmokeMid;
  }

  const XboxGlyph play_glyph = XboxGlyph::kA;
  const double stack_x = 48.0;
  const double stack_w = 386.0;
  const double pill_h = 56.0;
  const double step_y = 70.0;
  const double y0 = 204.0;

  std::array<int, 7> pill_ids{};
  pill_ids[0] = DrawGlassPill(ctx, RectF{stack_x, y0 + step_y * 0.0, stack_w, pill_h}, "PLAY DOAX2",
                              23.5, env.launch_game, ButtonStyle::kAccent, true, {}, {},
                              &play_glyph);
  pill_ids[1] = DrawGlassPill(ctx, RectF{stack_x, y0 + step_y * 1.0, stack_w, pill_h},
                              "GRAPHICS SETTINGS", 21.5, [navigate] { navigate(Page::kGraphics); },
                              ButtonStyle::kNormal, true);
  pill_ids[2] = DrawGlassPill(ctx, RectF{stack_x, y0 + step_y * 2.0, stack_w, pill_h}, "SETTINGS",
                              21.5, [navigate] { navigate(Page::kSettings); },
                              ButtonStyle::kNormal, true);
  pill_ids[3] = DrawGlassPill(ctx, RectF{stack_x, y0 + step_y * 3.0, stack_w, pill_h},
                              "PHOTO SETTINGS", 21.5, [navigate] { navigate(Page::kPhotos); },
                              ButtonStyle::kNormal, true);
  pill_ids[4] = DrawGlassPill(ctx, RectF{stack_x, y0 + step_y * 4.0, stack_w, pill_h},
                              "INPUT CONTROLS", 21.5, [navigate] { navigate(Page::kInput); },
                              ButtonStyle::kNormal, true);
  pill_ids[5] = DrawGlassPill(ctx, RectF{stack_x, y0 + step_y * 5.0, stack_w, pill_h},
                              "SAVE EDITOR", 21.5, env.open_save_editor, ButtonStyle::kNormal,
                              true);
  pill_ids[6] = DrawGlassPill(ctx, RectF{stack_x, y0 + step_y * 6.0, stack_w, pill_h},
                              "MOD MANAGER", 21.5, env.open_mods, ButtonStyle::kNormal, true,
                              mod_badge, mod_badge_bg);

  static int preview_section = 0;
  for (int i = 0; i < 7; ++i) {
    if (pill_ids[static_cast<std::size_t>(i)] == ctx.hover ||
        pill_ids[static_cast<std::size_t>(i)] == ctx.focus) {
      preview_section = i;
      break;
    }
  }
  const MainPreviewCopy copy = BuildMainPreviewCopy(preview_section, env);

  const double card_x = 1044.0;
  const double card_w = 512.0;
  DrawGlassCardHeader(cr, RectF{card_x, 198.0, card_w, 58.0}, copy.header, 24.5, HAlign::kCenter);
  DrawGlassPanel(cr, RectF{card_x, 266.0, card_w, 558.0}, 14.0);

  const RectF preview_r{card_x + 18.0, 284.0, card_w - 36.0, 206.0};
  const LoadedImage& preview_img =
      env.vacation.time_of_day == 2   ? env.preview_evening
      : env.vacation.time_of_day == 3 ? env.preview_night
                                      : env.preview_morning;
  if (preview_img.surface) {
    DrawImageCover(cr, preview_img, preview_r, 10.0);
  } else {
    RoundedRectPath(cr, preview_r, 10.0);
    SetVerticalGradient(cr, preview_r.y, preview_r.y + preview_r.h, kPillBlueTop, kDeepBlue);
    cairo_fill(cr);
  }
  const double scrim_h = preview_r.h * 0.46;
  const double scrim_y = preview_r.y + preview_r.h - scrim_h;
  const double scrim_rad = std::min(10.0, std::min(preview_r.w * 0.5, scrim_h));
  cairo_pattern_t* scrim =
      cairo_pattern_create_linear(0.0, scrim_y, 0.0, preview_r.y + preview_r.h);
  cairo_pattern_add_color_stop_rgba(scrim, 0.0, 8.0 / 255.0, 14.0 / 255.0, 24.0 / 255.0, 0.0);
  cairo_pattern_add_color_stop_rgba(scrim, 0.42, 8.0 / 255.0, 14.0 / 255.0, 24.0 / 255.0, 0.72);
  cairo_pattern_add_color_stop_rgba(scrim, 1.0, 6.0 / 255.0, 10.0 / 255.0, 20.0 / 255.0, 0.88);
  cairo_new_sub_path(cr);
  cairo_move_to(cr, preview_r.x, scrim_y);
  cairo_line_to(cr, preview_r.x + preview_r.w, scrim_y);
  cairo_line_to(cr, preview_r.x + preview_r.w, preview_r.y + preview_r.h - scrim_rad);
  cairo_arc(cr, preview_r.x + preview_r.w - scrim_rad, preview_r.y + preview_r.h - scrim_rad,
            scrim_rad, 0.0, kPi * 0.5);
  cairo_arc(cr, preview_r.x + scrim_rad, preview_r.y + preview_r.h - scrim_rad, scrim_rad,
            kPi * 0.5, kPi);
  cairo_close_path(cr);
  cairo_set_source(cr, scrim);
  cairo_fill(cr);
  cairo_pattern_destroy(scrim);

  RoundedRectPath(cr, preview_r, 10.0);
  SetSourceColor(cr, kGlassBorderRim);
  cairo_set_line_width(cr, 2.0);
  cairo_stroke(cr);

  DrawSingleLine(cr, copy.line1,
                 RectF{preview_r.x + 14.0, preview_r.y + preview_r.h - 58.0, preview_r.w - 28.0,
                       26.0},
                 17.5, true, kTextPrimary, true);
  DrawSingleLine(cr, copy.line2,
                 RectF{preview_r.x + 14.0, preview_r.y + preview_r.h - 32.0, preview_r.w - 28.0,
                       22.0},
                 14.5, false, kTextSecondary, true);

  DrawStyledText(cr, "FRAME RATE", RectF{card_x + 20.0, 508.0, 146.0, 52.0}, 18.5, TextStyle::kBold,
                 kTextPrimary, HAlign::kNear, VAlign::kCenter, true);
  DrawGlassPill(
      ctx, RectF{card_x + 174.0, 508.0, 154.0, 52.0}, "30 FPS", 21.0,
      [settings, persist] {
        settings->frame_rate_mode = kMode30;
        persist();
      },
      !is60 ? ButtonStyle::kSelected : ButtonStyle::kUnselected);
  DrawGlassPill(
      ctx, RectF{card_x + 340.0, 508.0, 154.0, 52.0}, "60 FPS", 21.0,
      [settings, persist] {
        settings->frame_rate_mode = kMode60;
        persist();
      },
      is60 ? ButtonStyle::kSelected : ButtonStyle::kUnselected);

  const RectF well{card_x + 18.0, 578.0, card_w - 36.0, 118.0};
  DrawGlassWell(cr, well, 10.0, false);
  const std::string display_val =
      FormatInt(settings->width) + "x" + FormatInt(settings->height) + "  \xE2\x80\xA2  " +
      FormatInt(settings->scale) + "x  \xE2\x80\xA2  " +
      (settings->fullscreen ? "Fullscreen" : "Windowed");
  const std::string gpu_val = VulkanGpuDisplayLabel(settings->vulkan_gpu, env.gpus);
  const std::string mods_val =
      settings->mods_safe_mode ? "Safe Mode (Bypassed)"
                               : (ShortModsSummary(env) + " (" + settings->mods_profile + ")");
  const std::array<std::pair<const char*, std::string>, 3> telemetry = {{
      {"DISPLAY", display_val},
      {"GPU", gpu_val},
      {"MODS", mods_val},
  }};
  for (std::size_t i = 0; i < telemetry.size(); ++i) {
    const double ry = well.y + 7.0 + static_cast<double>(i) * 35.0;
    if (i > 0) DrawGlassDivider(cr, well.x + 12.0, well.x + well.w - 12.0, ry);
    DrawStyledText(cr, telemetry[i].first, RectF{well.x + 16.0, ry, 106.0, 34.0}, 14.5,
                   TextStyle::kBold, kAccentLabel, HAlign::kNear, VAlign::kCenter, false);
    DrawSingleLine(cr, telemetry[i].second,
                   RectF{well.x + 122.0, ry, well.w - 138.0, 34.0}, 16.5, true, kTextPrimary,
                   false);
  }

  const XboxGlyph start_glyph = XboxGlyph::kStart;
  DrawGlassPill(ctx, RectF{card_x + 18.0, 714.0, card_w - 36.0, 88.0},
                is60 ? "LAUNCH DOAX2 (60 FPS)" : "LAUNCH DOAX2 (30 FPS)", 25.0, env.launch_game,
                ButtonStyle::kAccent, false, {}, {}, &start_glyph);

  DrawStatus(cr, env.status, env.status_error, 766.0, 48.0, 964.0);

  DrawXboxLegendBar(
      ctx,
      {
          {XboxGlyph::kA, "Select", {}},
          {XboxGlyph::kX, is60 ? "Switch to 30 FPS" : "Switch to 60 FPS",
           [settings, persist] {
             settings->frame_rate_mode = (settings->frame_rate_mode == kMode60) ? kMode30 : kMode60;
             persist();
           }},
          {XboxGlyph::kY, "Launch DOAX2", env.launch_game},
          {XboxGlyph::kDpad, "Navigate", {}},
      },
      "CC's DOAX2 Linux Recomp");
}

void PaintSettings(DrawContext& ctx, const PageEnv& env) {
  Settings* settings = &env.settings;
  const std::filesystem::path root = env.root;
  std::vector<Row> rows = {
      {"Continuous Music Playback",
       "The current song keeps playing to its end instead of restarting whenever you change "
       "scenes, start a minigame or an event begins. When it ends, the soundtrack carries on with "
       "the next song.\n\n"
       "Pre-rendered movies and returning to the title screen still stop the music. Off is the "
       "game's original behaviour.",
       [settings](DrawContext& c, const RectF& r) {
         DrawToggle(c, ToggleRect(r), &settings->keep_song);
       }},
      {"Winnings Multiplier",
       "Multiplies the money you win in the casino (blackjack, poker, roulette, slots) and the "
       "prize money from minigames.\n\n"
       "Only winnings are multiplied: bets, losses and shop prices stay the same. Normal is the "
       "game's original amounts.",
       [settings](DrawContext& c, const RectF& r) {
         const std::string label = settings->money_multiplier == 1
                                       ? "Normal"
                                       : FormatInt(settings->money_multiplier) + "x";
         DrawSelector(c, r, label, [settings](int dir) {
           StepOption(settings->money_multiplier, std::vector<int>{1, 10, 15, 20, 100}, dir);
         });
       }},
      {"Show FPS Overlay",
       "Shows the current frame rate in the corner of the game window.\n\n"
       "Useful for checking that the game holds 30 or 60 FPS on your PC.",
       [settings](DrawContext& c, const RectF& r) {
         DrawToggle(c, ToggleRect(r), &settings->fps_overlay);
       }},
      {"Diagnostic Logging",
       "Writes detailed logs for bug reports to the out/game/logs folder.\n\n"
       "It lowers performance, so leave it off for normal play and turn it on only when you are "
       "reporting a problem or are asked for logs.",
       [settings](DrawContext& c, const RectF& r) {
         DrawToggle(c, ToggleRect(r), &settings->diagnostics);
       }},
      {"Log Files",
       "Opens the folder with the game's log files.\n\n"
       "When reporting a problem, attach the newest doax2_<number>.log (and doax2_<number>.1.log "
       "if there is one). Never share game files.",
       [root](DrawContext& c, const RectF& r) {
         DrawGlassPill(c, r, "OPEN LOGS FOLDER", 21.0, [root] { OpenLogsFolder(root); },
                       ButtonStyle::kNormal);
       }},
  };
  PaintSubPage(ctx, env, "SETTINGS", "GAMEPLAY & AUDIO", "Music, Winnings & Logs", rows,
               RowStyle{94.0, 29.0}, 116.0, 56.0);
}

void PaintPhotos(DrawContext& ctx, const PageEnv& env) {
  Settings* settings = &env.settings;
  const LoadedImage* fxaa_img = &env.example_fxaa;
  const LoadedImage* ss_img = &env.example_supersample;
  std::vector<Row> rows = {
      {"Save Photos to PC",
       "Every photo you take with the in-game camera is also saved as a PNG at the game's full "
       "resolution (for example 2160 x 1440 at 2x Resolution Scale) in the photos folder next to "
       "this launcher, named by date and time.\n\n"
       "The in-game photo album is not changed and keeps its normal-size photos.",
       [settings](DrawContext& c, const RectF& r) {
         DrawToggle(c, ToggleRect(r), &settings->hires_photos);
       }},
      {"Photo FXAA",
       "Runs an FXAA edge-smoothing pass on each saved photo, so thin details such as eyelashes "
       "and hair have smoother edges.\n\n"
       "It can make textures look slightly softer. It only changes the saved PNG, not the game.",
       [settings, fxaa_img](DrawContext& c, const RectF& r) {
         DrawToggleWithExample(c, r, &settings->photo_fxaa, fxaa_img, "Photo FXAA - example");
       }},
      {"Supersampled Photos",
       "Saves each photo at two thirds of the size the game renders, averaging the extra pixels "
       "for much smoother edges: 3x Resolution Scale (2160p) gives 2160 x 1440 photos, 2x (1440p) "
       "gives 1440 x 960.\n\n"
       "Needs Resolution Scale 2x or higher; at 1x photos are saved at full size. With this and "
       "Photo FXAA off, photos are saved at full size and sharp.",
       [settings, ss_img](DrawContext& c, const RectF& r) {
         DrawToggleWithExample(c, r, &settings->photo_supersample, ss_img,
                               "Supersampled Photos - example");
       }},
  };
  PaintSubPage(ctx, env, "PHOTO SETTINGS", "HI-RES PHOTO STUDIO", "PNG Capture & Smoothing", rows,
               RowStyle{106.0, 30.0}, 116.0, 56.0);
}

void PaintGraphics(DrawContext& ctx, const PageEnv& env) {
  Settings* settings = &env.settings;
  const auto* modes = &env.modes;
  const auto* gpus = &env.gpus;
  std::vector<Row> rows = {
      {"Resolution",
       "Sets the size of the game window, or the screen resolution when Fullscreen is on.\n\n"
       "The game draws its picture at its own internal resolution and scales it to this size. For "
       "a sharper picture, raise Resolution Scale as well.",
       [settings, modes](DrawContext& c, const RectF& r) {
         const std::string res = FormatInt(settings->width) + " x " + FormatInt(settings->height);
         DrawSelector(c, r, res, [settings, modes](int dir) {
           auto current = std::pair{settings->width, settings->height};
           StepOption(current, *modes, dir);
           settings->width = current.first;
           settings->height = current.second;
         });
       }},
      {"Fullscreen",
       "Runs the game fullscreen at the chosen resolution instead of in a window.\n\n"
       "Turn it off to play in a window you can move next to other programs.",
       [settings](DrawContext& c, const RectF& r) {
         DrawToggle(c, ToggleRect(r), &settings->fullscreen);
       }},
      {"Resolution Scale",
       "Renders the game at a multiple of the Xbox 360's 1280 x 720 resolution: 2x is "
       "2560 x 1440, 3x is 3840 x 2160.\n\n"
       "Higher values give a much sharper image but need a much faster GPU. 1x is the original "
       "look.",
       [settings](DrawContext& c, const RectF& r) {
         const std::string label =
             settings->scale == 1 ? "1x (native)" : FormatInt(settings->scale) + "x";
         DrawSelector(c, r, label, [settings](int dir) {
           StepOption(settings->scale, std::vector<int>{1, 2, 3, 4}, dir);
         });
       }},
      {"MSAA Mode",
       "On the Xbox 360 the game smooths edges with 2x multisample anti-aliasing (MSAA).\n\n"
       "Native uses your graphics card's own 2x MSAA: correct on most GPUs. Emulated uses a "
       "slower compatibility path; switch to it only if you see rendering problems. Off draws "
       "without MSAA: the fastest, for lower-end graphics cards; turn on Post-Process "
       "Anti-Aliasing (FXAA) to smooth the edges instead.",
       [settings](DrawContext& c, const RectF& r) {
         int mode = settings->msaa_off ? 2 : settings->native_2x_msaa ? 0 : 1;
         static constexpr const char* kNames[3] = {"Native 2x", "Emulated 2x", "Off (use FXAA)"};
         DrawSelector(c, r, kNames[mode], [settings, mode](int dir) mutable {
           StepOption(mode, std::vector<int>{0, 1, 2}, dir);
           settings->msaa_off = mode == 2;
           if (mode != 2) settings->native_2x_msaa = mode == 0;
         });
       }},
      {"Renderer",
       "Vulkan (Native) draws the game's render passes the way the game describes them instead of "
       "emulating the Xbox 360's 10 MB EDRAM: the main scene is drawn once, clears are done by "
       "your graphics card directly and repeated copies only update what changed. Lower CPU and "
       "GPU load.\n\n"
       "Vulkan (Emulated) is the original, slowest path; switch to it if you see anything drawn "
       "wrongly, and report the problem.",
       [settings](DrawContext& c, const RectF& r) {
         const bool native = settings->renderer == Renderer::kVulkanNative;
         DrawSelector(c, r, native ? "Vulkan (Native)" : "Vulkan (Emulated)", [settings](int) {
           settings->renderer = settings->renderer == Renderer::kVulkanEmulated
                                    ? Renderer::kVulkanNative
                                    : Renderer::kVulkanEmulated;
         });
       }},
      {"Graphics Card (GPU)",
       "Selects which Vulkan graphics card runs DOAX2 on multi-GPU systems.\n\n"
       "Auto picks the primary discrete GPU automatically. Pick a specific GPU to pin it across "
       "launches.",
       [settings, gpus](DrawContext& c, const RectF& r) {
         DrawSelector(c, r, VulkanGpuDisplayLabel(settings->vulkan_gpu, *gpus),
                      [settings, gpus](int dir) {
                        std::vector<int> choices = {-1};
                        for (std::size_t i = 0; i < gpus->size(); ++i) {
                          choices.push_back(static_cast<int>(i));
                        }
                        int cur = MatchVulkanGpuIndex(settings->vulkan_gpu, *gpus);
                        StepOption(cur, choices, dir);
                        settings->vulkan_gpu = VulkanGpuSettingValueForIndex(cur, *gpus);
                      });
       }},
      {"Post-Process Anti-Aliasing",
       "Adds FXAA, an extra edge-smoothing filter, to the final image. FXAA Extreme smooths "
       "more.\n\n"
       "Both make the picture slightly softer and cost a little performance. Off keeps the "
       "original image.",
       [settings](DrawContext& c, const RectF& r) {
         static constexpr const char* kNames[3] = {"Off", "FXAA", "FXAA Extreme"};
         DrawSelector(c, r, kNames[settings->post_process_aa], [settings](int dir) {
           StepOption(settings->post_process_aa, std::vector<int>{0, 1, 2}, dir);
         });
       }},
      {"Character Shadows",
       "The real-time shadows that the characters and moving objects cast.\n\n"
       "Turning them off saves a little GPU and CPU time on slower PCs. Shadows that are part of "
       "the scenery (trees, buildings) stay.",
       [settings](DrawContext& c, const RectF& r) {
         DrawToggle(c, ToggleRect(r), &settings->shadows);
       }},
      {"Anisotropic Filtering",
       "Keeps textures sharp when they are seen at a steep angle, such as the sand, the water and "
       "floors.\n\n"
       "Game default keeps the game's own setting; 16x is the sharpest. The performance cost is "
       "very small on modern graphics cards.",
       [settings](DrawContext& c, const RectF& r) {
         static constexpr const char* kNames[7] = {"Game default", "Off", "1x", "2x",
                                                   "4x",           "8x",  "16x"};
         DrawSelector(c, r, kNames[settings->anisotropic + 1], [settings](int dir) {
           StepOption(settings->anisotropic, std::vector<int>{-1, 0, 1, 2, 3, 4, 5}, dir);
         });
       }},
      {"Guest V-Sync",
       "Paces the game from the Xbox 360's refresh signal, the way the console does.\n\n"
       "It must stay on for 60 FPS: without it the game can run too fast. This is not your "
       "monitor's V-sync.",
       [settings](DrawContext& c, const RectF& r) {
         DrawToggle(c, ToggleRect(r), &settings->vsync);
       }},
  };
  PaintSubPage(ctx, env, "GRAPHICS SETTINGS", "DISPLAY & VULKAN", "Resolution, Scaling & AA",
               rows, RowStyle{58.0, 25.0}, 102.0, 48.0);
}

void PaintInput(DrawContext& ctx, const PageEnv& env) {
  cairo_t* cr = ctx.cr;
  InputController* input = &env.input;
  Settings* settings = &env.settings;
  auto persist = env.persist_settings;
  auto navigate = env.navigate;
  const bool pad = input->IsControllerTab();
  auto go_home = [input, navigate] {
    input->CancelCapture();
    navigate(Page::kMain);
  };

  DrawSubPageChrome(ctx, "INPUT CONTROLS", go_home);

  DrawGlassPill(ctx, RectF{1112.0, 26.0, 214.0, 52.0}, "KEYBOARD", 20.5,
                [input] { input->SetControllerTab(false); },
                !pad ? ButtonStyle::kSelected : ButtonStyle::kUnselected);
  DrawGlassPill(ctx, RectF{1342.0, 26.0, 218.0, 52.0}, "CONTROLLER", 20.5,
                [input] { input->SetControllerTab(true); },
                pad ? ButtonStyle::kSelected : ButtonStyle::kUnselected);

  DrawGlassPanel(cr, RectF{40.0, 108.0, 670.0, 654.0}, 14.0);
  DrawGlassCardHeader(cr, RectF{58.0, 122.0, 634.0, 44.0},
                      pad ? "XBOX 360 CONTROLLER MAP" : "KEYBOARD LAYOUT GUIDE", 20.0,
                      HAlign::kNear);

  const RectF card{58.0, 176.0, 634.0, 304.0};
  RoundedRectPath(cr, card, 12.0);
  SetSourceColor(cr, Color{236, 236, 244, 252});
  cairo_fill(cr);
  RoundedRectPath(cr, card, 12.0);
  SetSourceColor(cr, kGlassBorderRim);
  cairo_set_line_width(cr, 2.0);
  cairo_stroke(cr);
  DrawImageFit(cr, env.controller,
               RectF{card.x + 10.0, card.y + 8.0, card.w - 20.0, card.h - 16.0});

  const double ctrl_y = 496.0;
  if (pad) {
    DrawStyledText(cr, "Player 1 Controller", RectF{66.0, ctrl_y, 420.0, 50.0}, 26.0,
                   TextStyle::kBold, kTextPrimary, HAlign::kNear, VAlign::kCenter, true);
    DrawControllerStatus(cr, *input, RectF{516.0, ctrl_y, 174.0, 50.0});
  } else {
    DrawStyledText(cr, "Keyboard Controls", RectF{66.0, ctrl_y, 420.0, 50.0}, 26.0,
                   TextStyle::kBold, kTextPrimary, HAlign::kNear, VAlign::kCenter, true);
    DrawToggle(ctx, RectF{516.0, ctrl_y, 174.0, 50.0}, &settings->keyboard);
  }

  const RectF help_well{58.0, 560.0, 634.0, 184.0};
  DrawGlassWell(cr, help_well, 10.0, false);
  DrawText(cr,
           pad ? "Choose which controller button does each action for player 1.\n\n"
                 "Click a box, then press a button, trigger or stick direction (Esc cancels). "
                 "Right-click a box to clear it. Picking a button that is already used swaps the "
                 "two."
               : "Play with the keyboard. A connected controller keeps working at the same "
                 "time.\n\n"
                 "Click a key box, then press the key you want (Esc cancels). Right-click a box "
                 "to clear it. F3, F4, F7 and ` open the game's overlays and can't be used.",
           RectF{help_well.x + 18.0, help_well.y + 14.0, help_well.w - 36.0, help_well.h - 28.0},
           18.5, false, kTextSecondary, HAlign::kNear, VAlign::kNear, false);

  DrawGlassPanel(cr, RectF{730.0, 108.0, 830.0, 654.0}, 14.0);
  const std::size_t per_column = (kKeyActionCount + 1) / 2;
  for (int column = 0; column < 2; ++column) {
    const double x = 750.0 + 405.0 * static_cast<double>(column);
    DrawStyledText(cr, pad ? "BUTTON 1" : "KEY 1", RectF{x + 128.0, 118.0, 124.0, 30.0}, 15.5,
                   TextStyle::kBold, kAccentLabel, HAlign::kCenter, VAlign::kCenter, false);
    DrawStyledText(cr, pad ? "BUTTON 2" : "KEY 2", RectF{x + 262.0, 118.0, 124.0, 30.0}, 15.5,
                   TextStyle::kBold, kAccentLabel, HAlign::kCenter, VAlign::kCenter, false);
    for (std::size_t row = 0; row < per_column; ++row) {
      const std::size_t action = static_cast<std::size_t>(column) * per_column + row;
      if (action >= kKeyActionCount) break;
      const double ry = 156.0 + 49.0 * static_cast<double>(row);
      double label_x = x;
      if (action < 4) {
        const XboxGlyph face = action == 0   ? XboxGlyph::kA
                               : action == 1 ? XboxGlyph::kB
                               : action == 2 ? XboxGlyph::kX
                                             : XboxGlyph::kY;
        DrawXboxGlyph(cr, x + 12.0, ry + 20.5, 9.5, face);
        label_x = x + 28.0;
      }
      DrawStyledText(cr, kKeyActions[action].label,
                     RectF{label_x, ry, 124.0 - (label_x - x), 41.0}, 18.0, TextStyle::kBold,
                     kTextPrimary, HAlign::kNear, VAlign::kCenter, true);
      DrawBindBox(ctx, env, RectF{x + 128.0, ry + 1.0, 124.0, 39.0}, action, 0, pad);
      DrawBindBox(ctx, env, RectF{x + 262.0, ry + 1.0, 124.0, 39.0}, action, 1, pad);
    }
  }

  const XboxGlyph back_glyph = XboxGlyph::kB;
  DrawGlassPill(ctx, RectF{40.0, 778.0, 244.0, 54.0}, "\xE2\x80\xB9  BACK", 24.0, go_home,
                ButtonStyle::kNormal, false, {}, {}, &back_glyph);
  auto reset_defaults = [input, settings, persist, pad] {
    for (std::size_t i = 0; i < kKeyActionCount; ++i) {
      if (pad) {
        settings->pad[i] = {kKeyActions[i].id, ""};
      } else {
        settings->keys[i] = {kKeyActions[i].primary, kKeyActions[i].secondary};
      }
    }
    input->SetNote(pad ? "All controller buttons are back to the defaults."
                       : "All keys are back to the defaults.");
    persist();
  };
  DrawGlassPill(ctx, RectF{300.0, 778.0, 326.0, 54.0}, "RESET TO DEFAULTS", 21.0, reset_defaults,
                ButtonStyle::kDanger);

  const std::string& note = input->Note();
  DrawStyledText(cr, note.empty() ? "Changes save automatically." : note,
                 RectF{646.0, 778.0, 914.0, 54.0}, 18.5,
                 note.empty() ? TextStyle::kBoldItalic : TextStyle::kBold,
                 note.empty() ? kTextSecondary : kTropicalGold, HAlign::kFar, VAlign::kCenter,
                 true);

  DrawXboxLegendBar(
      ctx,
      {
          {XboxGlyph::kA, "Rebind Slot", {}},
          {XboxGlyph::kLB, "Keyboard", [input] { input->SetControllerTab(false); }},
          {XboxGlyph::kRB, "Controller", [input] { input->SetControllerTab(true); }},
          {XboxGlyph::kB, "Back to Island", go_home},
      },
      "Right-click a slot to clear");
}

void DrawInfoPopupOverlay(DrawContext& ctx, std::unique_ptr<InfoPopup>& info) {
  if (!info) return;
  const RectF card{260.0, 164.0, 1080.0, 572.0};
  auto* info_ptr = &info;
  auto close_fn = [info_ptr] { info_ptr->reset(); };
  BeginModalCard(ctx, card, close_fn, 240);

  DrawGlassCardHeader(ctx.cr, RectF{card.x + 28.0, card.y + 24.0, card.w - 56.0, 62.0}, info->title,
                      27.0, HAlign::kNear);
  DrawGlassWell(ctx.cr, RectF{card.x + 28.0, card.y + 104.0, card.w - 56.0, 344.0}, 12.0, false);
  DrawText(ctx.cr, info->text, RectF{card.x + 48.0, card.y + 124.0, card.w - 96.0, 304.0}, 24.0,
           false, kLightText, HAlign::kNear, VAlign::kNear, false);

  const XboxGlyph close_glyph = XboxGlyph::kB;
  DrawGlassPill(ctx, RectF{card.x + (card.w - 300.0) * 0.5, card.y + card.h - 94.0, 300.0, 64.0},
                "CLOSE", 24.0, close_fn, ButtonStyle::kSelected, false, {}, {}, &close_glyph);
}

}
