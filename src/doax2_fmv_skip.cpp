#include "generated/default/doax2_pch.h"
#include "doax2_fmv_skip.h"

#include <chrono>
#include <cstring>
#include <map>
#include <mutex>
#include <set>
#include <string>

#include <SDL3/SDL_keyboard.h>

#include <rex/audio/title_playlist_player.h>
#include <rex/hook.h>
#include <rex/input/input.h>
#include <rex/input/input_system.h>
#include <rex/logging.h>
#include <rex/runtime.h>

namespace {

doax2::BootAudioGuard boot_audio_guard;
std::mutex fmv_mutex;
std::map<uint32_t, std::string> fmv_names;
std::map<uint32_t, std::chrono::steady_clock::time_point> fmv_started;
std::set<uint32_t> fmv_skipped;

int64_t NowMs() {
  return std::chrono::duration_cast<std::chrono::milliseconds>(
             std::chrono::steady_clock::now().time_since_epoch())
      .count();
}

bool SkipPressed() {
  if (rex::Runtime* runtime = rex::Runtime::instance()) {
    if (auto* input = dynamic_cast<rex::input::InputSystem*>(runtime->input_system())) {
      for (uint32_t user = 0; user < 4; ++user) {
        rex::input::X_INPUT_STATE state{};
        if (input->GetState(user, &state) == 0 &&
            (uint16_t(state.gamepad.buttons) & (0x0010 | 0x1000))) {
          return true;
        }
      }
    }
  }
  if (SDL_GetKeyboardFocus() != nullptr) {
    int numkeys = 0;
    const bool* keys = SDL_GetKeyboardState(&numkeys);
    if (keys &&
        ((SDL_SCANCODE_RETURN < numkeys && keys[SDL_SCANCODE_RETURN]) ||
         (SDL_SCANCODE_KP_ENTER < numkeys && keys[SDL_SCANCODE_KP_ENTER]) ||
         (SDL_SCANCODE_SPACE < numkeys && keys[SDL_SCANCODE_SPACE]))) {
      return true;
    }
  }
  return false;
}

}

bool Doax2OnTitleVoiceRequest(int32_t event) {
  const auto result = boot_audio_guard.OnTitleVoiceRequest(NowMs());
  if (result.skip) {
    REXLOG_INFO("DOAX2 title voice requested again {} ms after the first: skipped (event {})",
                result.elapsed_ms, event);
  }
  return result.skip;
}

bool Doax2InBootAudioLogWindow() {
  return boot_audio_guard.InBootAudioLogWindow(NowMs());
}

REX_EXTERN(__imp__sub_829BF270);
REX_HOOK_RAW(sub_829BF270) {
  const uint32_t handle = ctx.r3.u32;
  const uint32_t fname = ctx.r4.u32;
  std::string name;
  if (fname) {
    name.assign(reinterpret_cast<const char*>(base + fname),
                strnlen(reinterpret_cast<const char*>(base + fname), 255));
  }
  {
    std::lock_guard lock(fmv_mutex);
    fmv_names[handle] = name;
    fmv_started[handle] = std::chrono::steady_clock::now();
    fmv_skipped.erase(handle);
  }
  REXLOG_INFO("DOAX2 movie start: handle={:08X} file={}", handle, name);
  boot_audio_guard.OnMovieEvent(NowMs());
  if (rex::audio::GetTitlePlaylistDiagnostics().playing) {
    rex::audio::StopTitlePlaylist();
    REXLOG_INFO("DOAX2 movie start: title music stopped ({})", name);
  }
  __imp__sub_829BF270(ctx, base);
}

REX_EXTERN(__imp__sub_829BD948);
REX_HOOK_RAW(sub_829BD948) {
  const uint32_t handle = ctx.r3.u32;
  __imp__sub_829BD948(ctx, base);
  if (ctx.r3.u32 != 2) return;
  std::string name;
  std::chrono::steady_clock::time_point start;
  {
    std::lock_guard lock(fmv_mutex);
    const auto it = fmv_names.find(handle);
    if (it == fmv_names.end()) return;
    if (fmv_skipped.count(handle)) {
      ctx.r3.u64 = 3;
      return;
    }
    name = it->second;
    start = fmv_started[handle];
  }
  if (!doax2::IsBootMovieName(name)) return;
  static bool released = false;
  const bool pressed = SkipPressed();
  if (std::chrono::steady_clock::now() - start < std::chrono::milliseconds(300)) {
    released = !pressed;
    return;
  }
  if (!pressed) {
    released = true;
    return;
  }
  if (!released) return;
  released = false;
  {
    std::lock_guard lock(fmv_mutex);
    fmv_skipped.insert(handle);
  }
  REXLOG_INFO("DOAX2 movie skipped: {}", name);
  boot_audio_guard.OnMovieEvent(NowMs());
  ctx.r3.u64 = 3;
}

REX_EXTERN(__imp__sub_82669180);
REX_HOOK_RAW(sub_82669180) {
  const int64_t now = NowMs();
  if (boot_audio_guard.ShouldSkipTitleSoundStop(now, uint32_t(ctx.lr))) {
    REXLOG_INFO("DOAX2 sound stop (82669180) by the title reset: skipped, title voice playing");
    return;
  }
  if (boot_audio_guard.InSoundStopLogWindow(now)) {
    static uint32_t lines = 0;
    if (++lines <= 50) {
      REXLOG_INFO("DOAX2 sound stop (82669180): level={} lr={:08X}", ctx.r3.u32, uint32_t(ctx.lr));
    }
  }
  __imp__sub_82669180(ctx, base);
}
