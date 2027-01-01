#include "launcher/pages.h"

#include "launcher/host.h"
#include "launcher_assets_data.h"

namespace doax2_launcher {

namespace {

void PaintSubPage(DrawContext& ctx, const PageEnv& env, const char* title,
                  const std::vector<Row>& rows, const RowStyle& style, double top = 150.0) {
  DrawLogo(ctx.cr, env.logo, 250.0);
  DrawText(ctx.cr, title, RectF{300.0, 46.0, 1000.0, 56.0}, 42.0, true, kWhite);
  DrawPanel(ctx.cr,
            RectF{150.0, top, 1300.0, style.height * static_cast<double>(rows.size()) + 24.0});
  DrawRows(ctx, rows, top + 12.0, style);
  auto navigate = env.navigate;
  DrawButton(ctx, RectF{150.0, 812.0, 290.0, 76.0}, "\xE2\x80\xB9  BACK", 33.0,
             [navigate] { navigate(Page::kMain); });
  DrawText(ctx.cr, "Changes are saved automatically.", RectF{460.0, 812.0, 990.0, 76.0}, 21.0,
           false, kWhite, HAlign::kFar);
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
  const bool hover = id == ctx.hover;
  const std::string& bind =
      (pad ? env.settings.pad : env.settings.keys)[action][static_cast<std::size_t>(slot)];

  Color top = capturing ? kLime : bind.empty() ? Color{215, 24, 58, 112} : kOcean;
  Color bottom = capturing ? kGreen : bind.empty() ? Color{215, 8, 36, 84} : kDeepBlue;
  if (hover && !capturing) {
    top = Lighter(top, 0.25);
    bottom = Lighter(bottom, 0.18);
  }
  RoundedRectPath(cr, r, r.h * 0.5);
  SetVerticalGradient(cr, r.y, r.y + r.h, top, bottom);
  cairo_fill(cr);

  RoundedRectPath(cr, r, r.h * 0.5);
  SetSourceColor(cr, WithAlpha(kWhite, (capturing || hover) ? 255 : 150));
  cairo_set_line_width(cr, capturing ? 3.0 : 2.0);
  cairo_stroke(cr);

  const std::string text = capturing ? (pad ? "Press a button" : "Press a key")
                           : pad     ? PadLabel(bind, env.input.Family())
                                     : KeyLabel(bind);
  const Color fg = capturing ? kNavy : bind.empty() ? Color{255, 150, 175, 210} : kWhite;
  DrawText(cr, text, r, (pad && capturing) ? 16.0 : 18.0, true, fg, HAlign::kCenter,
           VAlign::kCenter, !capturing);
}

void DrawControllerStatus(cairo_t* cr, InputController& input, const RectF& r) {
  const bool connected = input.PollConnected();
  const char* name = input.Family() == PadFamily::kXbox          ? "Xbox"
                     : input.Family() == PadFamily::kPlayStation ? "PlayStation"
                     : input.Family() == PadFamily::kNintendo    ? "Switch"
                                                                 : "Connected";
  RoundedRectPath(cr, r, r.h * 0.5);
  SetSourceColor(cr, connected ? kGreen : Color{215, 150, 20, 60});
  cairo_fill(cr);
  RoundedRectPath(cr, r, r.h * 0.5);
  SetSourceColor(cr, WithAlpha(kWhite, 200));
  cairo_set_line_width(cr, 2.5);
  cairo_stroke(cr);
  DrawText(cr, connected ? name : "Not found", r, 21.0, true, connected ? kNavy : kWhite,
           HAlign::kCenter, VAlign::kCenter, !connected);
}

}

void PaintMain(DrawContext& ctx, const PageEnv& env) {
  Settings* settings = &env.settings;
  auto persist = env.persist_settings;
  auto navigate = env.navigate;
  DrawLogo(ctx.cr, env.logo, 560.0);
  DrawText(ctx.cr, doax2_launcher_assets::kVersion, RectF{1380.0, 14.0, 204.0, 38.0}, 21.0, true,
           kWhite, HAlign::kFar);
  DrawStatus(ctx.cr, env.status, env.status_error, 600.0);

  DrawButton(ctx, RectF{60.0, 668.0, 470.0, 46.0},
             env.mods_button_label.empty() ? "MODS" : env.mods_button_label, 22.0,
             env.open_mods,
             env.settings.mods_safe_mode ? ButtonStyle::kUnselected : ButtonStyle::kNormal);

  DrawText(ctx.cr, "FRAME RATE", RectF{60.0, 728.0, 470.0, 34.0}, 24.0, true, kWhite);
  const auto option = [](bool selected) {
    return selected ? ButtonStyle::kSelected : ButtonStyle::kUnselected;
  };
  DrawButton(ctx, RectF{60.0, 772.0, 226.0, 88.0}, "30 FPS", 33.0,
             [settings, persist] {
               settings->frame_rate_mode = kMode30;
               persist();
             },
             option(settings->frame_rate_mode == kMode30));
  DrawButton(ctx, RectF{304.0, 772.0, 226.0, 88.0}, "60 FPS", 33.0,
             [settings, persist] {
               settings->frame_rate_mode = kMode60;
               persist();
             },
             option(settings->frame_rate_mode == kMode60));

  DrawButton(ctx, RectF{566.0, 728.0, 468.0, 140.0}, "PLAY", 66.0, env.launch_game,
             ButtonStyle::kAccent);

  DrawButton(ctx, RectF{1070.0, 668.0, 470.0, 38.0}, "SETTINGS", 22.0,
             [navigate] { navigate(Page::kSettings); });
  DrawButton(ctx, RectF{1070.0, 712.0, 470.0, 38.0}, "PHOTO SETTINGS", 22.0,
             [navigate] { navigate(Page::kPhotos); });
  DrawButton(ctx, RectF{1070.0, 756.0, 470.0, 38.0}, "GRAPHICS SETTINGS", 22.0,
             [navigate] { navigate(Page::kGraphics); });
  DrawButton(ctx, RectF{1070.0, 800.0, 470.0, 38.0}, "INPUT", 22.0,
             [navigate] { navigate(Page::kInput); });
  DrawButton(ctx, RectF{1070.0, 844.0, 470.0, 38.0}, "SAVE EDITOR", 22.0, env.open_save_editor);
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
       [settings](DrawContext& c, const RectF& r) { DrawToggle(c, ToggleRect(r), &settings->keep_song); }},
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
         DrawButton(c, r, "OPEN LOGS FOLDER", 24.0, [root] { OpenLogsFolder(root); });
       }},
  };
  PaintSubPage(ctx, env, "SETTINGS", rows, RowStyle{106.0, 34.0}, 160.0);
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
  PaintSubPage(ctx, env, "PHOTO SETTINGS", rows, RowStyle{106.0, 34.0}, 160.0);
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
         const std::string res =
             FormatInt(settings->width) + " x " + FormatInt(settings->height);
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
  PaintSubPage(ctx, env, "GRAPHICS SETTINGS", rows, RowStyle{64.0, 28.0}, 128.0);
}

