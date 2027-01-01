#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <vector>

namespace doax2_mods {

inline constexpr uint32_t kGirlIconCount = 9u;
inline constexpr uint32_t kGirlIconExpressionCount = 3u;
inline constexpr uint32_t kGirlIconSrcSize = 256u;
inline constexpr uint32_t kGirlIconCropX = 46u;
inline constexpr uint32_t kGirlIconCropY = 30u;
inline constexpr uint32_t kGirlIconCropW = 170u;
inline constexpr uint32_t kGirlIconCropH = 202u;
inline constexpr uint32_t kGirlIconOutW = 84u;
inline constexpr uint32_t kGirlIconOutH = 100u;
inline constexpr float kGirlIconNaturalAspect =
    static_cast<float>(kGirlIconCropW) / static_cast<float>(kGirlIconCropH);

struct DecodedGirlIcon {
  uint32_t width = 0;
  uint32_t height = 0;
  std::vector<uint8_t> rgba;
};

uint32_t GetGirlFaceSprFid(uint8_t girl_id, uint8_t expression) noexcept;
uint32_t GetTiledOffset2D_256x32bpp(uint32_t x, uint32_t y) noexcept;
bool DecodeGirlFaceXpr2(const uint8_t* xpr_data, size_t xpr_size, DecodedGirlIcon& out_icon);
bool LoadGirlFaceIconFromSprAfs(const std::filesystem::path& spr_afs_path,
                                uint8_t girl_id, uint8_t expression,
                                DecodedGirlIcon& out_icon);
std::filesystem::path FindSprAfsPath(const std::filesystem::path& game_data_root);
const char* GetGirlFallbackInitials(uint8_t girl_id) noexcept;
std::array<float, 3> GetGirlFallbackRgb(uint8_t girl_id) noexcept;

}
