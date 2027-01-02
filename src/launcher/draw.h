#pragma once

#include <cairo.h>
#include <gdk-pixbuf/gdk-pixbuf.h>
#include <gtk/gtk.h>

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <string>
#include <vector>

namespace doax2_launcher {

inline constexpr double kDesignW = 1600.0;
inline constexpr double kDesignH = 900.0;
inline constexpr double kPi = 3.14159265358979323846;

struct Color {
  std::uint8_t a;
  std::uint8_t r;
  std::uint8_t g;
  std::uint8_t b;
};

inline constexpr Color kPillBlueTop{224, 74, 166, 255};
inline constexpr Color kPillBlueMid{218, 34, 122, 236};
inline constexpr Color kPillBlueBot{232, 28, 108, 224};
inline constexpr Color kPillBlueBounce{125, 130, 224, 255};
inline constexpr Color kPillBlueRim{230, 204, 238, 255};
inline constexpr Color kPillBlueOuter{150, 18, 56, 118};

inline constexpr Color kPillSilverTop{214, 228, 238, 248};
inline constexpr Color kPillSilverMid{192, 158, 174, 198};
inline constexpr Color kPillSilverBot{210, 122, 138, 162};
inline constexpr Color kPillSilverRimTop{244, 255, 255, 255};
inline constexpr Color kPillSilverRimBot{185, 174, 188, 208};
inline constexpr Color kPillSilverOuter{165, 68, 82, 104};

inline constexpr Color kPillSmokeTop{184, 88, 100, 124};
inline constexpr Color kPillSmokeMid{196, 56, 66, 88};
inline constexpr Color kPillSmokeBot{208, 44, 54, 74};

inline constexpr Color kPlayGreenTop{236, 134, 228, 72};
inline constexpr Color kPlayGreenMid{234, 62, 178, 34};
inline constexpr Color kPlayGreenBot{244, 34, 138, 24};
inline constexpr Color kPlayGreenBounce{140, 184, 255, 118};
inline constexpr Color kPlayGreenOuter{160, 16, 68, 12};

inline constexpr Color kDangerTop{230, 228, 78, 88};
inline constexpr Color kDangerMid{232, 196, 48, 60};
inline constexpr Color kDangerBot{240, 156, 30, 44};
inline constexpr Color kDangerOuter{165, 82, 14, 22};

inline constexpr Color kGlassPanelTop{196, 48, 56, 78};
inline constexpr Color kGlassPanelMid{212, 30, 36, 54};
inline constexpr Color kGlassPanelBot{220, 38, 46, 66};
inline constexpr Color kGlassHeaderTop{212, 68, 76, 102};
inline constexpr Color kGlassHeaderBot{218, 38, 44, 64};
inline constexpr Color kGlassBorderRim{230, 226, 238, 252};
inline constexpr Color kGlassBorderOuter{150, 18, 24, 38};
inline constexpr Color kGlassWellBg{176, 18, 24, 38};

inline constexpr Color kDriftwoodLight{246, 196, 184, 162};
inline constexpr Color kDriftwoodMid{246, 140, 128, 110};
inline constexpr Color kDriftwoodDark{248, 78, 70, 58};
inline constexpr Color kDriftwoodGrain{102, 46, 40, 32};

inline constexpr Color kXboxA{255, 68, 196, 52};
inline constexpr Color kXboxB{255, 226, 54, 48};
inline constexpr Color kXboxX{255, 48, 142, 246};
inline constexpr Color kXboxY{255, 244, 190, 28};

inline constexpr Color kTropicalGold{255, 252, 212, 92};
inline constexpr Color kTropicalCoral{255, 246, 120, 96};
inline constexpr Color kStatusOk{255, 116, 232, 92};
inline constexpr Color kTextPrimary{255, 255, 255, 255};
inline constexpr Color kTextSecondary{255, 206, 220, 238};
inline constexpr Color kTextMuted{218, 170, 188, 212};

inline constexpr Color kDeepBlue{255, 22, 86, 186};
inline constexpr Color kAqua{255, 74, 166, 255};
inline constexpr Color kGreen{255, 58, 174, 34};
inline constexpr Color kNavy{255, 14, 28, 52};
inline constexpr Color kLightText{255, 228, 238, 252};
inline constexpr Color kAccentLabel{255, 154, 214, 255};
inline constexpr Color kErrorText{255, 255, 152, 154};
inline constexpr Color kWarnFill{235, 208, 146, 28};
inline constexpr Color kDangerFill{235, 186, 40, 58};
inline constexpr Color kBadgeBg{210, 34, 90, 164};

struct RectF {
  double x = 0.0;
  double y = 0.0;
  double w = 0.0;
  double h = 0.0;