void PaintInput(DrawContext& ctx, const PageEnv& env) {
  cairo_t* cr = ctx.cr;
  InputController* input = &env.input;
  Settings* settings = &env.settings;
  auto persist = env.persist_settings;
  auto navigate = env.navigate;
  const bool pad = input->IsControllerTab();

  DrawLogo(cr, env.logo, 250.0);
  DrawText(cr, "INPUT", RectF{300.0, 46.0, 1000.0, 56.0}, 42.0, true, kWhite);
  const auto tab = [](bool selected) {
    return selected ? ButtonStyle::kSelected : ButtonStyle::kUnselected;
  };
  DrawButton(ctx, RectF{1100.0, 44.0, 220.0, 62.0}, "KEYBOARD", 24.0,
             [input] { input->SetControllerTab(false); }, tab(!pad));
  DrawButton(ctx, RectF{1340.0, 44.0, 220.0, 62.0}, "CONTROLLER", 24.0,
             [input] { input->SetControllerTab(true); }, tab(pad));

  DrawPanel(cr, RectF{40.0, 130.0, 670.0, 660.0});
  const RectF card{60.0, 150.0, 630.0, 630.0 * 925.0 / 2000.0 + 20.0};
  RoundedRectPath(cr, card, 22.0);
  SetSourceColor(cr, Color{240, 255, 255, 255});
  cairo_fill(cr);
  DrawImageFit(cr, env.controller,
               RectF{card.x + 10.0, card.y + 10.0, card.w - 20.0, card.h - 20.0});

  const double y = card.y + card.h + 24.0;
  if (pad) {
    DrawText(cr, "Player 1 Controller", RectF{70.0, y, 420.0, 62.0}, 32.0, true, kWhite,
             HAlign::kNear);
    DrawControllerStatus(cr, *input, RectF{510.0, y, 172.0, 62.0});
  } else {
    DrawText(cr, "Keyboard Controls", RectF{70.0, y, 420.0, 62.0}, 32.0, true, kWhite,
             HAlign::kNear);
    DrawToggle(ctx, RectF{510.0, y, 172.0, 62.0}, &settings->keyboard);
  }
  DrawText(cr,
           pad ? "Choose which controller button does each action for player 1.\n\n"
                 "Click a box, then press a button, trigger or stick direction (Esc cancels). "
                 "Right-click a box to clear it. Picking a button that is already used swaps the "
                 "two."
               : "Play with the keyboard. A connected controller keeps working at the same "
                 "time.\n\n"
                 "Click a key box, then press the key you want (Esc cancels). Right-click a box "
                 "to clear it. F3, F4, F7 and ` open the game's overlays and can't be used.",
           RectF{70.0, y + 76.0, 610.0, 200.0}, 20.0, false, kSoftText, HAlign::kNear,
           VAlign::kNear, false);

  DrawPanel(cr, RectF{730.0, 130.0, 830.0, 660.0});
  const std::size_t per_column = (kKeyActionCount + 1) / 2;
  for (int column = 0; column < 2; ++column) {
    const double x = 750.0 + 405.0 * static_cast<double>(column);
    DrawText(cr, pad ? "BUTTON 1" : "KEY 1", RectF{x + 125.0, 140.0, 125.0, 34.0}, 18.0, true,
             kAccentLabel);
    DrawText(cr, pad ? "BUTTON 2" : "KEY 2", RectF{x + 260.0, 140.0, 125.0, 34.0}, 18.0, true,
             kAccentLabel);
    for (std::size_t row = 0; row < per_column; ++row) {
      const std::size_t action = static_cast<std::size_t>(column) * per_column + row;
      if (action >= kKeyActionCount) break;
      const double ry = 178.0 + 50.0 * static_cast<double>(row);
      DrawText(cr, kKeyActions[action].label, RectF{x, ry, 128.0, 42.0}, 19.0, true, kWhite,
               HAlign::kNear);
      DrawBindBox(ctx, env, RectF{x + 125.0, ry + 2.0, 125.0, 40.0}, action, 0, pad);
      DrawBindBox(ctx, env, RectF{x + 260.0, ry + 2.0, 125.0, 40.0}, action, 1, pad);
    }
  }

  DrawButton(ctx, RectF{40.0, 812.0, 290.0, 76.0}, "\xE2\x80\xB9  BACK", 33.0,
             [input, navigate] {
               input->CancelCapture();
               navigate(Page::kMain);
             });
  DrawButton(ctx, RectF{350.0, 812.0, 360.0, 76.0}, "RESET TO DEFAULTS", 25.0,
             [input, settings, persist, pad] {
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
             });
  const std::string& note = input->Note();
  DrawText(cr, note.empty() ? "Changes are saved automatically." : note,
           RectF{730.0, 812.0, 830.0, 76.0}, 21.0, !note.empty(), kWhite, HAlign::kFar);
}

