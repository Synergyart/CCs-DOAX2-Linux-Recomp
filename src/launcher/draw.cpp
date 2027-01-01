#include "launcher/draw.h"

#include <pango/pangocairo.h>

#include <cmath>
#include <utility>

namespace doax2_launcher {

namespace {

PangoLayout* MakeTextLayout(cairo_t* cr, const std::string& text, double size, bool bold,
                            double wrap_width, HAlign halign, bool single_line) {
  PangoLayout* layout = pango_cairo_create_layout(cr);
  PangoFontDescription* desc =
      pango_font_description_from_string("Adwaita Sans, Liberation Sans, Noto Sans, Sans");
  pango_font_description_set_weight(desc, bold ? PANGO_WEIGHT_BOLD : PANGO_WEIGHT_NORMAL);
  pango_font_description_set_absolute_size(desc, size * 0.86 * PANGO_SCALE);
  pango_layout_set_font_description(layout, desc);
  pango_font_description_free(desc);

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

gboolean OnExampleWindowDraw(GtkWidget* widget, cairo_t* cr, gpointer user_data) {
  const auto* img = static_cast<const LoadedImage*>(user_data);
  const double cw = static_cast<double>(gtk_widget_get_allocated_width(widget));
  const double ch = static_cast<double>(gtk_widget_get_allocated_height(widget));
  SetSourceColor(cr, Color{255, 4, 18, 44});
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

void RoundedRectPath(cairo_t* cr, const RectF& r, double radius) {
  const double rad = std::min(radius, std::min(r.w, r.h) * 0.5);
  cairo_new_sub_path(cr);
  cairo_arc(cr, r.x + r.w - rad, r.y + rad, rad, -kPi * 0.5, 0.0);
  cairo_arc(cr, r.x + r.w - rad, r.y + r.h - rad, rad, 0.0, kPi * 0.5);
  cairo_arc(cr, r.x + rad, r.y + r.h - rad, rad, kPi * 0.5, kPi);
  cairo_arc(cr, r.x + rad, r.y + rad, rad, kPi, kPi * 1.5);
  cairo_close_path(cr);
}

void SetVerticalGradient(cairo_t* cr, double y0, double y1, Color top, Color bottom) {
  cairo_pattern_t* pat = cairo_pattern_create_linear(0.0, y0, 0.0, y1);
  cairo_pattern_add_color_stop_rgba(pat, 0.0, top.r / 255.0, top.g / 255.0, top.b / 255.0,
                                    top.a / 255.0);
  cairo_pattern_add_color_stop_rgba(pat, 1.0, bottom.r / 255.0, bottom.g / 255.0, bottom.b / 255.0,
                                    bottom.a / 255.0);
  cairo_set_source(cr, pat);
  cairo_pattern_destroy(pat);
}

void DrawText(cairo_t* cr, const std::string& text, const RectF& rect, double size, bool bold,
              Color color, HAlign halign, VAlign valign, bool shadow) {
  if (text.empty()) return;
  PangoLayout* layout = MakeTextLayout(cr, text, size, bold, rect.w, halign, false);
  PangoRectangle logical{};
  pango_layout_get_extents(layout, nullptr, &logical);
  const double text_h = static_cast<double>(logical.height) / PANGO_SCALE;
  double dy = rect.y;
  if (valign == VAlign::kCenter) {
    dy = rect.y + (rect.h - text_h) * 0.5;
  } else if (valign == VAlign::kFar) {
    dy = rect.y + rect.h - text_h;
  }
  cairo_save(cr);
  cairo_rectangle(cr, rect.x - 2.0, rect.y - 2.0, rect.w + 4.0, rect.h + 4.0);
  cairo_clip(cr);
  if (shadow) {
    SetSourceColor(cr, Color{110, 0, 20, 50});
    cairo_move_to(cr, rect.x + 1.5, dy + 2.0);
    pango_cairo_show_layout(cr, layout);
  }
  SetSourceColor(cr, color);
  cairo_move_to(cr, rect.x, dy);
  pango_cairo_show_layout(cr, layout);
  cairo_restore(cr);
  g_object_unref(layout);
}

void DrawSingleLine(cairo_t* cr, const std::string& text, const RectF& rect, double size,
                    bool bold, Color color) {
  if (text.empty()) return;
  PangoLayout* layout = MakeTextLayout(cr, text, size, bold, rect.w, HAlign::kNear, true);
  PangoRectangle logical{};
  pango_layout_get_extents(layout, nullptr, &logical);
  const double text_h = static_cast<double>(logical.height) / PANGO_SCALE;
  const double dy = rect.y + (rect.h - text_h) * 0.5;
  cairo_save(cr);
  cairo_rectangle(cr, rect.x, rect.y, rect.w, rect.h);
  cairo_clip(cr);
  SetSourceColor(cr, color);
  cairo_move_to(cr, rect.x, dy);
  pango_cairo_show_layout(cr, layout);
  cairo_restore(cr);
  g_object_unref(layout);
}

double MeasureWrappedHeight(cairo_t* cr, const std::string& text, double size, bool bold,
                            double width) {
  PangoLayout* layout = MakeTextLayout(cr, text, size, bold, width, HAlign::kNear, false);
  PangoRectangle logical{};
  pango_layout_get_extents(layout, nullptr, &logical);
  g_object_unref(layout);
  return static_cast<double>(logical.height) / PANGO_SCALE;
}

void DrawImageFit(cairo_t* cr, const LoadedImage& img, const RectF& dst) {
  if (!img.surface || img.width <= 0 || img.height <= 0) return;
  cairo_save(cr);
  cairo_translate(cr, dst.x, dst.y);
  cairo_scale(cr, dst.w / static_cast<double>(img.width), dst.h / static_cast<double>(img.height));
  cairo_set_source_surface(cr, img.surface, 0.0, 0.0);
  cairo_pattern_set_filter(cairo_get_source(cr), CAIRO_FILTER_BEST);
  cairo_paint(cr);
  cairo_restore(cr);
}

int AddHit(DrawContext& ctx, const RectF& rect, std::function<void()> action,
           std::function<void()> right) {
  const int id = static_cast<int>(ctx.hits->size());
  ctx.hits->push_back({rect, std::move(action), id, std::move(right)});
  return id;
}

void DrawButton(DrawContext& ctx, const RectF& r, const std::string& label, double text_size,
                std::function<void()> action, ButtonStyle style) {
  cairo_t* cr = ctx.cr;
  const int id = AddHit(ctx, r, std::move(action));
  const bool hover = id == ctx.hover;
  const bool accent = style == ButtonStyle::kAccent;
  const bool selected = style == ButtonStyle::kSelected;
  Color top = accent ? kLime : selected ? kAqua : kOcean;
  Color bottom = accent ? kGreen : selected ? kOcean : kDeepBlue;
  if (style == ButtonStyle::kUnselected) {
    top = Color{215, 24, 58, 112};
    bottom = Color{215, 8, 36, 84};
  }
  if (hover) {
    top = Lighter(top, 0.25);
    bottom = Lighter(bottom, 0.18);
  }

  RoundedRectPath(cr, RectF{r.x, r.y + 4.0, r.w, r.h}, r.h * 0.5);
  SetSourceColor(cr, Color{70, 0, 20, 60});
  cairo_fill(cr);

  RoundedRectPath(cr, r, r.h * 0.5);
  SetVerticalGradient(cr, r.y, r.y + r.h, top, bottom);
  cairo_fill(cr);

  const RectF gloss{r.x + r.h * 0.25, r.y + 3.0, std::max(0.0, r.w - r.h * 0.5), r.h * 0.42};
  if (gloss.w > 2.0) {
    RoundedRectPath(cr, gloss, gloss.h * 0.5);
    SetVerticalGradient(cr, gloss.y, gloss.y + gloss.h, Color{110, 255, 255, 255},
                        Color{0, 255, 255, 255});
    cairo_fill(cr);
  }

  RoundedRectPath(cr, r, r.h * 0.5);
  const std::uint8_t alpha =
      (selected || hover) ? 255 : (style == ButtonStyle::kUnselected ? 110 : 170);
  SetSourceColor(cr, WithAlpha(kWhite, alpha));
  cairo_set_line_width(cr, selected ? 3.5 : 2.0);
  cairo_stroke(cr);

  const Color fg = accent ? kNavy
                   : style == ButtonStyle::kUnselected ? Color{255, 190, 210, 235}
                                                       : kWhite;
  DrawText(cr, label, r, text_size, true, fg, HAlign::kCenter, VAlign::kCenter, !accent);
}

void DrawToggle(DrawContext& ctx, const RectF& r, bool* value) {
  cairo_t* cr = ctx.cr;
  auto save_cb = ctx.on_settings_changed;
  const int id = AddHit(ctx, r, [value, save_cb] {
    *value = !*value;
    if (save_cb) save_cb();
  });
  const bool hover = id == ctx.hover;
  Color top = *value ? kLime : Color{255, 70, 92, 128};
  Color bottom = *value ? kGreen : Color{255, 40, 58, 92};
  if (hover) {
    top = Lighter(top, 0.20);
    bottom = Lighter(bottom, 0.15);
  }
  RoundedRectPath(cr, r, r.h * 0.5);
  SetVerticalGradient(cr, r.y, r.y + r.h, top, bottom);
  cairo_fill(cr);

  RoundedRectPath(cr, r, r.h * 0.5);
  SetSourceColor(cr, WithAlpha(kWhite, 200));
  cairo_set_line_width(cr, 2.5);
  cairo_stroke(cr);

  const double knob = r.h - 10.0;
  const double kx = *value ? r.x + r.w - knob - 5.0 : r.x + 5.0;
  cairo_arc(cr, kx + knob * 0.5, r.y + 5.0 + knob * 0.5, knob * 0.5, 0.0, 2.0 * kPi);
  SetSourceColor(cr, kWhite);
  cairo_fill(cr);

  const RectF text = *value ? RectF{r.x + 12.0, r.y, r.w - knob - 22.0, r.h}
                            : RectF{r.x + knob + 12.0, r.y, r.w - knob - 22.0, r.h};
  DrawText(cr, *value ? "ON" : "OFF", text, 24.0, true, *value ? kNavy : kWhite, HAlign::kCenter,
           VAlign::kCenter, !*value);
}

void DrawSelector(DrawContext& ctx, const RectF& r, const std::string& value,
                  std::function<void(int)> step, bool persist) {
  cairo_t* cr = ctx.cr;
  RoundedRectPath(cr, r, r.h * 0.5);
  SetVerticalGradient(cr, r.y, r.y + r.h, kOcean, kDeepBlue);
  cairo_fill(cr);

  RoundedRectPath(cr, r, r.h * 0.5);
  SetSourceColor(cr, WithAlpha(kWhite, 190));
  cairo_set_line_width(cr, 2.5);
  cairo_stroke(cr);

  auto save_cb = persist ? ctx.on_settings_changed : std::function<void()>{};
  const double arrow = r.h * 1.1;
  const RectF left{r.x, r.y, arrow, r.h};
  const RectF right{r.x + r.w - arrow, r.y, arrow, r.h};
  const RectF middle{r.x + arrow, r.y, r.w - 2.0 * arrow, r.h};
  const int left_id = AddHit(ctx, left, [step, save_cb] {
    step(-1);
    if (save_cb) save_cb();
  });
  const int middle_id = AddHit(ctx, middle, [step, save_cb] {
    step(+1);
    if (save_cb) save_cb();
  });
  const int right_id = AddHit(ctx, right, [step, save_cb] {
    step(+1);
    if (save_cb) save_cb();
  });
  for (const auto& [rect, id] : {std::pair{left, left_id}, std::pair{right, right_id}}) {
    if (id == ctx.hover) {
      const double rad = std::min(rect.w, rect.h) * 0.5 - 7.0;
      if (rad > 1.0) {
        cairo_arc(cr, rect.x + rect.w * 0.5, rect.y + rect.h * 0.5, rad, 0.0, 2.0 * kPi);
        SetSourceColor(cr, Color{70, 255, 255, 255});
        cairo_fill(cr);
      }
    }
  }
  DrawText(cr, "\xE2\x80\xB9", left, 42.0, true, kWhite);
  DrawText(cr, "\xE2\x80\xBA", right, 42.0, true, kWhite);
  DrawText(cr, value, middle, 22.0, true, middle_id == ctx.hover ? Lighter(kLime, 0.3) : kWhite);
}

void DrawPanel(cairo_t* cr, const RectF& r) {
  RoundedRectPath(cr, r, 32.0);
  SetSourceColor(cr, Color{205, 8, 36, 84});
  cairo_fill(cr);
  RoundedRectPath(cr, r, 32.0);
  SetSourceColor(cr, Color{150, 120, 200, 255});
  cairo_set_line_width(cr, 2.5);
  cairo_stroke(cr);
}

void DrawLogo(cairo_t* cr, const LoadedImage& logo, double width) {
  if (!logo.surface || logo.width <= 0) return;
  const double height =
      width * static_cast<double>(logo.height) / static_cast<double>(logo.width);
  DrawImageFit(cr, logo, RectF{22.0, 14.0, width, height});
}

void DrawStatus(cairo_t* cr, const std::string& text, bool error, double y) {
  if (text.empty()) return;
  const RectF r{220.0, y, 1160.0, 58.0};
  RoundedRectPath(cr, r, 29.0);
  SetSourceColor(cr, error ? Color{215, 150, 20, 60} : Color{190, 8, 36, 84});
  cairo_fill(cr);
  DrawText(cr, text, RectF{r.x + 20.0, r.y, r.w - 40.0, r.h}, 21.0, true, kWhite);
}

void DrawBadge(cairo_t* cr, const RectF& r, const std::string& label, Color bg, Color fg) {
  RoundedRectPath(cr, r, r.h * 0.5);
  SetSourceColor(cr, bg);
  cairo_fill(cr);
  RoundedRectPath(cr, r, r.h * 0.5);
  SetSourceColor(cr, WithAlpha(kWhite, 140));
  cairo_set_line_width(cr, 1.5);
  cairo_stroke(cr);
  DrawText(cr, label, RectF{r.x + 6.0, r.y, std::max(0.0, r.w - 12.0), r.h},
           std::min(14.5, r.h * 0.58), true, fg, HAlign::kCenter, VAlign::kCenter, false);
}

void DrawInfoButton(DrawContext& ctx, const RectF& r, const std::string& title,
                    const std::string& text) {
  cairo_t* cr = ctx.cr;
  auto open_cb = ctx.on_open_info;
  const int id = AddHit(ctx, r, [open_cb, title, text] {
    if (open_cb) open_cb(title, text);
  });
  const bool hover = id == ctx.hover;
  const double cx = r.x + r.w * 0.5;
  const double cy = r.y + r.h * 0.5;
  const double rad = std::min(r.w, r.h) * 0.5;

  cairo_arc(cr, cx, cy + 3.0, rad, 0.0, 2.0 * kPi);
  SetSourceColor(cr, Color{70, 0, 20, 60});
  cairo_fill(cr);

  cairo_arc(cr, cx, cy, rad, 0.0, 2.0 * kPi);
  SetVerticalGradient(cr, r.y, r.y + r.h, hover ? Lighter(kAqua, 0.25) : kAqua,
                      hover ? Lighter(kOcean, 0.2) : kOcean);
  cairo_fill(cr);

  cairo_arc(cr, cx, cy, rad, 0.0, 2.0 * kPi);
  SetSourceColor(cr, WithAlpha(kWhite, hover ? 255 : 210));
  cairo_set_line_width(cr, 2.5);
  cairo_stroke(cr);

  DrawText(cr, "?", r, r.h * 0.62, true, kWhite);
}

void DrawRows(DrawContext& ctx, const std::vector<Row>& rows, double top, const RowStyle& style) {
  cairo_t* cr = ctx.cr;
  for (std::size_t i = 0; i < rows.size(); ++i) {
    const double y = top + style.height * static_cast<double>(i);
    if (i > 0) {
      SetSourceColor(cr, Color{70, 160, 210, 255});
      cairo_set_line_width(cr, 1.5);
      cairo_move_to(cr, 186.0, y);
      cairo_line_to(cr, 1414.0, y);
      cairo_stroke(cr);
    }
    DrawText(cr, rows[i].title, RectF{192.0, y, 740.0, style.height}, style.title_size, true,
             kWhite, HAlign::kNear, VAlign::kCenter);
    const double info_sz = std::min(56.0, style.height - 10.0);
    DrawInfoButton(ctx, RectF{958.0, y + (style.height - info_sz) * 0.5, info_sz, info_sz},
                   rows[i].title, rows[i].explanation);
    const double control_h = std::min(58.0, style.height - 14.0);
    rows[i].control(ctx, RectF{1046.0, y + (style.height - control_h) * 0.5, 372.0, control_h});
  }
}

RectF ToggleRect(const RectF& r) { return RectF{r.x + r.w - 172.0, r.y, 172.0, r.h}; }

void BeginModalCard(DrawContext& ctx, const RectF& card, std::function<void()> on_dismiss,
                    std::uint8_t card_alpha) {
  cairo_t* cr = ctx.cr;
  ctx.hits->clear();
  const RectF everywhere{-4000.0, -4000.0, 9600.0, 8900.0};
  AddHit(ctx, everywhere, std::move(on_dismiss));
  SetSourceColor(cr, Color{150, 4, 18, 44});
  cairo_rectangle(cr, everywhere.x, everywhere.y, everywhere.w, everywhere.h);
  cairo_fill(cr);

  AddHit(ctx, card, [] {});
  RoundedRectPath(cr, card, 36.0);
  SetSourceColor(cr, Color{card_alpha, 8, 36, 84});
  cairo_fill(cr);
  RoundedRectPath(cr, card, 36.0);
  SetSourceColor(cr, Color{220, 140, 210, 255});
  cairo_set_line_width(cr, 3.0);
  cairo_stroke(cr);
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
  DrawButton(ctx, RectF{r.x, r.y, 172.0, r.h}, "EXAMPLE", 22.0,
             [example, title, icon] { ShowExampleWindow(example, title, icon); });
  DrawToggle(ctx, ToggleRect(r), value);
}

}
