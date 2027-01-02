#pragma once

#include <gdk/gdk.h>
#include <gtk/gtk.h>

#include <cstdint>
#include <filesystem>
#include <functional>
#include <string>

#include "launcher/draw.h"
#include "launcher/save_core.h"

namespace doax2_launcher {

class SaveEditor {
 public:
  void Open(const std::filesystem::path& root);
  bool RequestClose(GtkWindow* parent, const char* action, bool game_running);
  bool HandleKey(guint keyval, GtkWindow* parent, bool game_running, bool& leave_page);
  bool HandleScroll(double delta_y);
  bool HandleClickBeforeHit(int hit_id);
  bool IsTextEditing() const { return number_.key >= 0; }
  void CycleTab(int delta);
  void TriggerSave(GtkWindow* parent, bool game_running);
  void ToggleGuide();
  void Paint(DrawContext& ctx, GtkWindow* parent, bool game_running,
             const std::function<void()>& on_leave);

 private:
  enum class Tab { kGirls, kCollections, kVacation, kGeneral };

  struct NumberEdit {
    int key = -1;
    std::string text;
    std::uint32_t max = 0;
    std::function<void(std::uint32_t)> commit;
    bool fresh = true;
  };

  void SetNote(std::string text, bool error = false);
  void SetVacationFeedback(std::string text, bool error = false);
  void ClearVacationState();
  void CommitNumberEdit();
  void ScrollGuide(double delta);
  bool ConfirmDiscard(GtkWindow* parent, const char* action, bool game_running);
  bool WriteSaveFile(GtkWindow* parent, bool game_running);
  void ChooseOtherSave(GtkWindow* parent, bool game_running);
  void BackupSaveTo(GtkWindow* parent);

  void DrawNumberBox(DrawContext& ctx, const RectF& r, int key, std::uint32_t value,
                     std::uint32_t max, std::function<void(std::uint32_t)> commit);
  void PaintSlotDetails(DrawContext& ctx, const RectF& area);
  void PaintGirls(DrawContext& ctx);
  void PaintCollections(DrawContext& ctx);
  void PaintVacation(DrawContext& ctx);
  void PaintGeneral(DrawContext& ctx);
  void DrawVacationDropdownOverlay(DrawContext& ctx);
  void DrawItemPickerOverlay(DrawContext& ctx);
  void DrawGuideOverlay(DrawContext& ctx);

  std::filesystem::path root_;
  doax2_save::SaveDocument doc_;
  std::string error_;
  Tab tab_ = Tab::kGirls;
  int girl_ = 0;
  int slot_ = -1;
  int inventory_tab_ = 0;
  int category_ = 0;
  int page_ = 0;
  bool picker_ = false;
  int picker_category_ = 0;
  int picker_page_ = 0;
  bool guide_ = false;
  double guide_scroll_ = 0.0;
  double guide_max_scroll_ = 0.0;
  std::string note_;
  bool note_error_ = false;
  doax2_save::MinigamePreset minigame_preset_ = doax2_save::MinigamePreset::kTugOfWar;
  bool tod_menu_ = false;
  std::string vacation_feedback_;
  bool vacation_feedback_error_ = false;
  bool vacation_feedback_saved_ = false;
  NumberEdit number_;
  int number_hit_ = -1;
};

}
