#pragma once

#include <atomic>
#include <cstdint>
#include <string_view>

namespace doax2 {

inline constexpr uint32_t kTitleResetSoundStopCaller = 0x824C0FFC;
inline constexpr int64_t kTitleVoiceDedupeWindowMs = 3000;
inline constexpr int64_t kMovieSoundStopWindowMs = 10000;
inline constexpr int64_t kBootAudioLogWindowMs = 25000;

inline bool IsBootMovieName(std::string_view name) {
  auto contains_ci = [&](std::string_view needle) {
    if (needle.size() > name.size()) return false;
    for (size_t i = 0; i + needle.size() <= name.size(); ++i) {
      bool match = true;
      for (size_t j = 0; j < needle.size(); ++j) {
        unsigned char c = static_cast<unsigned char>(name[i + j]);
        if (c >= 'A' && c <= 'Z') c = static_cast<unsigned char>(c - 'A' + 'a');
        if (c != static_cast<unsigned char>(needle[j])) {
          match = false;
          break;
        }
      }
      if (match) return true;
    }
    return false;
  };
  return contains_ci("ninja_vi_hd") || contains_ci("promotion_video") || contains_ci("opening");
}

class BootAudioGuard {
 public:
  struct VoiceResult {
    bool skip = false;
    int64_t elapsed_ms = 0;
  };

  void OnMovieEvent(int64_t now_ms) {
    movie_event_ms_.store(now_ms, std::memory_order_relaxed);
  }

  VoiceResult OnTitleVoiceRequest(int64_t now_ms) {
    const int64_t prev = title_voice_ms_.load(std::memory_order_relaxed);
    const int64_t elapsed = now_ms - prev;
    if (elapsed < kTitleVoiceDedupeWindowMs) {
      return {true, elapsed};
    }
    title_voice_ms_.store(now_ms, std::memory_order_relaxed);
    return {false, elapsed};
  }

  bool ShouldSkipTitleSoundStop(int64_t now_ms, uint32_t caller_lr) const {
    return caller_lr == kTitleResetSoundStopCaller &&
           (now_ms - movie_event_ms_.load(std::memory_order_relaxed)) < kMovieSoundStopWindowMs &&
           (now_ms - title_voice_ms_.load(std::memory_order_relaxed)) < kTitleVoiceDedupeWindowMs;
  }

  bool InSoundStopLogWindow(int64_t now_ms) const {
    return (now_ms - movie_event_ms_.load(std::memory_order_relaxed)) < kMovieSoundStopWindowMs;
  }

  bool InBootAudioLogWindow(int64_t now_ms) const {
    return (now_ms - movie_event_ms_.load(std::memory_order_relaxed)) < kBootAudioLogWindowMs;
  }

 private:
  std::atomic<int64_t> movie_event_ms_{-1000000};
  std::atomic<int64_t> title_voice_ms_{-1000000};
};

}

bool Doax2OnTitleVoiceRequest(int32_t event);
bool Doax2InBootAudioLogWindow();