  bool Contains(double px, double py) const {
    return px >= x && px <= x + w && py >= y && py <= y + h;
  }
};

enum class HAlign { kNear, kCenter, kFar };
enum class VAlign { kNear, kCenter, kFar };
enum class ButtonStyle { kNormal, kAccent, kSelected, kUnselected, kDanger };
enum class TextStyle { kNormal, kBold, kBoldItalic, kExtraBoldItalic };
enum class XboxGlyph { kA, kB, kX, kY, kLB, kRB, kStart, kDpad };

struct LegendItem {
  XboxGlyph glyph = XboxGlyph::kA;
  std::string label;
  std::function<void()> action;
};

struct LoadedImage {
  cairo_surface_t* surface = nullptr;
  int width = 0;
  int height = 0;

  void Reset() {
    if (surface) {
      cairo_surface_destroy(surface);
      surface = nullptr;
    }
    width = 0;
    height = 0;
  }
};

struct GirlPortraitCache {
  std::array<LoadedImage, 9> portraits{};
  std::uint64_t generation = 0;

  GirlPortraitCache() = default;
  ~GirlPortraitCache();
  GirlPortraitCache(const GirlPortraitCache&) = delete;
  GirlPortraitCache& operator=(const GirlPortraitCache&) = delete;

  void LoadFromGameRoot(const std::filesystem::path& game_data_root);
  void Reset();
};

struct HitArea {
  RectF rect;
  std::function<void()> action;
  int id = -1;
  std::function<void()> right;
  bool focusable = true;
  bool animates = false;
};

struct DrawContext {
  cairo_t* cr = nullptr;
  std::vector<HitArea>* hits = nullptr;
  int hover = -1;
  int focus = -1;
  const GirlPortraitCache* portraits = nullptr;
  std::function<double(int)> get_pill_anim;
  std::function<void()> on_settings_changed;
  std::function<void(const std::string&, const std::string&)> on_open_info;
  GdkPixbuf* window_icon = nullptr;
};

struct Row {
  std::string title;
  std::string explanation;
  std::function<void(DrawContext&, const RectF&)> control;
};

struct RowStyle {
  double height = 80.0;
  double title_size = 30.0;
};

template <typename T>
void StepOption(T& value, const std::vector<T>& options, int direction) {
  auto it = std::find(options.begin(), options.end(), value);
  int index = it == options.end() ? 0 : static_cast<int>(it - options.begin());
  index = (index + direction + static_cast<int>(options.size())) % static_cast<int>(options.size());
  value = options[static_cast<std::size_t>(index)];
}

GdkPixbuf* DecodePixbuf(const std::uint8_t* data, std::size_t size);
LoadedImage LoadEmbeddedImage(const std::uint8_t* data, std::size_t size);

void SetSourceColor(cairo_t* cr, Color c);
Color WithAlpha(Color c, std::uint8_t a);
Color Lighter(Color c, double amount);
Color Darker(Color c, double amount);
Color MixColor(Color a, Color b, double t);
void RoundedRectPath(cairo_t* cr, const RectF& r, double radius);
void SetVerticalGradient(cairo_t* cr, double y0, double y1, Color top, Color bottom);
void SetHorizontalGradient(cairo_t* cr, double x0, double x1, Color left, Color right);
void FillGlassRect(cairo_t* cr, const RectF& r, double radius, Color top, Color bot, double sheen_h,
                   std::uint8_t sheen_top_a, std::uint8_t sheen_mid_a);

inline constexpr int kChevronLeft = 0;
inline constexpr int kChevronRight = 1;
inline constexpr int kChevronUp = 2;
inline constexpr int kChevronDown = 3;

void DrawVectorChevron(cairo_t* cr, double cx, double cy, double size, int dir, Color color,
                       double line_width);
void DrawStyledText(cairo_t* cr, const std::string& text, const RectF& rect, double size,
                    TextStyle style, Color color, HAlign halign = HAlign::kCenter,
                    VAlign valign = VAlign::kCenter, bool strong_shadow = true,
                    double letter_spacing_pt = 0.0);
void DrawText(cairo_t* cr, const std::string& text, const RectF& rect, double size, bool bold,
              Color color, HAlign halign = HAlign::kCenter, VAlign valign = VAlign::kCenter,
              bool shadow = true);
void DrawSingleLine(cairo_t* cr, const std::string& text, const RectF& rect, double size,
                    bool bold, Color color, bool shadow = false);
double MeasureTextWidth(cairo_t* cr, const std::string& text, double size, TextStyle style,
                        double letter_spacing_pt = 0.0);
double MeasureWrappedHeight(cairo_t* cr, const std::string& text, double size, bool bold,
                            double width);
void DrawImageFit(cairo_t* cr, const LoadedImage& img, const RectF& dst);
void DrawImageCover(cairo_t* cr, const LoadedImage& img, const RectF& dst, double radius = 0.0);

int AddHit(DrawContext& ctx, const RectF& rect, std::function<void()> action,
           std::function<void()> right = {}, bool focusable = true, bool animates = false);
int DrawGlassPill(DrawContext& ctx, const RectF& r, const std::string& label, double text_size,
                  std::function<void()> action, ButtonStyle style = ButtonStyle::kNormal,
                  bool expand_on_active = false, const std::string& badge_text = {},
                  Color badge_bg = {}, const XboxGlyph* trailing_glyph = nullptr);
void DrawToggle(DrawContext& ctx, const RectF& r, bool* value);
void DrawSelector(DrawContext& ctx, const RectF& r, const std::string& value,
                  std::function<void(int)> step, bool persist = true);
void DrawGlassPanel(cairo_t* cr, const RectF& r, double radius = 14.0,
                    std::uint8_t alpha_override = 0);
void DrawGlassCardHeader(cairo_t* cr, const RectF& r, const std::string& title,
                         double font_size = 28.0, HAlign align = HAlign::kCenter,
                         const std::string& right_label = {});
void DrawGlassWell(cairo_t* cr, const RectF& r, double radius = 10.0, bool focused = false);
void DrawGlassDivider(cairo_t* cr, double x0, double x1, double y);
void DrawGlassScrollbar(DrawContext& ctx, const RectF& track, double scroll, double max_scroll,
                        double view_h);
void DrawDriftwoodPlaque(cairo_t* cr, const RectF& r, const std::string& title_top,
                         const std::string& title_sub, const std::string& tag = {},
                         bool compact = false);
void DrawPortraitBubble(cairo_t* cr, const RectF& oval_rect, const GirlPortraitCache* cache,
                        int girl_id, bool active_ring = false);
void DrawXboxGlyph(cairo_t* cr, double cx, double cy, double radius, XboxGlyph glyph);
void DrawXboxLegendBar(DrawContext& ctx, const std::vector<LegendItem>& items,
                       const std::string& right_note = {});
void DrawSubPageChrome(DrawContext& ctx, const std::string& title, std::function<void()> on_home,
                       const std::string& top_right_status = {});
void DrawStatus(cairo_t* cr, const std::string& text, bool error, double y, double x = 160.0,
                double w = 1280.0);
void DrawBadge(cairo_t* cr, const RectF& r, const std::string& label, Color bg, Color fg);
void DrawInfoButton(DrawContext& ctx, const RectF& r, const std::string& title,
                    const std::string& text);
void DrawRows(DrawContext& ctx, const std::vector<Row>& rows, double top, const RowStyle& style,
              double panel_x = 150.0, double panel_w = 1300.0);
RectF ToggleRect(const RectF& r);
void BeginModalCard(DrawContext& ctx, const RectF& card, std::function<void()> on_dismiss,
                    std::uint8_t card_alpha = 236);
void ShowExampleWindow(const LoadedImage* img, const char* title, GdkPixbuf* icon);
void DrawToggleWithExample(DrawContext& ctx, const RectF& r, bool* value,
                           const LoadedImage* example, const char* title);

}