void DrawInfoPopupOverlay(DrawContext& ctx, std::unique_ptr<InfoPopup>& info) {
  if (!info) return;
  const RectF card{260.0, 170.0, 1080.0, 560.0};
  auto* info_ptr = &info;
  BeginModalCard(ctx, card, [info_ptr] { info_ptr->reset(); }, 242);

  DrawText(ctx.cr, info->title, RectF{card.x + 50.0, card.y + 34.0, card.w - 100.0, 60.0}, 42.0,
           true, kWhite, HAlign::kNear, VAlign::kNear);
  SetSourceColor(ctx.cr, Color{110, 160, 210, 255});
  cairo_set_line_width(ctx.cr, 2.0);
  cairo_move_to(ctx.cr, card.x + 50.0, card.y + 112.0);
  cairo_line_to(ctx.cr, card.x + card.w - 50.0, card.y + 112.0);
  cairo_stroke(ctx.cr);

  DrawText(ctx.cr, info->text, RectF{card.x + 50.0, card.y + 136.0, card.w - 100.0, 300.0}, 27.0,
           false, kLightText, HAlign::kNear, VAlign::kNear, false);
  DrawButton(ctx, RectF{card.x + (card.w - 300.0) * 0.5, card.y + card.h - 104.0, 300.0, 74.0},
             "CLOSE", 30.0, [info_ptr] { info_ptr->reset(); });
}

}
