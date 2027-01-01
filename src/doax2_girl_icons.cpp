#include "doax2_girl_icons.h"

#include <algorithm>
#include <array>
#include <cctype>
#include <cmath>
#include <cstring>
#include <fstream>
#include <string>
#include <vector>

namespace doax2_mods {

namespace {

constexpr uint32_t kXpr2PayloadBytes = kGirlIconSrcSize * kGirlIconSrcSize * 4u;
constexpr uint32_t kMaxXpr2EntryBytes = 1024u * 1024u;
constexpr uint32_t kTx2dTag = 0x54583244u;

constexpr std::array<uint32_t, kGirlIconCount> kGirlBaseSprFids = {
    237u,
    225u,
    249u,
    243u,
    231u,
    219u,
    261u,
    255u,
    267u,
};

constexpr std::array<const char*, kGirlIconCount> kGirlInitials = {
    "TN",
    "KS",
    "HE",
    "LF",
    "AY",
    "HT",
    "LS",
    "CR",
    "KO",
};

constexpr std::array<std::array<float, 3>, kGirlIconCount> kGirlRgb = {{
    {0.22f, 0.56f, 0.92f},
    {0.94f, 0.45f, 0.68f},
    {0.90f, 0.87f, 0.80f},
    {0.92f, 0.76f, 0.18f},
    {0.62f, 0.34f, 0.88f},
    {0.38f, 0.76f, 0.96f},
    {0.88f, 0.24f, 0.32f},
    {0.26f, 0.28f, 0.34f},
    {0.96f, 0.54f, 0.24f},
}};

inline uint32_t ReadLe32(const uint8_t* p) noexcept {
  return static_cast<uint32_t>(p[0]) |
         (static_cast<uint32_t>(p[1]) << 8) |
         (static_cast<uint32_t>(p[2]) << 16) |
         (static_cast<uint32_t>(p[3]) << 24);
}

inline uint32_t ReadBe32(const uint8_t* p) noexcept {
  return (static_cast<uint32_t>(p[0]) << 24) |
         (static_cast<uint32_t>(p[1]) << 16) |
         (static_cast<uint32_t>(p[2]) << 8) |
         static_cast<uint32_t>(p[3]);
}

bool EqualsLowerAscii(const std::string& a, const char* b) noexcept {
  size_t i = 0;
  for (; i < a.size() && b[i] != '\0'; ++i) {
    const unsigned char ca = static_cast<unsigned char>(a[i]);
    const char la = static_cast<char>((ca >= 'A' && ca <= 'Z') ? (ca - 'A' + 'a') : ca);
    if (la != b[i]) return false;
  }
  return i == a.size() && b[i] == '\0';
}

}

uint32_t GetGirlFaceSprFid(uint8_t girl_id, uint8_t expression) noexcept {
  if (girl_id >= kGirlIconCount || expression >= kGirlIconExpressionCount) {
    return 0xFFFFFFFFu;
  }
  return kGirlBaseSprFids[girl_id] + uint32_t(expression);
}

uint32_t GetTiledOffset2D_256x32bpp(uint32_t x, uint32_t y) noexcept {
  const int32_t ix = static_cast<int32_t>(x);
  const int32_t iy = static_cast<int32_t>(y);
  const int32_t macro = ((ix >> 5) + (iy >> 5) * 8) << 9;
  const int32_t micro = ((ix & 7) + ((iy & 0xE) << 2)) << 2;
  const int32_t offset = macro + ((micro & ~0xF) << 1) + (micro & 0xF) + ((iy & 1) << 4);
  const int32_t tiled = ((offset & ~0x1FF) << 3) + ((iy & 16) << 7) + ((offset & 0x1C0) << 2) +
                        (((((iy & 8) >> 2) + (ix >> 3)) & 3) << 6) + (offset & 0x3F);
  return static_cast<uint32_t>(tiled);
}

bool DecodeGirlFaceXpr2(const uint8_t* xpr_data, size_t xpr_size, DecodedGirlIcon& out_icon) {
  out_icon = {};
  if (!xpr_data || xpr_size < 0x54u + kXpr2PayloadBytes) {
    return false;
  }
  if (std::memcmp(xpr_data, "XPR2", 4) != 0) {
    return false;
  }

  const uint32_t header_size = ReadBe32(xpr_data + 4u);
  const uint32_t data_size = ReadBe32(xpr_data + 8u);
  if (header_size < 0x48u || header_size > xpr_size - 12u) {
    return false;
  }
  const size_t data_off = 12u + size_t(header_size);
  if (data_size < kXpr2PayloadBytes || data_off > xpr_size ||
      xpr_size - data_off < kXpr2PayloadBytes) {
    return false;
  }

  const uint32_t res_count = ReadBe32(xpr_data + 12u);
  const uint32_t res_type = ReadBe32(xpr_data + 16u);
  const uint32_t res_rel_off = ReadBe32(xpr_data + 20u);
  const uint32_t res_size = ReadBe32(xpr_data + 24u);
  if (res_count < 1u || res_type != kTx2dTag || res_size < 52u) {
    return false;
  }
  if (res_rel_off > header_size || res_size > header_size - res_rel_off) {
    return false;
  }
  const size_t res_off = 12u + size_t(res_rel_off);
  if (res_off + 52u > data_off) {
    return false;
  }

  const uint32_t d0 = ReadBe32(xpr_data + res_off + 28u);
  const uint32_t d1 = ReadBe32(xpr_data + res_off + 32u);
  const uint32_t d2 = ReadBe32(xpr_data + res_off + 36u);
  const bool tiled = (d0 & 0x80000000u) != 0u;
  const uint32_t pitch = ((d0 >> 22) & 0x1FFu) * 32u;
  const uint32_t fmt = d1 & 0x3Fu;
  const uint32_t width = (d2 & 0x1FFFu) + 1u;
  const uint32_t height = ((d2 >> 13) & 0x1FFFu) + 1u;
  if (!tiled || pitch != kGirlIconSrcSize || fmt != 6u ||
      width != kGirlIconSrcSize || height != kGirlIconSrcSize) {
    return false;
  }

  const uint8_t* payload = xpr_data + data_off;
  std::vector<uint8_t> crop(size_t(kGirlIconCropW) * size_t(kGirlIconCropH) * 4u, 0u);

  for (uint32_t cy = 0; cy < kGirlIconCropH; ++cy) {
    const uint32_t sy = kGirlIconCropY + cy;
    for (uint32_t cx = 0; cx < kGirlIconCropW; ++cx) {
      const uint32_t sx = kGirlIconCropX + cx;
      const uint32_t off = GetTiledOffset2D_256x32bpp(sx, sy);
      if (off + 4u > kXpr2PayloadBytes) {
        return false;
      }
      const uint8_t* p = payload + off;
      const uint8_t a = p[0];
      const size_t dst = (size_t(cy) * size_t(kGirlIconCropW) + size_t(cx)) * 4u;
      if (a == 0u) {
        crop[dst + 0u] = 0u;
        crop[dst + 1u] = 0u;
        crop[dst + 2u] = 0u;
        crop[dst + 3u] = 0u;
      } else {
        crop[dst + 0u] = p[1];
        crop[dst + 1u] = p[2];
        crop[dst + 2u] = p[3];
        crop[dst + 3u] = a;
      }
    }
  }

  out_icon.width = kGirlIconOutW;
  out_icon.height = kGirlIconOutH;
  out_icon.rgba.assign(size_t(kGirlIconOutW) * size_t(kGirlIconOutH) * 4u, 0u);

  const uint32_t inner_w = kGirlIconOutW - 2u;
  const uint32_t inner_h = kGirlIconOutH - 2u;
  const double scale_x = double(kGirlIconCropW) / double(inner_w);
  const double scale_y = double(kGirlIconCropH) / double(inner_h);

  for (uint32_t iy = 0; iy < inner_h; ++iy) {
    const double fy0 = double(iy) * scale_y;
    const double fy1 = double(iy + 1u) * scale_y;
    const uint32_t sy0 = static_cast<uint32_t>(std::floor(fy0));
    const uint32_t sy1 = std::min<uint32_t>(kGirlIconCropH, static_cast<uint32_t>(std::ceil(fy1)));

    for (uint32_t ix = 0; ix < inner_w; ++ix) {
      const double fx0 = double(ix) * scale_x;
      const double fx1 = double(ix + 1u) * scale_x;
      const uint32_t sx0 = static_cast<uint32_t>(std::floor(fx0));
      const uint32_t sx1 = std::min<uint32_t>(kGirlIconCropW, static_cast<uint32_t>(std::ceil(fx1)));

      double sum_w = 0.0;
      double sum_a = 0.0;
      double sum_aw = 0.0;
      double sum_r = 0.0;
      double sum_g = 0.0;
      double sum_b = 0.0;

      for (uint32_t sy = sy0; sy < sy1; ++sy) {
        const double oy = std::min(fy1, double(sy + 1u)) - std::max(fy0, double(sy));
        if (oy <= 0.0) continue;
        for (uint32_t sx = sx0; sx < sx1; ++sx) {
          const double ox = std::min(fx1, double(sx + 1u)) - std::max(fx0, double(sx));
          if (ox <= 0.0) continue;
          const double w = ox * oy;
          const size_t src = (size_t(sy) * size_t(kGirlIconCropW) + size_t(sx)) * 4u;
          const double a_norm = double(crop[src + 3u]) / 255.0;
          sum_w += w;
          sum_a += w * a_norm;
          const double aw = w * a_norm;
          sum_aw += aw;
          sum_r += aw * double(crop[src + 0u]);
          sum_g += aw * double(crop[src + 1u]);
          sum_b += aw * double(crop[src + 2u]);
        }
      }

      const size_t dst = (size_t(iy + 1u) * size_t(kGirlIconOutW) + size_t(ix + 1u)) * 4u;
      const double avg_a = (sum_w > 0.0) ? (sum_a / sum_w) : 0.0;
      const uint8_t out_a = static_cast<uint8_t>(std::clamp(std::lround(avg_a * 255.0), 0l, 255l));
      if (out_a == 0u || sum_aw <= 1e-9) {
        out_icon.rgba[dst + 0u] = 0u;
        out_icon.rgba[dst + 1u] = 0u;
        out_icon.rgba[dst + 2u] = 0u;
        out_icon.rgba[dst + 3u] = 0u;
      } else {
        out_icon.rgba[dst + 0u] =
            static_cast<uint8_t>(std::clamp(std::lround(sum_r / sum_aw), 0l, 255l));
        out_icon.rgba[dst + 1u] =
            static_cast<uint8_t>(std::clamp(std::lround(sum_g / sum_aw), 0l, 255l));
        out_icon.rgba[dst + 2u] =
            static_cast<uint8_t>(std::clamp(std::lround(sum_b / sum_aw), 0l, 255l));
        out_icon.rgba[dst + 3u] = out_a;
      }
    }
  }

  return true;
}

bool LoadGirlFaceIconFromSprAfs(const std::filesystem::path& spr_afs_path,
                                uint8_t girl_id, uint8_t expression,
                                DecodedGirlIcon& out_icon) {
  out_icon = {};
  const uint32_t fid = GetGirlFaceSprFid(girl_id, expression);
  if (fid == 0xFFFFFFFFu || spr_afs_path.empty()) {
    return false;
  }

  std::error_code ec;
  const uint64_t file_size = std::filesystem::file_size(spr_afs_path, ec);
  if (ec || file_size < 16u) {
    return false;
  }

  std::ifstream in(spr_afs_path, std::ios::binary);
  if (!in) {
    return false;
  }

  uint8_t hdr[8]{};
  in.read(reinterpret_cast<char*>(hdr), 8);
  if (!in || std::memcmp(hdr, "AFS\0", 4) != 0) {
    return false;
  }

  const uint32_t count = ReadLe32(hdr + 4u);
  if (fid >= count || count > 65536u) {
    return false;
  }
  const uint64_t toc_entry_off = 8ull + uint64_t(fid) * 8ull;
  if (toc_entry_off + 8ull > file_size) {
    return false;
  }

  in.seekg(static_cast<std::streamoff>(toc_entry_off), std::ios::beg);
  uint8_t toc[8]{};
  in.read(reinterpret_cast<char*>(toc), 8);
  if (!in) {
    return false;
  }

  const uint32_t entry_off = ReadLe32(toc);
  const uint32_t entry_sz = ReadLe32(toc + 4u);
  if (entry_sz < 0x54u + kXpr2PayloadBytes || entry_sz > kMaxXpr2EntryBytes) {
    return false;
  }
  if (uint64_t(entry_off) > file_size || uint64_t(entry_sz) > file_size - uint64_t(entry_off)) {
    return false;
  }

  std::vector<uint8_t> buf(entry_sz);
  in.seekg(static_cast<std::streamoff>(entry_off), std::ios::beg);
  in.read(reinterpret_cast<char*>(buf.data()), static_cast<std::streamsize>(entry_sz));
  if (!in) {
    return false;
  }

  return DecodeGirlFaceXpr2(buf.data(), buf.size(), out_icon);
}

std::filesystem::path FindSprAfsPath(const std::filesystem::path& game_data_root) {
  if (game_data_root.empty()) {
    return {};
  }
  std::error_code ec;
  const auto direct = game_data_root / "spr.afs";
  if (std::filesystem::is_regular_file(direct, ec) && !ec) {
    return direct;
  }
  if (!std::filesystem::is_directory(game_data_root, ec) || ec) {
    return {};
  }
  for (const auto& ent : std::filesystem::directory_iterator(game_data_root, ec)) {
    if (ec) break;
    if (!ent.is_regular_file(ec) || ec) continue;
    if (EqualsLowerAscii(ent.path().filename().string(), "spr.afs")) {
      return ent.path();
    }
  }
  return {};
}

const char* GetGirlFallbackInitials(uint8_t girl_id) noexcept {
  return girl_id < kGirlIconCount ? kGirlInitials[girl_id] : "??";
}

std::array<float, 3> GetGirlFallbackRgb(uint8_t girl_id) noexcept {
  return girl_id < kGirlIconCount ? kGirlRgb[girl_id] : std::array<float, 3>{0.5f, 0.5f, 0.5f};
}

}
