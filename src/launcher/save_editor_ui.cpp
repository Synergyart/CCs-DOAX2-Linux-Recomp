#include "launcher/save_editor_ui.h"

#include <gdk/gdkkeysyms.h>

#include <algorithm>
#include <utility>
#include <vector>

namespace doax2_launcher {

namespace {

using namespace doax2_save;

constexpr double kGuideWheelStep = 90.0;
constexpr double kGuidePageStep = 300.0;
constexpr XboxGlyph kGlyphB = XboxGlyph::kB;
constexpr XboxGlyph kGlyphX = XboxGlyph::kX;
constexpr XboxGlyph kGlyphY = XboxGlyph::kY;

void ShowMessageBox(GtkWindow* parent, GtkMessageType type, const char* title,
                    const std::string& text) {
  GtkWidget* dlg = gtk_message_dialog_new(parent, GTK_DIALOG_MODAL, type, GTK_BUTTONS_OK, "%s",
                                          text.c_str());
  gtk_window_set_title(GTK_WINDOW(dlg), title);
  gtk_dialog_run(GTK_DIALOG(dlg));
  gtk_widget_destroy(dlg);
}

std::filesystem::path ChooseWithDialog(GtkWindow* parent, bool folder, const char* title) {
  std::filesystem::path result;
  GtkFileChooserNative* native = gtk_file_chooser_native_new(
      title, parent, folder ? GTK_FILE_CHOOSER_ACTION_SELECT_FOLDER : GTK_FILE_CHOOSER_ACTION_OPEN,
      folder ? "Select" : "Open", "Cancel");
  if (!folder) {
    GtkFileFilter* save_filter = gtk_file_filter_new();
    gtk_file_filter_set_name(save_filter, "DOAX2 save data (ups.dat)");
    gtk_file_filter_add_pattern(save_filter, "ups.dat");
    gtk_file_filter_add_pattern(save_filter, "UPS.DAT");
    gtk_file_chooser_add_filter(GTK_FILE_CHOOSER(native), save_filter);

    GtkFileFilter* all_filter = gtk_file_filter_new();
    gtk_file_filter_set_name(all_filter, "All files");
    gtk_file_filter_add_pattern(all_filter, "*");
    gtk_file_chooser_add_filter(GTK_FILE_CHOOSER(native), all_filter);
  }
  if (gtk_native_dialog_run(GTK_NATIVE_DIALOG(native)) == GTK_RESPONSE_ACCEPT) {
    if (char* chosen = gtk_file_chooser_get_filename(GTK_FILE_CHOOSER(native))) {
      result = std::filesystem::path(chosen);
      g_free(chosen);
    }
  }
  g_object_unref(native);
  return result;
}

void DrawLocalFocusRing(cairo_t* cr, const RectF& r, double radius) {
  RoundedRectPath(cr, RectF{r.x - 3.0, r.y - 3.0, r.w + 6.0, r.h + 6.0}, radius + 3.0);
  SetSourceColor(cr, Color{108, 92, 198, 255});
  cairo_set_line_width(cr, 4.0);
  cairo_stroke(cr);
  RoundedRectPath(cr, RectF{r.x - 1.5, r.y - 1.5, r.w + 3.0, r.h + 3.0}, radius + 1.5);
  SetSourceColor(cr, Color{236, 224, 246, 255});
  cairo_set_line_width(cr, 1.8);
  cairo_stroke(cr);
}

void DrawGlassRowHighlight(cairo_t* cr, const RectF& r, double radius, bool selected, bool focused) {
  RoundedRectPath(cr, r, radius);
  if (selected) {
    SetVerticalGradient(cr, r.y, r.y + r.h, kPillBlueTop, kPillBlueBot);
    cairo_fill(cr);
    cairo_save(cr);
    RoundedRectPath(cr, RectF{r.x + 1.0, r.y + 1.0, std::max(1.0, r.w - 2.0),
                              std::max(1.0, r.h - 2.0)},
                    std::max(1.0, radius - 1.0));
    cairo_clip(cr);
    SetVerticalGradient(cr, r.y, r.y + r.h * 0.5, Color{118, 255, 255, 255},
                        Color{12, 232, 244, 255});
    cairo_rectangle(cr, r.x, r.y, r.w, r.h * 0.5);
    cairo_fill(cr);
    cairo_restore(cr);
    RoundedRectPath(cr, r, radius);
    SetSourceColor(cr, kPillBlueRim);
    cairo_set_line_width(cr, 1.6);
    cairo_stroke(cr);
  } else {
    SetVerticalGradient(cr, r.y, r.y + r.h, Color{108, 128, 206, 255}, Color{72, 74, 152, 228});
    cairo_fill(cr);
    RoundedRectPath(cr, r, radius);
    SetSourceColor(cr, Color{192, 214, 238, 255});
    cairo_set_line_width(cr, 1.4);
    cairo_stroke(cr);
  }
  if (focused) DrawLocalFocusRing(cr, r, radius);
}

void DrawEmptyPortraitSlot(cairo_t* cr, const RectF& oval_rect) {
  const double cx = oval_rect.x + oval_rect.w * 0.5;
  const double cy = oval_rect.y + oval_rect.h * 0.5;
  const double rx = oval_rect.w * 0.5;
  const double ry = oval_rect.h * 0.5;

  cairo_save(cr);
  cairo_translate(cr, cx, cy);
  cairo_scale(cr, std::max(0.5, rx), std::max(0.5, ry));
  cairo_arc(cr, 0.0, 0.0, 1.0, 0.0, 2.0 * kPi);
  cairo_restore(cr);
  SetVerticalGradient(cr, oval_rect.y, oval_rect.y + oval_rect.h, Color{150, 42, 50, 70},
                      Color{176, 22, 28, 44});
  cairo_fill(cr);

  cairo_save(cr);
  cairo_translate(cr, cx, cy);
  cairo_scale(cr, std::max(0.5, rx), std::max(0.5, ry));
  cairo_arc(cr, 0.0, 0.0, 1.0, 0.0, 2.0 * kPi);
  cairo_restore(cr);
  SetSourceColor(cr, Color{140, 196, 212, 232});
  cairo_set_line_width(cr, 1.8);
  cairo_stroke(cr);

  DrawStyledText(cr, "--", oval_rect, oval_rect.h * 0.28, TextStyle::kBoldItalic, kTextMuted,
                 HAlign::kCenter, VAlign::kCenter, false);
}

void DrawCollectionMark(cairo_t* cr, const RectF& r, int status) {
  const double rad = 10.5;
  const double cx = r.x + r.w * 0.5;
  const double cy = r.y + r.h * 0.5;
  if (status == 3) {
    cairo_arc(cr, cx, cy, rad + 3.0, 0.0, 2.0 * kPi);
    SetSourceColor(cr, Color{64, 72, 228, 172});
    cairo_fill(cr);

    cairo_pattern_t* orb =
        cairo_pattern_create_radial(cx - rad * 0.30, cy - rad * 0.34, rad * 0.10, cx, cy, rad);
    cairo_pattern_add_color_stop_rgba(orb, 0.0, 0.72, 1.0, 0.88, 1.0);
    cairo_pattern_add_color_stop_rgba(orb, 0.52, 0.20, 0.86, 0.62, 1.0);
    cairo_pattern_add_color_stop_rgba(orb, 1.0, 0.07, 0.46, 0.42, 1.0);
    cairo_arc(cr, cx, cy, rad, 0.0, 2.0 * kPi);
    cairo_set_source(cr, orb);
    cairo_fill(cr);
    cairo_pattern_destroy(orb);

    cairo_save(cr);
    cairo_arc(cr, cx, cy, rad - 1.0, 0.0, 2.0 * kPi);
    cairo_clip(cr);
    cairo_save(cr);
    cairo_translate(cr, cx, cy - rad * 0.46);
    cairo_scale(cr, rad * 0.70, rad * 0.40);
    cairo_arc(cr, 0.0, 0.0, 1.0, 0.0, 2.0 * kPi);
    cairo_restore(cr);
    SetVerticalGradient(cr, cy - rad, cy - rad * 0.05, Color{192, 255, 255, 255},
                        Color{18, 255, 255, 255});
    cairo_fill(cr);
    cairo_restore(cr);

    cairo_arc(cr, cx, cy, rad, 0.0, 2.0 * kPi);
    SetSourceColor(cr, Color{236, 224, 255, 244});
    cairo_set_line_width(cr, 1.6);
    cairo_stroke(cr);
  } else if (status == 1 || status == 2) {
    cairo_arc(cr, cx, cy, rad + 2.2, 0.0, 2.0 * kPi);
    SetSourceColor(cr, Color{48, 252, 212, 92});
    cairo_fill(cr);

    cairo_arc(cr, cx, cy, rad, 0.0, 2.0 * kPi);
    SetSourceColor(cr, Color{78, 252, 204, 72});
    cairo_fill(cr);

    cairo_arc(cr, cx, cy, rad, 0.0, 2.0 * kPi);
    SetSourceColor(cr, kTropicalGold);
    cairo_set_line_width(cr, 2.4);
    cairo_stroke(cr);

    cairo_arc(cr, cx - rad * 0.28, cy - rad * 0.30, rad * 0.24, 0.0, 2.0 * kPi);
    SetSourceColor(cr, Color{165, 255, 250, 220});
    cairo_fill(cr);
  } else {
    cairo_arc(cr, cx, cy, rad, 0.0, 2.0 * kPi);
    SetSourceColor(cr, Color{176, 18, 24, 38});
    cairo_fill(cr);

    cairo_arc(cr, cx, cy, rad, 0.0, 2.0 * kPi);
    SetSourceColor(cr, Color{118, 170, 190, 216});
    cairo_set_line_width(cr, 1.6);
    cairo_stroke(cr);
  }
}

std::string FormatMoney(std::uint32_t value) {
  const std::string raw = std::to_string(value);
  std::string out;
  const std::size_t n = raw.size();
  for (std::size_t i = 0; i < n; ++i) {
    if (i > 0 && (n - i) % 3 == 0) out.push_back(',');
    out.push_back(raw[i]);
  }
  return out;
}

std::string ToUpperAscii(std::string s) {
  for (char& c : s) {
    if (c >= 'a' && c <= 'z') c = static_cast<char>(c - 'a' + 'A');
  }
  return s;
}

const char* PresetOptionLabel(MinigamePreset preset) {
  switch (preset) {
    case MinigamePreset::kTugOfWar:
      return "Tug-of-War";
    case MinigamePreset::kButtBattle:
      return "Butt Battle";
    case MinigamePreset::kPoolHopping:
      return "Pool Hopping";
    case MinigamePreset::kWaterSlide:
      return "Water Slide";
    case MinigamePreset::kBeachFlags:
      return "Beach Flags";
    case MinigamePreset::kBeachVolleyball:
      return "Beach Volleyball";
    case MinigamePreset::kMarineRace:
      return "Marine Race / Jet Ski";
    case MinigamePreset::kCasino:
      return "Casino (Night Hotel)";
  }
  return "Unknown";
}

void DrawTicketCheckboxRow(DrawContext& ctx, const RectF& r, const char* title, const char* venue,
                           bool checked, std::function<void()> on_toggle) {
  cairo_t* cr = ctx.cr;
  const int hit = AddHit(ctx, r, std::move(on_toggle));
  const bool hover = hit == ctx.hover;
  const bool focus = hit == ctx.focus;
  const bool active = hover || focus;

  RoundedRectPath(cr, r, 12.0);
  if (checked) {
    SetVerticalGradient(cr, r.y, r.y + r.h,
                        active ? Lighter(Color{200, 44, 120, 206}, 0.14) : Color{186, 36, 102, 182},
                        active ? Lighter(Color{216, 26, 78, 150}, 0.12) : Color{204, 24, 66, 128});
  } else {
    SetVerticalGradient(cr, r.y, r.y + r.h,
                        active ? Color{198, 60, 82, 118} : Color{176, 32, 40, 60},
                        active ? Color{212, 40, 56, 86} : Color{196, 22, 28, 44});
  }
  cairo_fill(cr);

  cairo_save(cr);
  RoundedRectPath(cr, RectF{r.x + 1.0, r.y + 1.0, std::max(1.0, r.w - 2.0),
                            std::max(1.0, r.h - 2.0)},
                  11.0);
  cairo_clip(cr);
  SetVerticalGradient(cr, r.y, r.y + r.h * 0.48,
                      checked ? Color{72, 255, 255, 255} : Color{44, 255, 255, 255},
                      Color{8, 232, 244, 255});
  cairo_rectangle(cr, r.x, r.y, r.w, r.h * 0.48);
  cairo_fill(cr);
  cairo_restore(cr);

  RoundedRectPath(cr, r, 12.0);
  SetSourceColor(cr, active ? Color{242, 232, 246, 255}
                            : (checked ? Color{210, 174, 224, 255} : Color{124, 186, 204, 230}));
  cairo_set_line_width(cr, active ? 2.2 : 1.5);
  cairo_stroke(cr);
  if (focus) DrawLocalFocusRing(cr, r, 12.0);

  const RectF box{r.x + 16.0, r.y + (r.h - 30.0) * 0.5, 30.0, 30.0};
  RoundedRectPath(cr, box, 8.0);
  if (checked) {
    SetVerticalGradient(cr, box.y, box.y + box.h, kPlayGreenTop, kPlayGreenBot);
    cairo_fill(cr);
    cairo_save(cr);
    RoundedRectPath(cr, RectF{box.x + 1.0, box.y + 1.0, box.w - 2.0, box.h - 2.0}, 7.0);
    cairo_clip(cr);
    SetVerticalGradient(cr, box.y, box.y + box.h * 0.5, Color{135, 255, 255, 255},
                        Color{12, 255, 255, 255});
    cairo_rectangle(cr, box.x, box.y, box.w, box.h * 0.5);
    cairo_fill(cr);
    cairo_restore(cr);
    RoundedRectPath(cr, box, 8.0);
    SetSourceColor(cr, Color{236, 230, 255, 228});
    cairo_set_line_width(cr, 1.8);
    cairo_stroke(cr);

    cairo_save(cr);
    SetSourceColor(cr, Color{180, 10, 42, 12});
    cairo_set_line_width(cr, 3.8);
    cairo_set_line_cap(cr, CAIRO_LINE_CAP_ROUND);
    cairo_set_line_join(cr, CAIRO_LINE_JOIN_ROUND);
    cairo_move_to(cr, box.x + 7.5, box.y + 16.8);
    cairo_line_to(cr, box.x + 13.0, box.y + 22.8);
    cairo_line_to(cr, box.x + 23.5, box.y + 10.2);
    cairo_stroke(cr);
    SetSourceColor(cr, kTextPrimary);
    cairo_set_line_width(cr, 3.2);
    cairo_move_to(cr, box.x + 7.0, box.y + 15.8);
    cairo_line_to(cr, box.x + 12.5, box.y + 21.8);
    cairo_line_to(cr, box.x + 23.0, box.y + 9.2);
    cairo_stroke(cr);
    cairo_restore(cr);
  } else {
    SetSourceColor(cr, kGlassWellBg);
    cairo_fill(cr);
    RoundedRectPath(cr, box, 8.0);
    SetSourceColor(cr, Color{176, 198, 218, 240});
    cairo_set_line_width(cr, 1.8);
    cairo_stroke(cr);
  }

  DrawStyledText(cr, title, RectF{r.x + 60.0, r.y, 216.0, r.h}, 20.0, TextStyle::kBold,
                 kTextPrimary, HAlign::kNear, VAlign::kCenter, true);
  DrawStyledText(cr, venue, RectF{r.x + 280.0, r.y, 186.0, r.h}, 15.5, TextStyle::kNormal,
                 kTextSecondary, HAlign::kFar, VAlign::kCenter, false);
  DrawBadge(cr, RectF{r.x + r.w - 118.0, r.y + (r.h - 26.0) * 0.5, 104.0, 26.0},
            checked ? "UNLOCKED" : "LOCKED",
            checked ? kPlayGreenMid : Color{175, 42, 50, 70},
            checked ? kTextPrimary : kTextSecondary);
}

void DrawDisabledPill(cairo_t* cr, const RectF& r, const std::string& label, double text_size) {
  const double rad = r.h * 0.5;
  RoundedRectPath(cr, r, rad);
  SetVerticalGradient(cr, r.y, r.y + r.h, Color{138, 38, 46, 64}, Color{154, 24, 30, 46});
  cairo_fill(cr);

  cairo_save(cr);
  RoundedRectPath(cr, RectF{r.x + 1.0, r.y + 1.0, std::max(1.0, r.w - 2.0),
                            std::max(1.0, r.h - 2.0)},
                  std::max(1.0, rad - 1.0));
  cairo_clip(cr);
  SetVerticalGradient(cr, r.y, r.y + r.h * 0.45, Color{34, 255, 255, 255},
                      Color{0, 232, 244, 255});
  cairo_rectangle(cr, r.x, r.y, r.w, r.h * 0.45);
  cairo_fill(cr);
  cairo_restore(cr);

  RoundedRectPath(cr, r, rad);
  SetSourceColor(cr, Color{88, 192, 208, 228});
  cairo_set_line_width(cr, 1.5);
  cairo_stroke(cr);

  DrawStyledText(cr, label, RectF{r.x + 12.0, r.y, std::max(4.0, r.w - 24.0), r.h}, text_size,
                 TextStyle::kBold, Color{156, 178, 194, 214}, HAlign::kCenter, VAlign::kCenter,
                 false);
}

void DrawDropdownSelector(DrawContext& ctx, const RectF& r, const std::string& value,
                          std::function<void(int)> step, std::function<void()> open_menu,
                          bool menu_open) {
  cairo_t* cr = ctx.cr;
  const double rad = r.h * 0.5;
  const double arrow = std::min(r.h * 1.02, r.w * 0.25);
  const RectF left{r.x, r.y, arrow, r.h};
  const RectF right{r.x + r.w - arrow, r.y, arrow, r.h};
  const RectF middle{r.x + arrow, r.y, std::max(4.0, r.w - 2.0 * arrow), r.h};
  const int left_id = AddHit(ctx, left, [step] { step(-1); }, {}, false);
  const int middle_id = AddHit(ctx, middle, std::move(open_menu));
  const int right_id = AddHit(ctx, right, [step] { step(+1); }, {}, false);
  const bool active = menu_open || left_id == ctx.hover || middle_id == ctx.hover ||
                      right_id == ctx.hover || middle_id == ctx.focus;

  RoundedRectPath(cr, RectF{r.x + 1.0, r.y + 3.5, r.w, r.h}, rad);
  SetSourceColor(cr, Color{72, 4, 8, 16});
  cairo_fill(cr);

  RoundedRectPath(cr, r, rad);
  if (active) {
    SetVerticalGradient(cr, r.y, r.y + r.h, Lighter(kPillBlueTop, 0.08), kPillBlueBot);
  } else {
    SetVerticalGradient(cr, r.y, r.y + r.h, Color{208, 58, 92, 146}, Color{222, 26, 48, 92});
  }
  cairo_fill(cr);

  cairo_save(cr);
  RoundedRectPath(cr, RectF{r.x + 1.5, r.y + 1.5, std::max(1.0, r.w - 3.0),
                            std::max(1.0, r.h - 3.0)},
                  std::max(1.0, rad - 1.5));
  cairo_clip(cr);
  SetVerticalGradient(cr, r.y, r.y + r.h * 0.48, Color{120, 255, 255, 255},
                      Color{12, 232, 244, 255});
  cairo_rectangle(cr, r.x, r.y, r.w, r.h * 0.48);
  cairo_fill(cr);
  cairo_restore(cr);

  RoundedRectPath(cr, r, rad);
  SetSourceColor(cr, WithAlpha(kGlassBorderRim, active ? 255 : 210));
  cairo_set_line_width(cr, active ? 2.4 : 1.9);
  cairo_stroke(cr);
  if (middle_id == ctx.focus) DrawLocalFocusRing(cr, r, rad);

  for (const auto& [rect, id] : {std::pair{left, left_id}, std::pair{right, right_id}}) {
    const double ar = std::min(rect.w, rect.h) * 0.5 - 6.0;
    if (ar > 2.0) {
      cairo_arc(cr, rect.x + rect.w * 0.5, rect.y + rect.h * 0.5, ar, 0.0, 2.0 * kPi);
      SetSourceColor(cr, id == ctx.hover ? Color{115, 255, 255, 255} : Color{38, 255, 255, 255});
      cairo_fill(cr);
    }
  }
  const double pad_ar = std::max(6.0, std::min(left.w, left.h) * 0.5 - 6.0);
  const double chev_size = std::clamp(pad_ar * 0.68, 8.0, 16.0);
  const double chev_lw = std::clamp(pad_ar * 0.175, 2.2, 3.6);
  const double mid_y = r.y + r.h * 0.5;
  DrawVectorChevron(cr, left.x + left.w * 0.5, mid_y, chev_size, kChevronLeft, kTextPrimary,
                    chev_lw);
  DrawVectorChevron(cr, right.x + right.w * 0.5, mid_y, chev_size, kChevronRight, kTextPrimary,
                    chev_lw);
  const double font_sz = std::min(20.0, r.h * 0.41);
  const Color mid_fg = middle_id == ctx.hover ? kTropicalGold : kTextPrimary;
  const double text_w = MeasureTextWidth(cr, value, font_sz, TextStyle::kBold);
  const double drop_size = std::clamp(font_sz * 0.44, 7.5, 10.5);
  const double drop_lw = std::clamp(font_sz * 0.115, 2.0, 2.6);
  const double drop_w = drop_size + drop_lw;
  const double drop_gap = 8.0;
  const double group_w = text_w + drop_gap + drop_w;
  const double group_x = middle.x + std::max(0.0, (middle.w - group_w) * 0.5);
  DrawStyledText(cr, value,
                 RectF{group_x, middle.y, std::min(middle.w, text_w + 6.0), middle.h}, font_sz,
                 TextStyle::kBold, mid_fg, HAlign::kNear, VAlign::kCenter, true);
  DrawVectorChevron(cr, group_x + text_w + drop_gap + drop_w * 0.5, mid_y, drop_size,
                    menu_open ? kChevronUp : kChevronDown, mid_fg, drop_lw);
}

void DrawHeaderNoteChip(cairo_t* cr, const RectF& r, const std::string& note, bool error,
                        bool dirty) {
  if (note.empty()) return;
  const double rad = 13.0;
  RoundedRectPath(cr, RectF{r.x + 1.0, r.y + 3.0, r.w, r.h}, rad);
  SetSourceColor(cr, Color{68, 4, 8, 16});
  cairo_fill(cr);

  RoundedRectPath(cr, r, rad);
  if (error) {
    SetVerticalGradient(cr, r.y, r.y + r.h, Color{216, 152, 34, 52}, Color{228, 108, 22, 36});
  } else if (dirty) {
    SetVerticalGradient(cr, r.y, r.y + r.h, Color{206, 98, 76, 30}, Color{220, 68, 52, 22});
  } else {
    SetVerticalGradient(cr, r.y, r.y + r.h, Color{204, 36, 56, 82}, Color{218, 22, 36, 58});
  }
  cairo_fill(cr);

  RoundedRectPath(cr, r, rad);
  SetSourceColor(cr, error   ? Color{236, 255, 166, 174}
                     : dirty ? Color{232, 252, 212, 110}
                             : kGlassBorderRim);
  cairo_set_line_width(cr, 1.75);
  cairo_stroke(cr);

  cairo_arc(cr, r.x + 17.0, r.y + r.h * 0.5, 5.5, 0.0, 2.0 * kPi);
  SetSourceColor(cr, error ? kTropicalCoral : (dirty ? kTropicalGold : kStatusOk));
  cairo_fill(cr);

  DrawStyledText(cr, note, RectF{r.x + 30.0, r.y + 2.0, std::max(8.0, r.w - 40.0), r.h - 4.0},
                 note.size() > 36 ? 13.5 : 15.0, TextStyle::kBold,
                 error ? Color{255, 255, 222, 224} : kTextPrimary, HAlign::kNear, VAlign::kCenter,
                 true);
}

std::vector<GuideLine> BuildGuideLines() {
  std::vector<GuideLine> out;
  bool inserted_tab_bullet = false;
  bool inserted_vacation_section = false;
  for (const GuideLine& line : kSaveGuide) {
    if (!inserted_vacation_section && line.kind == GuideKind::kHeading &&
        std::string(line.text) == "GENERAL tab") {
      out.push_back({GuideKind::kHeading, "VACATION tab"});
      out.push_back(
          {GuideKind::kBullet,
           "Minigame Tickets: use the arrows to pick a girl and toggle Butt Battle, Tug-of-War, "
           "Beach Flags and Water Slide. Only the minigame ticket bits change; swimsuit "
           "completion flags are preserved."});
      out.push_back(
          {GuideKind::kSubBullet,
           "UNLOCK ALL TICKETS (ALL GIRLS) unlocks all four minigame tickets for all nine girls "
           "at once."});
      out.push_back(
          {GuideKind::kBullet,
           "Vacation Day & Time of Day: displays the active vacation girl, her current partner "
           "and her money. When a vacation is active, set Day (1-14) and Time of Day (Morning, "
           "Noon, Evening, Night)."});
      out.push_back(
          {GuideKind::kSubBullet,
           "Passed Day 1 scripted intro events are automatically marked seen so the game enters "
           "your chosen slot cleanly. Selecting Night ensures a valid hotel is assigned."});
      out.push_back(
          {GuideKind::kSubBullet,
           "If the save has no active vacation yet, Day/Time and Force Minigame Available stay "
           "disabled until you start a vacation in-game and save once."});
      out.push_back(
          {GuideKind::kBullet,
           "Force Minigame Available: select any of the eight presets (Tug-of-War, Butt Battle, "
           "Pool Hopping, Water Slide, Beach Flags, Beach Volleyball, Marine Race / Jet Ski, or "
           "Casino at the Night Hotel) and press APPLY."});
      out.push_back(
          {GuideKind::kSubBullet,
           "APPLY unlocks all four minigame tickets for the active girl, clamps the day to 2-13, "
           "sets the matching time of day (Noon for daytime minigames, Night for Casino), "
           "arranges partner and opponent locations (and ensures at least 10,000 money for "
           "Casino), and prints where to go after choosing Continue Vacation in-game."});
      out.push_back(
          {GuideKind::kSubBullet,
           "Nothing is written to disk until you press SAVE. Press DISCARD to undo staged "
           "changes."});
      inserted_vacation_section = true;
    }
    out.push_back(line);
    if (!inserted_tab_bullet && line.kind == GuideKind::kBullet &&
        std::string(line.text).rfind("COLLECTIONS:", 0) == 0) {
      out.push_back(
          {GuideKind::kBullet,
           "VACATION: minigame tickets, vacation day and time of day, and Force Minigame "
           "Available presets."});
      inserted_tab_bullet = true;
    }
  }
  return out;
}

}

void SaveEditor::SetNote(std::string text, bool error) {
  note_ = std::move(text);
  note_error_ = error;
}

void SaveEditor::SetVacationFeedback(std::string text, bool error) {
  vacation_feedback_ = std::move(text);
  vacation_feedback_error_ = error;
  vacation_feedback_saved_ = false;
}

void SaveEditor::ClearVacationState() {
  tod_menu_ = false;
  vacation_feedback_.clear();
  vacation_feedback_error_ = false;
  vacation_feedback_saved_ = false;
}

void SaveEditor::CommitNumberEdit() {
  if (number_.key < 0) return;
  std::uint64_t value = 0;
  for (char c : number_.text) {
    if (c >= '0' && c <= '9') {
      value = std::min<std::uint64_t>(value * 10 + static_cast<std::uint64_t>(c - '0'),
                                      0xFFFFFFFFull);
    }
  }
  auto commit = std::move(number_.commit);
  const std::uint32_t max = number_.max;
  number_ = NumberEdit{};
  if (commit) commit(static_cast<std::uint32_t>(std::min<std::uint64_t>(value, max)));
}

void SaveEditor::ScrollGuide(double delta) {
  guide_scroll_ = std::clamp(guide_scroll_ + delta, 0.0, guide_max_scroll_);
}

void SaveEditor::CycleTab(int delta) {
  if (!doc_.IsOpen() || guide_) return;
  CommitNumberEdit();
  tod_menu_ = false;
  if (picker_) {
    picker_category_ = ((picker_category_ + delta) % 3 + 3) % 3;
    picker_page_ = 0;
    return;
  }
  const int cur = static_cast<int>(tab_);
  const int next = ((cur + delta) % 4 + 4) % 4;
  tab_ = static_cast<Tab>(next);
}

void SaveEditor::TriggerSave(GtkWindow* parent, bool game_running) {
  if (!doc_.IsOpen() || guide_ || picker_) return;
  CommitNumberEdit();
  tod_menu_ = false;
  WriteSaveFile(parent, game_running);
}

void SaveEditor::ToggleGuide() {
  CommitNumberEdit();
  if (guide_) {
    guide_ = false;
    return;
  }
  guide_ = true;
  picker_ = false;
  tod_menu_ = false;
}

void SaveEditor::Open(const std::filesystem::path& root) {
  root_ = root;
  number_ = NumberEdit{};
  guide_ = false;
  if (doc_.IsOpen()) return;
  const auto file = FindRecompSaveFile(root_);
  if (file.empty()) {
    error_ =
        "No save found yet. Play the game and save once, or press CHOOSE FILE... to open a "
        "ups.dat.";
    return;
  }
  std::string err;
  if (!doc_.Load(file, true, err)) {
    error_ = err;
    SetNote(err, true);
  } else {
    error_.clear();
    slot_ = -1;
    picker_ = false;
    ClearVacationState();
    SetNote("");
  }
}

bool SaveEditor::WriteSaveFile(GtkWindow* parent, bool game_running) {
  if (!doc_.IsOpen()) return false;
  if (doc_.recomp_save && game_running) {
    SetNote("Close the game before saving: it may overwrite the save.", true);
    ShowMessageBox(parent, GTK_MESSAGE_WARNING, "CCs-DOAX2-Linux-Recomp Save Editor",
                   "Close the game before saving changes to your save.");
    return false;
  }
  std::string err;
  if (!doc_.SaveAtomic(err)) {
    SetNote(err, true);
    return false;
  }
  tod_menu_ = false;
  if (!vacation_feedback_.empty() && !vacation_feedback_error_) {
    vacation_feedback_saved_ = true;
  }
  SetNote("Saved.");
  return true;
}

bool SaveEditor::ConfirmDiscard(GtkWindow* parent, const char* action, bool game_running) {
  if (!doc_.IsDirty()) return true;
  const std::string prompt =
      std::string("You have unsaved changes. Save them before ") + action + "?";
  GtkWidget* dlg = gtk_message_dialog_new(parent, GTK_DIALOG_MODAL, GTK_MESSAGE_QUESTION,
                                          GTK_BUTTONS_NONE, "%s", prompt.c_str());
  gtk_window_set_title(GTK_WINDOW(dlg), "CCs-DOAX2-Linux-Recomp Save Editor");
  gtk_dialog_add_buttons(GTK_DIALOG(dlg), "Save", GTK_RESPONSE_YES, "Discard", GTK_RESPONSE_NO,
                         "Cancel", GTK_RESPONSE_CANCEL, nullptr);
  const gint response = gtk_dialog_run(GTK_DIALOG(dlg));
  gtk_widget_destroy(dlg);
  if (response == GTK_RESPONSE_YES) return WriteSaveFile(parent, game_running);
  if (response == GTK_RESPONSE_NO) return true;
  return false;
}

bool SaveEditor::RequestClose(GtkWindow* parent, const char* action, bool game_running) {
  CommitNumberEdit();
  if (!ConfirmDiscard(parent, action, game_running)) return false;
  doc_.Reset();
  error_.clear();
  tab_ = Tab::kGirls;
  girl_ = 0;
  slot_ = -1;
  inventory_tab_ = 0;
  category_ = 0;
  page_ = 0;
  picker_ = false;
  picker_category_ = 0;
  picker_page_ = 0;
  guide_ = false;
  guide_scroll_ = 0.0;
  guide_max_scroll_ = 0.0;
  note_.clear();
  note_error_ = false;
  minigame_preset_ = MinigamePreset::kTugOfWar;
  ClearVacationState();
  number_ = NumberEdit{};
  number_hit_ = -1;
  return true;
}

void SaveEditor::ChooseOtherSave(GtkWindow* parent, bool game_running) {
  if (!ConfirmDiscard(parent, "opening another file", game_running)) return;
  const auto file = ChooseWithDialog(parent, false, "Open a DOAX2 ups.dat");
  if (file.empty()) return;
  const auto recomp = FindRecompSaveFile(root_);
  std::error_code ec;
  const bool is_recomp = !recomp.empty() && std::filesystem::equivalent(file, recomp, ec) && !ec;
  std::string err;
  if (doc_.Load(file, is_recomp, err)) {
    error_.clear();
    slot_ = -1;
    picker_ = false;
    ClearVacationState();
    SetNote("");
  } else {
    SetNote(err, true);
  }
}

void SaveEditor::BackupSaveTo(GtkWindow* parent) {
  const auto chosen = ChooseWithDialog(parent, true, "Choose where to put the save backup");
  if (chosen.empty()) return;
  std::filesystem::path created;
  std::string err;
  if (BackupSaveToFolder(root_, chosen, created, err)) {
    SetNote("Backed up to " + created.string());
  } else {
    SetNote(err, true);
  }
}

bool SaveEditor::HandleKey(guint keyval, GtkWindow* parent, bool game_running, bool& leave_page) {
  leave_page = false;
  if (number_.key >= 0) {
    if (keyval == GDK_KEY_Return || keyval == GDK_KEY_KP_Enter || keyval == GDK_KEY_Tab) {
      CommitNumberEdit();
    } else if (keyval == GDK_KEY_Escape) {
      number_ = NumberEdit{};
    } else if (keyval == GDK_KEY_BackSpace) {
      if (number_.fresh) {
        number_.text.clear();
      } else if (!number_.text.empty()) {
        number_.text.pop_back();
      }
      number_.fresh = false;
    } else {
      char digit = 0;
      if (keyval >= GDK_KEY_0 && keyval <= GDK_KEY_9) {
        digit = static_cast<char>('0' + (keyval - GDK_KEY_0));
      } else if (keyval >= GDK_KEY_KP_0 && keyval <= GDK_KEY_KP_9) {
        digit = static_cast<char>('0' + (keyval - GDK_KEY_KP_0));
      }
      if (digit != 0) {
        if (number_.fresh || number_.text == "0") number_.text.clear();
        number_.fresh = false;
        if (number_.text.size() < 10) number_.text.push_back(digit);
      }
    }
    return true;
  }

  if (guide_ &&
      (keyval == GDK_KEY_Up || keyval == GDK_KEY_Down || keyval == GDK_KEY_Page_Up ||
       keyval == GDK_KEY_Page_Down || keyval == GDK_KEY_Home || keyval == GDK_KEY_End)) {
    const double step = keyval == GDK_KEY_Up          ? -kGuideWheelStep
                        : keyval == GDK_KEY_Down      ? kGuideWheelStep
                        : keyval == GDK_KEY_Page_Up   ? -kGuidePageStep
                        : keyval == GDK_KEY_Page_Down ? kGuidePageStep
                        : keyval == GDK_KEY_Home      ? -1e6
                                                      : 1e6;
    ScrollGuide(step);
    return true;
  }

  if (keyval == GDK_KEY_Escape) {
    if (guide_) {
      guide_ = false;
    } else if (picker_) {
      picker_ = false;
    } else if (tod_menu_) {
      tod_menu_ = false;
    } else if (RequestClose(parent, "leaving the editor", game_running)) {
      leave_page = true;
    }
    return true;
  }
  return false;
}

bool SaveEditor::HandleScroll(double delta_y) {
  if (!guide_) return false;
  ScrollGuide(delta_y * kGuideWheelStep);
  return true;
}

bool SaveEditor::HandleClickBeforeHit(int hit_id) {
  if (number_.key < 0) return false;
  if (hit_id >= 0 && hit_id == number_hit_) return true;
  CommitNumberEdit();
  return false;
}

void SaveEditor::DrawNumberBox(DrawContext& ctx, const RectF& r, int key, std::uint32_t value,
                               std::uint32_t max, std::function<void(std::uint32_t)> commit) {
  cairo_t* cr = ctx.cr;
  const bool editing = number_.key == key;
  const int id = AddHit(ctx, r, [this, key, value, max, commit] {
    number_ = NumberEdit{key, std::to_string(value), max, commit, true};
  });
  if (editing) number_hit_ = id;
  const bool hover = id == ctx.hover;
  const bool focus = id == ctx.focus;

  if (editing) {
    RoundedRectPath(cr, r, 10.0);
    SetVerticalGradient(cr, r.y, r.y + r.h, Color{248, 244, 250, 255}, Color{244, 220, 236, 250});
    cairo_fill(cr);
    RoundedRectPath(cr, r, 10.0);
    SetSourceColor(cr, kAqua);
    cairo_set_line_width(cr, 2.6);
    cairo_stroke(cr);
  } else {
    DrawGlassWell(cr, r, 10.0, hover || focus);
    if (focus) DrawLocalFocusRing(cr, r, 10.0);
  }

  const std::string text =
      editing ? (number_.fresh ? "[" + number_.text + "]" : number_.text + "|")
              : std::to_string(value);
  DrawStyledText(cr, text, RectF{r.x + 14.0, r.y, std::max(8.0, r.w - 28.0), r.h}, 22.0,
                 TextStyle::kBold, editing ? kNavy : kTextPrimary, HAlign::kFar, VAlign::kCenter,
                 !editing);
}

void SaveEditor::PaintSlotDetails(DrawContext& ctx, const RectF& area) {
  cairo_t* cr = ctx.cr;
  const int girl = girl_;
  const int slot = slot_;
  if (slot < 0) {
    const RectF prompt_well{area.x, area.y + 12.0, area.w, 124.0};
    DrawGlassWell(cr, prompt_well, 12.0);
    DrawStyledText(cr, "Click an inventory slot on the right to inspect or edit its item.",
                   RectF{prompt_well.x + 24.0, prompt_well.y, prompt_well.w - 48.0, prompt_well.h},
                   19.0, TextStyle::kNormal, kTextSecondary, HAlign::kCenter, VAlign::kCenter,
                   false);
    return;
  }
  const std::size_t at = SlotOffset(girl, slot);
  const std::uint16_t id = doc_.U16(at);
  const std::uint8_t state = doc_.U8(at + 4);
  double y = area.y;

  DrawStyledText(cr, "SLOT " + std::to_string(slot + 1), RectF{area.x, y, 220.0, 28.0}, 19.0,
                 TextStyle::kBoldItalic, kAccentLabel, HAlign::kNear, VAlign::kCenter, true);
  if (id == 0xFFFF) {
    DrawBadge(cr, RectF{area.x + area.w - 96.0, y + 2.0, 96.0, 24.0}, "EMPTY",
              Color{170, 44, 52, 72}, kTextSecondary);
  } else if (slot >= kInventorySlots) {
    DrawBadge(cr, RectF{area.x + area.w - 104.0, y + 2.0, 104.0, 24.0}, "HIDDEN", kDangerFill,
              kTextPrimary);
  } else if (state >= 2 && state <= 4) {
    DrawBadge(cr, RectF{area.x + area.w - 92.0, y + 2.0, 92.0, 24.0}, "WORN", kPlayGreenMid,
              kTextPrimary);
  } else if (state >= 10 && state <= 19) {
    DrawBadge(cr, RectF{area.x + area.w - 92.0, y + 2.0, 92.0, 24.0}, "GIFT", kWarnFill, kNavy);
  }
  y += 30.0;

  DrawStyledText(cr, ItemName(id), RectF{area.x, y, area.w, 52.0}, 22.0, TextStyle::kBold,
                 kTextPrimary, HAlign::kNear, VAlign::kNear, true);
  y += 58.0;

  if (id != 0xFFFF && id >= kSaveItemCount) {
    const RectF sys_well{area.x, y, area.w, 84.0};
    DrawGlassWell(cr, sys_well, 12.0);
    DrawStyledText(cr, "The game uses this entry itself. It is kept as it is.",
                   RectF{sys_well.x + 18.0, sys_well.y + 8.0, sys_well.w - 36.0,
                         sys_well.h - 16.0},
                   18.0, TextStyle::kNormal, kTextSecondary, HAlign::kNear, VAlign::kCenter, false);
    return;
  }

  DrawGlassPill(
      ctx, RectF{area.x, y, 234.0, 44.0}, id == 0xFFFF ? "ADD ITEM" : "CHANGE ITEM", 18.0,
      [this] {
        const std::uint16_t current = doc_.U16(SlotOffset(girl_, slot_));
        picker_ = true;
        picker_category_ = std::max(0, ItemCategory(current));
        picker_page_ = 0;
      },
      ButtonStyle::kNormal);
  if (id != 0xFFFF) {
    DrawGlassPill(
        ctx, RectF{area.x + 254.0, y, 234.0, 44.0}, "REMOVE", 18.0,
        [this, girl, slot] { doc_.ClearSlot(girl, slot); }, ButtonStyle::kDanger);
  }
  y += 58.0;

  if (id == 0xFFFF) return;
  if (slot >= kInventorySlots) {
    const RectF warn_well{area.x, y, area.w, 82.0};
    RoundedRectPath(cr, warn_well, 12.0);
    SetSourceColor(cr, Color{185, 118, 24, 46});
    cairo_fill(cr);
    RoundedRectPath(cr, warn_well, 12.0);
    SetSourceColor(cr, Color{230, 255, 152, 154});
    cairo_set_line_width(cr, 1.8);
    cairo_stroke(cr);
    DrawStyledText(cr,
                   "Slots 49-51 do not show in game. Use REPAIR to move this item into slots 1-48.",
                   RectF{warn_well.x + 16.0, warn_well.y + 8.0, warn_well.w - 32.0,
                         warn_well.h - 16.0},
                   17.0, TextStyle::kBold, Color{255, 255, 224, 226}, HAlign::kNear,
                   VAlign::kCenter, false);
    return;
  }

  const int category = ItemCategory(id);
  const auto label = [&](const char* text) {
    DrawStyledText(cr, text, RectF{area.x, y, 132.0, 44.0}, 19.0, TextStyle::kBold, kTextPrimary,
                   HAlign::kNear, VAlign::kCenter, true);
  };
  label("State");
  DrawSelector(
      ctx, RectF{area.x + 136.0, y, area.w - 136.0, 44.0}, StateName(state),
      [this, girl, slot, state, category](int d) {
        std::vector<std::uint8_t> options = {0};
        if (category >= 0) options.push_back(static_cast<std::uint8_t>(2 + category));
        options.push_back(state >= 10 && state <= 19 ? state : static_cast<std::uint8_t>(19));
        if (std::find(options.begin(), options.end(), state) == options.end()) {
          options.insert(options.begin(), state);
        }
        auto it = std::find(options.begin(), options.end(), state);
        const int idx = (static_cast<int>(it - options.begin()) + d +
                         static_cast<int>(options.size())) %
                        static_cast<int>(options.size());
        doc_.SetSlotState(girl, slot, options[static_cast<std::size_t>(idx)]);
      },
      false);
  y += 56.0;

  if (state >= 10 && state <= 19) {
    label("From");
    DrawSelector(
        ctx, RectF{area.x + 136.0, y, area.w - 136.0, 44.0}, kGiverNames[state - 10],
        [this, at, state](int d) {
          doc_.SetU8(at + 4, static_cast<std::uint8_t>(10 + (state - 10 + d + 10) % 10));
        },
        false);
    y += 56.0;
  }

  const std::uint16_t wrapping = doc_.U16(at + 6);
  label("Wrapping");
  const std::string wrap_name =
      wrapping == 0 ? std::string("None")
      : (wrapping >= kWrappingFirst && wrapping <= kWrappingLast)
          ? ("Paper " + std::to_string(wrapping - kWrappingFirst + 1))
          : ("Other (" + std::to_string(wrapping) + ")");
  DrawSelector(
      ctx, RectF{area.x + 136.0, y, area.w - 136.0, 44.0}, wrap_name,
      [this, at, wrapping](int d) {
        const int count = kWrappingLast - kWrappingFirst + 2;
        int index = wrapping == 0 ? 0
                    : (wrapping >= kWrappingFirst && wrapping <= kWrappingLast)
                        ? (wrapping - kWrappingFirst + 1)
                        : 0;
        index = (index + d + count) % count;
        doc_.SetU16(at + 6,
                    index == 0 ? 0 : static_cast<std::uint16_t>(kWrappingFirst + index - 1));
      },
      false);
  y += 56.0;

  label("Amount");
  DrawNumberBox(ctx, RectF{area.x + 136.0, y, 156.0, 44.0}, 100, doc_.U16(at + 2), 65535,
                [this, at](std::uint32_t v) { doc_.SetU16(at + 2, static_cast<std::uint16_t>(v)); });
  DrawStyledText(cr, "Used by a few items (camera, film).",
                 RectF{area.x + 302.0, y, area.w - 302.0, 44.0}, 14.5, TextStyle::kNormal,
                 kTextSecondary, HAlign::kNear, VAlign::kCenter, false);
}

void SaveEditor::PaintGirls(DrawContext& ctx) {
  cairo_t* cr = ctx.cr;
  const int girl = girl_;

  DrawGlassCardHeader(cr, RectF{40.0, 104.0, 528.0, 46.0}, "GIRL PROFILE", 20.0, HAlign::kNear,
                      ToUpperAscii(kGirlNames[girl]));
  DrawGlassPanel(cr, RectF{40.0, 158.0, 528.0, 608.0}, 14.0);

  DrawPortraitBubble(cr, RectF{60.0, 174.0, 84.0, 102.0}, ctx.portraits, girl, true);
  DrawSelector(
      ctx, RectF{158.0, 174.0, 390.0, 46.0}, kGirlNames[girl],
      [this](int d) {
        girl_ = (girl_ + d + kGirlCount) % kGirlCount;
        slot_ = -1;
      },
      false);
  const std::uint32_t money = doc_.Money(girl);
  DrawStyledText(cr, "Money", RectF{158.0, 230.0, 114.0, 46.0}, 21.0, TextStyle::kBold,
                 kTextPrimary, HAlign::kNear, VAlign::kCenter, true);
  DrawNumberBox(ctx, RectF{276.0, 230.0, 272.0, 46.0}, 1, money, kMoneyMax,
                [this, girl](std::uint32_t v) { doc_.SetMoney(girl, v); });
  if (money >= 99999999) {
    DrawStyledText(cr, "99,999,999 can crash the game: lower it.", RectF{60.0, 286.0, 488.0, 24.0},
                   15.5, TextStyle::kBold, kErrorText, HAlign::kNear, VAlign::kCenter, false);
  } else {
    DrawStyledText(cr, "Up to 9,999,999 when you type a new amount.",
                   RectF{60.0, 286.0, 488.0, 24.0}, 15.0, TextStyle::kNormal, kTextSecondary,
                   HAlign::kNear, VAlign::kCenter, false);
  }

  DrawGlassDivider(cr, 60.0, 548.0, 318.0);
  PaintSlotDetails(ctx, RectF{60.0, 328.0, 488.0, 424.0});

  std::vector<int> listed[3];
  int free_slot = -1;
  int free_count = 0;
  for (int slot = 0; slot < kSlotCount; ++slot) {
    const std::uint16_t id = doc_.U16(SlotOffset(girl, slot));
    if (slot >= kInventorySlots && !IsNormalItem(id)) continue;
    if (id == 0xFFFF) {
      ++free_count;
      if (free_slot < 0) free_slot = slot;
      continue;
    }
    const int cat = ItemCategory(id);
    listed[cat < 0 ? 2 : cat].push_back(slot);
  }

  const bool needs_repair = doc_.InventoryNeedsRepair(girl);
  DrawGlassCardHeader(
      cr, RectF{584.0, 104.0, 976.0, 46.0}, ToUpperAscii(kGirlNames[girl]) + "'S INVENTORY", 20.0,
      HAlign::kNear,
      needs_repair ? "NEEDS REPAIR" : (std::to_string(free_count) + " OF 48 SLOTS FREE"));
  DrawGlassPanel(cr, RectF{584.0, 158.0, 976.0, 608.0}, 14.0);

  static constexpr const char* kTabNames[3] = {"SWIMSUITS", "ACCESSORIES", "ITEMS"};
  for (int i = 0; i < 3; ++i) {
    DrawGlassPill(ctx, RectF{604.0 + 206.0 * static_cast<double>(i), 172.0, 196.0, 42.0},
                  std::string(kTabNames[i]) + " (" + std::to_string(listed[i].size()) + ")", 15.5,
                  [this, i] { inventory_tab_ = i; },
                  inventory_tab_ == i ? ButtonStyle::kSelected : ButtonStyle::kUnselected);
  }
  if (needs_repair) {
    DrawGlassPill(
        ctx, RectF{1230.0, 172.0, 142.0, 42.0}, "REPAIR", 17.0,
        [this, girl] {
          const int left = doc_.RepairInventory(girl);
          if (left > 0) {
            SetNote(std::to_string(left) + (left == 1 ? " item does" : " items do") +
                        " not fit in slots 1-48. Remove items, then REPAIR again.",
                    true);
          } else {
            SetNote("Inventory repaired.");
          }
        },
        ButtonStyle::kDanger);
    DrawBadge(cr, RectF{1384.0, 178.0, 156.0, 30.0}, "NEEDS REPAIR", kDangerFill, kTextPrimary);
  } else {
    DrawBadge(cr, RectF{1364.0, 178.0, 176.0, 30.0},
              std::to_string(free_count) + " / 48 FREE", kBadgeBg, kTextPrimary);
  }

  DrawGlassDivider(cr, 604.0, 1540.0, 224.0);
  DrawGlassWell(cr, RectF{600.0, 234.0, 944.0, 516.0}, 12.0);

  const int tab = inventory_tab_;
  std::vector<int> rows = listed[tab];
  rows.push_back(-1);
  for (std::size_t index = 0; index < rows.size() && index < 3 * 17; ++index) {
    const int slot = rows[index];
    const int column = static_cast<int>(index) / 17;
    const int row = static_cast<int>(index) % 17;
    const RectF r{608.0 + 312.0 * static_cast<double>(column),
                  242.0 + 29.4 * static_cast<double>(row), 304.0, 27.6};
    if (slot < 0) {
      static constexpr const char* kAddNames[3] = {"+ ADD SWIMSUIT", "+ ADD ACCESSORY",
                                                   "+ ADD ITEM"};
      if (free_slot < 0) {
        DrawStyledText(cr, "Inventory full", RectF{r.x + 42.0, r.y, r.w - 46.0, r.h}, 15.5,
                       TextStyle::kBold, kTextMuted, HAlign::kNear, VAlign::kCenter, false);
        break;
      }
      const int hit = AddHit(ctx, r, [this, free_slot, tab] {
        slot_ = free_slot;
        picker_ = true;
        picker_category_ = tab;
        picker_page_ = 0;
      });
      if (hit == ctx.hover || hit == ctx.focus) {
        DrawGlassRowHighlight(cr, r, 8.0, false, hit == ctx.focus);
      }
      DrawStyledText(cr, kAddNames[tab], RectF{r.x + 42.0, r.y, r.w - 46.0, r.h}, 15.5,
                     TextStyle::kBold, kStatusOk, HAlign::kNear, VAlign::kCenter, true);
      break;
    }
    const std::size_t at = SlotOffset(girl, slot);
    const std::uint16_t id = doc_.U16(at);
    const std::uint8_t state = doc_.U8(at + 4);
    const int hit = AddHit(ctx, r, [this, slot] {
      slot_ = slot;
      picker_ = false;
    });
    const bool selected = slot_ == slot;
    const bool hovered = hit == ctx.hover;
    const bool focused = hit == ctx.focus;
    if (selected || hovered || focused) {
      DrawGlassRowHighlight(cr, r, 8.0, selected, focused);
    }
    const char* tag = slot >= kInventorySlots        ? "HIDDEN"
                      : (state >= 2 && state <= 4)   ? "WORN"
                      : (state >= 10 && state <= 19) ? "GIFT"
                                                     : "";
    DrawStyledText(cr, std::to_string(slot + 1), RectF{r.x + 2.0, r.y, 34.0, r.h}, 14.5,
                   TextStyle::kBold, selected ? kTextPrimary : kAccentLabel, HAlign::kFar,
                   VAlign::kCenter, false);
    const double tag_w = *tag ? (slot >= kInventorySlots ? 60.0 : 48.0) : 0.0;
    DrawSingleLine(cr, ItemName(id), RectF{r.x + 42.0, r.y, r.w - 46.0 - tag_w, r.h}, 15.5,
                   id != 0xFFFF, id == 0xFFFF ? kTextMuted : kTextPrimary, selected);
    if (*tag) {
      const Color tag_bg = slot >= kInventorySlots        ? kDangerFill
                           : (state >= 2 && state <= 4)   ? kPlayGreenMid
                                                          : kWarnFill;
      const Color tag_fg = (state >= 10 && state <= 19 && slot < kInventorySlots) ? kNavy
                                                                                  : kTextPrimary;
      DrawBadge(cr, RectF{r.x + r.w - tag_w - 3.0, r.y + 3.5, tag_w, r.h - 7.0}, tag, tag_bg,
                tag_fg);
    }
  }
}

void SaveEditor::DrawItemPickerOverlay(DrawContext& ctx) {
  if (!picker_ || slot_ < 0) return;
  cairo_t* cr = ctx.cr;
  const RectF card{80.0, 48.0, 1440.0, 780.0};
  BeginModalCard(ctx, card, [this] { picker_ = false; });

  DrawGlassCardHeader(cr, RectF{104.0, 68.0, 1392.0, 54.0},
                      "CHOOSE ITEM FOR SLOT " + std::to_string(slot_ + 1), 23.0, HAlign::kNear,
                      "CLICK AN ITEM TO EQUIP");

  static constexpr const char* kTabs[3] = {"SWIMSUITS", "ACCESSORIES", "ITEMS"};
  const auto ids = PickerItems(picker_category_);
  DrawStyledText(cr, std::to_string(ids.size()) + " items in category",
                 RectF{108.0, 134.0, 420.0, 44.0}, 18.0, TextStyle::kBoldItalic, kTextSecondary,
                 HAlign::kNear, VAlign::kCenter, true);
  for (int i = 0; i < 3; ++i) {
    DrawGlassPill(ctx, RectF{890.0 + 206.0 * static_cast<double>(i), 134.0, 194.0, 44.0}, kTabs[i],
                  18.0,
                  [this, i] {
                    picker_category_ = i;
                    picker_page_ = 0;
                  },
                  picker_category_ == i ? ButtonStyle::kSelected : ButtonStyle::kUnselected);
  }

  DrawGlassWell(cr, RectF{104.0, 188.0, 1392.0, 556.0}, 12.0);
  constexpr int kColumns = 3;
  constexpr int kRows = 14;
  constexpr int kPerPage = kColumns * kRows;
  const int pages = std::max(1, (static_cast<int>(ids.size()) + kPerPage - 1) / kPerPage);
  picker_page_ = std::clamp(picker_page_, 0, pages - 1);
  const std::uint16_t current = doc_.U16(SlotOffset(girl_, slot_));
  for (int i = 0; i < kPerPage; ++i) {
    const std::size_t index = static_cast<std::size_t>(picker_page_ * kPerPage + i);
    if (index >= ids.size()) break;
    const std::uint16_t id = ids[index];
    const RectF r{116.0 + 456.0 * static_cast<double>(i / kRows),
                  198.0 + 38.5 * static_cast<double>(i % kRows), 444.0, 34.0};
    const int hit = AddHit(ctx, r, [this, id] {
      doc_.SetSlotItem(girl_, slot_, id);
      picker_ = false;
      inventory_tab_ = std::max(0, ItemCategory(id));
    });
    const bool selected = id == current;
    if (selected || hit == ctx.hover || hit == ctx.focus) {
      DrawGlassRowHighlight(cr, r, 9.0, selected, hit == ctx.focus);
    }
    DrawSingleLine(cr, kSaveItemNames[id], RectF{r.x + 12.0, r.y, r.w - 20.0, r.h}, 17.5, true,
                   kTextPrimary, selected);
  }

  DrawSelector(
      ctx, RectF{500.0, 758.0, 460.0, 52.0},
      "Page " + std::to_string(picker_page_ + 1) + " of " + std::to_string(pages),
      [this, pages](int d) { picker_page_ = (picker_page_ + d + pages) % pages; }, false);
  DrawGlassPill(
      ctx, RectF{1236.0, 758.0, 260.0, 52.0}, "CANCEL", 22.0, [this] { picker_ = false; },
      ButtonStyle::kNormal, false, "", {}, &kGlyphB);

  DrawXboxLegendBar(ctx,
                    {{XboxGlyph::kA, "Pick Item", {}},
                     {XboxGlyph::kB, "Cancel", [this] { picker_ = false; }},
                     {XboxGlyph::kLB, "Prev Category", [this] { CycleTab(-1); }},
                     {XboxGlyph::kRB, "Next Category", [this] { CycleTab(+1); }}},
                    "Slot " + std::to_string(slot_ + 1) + " Item Picker");
}

void SaveEditor::PaintCollections(DrawContext& ctx) {
  cairo_t* cr = ctx.cr;
  DrawGlassCardHeader(cr, RectF{40.0, 104.0, 1520.0, 46.0}, "ITEM COLLECTIONS", 20.0, HAlign::kNear,
                      "CLICK ORB TO CYCLE  |  CLICK GIRL TO TOGGLE COLUMN");
  DrawGlassPanel(cr, RectF{40.0, 158.0, 1520.0, 608.0}, 14.0);

  static constexpr const char* kTabs[3] = {"SWIMSUITS", "ACCESSORIES", "ITEMS"};
  for (int i = 0; i < 3; ++i) {
    DrawGlassPill(ctx, RectF{64.0 + 206.0 * static_cast<double>(i), 172.0, 196.0, 42.0}, kTabs[i],
                  18.0,
                  [this, i] {
                    category_ = i;
                    page_ = 0;
                  },
                  category_ == i ? ButtonStyle::kSelected : ButtonStyle::kUnselected);
  }
  const auto ids = CollectionIds(category_);
  DrawGlassPill(
      ctx, RectF{1094.0, 172.0, 212.0, 42.0}, "UNLOCK ALL", 18.0,
      [this, ids] {
        for (std::uint16_t id : ids) {
          for (int girl = 0; girl < kGirlCount; ++girl) doc_.SetCollectionStatus(id, girl, 3);
        }
      },
      ButtonStyle::kAccent);
  DrawGlassPill(
      ctx, RectF{1320.0, 172.0, 212.0, 42.0}, "LOCK ALL", 18.0,
      [this, ids] {
        for (std::uint16_t id : ids) {
          for (int girl = 0; girl < kGirlCount; ++girl) doc_.SetCollectionStatus(id, girl, 0);
        }
      },
      ButtonStyle::kDanger);

  DrawGlassDivider(cr, 64.0, 1536.0, 224.0);
  DrawGlassWell(cr, RectF{60.0, 232.0, 1480.0, 468.0}, 12.0);

  constexpr int kRows = 13;
  const int pages = std::max(1, (static_cast<int>(ids.size()) + kRows - 1) / kRows);
  page_ = std::clamp(page_, 0, pages - 1);
  const double name_x = 76.0;
  const double first_x = 576.0;
  const double column_w = 106.0;
  const double header_y = 238.0;
  const double row_y = 278.0;
  const double row_h = 32.0;

  DrawStyledText(cr, "ITEM", RectF{name_x, header_y, first_x - name_x - 12.0, 34.0}, 15.0,
                 TextStyle::kBoldItalic, kAccentLabel, HAlign::kNear, VAlign::kCenter, true);
  for (int girl = 0; girl < kGirlCount; ++girl) {
    const RectF r{first_x + column_w * static_cast<double>(girl), header_y, column_w - 6.0, 34.0};
    const int hit = AddHit(ctx, r, [this, ids, girl] {
      bool all = true;
      for (std::uint16_t id : ids) all = all && doc_.CollectionStatus(id, girl) == 3;
      for (std::uint16_t id : ids) doc_.SetCollectionStatus(id, girl, all ? 0 : 3);
    });
    if (hit == ctx.hover || hit == ctx.focus) {
      DrawGlassRowHighlight(cr, r, 9.0, false, hit == ctx.focus);
    } else {
      RoundedRectPath(cr, r, 9.0);
      SetSourceColor(cr, Color{118, 44, 56, 82});
      cairo_fill(cr);
      RoundedRectPath(cr, r, 9.0);
      SetSourceColor(cr, Color{110, 190, 210, 235});
      cairo_set_line_width(cr, 1.0);
      cairo_stroke(cr);
    }
    DrawStyledText(cr, kGirlNames[girl], r, 16.0, TextStyle::kBold, kTextPrimary, HAlign::kCenter,
                   VAlign::kCenter, true);
  }
  DrawGlassDivider(cr, 70.0, 1530.0, 275.0);

  for (int row = 0; row < kRows; ++row) {
    const std::size_t index = static_cast<std::size_t>(page_ * kRows + row);
    if (index >= ids.size()) break;
    const std::uint16_t id = ids[index];
    const double y = row_y + row_h * static_cast<double>(row);
    if (row % 2 == 0) {
      SetSourceColor(cr, Color{28, 152, 202, 255});
      cairo_rectangle(cr, 68.0, y, 1464.0, row_h);
      cairo_fill(cr);
    }
    DrawSingleLine(cr, kSaveItemNames[id], RectF{name_x, y, first_x - name_x - 14.0, row_h}, 16.5,
                   true, kTextPrimary);
    for (int girl = 0; girl < kGirlCount; ++girl) {
      const RectF cell{first_x + column_w * static_cast<double>(girl), y, column_w - 6.0, row_h};
      const int status = doc_.CollectionStatus(id, girl);
      const int hit = AddHit(
          ctx, cell,
          [this, id, girl, status] {
            doc_.SetCollectionStatus(id, girl, NextCollectionStatus(status, +1));
          },
          [this, id, girl, status] {
            doc_.SetCollectionStatus(id, girl, NextCollectionStatus(status, -1));
          });
      if (hit == ctx.hover || hit == ctx.focus) {
        DrawGlassRowHighlight(cr, RectF{cell.x + 2.0, cell.y + 1.0, cell.w - 4.0, cell.h - 2.0},
                              8.0, false, hit == ctx.focus);
      }
      DrawCollectionMark(cr, cell, status);
    }
  }

  DrawSelector(
      ctx, RectF{64.0, 710.0, 392.0, 44.0},
      "Page " + std::to_string(page_ + 1) + " of " + std::to_string(pages),
      [this, pages](int d) { page_ = (page_ + d + pages) % pages; }, false);
  const double lx = 480.0;
  const double ly = 710.0;
  DrawCollectionMark(cr, RectF{lx, ly, 34.0, 44.0}, 0);
  DrawStyledText(cr, "Locked", RectF{lx + 36.0, ly, 92.0, 44.0}, 16.5, TextStyle::kBold,
                 kTextPrimary, HAlign::kNear, VAlign::kCenter, true);
  DrawCollectionMark(cr, RectF{lx + 126.0, ly, 34.0, 44.0}, 1);
  DrawStyledText(cr, "Known (empty star)", RectF{lx + 162.0, ly, 198.0, 44.0}, 16.5,
                 TextStyle::kBold, kTextPrimary, HAlign::kNear, VAlign::kCenter, true);
  DrawCollectionMark(cr, RectF{lx + 360.0, ly, 34.0, 44.0}, 3);
  DrawStyledText(cr, "Unlocked", RectF{lx + 396.0, ly, 114.0, 44.0}, 16.5, TextStyle::kBold,
                 kTextPrimary, HAlign::kNear, VAlign::kCenter, true);
  DrawStyledText(cr, "Click orb: next  |  Right-click: back  |  Name: toggle column",
                 RectF{lx + 516.0, ly, 1536.0 - lx - 516.0, 44.0}, 14.5, TextStyle::kNormal,
                 kTextSecondary, HAlign::kFar, VAlign::kCenter, false);
}

void SaveEditor::PaintVacation(DrawContext& ctx) {
  cairo_t* cr = ctx.cr;
  const VacationState state = InspectVacation(doc_);
  const int girl = girl_;

  struct TicketRowDef {
    const char* title;
    const char* venue;
    std::uint8_t bit;
  };
  static constexpr TicketRowDef kTicketRows[4] = {
      {"Butt Battle", "Pool", kMinigameTicketButtBattle},
      {"Tug-of-War", "Pool", kMinigameTicketTugOfWar},
      {"Beach Flags", "Niki Beach", kMinigameTicketBeachFlags},
      {"Water Slide", "Brilliant Jungle", kMinigameTicketWaterSlide},
  };

  int girl_ticket_count = 0;
  for (const auto& def : kTicketRows) {
    if (doc_.HasMinigameTicket(girl, def.bit)) ++girl_ticket_count;
  }
  int total_tickets = 0;
  for (int g = 0; g < kGirlCount; ++g) {
    for (const auto& def : kTicketRows) {
      if (doc_.HasMinigameTicket(g, def.bit)) ++total_tickets;
    }
  }

  DrawGlassCardHeader(cr, RectF{40.0, 104.0, 636.0, 46.0}, "MINIGAME TICKETS", 20.0, HAlign::kNear,
                      std::to_string(total_tickets) + " / " + std::to_string(kGirlCount * 4) +
                          " UNLOCKED");
  DrawGlassPanel(cr, RectF{40.0, 158.0, 636.0, 608.0}, 14.0);

  DrawPortraitBubble(cr, RectF{60.0, 170.0, 50.0, 60.0}, ctx.portraits, girl,
                     state.active && state.player_girl == girl);
  DrawSelector(
      ctx, RectF{122.0, 176.0, 534.0, 48.0}, kGirlNames[girl],
      [this](int d) {
        girl_ = (girl_ + d + kGirlCount) % kGirlCount;
        slot_ = -1;
        tod_menu_ = false;
      },
      false);

  DrawStyledText(cr,
                 std::string(kGirlNames[girl]) + ": " + std::to_string(girl_ticket_count) +
                     " of 4 tickets unlocked",
                 RectF{60.0, 236.0, 286.0, 26.0}, 15.5, TextStyle::kNormal, kTextSecondary,
                 HAlign::kNear, VAlign::kCenter, false);
  if (state.active && state.player_girl == girl) {
    DrawBadge(cr, RectF{352.0, 236.0, 118.0, 26.0}, "ACTIVE GIRL", kPlayGreenMid, kTextPrimary);
  }
  DrawStyledText(cr, "Money: " + FormatMoney(doc_.Money(girl)), RectF{476.0, 236.0, 180.0, 26.0},
                 15.5, TextStyle::kBold, kTropicalGold, HAlign::kFar, VAlign::kCenter, true);

  for (int i = 0; i < 4; ++i) {
    const auto& def = kTicketRows[i];
    const bool checked = doc_.HasMinigameTicket(girl, def.bit);
    const RectF row_rect{60.0, 270.0 + 66.0 * static_cast<double>(i), 596.0, 58.0};
    DrawTicketCheckboxRow(ctx, row_rect, def.title, def.venue, checked,
                          [this, girl, def, checked] {
                            tod_menu_ = false;
                            doc_.SetMinigameTicketBit(girl, def.bit, !checked);
                            SetVacationFeedback(
                                std::string(!checked ? "Enabled " : "Disabled ") + def.title +
                                    " ticket for " + kGirlNames[girl] + ".",
                                false);
                          });
  }

  DrawStyledText(
      cr, "Toggling tickets updates only minigame bits and preserves swimsuit completion flags.",
      RectF{60.0, 536.0, 596.0, 44.0}, 15.0, TextStyle::kNormal, kTextSecondary, HAlign::kNear,
      VAlign::kCenter, false);

  DrawGlassPill(
      ctx, RectF{60.0, 590.0, 596.0, 54.0}, "UNLOCK ALL TICKETS (ALL GIRLS)", 19.5,
      [this] {
        tod_menu_ = false;
        UnlockAllMinigameTickets(doc_);
        SetVacationFeedback("Unlocked all 4 minigame tickets for all 9 girls.", false);
      },
      ButtonStyle::kNormal);

  const RectF summary_well{60.0, 660.0, 596.0, 88.0};
  DrawGlassWell(cr, summary_well, 12.0);
  DrawStyledText(cr,
                 "All girls: " + std::to_string(total_tickets) + " of " +
                     std::to_string(kGirlCount * 4) + " minigame tickets unlocked",
                 RectF{80.0, 672.0, 556.0, 30.0}, 16.5, TextStyle::kBold, kTextPrimary,
                 HAlign::kCenter, VAlign::kCenter, true);
  const RectF bar_track{84.0, 714.0, 548.0, 14.0};
  RoundedRectPath(cr, bar_track, 7.0);
  SetSourceColor(cr, Color{150, 14, 20, 34});
  cairo_fill(cr);
  const double ratio =
      std::clamp(static_cast<double>(total_tickets) / static_cast<double>(kGirlCount * 4), 0.0, 1.0);
  if (ratio > 0.001) {
    const RectF bar_fill{bar_track.x, bar_track.y, std::max(14.0, bar_track.w * ratio),
                         bar_track.h};
    RoundedRectPath(cr, bar_fill, 7.0);
    SetHorizontalGradient(cr, bar_fill.x, bar_fill.x + bar_fill.w, kPillBlueMid, kStatusOk);
    cairo_fill(cr);
  }
  RoundedRectPath(cr, bar_track, 7.0);
  SetSourceColor(cr, Color{140, 200, 220, 242});
  cairo_set_line_width(cr, 1.2);
  cairo_stroke(cr);

  DrawGlassCardHeader(cr, RectF{696.0, 104.0, 864.0, 46.0}, "VACATION STATUS & MINIGAMES", 20.0,
                      HAlign::kNear, state.active ? "ACTIVE VACATION" : "NO ACTIVE VACATION");
  DrawGlassPanel(cr, RectF{696.0, 158.0, 864.0, 608.0}, 14.0);

  const RectF status_card{718.0, 172.0, 820.0, 108.0};
  DrawGlassWell(cr, status_card, 12.0);
  if (state.active) {
    DrawPortraitBubble(cr, RectF{734.0, 180.0, 76.0, 92.0}, ctx.portraits, state.player_girl, true);
    const RectF partner_oval{818.0, 194.0, 60.0, 74.0};
    if (state.partner_girl >= 0 && state.partner_girl < kGirlCount) {
      DrawPortraitBubble(cr, partner_oval, ctx.portraits, state.partner_girl, false);
    } else {
      DrawEmptyPortraitSlot(cr, partner_oval);
    }

    DrawStyledText(cr, "ACTIVE GIRL", RectF{898.0, 184.0, 196.0, 22.0}, 13.5, TextStyle::kBold,
                   kAccentLabel, HAlign::kNear, VAlign::kCenter, false);
    DrawStyledText(cr, kGirlNames[state.player_girl], RectF{898.0, 208.0, 196.0, 34.0}, 22.0,
                   TextStyle::kBold, kTextPrimary, HAlign::kNear, VAlign::kCenter, true);
    DrawBadge(cr, RectF{898.0, 246.0, 90.0, 22.0}, "ACTIVE", kPlayGreenMid, kTextPrimary);

    DrawStyledText(cr, "PARTNER", RectF{1106.0, 184.0, 186.0, 22.0}, 13.5, TextStyle::kBold,
                   kAccentLabel, HAlign::kNear, VAlign::kCenter, false);
    DrawStyledText(cr, state.partner_girl >= 0 ? kGirlNames[state.partner_girl] : "None",
                   RectF{1106.0, 208.0, 186.0, 34.0}, 21.0, TextStyle::kBold,
                   state.partner_girl >= 0 ? kTextPrimary : kTextMuted, HAlign::kNear,
                   VAlign::kCenter, state.partner_girl >= 0);

    DrawStyledText(cr, "ACTIVE GIRL MONEY", RectF{1300.0, 184.0, 224.0, 22.0}, 13.5,
                   TextStyle::kBold, kAccentLabel, HAlign::kNear, VAlign::kCenter, false);
    DrawStyledText(cr, FormatMoney(doc_.Money(state.player_girl)),
                   RectF{1300.0, 208.0, 224.0, 34.0}, 22.0, TextStyle::kBold, kTropicalGold,
                   HAlign::kNear, VAlign::kCenter, true);
    DrawStyledText(cr,
                   "Day " + std::to_string(state.day) + "  |  " +
                       TimeOfDayName(state.time_of_day),
                   RectF{1300.0, 244.0, 224.0, 24.0}, 15.0, TextStyle::kBoldItalic, kTextSecondary,
                   HAlign::kNear, VAlign::kCenter, false);
  } else {
    DrawBadge(cr, RectF{738.0, 208.0, 206.0, 36.0}, "NO ACTIVE VACATION", kDangerFill,
              kTextPrimary);
    DrawStyledText(cr, "No active vacation in this save. Start a vacation in-game and save once.",
                   RectF{962.0, 180.0, 558.0, 92.0}, 17.5, TextStyle::kBold, kErrorText,
                   HAlign::kNear, VAlign::kCenter, false);
  }

  const Color control_label_color = state.active ? kTextPrimary : kTextMuted;
  DrawStyledText(cr, "Day (1-14)", RectF{718.0, 292.0, 114.0, 50.0}, 19.0, TextStyle::kBold,
                 control_label_color, HAlign::kNear, VAlign::kCenter, state.active);
  const RectF day_rect{836.0, 292.0, 248.0, 50.0};
  if (state.active) {
    DrawSelector(
        ctx, day_rect, "Day " + std::to_string(state.day),
        [this, state](int d) {
          tod_menu_ = false;
          const int span = kVacationDayMax - kVacationDayMin + 1;
          const int next_day = ((state.day - kVacationDayMin + d + span) % span) + kVacationDayMin;
          std::string err;
          if (SetVacationDayTime(doc_, next_day, state.time_of_day, &err)) {
            SetVacationFeedback("Vacation set to Day " + std::to_string(next_day) + ", " +
                                    TimeOfDayName(state.time_of_day) + ".",
                                false);
          } else {
            SetVacationFeedback(err, true);
          }
        },
        false);
  } else {
    DrawDisabledPill(cr, day_rect, "Day --", 19.5);
  }

  DrawStyledText(cr, "Time of Day", RectF{1104.0, 292.0, 134.0, 50.0}, 19.0, TextStyle::kBold,
                 control_label_color, HAlign::kNear, VAlign::kCenter, state.active);
  const RectF tod_rect{1242.0, 292.0, 296.0, 50.0};
  if (state.active) {
    DrawDropdownSelector(
        ctx, tod_rect, TimeOfDayName(state.time_of_day),
        [this, state](int d) {
          tod_menu_ = false;
          const int next_tod = (state.time_of_day + d + kTimeOfDayCount) % kTimeOfDayCount;
          std::string err;
          if (SetVacationDayTime(doc_, state.day, next_tod, &err)) {
            SetVacationFeedback("Vacation set to Day " + std::to_string(state.day) + ", " +
                                    TimeOfDayName(next_tod) + ".",
                                false);
          } else {
            SetVacationFeedback(err, true);
          }
        },
        [this] { tod_menu_ = !tod_menu_; },
        tod_menu_);
  } else {
    DrawDisabledPill(cr, tod_rect, "Unavailable", 19.0);
  }

  DrawStyledText(
      cr,
      "Syncs the vacation clock and clears passed Day 1 intro events. Selecting Night ensures a "
      "hotel is assigned.",
      RectF{718.0, 348.0, 820.0, 38.0}, 14.5, TextStyle::kNormal, kTextSecondary, HAlign::kNear,
      VAlign::kCenter, false);

  DrawGlassDivider(cr, 718.0, 1538.0, 394.0);

  DrawStyledText(cr, "FORCE MINIGAME AVAILABLE", RectF{718.0, 402.0, 360.0, 26.0}, 18.0,
                 TextStyle::kBoldItalic, kAccentLabel, HAlign::kNear, VAlign::kCenter, true);
  DrawStyledText(cr, "SETS DAY 2-13, TIME, TICKETS, PARTNERS & VENUE",
                 RectF{1086.0, 402.0, 452.0, 26.0}, 13.5, TextStyle::kBold, kTextMuted,
                 HAlign::kFar, VAlign::kCenter, false);

  for (int i = 0; i < kMinigamePresetCount; ++i) {
    const auto preset = static_cast<MinigamePreset>(i);
    const int col = i % 4;
    const int row = i / 4;
    const RectF pill_r{718.0 + 207.5 * static_cast<double>(col),
                       434.0 + 46.0 * static_cast<double>(row), 197.5, 38.0};
    if (state.active) {
      DrawGlassPill(
          ctx, pill_r, PresetOptionLabel(preset), 13.5,
          [this, preset] {
            tod_menu_ = false;
            minigame_preset_ = preset;
          },
          minigame_preset_ == preset ? ButtonStyle::kSelected : ButtonStyle::kUnselected);
    } else {
      DrawDisabledPill(cr, pill_r, PresetOptionLabel(preset), 13.5);
    }
  }

  const RectF hint_well{718.0, 530.0, 594.0, 48.0};
  DrawGlassWell(cr, hint_well, 10.0);
  DrawStyledText(
      cr, "After Continue Vacation: " + std::string(MinigamePresetLocationHint(minigame_preset_)),
      RectF{hint_well.x + 14.0, hint_well.y, hint_well.w - 28.0, hint_well.h}, 15.5,
      TextStyle::kBold, state.active ? kLightText : kTextMuted, HAlign::kNear, VAlign::kCenter,
      false);

  const RectF apply_rect{1328.0, 530.0, 210.0, 48.0};
  if (state.active) {
    DrawGlassPill(
        ctx, apply_rect, "APPLY", 22.0,
        [this] {
          tod_menu_ = false;
          std::string summary;
          std::string err;
          if (PrepareMinigame(doc_, minigame_preset_, &summary, &err)) {
            const VacationState updated = InspectVacation(doc_);
            if (updated.active && updated.player_girl >= 0 && updated.player_girl < kGirlCount) {
              girl_ = updated.player_girl;
              slot_ = -1;
            }
            SetVacationFeedback(summary, false);
          } else {
            SetVacationFeedback(err, true);
          }
        },
        ButtonStyle::kAccent);
  } else {
    DrawDisabledPill(cr, apply_rect, "APPLY", 22.0);
  }

  const RectF feedback_card{718.0, 592.0, 820.0, 158.0};
  if (!vacation_feedback_.empty()) {
    RoundedRectPath(cr, feedback_card, 12.0);
    SetVerticalGradient(
        cr, feedback_card.y, feedback_card.y + feedback_card.h,
        vacation_feedback_error_ ? Color{200, 128, 28, 52} : Color{192, 24, 86, 122},
        vacation_feedback_error_ ? Color{214, 92, 18, 36} : Color{206, 16, 60, 88});
    cairo_fill(cr);
    RoundedRectPath(cr, feedback_card, 12.0);
    SetSourceColor(cr, vacation_feedback_error_ ? Color{236, 255, 160, 166} : kStatusOk);
    cairo_set_line_width(cr, 1.8);
    cairo_stroke(cr);

    const char* header = vacation_feedback_error_
                             ? "ACTION BLOCKED"
                             : (doc_.IsDirty() ? "UNSAVED CHANGES (PRESS SAVE TO WRITE TO DISK)"
                                               : (vacation_feedback_saved_
                                                      ? "SAVED TO DISK"
                                                      : "NO UNSAVED DIFFERENCES"));
    DrawStyledText(cr, header, RectF{738.0, 604.0, 780.0, 26.0}, 14.5, TextStyle::kBoldItalic,
                   vacation_feedback_error_ ? kErrorText : kStatusOk, HAlign::kNear,
                   VAlign::kCenter, true);
    DrawStyledText(cr, vacation_feedback_, RectF{738.0, 634.0, 780.0, 104.0}, 17.5,
                   TextStyle::kBold, vacation_feedback_error_ ? Color{255, 255, 224, 226}
                                                              : kTextPrimary,
                   HAlign::kNear, VAlign::kCenter, false);
  } else {
    DrawGlassWell(cr, feedback_card, 12.0);
    const std::string idle =
        state.active
            ? "Choose a minigame preset above and press APPLY, then press SAVE. Nothing is "
              "written to ups.dat until you press SAVE."
            : "No active vacation found in this ups.dat. Vacation Day/Time and Force Minigame "
              "Available unlock after starting a vacation in-game and saving once. Minigame "
              "Tickets on the left can still be edited now.";
    DrawStyledText(cr, idle, RectF{738.0, 606.0, 780.0, 130.0}, 17.0, TextStyle::kNormal,
                   kTextSecondary, HAlign::kNear, VAlign::kCenter, false);
  }
}

void SaveEditor::DrawVacationDropdownOverlay(DrawContext& ctx) {
  if (!doc_.IsOpen() || tab_ != Tab::kVacation || !tod_menu_) return;
  const VacationState state = InspectVacation(doc_);
  if (!state.active) {
    tod_menu_ = false;
    return;
  }

  cairo_t* cr = ctx.cr;
  ctx.hits->clear();
  const RectF everywhere{-4000.0, -4000.0, 9600.0, 8900.0};
  AddHit(ctx, everywhere, [this] { tod_menu_ = false; }, {}, false);
  SetSourceColor(cr, Color{84, 8, 12, 22});
  cairo_rectangle(cr, everywhere.x, everywhere.y, everywhere.w, everywhere.h);
  cairo_fill(cr);

  const RectF card{1242.0, 350.0, 296.0, 192.0};
  AddHit(ctx, card, [] {}, {}, false);
  DrawGlassPanel(cr, card, 14.0, 242);

  for (int i = 0; i < kTimeOfDayCount; ++i) {
    const RectF row{card.x + 10.0, card.y + 8.0 + 44.0 * static_cast<double>(i), card.w - 20.0,
                    40.0};
    const bool selected = i == state.time_of_day;
    const int hit = AddHit(ctx, row, [this, state, i] {
      tod_menu_ = false;
      if (i == state.time_of_day) return;
      std::string err;
      if (SetVacationDayTime(doc_, state.day, i, &err)) {
        SetVacationFeedback("Vacation set to Day " + std::to_string(state.day) + ", " +
                                TimeOfDayName(i) + ".",
                            false);
      } else {
        SetVacationFeedback(err, true);
      }
    });
    if (selected || hit == ctx.hover || hit == ctx.focus) {
      DrawGlassRowHighlight(cr, row, 9.0, selected, hit == ctx.focus);
    }
    DrawStyledText(cr, TimeOfDayName(i), RectF{row.x + 14.0, row.y, row.w - 28.0, row.h}, 19.0,
                   TextStyle::kBold, kTextPrimary, HAlign::kNear, VAlign::kCenter, true);
  }
  DrawXboxLegendBar(ctx,
                    {{XboxGlyph::kA, "Select", {}},
                     {XboxGlyph::kB, "Close Menu", [this] { tod_menu_ = false; }}},
                    "Time of Day");
}

void SaveEditor::PaintGeneral(DrawContext& ctx) {
  cairo_t* cr = ctx.cr;
  DrawGlassCardHeader(cr, RectF{120.0, 104.0, 1360.0, 46.0}, "SAVE PROFILE & PLAY TIME", 20.0,
                      HAlign::kNear, doc_.recomp_save ? "RECOMP SAVE" : "EXTERNAL FILE");
  DrawGlassPanel(cr, RectF{120.0, 158.0, 1360.0, 608.0}, 14.0);

  double y = 186.0;
  const auto row = [&](const char* title, const std::string& text, const char* badge_text,
                       Color badge_bg) {
    DrawStyledText(cr, title, RectF{160.0, y, 236.0, 52.0}, 23.0, TextStyle::kBold, kTextPrimary,
                   HAlign::kNear, VAlign::kCenter, true);
    const RectF well{410.0, y, 1030.0, 52.0};
    DrawGlassWell(cr, well, 10.0);
    const double badge_w = badge_text ? 128.0 : 0.0;
    DrawSingleLine(cr, text, RectF{well.x + 16.0, well.y, well.w - 32.0 - badge_w, well.h}, 20.0,
                   false, kLightText, true);
    if (badge_text) {
      DrawBadge(cr, RectF{well.x + well.w - badge_w - 12.0, well.y + 12.0, badge_w, 28.0},
                badge_text, badge_bg, kTextPrimary);
    }
    y += 74.0;
  };
  row("Profile", doc_.ProfileName(), nullptr, {});
  row("File", doc_.file.string(), nullptr, {});
  row("Source", doc_.recomp_save ? "The save the recomp uses" : "A file you chose",
      doc_.recomp_save ? "RECOMP" : "EXTERNAL", doc_.recomp_save ? kPlayGreenMid : kPillBlueMid);

  DrawGlassDivider(cr, 160.0, 1440.0, 412.0);
  y = 434.0;

  const std::uint32_t ms = doc_.PlayTimeMs();
  const std::uint32_t hours = ms / 3600000;
  const std::uint32_t minutes = (ms / 60000) % 60;
  const std::uint32_t seconds = (ms / 1000) % 60;
  DrawStyledText(cr, "Play Time", RectF{160.0, y, 236.0, 52.0}, 23.0, TextStyle::kBold,
                 kTextPrimary, HAlign::kNear, VAlign::kCenter, true);
  DrawNumberBox(
      ctx, RectF{410.0, y, 166.0, 52.0}, 2, hours, 1193,
      [this, minutes, seconds](std::uint32_t v) { doc_.SetPlayTimeHms(v, minutes, seconds); });
  DrawStyledText(cr, "h", RectF{584.0, y, 36.0, 52.0}, 22.0, TextStyle::kBold, kTextPrimary,
                 HAlign::kNear, VAlign::kCenter, true);
  DrawNumberBox(
      ctx, RectF{628.0, y, 120.0, 52.0}, 3, minutes, 59,
      [this, hours, seconds](std::uint32_t v) { doc_.SetPlayTimeHms(hours, v, seconds); });
  DrawStyledText(cr, "min", RectF{756.0, y, 58.0, 52.0}, 22.0, TextStyle::kBold, kTextPrimary,
                 HAlign::kNear, VAlign::kCenter, true);
  DrawNumberBox(
      ctx, RectF{822.0, y, 120.0, 52.0}, 4, seconds, 59,
      [this, hours, minutes](std::uint32_t v) { doc_.SetPlayTimeHms(hours, minutes, v); });
  DrawStyledText(cr, "s", RectF{950.0, y, 36.0, 52.0}, 22.0, TextStyle::kBold, kTextPrimary,
                 HAlign::kNear, VAlign::kCenter, true);

  const RectF info_well{160.0, 524.0, 1280.0, 212.0};
  DrawGlassWell(cr, info_well, 12.0);
  DrawStyledText(cr, "SAVE SAFETY & BACKUPS", RectF{184.0, 542.0, 1232.0, 30.0}, 17.0,
                 TextStyle::kBoldItalic, kAccentLabel, HAlign::kNear, VAlign::kCenter, true);
  DrawStyledText(
      cr,
      "Changes stay in the editor until you press SAVE, which writes them over this file. "
      "BACKUP SAVE... copies all your saves, photos and achievements to a folder you choose "
      "first. The launcher also backs up your saves to the save-backup folder every time it "
      "opens.",
      RectF{184.0, 580.0, 1232.0, 138.0}, 19.5, TextStyle::kNormal, kTextSecondary, HAlign::kNear,
      VAlign::kNear, false);
}

void SaveEditor::DrawGuideOverlay(DrawContext& ctx) {
  if (!guide_) return;
  cairo_t* cr = ctx.cr;
  const RectF card{80.0, 36.0, 1440.0, 792.0};
  BeginModalCard(ctx, card, [this] { guide_ = false; });

  DrawGlassCardHeader(cr, RectF{104.0, 56.0, 1140.0, 54.0}, "SAVE EDITOR GUIDE", 24.0,
                      HAlign::kNear, "MOUSE WHEEL OR ARROWS TO SCROLL");
  DrawGlassPill(
      ctx, RectF{1260.0, 56.0, 236.0, 54.0}, "CLOSE", 22.0, [this] { guide_ = false; },
      ButtonStyle::kNormal, false, "", {}, &kGlyphB);

  const RectF scroll_well{104.0, 124.0, 1334.0, 682.0};
  DrawGlassWell(cr, scroll_well, 12.0);

  const RectF view{124.0, 138.0, 1294.0, 654.0};
  const std::vector<GuideLine> lines = BuildGuideLines();
  struct Placed {
    GuideLine line;
    RectF rect;
  };
  std::vector<Placed> placed;
  double y = 0.0;
  for (const GuideLine& line : lines) {
    const bool heading = line.kind == GuideKind::kHeading;
    if (heading && y > 0.0) y += 22.0;
    const double indent = line.kind == GuideKind::kBullet      ? 34.0
                          : line.kind == GuideKind::kSubBullet ? 76.0
                                                               : 0.0;
    const double width = view.w - 28.0 - indent;
    const double h = MeasureWrappedHeight(cr, line.text, heading ? 25.0 : 20.0, heading, width);
    placed.push_back({line, RectF{indent, y, width, h + 4.0}});
    y += h + (heading ? 12.0 : 10.0);
  }
  guide_max_scroll_ = std::max(0.0, y - view.h);
  guide_scroll_ = std::clamp(guide_scroll_, 0.0, guide_max_scroll_);

  const double top = view.y - guide_scroll_;
  cairo_save(cr);
  cairo_rectangle(cr, view.x, view.y, view.w, view.h);
  cairo_clip(cr);
  for (const Placed& p : placed) {
    const RectF r{view.x + p.rect.x, top + p.rect.y, p.rect.w, p.rect.h};
    if (r.y + r.h < view.y || r.y > view.y + view.h) continue;
    switch (p.line.kind) {
      case GuideKind::kHeading:
        DrawStyledText(cr, p.line.text, r, 25.0, TextStyle::kBoldItalic, kAccentLabel,
                       HAlign::kNear, VAlign::kNear, true);
        break;
      case GuideKind::kBullet:
      case GuideKind::kSubBullet: {
        const bool sub = p.line.kind == GuideKind::kSubBullet;
        DrawStyledText(cr, sub ? "-" : "\xE2\x80\xA2", RectF{r.x - 26.0, r.y, 24.0, 28.0}, 20.0,
                       TextStyle::kBold, sub ? kTextSecondary : kStatusOk, HAlign::kNear,
                       VAlign::kNear, false);
        DrawStyledText(cr, p.line.text, RectF{r.x, r.y, r.w, r.h + 4.0}, 20.0, TextStyle::kNormal,
                       sub ? kTextSecondary : kTextPrimary, HAlign::kNear, VAlign::kNear, false);
        break;
      }
      case GuideKind::kText:
        DrawStyledText(cr, p.line.text, r, 20.0, TextStyle::kNormal, kTextPrimary, HAlign::kNear,
                       VAlign::kNear, false);
        break;
    }
  }
  cairo_restore(cr);

  if (guide_max_scroll_ > 0.0) {
    const RectF track{1464.0, 180.0, 12.0, 570.0};
    DrawGlassScrollbar(ctx, track, guide_scroll_, guide_max_scroll_, view.h);
    const RectF up{1448.0, 126.0, 44.0, 44.0};
    const RectF down{1448.0, 760.0, 44.0, 44.0};
    const int up_id = AddHit(ctx, up, [this] { ScrollGuide(-kGuidePageStep); });
    const int down_id = AddHit(ctx, down, [this] { ScrollGuide(kGuidePageStep); });
    for (const auto& [rect, id] : {std::pair{up, up_id}, std::pair{down, down_id}}) {
      const bool active = id == ctx.hover || id == ctx.focus;
      const double cx = rect.x + rect.w * 0.5;
      const double cy = rect.y + rect.h * 0.5;
      const double rad = rect.w * 0.5;
      cairo_arc(cr, cx, cy, rad, 0.0, 2.0 * kPi);
      SetSourceColor(cr, active ? kPillBlueMid : Color{168, 44, 54, 76});
      cairo_fill(cr);
      cairo_arc(cr, cx, cy, rad, 0.0, 2.0 * kPi);
      SetSourceColor(cr, active ? kGlassBorderRim : Color{160, 198, 218, 240});
      cairo_set_line_width(cr, 1.6);
      cairo_stroke(cr);
      if (id == ctx.focus) DrawLocalFocusRing(cr, rect, rad);
    }
    DrawVectorChevron(cr, up.x + up.w * 0.5, up.y + up.h * 0.5, 13.0, kChevronUp, kTextPrimary,
                      2.9);
    DrawVectorChevron(cr, down.x + down.w * 0.5, down.y + down.h * 0.5, 13.0, kChevronDown,
                      kTextPrimary, 2.9);
  }

  DrawXboxLegendBar(ctx,
                    {{XboxGlyph::kB, "Close Guide", [this] { guide_ = false; }},
                     {XboxGlyph::kDpad, "Scroll", {}}},
                    "DOAX2 Save Editor Reference");
}

void SaveEditor::Paint(DrawContext& ctx, GtkWindow* parent, bool game_running,
                       const std::function<void()>& on_leave) {
  cairo_t* cr = ctx.cr;
  number_hit_ = -1;

  auto leave_action = [this, parent, game_running, on_leave] {
    if (RequestClose(parent, "leaving the editor", game_running) && on_leave) on_leave();
  };
  DrawSubPageChrome(ctx, "SAVE EDITOR", leave_action);

  const bool dirty = doc_.IsDirty();
  std::string note = note_;
  bool note_error = note_error_;
  if (dirty && !note_error) note = "Unsaved changes";
  if (note.empty() && doc_.IsOpen() && doc_.recomp_save && game_running) {
    note = "The game is running: close it to save.";
    note_error = true;
  }
  DrawHeaderNoteChip(cr, RectF{586.0, 24.0, 284.0, 56.0}, note, note_error, dirty);

  if (doc_.IsOpen()) {
    const auto tab_style = [](bool selected) {
      return selected ? ButtonStyle::kSelected : ButtonStyle::kUnselected;
    };
    const auto switch_tab = [this](Tab target) {
      CommitNumberEdit();
      tab_ = target;
      tod_menu_ = false;
    };
    DrawGlassPill(ctx, RectF{882.0, 26.0, 134.0, 52.0}, "GIRLS", 18.5,
                  [switch_tab] { switch_tab(Tab::kGirls); }, tab_style(tab_ == Tab::kGirls));
    DrawGlassPill(ctx, RectF{1026.0, 26.0, 192.0, 52.0}, "COLLECTIONS", 18.0,
                  [switch_tab] { switch_tab(Tab::kCollections); },
                  tab_style(tab_ == Tab::kCollections));
    DrawGlassPill(ctx, RectF{1228.0, 26.0, 166.0, 52.0}, "VACATION", 18.5,
                  [switch_tab] { switch_tab(Tab::kVacation); }, tab_style(tab_ == Tab::kVacation));
    DrawGlassPill(ctx, RectF{1404.0, 26.0, 156.0, 52.0}, "GENERAL", 18.5,
                  [switch_tab] { switch_tab(Tab::kGeneral); }, tab_style(tab_ == Tab::kGeneral));

    switch (tab_) {
      case Tab::kGirls:
        PaintGirls(ctx);
        break;
      case Tab::kCollections:
        PaintCollections(ctx);
        break;
      case Tab::kVacation:
        PaintVacation(ctx);
        break;
      case Tab::kGeneral:
        PaintGeneral(ctx);
        break;
    }
  } else {
    DrawGlassCardHeader(cr, RectF{240.0, 224.0, 1120.0, 52.0}, "NO SAVE FILE LOADED", 23.0,
                        HAlign::kCenter);
    DrawGlassPanel(cr, RectF{240.0, 286.0, 1120.0, 280.0}, 14.0);
    DrawGlassWell(cr, RectF{276.0, 322.0, 1048.0, 208.0}, 12.0);
    DrawStyledText(cr, error_.empty() ? "No save is open." : error_,
                   RectF{312.0, 338.0, 976.0, 176.0}, 24.0, TextStyle::kBold, kTextPrimary,
                   HAlign::kCenter, VAlign::kCenter, true);
  }

  DrawGlassPill(ctx, RectF{40.0, 778.0, 220.0, 56.0}, "\xE2\x80\xB9  BACK", 22.0, leave_action,
                ButtonStyle::kNormal, false, "", {}, &kGlyphB);
  DrawGlassPill(
      ctx, RectF{274.0, 778.0, 242.0, 56.0}, "CHOOSE FILE...", 19.0,
      [this, parent, game_running] { ChooseOtherSave(parent, game_running); },
      ButtonStyle::kNormal);
  DrawGlassPill(
      ctx, RectF{530.0, 778.0, 246.0, 56.0}, "BACKUP SAVE...", 19.0,
      [this, parent] { BackupSaveTo(parent); }, ButtonStyle::kNormal);
  if (dirty) {
    DrawGlassPill(
        ctx, RectF{790.0, 778.0, 198.0, 56.0}, "DISCARD", 19.0,
        [this] {
          doc_.Discard();
          number_ = NumberEdit{};
          ClearVacationState();
          SetNote("Changes discarded.");
        },
        ButtonStyle::kDanger);
  }
  DrawGlassPill(ctx, RectF{1002.0, 778.0, 268.0, 56.0}, "INFORMATION", 19.0,
                [this] { ToggleGuide(); }, ButtonStyle::kNormal, false, "", {}, &kGlyphX);
  if (doc_.IsOpen()) {
    DrawGlassPill(
        ctx, RectF{1284.0, 778.0, 276.0, 56.0}, "SAVE", 24.0,
        [this, parent, game_running] { WriteSaveFile(parent, game_running); },
        dirty ? ButtonStyle::kAccent : ButtonStyle::kUnselected, false, "", {},
        dirty ? &kGlyphY : nullptr);
  }

  const bool has_modal_legend =
      guide_ || (picker_ && slot_ >= 0) ||
      (doc_.IsOpen() && tab_ == Tab::kVacation && tod_menu_ && InspectVacation(doc_).active);
  if (!has_modal_legend) {
    std::vector<LegendItem> legend;
    legend.push_back({XboxGlyph::kA, "Select", {}});
    legend.push_back({XboxGlyph::kB, "Back", leave_action});
    if (doc_.IsOpen()) {
      legend.push_back({XboxGlyph::kLB, "Prev Tab", [this] { CycleTab(-1); }});
      legend.push_back({XboxGlyph::kRB, "Next Tab", [this] { CycleTab(+1); }});
    }
    legend.push_back({XboxGlyph::kX, "Guide", [this] { ToggleGuide(); }});
    if (doc_.IsOpen()) {
      legend.push_back({XboxGlyph::kY, "Save",
                        [this, parent, game_running] { TriggerSave(parent, game_running); }});
    }
    std::string right_note = "DOAX2 Save Editor";
    if (doc_.IsOpen()) {
      const std::string prof = doc_.ProfileName();
      right_note = prof.empty() ? doc_.file.filename().string() : ("Profile: " + prof);
      if (dirty) right_note += "  *  Unsaved";
    }
    DrawXboxLegendBar(ctx, legend, right_note);
  }

  DrawVacationDropdownOverlay(ctx);
  DrawItemPickerOverlay(ctx);
  DrawGuideOverlay(ctx);
}

}
