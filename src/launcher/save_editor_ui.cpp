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

void DrawCollectionMark(cairo_t* cr, const RectF& r, int status) {
  const double rad = 13.0;
  const double cx = r.x + r.w * 0.5;
  const double cy = r.y + r.h * 0.5;
  if (status == 3) {
    cairo_arc(cr, cx, cy, rad, 0.0, 2.0 * kPi);
    SetSourceColor(cr, kLime);
    cairo_fill(cr);
    cairo_arc(cr, cx, cy, rad, 0.0, 2.0 * kPi);
    SetSourceColor(cr, kGreen);
    cairo_set_line_width(cr, 2.0);
    cairo_stroke(cr);
  } else if (status == 1 || status == 2) {
    cairo_arc(cr, cx, cy, rad, 0.0, 2.0 * kPi);
    SetSourceColor(cr, Color{255, 255, 210, 90});
    cairo_set_line_width(cr, 3.0);
    cairo_stroke(cr);
  } else {
    cairo_arc(cr, cx, cy, rad, 0.0, 2.0 * kPi);
    SetSourceColor(cr, Color{110, 205, 228, 250});
    cairo_set_line_width(cr, 2.0);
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

const char* PresetVenueTag(MinigamePreset preset) {
  switch (preset) {
    case MinigamePreset::kTugOfWar:
    case MinigamePreset::kButtBattle:
    case MinigamePreset::kPoolHopping:
      return "Pool";
    case MinigamePreset::kWaterSlide:
      return "Brilliant Jungle";
    case MinigamePreset::kBeachFlags:
    case MinigamePreset::kBeachVolleyball:
      return "Niki Beach";
    case MinigamePreset::kMarineRace:
      return "Niki Marina";
    case MinigamePreset::kCasino:
      return "Night Hotel -> Casino";
  }
  return "";
}

void DrawTicketCheckboxRow(DrawContext& ctx, const RectF& r, const char* title, const char* venue,
                           bool checked, std::function<void()> on_toggle) {
  cairo_t* cr = ctx.cr;
  const int hit = AddHit(ctx, r, std::move(on_toggle));
  const bool hover = hit == ctx.hover;

  RoundedRectPath(cr, r, 16.0);
  Color bg = checked ? Color{190, 18, 86, 160} : Color{180, 6, 30, 74};
  if (hover) bg = Lighter(bg, 0.16);
  SetSourceColor(cr, bg);
  cairo_fill(cr);

  RoundedRectPath(cr, r, 16.0);
  SetSourceColor(cr, hover ? WithAlpha(kWhite, 240)
                           : (checked ? Color{185, 130, 215, 255} : Color{105, 160, 210, 255}));
  cairo_set_line_width(cr, hover ? 2.5 : 1.75);
  cairo_stroke(cr);

  const RectF box{r.x + 18.0, r.y + (r.h - 32.0) * 0.5, 32.0, 32.0};
  RoundedRectPath(cr, box, 8.0);
  if (checked) {
    SetVerticalGradient(cr, box.y, box.y + box.h, kLime, kGreen);
    cairo_fill(cr);
    RoundedRectPath(cr, box, 8.0);
    SetSourceColor(cr, WithAlpha(kWhite, 230));
    cairo_set_line_width(cr, 2.0);
    cairo_stroke(cr);

    cairo_save(cr);
    SetSourceColor(cr, kNavy);
    cairo_set_line_width(cr, 4.0);
    cairo_set_line_cap(cr, CAIRO_LINE_CAP_ROUND);
    cairo_set_line_join(cr, CAIRO_LINE_JOIN_ROUND);
    cairo_move_to(cr, box.x + 7.5, box.y + 16.5);
    cairo_line_to(cr, box.x + 13.5, box.y + 23.0);
    cairo_line_to(cr, box.x + 25.0, box.y + 9.5);
    cairo_stroke(cr);
    cairo_restore(cr);
  } else {
    SetSourceColor(cr, Color{230, 8, 36, 84});
    cairo_fill(cr);
    RoundedRectPath(cr, box, 8.0);
    SetSourceColor(cr, Color{180, 205, 228, 250});
    cairo_set_line_width(cr, 2.2);
    cairo_stroke(cr);
  }

  DrawText(cr, title, RectF{r.x + 66.0, r.y, 200.0, r.h}, 21.0, true, kWhite, HAlign::kNear);
  DrawText(cr, venue, RectF{r.x + 270.0, r.y, 174.0, r.h}, 16.0, false, kSoftText, HAlign::kFar,
           VAlign::kCenter, false);
  DrawText(cr, checked ? "UNLOCKED" : "LOCKED", RectF{r.x + 454.0, r.y, 108.0, r.h}, 16.0, true,
           checked ? kLime : kSoftText, HAlign::kFar, VAlign::kCenter, false);
}

void DrawDisabledPill(cairo_t* cr, const RectF& r, const std::string& label, double text_size) {
  RoundedRectPath(cr, r, r.h * 0.5);
  SetVerticalGradient(cr, r.y, r.y + r.h, Color{165, 20, 46, 88}, Color{165, 8, 28, 66});
  cairo_fill(cr);

  RoundedRectPath(cr, r, r.h * 0.5);
  SetSourceColor(cr, WithAlpha(kWhite, 75));
  cairo_set_line_width(cr, 2.0);
  cairo_stroke(cr);

  DrawText(cr, label, RectF{r.x + 16.0, r.y, r.w - 32.0, r.h}, text_size, true,
           Color{165, 195, 215, 240}, HAlign::kCenter, VAlign::kCenter, false);
}

void DrawDropdownSelector(DrawContext& ctx, const RectF& r, const std::string& value,
                          std::function<void(int)> step, std::function<void()> open_menu,
                          bool menu_open) {
  cairo_t* cr = ctx.cr;
  RoundedRectPath(cr, r, r.h * 0.5);
  SetVerticalGradient(cr, r.y, r.y + r.h, menu_open ? kAqua : kOcean,
                      menu_open ? kOcean : kDeepBlue);
  cairo_fill(cr);

  const double arrow = r.h * 1.05;
  const RectF left{r.x, r.y, arrow, r.h};
  const RectF right{r.x + r.w - arrow, r.y, arrow, r.h};
  const RectF middle{r.x + arrow, r.y, r.w - 2.0 * arrow, r.h};
  const int left_id = AddHit(ctx, left, [step] { step(-1); });
  const int middle_id = AddHit(ctx, middle, std::move(open_menu));
  const int right_id = AddHit(ctx, right, [step] { step(+1); });

  RoundedRectPath(cr, r, r.h * 0.5);
  const bool highlight = menu_open || middle_id == ctx.hover;
  SetSourceColor(cr, WithAlpha(kWhite, highlight ? 255 : 190));
  cairo_set_line_width(cr, highlight ? 3.0 : 2.5);
  cairo_stroke(cr);

  for (const auto& [rect, id] : {std::pair{left, left_id}, std::pair{right, right_id}}) {
    if (id == ctx.hover) {
      const double rad = std::min(rect.w, rect.h) * 0.5 - 7.0;
      if (rad > 1.0) {
        cairo_arc(cr, rect.x + rect.w * 0.5, rect.y + rect.h * 0.5, rad, 0.0, 2.0 * kPi);
        SetSourceColor(cr, Color{70, 255, 255, 255});
        cairo_fill(cr);
      }
    }
  }
  DrawText(cr, "\xE2\x80\xB9", left, 40.0, true, kWhite);
  DrawText(cr, "\xE2\x80\xBA", right, 40.0, true, kWhite);
  const std::string display = value + (menu_open ? "  \xE2\x96\xB4" : "  \xE2\x96\xBE");
  DrawText(cr, display, middle, 21.0, true, middle_id == ctx.hover ? Lighter(kLime, 0.3) : kWhite);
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
  preset_menu_ = false;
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
  preset_menu_ = false;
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
    } else if (tod_menu_ || preset_menu_) {
      tod_menu_ = false;
      preset_menu_ = false;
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

  RoundedRectPath(cr, r, 14.0);
  SetSourceColor(cr, editing ? Color{250, 255, 255, 255} : Color{235, 8, 36, 84});
  cairo_fill(cr);
  RoundedRectPath(cr, r, 14.0);
  SetSourceColor(cr, editing ? kLime : WithAlpha(kWhite, id == ctx.hover ? 255 : 170));
  cairo_set_line_width(cr, editing ? 3.5 : 2.0);
  cairo_stroke(cr);

  const std::string text =
      editing ? (number_.fresh ? "[" + number_.text + "]" : number_.text + "|")
              : std::to_string(value);
  DrawText(cr, text, RectF{r.x + 14.0, r.y, r.w - 28.0, r.h}, 24.0, true, editing ? kNavy : kWhite,
           HAlign::kFar, VAlign::kCenter, !editing);
}

void SaveEditor::PaintSlotDetails(DrawContext& ctx, const RectF& area) {
  cairo_t* cr = ctx.cr;
  const int girl = girl_;
  const int slot = slot_;
  if (slot < 0) {
    DrawText(cr, "Click a slot to change its item.", area, 22.0, false, kSoftText, HAlign::kCenter,
             VAlign::kCenter, false);
    return;
  }
  const std::size_t at = SlotOffset(girl, slot);
  const std::uint16_t id = doc_.U16(at);
  double y = area.y;
  DrawText(cr, "SLOT " + std::to_string(slot + 1), RectF{area.x, y, area.w, 34.0}, 22.0, true,
           kAccentLabel, HAlign::kNear);
  y += 36.0;
  DrawText(cr, ItemName(id), RectF{area.x, y, area.w, 64.0}, 25.0, true, kWhite, HAlign::kNear,
           VAlign::kNear);
  y += 70.0;
  if (id != 0xFFFF && id >= kSaveItemCount) {
    DrawText(cr, "The game uses this entry itself. It is kept as it is.",
             RectF{area.x, y, area.w, 60.0}, 20.0, false, kSoftText, HAlign::kNear, VAlign::kNear,
             false);
    return;
  }
  DrawButton(ctx, RectF{area.x, y, 215.0, 50.0}, id == 0xFFFF ? "ADD ITEM" : "CHANGE ITEM", 20.0,
             [this] {
               const std::uint16_t current = doc_.U16(SlotOffset(girl_, slot_));
               picker_ = true;
               picker_category_ = std::max(0, ItemCategory(current));
               picker_page_ = 0;
             });
  if (id != 0xFFFF) {
    DrawButton(ctx, RectF{area.x + 235.0, y, 215.0, 50.0}, "REMOVE", 20.0,
               [this, girl, slot] { doc_.ClearSlot(girl, slot); });
  }
  y += 70.0;
  if (id == 0xFFFF) return;
  if (slot >= kInventorySlots) {
    DrawText(cr, "Slots 49-51 do not show in game. Use REPAIR to move this item into slots 1-48.",
             RectF{area.x, y, area.w, 60.0}, 19.0, true, kErrorText, HAlign::kNear, VAlign::kNear,
             false);
    return;
  }
  const std::uint8_t state = doc_.U8(at + 4);
  const int category = ItemCategory(id);
  const auto label = [&](const char* text) {
    DrawText(cr, text, RectF{area.x, y, 150.0, 50.0}, 21.0, true, kWhite, HAlign::kNear);
  };
  label("State");
  DrawSelector(
      ctx, RectF{area.x + 150.0, y, area.w - 150.0, 50.0}, StateName(state),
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
  y += 62.0;
  if (state >= 10 && state <= 19) {
    label("From");
    DrawSelector(
        ctx, RectF{area.x + 150.0, y, area.w - 150.0, 50.0}, kGiverNames[state - 10],
        [this, at, state](int d) {
          doc_.SetU8(at + 4, static_cast<std::uint8_t>(10 + (state - 10 + d + 10) % 10));
        },
        false);
    y += 62.0;
  }
  const std::uint16_t wrapping = doc_.U16(at + 6);
  label("Wrapping");
  const std::string wrap_name =
      wrapping == 0 ? std::string("None")
      : (wrapping >= kWrappingFirst && wrapping <= kWrappingLast)
          ? ("Paper " + std::to_string(wrapping - kWrappingFirst + 1))
          : ("Other (" + std::to_string(wrapping) + ")");
  DrawSelector(
      ctx, RectF{area.x + 150.0, y, area.w - 150.0, 50.0}, wrap_name,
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
  y += 62.0;
  label("Amount");
  DrawNumberBox(ctx, RectF{area.x + 150.0, y, 180.0, 50.0}, 100, doc_.U16(at + 2), 65535,
                [this, at](std::uint32_t v) { doc_.SetU16(at + 2, static_cast<std::uint16_t>(v)); });
  DrawText(cr, "Used by a few items (camera, film).",
           RectF{area.x + 340.0, y, area.w - 340.0, 50.0}, 17.0, false, kSoftText, HAlign::kNear,
           VAlign::kCenter, false);
}

void SaveEditor::PaintGirls(DrawContext& ctx) {
  cairo_t* cr = ctx.cr;
  const int girl = girl_;
  DrawPanel(cr, RectF{40.0, 130.0, 520.0, 660.0});
  DrawSelector(
      ctx, RectF{70.0, 152.0, 460.0, 62.0}, kGirlNames[girl],
      [this](int d) {
        girl_ = (girl_ + d + kGirlCount) % kGirlCount;
        slot_ = -1;
      },
      false);
  const std::uint32_t money = doc_.Money(girl);
  DrawText(cr, "Money", RectF{70.0, 236.0, 180.0, 56.0}, 26.0, true, kWhite, HAlign::kNear);
  DrawNumberBox(ctx, RectF{270.0, 236.0, 260.0, 56.0}, 1, money, kMoneyMax,
                [this, girl](std::uint32_t v) { doc_.SetMoney(girl, v); });
  if (money >= 99999999) {
    DrawText(cr, "99,999,999 can crash the game: lower it.", RectF{70.0, 294.0, 460.0, 30.0}, 18.0,
             true, kErrorText, HAlign::kNear);
  } else {
    DrawText(cr, "Up to 9,999,999 when you type a new amount.", RectF{70.0, 294.0, 460.0, 30.0},
             17.0, false, kSoftText, HAlign::kNear, VAlign::kCenter, false);
  }
  SetSourceColor(cr, Color{90, 160, 210, 255});
  cairo_set_line_width(cr, 1.5);
  cairo_move_to(cr, 70.0, 334.0);
  cairo_line_to(cr, 530.0, 334.0);
  cairo_stroke(cr);
  PaintSlotDetails(ctx, RectF{70.0, 350.0, 460.0, 430.0});

  DrawPanel(cr, RectF{580.0, 130.0, 980.0, 660.0});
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
  DrawText(cr, std::string(kGirlNames[girl]) + "'s inventory", RectF{610.0, 140.0, 330.0, 40.0},
           24.0, true, kWhite, HAlign::kNear);
  if (doc_.InventoryNeedsRepair(girl)) {
    DrawButton(ctx, RectF{610.0, 178.0, 150.0, 32.0}, "REPAIR", 16.0, [this, girl] {
      const int left = doc_.RepairInventory(girl);
      if (left > 0) {
        SetNote(std::to_string(left) + (left == 1 ? " item does" : " items do") +
                    " not fit in slots 1-48. Remove items, then REPAIR again.",
                true);
      } else {
        SetNote("Inventory repaired.");
      }
    });
    DrawText(cr, "Needs repair", RectF{770.0, 176.0, 170.0, 34.0}, 16.0, true, kErrorText,
             HAlign::kNear, VAlign::kCenter, false);
  } else {
    DrawText(cr, std::to_string(free_count) + " of 48 slots free", RectF{610.0, 176.0, 330.0, 30.0},
             17.0, false, kSoftText, HAlign::kNear, VAlign::kCenter, false);
  }
  static constexpr const char* kTabNames[3] = {"SWIMSUITS", "ACCESSORIES", "ITEMS"};
  for (int i = 0; i < 3; ++i) {
    DrawButton(ctx, RectF{950.0 + 198.0 * static_cast<double>(i), 146.0, 190.0, 50.0},
               std::string(kTabNames[i]) + " (" + std::to_string(listed[i].size()) + ")", 16.0,
               [this, i] { inventory_tab_ = i; },
               inventory_tab_ == i ? ButtonStyle::kSelected : ButtonStyle::kUnselected);
  }
  const int tab = inventory_tab_;
  std::vector<int> rows = listed[tab];
  rows.push_back(-1);
  for (std::size_t index = 0; index < rows.size() && index < 3 * 17; ++index) {
    const int slot = rows[index];
    const int column = static_cast<int>(index) / 17;
    const int row = static_cast<int>(index) % 17;
    const RectF r{600.0 + 316.0 * static_cast<double>(column),
                  214.0 + 33.0 * static_cast<double>(row), 306.0, 31.0};
    if (slot < 0) {
      static constexpr const char* kAddNames[3] = {"+ ADD SWIMSUIT", "+ ADD ACCESSORY",
                                                   "+ ADD ITEM"};
      if (free_slot < 0) {
        DrawText(cr, "Inventory full", RectF{r.x + 46.0, r.y, r.w - 50.0, r.h}, 17.0, true,
                 Color{160, 205, 228, 250}, HAlign::kNear, VAlign::kCenter, false);
        break;
      }
      const int hit = AddHit(ctx, r, [this, free_slot, tab] {
        slot_ = free_slot;
        picker_ = true;
        picker_category_ = tab;
        picker_page_ = 0;
      });
      if (hit == ctx.hover) {
        RoundedRectPath(cr, r, 10.0);
        SetSourceColor(cr, Color{90, 255, 255, 255});
        cairo_fill(cr);
      }
      DrawText(cr, kAddNames[tab], RectF{r.x + 46.0, r.y, r.w - 50.0, r.h}, 17.0, true, kLime,
               HAlign::kNear, VAlign::kCenter, false);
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
    if (selected || hit == ctx.hover) {
      RoundedRectPath(cr, r, 10.0);
      SetSourceColor(cr, selected ? Color{200, 40, 140, 210} : Color{90, 255, 255, 255});
      cairo_fill(cr);
    }
    const char* tag = slot >= kInventorySlots        ? "hidden"
                      : (state >= 2 && state <= 4)   ? "worn"
                      : (state >= 10 && state <= 19) ? "gift"
                                                     : "";
    DrawText(cr, std::to_string(slot + 1), RectF{r.x + 4.0, r.y, 34.0, r.h}, 16.0, true,
             kAccentLabel, HAlign::kFar, VAlign::kCenter, false);
    const double tag_w = *tag ? (slot >= kInventorySlots ? 60.0 : 46.0) : 0.0;
    DrawSingleLine(cr, ItemName(id), RectF{r.x + 46.0, r.y, r.w - 50.0 - tag_w, r.h}, 17.0,
                   id != 0xFFFF, id == 0xFFFF ? Color{160, 205, 228, 250} : kWhite);
    if (*tag) {
      DrawText(cr, tag, RectF{r.x + r.w - tag_w - 4.0, r.y, tag_w, r.h}, 14.0, true,
               Color{255, 255, 210, 90}, HAlign::kFar, VAlign::kCenter, false);
    }
  }
}

void SaveEditor::DrawItemPickerOverlay(DrawContext& ctx) {
  if (!picker_ || slot_ < 0) return;
  const RectF card{80.0, 70.0, 1440.0, 760.0};
  BeginModalCard(ctx, card, [this] { picker_ = false; });

  DrawText(ctx.cr, "Choose an item for slot " + std::to_string(slot_ + 1),
           RectF{130.0, 92.0, 700.0, 56.0}, 32.0, true, kWhite, HAlign::kNear);
  static constexpr const char* kTabs[3] = {"SWIMSUITS", "ACCESSORIES", "ITEMS"};
  for (int i = 0; i < 3; ++i) {
    DrawButton(ctx, RectF{840.0 + 220.0 * static_cast<double>(i), 92.0, 205.0, 56.0}, kTabs[i],
               21.0,
               [this, i] {
                 picker_category_ = i;
                 picker_page_ = 0;
               },
               picker_category_ == i ? ButtonStyle::kSelected : ButtonStyle::kUnselected);
  }
  const auto ids = PickerItems(picker_category_);
  constexpr int kColumns = 3;
  constexpr int kRows = 14;
  constexpr int kPerPage = kColumns * kRows;
  const int pages = (static_cast<int>(ids.size()) + kPerPage - 1) / kPerPage;
  picker_page_ = std::clamp(picker_page_, 0, pages - 1);
  const std::uint16_t current = doc_.U16(SlotOffset(girl_, slot_));
  for (int i = 0; i < kPerPage; ++i) {
    const std::size_t index = static_cast<std::size_t>(picker_page_ * kPerPage + i);
    if (index >= ids.size()) break;
    const std::uint16_t id = ids[index];
    const RectF r{120.0 + 455.0 * static_cast<double>(i / kRows),
                  166.0 + 38.0 * static_cast<double>(i % kRows), 445.0, 34.0};
    const int hit = AddHit(ctx, r, [this, id] {
      doc_.SetSlotItem(girl_, slot_, id);
      picker_ = false;
      inventory_tab_ = std::max(0, ItemCategory(id));
    });
    if (hit == ctx.hover || id == current) {
      RoundedRectPath(ctx.cr, r, 10.0);
      SetSourceColor(ctx.cr, id == current ? Color{200, 40, 140, 210} : Color{90, 255, 255, 255});
      cairo_fill(ctx.cr);
    }
    DrawSingleLine(ctx.cr, kSaveItemNames[id], RectF{r.x + 12.0, r.y, r.w - 16.0, r.h}, 18.0, true,
                   kWhite);
  }
  DrawSelector(
      ctx, RectF{560.0, 714.0, 480.0, 62.0},
      "Page " + std::to_string(picker_page_ + 1) + " of " + std::to_string(pages),
      [this, pages](int d) { picker_page_ = (picker_page_ + d + pages) % pages; }, false);
  DrawButton(ctx, RectF{1180.0, 714.0, 280.0, 62.0}, "CANCEL", 26.0, [this] { picker_ = false; });
}

void SaveEditor::PaintCollections(DrawContext& ctx) {
  cairo_t* cr = ctx.cr;
  DrawPanel(cr, RectF{40.0, 130.0, 1520.0, 660.0});
  static constexpr const char* kTabs[3] = {"SWIMSUITS", "ACCESSORIES", "ITEMS"};
  for (int i = 0; i < 3; ++i) {
    DrawButton(ctx, RectF{70.0 + 220.0 * static_cast<double>(i), 148.0, 205.0, 52.0}, kTabs[i],
               21.0,
               [this, i] {
                 category_ = i;
                 page_ = 0;
               },
               category_ == i ? ButtonStyle::kSelected : ButtonStyle::kUnselected);
  }
  const auto ids = CollectionIds(category_);
  DrawButton(ctx, RectF{1060.0, 148.0, 230.0, 52.0}, "UNLOCK ALL", 21.0, [this, ids] {
    for (std::uint16_t id : ids) {
      for (int girl = 0; girl < kGirlCount; ++girl) doc_.SetCollectionStatus(id, girl, 3);
    }
  });
  DrawButton(ctx, RectF{1310.0, 148.0, 220.0, 52.0}, "LOCK ALL", 21.0, [this, ids] {
    for (std::uint16_t id : ids) {
      for (int girl = 0; girl < kGirlCount; ++girl) doc_.SetCollectionStatus(id, girl, 0);
    }
  });

  constexpr int kRows = 13;
  const int pages = (static_cast<int>(ids.size()) + kRows - 1) / kRows;
  page_ = std::clamp(page_, 0, pages - 1);
  const double name_x = 70.0;
  const double first_x = 590.0;
  const double column_w = 104.0;
  const double header_y = 214.0;
  const double row_y = 262.0;
  const double row_h = 37.0;

  for (int girl = 0; girl < kGirlCount; ++girl) {
    const RectF r{first_x + column_w * static_cast<double>(girl), header_y, column_w - 6.0, 42.0};
    const int hit = AddHit(ctx, r, [this, ids, girl] {
      bool all = true;
      for (std::uint16_t id : ids) all = all && doc_.CollectionStatus(id, girl) == 3;
      for (std::uint16_t id : ids) doc_.SetCollectionStatus(id, girl, all ? 0 : 3);
    });
    if (hit == ctx.hover) {
      RoundedRectPath(cr, r, 10.0);
      SetSourceColor(cr, Color{90, 255, 255, 255});
      cairo_fill(cr);
    }
    DrawText(cr, kGirlNames[girl], r, 18.0, true, kWhite);
  }
  for (int row = 0; row < kRows; ++row) {
    const std::size_t index = static_cast<std::size_t>(page_ * kRows + row);
    if (index >= ids.size()) break;
    const std::uint16_t id = ids[index];
    const double y = row_y + row_h * static_cast<double>(row);
    if (row % 2 == 0) {
      SetSourceColor(cr, Color{40, 160, 210, 255});
      cairo_rectangle(cr, name_x - 10.0, y, first_x + column_w * kGirlCount - name_x, row_h);
      cairo_fill(cr);
    }
    DrawSingleLine(cr, kSaveItemNames[id], RectF{name_x, y, first_x - name_x - 10.0, row_h}, 18.0,
                   true, kWhite);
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
      if (hit == ctx.hover) {
        SetSourceColor(cr, Color{70, 255, 255, 255});
        cairo_rectangle(cr, cell.x, cell.y, cell.w, cell.h);
        cairo_fill(cr);
      }
      DrawCollectionMark(cr, cell, status);
    }
  }
  DrawSelector(
      ctx, RectF{70.0, 746.0, 420.0, 50.0},
      "Page " + std::to_string(page_ + 1) + " of " + std::to_string(pages),
      [this, pages](int d) { page_ = (page_ + d + pages) % pages; }, false);
  const double lx = 560.0;
  const double ly = 746.0;
  DrawCollectionMark(cr, RectF{lx, ly, 40.0, 50.0}, 0);
  DrawText(cr, "Locked", RectF{lx + 42.0, ly, 120.0, 50.0}, 18.0, true, kWhite, HAlign::kNear);
  DrawCollectionMark(cr, RectF{lx + 150.0, ly, 40.0, 50.0}, 1);
  DrawText(cr, "Known (empty star)", RectF{lx + 192.0, ly, 230.0, 50.0}, 18.0, true, kWhite,
           HAlign::kNear);
  DrawCollectionMark(cr, RectF{lx + 420.0, ly, 40.0, 50.0}, 3);
  DrawText(cr, "Unlocked", RectF{lx + 462.0, ly, 140.0, 50.0}, 18.0, true, kWhite, HAlign::kNear);
  DrawText(cr,
           "Click a mark to change it, right-click to go back. Click a name to set her whole column.",
           RectF{lx + 600.0, ly, 1530.0 - lx - 600.0, 50.0}, 16.0, false, kSoftText, HAlign::kNear,
           VAlign::kCenter, false);
}

void SaveEditor::PaintVacation(DrawContext& ctx) {
  cairo_t* cr = ctx.cr;
  const VacationState state = InspectVacation(doc_);
  const int girl = girl_;

  DrawPanel(cr, RectF{40.0, 130.0, 640.0, 660.0});
  DrawText(cr, "MINIGAME TICKETS", RectF{70.0, 148.0, 320.0, 36.0}, 23.0, true, kAccentLabel,
           HAlign::kNear);
  if (state.active && state.player_girl == girl) {
    DrawText(cr, "ACTIVE VACATION GIRL", RectF{396.0, 148.0, 254.0, 36.0}, 16.0, true, kLime,
             HAlign::kFar);
  }
  DrawSelector(
      ctx, RectF{70.0, 194.0, 580.0, 58.0}, kGirlNames[girl],
      [this](int d) {
        girl_ = (girl_ + d + kGirlCount) % kGirlCount;
        slot_ = -1;
        tod_menu_ = false;
        preset_menu_ = false;
      },
      false);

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
  DrawText(cr,
           std::string(kGirlNames[girl]) + ": " + std::to_string(girl_ticket_count) +
               " of 4 tickets unlocked",
           RectF{70.0, 258.0, 340.0, 28.0}, 16.5, false, kSoftText, HAlign::kNear, VAlign::kCenter,
           false);
  DrawText(cr, "Money: " + FormatMoney(doc_.Money(girl)), RectF{410.0, 258.0, 240.0, 28.0}, 16.5,
           true, kLightText, HAlign::kFar, VAlign::kCenter, false);

  for (int i = 0; i < 4; ++i) {
    const auto& def = kTicketRows[i];
    const bool checked = doc_.HasMinigameTicket(girl, def.bit);
    const RectF row_rect{70.0, 294.0 + 74.0 * static_cast<double>(i), 580.0, 64.0};
    DrawTicketCheckboxRow(ctx, row_rect, def.title, def.venue, checked,
                          [this, girl, def, checked] {
                            tod_menu_ = false;
                            preset_menu_ = false;
                            doc_.SetMinigameTicketBit(girl, def.bit, !checked);
                            SetVacationFeedback(
                                std::string(!checked ? "Enabled " : "Disabled ") + def.title +
                                    " ticket for " + kGirlNames[girl] + ".",
                                false);
                          });
  }

  DrawText(cr,
           "Toggling tickets updates only minigame bits and preserves swimsuit completion flags.",
           RectF{70.0, 590.0, 580.0, 48.0}, 16.0, false, kSoftText, HAlign::kNear, VAlign::kCenter,
           false);

  DrawButton(ctx, RectF{70.0, 648.0, 580.0, 60.0}, "UNLOCK ALL TICKETS (ALL GIRLS)", 21.0, [this] {
    tod_menu_ = false;
    preset_menu_ = false;
    UnlockAllMinigameTickets(doc_);
    SetVacationFeedback("Unlocked all 4 minigame tickets for all 9 girls.", false);
  });

  int total_tickets = 0;
  for (int g = 0; g < kGirlCount; ++g) {
    for (const auto& def : kTicketRows) {
      if (doc_.HasMinigameTicket(g, def.bit)) ++total_tickets;
    }
  }
  DrawText(cr,
           "All girls: " + std::to_string(total_tickets) + " of " + std::to_string(kGirlCount * 4) +
               " minigame tickets unlocked",
           RectF{70.0, 720.0, 580.0, 36.0}, 17.0, false, kLightText, HAlign::kCenter,
           VAlign::kCenter, false);

  DrawPanel(cr, RectF{700.0, 130.0, 860.0, 660.0});
  DrawText(cr, "VACATION DAY & TIME OF DAY", RectF{730.0, 148.0, 540.0, 36.0}, 23.0, true,
           kAccentLabel, HAlign::kNear);

  const RectF badge{1290.0, 148.0, 240.0, 36.0};
  RoundedRectPath(cr, badge, badge.h * 0.5);
  SetSourceColor(cr, state.active ? kGreen : Color{215, 150, 20, 60});
  cairo_fill(cr);
  RoundedRectPath(cr, badge, badge.h * 0.5);
  SetSourceColor(cr, WithAlpha(kWhite, 200));
  cairo_set_line_width(cr, 2.0);
  cairo_stroke(cr);
  DrawText(cr, state.active ? "ACTIVE VACATION" : "NO ACTIVE VACATION", badge,
           state.active ? 16.0 : 15.0, true, state.active ? kNavy : kWhite, HAlign::kCenter,
           VAlign::kCenter, !state.active);

  const RectF status_card{730.0, 196.0, 800.0, 68.0};
  RoundedRectPath(cr, status_card, 16.0);
  SetSourceColor(cr, Color{175, 6, 28, 68});
  cairo_fill(cr);
  RoundedRectPath(cr, status_card, 16.0);
  SetSourceColor(cr, Color{110, 160, 210, 255});
  cairo_set_line_width(cr, 1.5);
  cairo_stroke(cr);

  if (state.active) {
    DrawText(cr, "ACTIVE GIRL", RectF{752.0, 202.0, 240.0, 22.0}, 14.0, true, kAccentLabel,
             HAlign::kNear, VAlign::kCenter, false);
    DrawText(cr, kGirlNames[state.player_girl], RectF{752.0, 224.0, 240.0, 34.0}, 22.0, true,
             kWhite, HAlign::kNear);

    DrawText(cr, "PARTNER", RectF{1004.0, 202.0, 240.0, 22.0}, 14.0, true, kAccentLabel,
             HAlign::kNear, VAlign::kCenter, false);
    DrawText(cr, state.partner_girl >= 0 ? kGirlNames[state.partner_girl] : "None",
             RectF{1004.0, 224.0, 240.0, 34.0}, 22.0, true,
             state.partner_girl >= 0 ? kWhite : kSoftText, HAlign::kNear);

    DrawText(cr, "ACTIVE GIRL MONEY", RectF{1256.0, 202.0, 252.0, 22.0}, 14.0, true, kAccentLabel,
             HAlign::kNear, VAlign::kCenter, false);
    DrawText(cr, FormatMoney(doc_.Money(state.player_girl)), RectF{1256.0, 224.0, 252.0, 34.0},
             22.0, true, kLime, HAlign::kNear);
  } else {
    DrawText(cr, "No active vacation in this save. Start a vacation in-game and save once.",
             RectF{752.0, 196.0, 756.0, 68.0}, 19.0, true, kErrorText, HAlign::kCenter,
             VAlign::kCenter, false);
  }

  const Color control_label_color = state.active ? kWhite : Color{160, 205, 228, 250};
  DrawText(cr, "Day (1-14)", RectF{730.0, 280.0, 118.0, 58.0}, 20.0, true, control_label_color,
           HAlign::kNear);
  const RectF day_rect{852.0, 280.0, 238.0, 58.0};
  if (state.active) {
    DrawSelector(
        ctx, day_rect, "Day " + std::to_string(state.day),
        [this, state](int d) {
          tod_menu_ = false;
          preset_menu_ = false;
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
    DrawDisabledPill(cr, day_rect, "Day --", 21.0);
  }

  DrawText(cr, "Time of Day", RectF{1112.0, 280.0, 138.0, 58.0}, 20.0, true, control_label_color,
           HAlign::kNear);
  const RectF tod_rect{1254.0, 280.0, 276.0, 58.0};
  if (state.active) {
    DrawDropdownSelector(
        ctx, tod_rect, TimeOfDayName(state.time_of_day),
        [this, state](int d) {
          tod_menu_ = false;
          preset_menu_ = false;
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
        [this] {
          preset_menu_ = false;
          tod_menu_ = !tod_menu_;
        },
        tod_menu_);
  } else {
    DrawDisabledPill(cr, tod_rect, "Unavailable", 20.0);
  }

  DrawText(cr,
           "Syncs the vacation clock and clears passed Day 1 intro events. Selecting Night "
           "ensures a hotel is assigned.",
           RectF{730.0, 348.0, 800.0, 44.0}, 16.0, false, kSoftText, HAlign::kNear, VAlign::kCenter,
           false);

  SetSourceColor(cr, Color{90, 160, 210, 255});
  cairo_set_line_width(cr, 1.5);
  cairo_move_to(cr, 730.0, 406.0);
  cairo_line_to(cr, 1530.0, 406.0);
  cairo_stroke(cr);

  DrawText(cr, "FORCE MINIGAME AVAILABLE", RectF{730.0, 422.0, 800.0, 36.0}, 23.0, true,
           kAccentLabel, HAlign::kNear);
  DrawText(cr,
           "Sets Day (2-13), Time, Tickets, Partners and Locations so the chosen minigame is "
           "offered immediately.",
           RectF{730.0, 460.0, 800.0, 44.0}, 16.5, false, kSoftText, HAlign::kNear, VAlign::kCenter,
           false);

  const RectF preset_rect{730.0, 514.0, 584.0, 60.0};
  const RectF apply_rect{1332.0, 514.0, 198.0, 60.0};
  if (state.active) {
    DrawDropdownSelector(
        ctx, preset_rect, PresetOptionLabel(minigame_preset_),
        [this](int d) {
          tod_menu_ = false;
          preset_menu_ = false;
          const int cur = static_cast<int>(minigame_preset_);
          const int next = (cur + d + kMinigamePresetCount) % kMinigamePresetCount;
          minigame_preset_ = static_cast<MinigamePreset>(next);
        },
        [this] {
          tod_menu_ = false;
          preset_menu_ = !preset_menu_;
        },
        preset_menu_);
    DrawButton(
        ctx, apply_rect, "APPLY", 24.0,
        [this] {
          tod_menu_ = false;
          preset_menu_ = false;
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
    DrawDisabledPill(cr, preset_rect, PresetOptionLabel(minigame_preset_), 21.0);
    DrawDisabledPill(cr, apply_rect, "APPLY", 24.0);
  }

  DrawText(cr,
           "After Continue Vacation: " + std::string(MinigamePresetLocationHint(minigame_preset_)),
           RectF{730.0, 584.0, 800.0, 34.0}, 18.0, true,
           state.active ? kLightText : Color{150, 205, 228, 250}, HAlign::kNear, VAlign::kCenter,
           false);

  const RectF feedback_card{730.0, 628.0, 800.0, 134.0};
  RoundedRectPath(cr, feedback_card, 16.0);
  if (!vacation_feedback_.empty()) {
    SetSourceColor(cr, vacation_feedback_error_ ? Color{195, 115, 22, 52}
                                                : Color{185, 16, 74, 126});
    cairo_fill(cr);
    RoundedRectPath(cr, feedback_card, 16.0);
    SetSourceColor(cr, vacation_feedback_error_ ? kErrorText : kLime);
    cairo_set_line_width(cr, 2.0);
    cairo_stroke(cr);

    const char* header = vacation_feedback_error_
                             ? "ACTION BLOCKED"
                             : (doc_.IsDirty() ? "UNSAVED CHANGES (PRESS SAVE TO WRITE TO DISK)"
                                               : (vacation_feedback_saved_
                                                      ? "SAVED TO DISK"
                                                      : "NO UNSAVED DIFFERENCES"));
    DrawText(cr, header, RectF{752.0, 640.0, 756.0, 26.0}, 15.0, true,
             vacation_feedback_error_ ? kErrorText : kLime, HAlign::kNear, VAlign::kCenter, false);
    DrawText(cr, vacation_feedback_, RectF{752.0, 670.0, 756.0, 82.0}, 18.5, true,
             vacation_feedback_error_ ? kErrorText : kWhite, HAlign::kNear, VAlign::kCenter, false);
  } else {
    SetSourceColor(cr, Color{155, 6, 28, 68});
    cairo_fill(cr);
    RoundedRectPath(cr, feedback_card, 16.0);
    SetSourceColor(cr, Color{90, 160, 210, 255});
    cairo_set_line_width(cr, 1.5);
    cairo_stroke(cr);

    const std::string idle =
        state.active
            ? "Choose a minigame above and press APPLY, then press SAVE. Nothing is written to "
              "ups.dat until you press SAVE."
            : "No active vacation found in this ups.dat. Vacation Day/Time and Force Minigame "
              "Available unlock after starting a vacation in-game and saving once. Minigame "
              "Tickets on the left can still be edited now.";
    DrawText(cr, idle, RectF{752.0, 642.0, 756.0, 106.0}, 18.0, false, kSoftText, HAlign::kNear,
             VAlign::kCenter, false);
  }
}

void SaveEditor::DrawVacationDropdownOverlay(DrawContext& ctx) {
  if (!doc_.IsOpen() || tab_ != Tab::kVacation || (!tod_menu_ && !preset_menu_)) return;
  const VacationState state = InspectVacation(doc_);
  if (!state.active) {
    tod_menu_ = false;
    preset_menu_ = false;
    return;
  }

  cairo_t* cr = ctx.cr;
  ctx.hits->clear();
  const RectF everywhere{-4000.0, -4000.0, 9600.0, 8900.0};
  AddHit(ctx, everywhere, [this] {
    tod_menu_ = false;
    preset_menu_ = false;
  });
  SetSourceColor(cr, Color{45, 4, 18, 44});
  cairo_rectangle(cr, everywhere.x, everywhere.y, everywhere.w, everywhere.h);
  cairo_fill(cr);

  if (tod_menu_) {
    const RectF card{1254.0, 344.0, 276.0, 192.0};
    AddHit(ctx, card, [] {});
    RoundedRectPath(cr, card, 18.0);
    SetSourceColor(cr, Color{248, 8, 36, 84});
    cairo_fill(cr);
    RoundedRectPath(cr, card, 18.0);
    SetSourceColor(cr, Color{220, 140, 210, 255});
    cairo_set_line_width(cr, 2.5);
    cairo_stroke(cr);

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
      if (selected || hit == ctx.hover) {
        RoundedRectPath(cr, row, 10.0);
        SetSourceColor(cr, selected ? Color{200, 40, 140, 210} : Color{90, 255, 255, 255});
        cairo_fill(cr);
      }
      DrawText(cr, TimeOfDayName(i), RectF{row.x + 14.0, row.y, row.w - 28.0, row.h}, 20.0, true,
               kWhite, HAlign::kNear);
    }
    return;
  }

  if (preset_menu_) {
    const RectF card{730.0, 140.0, 584.0, 368.0};
    AddHit(ctx, card, [] {});
    RoundedRectPath(cr, card, 18.0);
    SetSourceColor(cr, Color{248, 8, 36, 84});
    cairo_fill(cr);
    RoundedRectPath(cr, card, 18.0);
    SetSourceColor(cr, Color{220, 140, 210, 255});
    cairo_set_line_width(cr, 2.5);
    cairo_stroke(cr);

    for (int i = 0; i < kMinigamePresetCount; ++i) {
      const auto preset = static_cast<MinigamePreset>(i);
      const RectF row{card.x + 10.0, card.y + 8.0 + 44.0 * static_cast<double>(i), card.w - 20.0,
                      40.0};
      const bool selected = preset == minigame_preset_;
      const int hit = AddHit(ctx, row, [this, preset] {
        minigame_preset_ = preset;
        preset_menu_ = false;
      });
      if (selected || hit == ctx.hover) {
        RoundedRectPath(cr, row, 10.0);
        SetSourceColor(cr, selected ? Color{200, 40, 140, 210} : Color{90, 255, 255, 255});
        cairo_fill(cr);
      }
      DrawText(cr, PresetOptionLabel(preset), RectF{row.x + 14.0, row.y, 286.0, row.h}, 19.0, true,
               kWhite, HAlign::kNear);
      DrawText(cr, PresetVenueTag(preset), RectF{row.x + 304.0, row.y, row.w - 318.0, row.h}, 15.5,
               false, kSoftText, HAlign::kFar, VAlign::kCenter, false);
    }
  }
}

void SaveEditor::PaintGeneral(DrawContext& ctx) {
  cairo_t* cr = ctx.cr;
  DrawPanel(cr, RectF{140.0, 130.0, 1320.0, 660.0});
  double y = 170.0;
  const auto row = [&](const char* title, const std::string& text) {
    DrawText(cr, title, RectF{190.0, y, 300.0, 56.0}, 26.0, true, kWhite, HAlign::kNear);
    DrawSingleLine(cr, text, RectF{500.0, y, 920.0, 56.0}, 22.0, false, kLightText);
    y += 76.0;
  };
  row("Profile", doc_.ProfileName());
  row("File", doc_.file.string());
  row("Source", doc_.recomp_save ? "The save the recomp uses" : "A file you chose");

  const std::uint32_t ms = doc_.PlayTimeMs();
  const std::uint32_t hours = ms / 3600000;
  const std::uint32_t minutes = (ms / 60000) % 60;
  const std::uint32_t seconds = (ms / 1000) % 60;
  DrawText(cr, "Play time", RectF{190.0, y, 300.0, 56.0}, 26.0, true, kWhite, HAlign::kNear);
  DrawNumberBox(ctx, RectF{500.0, y, 170.0, 56.0}, 2, hours, 1193,
                [this, minutes, seconds](std::uint32_t v) { doc_.SetPlayTimeHms(v, minutes, seconds); });
  DrawText(cr, "h", RectF{676.0, y, 40.0, 56.0}, 24.0, true, kWhite, HAlign::kNear);
  DrawNumberBox(ctx, RectF{720.0, y, 120.0, 56.0}, 3, minutes, 59,
                [this, hours, seconds](std::uint32_t v) { doc_.SetPlayTimeHms(hours, v, seconds); });
  DrawText(cr, "min", RectF{846.0, y, 60.0, 56.0}, 24.0, true, kWhite, HAlign::kNear);
  DrawNumberBox(ctx, RectF{910.0, y, 120.0, 56.0}, 4, seconds, 59,
                [this, hours, minutes](std::uint32_t v) { doc_.SetPlayTimeHms(hours, minutes, v); });
  DrawText(cr, "s", RectF{1036.0, y, 40.0, 56.0}, 24.0, true, kWhite, HAlign::kNear);
  y += 96.0;
  DrawText(cr,
           "Changes stay in the editor until you press SAVE, which writes them over this file. "
           "BACKUP SAVE... copies all your saves, photos and achievements to a folder you choose "
           "first. The launcher also backs up your saves to the save-backup folder every time it "
           "opens.",
           RectF{190.0, y, 1220.0, 140.0}, 21.0, false, kSoftText, HAlign::kNear, VAlign::kNear,
           false);
}

void SaveEditor::DrawGuideOverlay(DrawContext& ctx) {
  if (!guide_) return;
  cairo_t* cr = ctx.cr;
  const RectF card{80.0, 40.0, 1440.0, 820.0};
  BeginModalCard(ctx, card, [this] { guide_ = false; });

  DrawText(cr, "SAVE EDITOR GUIDE", RectF{130.0, 62.0, 800.0, 60.0}, 36.0, true, kWhite,
           HAlign::kNear);
  DrawButton(ctx, RectF{1230.0, 64.0, 240.0, 58.0}, "CLOSE", 26.0, [this] { guide_ = false; });

  const RectF view{130.0, 140.0, 1290.0, 690.0};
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
    const double indent = line.kind == GuideKind::kBullet ? 34.0
                          : line.kind == GuideKind::kSubBullet ? 76.0
                                                               : 0.0;
    const double width = view.w - 40.0 - indent;
    const double h = MeasureWrappedHeight(cr, line.text, heading ? 27.0 : 21.0, heading, width);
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
        DrawText(cr, p.line.text, r, 27.0, true, kAccentLabel, HAlign::kNear, VAlign::kNear);
        break;
      case GuideKind::kBullet:
      case GuideKind::kSubBullet: {
        const bool sub = p.line.kind == GuideKind::kSubBullet;
        DrawText(cr, sub ? "-" : "\xE2\x80\xA2", RectF{r.x - 26.0, r.y, 24.0, 30.0}, 21.0, true,
                 sub ? kSoftText : kLime, HAlign::kNear, VAlign::kNear, false);
        DrawText(cr, p.line.text, RectF{r.x, r.y, r.w, r.h + 4.0}, 21.0, false,
                 sub ? kLightText : kWhite, HAlign::kNear, VAlign::kNear, false);
        break;
      }
      case GuideKind::kText:
        DrawText(cr, p.line.text, r, 21.0, false, kWhite, HAlign::kNear, VAlign::kNear, false);
        break;
    }
  }
  cairo_restore(cr);

  if (guide_max_scroll_ > 0.0) {
    const RectF track{1462.0, 200.0, 12.0, 570.0};
    SetSourceColor(cr, Color{70, 160, 210, 255});
    cairo_rectangle(cr, track.x, track.y, track.w, track.h);
    cairo_fill(cr);
    const double thumb_h = std::max(50.0, track.h * view.h / (view.h + guide_max_scroll_));
    const double thumb_y = track.y + (track.h - thumb_h) * (guide_scroll_ / guide_max_scroll_);
    RoundedRectPath(cr, RectF{track.x - 2.0, thumb_y, track.w + 4.0, thumb_h}, 8.0);
    SetSourceColor(cr, Color{230, 200, 230, 255});
    cairo_fill(cr);
    const RectF up{1443.0, 140.0, 50.0, 50.0};
    const RectF down{1443.0, 780.0, 50.0, 50.0};
    const int up_id = AddHit(ctx, up, [this] { ScrollGuide(-kGuidePageStep); });
    const int down_id = AddHit(ctx, down, [this] { ScrollGuide(kGuidePageStep); });
    for (const auto& [rect, id] : {std::pair{up, up_id}, std::pair{down, down_id}}) {
      if (id == ctx.hover) {
        cairo_arc(cr, rect.x + rect.w * 0.5, rect.y + rect.h * 0.5, rect.w * 0.5, 0.0, 2.0 * kPi);
        SetSourceColor(cr, Color{70, 255, 255, 255});
        cairo_fill(cr);
      }
    }
    DrawText(cr, "\xE2\x96\xB2", up, 22.0, true, kWhite);
    DrawText(cr, "\xE2\x96\xBC", down, 22.0, true, kWhite);
  }
}

void SaveEditor::Paint(DrawContext& ctx, const LoadedImage& logo, GtkWindow* parent,
                       bool game_running, const std::function<void()>& on_leave) {
  cairo_t* cr = ctx.cr;
  number_hit_ = -1;
  DrawLogo(cr, logo, 250.0);
  DrawText(cr, "SAVE EDITOR", RectF{292.0, 46.0, 260.0, 56.0}, 38.0, true, kWhite, HAlign::kNear);
  if (doc_.IsOpen()) {
    const auto tab = [](bool selected) {
      return selected ? ButtonStyle::kSelected : ButtonStyle::kUnselected;
    };
    DrawButton(ctx, RectF{812.0, 44.0, 150.0, 62.0}, "GIRLS", 21.0,
               [this] {
                 tab_ = Tab::kGirls;
                 tod_menu_ = false;
                 preset_menu_ = false;
               },
               tab(tab_ == Tab::kGirls));
    DrawButton(ctx, RectF{972.0, 44.0, 212.0, 62.0}, "COLLECTIONS", 20.0,
               [this] {
                 tab_ = Tab::kCollections;
                 tod_menu_ = false;
                 preset_menu_ = false;
               },
               tab(tab_ == Tab::kCollections));
    DrawButton(ctx, RectF{1194.0, 44.0, 186.0, 62.0}, "VACATION", 21.0,
               [this] {
                 tab_ = Tab::kVacation;
                 tod_menu_ = false;
                 preset_menu_ = false;
               },
               tab(tab_ == Tab::kVacation));
    DrawButton(ctx, RectF{1390.0, 44.0, 170.0, 62.0}, "GENERAL", 21.0,
               [this] {
                 tab_ = Tab::kGeneral;
                 tod_menu_ = false;
                 preset_menu_ = false;
               },
               tab(tab_ == Tab::kGeneral));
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
    DrawPanel(cr, RectF{240.0, 260.0, 1120.0, 300.0});
    DrawText(cr, error_.empty() ? "No save is open." : error_, RectF{290.0, 280.0, 1020.0, 260.0},
             28.0, true, kWhite);
  }

  DrawButton(ctx, RectF{40.0, 812.0, 220.0, 76.0}, "\xE2\x80\xB9  BACK", 30.0,
             [this, parent, game_running, on_leave] {
               if (RequestClose(parent, "leaving the editor", game_running) && on_leave) on_leave();
             });
  DrawButton(ctx, RectF{276.0, 812.0, 260.0, 76.0}, "CHOOSE FILE...", 22.0,
             [this, parent, game_running] { ChooseOtherSave(parent, game_running); });
  DrawButton(ctx, RectF{552.0, 812.0, 260.0, 76.0}, "BACKUP SAVE...", 22.0,
             [this, parent] { BackupSaveTo(parent); });
  const bool dirty = doc_.IsDirty();
  double info_x = 828.0;
  if (dirty) {
    DrawButton(ctx, RectF{828.0, 812.0, 200.0, 76.0}, "DISCARD", 22.0, [this] {
      doc_.Discard();
      number_ = NumberEdit{};
      ClearVacationState();
      SetNote("Changes discarded.");
    });
    info_x = 1044.0;
  }
  DrawButton(ctx, RectF{info_x, 812.0, 1294.0 - info_x, 76.0}, "INFORMATION", 22.0, [this] {
    guide_ = true;
    picker_ = false;
    tod_menu_ = false;
    preset_menu_ = false;
    number_ = NumberEdit{};
  });

  std::string note = note_;
  bool note_error = note_error_;
  if (dirty && !note_error) note = "Unsaved changes";
  if (note.empty() && doc_.IsOpen() && doc_.recomp_save && game_running) {
    note = "The game is running: close it to save.";
    note_error = true;
  }
  DrawText(cr, note, RectF{558.0, 34.0, 246.0, 82.0}, 17.0, true, note_error ? kErrorText : kWhite,
           HAlign::kNear, VAlign::kCenter);
  if (doc_.IsOpen()) {
    DrawButton(ctx, RectF{1310.0, 812.0, 250.0, 76.0}, "SAVE", 32.0,
               [this, parent, game_running] { WriteSaveFile(parent, game_running); },
               dirty ? ButtonStyle::kAccent : ButtonStyle::kUnselected);
  }
  DrawVacationDropdownOverlay(ctx);
  DrawItemPickerOverlay(ctx);
  DrawGuideOverlay(ctx);
}

}
