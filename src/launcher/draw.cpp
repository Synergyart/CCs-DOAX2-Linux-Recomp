#include "launcher/draw.h"

#include <pango/pangocairo.h>

#include <cmath>
#include <unordered_map>
#include <utility>

#include "doax2_girl_icons.h"

namespace doax2_launcher {

namespace {

constexpr const char* kDisplayFontStack =
    "Open Sans, Noto Sans, Liberation Sans, Nimbus Sans, DejaVu Sans, Sans";
constexpr const char* kBodyFontStack =
    "Adwaita Sans, Noto Sans, Liberation Sans, DejaVu Sans, Sans";

void AddStop(cairo_pattern_t* pat, double offset, Color c) {
  cairo_pattern_add_color_stop_rgba(pat, offset, c.r / 255.0, c.g / 255.0, c.b / 255.0,
                                    c.a / 255.0);
}

void SetThreeStopVerticalGradient(cairo_t* cr, double y0, double y1, Color top, Color mid,
                                  Color bot, double mid_stop = 0.52) {
  cairo_pattern_t* pat = cairo_pattern_create_linear(0.0, y0, 0.0, y1);
  AddStop(pat, 0.0, top);
  AddStop(pat, mid_stop, mid);
  AddStop(pat, 1.0, bot);
  cairo_set_source(cr, pat);
  cairo_pattern_destroy(pat);
}

void StrokeRounded(cairo_t* cr, const RectF& r, double rad, Color c, double width) {
  RoundedRectPath(cr, r, rad);
  SetSourceColor(cr, c);
  cairo_set_line_width(cr, width);
  cairo_stroke(cr);
}

void FillRounded(cairo_t* cr, const RectF& r, double rad, Color c) {
  RoundedRectPath(cr, r, rad);
  SetSourceColor(cr, c);
  cairo_fill(cr);
}

void EllipsePath(cairo_t* cr, double cx, double cy, double rx, double ry) {
  cairo_new_path(cr);
  cairo_save(cr);
  cairo_translate(cr, cx, cy);
  cairo_scale(cr, std::max(0.5, rx), std::max(0.5, ry));
  cairo_arc(cr, 0.0, 0.0, 1.0, 0.0, 2.0 * kPi);
  cairo_close_path(cr);
  cairo_restore(cr);
}

void DrawGlassShadow(cairo_t* cr, const RectF& r, double radius, double spread_y) {
  FillRounded(cr, RectF{r.x + 1.5, r.y + spread_y, r.w, r.h}, radius, Color{56, 4, 8, 16});
  FillRounded(cr, RectF{r.x + 0.8, r.y + spread_y * 0.52, r.w, r.h}, radius, Color{84, 4, 8, 18});
}

struct PremulColor {
  double r = 0.0;
  double g = 0.0;
  double b = 0.0;
  double a = 0.0;
};

PremulColor ToPremul(Color c) {
  const double a = static_cast<double>(c.a) / 255.0;
  return {static_cast<double>(c.r) / 255.0 * a, static_cast<double>(c.g) / 255.0 * a,
          static_cast<double>(c.b) / 255.0 * a, a};
}

PremulColor LerpPremul(PremulColor p, PremulColor q, double t) {
  const double u = std::clamp(t, 0.0, 1.0);
  return {p.r + (q.r - p.r) * u, p.g + (q.g - p.g) * u, p.b + (q.b - p.b) * u,
          p.a + (q.a - p.a) * u};
}

PremulColor OverPremul(PremulColor src, PremulColor dst) {
  const double inv = 1.0 - src.a;
  return {src.r + inv * dst.r, src.g + inv * dst.g, src.b + inv * dst.b, src.a + inv * dst.a};
}

void AddPremulStop(cairo_pattern_t* pat, double offset, PremulColor p) {
  const double a = std::clamp(p.a, 0.0, 1.0);
  if (a <= 1e-6) {
    cairo_pattern_add_color_stop_rgba(pat, offset, 0.0, 0.0, 0.0, 0.0);
  } else {
    cairo_pattern_add_color_stop_rgba(pat, offset, std::clamp(p.r / a, 0.0, 1.0),
                                      std::clamp(p.g / a, 0.0, 1.0),
                                      std::clamp(p.b / a, 0.0, 1.0), a);
  }
}

void FillGlassSurface(cairo_t* cr, const RectF& r, double radius, Color top, Color mid, Color bot,
                      double mid_stop, double sheen_h, std::uint8_t sheen_top_a,
                      std::uint8_t sheen_mid_a, Color bounce = Color{0, 0, 0, 0}) {
  const double h = std::max(1.0, r.h);
  const double u_s0 = std::clamp(1.0 / h, 0.0, 1.0);
  const double u_s2 = std::clamp(sheen_h / h, u_s0, 1.0);
  const double u_s1 = u_s0 + 0.62 * (u_s2 - u_s0);
  const double ms = std::clamp(mid_stop, 0.01, 0.99);
  const PremulColor p_top = ToPremul(top);
  const PremulColor p_mid = ToPremul(mid);
  const PremulColor p_bot = ToPremul(bot);
  const PremulColor p_s0 = ToPremul(Color{sheen_top_a, 255, 255, 255});
  const PremulColor p_s1 = ToPremul(Color{sheen_mid_a, 232, 244, 255});
  const PremulColor p_b1 = ToPremul(bounce);
  const bool has_sheen = sheen_h > 1.0 && (sheen_top_a > 0 || sheen_mid_a > 0);
  const bool has_bounce = bounce.a > 0;

  auto eval_base = [&](double u) -> PremulColor {
    if (u <= ms) return LerpPremul(p_top, p_mid, u / ms);
    return LerpPremul(p_mid, p_bot, (u - ms) / (1.0 - ms));
  };
  auto eval_sheen = [&](double u) -> PremulColor {
    if (!has_sheen || u >= u_s2) return {};
    if (u <= u_s0) return p_s0;
    if (u <= u_s1) return LerpPremul(p_s0, p_s1, (u - u_s0) / std::max(1e-6, u_s1 - u_s0));
    return LerpPremul(p_s1, PremulColor{}, (u - u_s1) / std::max(1e-6, u_s2 - u_s1));
  };
  auto eval_bounce = [&](double u) -> PremulColor {
    if (!has_bounce || u <= 0.68) return {};
    return LerpPremul(PremulColor{}, p_b1, (u - 0.68) / 0.32);
  };

  std::array<double, 12> stops{};
  std::size_t n = 0;
  auto push = [&](double u) {
    if (n < stops.size()) stops[n++] = std::clamp(u, 0.0, 1.0);
  };
  push(0.0);
  push(ms);
  push(1.0);
  if (has_sheen) {
    push(u_s0);
    push(0.5 * (u_s0 + u_s1));
    push(u_s1);
    push(0.5 * (u_s1 + u_s2));
    push(u_s2);
  }
  if (has_bounce) {
    push(0.68);
    push(0.84);
  }
  std::sort(stops.begin(), stops.begin() + static_cast<std::ptrdiff_t>(n));

  cairo_pattern_t* pat = cairo_pattern_create_linear(0.0, r.y, 0.0, r.y + r.h);
  double prev = -1.0;
  for (std::size_t i = 0; i < n; ++i) {
    if (prev >= 0.0 && stops[i] - prev < 1e-4) continue;
    prev = stops[i];
    const PremulColor out =
        OverPremul(eval_bounce(prev), OverPremul(eval_sheen(prev), eval_base(prev)));
    AddPremulStop(pat, prev, out);
  }
  RoundedRectPath(cr, r, radius);
  cairo_set_source(cr, pat);
  cairo_fill(cr);
  cairo_pattern_destroy(pat);
}

void DrawFocusHalo(cairo_t* cr, const RectF& r, double radius) {
  StrokeRounded(cr, RectF{r.x - 3.5, r.y - 3.5, r.w + 7.0, r.h + 7.0}, radius + 3.5,
                Color{108, 92, 198, 255}, 4.5);
  StrokeRounded(cr, RectF{r.x - 2.0, r.y - 2.0, r.w + 4.0, r.h + 4.0}, radius + 2.0,
                Color{236, 224, 246, 255}, 2.0);
}

void DrawGlossyOrb(cairo_t* cr, double cx, double cy, double rad, Color base, bool specular_dome) {
  cairo_arc(cr, cx, cy + 1.6, rad, 0.0, 2.0 * kPi);
  SetSourceColor(cr, Color{112, 4, 8, 16});
  cairo_fill(cr);
  cairo_pattern_t* orb =
      cairo_pattern_create_radial(cx - rad * 0.28, cy - rad * 0.34, rad * 0.08, cx, cy, rad);
  AddStop(orb, 0.0, Lighter(base, 0.45));
  AddStop(orb, 0.58, base);
  AddStop(orb, 1.0, Darker(base, 0.42));
  cairo_arc(cr, cx, cy, rad, 0.0, 2.0 * kPi);
  cairo_set_source(cr, orb);
  cairo_fill(cr);
  cairo_pattern_destroy(orb);
  if (specular_dome && rad > 2.5) {
    EllipsePath(cr, cx, cy - rad * 0.45, rad * 0.68, rad * 0.39);
    SetVerticalGradient(cr, cy - rad, cy - rad * 0.05, Color{176, 255, 255, 255},
                        Color{12, 255, 255, 255});
    cairo_fill(cr);
  }
}

struct PangoStyleCache {
  std::unordered_map<std::uint64_t, PangoFontDescription*> fonts;
  std::unordered_map<int, PangoAttrList*> spacings;

  ~PangoStyleCache() {
    for (auto& [k, v] : fonts) {
      (void)k;
      if (v) pango_font_description_free(v);
    }
    for (auto& [k, v] : spacings) {
      (void)k;
      if (v) pango_attr_list_unref(v);
    }
  }

  PangoFontDescription* Font(TextStyle style, double size) {
    const std::uint64_t sz_key =
        static_cast<std::uint64_t>(std::max(1l, std::lround(size * 20.0)));
    const std::uint64_t key = (static_cast<std::uint64_t>(style) << 32) | sz_key;
    if (auto it = fonts.find(key); it != fonts.end()) return it->second;
    PangoFontDescription* desc = pango_font_description_from_string(
        style == TextStyle::kNormal ? kBodyFontStack : kDisplayFontStack);
    pango_font_description_set_weight(
        desc, style == TextStyle::kExtraBoldItalic ? PANGO_WEIGHT_ULTRABOLD
              : style == TextStyle::kNormal        ? PANGO_WEIGHT_NORMAL
                                                   : PANGO_WEIGHT_BOLD);
    pango_font_description_set_style(
        desc, (style == TextStyle::kBoldItalic || style == TextStyle::kExtraBoldItalic)
                  ? PANGO_STYLE_ITALIC
                  : PANGO_STYLE_NORMAL);
    pango_font_description_set_absolute_size(desc, size * 0.86 * PANGO_SCALE);
    fonts.emplace(key, desc);
    return desc;
  }

  PangoAttrList* LetterSpacing(double letter_spacing_pt) {
    const int key = static_cast<int>(std::lround(letter_spacing_pt * PANGO_SCALE));
    if (auto it = spacings.find(key); it != spacings.end()) return it->second;
    PangoAttrList* attrs = pango_attr_list_new();
    pango_attr_list_insert(attrs, pango_attr_letter_spacing_new(key));
    spacings.emplace(key, attrs);
    return attrs;
  }
};

PangoLayout* MakeStyledLayout(cairo_t* cr, const std::string& text, double size, TextStyle style,
                              double wrap_width, HAlign halign, bool single_line,
                              double letter_spacing_pt) {
  static PangoStyleCache style_cache;
  PangoLayout* layout = pango_cairo_create_layout(cr);
  pango_layout_set_font_description(layout, style_cache.Font(style, size));
  if (letter_spacing_pt > 0.01) {
    pango_layout_set_attributes(layout, style_cache.LetterSpacing(letter_spacing_pt));
  }
  pango_layout_set_text(layout, text.c_str(), static_cast<int>(text.size()));
  pango_layout_set_alignment(
      layout, halign == HAlign::kCenter ? PANGO_ALIGN_CENTER
              : halign == HAlign::kFar  ? PANGO_ALIGN_RIGHT
                                        : PANGO_ALIGN_LEFT);
  if (wrap_width > 0.0) {
    pango_layout_set_width(layout, static_cast<int>(std::round(wrap_width * PANGO_SCALE)));
    if (single_line) {
      pango_layout_set_ellipsize(layout, PANGO_ELLIPSIZE_END);
      pango_layout_set_single_paragraph_mode(layout, TRUE);
    } else {
      pango_layout_set_wrap(layout, PANGO_WRAP_WORD_CHAR);
    }
  }
  return layout;
}

struct ScaledSurfaceCache {
  struct Entry {
    int mode = 0;
    int dev_w = 0;
    int dev_h = 0;
    cairo_surface_t* surface = nullptr;
  };
  std::vector<Entry> entries;

