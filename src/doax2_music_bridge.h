#pragma once

#include <bit>
#include <cmath>
#include <cstdint>
#include <optional>

namespace doax2 {

class MusicVolumeBridge {
 public:
  struct Update {
    float unit = 0.0f;
    float percent = 0.0f;
    bool initial_latch = false;
  };

  std::optional<Update> Sample(uint32_t raw_unit, uint32_t raw_mirror,
                               uint8_t integer_percent) {
    const float unit = std::bit_cast<float>(raw_unit);
    const float mirror = std::bit_cast<float>(raw_mirror);
    const float percent = unit * 100.0f;
    const bool coherent =
        std::isfinite(unit) && std::isfinite(mirror) && unit >= 0.0f &&
        unit <= 1.0f && std::abs(unit - mirror) <= 0.00001f &&
        integer_percent <= 100 &&
        std::abs(percent - static_cast<float>(integer_percent)) <= 0.01f;

    if (!latched_) {
      if (!coherent) {
        stable_frames_ = 0;
        return std::nullopt;
      }
      if (!baseline_valid_) {
        baseline_valid_ = true;
        baseline_raw_ = raw_unit;
      }
      const bool changed_from_baseline = raw_unit != baseline_raw_;
      if (integer_percent != 0 && stable_frames_ < 30) {
        ++stable_frames_;
      }
      if (!changed_from_baseline && stable_frames_ < 30) {
        return std::nullopt;
      }
      previous_percent_ = percent;
      latched_ = true;
      return Update{unit, percent, true};
    }

    if (coherent && std::abs(percent - previous_percent_) >= 0.01f) {
      previous_percent_ = percent;
      return Update{unit, percent, false};
    }
    return std::nullopt;
  }

 private:
  bool latched_ = false;
  float previous_percent_ = 67.0f;
  bool baseline_valid_ = false;
  uint32_t baseline_raw_ = 0;
  uint8_t stable_frames_ = 0;
};

}

void Doax2ProbeMusicSetting(uint8_t* base);
