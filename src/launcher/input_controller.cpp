#include "launcher/input_controller.h"

#include <gdk/gdkkeysyms.h>

#include <chrono>
#include <cstdlib>
#include <utility>
#include <vector>

namespace doax2_launcher {

namespace {

struct KeyDef {
  guint keyval;
  const char* name;
  const char* label;
};

const std::vector<KeyDef>& AllowedKeyDefs() {
  static const std::vector<KeyDef> defs = [] {
    std::vector<KeyDef> list;
    static constexpr const char* kLetters[26] = {
        "A", "B", "C", "D", "E", "F", "G", "H", "I", "J", "K", "L", "M",
        "N", "O", "P", "Q", "R", "S", "T", "U", "V", "W", "X", "Y", "Z"};
    for (int i = 0; i < 26; ++i) {
      list.push_back({static_cast<guint>(GDK_KEY_A + i), kLetters[i], kLetters[i]});
    }
    static constexpr const char* kDigits[10] = {"0", "1", "2", "3", "4", "5", "6", "7", "8", "9"};
    for (int i = 0; i < 10; ++i) {
      list.push_back({static_cast<guint>(GDK_KEY_0 + i), kDigits[i], kDigits[i]});
    }
    static constexpr const char* kFNames[12] = {
        "F1", "F2", "F3", "F4", "F5", "F6", "F7", "F8", "F9", "F10", "F11", "F12"};
    for (int f = 1; f <= 12; ++f) {
      if (f != 3 && f != 4 && f != 7) {
        list.push_back({static_cast<guint>(GDK_KEY_F1 + f - 1), kFNames[f - 1], kFNames[f - 1]});
      }
    }
    static constexpr const char* kNumNames[10] = {
        "Numpad0", "Numpad1", "Numpad2", "Numpad3", "Numpad4",
        "Numpad5", "Numpad6", "Numpad7", "Numpad8", "Numpad9"};
    static constexpr const char* kNumLabels[10] = {
        "Num 0", "Num 1", "Num 2", "Num 3", "Num 4", "Num 5", "Num 6", "Num 7", "Num 8", "Num 9"};
    for (int n = 0; n <= 9; ++n) {
      list.push_back({static_cast<guint>(GDK_KEY_KP_0 + n), kNumNames[n], kNumLabels[n]});
    }
    static constexpr KeyDef kFixed[] = {
        {GDK_KEY_space, "Space", "Space"},
        {GDK_KEY_Return, "Return", "Enter"},
        {GDK_KEY_KP_Enter, "Return", "Enter"},
        {GDK_KEY_Tab, "Tab", "Tab"},
        {GDK_KEY_ISO_Left_Tab, "Tab", "Tab"},
        {GDK_KEY_BackSpace, "Backspace", "Backspace"},
        {GDK_KEY_Delete, "Delete", "Delete"},
        {GDK_KEY_KP_Delete, "Delete", "Delete"},
        {GDK_KEY_Insert, "Insert", "Insert"},
        {GDK_KEY_KP_Insert, "Insert", "Insert"},
        {GDK_KEY_Home, "Home", "Home"},
        {GDK_KEY_KP_Home, "Home", "Home"},
        {GDK_KEY_End, "End", "End"},
        {GDK_KEY_KP_End, "End", "End"},
        {GDK_KEY_Page_Up, "PageUp", "Page Up"},
        {GDK_KEY_KP_Page_Up, "PageUp", "Page Up"},
        {GDK_KEY_Page_Down, "PageDown", "Page Down"},
        {GDK_KEY_KP_Page_Down, "PageDown", "Page Down"},
        {GDK_KEY_Up, "Up", "Up"},
        {GDK_KEY_KP_Up, "Up", "Up"},
        {GDK_KEY_Down, "Down", "Down"},
        {GDK_KEY_KP_Down, "Down", "Down"},
        {GDK_KEY_Left, "Left", "Left"},
        {GDK_KEY_KP_Left, "Left", "Left"},
        {GDK_KEY_Right, "Right", "Right"},
        {GDK_KEY_KP_Right, "Right", "Right"},
        {GDK_KEY_semicolon, "Semicolon", ";"},
        {GDK_KEY_colon, "Semicolon", ";"},
        {GDK_KEY_apostrophe, "Quote", "'"},
        {GDK_KEY_quotedbl, "Quote", "'"},
        {GDK_KEY_comma, "Comma", ","},
        {GDK_KEY_less, "Comma", ","},
        {GDK_KEY_period, "Period", "."},
        {GDK_KEY_greater, "Period", "."},
        {GDK_KEY_slash, "Slash", "/"},
        {GDK_KEY_question, "Slash", "/"},
        {GDK_KEY_backslash, "Backslash", "\\"},
        {GDK_KEY_bar, "Backslash", "\\"},
        {GDK_KEY_bracketleft, "LBracket", "["},
        {GDK_KEY_braceleft, "LBracket", "["},
        {GDK_KEY_bracketright, "RBracket", "]"},
        {GDK_KEY_braceright, "RBracket", "]"},
        {GDK_KEY_minus, "Minus", "-"},
        {GDK_KEY_underscore, "Minus", "-"},
        {GDK_KEY_equal, "Plus", "="},
        {GDK_KEY_plus, "Plus", "="},
        {GDK_KEY_KP_Add, "NumpadPlus", "Num +"},
        {GDK_KEY_KP_Subtract, "NumpadMinus", "Num -"},
        {GDK_KEY_KP_Multiply, "NumpadStar", "Num *"},
        {GDK_KEY_KP_Divide, "NumpadSlash", "Num /"},
    };
    list.insert(list.end(), std::begin(kFixed), std::end(kFixed));
    return list;
  }();
  return defs;
}

const KeyDef* FindKeyByKeyval(guint keyval) {
  const guint normalized = gdk_keyval_to_upper(keyval);
  for (const auto& def : AllowedKeyDefs()) {
    if (def.keyval == keyval || def.keyval == normalized) return &def;
  }
  return nullptr;
}

bool IsModifierKeyval(guint keyval) {
  return keyval == GDK_KEY_Shift_L || keyval == GDK_KEY_Shift_R ||
         keyval == GDK_KEY_Control_L || keyval == GDK_KEY_Control_R ||
         keyval == GDK_KEY_Alt_L || keyval == GDK_KEY_Alt_R ||
         keyval == GDK_KEY_Meta_L || keyval == GDK_KEY_Meta_R;
}

}

std::string KeyLabel(const std::string& name) {
  if (name.empty()) return "-";
  for (const auto& def : AllowedKeyDefs()) {
    if (name == def.name) return def.label;
  }
  return name;
}

void InputController::SetControllerTab(bool controller_tab) {
  CancelCapture();
  controller_tab_ = controller_tab;
  note_.clear();
}

void InputController::CycleTab() { SetControllerTab(!controller_tab_); }

void InputController::WarmUp() { RefreshGamepads(); }

void InputController::ResetNavState() {
  nav_sync_needed_ = true;
  nav_held_dir_ = NavEvent::kNone;
  nav_repeat_armed_ = false;
}

void InputController::BeginCapture(std::size_t action, int slot, bool pad, Settings& settings,
                                   std::function<void()> on_changed,
                                   std::function<void()> on_redraw) {
  CancelCapture();
  capture_action_ = static_cast<int>(action);
  capture_slot_ = slot;
  capture_pad_ = pad;
  capture_settings_ = &settings;
  on_changed_ = std::move(on_changed);
  on_redraw_ = std::move(on_redraw);
  note_.clear();
  if (pad) {
    bool connected = false;
    held_mask_ = PollHeldInputs(&connected);
    if (!connected) {
      note_ = "No controller found. Connect your controller, then press a button.";
    }
    capture_timer_id_ = g_timeout_add(16, OnCaptureTick, this);
  }
}

void InputController::CancelCapture() {
  if (capture_timer_id_) {
    g_source_remove(capture_timer_id_);
    capture_timer_id_ = 0;
  }
  capture_action_ = -1;
  capture_settings_ = nullptr;
  ResetNavState();
}

bool InputController::HandleKey(guint keyval, Settings& settings, bool& settings_changed) {
  settings_changed = false;
  if (capture_action_ < 0) return false;
  const std::size_t action = static_cast<std::size_t>(capture_action_);
  if (keyval == GDK_KEY_Escape) {
    CancelCapture();
    note_.clear();
  } else if (capture_pad_) {
    note_ = "Press a button on your controller, or Esc to cancel.";
  } else if (IsModifierKeyval(keyval)) {
    note_ = "Shift, Ctrl and Alt can't be used on their own. Pick another key.";
  } else if (const KeyDef* key = FindKeyByKeyval(keyval)) {
    const int slot = capture_slot_;
    CancelCapture();
    note_ = AssignKey(settings, action, slot, key->name, key->label);
    settings_changed = true;
  } else {
    note_ = "That key can't be used. Pick another key.";
  }
  return true;
}

bool InputController::PollConnected() {
  bool connected = false;
  PollHeldInputs(&connected);
  last_connected_ = connected;
  return connected;
}

bool InputController::PollStatusChanged() {
  bool connected = false;
  PollHeldInputs(&connected);
  if (connected != last_connected_) {
    last_connected_ = connected;
    return true;
  }
  return false;
}

gboolean InputController::OnCaptureTick(gpointer user_data) {
  auto& self = *static_cast<InputController*>(user_data);
  if (self.capture_action_ < 0 || !self.capture_pad_ || !self.capture_settings_) {
    self.capture_timer_id_ = 0;
    return G_SOURCE_REMOVE;
  }
  bool connected = false;
  const std::uint32_t held = self.PollHeldInputs(&connected);
  self.held_mask_ &= held;
  const std::uint32_t pressed = held & ~self.held_mask_;
  if (pressed) {
    const std::size_t action = static_cast<std::size_t>(self.capture_action_);
    std::size_t input = 0;
    while (!(pressed & (1u << input))) ++input;
    const int slot = self.capture_slot_;
    Settings* settings = self.capture_settings_;
    auto on_changed = self.on_changed_;
    auto on_redraw = self.on_redraw_;
    self.CancelCapture();
    self.note_ = AssignPad(*settings, action, slot, kKeyActions[input].id, self.family_);
    if (on_changed) on_changed();
    if (on_redraw) on_redraw();
    return G_SOURCE_REMOVE;
  }
  if (connected && self.note_.rfind("No controller", 0) == 0) {
    self.note_.clear();
    if (self.on_redraw_) self.on_redraw_();
  }
  return G_SOURCE_CONTINUE;
}

void InputController::RefreshGamepads() {
  if (!sdl_started_) {
    sdl_started_ = true;
    SDL_SetHint(SDL_HINT_NO_SIGNAL_HANDLERS, "1");
    SDL_Init(SDL_INIT_GAMEPAD);
  }
  SDL_PumpEvents();
  SDL_FlushEvents(SDL_EVENT_FIRST, SDL_EVENT_LAST);
  for (auto it = open_pads_.begin(); it != open_pads_.end();) {
    if (SDL_GamepadConnected(it->second)) {
      ++it;
      continue;
    }
    SDL_CloseGamepad(it->second);
    it = open_pads_.erase(it);
  }
  int count = 0;
  if (SDL_JoystickID* ids = SDL_GetGamepads(&count)) {
    for (int i = 0; i < count; ++i) {
      if (!open_pads_.count(ids[i])) {
        if (SDL_Gamepad* pad = SDL_OpenGamepad(ids[i])) open_pads_[ids[i]] = pad;
      }
    }
    SDL_free(ids);
  }

  family_ = PadFamily::kNone;
  if (!open_pads_.empty()) {
    switch (SDL_GetGamepadType(open_pads_.begin()->second)) {
      case SDL_GAMEPAD_TYPE_XBOX360:
      case SDL_GAMEPAD_TYPE_XBOXONE:
        family_ = PadFamily::kXbox;
        break;
      case SDL_GAMEPAD_TYPE_PS3:
      case SDL_GAMEPAD_TYPE_PS4:
      case SDL_GAMEPAD_TYPE_PS5:
        family_ = PadFamily::kPlayStation;
        break;
      case SDL_GAMEPAD_TYPE_NINTENDO_SWITCH_PRO:
      case SDL_GAMEPAD_TYPE_NINTENDO_SWITCH_JOYCON_LEFT:
      case SDL_GAMEPAD_TYPE_NINTENDO_SWITCH_JOYCON_RIGHT:
      case SDL_GAMEPAD_TYPE_NINTENDO_SWITCH_JOYCON_PAIR:
        family_ = PadFamily::kNintendo;
        break;
      default:
        family_ = PadFamily::kOther;
        break;
    }
  }
}

std::uint32_t InputController::PollHeldInputs(bool* connected) {
  RefreshGamepads();

  static constexpr SDL_GamepadButton kButtons[] = {
      SDL_GAMEPAD_BUTTON_SOUTH,          SDL_GAMEPAD_BUTTON_EAST,
      SDL_GAMEPAD_BUTTON_WEST,           SDL_GAMEPAD_BUTTON_NORTH,
      SDL_GAMEPAD_BUTTON_LEFT_SHOULDER,  SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER,
      SDL_GAMEPAD_BUTTON_INVALID,        SDL_GAMEPAD_BUTTON_INVALID,
      SDL_GAMEPAD_BUTTON_BACK,           SDL_GAMEPAD_BUTTON_START,
      SDL_GAMEPAD_BUTTON_LEFT_STICK,     SDL_GAMEPAD_BUTTON_RIGHT_STICK,
      SDL_GAMEPAD_BUTTON_INVALID,        SDL_GAMEPAD_BUTTON_INVALID,
      SDL_GAMEPAD_BUTTON_INVALID,        SDL_GAMEPAD_BUTTON_INVALID,
      SDL_GAMEPAD_BUTTON_INVALID,        SDL_GAMEPAD_BUTTON_INVALID,
      SDL_GAMEPAD_BUTTON_INVALID,        SDL_GAMEPAD_BUTTON_INVALID,
      SDL_GAMEPAD_BUTTON_DPAD_UP,        SDL_GAMEPAD_BUTTON_DPAD_DOWN,
      SDL_GAMEPAD_BUTTON_DPAD_LEFT,      SDL_GAMEPAD_BUTTON_DPAD_RIGHT,
  };
  static_assert(std::size(kButtons) == kKeyActionCount);

  std::uint32_t held = 0;
  for (const auto& [id, pad] : open_pads_) {
    (void)id;
    for (std::size_t i = 0; i < kKeyActionCount; ++i) {
      if (kButtons[i] != SDL_GAMEPAD_BUTTON_INVALID && SDL_GetGamepadButton(pad, kButtons[i])) {
        held |= 1u << i;
      }
    }
    if (SDL_GetGamepadAxis(pad, SDL_GAMEPAD_AXIS_LEFT_TRIGGER) > 12000) held |= 1u << 6;
    if (SDL_GetGamepadAxis(pad, SDL_GAMEPAD_AXIS_RIGHT_TRIGGER) > 12000) held |= 1u << 7;
    const int lx = SDL_GetGamepadAxis(pad, SDL_GAMEPAD_AXIS_LEFTX);
    const int ly = SDL_GetGamepadAxis(pad, SDL_GAMEPAD_AXIS_LEFTY);
    const int rx = SDL_GetGamepadAxis(pad, SDL_GAMEPAD_AXIS_RIGHTX);
    const int ry = SDL_GetGamepadAxis(pad, SDL_GAMEPAD_AXIS_RIGHTY);
    const int sticks[8] = {-ly, ly, -lx, lx, -ry, ry, -rx, rx};
    for (int d = 0; d < 8; ++d) {
      if (sticks[d] > 16384) held |= 1u << (12 + d);
    }
  }
  if (connected) *connected = !open_pads_.empty();
  return held;
}

NavEvent InputController::PollNavAction() {
  if (IsCapturing()) {
    ResetNavState();
    return NavEvent::kNone;
  }
  RefreshGamepads();
  if (open_pads_.empty()) {
    nav_prev_buttons_ = 0;
    nav_held_dir_ = NavEvent::kNone;
    nav_repeat_armed_ = false;
    nav_sync_needed_ = false;
    return NavEvent::kNone;
  }

  constexpr int kDeadzone = 18000;
  constexpr std::int64_t kRepeatDelayMs = 320;
  constexpr std::int64_t kRepeatIntervalMs = 110;

  std::uint32_t buttons = 0;
  NavEvent dir = NavEvent::kNone;
  for (const auto& [id, pad] : open_pads_) {
    (void)id;
    if (SDL_GetGamepadButton(pad, SDL_GAMEPAD_BUTTON_SOUTH)) buttons |= 1u << 0;
    if (SDL_GetGamepadButton(pad, SDL_GAMEPAD_BUTTON_EAST)) buttons |= 1u << 1;
    if (SDL_GetGamepadButton(pad, SDL_GAMEPAD_BUTTON_WEST)) buttons |= 1u << 2;
    if (SDL_GetGamepadButton(pad, SDL_GAMEPAD_BUTTON_NORTH)) buttons |= 1u << 3;
    if (SDL_GetGamepadButton(pad, SDL_GAMEPAD_BUTTON_LEFT_SHOULDER)) buttons |= 1u << 4;
    if (SDL_GetGamepadButton(pad, SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER)) buttons |= 1u << 5;
    if (SDL_GetGamepadButton(pad, SDL_GAMEPAD_BUTTON_START)) buttons |= 1u << 6;

    if (dir == NavEvent::kNone) {
      if (SDL_GetGamepadButton(pad, SDL_GAMEPAD_BUTTON_DPAD_UP)) {
        dir = NavEvent::kUp;
      } else if (SDL_GetGamepadButton(pad, SDL_GAMEPAD_BUTTON_DPAD_DOWN)) {
        dir = NavEvent::kDown;
      } else if (SDL_GetGamepadButton(pad, SDL_GAMEPAD_BUTTON_DPAD_LEFT)) {
        dir = NavEvent::kLeft;
      } else if (SDL_GetGamepadButton(pad, SDL_GAMEPAD_BUTTON_DPAD_RIGHT)) {
        dir = NavEvent::kRight;
      } else {
        const int lx = SDL_GetGamepadAxis(pad, SDL_GAMEPAD_AXIS_LEFTX);
        const int ly = SDL_GetGamepadAxis(pad, SDL_GAMEPAD_AXIS_LEFTY);
        const int ax = std::abs(lx);
        const int ay = std::abs(ly);
        if (ay > kDeadzone && ay >= ax) {
          dir = ly < 0 ? NavEvent::kUp : NavEvent::kDown;
        } else if (ax > kDeadzone) {
          dir = lx < 0 ? NavEvent::kLeft : NavEvent::kRight;
        }
      }
    }
  }

  const std::int64_t now_ms = std::chrono::duration_cast<std::chrono::milliseconds>(
                                  std::chrono::steady_clock::now().time_since_epoch())
                                  .count();

  if (nav_sync_needed_) {
    nav_prev_buttons_ = buttons;
    nav_held_dir_ = dir;
    nav_last_dir_ms_ = now_ms;
    nav_repeat_armed_ = false;
    nav_sync_needed_ = false;
    return NavEvent::kNone;
  }

  const std::uint32_t newly_pressed = buttons & ~nav_prev_buttons_;
  nav_prev_buttons_ = buttons;
  if (newly_pressed) {
    if (dir == NavEvent::kNone) {
      nav_held_dir_ = NavEvent::kNone;
      nav_repeat_armed_ = false;
    }
    if (newly_pressed & (1u << 0)) return NavEvent::kConfirm;
    if (newly_pressed & (1u << 1)) return NavEvent::kBack;
    if (newly_pressed & (1u << 2)) return NavEvent::kActionX;
    if (newly_pressed & (1u << 3)) return NavEvent::kActionY;
    if (newly_pressed & (1u << 4)) return NavEvent::kPrevTab;
    if (newly_pressed & (1u << 5)) return NavEvent::kNextTab;
    if (newly_pressed & (1u << 6)) return NavEvent::kStart;
  }

  if (dir == NavEvent::kNone) {
    nav_held_dir_ = NavEvent::kNone;
    nav_repeat_armed_ = false;
    return NavEvent::kNone;
  }
  if (dir != nav_held_dir_) {
    nav_held_dir_ = dir;
    nav_last_dir_ms_ = now_ms;
    nav_repeat_armed_ = false;
    return dir;
  }
  const std::int64_t threshold = nav_repeat_armed_ ? kRepeatIntervalMs : kRepeatDelayMs;
  if (now_ms - nav_last_dir_ms_ >= threshold) {
    nav_last_dir_ms_ = now_ms;
    nav_repeat_armed_ = true;
    return dir;
  }
  return NavEvent::kNone;
}

void InputController::Shutdown() {
  CancelCapture();
  for (auto& [id, pad] : open_pads_) {
    (void)id;
    SDL_CloseGamepad(pad);
  }
  open_pads_.clear();
  nav_prev_buttons_ = 0;
  if (sdl_started_) {
    SDL_QuitSubSystem(SDL_INIT_GAMEPAD);
    SDL_Quit();
    sdl_started_ = false;
  }
}

}