  ~ScaledSurfaceCache() {
    for (auto& e : entries) {
      if (e.surface) cairo_surface_destroy(e.surface);
    }
  }
};

cairo_user_data_key_t kScaledSurfaceCacheKey{};

void DestroyScaledSurfaceCache(void* data) { delete static_cast<ScaledSurfaceCache*>(data); }

cairo_surface_t* GetScaledImageSurface(const LoadedImage& img, int mode, int dev_w, int dev_h) {
  if (!img.surface || img.width <= 0 || img.height <= 0 || dev_w <= 0 || dev_h <= 0) {
    return nullptr;
  }
  auto* cache = static_cast<ScaledSurfaceCache*>(
      cairo_surface_get_user_data(img.surface, &kScaledSurfaceCacheKey));
  if (!cache) {
    cache = new ScaledSurfaceCache();
    if (cairo_surface_set_user_data(img.surface, &kScaledSurfaceCacheKey, cache,
                                    DestroyScaledSurfaceCache) != CAIRO_STATUS_SUCCESS) {
      delete cache;
      return nullptr;
    }
  }
  for (const auto& e : cache->entries) {
    if (e.mode == mode && e.dev_w == dev_w && e.dev_h == dev_h && e.surface) return e.surface;
  }
  if (cache->entries.size() >= 4) {
    if (cache->entries.front().surface) cairo_surface_destroy(cache->entries.front().surface);
    cache->entries.erase(cache->entries.begin());
  }
  const cairo_format_t src_fmt = cairo_surface_get_type(img.surface) == CAIRO_SURFACE_TYPE_IMAGE
                                     ? cairo_image_surface_get_format(img.surface)
                                     : CAIRO_FORMAT_ARGB32;
  const cairo_format_t fmt = src_fmt == CAIRO_FORMAT_RGB24 ? CAIRO_FORMAT_RGB24 : CAIRO_FORMAT_ARGB32;
  cairo_surface_t* surf = cairo_image_surface_create(fmt, dev_w, dev_h);
  if (cairo_surface_status(surf) != CAIRO_STATUS_SUCCESS) {
    cairo_surface_destroy(surf);
    return nullptr;
  }
  cairo_t* bcr = cairo_create(surf);
  cairo_set_operator(bcr, CAIRO_OPERATOR_SOURCE);
  const double iw = static_cast<double>(img.width);
  const double ih = static_cast<double>(img.height);
  if (mode == 0) {
    cairo_scale(bcr, static_cast<double>(dev_w) / iw, static_cast<double>(dev_h) / ih);
  } else {
    const double sc = std::max(static_cast<double>(dev_w) / iw, static_cast<double>(dev_h) / ih);
    const double dw = iw * sc;
    const double dh = ih * sc;
    cairo_translate(bcr, (static_cast<double>(dev_w) - dw) * 0.5,
                    (static_cast<double>(dev_h) - dh) * 0.5);
    cairo_scale(bcr, sc, sc);
  }
  cairo_set_source_surface(bcr, img.surface, 0.0, 0.0);
  cairo_pattern_set_filter(cairo_get_source(bcr), CAIRO_FILTER_BEST);
  cairo_paint(bcr);
  cairo_destroy(bcr);
  cache->entries.push_back({mode, dev_w, dev_h, surf});
  return surf;
}

bool IntersectsClip(cairo_t* cr, const RectF& r, double pad = 12.0) {
  double x0 = 0.0;
  double y0 = 0.0;
  double x1 = 0.0;
  double y1 = 0.0;
  cairo_clip_extents(cr, &x0, &y0, &x1, &y1);
  return (r.x + r.w + pad) > x0 && (r.x - pad) < x1 && (r.y + r.h + pad) > y0 && (r.y - pad) < y1;
}

bool GetAxisAlignedDeviceScale(cairo_t* cr, double& sx_px, double& sy_px) {
  cairo_matrix_t m{};
  cairo_get_matrix(cr, &m);
  double dsx = 1.0;
  double dsy = 1.0;
  cairo_surface_get_device_scale(cairo_get_target(cr), &dsx, &dsy);
  if (std::abs(m.xy) < 1e-6 && std::abs(m.yx) < 1e-6 && m.xx > 0.0 && m.yy > 0.0 && dsx > 0.0 &&
      dsy > 0.0) {
    sx_px = m.xx * dsx;
    sy_px = m.yy * dsy;
    return true;
  }
  return false;
}

struct ChromeCacheKey {
  int kind = 0;
  int dev_w = 0;
  int dev_h = 0;
  int p1 = 0;
  int p2 = 0;
  int p3 = 0;

  bool operator==(const ChromeCacheKey& o) const = default;
};

struct ChromeSurfaceCache {
  struct Entry {
    ChromeCacheKey key;
    int sx_key = 0;
    int sy_key = 0;
    int pad_key = 0;
    int surf_w = 0;
    int surf_h = 0;
    cairo_surface_t* surface = nullptr;
  };
  std::size_t max_entries = 32;
  std::vector<Entry> entries;

  explicit ChromeSurfaceCache(std::size_t cap) : max_entries(cap) {}
  ~ChromeSurfaceCache() {
    for (auto& e : entries) {
      if (e.surface) cairo_surface_destroy(e.surface);
    }
  }

  template <typename RenderFn>
  bool DrawCached(cairo_t* cr, const ChromeCacheKey& key, double x, double y, double w, double h,
                  double pad, double sx_px, double sy_px, RenderFn&& render) {
    const int surf_w = static_cast<int>(std::ceil((w + pad * 2.0) * sx_px));
    const int surf_h = static_cast<int>(std::ceil((h + pad * 2.0) * sy_px));
    if (surf_w <= 0 || surf_h <= 0 || surf_w > 3840 || surf_h > 2200) return false;
    const int sx_key = std::max(1, static_cast<int>(std::lround(sx_px * 1000.0)));
    const int sy_key = std::max(1, static_cast<int>(std::lround(sy_px * 1000.0)));
    const int pad_key = static_cast<int>(std::lround(pad * 100.0));

    cairo_surface_t* surf = nullptr;
    for (std::size_t i = 0; i < entries.size(); ++i) {
      if (entries[i].key == key && entries[i].sx_key == sx_key && entries[i].sy_key == sy_key &&
          entries[i].pad_key == pad_key && entries[i].surf_w == surf_w &&
          entries[i].surf_h == surf_h && entries[i].surface) {
        surf = entries[i].surface;
        if (i + 1 < entries.size()) {
          Entry moved = entries[i];
          entries.erase(entries.begin() + static_cast<std::ptrdiff_t>(i));
          entries.push_back(moved);
        }
        break;
      }
    }
    if (!surf) {
      if (entries.size() >= max_entries) {
        if (entries.front().surface) cairo_surface_destroy(entries.front().surface);
        entries.erase(entries.begin());
      }
      surf = cairo_image_surface_create(CAIRO_FORMAT_ARGB32, surf_w, surf_h);
      if (cairo_surface_status(surf) != CAIRO_STATUS_SUCCESS) {
        cairo_surface_destroy(surf);
        return false;
      }
      cairo_t* bcr = cairo_create(surf);
      cairo_scale(bcr, sx_px, sy_px);
      render(bcr, RectF{pad, pad, w, h});
      cairo_destroy(bcr);
      entries.push_back({key, sx_key, sy_key, pad_key, surf_w, surf_h, surf});
    }

    cairo_save(cr);
    cairo_translate(cr, x - pad, y - pad);
    cairo_scale(cr, 1.0 / sx_px, 1.0 / sy_px);
    cairo_set_source_surface(cr, surf, 0.0, 0.0);
    cairo_pattern_set_filter(cairo_get_source(cr), CAIRO_FILTER_BILINEAR);
    cairo_paint(cr);
    cairo_restore(cr);
    return true;
  }
};

ChromeSurfaceCache& SmallChromeCache() {
  static ChromeSurfaceCache cache(48);
  return cache;
}

ChromeSurfaceCache& LargeChromeCache() {
  static ChromeSurfaceCache cache(12);
  return cache;
}

struct PortraitBubbleCache {
  struct Entry {
    const GirlPortraitCache* owner = nullptr;
    std::uint64_t generation = 0;
    int girl_id = -1;
    int dev_w = 0;
    int dev_h = 0;
    int sx_key = 0;
    int sy_key = 0;
    bool active_ring = false;
    cairo_surface_t* surface = nullptr;
  };
  static constexpr double kPad = 8.0;
  std::vector<Entry> entries;

  ~PortraitBubbleCache() {
    for (auto& e : entries) {
      if (e.surface) cairo_surface_destroy(e.surface);
    }
  }

  cairo_surface_t* Get(const GirlPortraitCache* owner, std::uint64_t generation, int girl_id,
                       const RectF& oval_rect, double sx_px, double sy_px, bool active_ring) {
    const int dev_w = std::max(4, static_cast<int>(std::lround(oval_rect.w * sx_px)));
    const int dev_h = std::max(4, static_cast<int>(std::lround(oval_rect.h * sy_px)));
    const int sx_key = std::max(1, static_cast<int>(std::lround(sx_px * 1000.0)));
    const int sy_key = std::max(1, static_cast<int>(std::lround(sy_px * 1000.0)));
    for (const auto& e : entries) {
      if (e.owner == owner && e.generation == generation && e.girl_id == girl_id &&
          e.dev_w == dev_w && e.dev_h == dev_h && e.sx_key == sx_key && e.sy_key == sy_key &&
          e.active_ring == active_ring && e.surface) {
        return e.surface;
      }
    }
    if (entries.size() >= 24) {
      if (entries.front().surface) cairo_surface_destroy(entries.front().surface);
      entries.erase(entries.begin());
    }
    const int surf_w =
        std::max(8, static_cast<int>(std::ceil((oval_rect.w + kPad * 2.0) * sx_px)));
    const int surf_h =
        std::max(8, static_cast<int>(std::ceil((oval_rect.h + kPad * 2.0) * sy_px)));
    cairo_surface_t* surf = cairo_image_surface_create(CAIRO_FORMAT_ARGB32, surf_w, surf_h);
    if (cairo_surface_status(surf) != CAIRO_STATUS_SUCCESS) {
      cairo_surface_destroy(surf);
      return nullptr;
    }
    cairo_t* cr = cairo_create(surf);
    cairo_scale(cr, sx_px, sy_px);
    const RectF local{kPad, kPad, oval_rect.w, oval_rect.h};
    const double cx = local.x + local.w * 0.5;
    const double cy = local.y + local.h * 0.5;
    const double rx = local.w * 0.5;
    const double ry = local.h * 0.5;

    EllipsePath(cr, cx + 2.5, cy + 5.0, rx, ry);
    SetSourceColor(cr, Color{72, 6, 8, 18});
    cairo_fill(cr);
    EllipsePath(cr, cx + 1.2, cy + 2.5, rx, ry);
    SetSourceColor(cr, Color{102, 6, 8, 18});
    cairo_fill(cr);

    cairo_save(cr);
    EllipsePath(cr, cx, cy, rx, ry);
    cairo_clip(cr);
    SetVerticalGradient(cr, local.y, local.y + local.h, Color{232, 212, 218, 234},
                        Color{240, 122, 130, 156});
    cairo_rectangle(cr, local.x, local.y, local.w, local.h);
    cairo_fill(cr);

    const LoadedImage* img =
        owner ? &owner->portraits[static_cast<std::size_t>(girl_id)] : nullptr;
    if (img && img->surface && img->width > 0 && img->height > 0) {
      const double sc = std::max(local.w / static_cast<double>(img->width),
                                 local.h / static_cast<double>(img->height)) *
                        1.05;
      const double dw = static_cast<double>(img->width) * sc;
      const double dh = static_cast<double>(img->height) * sc;
      DrawImageFit(cr, *img, RectF{cx - dw * 0.5, local.y + (local.h - dh) * 0.34, dw, dh});
    } else {
      const auto rgb = doax2_mods::GetGirlFallbackRgb(static_cast<std::uint8_t>(girl_id));
      const Color base{240, static_cast<std::uint8_t>(std::lround(rgb[0] * 255.0f)),
                       static_cast<std::uint8_t>(std::lround(rgb[1] * 255.0f)),
                       static_cast<std::uint8_t>(std::lround(rgb[2] * 255.0f))};
      cairo_pattern_t* orb = cairo_pattern_create_radial(
          cx - rx * 0.25, cy - ry * 0.30, rx * 0.12, cx, cy, std::max(rx, ry) * 1.15);
      AddStop(orb, 0.0, Lighter(base, 0.38));
      AddStop(orb, 0.62, base);
      AddStop(orb, 1.0, Darker(base, 0.36));
      cairo_set_source(cr, orb);
      cairo_rectangle(cr, local.x, local.y, local.w, local.h);
      cairo_fill(cr);
      cairo_pattern_destroy(orb);
      DrawStyledText(cr, doax2_mods::GetGirlFallbackInitials(static_cast<std::uint8_t>(girl_id)),
                     local, local.h * 0.34, TextStyle::kExtraBoldItalic, kTextPrimary,
                     HAlign::kCenter, VAlign::kCenter, true);
    }

    cairo_pattern_t* dome = cairo_pattern_create_radial(
        cx - rx * 0.36, cy - ry * 0.44, rx * 0.04, cx - rx * 0.18, cy - ry * 0.22,
        std::max(rx, ry) * 0.95);
    AddStop(dome, 0.0, Color{148, 255, 255, 255});
    AddStop(dome, 0.36, Color{40, 255, 255, 255});
    AddStop(dome, 1.0, Color{0, 255, 255, 255});
    cairo_set_source(cr, dome);
    cairo_rectangle(cr, local.x, local.y, local.w, local.h);
    cairo_fill(cr);
    cairo_pattern_destroy(dome);

    cairo_pattern_t* glow = cairo_pattern_create_radial(
        cx + rx * 0.32, cy + ry * 0.48, rx * 0.05, cx + rx * 0.20, cy + ry * 0.34,
        std::max(rx, ry) * 0.72);
    AddStop(glow, 0.0, Color{82, 224, 242, 255});
    AddStop(glow, 1.0, Color{0, 224, 242, 255});
    cairo_set_source(cr, glow);
    cairo_rectangle(cr, local.x, local.y, local.w, local.h);
    cairo_fill(cr);
    cairo_pattern_destroy(glow);
    cairo_restore(cr);

    if (active_ring) {
      EllipsePath(cr, cx, cy, rx + 2.4, ry + 2.4);
      SetSourceColor(cr, Color{140, 88, 194, 255});
      cairo_set_line_width(cr, 4.0);
      cairo_stroke(cr);
    }
    EllipsePath(cr, cx, cy, rx + 0.8, ry + 0.8);
    SetSourceColor(cr, Color{170, 14, 18, 30});
    cairo_set_line_width(cr, 1.4);
    cairo_stroke(cr);
    EllipsePath(cr, cx, cy, rx, ry);
    SetThreeStopVerticalGradient(cr, local.y, local.y + local.h, Color{248, 252, 255, 255},
                                 Color{205, 190, 206, 228}, Color{236, 232, 244, 255}, 0.48);
    cairo_set_line_width(cr, 2.3);
    cairo_stroke(cr);

    cairo_destroy(cr);
    entries.push_back({owner, generation, girl_id, dev_w, dev_h, sx_key, sy_key, active_ring, surf});
    return surf;
  }
};

void DriftwoodContourPath(cairo_t* cr, double x, double y, double w, double h) {
  auto px = [x, w](double u) { return x + u * w; };
  auto py = [y, h](double v) { return y + v * h; };
  cairo_new_path(cr);
  cairo_move_to(cr, px(0.02), py(0.36));
  cairo_curve_to(cr, px(0.06), py(0.24), px(0.14), py(0.18), px(0.22), py(0.15));
  cairo_curve_to(cr, px(0.36), py(0.10), px(0.52), py(0.14), px(0.66), py(0.10));
  cairo_curve_to(cr, px(0.73), py(0.08), px(0.76), py(0.15), px(0.81), py(0.11));
  cairo_curve_to(cr, px(0.88), py(0.05), px(0.95), py(0.06), px(0.995), py(0.12));
  cairo_curve_to(cr, px(0.97), py(0.24), px(0.91), py(0.32), px(0.86), py(0.41));
  cairo_curve_to(cr, px(0.91), py(0.46), px(0.96), py(0.52), px(0.94), py(0.60));
  cairo_curve_to(cr, px(0.90), py(0.72), px(0.85), py(0.84), px(0.78), py(0.89));
  cairo_curve_to(cr, px(0.62), py(0.94), px(0.44), py(0.91), px(0.28), py(0.92));
  cairo_curve_to(cr, px(0.18), py(0.92), px(0.11), py(0.86), px(0.05), py(0.78));
  cairo_curve_to(cr, px(0.08), py(0.68), px(0.04), py(0.60), px(0.005), py(0.53));
  cairo_curve_to(cr, px(0.04), py(0.47), px(0.05), py(0.42), px(0.02), py(0.36));
  cairo_close_path(cr);
}

struct DriftwoodSurfaceCache {
  struct Entry {
    int w = 0;
    int h = 0;
    cairo_surface_t* surface = nullptr;
  };
  static constexpr double kPad = 14.0;
  std::vector<Entry> entries;

