#pragma once

#include <SDL3/SDL.h>
#include <gdk/gdk.h>

#include <cstddef>
#include <cstdint>
#include <functional>
#include <map>
#include <string>

#include "launcher/config.h"

namespace doax2_launcher {

enum class NavEvent {
  kNone,
  kUp,
  kDown,
  kLeft,
  kRight,
  kConfirm,
  kBack,
  kActionX,
  kActionY,
  kPrevTab,
  kNextTab,
  kStart
};

std::string KeyLabel(const std::string& name);

class InputController {
 public:
  bool IsCapturing() const { return capture_action_ >= 0; }
  bool IsCapturingSlot(std::size_t action, int slot, bool pad) const {
    return capture_action_ == static_cast<int>(action) && capture_slot_ == slot &&
           capture_pad_ == pad;
  }
  bool IsControllerTab() const { return controller_tab_; }
  void SetControllerTab(bool controller_tab);
  void CycleTab();
  const std::string& Note() const { return note_; }
  void ClearNote() { note_.clear(); }
  void SetNote(std::string note) { note_ = std::move(note); }
  PadFamily Family() const { return family_; }

  void BeginCapture(std::size_t action, int slot, bool pad, Settings& settings,
                    std::function<void()> on_changed, std::function<void()> on_redraw);
  void CancelCapture();
  bool HandleKey(guint keyval, Settings& settings, bool& settings_changed);
  bool PollConnected();
  bool PollStatusChanged();
  NavEvent PollNavAction();
  void WarmUp();
  void ResetNavState();
  void Shutdown();

 private:
  static gboolean OnCaptureTick(gpointer user_data);
  void RefreshGamepads();
  std::uint32_t PollHeldInputs(bool* connected);

  bool sdl_started_ = false;
  std::map<SDL_JoystickID, SDL_Gamepad*> open_pads_;
  PadFamily family_ = PadFamily::kNone;
  bool last_connected_ = false;
  bool controller_tab_ = false;
  std::string note_;

  int capture_action_ = -1;
  int capture_slot_ = 0;
  bool capture_pad_ = false;
  std::uint32_t held_mask_ = 0;
  guint capture_timer_id_ = 0;
  Settings* capture_settings_ = nullptr;
  std::function<void()> on_changed_;
  std::function<void()> on_redraw_;

  std::uint32_t nav_prev_buttons_ = 0;
  NavEvent nav_held_dir_ = NavEvent::kNone;
  std::int64_t nav_last_dir_ms_ = 0;
  bool nav_repeat_armed_ = false;
  bool nav_sync_needed_ = true;
};

}
