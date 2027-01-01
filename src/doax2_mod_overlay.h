#pragma once

#include <filesystem>

#include <rex/ui/imgui_dialog.h>

namespace rex::ui {
class ImmediateDrawer;
}

namespace doax2_mods {

void SetHudOverlayResources(rex::ui::ImmediateDrawer* immediate_drawer,
                            const std::filesystem::path& game_data_root);
void ClearHudOverlayResources();

class ModControlsDialog final : public rex::ui::ImGuiDialog {
 public:
  explicit ModControlsDialog(rex::ui::ImGuiDrawer* imgui_drawer);
  ~ModControlsDialog() override;

 protected:
  void OnDraw(ImGuiIO& io) override;

 private:
  char bookmark_name_[64] = "custom_shot";
  char photo_tag_[32] = "studio";
  int selected_bookmark_ = 0;
  bool speed_override_enabled_ = false;
  float speed_override_value_ = 1.0f;
};

class ModHudDialog final : public rex::ui::ImGuiDialog {
 public:
  explicit ModHudDialog(rex::ui::ImGuiDrawer* imgui_drawer);
  ~ModHudDialog() override;

 protected:
  void OnDraw(ImGuiIO& io) override;
};

}
