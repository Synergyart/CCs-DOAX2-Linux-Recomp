#pragma once

#include <cairo.h>
#include <gdk-pixbuf/gdk-pixbuf.h>
#include <gtk/gtk.h>

#include <algorithm>
#include <cstddef>
#include <cstdint>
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

inline constexpr Color kOcean{255, 30, 120, 214};
inline constexpr Color kDeepBlue{255, 13, 79, 168};
inline constexpr Color kAqua{255, 61, 181, 240};
inline constexpr Color kLime{255, 184, 224, 42};
inline constexpr Color kGreen{255, 104, 186, 32};
inline constexpr Color kNavy{255, 8, 36, 84};
inline constexpr Color kWhite{255, 255, 255, 255};
inline constexpr Color kSoftText{255, 205, 228, 250};
inline constexpr Color kLightText{255, 225, 238, 255};
inline constexpr Color kAccentLabel{255, 160, 210, 255};
inline constexpr Color kErrorText{255, 255, 170, 170};
inline constexpr Color kWarnFill{235, 198, 138, 22};
inline constexpr Color kDangerFill{235, 178, 34, 56};
inline constexpr Color kBadgeBg{215, 20, 74, 140};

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
enum class ButtonStyle { kNormal, kAccent, kSelected, kUnselected };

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

struct HitArea {
  RectF rect;
  std::function<void()> action;
  int id = -1;
  std::function<void()> right;
};

struct DrawContext {
  cairo_t* cr = nullptr;
  std::vector<HitArea>* hits = nullptr;
  int hover = -1;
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
void RoundedRectPath(cairo_t* cr, const RectF& r, double radius);
void SetVerticalGradient(cairo_t* cr, double y0, double y1, Color top, Color bottom);

void DrawText(cairo_t* cr, const std::string& text, const RectF& rect, double size, bool bold,
              Color color, HAlign halign = HAlign::kCenter, VAlign valign = VAlign::kCenter,
              bool shadow = true);
void DrawSingleLine(cairo_t* cr, const std::string& text, const RectF& rect, double size,
                    bool bold, Color color);
double MeasureWrappedHeight(cairo_t* cr, const std::string& text, double size, bool bold,
                            double width);
void DrawImageFit(cairo_t* cr, const LoadedImage& img, const RectF& dst);

int AddHit(DrawContext& ctx, const RectF& rect, std::function<void()> action,
           std::function<void()> right = {});
void DrawButton(DrawContext& ctx, const RectF& r, const std::string& label, double text_size,
                std::function<void()> action, ButtonStyle style = ButtonStyle::kNormal);
void DrawToggle(DrawContext& ctx, const RectF& r, bool* value);
void DrawSelector(DrawContext& ctx, const RectF& r, const std::string& value,
                  std::function<void(int)> step, bool persist = true);
void DrawPanel(cairo_t* cr, const RectF& r);
void DrawLogo(cairo_t* cr, const LoadedImage& logo, double width);
void DrawStatus(cairo_t* cr, const std::string& text, bool error, double y);
void DrawBadge(cairo_t* cr, const RectF& r, const std::string& label, Color bg, Color fg);
void DrawInfoButton(DrawContext& ctx, const RectF& r, const std::string& title,
                    const std::string& text);
void DrawRows(DrawContext& ctx, const std::vector<Row>& rows, double top, const RowStyle& style);
RectF ToggleRect(const RectF& r);
void BeginModalCard(DrawContext& ctx, const RectF& card, std::function<void()> on_dismiss,
                    std::uint8_t card_alpha = 245);
void ShowExampleWindow(const LoadedImage* img, const char* title, GdkPixbuf* icon);
void DrawToggleWithExample(DrawContext& ctx, const RectF& r, bool* value,
                           const LoadedImage* example, const char* title);

}