  ~DriftwoodSurfaceCache() {
    for (auto& e : entries) {
      if (e.surface) cairo_surface_destroy(e.surface);
    }
  }

  cairo_surface_t* Get(int w, int h) {
    for (const auto& e : entries) {
      if (e.w == w && e.h == h && e.surface) return e.surface;
    }
    if (entries.size() >= 8) {
      if (entries.front().surface) cairo_surface_destroy(entries.front().surface);
      entries.erase(entries.begin());
    }
    const int sw = w + static_cast<int>(kPad * 2.0);
    const int sh = h + static_cast<int>(kPad * 2.0);
    cairo_surface_t* surf = cairo_image_surface_create(CAIRO_FORMAT_ARGB32, sw * 2, sh * 2);
    if (cairo_surface_status(surf) != CAIRO_STATUS_SUCCESS) {
      cairo_surface_destroy(surf);
      return nullptr;
    }
    cairo_surface_set_device_scale(surf, 2.0, 2.0);
    cairo_t* cr = cairo_create(surf);
    const double dw = static_cast<double>(w);
    const double dh = static_cast<double>(h);
    const double ox = kPad;
    const double oy = kPad;

    DriftwoodContourPath(cr, ox + 3.0, oy + 6.0, dw, dh);
    SetSourceColor(cr, Color{72, 10, 10, 14});
    cairo_fill(cr);
    DriftwoodContourPath(cr, ox + 1.5, oy + 3.0, dw, dh);
    SetSourceColor(cr, Color{110, 14, 12, 14});
    cairo_fill(cr);

    cairo_save(cr);
    DriftwoodContourPath(cr, ox, oy, dw, dh);
    cairo_clip(cr);
    SetThreeStopVerticalGradient(cr, oy, oy + dh, kDriftwoodLight, kDriftwoodMid, kDriftwoodDark,
                                 0.54);
    cairo_rectangle(cr, ox, oy, dw, dh);
    cairo_fill(cr);

    cairo_pattern_t* bleach = cairo_pattern_create_linear(ox, oy, ox + dw, oy);
    AddStop(bleach, 0.0, Color{72, 64, 56, 46});
    AddStop(bleach, 0.30, Color{56, 224, 214, 194});
    AddStop(bleach, 0.68, Color{42, 204, 194, 174});
    AddStop(bleach, 1.0, Color{86, 62, 52, 42});
    cairo_set_source(cr, bleach);
    cairo_rectangle(cr, ox, oy, dw, dh);
    cairo_fill(cr);
    cairo_pattern_destroy(bleach);

    for (int i = 0; i < 18; ++i) {
      const double base_y = oy + (static_cast<double>(i) + 0.5) / 18.0 * dh;
      const double amp = 1.6 + std::fmod(i * 1.37, 2.8);
      const double phase = i * 0.92;
      cairo_new_path(cr);
      for (int s = 0; s <= 24; ++s) {
        const double u = static_cast<double>(s) / 24.0;
        const double gy =
            base_y + std::sin(u * kPi * 2.5 + phase) * amp + std::cos(u * kPi * 5.0 - phase) * 0.8;
        s == 0 ? cairo_move_to(cr, ox + u * dw, gy) : cairo_line_to(cr, ox + u * dw, gy);
      }
      SetSourceColor(cr, i % 3 == 1
                             ? Color{68, 232, 224, 206}
                             : WithAlpha(kDriftwoodGrain,
                                         static_cast<std::uint8_t>(72 + (i % 4) * 20)));
      cairo_set_line_width(cr, i % 3 == 1 ? 1.15 : 1.35 + (i % 2) * 0.7);
      cairo_stroke(cr);
    }

    for (const auto& k : std::array<std::pair<double, double>, 2>{{{0.22, 0.56}, {0.76, 0.36}}}) {
      for (int r = 1; r <= 3; ++r) {
        EllipsePath(cr, ox + k.first * dw, oy + k.second * dh, 8.0 * r, 2.6 * r);
        SetSourceColor(cr, Color{58, 42, 34, 28});
        cairo_set_line_width(cr, 1.1);
        cairo_stroke(cr);
      }
    }

    SetThreeStopVerticalGradient(cr, oy, oy + dh, Color{76, 250, 242, 224}, Color{0, 128, 120, 110},
                                 Color{122, 20, 15, 10}, 0.50);
    cairo_rectangle(cr, ox, oy, dw, dh);
    cairo_fill(cr);
    cairo_restore(cr);

    DriftwoodContourPath(cr, ox, oy, dw, dh);
    SetSourceColor(cr, Color{168, 32, 26, 20});
    cairo_set_line_width(cr, 1.35);
    cairo_stroke(cr);

    cairo_destroy(cr);
    entries.push_back({w, h, surf});
    return surf;
  }
};

struct PillColors {
  Color top, mid, bot, bounce, outer, rim_top, rim_bot;
};

PillColors ResolvePillColors(ButtonStyle style, double raw_anim, double active_t) {
  switch (style) {
    case ButtonStyle::kAccent:
      return {Lighter(kPlayGreenTop, 0.16 * raw_anim), Lighter(kPlayGreenMid, 0.14 * raw_anim),
              Lighter(kPlayGreenBot, 0.12 * raw_anim), kPlayGreenBounce, kPlayGreenOuter,
              Color{245, 232, 255, 224}, Color{195, 160, 235, 145}};
    case ButtonStyle::kDanger:
      return {Lighter(kDangerTop, 0.16 * raw_anim), Lighter(kDangerMid, 0.14 * raw_anim),
              Lighter(kDangerBot, 0.12 * raw_anim), Color{120, 255, 165, 170}, kDangerOuter,
              Color{240, 255, 224, 226}, Color{180, 220, 140, 148}};
    case ButtonStyle::kSelected:
      return {Lighter(kPillBlueTop, 0.14 * raw_anim), Lighter(kPillBlueMid, 0.12 * raw_anim),
              Lighter(kPillBlueBot, 0.10 * raw_anim), kPillBlueBounce, kPillBlueOuter,
              kPillBlueRim, Color{195, 145, 212, 255}};
    case ButtonStyle::kUnselected:
      return {MixColor(kPillSmokeTop, kPillBlueTop, raw_anim * 0.65),
              MixColor(kPillSmokeMid, kPillBlueMid, raw_anim * 0.65),
              MixColor(kPillSmokeBot, kPillBlueBot, raw_anim * 0.65),
              MixColor(Color{60, 195, 215, 240}, kPillBlueBounce, raw_anim),
              MixColor(kGlassBorderOuter, kPillBlueOuter, raw_anim),
              MixColor(Color{190, 215, 228, 244}, kPillBlueRim, raw_anim),
              Color{135, 145, 162, 184}};
    case ButtonStyle::kNormal:
      return {MixColor(kPillSilverTop, kPillBlueTop, active_t),
              MixColor(kPillSilverMid, kPillBlueMid, active_t),
              MixColor(kPillSilverBot, kPillBlueBot, active_t),
              MixColor(Color{95, 245, 250, 255}, kPillBlueBounce, active_t),
              MixColor(kPillSilverOuter, kPillBlueOuter, active_t),
              MixColor(kPillSilverRimTop, kPillBlueRim, active_t),
              MixColor(kPillSilverRimBot, Color{195, 145, 212, 255}, active_t)};
  }
  return {};
}

gboolean OnExampleWindowDraw(GtkWidget* widget, cairo_t* cr, gpointer user_data) {
  const auto* img = static_cast<const LoadedImage*>(user_data);
  const double cw = static_cast<double>(gtk_widget_get_allocated_width(widget));
  const double ch = static_cast<double>(gtk_widget_get_allocated_height(widget));
  SetSourceColor(cr, Color{255, 16, 22, 34});
  cairo_rectangle(cr, 0.0, 0.0, cw, ch);
  cairo_fill(cr);
  if (img && img->surface && img->width > 0 && img->height > 0) {
    const double fit = std::min(cw / static_cast<double>(img->width),
                                ch / static_cast<double>(img->height));
    const double dw = static_cast<double>(img->width) * fit;
    const double dh = static_cast<double>(img->height) * fit;
    DrawImageFit(cr, *img, RectF{(cw - dw) * 0.5, (ch - dh) * 0.5, dw, dh});
  }
  return FALSE;
}

gboolean OnExampleWindowKey(GtkWidget* widget, GdkEventKey* event, gpointer) {
  if (event->keyval == GDK_KEY_Escape) {
    gtk_widget_destroy(widget);
    return TRUE;
  }
  return FALSE;
}

double XboxGlyphWidth(XboxGlyph glyph, double radius) {
  return (glyph == XboxGlyph::kLB || glyph == XboxGlyph::kRB || glyph == XboxGlyph::kStart)
             ? radius * 2.8
             : radius * 2.0;
}

void DrawInkCenteredGlyphText(cairo_t* cr, const std::string& text, double cx, double cy,
                              double size, Color color, bool with_shadow) {
  if (text.empty()) return;
  PangoLayout* layout =
      MakeStyledLayout(cr, text, size, TextStyle::kBold, 0.0, HAlign::kNear, true, 0.0);
  PangoRectangle ink{};
  pango_layout_get_extents(layout, &ink, nullptr);
  const double gx =
      cx - (static_cast<double>(ink.x) + static_cast<double>(ink.width) * 0.5) / PANGO_SCALE;
  const double gy =
      cy - (static_cast<double>(ink.y) + static_cast<double>(ink.height) * 0.5) / PANGO_SCALE;
  if (with_shadow) {
    SetSourceColor(cr, Color{112, 4, 8, 16});
    for (const auto& [ox, oy] : std::array<std::pair<double, double>, 4>{
             {{-0.55, 0.0}, {0.55, 0.0}, {0.0, -0.55}, {0.0, 0.55}}}) {
      cairo_move_to(cr, gx + ox, gy + oy);
      pango_cairo_show_layout(cr, layout);
    }
    SetSourceColor(cr, Color{156, 4, 8, 16});
    cairo_move_to(cr, gx, gy + 0.85);
    pango_cairo_show_layout(cr, layout);
  }
  SetSourceColor(cr, color);
  cairo_move_to(cr, gx, gy);
  pango_cairo_show_layout(cr, layout);
  g_object_unref(layout);
}

}

GirlPortraitCache::~GirlPortraitCache() { Reset(); }

void GirlPortraitCache::Reset() {
  for (auto& p : portraits) p.Reset();
  ++generation;
}

void GirlPortraitCache::LoadFromGameRoot(const std::filesystem::path& game_data_root) {
  Reset();
  const auto spr_path = doax2_mods::FindSprAfsPath(game_data_root);
  if (spr_path.empty()) return;
  for (std::uint8_t g = 0; g < static_cast<std::uint8_t>(portraits.size()); ++g) {
    doax2_mods::DecodedGirlIcon icon;
    if (!doax2_mods::LoadGirlFaceIconFromSprAfs(spr_path, g, 0, icon) || icon.width == 0 ||
        icon.height == 0 ||
        icon.rgba.size() < static_cast<std::size_t>(icon.width) * icon.height * 4u) {
      continue;
    }
    cairo_surface_t* surf = cairo_image_surface_create(
        CAIRO_FORMAT_ARGB32, static_cast<int>(icon.width), static_cast<int>(icon.height));
    if (cairo_surface_status(surf) != CAIRO_STATUS_SUCCESS) {
      cairo_surface_destroy(surf);
      continue;
    }
    unsigned char* dst = cairo_image_surface_get_data(surf);
    const int stride = cairo_image_surface_get_stride(surf);
    for (std::uint32_t y = 0; y < icon.height; ++y) {
      auto* row = reinterpret_cast<std::uint32_t*>(
          dst + static_cast<std::size_t>(y) * static_cast<std::size_t>(stride));
      for (std::uint32_t x = 0; x < icon.width; ++x) {
        const std::size_t s = (static_cast<std::size_t>(y) * icon.width + x) * 4u;
        const std::uint32_t a = icon.rgba[s + 3u];
        row[x] = (a << 24) | (((static_cast<std::uint32_t>(icon.rgba[s]) * a + 127u) / 255u) << 16) |
                 (((static_cast<std::uint32_t>(icon.rgba[s + 1u]) * a + 127u) / 255u) << 8) |
                 ((static_cast<std::uint32_t>(icon.rgba[s + 2u]) * a + 127u) / 255u);
      }
    }
    cairo_surface_mark_dirty(surf);
    portraits[g] = LoadedImage{surf, static_cast<int>(icon.width), static_cast<int>(icon.height)};
  }
}

GdkPixbuf* DecodePixbuf(const std::uint8_t* data, std::size_t size) {
  GdkPixbufLoader* loader = gdk_pixbuf_loader_new();
  if (!loader) return nullptr;
  GError* err = nullptr;
  const gboolean ok_write = gdk_pixbuf_loader_write(loader, data, size, &err);
  if (err) {
    g_error_free(err);
    err = nullptr;
  }
  const gboolean ok_close = gdk_pixbuf_loader_close(loader, &err);
  if (err) g_error_free(err);
  GdkPixbuf* pixbuf = nullptr;
  if (ok_write && ok_close) {
    pixbuf = gdk_pixbuf_loader_get_pixbuf(loader);
    if (pixbuf) g_object_ref(pixbuf);
  }
  g_object_unref(loader);
  return pixbuf;
}

LoadedImage LoadEmbeddedImage(const std::uint8_t* data, std::size_t size) {
  LoadedImage img;
  GdkPixbuf* pixbuf = DecodePixbuf(data, size);
  if (!pixbuf) return img;
  img.width = gdk_pixbuf_get_width(pixbuf);
  img.height = gdk_pixbuf_get_height(pixbuf);
  img.surface = gdk_cairo_surface_create_from_pixbuf(pixbuf, 1, nullptr);
  g_object_unref(pixbuf);
  return img;
}

void SetSourceColor(cairo_t* cr, Color c) {
  cairo_set_source_rgba(cr, c.r / 255.0, c.g / 255.0, c.b / 255.0, c.a / 255.0);
}

Color WithAlpha(Color c, std::uint8_t a) { return Color{a, c.r, c.g, c.b}; }

Color Lighter(Color c, double amount) {
  auto mix = [amount](std::uint8_t v) -> std::uint8_t {
    return static_cast<std::uint8_t>(std::clamp(v + (255.0 - v) * amount, 0.0, 255.0));
  };
  return Color{c.a, mix(c.r), mix(c.g), mix(c.b)};
}

Color Darker(Color c, double amount) {
  const double keep = std::clamp(1.0 - amount, 0.0, 1.0);
  auto scale = [keep](std::uint8_t v) -> std::uint8_t {
    return static_cast<std::uint8_t>(std::clamp(v * keep, 0.0, 255.0));
  };
  return Color{c.a, scale(c.r), scale(c.g), scale(c.b)};
}

Color MixColor(Color a, Color b, double t) {
  const double u = std::clamp(t, 0.0, 1.0);
  auto lerp = [u](std::uint8_t x, std::uint8_t y) -> std::uint8_t {
    return static_cast<std::uint8_t>(
        std::clamp(std::lround(static_cast<double>(x) + (static_cast<double>(y) - x) * u), 0l, 255l));
  };
  return Color{lerp(a.a, b.a), lerp(a.r, b.r), lerp(a.g, b.g), lerp(a.b, b.b)};
}

void RoundedRectPath(cairo_t* cr, const RectF& r, double radius) {
  const double rad = std::max(0.0, std::min(radius, std::min(r.w, r.h) * 0.5));
  cairo_new_sub_path(cr);
  cairo_arc(cr, r.x + r.w - rad, r.y + rad, rad, -kPi * 0.5, 0.0);
  cairo_arc(cr, r.x + r.w - rad, r.y + r.h - rad, rad, 0.0, kPi * 0.5);
  cairo_arc(cr, r.x + rad, r.y + r.h - rad, rad, kPi * 0.5, kPi);
  cairo_arc(cr, r.x + rad, r.y + rad, rad, kPi, kPi * 1.5);
  cairo_close_path(cr);
}

void SetVerticalGradient(cairo_t* cr, double y0, double y1, Color top, Color bottom) {
  cairo_pattern_t* pat = cairo_pattern_create_linear(0.0, y0, 0.0, y1);
  AddStop(pat, 0.0, top);
  AddStop(pat, 1.0, bottom);
  cairo_set_source(cr, pat);
  cairo_pattern_destroy(pat);
}

void SetHorizontalGradient(cairo_t* cr, double x0, double x1, Color left, Color right) {
  cairo_pattern_t* pat = cairo_pattern_create_linear(x0, 0.0, x1, 0.0);
  AddStop(pat, 0.0, left);
  AddStop(pat, 1.0, right);
  cairo_set_source(cr, pat);
  cairo_pattern_destroy(pat);
}

void FillGlassRect(cairo_t* cr, const RectF& r, double radius, Color top, Color bot, double sheen_h,
                   std::uint8_t sheen_top_a, std::uint8_t sheen_mid_a) {
  FillGlassSurface(cr, r, radius, top, MixColor(top, bot, 0.5), bot, 0.5, sheen_h, sheen_top_a,
                   sheen_mid_a);
}

void DrawVectorChevron(cairo_t* cr, double cx, double cy, double size, int dir, Color color,
                       double line_width) {
  if (size <= 0.5 || line_width <= 0.1) return;
  const double hc = size * 0.5;
  const double hd = size * 0.26;
  auto trace = [&](double ox, double oy) {
    cairo_new_path(cr);
    switch (dir) {
      case kChevronRight:
        cairo_move_to(cr, cx - hd + ox, cy - hc + oy);
        cairo_line_to(cr, cx + hd + ox, cy + oy);
        cairo_line_to(cr, cx - hd + ox, cy + hc + oy);
        break;
      case kChevronUp:
        cairo_move_to(cr, cx - hc + ox, cy + hd + oy);
        cairo_line_to(cr, cx + ox, cy - hd + oy);
        cairo_line_to(cr, cx + hc + ox, cy + hd + oy);
        break;
      case kChevronDown:
        cairo_move_to(cr, cx - hc + ox, cy - hd + oy);
        cairo_line_to(cr, cx + ox, cy + hd + oy);
        cairo_line_to(cr, cx + hc + ox, cy - hd + oy);
        break;
      default:
        cairo_move_to(cr, cx + hd + ox, cy - hc + oy);
        cairo_line_to(cr, cx - hd + ox, cy + oy);
        cairo_line_to(cr, cx + hd + ox, cy + hc + oy);
        break;
    }
  };

  cairo_save(cr);
  cairo_set_line_cap(cr, CAIRO_LINE_CAP_ROUND);
  cairo_set_line_join(cr, CAIRO_LINE_JOIN_ROUND);
  cairo_set_line_width(cr, line_width);

  const double alpha_scale = static_cast<double>(color.a) / 255.0;
  const double sx = std::clamp(line_width * 0.45, 0.85, 1.8);
  const double sy = std::clamp(line_width * 0.58, 1.05, 2.2);
  trace(sx, sy);
  SetSourceColor(cr, Color{static_cast<std::uint8_t>(std::lround(212.0 * alpha_scale)), 4, 8, 16});
  cairo_stroke(cr);
  trace(sx * 0.45, sy * 0.45);
  SetSourceColor(cr, Color{static_cast<std::uint8_t>(std::lround(124.0 * alpha_scale)), 4, 8, 16});
  cairo_stroke(cr);

  trace(0.0, 0.0);
  SetSourceColor(cr, color);
  cairo_stroke(cr);
  cairo_restore(cr);
}

void DrawStyledText(cairo_t* cr, const std::string& text, const RectF& rect, double size,
                    TextStyle style, Color color, HAlign halign, VAlign valign, bool strong_shadow,
                    double letter_spacing_pt) {
  if (text.empty() || !IntersectsClip(cr, rect, 16.0)) return;
  PangoLayout* layout =
      MakeStyledLayout(cr, text, size, style, rect.w, halign, false, letter_spacing_pt);
  PangoRectangle logical{};
  pango_layout_get_extents(layout, nullptr, &logical);
  const double text_h = static_cast<double>(logical.height) / PANGO_SCALE;
  const double dy = valign == VAlign::kCenter ? rect.y + (rect.h - text_h) * 0.5
                    : valign == VAlign::kFar  ? rect.y + rect.h - text_h
                                              : rect.y;
  cairo_save(cr);
  cairo_rectangle(cr, rect.x - 6.0, rect.y - 4.0, rect.w + 16.0, rect.h + 10.0);
  cairo_clip(cr);
  if (strong_shadow) {
    const double ox = size >= 28.0 ? 2.4 : 1.9;
    const double oy = size >= 28.0 ? 2.9 : 2.3;
    SetSourceColor(cr, Color{234, 4, 8, 16});
    cairo_move_to(cr, rect.x + ox, dy + oy);
    pango_cairo_show_layout(cr, layout);
    SetSourceColor(cr, Color{148, 4, 8, 16});
    cairo_move_to(cr, rect.x + ox * 0.45, dy + oy * 0.45);
    pango_cairo_show_layout(cr, layout);
    SetSourceColor(cr, Color{92, 4, 8, 16});
    cairo_move_to(cr, rect.x - 0.7, dy - 0.5);
    pango_cairo_show_layout(cr, layout);
    cairo_move_to(cr, rect.x + 0.7, dy - 0.5);
    pango_cairo_show_layout(cr, layout);
  }
  SetSourceColor(cr, color);
  cairo_move_to(cr, rect.x, dy);
  pango_cairo_show_layout(cr, layout);
  cairo_restore(cr);
  g_object_unref(layout);
}

void DrawText(cairo_t* cr, const std::string& text, const RectF& rect, double size, bool bold,
              Color color, HAlign halign, VAlign valign, bool shadow) {
  DrawStyledText(cr, text, rect, size, bold ? TextStyle::kBold : TextStyle::kNormal, color, halign,
                 valign, shadow, 0.0);
}

void DrawSingleLine(cairo_t* cr, const std::string& text, const RectF& rect, double size,
                    bool bold, Color color, bool shadow) {
  if (text.empty() || !IntersectsClip(cr, rect, 8.0)) return;
  PangoLayout* layout = MakeStyledLayout(cr, text, size,
                                         bold ? TextStyle::kBold : TextStyle::kNormal, rect.w,
                                         HAlign::kNear, true, 0.0);
  PangoRectangle logical{};
  pango_layout_get_extents(layout, nullptr, &logical);
  const double dy = rect.y + (rect.h - static_cast<double>(logical.height) / PANGO_SCALE) * 0.5;
  cairo_save(cr);
  cairo_rectangle(cr, rect.x - 2.0, rect.y - 2.0, rect.w + 6.0, rect.h + 6.0);
  cairo_clip(cr);
  if (shadow) {
    SetSourceColor(cr, Color{185, 4, 8, 16});
    cairo_move_to(cr, rect.x + 1.5, dy + 1.8);
    pango_cairo_show_layout(cr, layout);
  }
  SetSourceColor(cr, color);
  cairo_move_to(cr, rect.x, dy);
  pango_cairo_show_layout(cr, layout);
  cairo_restore(cr);
  g_object_unref(layout);
}

double MeasureTextWidth(cairo_t* cr, const std::string& text, double size, TextStyle style,
                        double letter_spacing_pt) {
  if (text.empty()) return 0.0;
  PangoLayout* layout =
      MakeStyledLayout(cr, text, size, style, 0.0, HAlign::kNear, true, letter_spacing_pt);
  PangoRectangle logical{};
  pango_layout_get_extents(layout, nullptr, &logical);
  g_object_unref(layout);
  return static_cast<double>(logical.width) / PANGO_SCALE;
}

double MeasureWrappedHeight(cairo_t* cr, const std::string& text, double size, bool bold,
                            double width) {
  PangoLayout* layout = MakeStyledLayout(cr, text, size,
                                         bold ? TextStyle::kBold : TextStyle::kNormal, width,
                                         HAlign::kNear, false, 0.0);
  PangoRectangle logical{};
  pango_layout_get_extents(layout, nullptr, &logical);
  g_object_unref(layout);
  return static_cast<double>(logical.height) / PANGO_SCALE;
}

void DrawImageFit(cairo_t* cr, const LoadedImage& img, const RectF& dst) {
  if (!img.surface || img.width <= 0 || img.height <= 0 || dst.w <= 0.0 || dst.h <= 0.0 ||
      !IntersectsClip(cr, dst, 4.0)) {
    return;
  }
  cairo_matrix_t m{};
  cairo_get_matrix(cr, &m);
  double dsx = 1.0;
  double dsy = 1.0;
  cairo_surface_get_device_scale(cairo_get_target(cr), &dsx, &dsy);
  if (std::abs(m.xy) < 1e-6 && std::abs(m.yx) < 1e-6 && m.xx > 0.0 && m.yy > 0.0 && dsx > 0.0 &&
      dsy > 0.0) {
    const int dev_w = std::max(1, static_cast<int>(std::lround(dst.w * m.xx * dsx)));
    const int dev_h = std::max(1, static_cast<int>(std::lround(dst.h * m.yy * dsy)));
    if (dev_w == img.width && dev_h == img.height) {
      cairo_save(cr);
      cairo_translate(cr, dst.x, dst.y);
      cairo_scale(cr, dst.w / static_cast<double>(img.width),
                  dst.h / static_cast<double>(img.height));
      cairo_set_source_surface(cr, img.surface, 0.0, 0.0);
      cairo_pattern_set_filter(cairo_get_source(cr), CAIRO_FILTER_BILINEAR);
      cairo_rectangle(cr, 0.0, 0.0, static_cast<double>(img.width),
                      static_cast<double>(img.height));
      cairo_fill(cr);
      cairo_restore(cr);
      return;
    }
    if (dev_w <= 4096 && dev_h <= 4096) {
      if (cairo_surface_t* cached = GetScaledImageSurface(img, 0, dev_w, dev_h)) {
        cairo_save(cr);
        cairo_translate(cr, dst.x, dst.y);
        cairo_scale(cr, dst.w / static_cast<double>(dev_w), dst.h / static_cast<double>(dev_h));
        cairo_set_source_surface(cr, cached, 0.0, 0.0);
        cairo_pattern_set_filter(cairo_get_source(cr), CAIRO_FILTER_BILINEAR);
        cairo_rectangle(cr, 0.0, 0.0, static_cast<double>(dev_w), static_cast<double>(dev_h));
        cairo_fill(cr);
        cairo_restore(cr);
        return;
      }
    }
  }
  cairo_save(cr);
  cairo_translate(cr, dst.x, dst.y);
  cairo_scale(cr, dst.w / static_cast<double>(img.width), dst.h / static_cast<double>(img.height));
  cairo_set_source_surface(cr, img.surface, 0.0, 0.0);
  cairo_pattern_set_filter(cairo_get_source(cr), CAIRO_FILTER_BEST);
  cairo_paint(cr);
  cairo_restore(cr);
}

void DrawImageCover(cairo_t* cr, const LoadedImage& img, const RectF& dst, double radius) {
  if (!img.surface || img.width <= 0 || img.height <= 0 || dst.w <= 0.0 || dst.h <= 0.0 ||
      !IntersectsClip(cr, dst, 4.0)) {
    return;
  }
  cairo_matrix_t m{};
  cairo_get_matrix(cr, &m);
  double dsx = 1.0;
  double dsy = 1.0;
  cairo_surface_get_device_scale(cairo_get_target(cr), &dsx, &dsy);
  if (std::abs(m.xy) < 1e-6 && std::abs(m.yx) < 1e-6 && m.xx > 0.0 && m.yy > 0.0 && dsx > 0.0 &&
      dsy > 0.0) {
    const int dev_w = std::max(1, static_cast<int>(std::lround(dst.w * m.xx * dsx)));
    const int dev_h = std::max(1, static_cast<int>(std::lround(dst.h * m.yy * dsy)));
    if (dev_w <= 4096 && dev_h <= 4096) {
      if (cairo_surface_t* cached = GetScaledImageSurface(img, 1, dev_w, dev_h)) {
        cairo_pattern_t* pat = cairo_pattern_create_for_surface(cached);
        cairo_matrix_t pm{};
        cairo_matrix_init_scale(&pm, static_cast<double>(dev_w) / dst.w,
                                static_cast<double>(dev_h) / dst.h);
        cairo_matrix_translate(&pm, -dst.x, -dst.y);
        cairo_pattern_set_matrix(pat, &pm);
        cairo_pattern_set_filter(pat, CAIRO_FILTER_BILINEAR);
        cairo_pattern_set_extend(pat, CAIRO_EXTEND_PAD);
        radius > 0.0 ? RoundedRectPath(cr, dst, radius)
                     : cairo_rectangle(cr, dst.x, dst.y, dst.w, dst.h);
        cairo_set_source(cr, pat);
        cairo_fill(cr);
        cairo_pattern_destroy(pat);
        return;
      }
    }
  }
  const double iw = static_cast<double>(img.width);
  const double ih = static_cast<double>(img.height);
  const double scale = std::max(dst.w / iw, dst.h / ih);
  const double dw = iw * scale;
  const double dh = ih * scale;
  cairo_save(cr);
  radius > 0.0 ? RoundedRectPath(cr, dst, radius) : cairo_rectangle(cr, dst.x, dst.y, dst.w, dst.h);
  cairo_clip(cr);
  DrawImageFit(cr, img, RectF{dst.x + (dst.w - dw) * 0.5, dst.y + (dst.h - dh) * 0.5, dw, dh});
  cairo_restore(cr);
}

int AddHit(DrawContext& ctx, const RectF& rect, std::function<void()> action,
           std::function<void()> right, bool focusable, bool animates) {
  const int id = static_cast<int>(ctx.hits->size());
  ctx.hits->push_back({rect, std::move(action), id, std::move(right), focusable, animates});
  return id;
}

int DrawGlassPill(DrawContext& ctx, const RectF& r, const std::string& label, double text_size,
                  std::function<void()> action, ButtonStyle style, bool expand_on_active,
                  const std::string& badge_text, Color badge_bg, const XboxGlyph* trailing_glyph) {
  cairo_t* cr = ctx.cr;
  const int id = AddHit(ctx, r, std::move(action), {}, true, true);
  const bool interactive = (id == ctx.hover || id == ctx.focus);
  const double raw_anim = ctx.get_pill_anim ? std::clamp(ctx.get_pill_anim(id), 0.0, 1.0)
                                            : (interactive ? 1.0 : 0.0);
  const double active_t = (style == ButtonStyle::kSelected) ? std::max(0.92, raw_anim) : raw_anim;

  RectF dr = r;
  if (expand_on_active && active_t > 0.001) {
    dr.x -= 6.0 * active_t;
    dr.w += 34.0 * active_t;
    dr.y -= 1.5 * active_t;
    dr.h += 3.0 * active_t;
  }
  if (!IntersectsClip(cr, dr, 14.0)) return id;
  const double rad = dr.h * 0.5;
  const bool settled = (raw_anim <= 0.001 || raw_anim >= 0.999);
  const bool focused = (id == ctx.focus);

  auto draw_pill_chrome = [&](cairo_t* tcr, const RectF& pr) {
    const double prad = pr.h * 0.5;
    const PillColors pal = ResolvePillColors(style, raw_anim, active_t);
    DrawGlassShadow(tcr, pr, prad, 4.5 + active_t * 1.5);
    FillGlassSurface(tcr, pr, prad, pal.top, pal.mid, pal.bot, 0.50, pr.h * 0.50, 164, 52,
                     pal.bounce);
    if (expand_on_active && active_t > 0.05 && active_t < 0.995) {
      const double sx = pr.x + (pr.w + 90.0) * active_t - 45.0;
      cairo_pattern_t* sweep = cairo_pattern_create_linear(sx - 38.0, pr.y, sx + 38.0, pr.y + pr.h);
      AddStop(sweep, 0.0, Color{0, 255, 255, 255});
      AddStop(sweep, 0.5,
              Color{static_cast<std::uint8_t>(std::lround(88.0 * (1.0 - active_t))), 255, 255,
                    255});
      AddStop(sweep, 1.0, Color{0, 255, 255, 255});
      RoundedRectPath(tcr, RectF{pr.x + 1.5, pr.y + 1.5, std::max(1.0, pr.w - 3.0),
                                 std::max(1.0, pr.h - 3.0)},
                      std::max(1.0, prad - 1.5));
      cairo_set_source(tcr, sweep);
      cairo_fill(tcr);
      cairo_pattern_destroy(sweep);
    }
    RoundedRectPath(tcr, RectF{pr.x + 1.0, pr.y + 1.0, std::max(1.0, pr.w - 2.0),
                               std::max(1.0, pr.h - 2.0)},
                    std::max(1.0, prad - 1.0));
    SetVerticalGradient(tcr, pr.y, pr.y + pr.h, pal.rim_top, pal.rim_bot);
    cairo_set_line_width(tcr, (style == ButtonStyle::kSelected || interactive) ? 2.4 : 1.8);
    cairo_stroke(tcr);
    StrokeRounded(tcr, pr, prad, pal.outer, 1.25);
    if (focused) DrawFocusHalo(tcr, pr, prad);
  };

  double sx_px = 1.0;
  double sy_px = 1.0;
  if (settled && GetAxisAlignedDeviceScale(cr, sx_px, sy_px)) {
    const ChromeCacheKey key{1,
                             std::max(1, static_cast<int>(std::lround(dr.w * sx_px))),
                             std::max(1, static_cast<int>(std::lround(dr.h * sy_px))),
                             static_cast<int>(style),
                             (raw_anim >= 0.999 ? 1 : 0) | (interactive ? 2 : 0) |
                                 (focused ? 4 : 0),
                             0};
    if (!SmallChromeCache().DrawCached(cr, key, dr.x, dr.y, dr.w, dr.h, 10.0, sx_px, sy_px,
                                       draw_pill_chrome)) {
      draw_pill_chrome(cr, dr);
    }
  } else {
    draw_pill_chrome(cr, dr);
  }
  (void)rad;

  double right_reserved = 0.0;
  if (trailing_glyph) {
    const double gr = std::clamp(dr.h * 0.25, 10.0, 15.0);
    const double gw = XboxGlyphWidth(*trailing_glyph, gr);
    DrawXboxGlyph(cr, dr.x + dr.w - 18.0 - gw * 0.5, dr.y + dr.h * 0.5, gr, *trailing_glyph);
    right_reserved += gw + 24.0;
  }
  if (!badge_text.empty()) {
    const double bh = std::min(dr.h - 16.0, 26.0);
    const double bw =
        std::max(54.0, MeasureTextWidth(cr, badge_text, 13.5, TextStyle::kBold) + 20.0);
    DrawBadge(cr,
              RectF{dr.x + dr.w - right_reserved - bw - 16.0, dr.y + (dr.h - bh) * 0.5, bw, bh},
              badge_text, badge_bg.a > 0 ? badge_bg : kBadgeBg, kTextPrimary);
    right_reserved += bw + 20.0;
  }

  const double eff_size = text_size + (expand_on_active && active_t >= 0.35 ? 1.5 : 0.0);
  const Color fg = (style == ButtonStyle::kUnselected && !interactive)
                       ? Color{236, 212, 224, 240}
                       : kTextPrimary;
  bool leading_chevron = false;
  std::string display_label = label;
  if (display_label.size() >= 4 && display_label.compare(0, 4, "\xE2\x80\xB9 ") == 0) {
    leading_chevron = true;
    std::size_t pos = 3;
    while (pos < display_label.size() && display_label[pos] == ' ') ++pos;
    display_label = display_label.substr(pos);
  }
  if (leading_chevron && !display_label.empty()) {
    PangoLayout* layout = MakeStyledLayout(cr, display_label, eff_size, TextStyle::kBold, 0.0,
                                           HAlign::kNear, true, 0.25);
    PangoRectangle ink{};
    PangoRectangle logical{};
    pango_layout_get_extents(layout, &ink, &logical);
    g_object_unref(layout);
    const double ink_x = static_cast<double>(ink.x) / PANGO_SCALE;
    const double ink_y = static_cast<double>(ink.y) / PANGO_SCALE;
    const double ink_w = static_cast<double>(ink.width) / PANGO_SCALE;
    const double ink_h = static_cast<double>(ink.height) / PANGO_SCALE;
    const double logical_w = static_cast<double>(logical.width) / PANGO_SCALE;
    const double logical_h = static_cast<double>(logical.height) / PANGO_SCALE;
    const double chev_size = std::clamp(ink_h * 0.56, 6.8, 12.0);
    const double chev_lw = std::clamp(ink_h * 0.185, 2.2, 3.0);
    const double chev_ink_w = chev_size * 0.52 + chev_lw;
    const double gap = std::clamp(eff_size * 0.38, 7.0, 11.0);
    const double group_w = chev_ink_w + gap + ink_w;

    RectF label_rect{dr.x + 16.0, dr.y, std::max(4.0, dr.w - 32.0), dr.h};
    if (right_reserved > 0.0) {
      label_rect = RectF{dr.x + 18.0, dr.y, std::max(4.0, dr.w - right_reserved - 18.0), dr.h};
    }
    const double group_left = label_rect.x + (label_rect.w - group_w) * 0.5;
    const double chev_cx = group_left + chev_ink_w * 0.5;
    const double text_dy = label_rect.y + (label_rect.h - logical_h) * 0.5;
    const double chev_cy = text_dy + ink_y + ink_h * 0.5;
    const double text_x = group_left + chev_ink_w + gap - ink_x;
    DrawVectorChevron(cr, chev_cx, chev_cy, chev_size, kChevronLeft, fg, chev_lw);
    DrawStyledText(cr, display_label,
                   RectF{text_x, label_rect.y,
                         std::max(logical_w + 8.0, label_rect.x + label_rect.w - text_x),
                         label_rect.h},
                   eff_size, TextStyle::kBold, fg, HAlign::kNear, VAlign::kCenter, true, 0.25);
  } else {
    RectF label_rect{dr.x + 16.0, dr.y, std::max(4.0, dr.w - 32.0), dr.h};
    if (right_reserved > 0.0 &&
        dr.x + dr.w * 0.5 + MeasureTextWidth(cr, label, eff_size, TextStyle::kBold) * 0.5 >
            dr.x + dr.w - right_reserved - 8.0) {
      label_rect = RectF{dr.x + 22.0, dr.y, std::max(4.0, dr.w - right_reserved - 30.0), dr.h};
    }
    DrawStyledText(cr, label, label_rect, eff_size, TextStyle::kBold, fg, HAlign::kCenter,
                   VAlign::kCenter, true, 0.25);
  }
  return id;
}

void DrawToggle(DrawContext& ctx, const RectF& r, bool* value) {
  cairo_t* cr = ctx.cr;
  auto save_cb = ctx.on_settings_changed;
  const int id = AddHit(ctx, r, [value, save_cb] {
    *value = !*value;
    if (save_cb) save_cb();
  });
  if (!IntersectsClip(cr, r, 12.0)) return;
  const bool hover = (id == ctx.hover || id == ctx.focus);
  const double rad = r.h * 0.5;
  const bool on = *value;

  DrawGlassShadow(cr, r, rad, 3.5);
  FillGlassSurface(cr, r, rad,
                   Lighter(on ? kPlayGreenTop : kPillSmokeTop, hover ? 0.16 : 0.0),
                   Lighter(on ? kPlayGreenMid : kPillSmokeMid, hover ? 0.14 : 0.0),
                   Lighter(on ? kPlayGreenBot : kPillSmokeBot, hover ? 0.12 : 0.0), 0.52,
                   r.h * 0.50, 128, 36);
  StrokeRounded(cr, r, rad, WithAlpha(kGlassBorderRim, hover ? 255 : 210), 2.0);
  if (id == ctx.focus) DrawFocusHalo(cr, r, rad);

  const double knob = r.h - 10.0;
  const double krad = knob * 0.5;
  const double kx = (on ? r.x + r.w - knob - 5.0 : r.x + 5.0) + krad;
  const double ky = r.y + r.h * 0.5;
  DrawGlossyOrb(cr, kx, ky, krad, Color{255, 224, 234, 246}, false);
  cairo_arc(cr, kx, ky, krad, 0.0, 2.0 * kPi);
  SetSourceColor(cr, Color{224, 255, 255, 255});
  cairo_set_line_width(cr, 1.2);
  cairo_stroke(cr);

  const RectF text = on ? RectF{r.x + 12.0, r.y, r.w - knob - 20.0, r.h}
                        : RectF{r.x + knob + 8.0, r.y, r.w - knob - 20.0, r.h};
  DrawStyledText(cr, on ? "ON" : "OFF", text, std::min(22.0, r.h * 0.44), TextStyle::kBold,
                 on ? kTextPrimary : kTextSecondary, HAlign::kCenter, VAlign::kCenter, true);
}

void DrawSelector(DrawContext& ctx, const RectF& r, const std::string& value,
                  std::function<void(int)> step, bool persist) {
  cairo_t* cr = ctx.cr;
  const double rad = r.h * 0.5;
  auto save_cb = persist ? ctx.on_settings_changed : std::function<void()>{};
  const double arrow = std::min(r.h * 1.02, r.w * 0.25);
  const RectF left{r.x, r.y, arrow, r.h};
  const RectF right{r.x + r.w - arrow, r.y, arrow, r.h};
  const RectF middle{r.x + arrow, r.y, std::max(4.0, r.w - 2.0 * arrow), r.h};
  const int left_id = AddHit(ctx, left, [step, save_cb] {
    step(-1);
    if (save_cb) save_cb();
  }, {}, false);
  const int middle_id = AddHit(ctx, middle, [step, save_cb] {
    step(+1);
    if (save_cb) save_cb();
  });
  const int right_id = AddHit(ctx, right, [step, save_cb] {
    step(+1);
    if (save_cb) save_cb();
  }, {}, false);
  if (!IntersectsClip(cr, r, 12.0)) return;
  const bool active = (left_id == ctx.hover || middle_id == ctx.hover || right_id == ctx.hover ||
                       middle_id == ctx.focus);

  DrawGlassShadow(cr, r, rad, 3.5);
  if (active) {
    FillGlassSurface(cr, r, rad, Lighter(kPillBlueTop, 0.08), kPillBlueMid, kPillBlueBot, 0.52,
                     r.h * 0.48, 120, 32);
  } else {
    FillGlassSurface(cr, r, rad, Color{208, 58, 92, 146}, Color{212, 34, 60, 108},
                     Color{222, 26, 48, 92}, 0.52, r.h * 0.48, 120, 32);
  }
  StrokeRounded(cr, r, rad, WithAlpha(kGlassBorderRim, active ? 255 : 210), active ? 2.4 : 1.9);
  if (middle_id == ctx.focus) DrawFocusHalo(cr, r, rad);

  for (const auto& [rect, id] : {std::pair{left, left_id}, std::pair{right, right_id}}) {
    const double ar = std::min(rect.w, rect.h) * 0.5 - 6.0;
    if (ar > 2.0) {
      cairo_arc(cr, rect.x + rect.w * 0.5, rect.y + rect.h * 0.5, ar, 0.0, 2.0 * kPi);
      SetSourceColor(cr, id == ctx.hover ? Color{115, 255, 255, 255} : Color{38, 255, 255, 255});
      cairo_fill(cr);
    }
  }
  const double pad_ar = std::max(6.0, std::min(left.w, left.h) * 0.5 - 6.0);
  const double chev_size = std::clamp(pad_ar * 0.68, 8.0, 16.0);
  const double chev_lw = std::clamp(pad_ar * 0.175, 2.2, 3.6);
  const double mid_y = r.y + r.h * 0.5;
  DrawVectorChevron(cr, left.x + left.w * 0.5, mid_y, chev_size, kChevronLeft, kTextPrimary,
                    chev_lw);
  DrawVectorChevron(cr, right.x + right.w * 0.5, mid_y, chev_size, kChevronRight, kTextPrimary,
                    chev_lw);
  DrawStyledText(cr, value, middle, std::min(21.0, r.h * 0.42), TextStyle::kBold,
                 middle_id == ctx.hover ? kTropicalGold : kTextPrimary, HAlign::kCenter,
                 VAlign::kCenter, true);
}

void DrawGlassPanel(cairo_t* cr, const RectF& r, double radius, std::uint8_t alpha_override) {
  if (!IntersectsClip(cr, r, 14.0)) return;
  auto draw_panel = [&](cairo_t* tcr, const RectF& pr) {
    auto scale_alpha = [alpha_override](Color c) -> Color {
      if (alpha_override == 0) return c;
      const int s =
          static_cast<int>(std::lround(c.a * (static_cast<double>(alpha_override) / 212.0)));
      return WithAlpha(c, static_cast<std::uint8_t>(std::clamp(s, 40, 252)));
    };
    DrawGlassShadow(tcr, pr, radius, 6.0);
    FillGlassSurface(tcr, pr, radius, scale_alpha(kGlassPanelTop), scale_alpha(kGlassPanelMid),
                     scale_alpha(kGlassPanelBot), 0.46, std::min(pr.h * 0.46, 86.0), 62, 16);
    StrokeRounded(tcr, RectF{pr.x - 0.8, pr.y - 0.8, pr.w + 1.6, pr.h + 1.6}, radius + 0.8,
                  kGlassBorderOuter, 1.4);
    RoundedRectPath(tcr, pr, radius);
    SetThreeStopVerticalGradient(tcr, pr.y, pr.y + pr.h, Color{244, 246, 250, 255},
                                 Color{198, 192, 208, 228}, Color{226, 222, 234, 248}, 0.50);
    cairo_set_line_width(tcr, 2.0);
    cairo_stroke(tcr);
  };
  double sx_px = 1.0;
  double sy_px = 1.0;
  if (GetAxisAlignedDeviceScale(cr, sx_px, sy_px)) {
    const ChromeCacheKey key{2,
                             std::max(1, static_cast<int>(std::lround(r.w * sx_px))),
                             std::max(1, static_cast<int>(std::lround(r.h * sy_px))),
                             static_cast<int>(std::lround(radius * 4.0)),
                             static_cast<int>(alpha_override),
                             0};
    if (LargeChromeCache().DrawCached(cr, key, r.x, r.y, r.w, r.h, 10.0, sx_px, sy_px,
                                      draw_panel)) {
      return;
    }
  }
  draw_panel(cr, r);
}

void DrawGlassCardHeader(cairo_t* cr, const RectF& r, const std::string& title, double font_size,
                         HAlign align, const std::string& right_label) {
  if (!IntersectsClip(cr, r, 12.0)) return;
  const double rad = 11.0;
  auto draw_header = [&](cairo_t* tcr, const RectF& hr) {
    DrawGlassShadow(tcr, hr, rad, 4.5);
    FillGlassRect(tcr, hr, rad, kGlassHeaderTop, kGlassHeaderBot, hr.h * 0.52, 88, 20);
    StrokeRounded(tcr, RectF{hr.x - 0.8, hr.y - 0.8, hr.w + 1.6, hr.h + 1.6}, rad + 0.8,
                  kGlassBorderOuter, 1.3);
    RoundedRectPath(tcr, hr, rad);
    SetVerticalGradient(tcr, hr.y, hr.y + hr.h, Color{246, 248, 252, 255},
                        Color{210, 206, 222, 240});
    cairo_set_line_width(tcr, 2.0);
    cairo_stroke(tcr);
  };
  double sx_px = 1.0;
  double sy_px = 1.0;
  if (GetAxisAlignedDeviceScale(cr, sx_px, sy_px)) {
    const ChromeCacheKey key{3,
                             std::max(1, static_cast<int>(std::lround(r.w * sx_px))),
                             std::max(1, static_cast<int>(std::lround(r.h * sy_px))), 0, 0, 0};
    if (!LargeChromeCache().DrawCached(cr, key, r.x, r.y, r.w, r.h, 8.0, sx_px, sy_px,
                                       draw_header)) {
      draw_header(cr, r);
    }
  } else {
    draw_header(cr, r);
  }

  const RectF tr{r.x + 20.0, r.y, std::max(4.0, r.w - 40.0), r.h};
  DrawStyledText(cr, title, tr, font_size, TextStyle::kExtraBoldItalic, kTextPrimary, align,
                 VAlign::kCenter, true, 0.8);
  if (!right_label.empty()) {
    DrawStyledText(cr, right_label, tr, std::min(18.0, font_size * 0.68), TextStyle::kBoldItalic,
                   kTextSecondary, HAlign::kFar, VAlign::kCenter, true, 0.2);
  }
}

void DrawGlassWell(cairo_t* cr, const RectF& r, double radius, bool focused) {
  if (!IntersectsClip(cr, r, 6.0)) return;
  FillRounded(cr, r, radius, focused ? Color{210, 24, 56, 102} : kGlassWellBg);
  StrokeRounded(cr, r, radius, focused ? kAqua : Color{135, 190, 208, 232}, focused ? 2.2 : 1.35);
}

void DrawGlassDivider(cairo_t* cr, double x0, double x1, double y) {
  cairo_pattern_t* pat = cairo_pattern_create_linear(x0, y, x1, y);
  AddStop(pat, 0.0, Color{10, 210, 228, 250});
  AddStop(pat, 0.12, Color{78, 210, 228, 250});
  AddStop(pat, 0.88, Color{78, 210, 228, 250});
  AddStop(pat, 1.0, Color{10, 210, 228, 250});
  cairo_set_source(cr, pat);
  cairo_set_line_width(cr, 1.25);
  cairo_move_to(cr, x0, y);
  cairo_line_to(cr, x1, y);
  cairo_stroke(cr);
  cairo_pattern_destroy(pat);
}

void DrawGlassScrollbar(DrawContext& ctx, const RectF& track, double scroll, double max_scroll,
                        double view_h) {
  if (max_scroll <= 0.0 || track.h <= 8.0) return;
  cairo_t* cr = ctx.cr;
  FillRounded(cr, track, track.w * 0.5, Color{125, 16, 22, 36});
  StrokeRounded(cr, track, track.w * 0.5, Color{90, 200, 218, 240}, 1.0);
  const double thumb_h = std::max(44.0, track.h * view_h / (view_h + max_scroll));
  const double thumb_y =
      track.y + (track.h - thumb_h) * std::clamp(scroll / max_scroll, 0.0, 1.0);
  const RectF thumb{track.x - 1.5, thumb_y, track.w + 3.0, thumb_h};
  RoundedRectPath(cr, thumb, thumb.w * 0.5);
  SetHorizontalGradient(cr, thumb.x, thumb.x + thumb.w, Color{225, 226, 238, 252},
                        Color{225, 140, 178, 224});
  cairo_fill(cr);
  StrokeRounded(cr, thumb, thumb.w * 0.5, Color{230, 255, 255, 255}, 1.0);
}

void DrawDriftwoodPlaque(cairo_t* cr, const RectF& r, const std::string& title_top,
                         const std::string& title_sub, const std::string& tag, bool compact) {
  if (!IntersectsClip(cr, r, 16.0)) return;
  static DriftwoodSurfaceCache cache;
  if (cairo_surface_t* surf =
          cache.Get(std::max(32, static_cast<int>(std::lround(r.w))),
                    std::max(24, static_cast<int>(std::lround(r.h))))) {
    cairo_save(cr);
    cairo_set_source_surface(cr, surf, r.x - DriftwoodSurfaceCache::kPad,
                             r.y - DriftwoodSurfaceCache::kPad);
    cairo_paint(cr);
    cairo_restore(cr);
  }
  double main_sz = compact ? std::clamp(r.h * (tag.empty() ? 0.44 : 0.37), 21.0, 30.0)
                           : std::clamp(r.h * 0.45, 31.0, 42.0);
  double sub_sz = compact ? std::clamp(r.h * (tag.empty() ? 0.28 : 0.235), 14.0, 20.0)
                          : std::clamp(r.h * 0.285, 19.0, 27.0);
  const double tag_h = compact ? 22.0 : 26.0;
  const double tag_sz = std::min(14.0, tag_h * 0.58);
  const double tag_w =
      tag.empty() ? 0.0
                  : std::max(compact ? 44.0 : 52.0,
                             MeasureTextWidth(cr, tag, tag_sz, TextStyle::kBold) +
                                 (compact ? 14.0 : 18.0));
  double main_w = MeasureTextWidth(cr, title_top, main_sz, TextStyle::kExtraBoldItalic, 0.4);
  double sub_w =
      title_sub.empty() ? 0.0 : MeasureTextWidth(cr, title_sub, sub_sz, TextStyle::kBoldItalic, 0.4);
  const double gap_tag = tag.empty() ? 0.0 : (compact ? 8.0 : 11.0);
  const double gap_sub = title_sub.empty() ? 0.0 : (compact ? 7.0 : 11.0);

  const double safe_left = r.x + r.w * 0.088;
  const double safe_right = r.x + r.w * 0.848;
  const double safe_w = std::max(40.0, safe_right - safe_left);
  double total_w = tag_w + gap_tag + main_w + gap_sub + sub_w;
  if (total_w > safe_w && main_w + sub_w > 1.0) {
    const double avail_text = std::max(20.0, safe_w - tag_w - gap_tag - gap_sub);
    const double scale = std::clamp(avail_text / (main_w + sub_w), 0.72, 1.0);
    main_sz *= scale;
    sub_sz *= scale;
    main_w = MeasureTextWidth(cr, title_top, main_sz, TextStyle::kExtraBoldItalic, 0.4);
    sub_w = title_sub.empty()
                ? 0.0
                : MeasureTextWidth(cr, title_sub, sub_sz, TextStyle::kBoldItalic, 0.4);
    total_w = tag_w + gap_tag + main_w + gap_sub + sub_w;
  }

  double cx_cur = safe_left + std::max(0.0, (safe_w - total_w) * 0.5);
  if (!tag.empty()) {
    DrawBadge(cr, RectF{cx_cur, r.y + (r.h - tag_h) * 0.50, tag_w, tag_h}, tag, kPillBlueMid,
              kTextPrimary);
    cx_cur += tag_w + gap_tag;
  }
  DrawStyledText(cr, title_top, RectF{cx_cur, r.y + r.h * 0.08, main_w + 18.0, r.h * 0.82}, main_sz,
                 TextStyle::kExtraBoldItalic, kTextPrimary, HAlign::kNear, VAlign::kCenter, true,
                 0.4);
  cx_cur += main_w + gap_sub;
  if (!title_sub.empty()) {
    DrawStyledText(cr, title_sub, RectF{cx_cur, r.y + r.h * 0.16, sub_w + 18.0, r.h * 0.72}, sub_sz,
                   TextStyle::kBoldItalic, Color{255, 232, 244, 255}, HAlign::kNear,
                   VAlign::kCenter, true, 0.4);
  }
}

void DrawPortraitBubble(cairo_t* cr, const RectF& oval_rect, const GirlPortraitCache* cache,
                        int girl_id, bool active_ring) {
  if (!IntersectsClip(cr, oval_rect, 12.0)) return;
  const int clamped = std::clamp(girl_id, 0, 8);
  cairo_matrix_t m{};
  cairo_get_matrix(cr, &m);
  double dsx = 1.0;
  double dsy = 1.0;
  cairo_surface_get_device_scale(cairo_get_target(cr), &dsx, &dsy);
  if (std::abs(m.xy) < 1e-6 && std::abs(m.yx) < 1e-6 && m.xx > 0.0 && m.yy > 0.0 && dsx > 0.0 &&
      dsy > 0.0) {
    static PortraitBubbleCache bubble_cache;
    const double sx_px = m.xx * dsx;
    const double sy_px = m.yy * dsy;
    const std::uint64_t gen = cache ? cache->generation : 0;
    if (cairo_surface_t* surf =
            bubble_cache.Get(cache, gen, clamped, oval_rect, sx_px, sy_px, active_ring)) {
      cairo_save(cr);
      cairo_translate(cr, oval_rect.x - PortraitBubbleCache::kPad,
                      oval_rect.y - PortraitBubbleCache::kPad);
      cairo_scale(cr, 1.0 / sx_px, 1.0 / sy_px);
      cairo_set_source_surface(cr, surf, 0.0, 0.0);
      cairo_pattern_set_filter(cairo_get_source(cr), CAIRO_FILTER_BILINEAR);
      cairo_paint(cr);
      cairo_restore(cr);
      return;
    }
  }

  const double cx = oval_rect.x + oval_rect.w * 0.5;
  const double cy = oval_rect.y + oval_rect.h * 0.5;
  const double rx = oval_rect.w * 0.5;
  const double ry = oval_rect.h * 0.5;

  EllipsePath(cr, cx + 2.5, cy + 5.0, rx, ry);
  SetSourceColor(cr, Color{72, 6, 8, 18});
  cairo_fill(cr);
  EllipsePath(cr, cx + 1.2, cy + 2.5, rx, ry);
  SetSourceColor(cr, Color{102, 6, 8, 18});
  cairo_fill(cr);

  cairo_save(cr);
  EllipsePath(cr, cx, cy, rx, ry);
  cairo_clip(cr);
  SetVerticalGradient(cr, oval_rect.y, oval_rect.y + oval_rect.h, Color{232, 212, 218, 234},
                      Color{240, 122, 130, 156});
  cairo_rectangle(cr, oval_rect.x, oval_rect.y, oval_rect.w, oval_rect.h);
  cairo_fill(cr);

  const LoadedImage* img =
      cache ? &cache->portraits[static_cast<std::size_t>(clamped)] : nullptr;
  if (img && img->surface && img->width > 0 && img->height > 0) {
    const double sc = std::max(oval_rect.w / static_cast<double>(img->width),
                               oval_rect.h / static_cast<double>(img->height)) *
                      1.05;
    const double dw = static_cast<double>(img->width) * sc;
    const double dh = static_cast<double>(img->height) * sc;
    DrawImageFit(cr, *img, RectF{cx - dw * 0.5, oval_rect.y + (oval_rect.h - dh) * 0.34, dw, dh});
  } else {
    const auto rgb = doax2_mods::GetGirlFallbackRgb(static_cast<std::uint8_t>(clamped));
    const Color base{240, static_cast<std::uint8_t>(std::lround(rgb[0] * 255.0f)),
                     static_cast<std::uint8_t>(std::lround(rgb[1] * 255.0f)),
                     static_cast<std::uint8_t>(std::lround(rgb[2] * 255.0f))};
    cairo_pattern_t* orb = cairo_pattern_create_radial(
        cx - rx * 0.25, cy - ry * 0.30, rx * 0.12, cx, cy, std::max(rx, ry) * 1.15);
    AddStop(orb, 0.0, Lighter(base, 0.38));
    AddStop(orb, 0.62, base);
    AddStop(orb, 1.0, Darker(base, 0.36));
    cairo_set_source(cr, orb);
    cairo_rectangle(cr, oval_rect.x, oval_rect.y, oval_rect.w, oval_rect.h);
    cairo_fill(cr);
    cairo_pattern_destroy(orb);
    DrawStyledText(cr, doax2_mods::GetGirlFallbackInitials(static_cast<std::uint8_t>(clamped)),
                   oval_rect, oval_rect.h * 0.34, TextStyle::kExtraBoldItalic, kTextPrimary,
                   HAlign::kCenter, VAlign::kCenter, true);
  }

  cairo_pattern_t* dome = cairo_pattern_create_radial(
      cx - rx * 0.36, cy - ry * 0.44, rx * 0.04, cx - rx * 0.18, cy - ry * 0.22,
      std::max(rx, ry) * 0.95);
  AddStop(dome, 0.0, Color{148, 255, 255, 255});
  AddStop(dome, 0.36, Color{40, 255, 255, 255});
  AddStop(dome, 1.0, Color{0, 255, 255, 255});
  cairo_set_source(cr, dome);
  cairo_rectangle(cr, oval_rect.x, oval_rect.y, oval_rect.w, oval_rect.h);
  cairo_fill(cr);
  cairo_pattern_destroy(dome);

  cairo_pattern_t* glow = cairo_pattern_create_radial(
      cx + rx * 0.32, cy + ry * 0.48, rx * 0.05, cx + rx * 0.20, cy + ry * 0.34,
      std::max(rx, ry) * 0.72);
  AddStop(glow, 0.0, Color{82, 224, 242, 255});
  AddStop(glow, 1.0, Color{0, 224, 242, 255});
  cairo_set_source(cr, glow);
  cairo_rectangle(cr, oval_rect.x, oval_rect.y, oval_rect.w, oval_rect.h);
  cairo_fill(cr);
  cairo_pattern_destroy(glow);
  cairo_restore(cr);

  if (active_ring) {
    EllipsePath(cr, cx, cy, rx + 2.4, ry + 2.4);
    SetSourceColor(cr, Color{140, 88, 194, 255});
    cairo_set_line_width(cr, 4.0);
    cairo_stroke(cr);
  }
  EllipsePath(cr, cx, cy, rx + 0.8, ry + 0.8);
  SetSourceColor(cr, Color{170, 14, 18, 30});
  cairo_set_line_width(cr, 1.4);
  cairo_stroke(cr);
  EllipsePath(cr, cx, cy, rx, ry);
  SetThreeStopVerticalGradient(cr, oval_rect.y, oval_rect.y + oval_rect.h,
                               Color{248, 252, 255, 255}, Color{205, 190, 206, 228},
                               Color{236, 232, 244, 255}, 0.48);
  cairo_set_line_width(cr, 2.3);
  cairo_stroke(cr);
}

void DrawXboxGlyph(cairo_t* cr, double cx, double cy, double radius, XboxGlyph glyph) {
  auto draw_glyph = [&](cairo_t* tcr, double gx, double gy) {
    if (glyph == XboxGlyph::kLB || glyph == XboxGlyph::kRB || glyph == XboxGlyph::kStart) {
      const double bw = radius * 2.75;
      const double bh = radius * 1.65;
      const RectF br{gx - bw * 0.5, gy - bh * 0.5, bw, bh};
      const double rr = bh * 0.42;
      FillRounded(tcr, RectF{br.x, br.y + 1.5, br.w, br.h}, rr, Color{110, 4, 8, 16});
      RoundedRectPath(tcr, br, rr);
      SetThreeStopVerticalGradient(tcr, br.y, br.y + br.h, Color{250, 240, 246, 252},
                                   Color{245, 194, 206, 220}, Color{245, 148, 162, 180});
      cairo_fill(tcr);
      StrokeRounded(tcr, br, rr, Color{230, 255, 255, 255}, 1.2);
      if (glyph == XboxGlyph::kStart) {
        cairo_new_path(tcr);
        cairo_move_to(tcr, gx - radius * 0.30, gy - radius * 0.54);
        cairo_line_to(tcr, gx + radius * 0.50, gy);
        cairo_line_to(tcr, gx - radius * 0.30, gy + radius * 0.54);
        cairo_close_path(tcr);
        SetSourceColor(tcr, kNavy);
        cairo_fill(tcr);
      } else {
        DrawInkCenteredGlyphText(tcr, glyph == XboxGlyph::kLB ? "LB" : "RB", gx, gy, bh * 0.64,
                                 kNavy, false);
      }
      return;
    }
    if (glyph == XboxGlyph::kDpad) {
      DrawGlossyOrb(tcr, gx, gy, radius, Color{238, 164, 178, 196}, false);
      cairo_arc(tcr, gx, gy, radius, 0.0, 2.0 * kPi);
      SetSourceColor(tcr, Color{220, 245, 250, 255});
      cairo_set_line_width(tcr, 1.2);
      cairo_stroke(tcr);
      const double arm = radius * 0.66;
      const double thick = radius * 0.34;
      FillRounded(tcr, RectF{gx - arm, gy - thick * 0.5, arm * 2.0, thick}, 1.5,
                  Color{240, 22, 30, 44});
      FillRounded(tcr, RectF{gx - thick * 0.5, gy - arm, thick, arm * 2.0}, 1.5,
                  Color{240, 22, 30, 44});
      return;
    }
    const Color base = glyph == XboxGlyph::kB ? kXboxB
                       : glyph == XboxGlyph::kX ? kXboxX
                       : glyph == XboxGlyph::kY ? kXboxY
                                                : kXboxA;
    const char* letter = glyph == XboxGlyph::kB ? "B"
                         : glyph == XboxGlyph::kX ? "X"
                         : glyph == XboxGlyph::kY ? "Y"
                                                  : "A";
    DrawGlossyOrb(tcr, gx, gy, radius, base, true);
    cairo_arc(tcr, gx, gy, radius, 0.0, 2.0 * kPi);
    SetSourceColor(tcr, Color{225, 240, 248, 255});
    cairo_set_line_width(tcr, 1.3);
    cairo_stroke(tcr);
    DrawInkCenteredGlyphText(tcr, letter, gx, gy, radius * 1.24, kTextPrimary, true);
  };

  double sx_px = 1.0;
  double sy_px = 1.0;
  if (GetAxisAlignedDeviceScale(cr, sx_px, sy_px)) {
    const double bw = XboxGlyphWidth(glyph, radius);
    const double bh = radius * 2.0;
    const ChromeCacheKey key{5,
                             std::max(1, static_cast<int>(std::lround(radius * sx_px * 10.0))),
                             std::max(1, static_cast<int>(std::lround(radius * sy_px * 10.0))),
                             static_cast<int>(glyph), 0, 0};
    if (SmallChromeCache().DrawCached(
            cr, key, cx - bw * 0.5, cy - bh * 0.5, bw, bh, 4.0, sx_px, sy_px,
            [&](cairo_t* bcr, const RectF& lr) {
              draw_glyph(bcr, lr.x + lr.w * 0.5, lr.y + lr.h * 0.5);
            })) {
      return;
    }
  }
  draw_glyph(cr, cx, cy);
}

void DrawXboxLegendBar(DrawContext& ctx, const std::vector<LegendItem>& items,
                       const std::string& right_note) {
  cairo_t* cr = ctx.cr;
  const RectF bar{36.0, 844.0, 1528.0, 44.0};
  const bool visible = IntersectsClip(cr, bar, 12.0);
  const double rad = bar.h * 0.5;
  if (visible) {
    auto draw_bar = [&](cairo_t* tcr, const RectF& br) {
      const double brad = br.h * 0.5;
      DrawGlassShadow(tcr, br, brad, 3.0);
      FillGlassSurface(tcr, br, brad, Color{198, 42, 50, 72}, Color{216, 24, 30, 46},
                       Color{226, 20, 26, 40}, 0.50, br.h * 0.48, 56, 12);
      StrokeRounded(tcr, br, brad, Color{195, 214, 228, 244}, 1.5);
    };
    double sx_px = 1.0;
    double sy_px = 1.0;
    if (GetAxisAlignedDeviceScale(cr, sx_px, sy_px)) {
      const ChromeCacheKey key{4,
                               std::max(1, static_cast<int>(std::lround(bar.w * sx_px))),
                               std::max(1, static_cast<int>(std::lround(bar.h * sy_px))), 0, 0, 0};
      if (!LargeChromeCache().DrawCached(cr, key, bar.x, bar.y, bar.w, bar.h, 6.0, sx_px, sy_px,
                                         draw_bar)) {
        draw_bar(cr, bar);
      }
    } else {
      draw_bar(cr, bar);
    }
  }
  (void)rad;

  double x = bar.x + 22.0;
  const double cy = bar.y + bar.h * 0.5;
  const double gr = 12.0;
  for (const auto& item : items) {
    const double gw = XboxGlyphWidth(item.glyph, gr);
    const double lw = MeasureTextWidth(cr, item.label, 17.5, TextStyle::kBold);
    const double item_w = gw + 9.0 + lw + 16.0;
    const RectF hit_r{x - 8.0, bar.y + 4.0, item_w, bar.h - 8.0};
    const bool hovered = item.action && AddHit(ctx, hit_r, item.action, {}, false) == ctx.hover;
    if (visible) {
      if (hovered) {
        FillRounded(cr, hit_r, hit_r.h * 0.5, Color{68, 120, 198, 255});
      }
      DrawXboxGlyph(cr, x + gw * 0.5, cy, gr, item.glyph);
      DrawStyledText(cr, item.label, RectF{x + gw + 9.0, bar.y, lw + 8.0, bar.h}, 17.5,
                     TextStyle::kBold, kTextPrimary, HAlign::kNear, VAlign::kCenter, true);
    }
    x += item_w + 14.0;
  }
  if (visible && !right_note.empty()) {
    const double rx = std::max(x + 12.0, bar.x + bar.w - 460.0);
    DrawStyledText(cr, right_note, RectF{rx, bar.y, std::max(20.0, bar.x + bar.w - 22.0 - rx), bar.h},
                   16.5, TextStyle::kBoldItalic, kTextSecondary, HAlign::kFar, VAlign::kCenter, true);
  }
}

void DrawSubPageChrome(DrawContext& ctx, const std::string& title, std::function<void()> on_home,
                       const std::string& top_right_status) {
  cairo_t* cr = ctx.cr;
  const RectF plaque{28.0, 16.0, 288.0, 72.0};
  const int home_id = on_home ? AddHit(ctx, plaque, std::move(on_home), {}, false) : -1;
  DrawDriftwoodPlaque(cr, plaque, "DOAX2", "RECOMP", "CC's", true);
  if (home_id >= 0 && home_id == ctx.hover) {
    StrokeRounded(cr, RectF{plaque.x + 10.0, plaque.y + 8.0, plaque.w - 20.0, plaque.h - 16.0},
                  16.0, Color{64, 210, 238, 255}, 2.0);
  }
  DrawStyledText(cr, title, RectF{330.0, 22.0, 554.0, 60.0}, 36.0, TextStyle::kExtraBoldItalic,
                 kTextPrimary, HAlign::kNear, VAlign::kCenter, true, 0.6);
  if (!top_right_status.empty()) {
    DrawStyledText(cr, top_right_status, RectF{940.0, 24.0, 624.0, 54.0}, 23.0,
                   TextStyle::kBoldItalic, kTextPrimary, HAlign::kFar, VAlign::kCenter, true, 0.3);
  }
}

void DrawStatus(cairo_t* cr, const std::string& text, bool error, double y, double x, double w) {
  if (text.empty()) return;
  const RectF r{x, y, w, 54.0};
  DrawGlassShadow(cr, r, 14.0, 4.0);
  RoundedRectPath(cr, r, 14.0);
  SetVerticalGradient(cr, r.y, r.y + r.h,
                      error ? Color{220, 152, 34, 52} : Color{216, 36, 54, 78},
                      error ? Color{230, 108, 22, 36} : Color{226, 22, 34, 54});
  cairo_fill(cr);
  StrokeRounded(cr, r, 14.0, error ? Color{235, 255, 168, 174} : kGlassBorderRim, 2.0);
  cairo_arc(cr, r.x + 26.0, r.y + r.h * 0.5, 7.0, 0.0, 2.0 * kPi);
  SetSourceColor(cr, error ? kTropicalCoral : kStatusOk);
  cairo_fill(cr);
  DrawStyledText(cr, text, RectF{r.x + 44.0, r.y, std::max(20.0, r.w - 64.0), r.h}, 20.0,
                 TextStyle::kBold, kTextPrimary, HAlign::kNear, VAlign::kCenter, true);
}

void DrawBadge(cairo_t* cr, const RectF& r, const std::string& label, Color bg, Color fg) {
  const double rad = r.h * 0.5;
  FillGlassRect(cr, r, rad, Lighter(bg, 0.16), Darker(bg, 0.12), r.h * 0.48, 86, 18);
  StrokeRounded(cr, r, rad, Color{190, 238, 246, 255}, 1.25);
  const double font_sz = std::min(14.0, r.h * 0.58);
  const bool light_fg = fg.r > 180 && fg.g > 180 && fg.b > 180;
  if (MeasureTextWidth(cr, label, font_sz, TextStyle::kBold) <= std::max(0.0, r.w - 8.0)) {
    DrawInkCenteredGlyphText(cr, label, r.x + r.w * 0.5, r.y + r.h * 0.5, font_sz, fg, light_fg);
  } else {
    DrawStyledText(cr, label, RectF{r.x + 6.0, r.y, std::max(0.0, r.w - 12.0), r.h}, font_sz,
                   TextStyle::kBold, fg, HAlign::kCenter, VAlign::kCenter, light_fg);
  }
}

void DrawInfoButton(DrawContext& ctx, const RectF& r, const std::string& title,
                    const std::string& text) {
  cairo_t* cr = ctx.cr;
  auto open_cb = ctx.on_open_info;
  const int id = AddHit(ctx, r, [open_cb, title, text] {
    if (open_cb) open_cb(title, text);
  });
  if (!IntersectsClip(cr, r, 12.0)) return;
  const bool hover = (id == ctx.hover || id == ctx.focus);
  const bool focused = (id == ctx.focus);
  auto draw_info = [&](cairo_t* tcr, const RectF& ir) {
    const double cx = ir.x + ir.w * 0.5;
    const double cy = ir.y + ir.h * 0.5;
    const double rad = std::min(ir.w, ir.h) * 0.5;
    DrawGlossyOrb(tcr, cx, cy, rad, hover ? Lighter(kPillBlueMid, 0.18) : kPillBlueMid, true);
    cairo_arc(tcr, cx, cy, rad, 0.0, 2.0 * kPi);
    SetSourceColor(tcr, WithAlpha(kGlassBorderRim, hover ? 255 : 215));
    cairo_set_line_width(tcr, 2.0);
    cairo_stroke(tcr);
    if (focused) DrawFocusHalo(tcr, ir, rad);
    DrawInkCenteredGlyphText(tcr, "?", cx, cy, ir.h * 0.58, kTextPrimary, true);
  };
  double sx_px = 1.0;
  double sy_px = 1.0;
  if (GetAxisAlignedDeviceScale(cr, sx_px, sy_px)) {
    const ChromeCacheKey key{6,
                             std::max(1, static_cast<int>(std::lround(r.w * sx_px))),
                             std::max(1, static_cast<int>(std::lround(r.h * sy_px))),
                             (hover ? 1 : 0) | (focused ? 2 : 0), 0, 0};
    if (SmallChromeCache().DrawCached(cr, key, r.x, r.y, r.w, r.h, 8.0, sx_px, sy_px, draw_info)) {
      return;
    }
  }
  draw_info(cr, r);
}

void DrawRows(DrawContext& ctx, const std::vector<Row>& rows, double top, const RowStyle& style,
              double panel_x, double panel_w) {
  cairo_t* cr = ctx.cr;
  const double inner_left = panel_x + 36.0;
  const double inner_right = panel_x + panel_w - 36.0;
  const double ctrl_w = 372.0;
  const double ctrl_x = inner_right - ctrl_w;
  const double info_sz = std::min(50.0, std::max(34.0, style.height - 14.0));
  const double info_x = ctrl_x - info_sz - 28.0;
  const double title_w = std::max(200.0, info_x - inner_left - 18.0);
  for (std::size_t i = 0; i < rows.size(); ++i) {
    const double y = top + style.height * static_cast<double>(i);
    if (i > 0) DrawGlassDivider(cr, inner_left - 6.0, inner_right + 6.0, y);
    DrawStyledText(cr, rows[i].title, RectF{inner_left, y, title_w, style.height}, style.title_size,
                   TextStyle::kBold, kTextPrimary, HAlign::kNear, VAlign::kCenter, true);
    DrawInfoButton(ctx, RectF{info_x, y + (style.height - info_sz) * 0.5, info_sz, info_sz},
                   rows[i].title, rows[i].explanation);
    const double ch = std::min(52.0, std::max(38.0, style.height - 14.0));
    rows[i].control(ctx, RectF{ctrl_x, y + (style.height - ch) * 0.5, ctrl_w, ch});
  }
}

RectF ToggleRect(const RectF& r) { return RectF{r.x + r.w - 172.0, r.y, 172.0, r.h}; }

void BeginModalCard(DrawContext& ctx, const RectF& card, std::function<void()> on_dismiss,
                    std::uint8_t card_alpha) {
  cairo_t* cr = ctx.cr;
  ctx.hits->clear();
  const RectF everywhere{-4000.0, -4000.0, 9600.0, 8900.0};
  AddHit(ctx, everywhere, std::move(on_dismiss), {}, false);
  SetSourceColor(cr, Color{198, 6, 10, 18});
  cairo_rectangle(cr, everywhere.x, everywhere.y, everywhere.w, everywhere.h);
  cairo_fill(cr);
  AddHit(ctx, card, [] {}, {}, false);
  DrawGlassPanel(cr, card, 16.0, card_alpha);
}

void ShowExampleWindow(const LoadedImage* img, const char* title, GdkPixbuf* icon) {
  if (!img || !img->surface || img->width <= 0 || img->height <= 0) return;
  GtkWidget* win = gtk_window_new(GTK_WINDOW_TOPLEVEL);
  gtk_window_set_title(GTK_WINDOW(win), title);
  if (icon) gtk_window_set_icon(GTK_WINDOW(win), icon);
  int max_w = 1440;
  int max_h = 810;
  if (GdkDisplay* display = gdk_display_get_default()) {
    if (GdkMonitor* mon = gdk_display_get_primary_monitor(display)) {
      GdkRectangle work{};
      gdk_monitor_get_workarea(mon, &work);
      max_w = static_cast<int>(work.width * 0.9);
      max_h = static_cast<int>(work.height * 0.9);
    }
  }
  const double fit = std::min({1.0, static_cast<double>(max_w) / img->width,
                               static_cast<double>(max_h) / img->height});
  gtk_window_set_default_size(GTK_WINDOW(win),
                              std::max(320, static_cast<int>(std::lround(img->width * fit))),
                              std::max(200, static_cast<int>(std::lround(img->height * fit))));
  GtkWidget* area = gtk_drawing_area_new();
  gtk_container_add(GTK_CONTAINER(win), area);
  g_signal_connect(area, "draw", G_CALLBACK(OnExampleWindowDraw), const_cast<LoadedImage*>(img));
  g_signal_connect(win, "key-press-event", G_CALLBACK(OnExampleWindowKey), nullptr);
  gtk_widget_show_all(win);
}

void DrawToggleWithExample(DrawContext& ctx, const RectF& r, bool* value,
                           const LoadedImage* example, const char* title) {
  GdkPixbuf* icon = ctx.window_icon;
  DrawGlassPill(ctx, RectF{r.x, r.y, 172.0, r.h}, "EXAMPLE", 20.0,
                [example, title, icon] { ShowExampleWindow(example, title, icon); },
                ButtonStyle::kNormal);
  DrawToggle(ctx, ToggleRect(r), value);
}

}
