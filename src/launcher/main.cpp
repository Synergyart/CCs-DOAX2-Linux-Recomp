#include <dlfcn.h>
#include <gdk/gdkkeysyms.h>
#include <gtk/gtk.h>
#include <sys/types.h>

#include <algorithm>
#include <clocale>
#include <cmath>
#include <cstdlib>
#include <filesystem>
#include <memory>
#include <set>
#include <string>
#include <utility>
#include <vector>

#include "launcher/config.h"
#include "launcher/draw.h"
#include "launcher/host.h"
#include "launcher/input_controller.h"
#include "launcher/mod_manager_ui.h"
#include "launcher/pages.h"
#include "launcher/save_editor_ui.h"
#include "launcher_assets_data.h"

namespace {

using namespace doax2_launcher;

constexpr const char* kRunningStatus = "DOAX2 is running. Logs are saved in out/game/logs.";

struct Layout {
  double scale = 1.0;
  double x = 0.0;
  double y = 0.0;
};

struct LauncherWindow {
  std::filesystem::path exe_dir;
  std::filesystem::path root;
  GtkWidget* window = nullptr;
  GtkWidget* canvas = nullptr;
  GdkCursor* hand_cursor = nullptr;
  GdkPixbuf* icon_pixbuf = nullptr;

  Settings settings;
  Page page = Page::kMain;
  std::vector<std::pair<int, int>> modes;
  std::vector<VulkanGpuInfo> gpus;
  std::vector<HitArea> hits;
  int hover = -1;
  std::string status;
  bool status_error = false;
  Layout layout;

  LoadedImage background;
  LoadedImage logo;
  LoadedImage controller;
  LoadedImage example_supersample;
  LoadedImage example_fxaa;

  cairo_surface_t* bg_cache = nullptr;
  int bg_cache_w = 0;
  int bg_cache_h = 0;
  int bg_cache_scale = 1;

  std::unique_ptr<InfoPopup> info;
  InputController input;
  SaveEditor save_editor;
  ModManagerUi mod_manager;
  guint status_timer_id = 0;
  pid_t game_pid = 0;
  guint game_watch_id = 0;

  void QueueRedraw() const {
    if (canvas) gtk_widget_queue_draw(canvas);
  }

  void PersistSettings() const { SaveSettings(root, settings); }

  void SetStatus(std::string text, bool error) {
    status = std::move(text);
    status_error = error;
  }

  bool IsGameRunning() const {
    return IsExecutableRunning(FindGameExecutable(root, exe_dir), game_pid);
  }
};

std::vector<std::pair<int, int>> CollectDisplayModes(int current_w, int current_h) {
  std::set<std::pair<int, int>> unique = {
      {1280, 720},  {1366, 768},  {1600, 900},  {1920, 1080},
      {2560, 1440}, {3840, 2160}, {1280, 800},  {1920, 1200},
      {2560, 1600},
  };
  auto add_mode = [&](int w, int h) {
    if (w >= 640 && w <= 4095 && h >= 480 && h <= 4095) unique.emplace(w, h);
  };

  if (GdkDisplay* display = gdk_display_get_default()) {
    const int n = gdk_display_get_n_monitors(display);
    for (int i = 0; i < n; ++i) {
      GdkMonitor* mon = gdk_display_get_monitor(display, i);
      if (!mon) continue;
      GdkRectangle geom{};
      gdk_monitor_get_geometry(mon, &geom);
      const int scale = std::max(1, gdk_monitor_get_scale_factor(mon));
      add_mode(geom.width * scale, geom.height * scale);
      add_mode(geom.width, geom.height);
    }
  }

  if (const char* env_disp = std::getenv("DISPLAY"); env_disp && *env_disp) {
    struct XrrScreenSize {
      int width;
      int height;
      int mwidth;
      int mheight;
    };
    void* x11 = dlopen("libX11.so.6", RTLD_LAZY | RTLD_LOCAL);
    void* xrr = dlopen("libXrandr.so.2", RTLD_LAZY | RTLD_LOCAL);
    if (x11 && xrr) {
      using PfnXOpenDisplay = void* (*)(const char*);
      using PfnXCloseDisplay = int (*)(void*);
      using PfnXDefaultRootWindow = unsigned long (*)(void*);
      using PfnXRRGetScreenInfo = void* (*)(void*, unsigned long);
      using PfnXRRConfigSizes = XrrScreenSize* (*)(void*, int*);
      using PfnXRRFreeScreenConfigInfo = void (*)(void*);

      auto open_display = reinterpret_cast<PfnXOpenDisplay>(dlsym(x11, "XOpenDisplay"));
      auto close_display = reinterpret_cast<PfnXCloseDisplay>(dlsym(x11, "XCloseDisplay"));
      auto default_root = reinterpret_cast<PfnXDefaultRootWindow>(dlsym(x11, "XDefaultRootWindow"));
      auto get_info = reinterpret_cast<PfnXRRGetScreenInfo>(dlsym(xrr, "XRRGetScreenInfo"));
      auto config_sizes = reinterpret_cast<PfnXRRConfigSizes>(dlsym(xrr, "XRRConfigSizes"));
      auto free_info =
          reinterpret_cast<PfnXRRFreeScreenConfigInfo>(dlsym(xrr, "XRRFreeScreenConfigInfo"));

      if (open_display && close_display && default_root && get_info && config_sizes && free_info) {
        if (void* dpy = open_display(nullptr)) {
          if (void* info = get_info(dpy, default_root(dpy))) {
            int count = 0;
            XrrScreenSize* sizes = config_sizes(info, &count);
            for (int i = 0; i < count && sizes; ++i) add_mode(sizes[i].width, sizes[i].height);
            free_info(info);
          }
          close_display(dpy);
        }
      }
    }
    if (xrr) dlclose(xrr);
    if (x11) dlclose(x11);
  }

  unique.emplace(current_w, current_h);
  std::vector<std::pair<int, int>> modes(unique.begin(), unique.end());
  std::sort(modes.begin(), modes.end(), [](auto a, auto b) {
    const int area_a = a.first * a.second;
    const int area_b = b.first * b.second;
    return area_a < area_b || (area_a == area_b && a.first < b.first);
  });
  return modes;
}

gboolean OnStatusPollTick(gpointer user_data) {
  auto& app = *static_cast<LauncherWindow*>(user_data);
  if (app.page == Page::kInput && app.input.IsControllerTab() && app.input.PollStatusChanged()) {
    app.QueueRedraw();
  }
  return G_SOURCE_CONTINUE;
}

void OnGameExited(GPid pid, gint, gpointer user_data) {
  auto& app = *static_cast<LauncherWindow*>(user_data);
  g_spawn_close_pid(pid);
  if (app.game_pid == pid) app.game_pid = 0;
  app.game_watch_id = 0;
  if (app.status == kRunningStatus) {
    app.SetStatus("", false);
    app.QueueRedraw();
  }
}

void LaunchGame(LauncherWindow& app) {
  app.PersistSettings();
  std::filesystem::path active_mods_manifest;
  std::string mod_err;
  if (!app.mod_manager.PrepareLaunchManifest(app.root, app.settings, active_mods_manifest,
                                             mod_err)) {
    app.SetStatus(mod_err, true);
    return;
  }
  const LaunchCommand cmd =
      BuildLaunchCommand(app.root, app.exe_dir, app.settings, app.gpus, active_mods_manifest);
  if (!cmd.error.empty()) {
    app.SetStatus(cmd.error, true);
    return;
  }
  const pid_t pid = SpawnGameProcess(cmd);
  if (pid < 0) {
    app.SetStatus("Unable to start DOAX2 (fork failed).", true);
    return;
  }
  app.game_pid = pid;
  if (app.game_watch_id) g_source_remove(app.game_watch_id);
  app.game_watch_id = g_child_watch_add(pid, OnGameExited, &app);
  app.SetStatus(kRunningStatus, false);
}

void EnsureBackgroundCache(LauncherWindow& app, int width, int height, int scale_factor) {
  if (app.bg_cache && app.bg_cache_w == width && app.bg_cache_h == height &&
      app.bg_cache_scale == scale_factor) {
    return;
  }
  if (app.bg_cache) {
    cairo_surface_destroy(app.bg_cache);
    app.bg_cache = nullptr;
  }
  app.bg_cache_w = width;
  app.bg_cache_h = height;
  app.bg_cache_scale = scale_factor;
  app.bg_cache = cairo_image_surface_create(CAIRO_FORMAT_ARGB32, width * scale_factor,
                                            height * scale_factor);
  cairo_surface_set_device_scale(app.bg_cache, scale_factor, scale_factor);
  cairo_t* bg = cairo_create(app.bg_cache);
  if (app.background.surface && app.background.width > 0 && app.background.height > 0) {
    const double iw = static_cast<double>(app.background.width);
    const double ih = static_cast<double>(app.background.height);
    const double cover = std::max(width / iw, height / ih);
    const double dw = iw * cover;
    const double dh = ih * cover;
    DrawImageFit(bg, app.background, RectF{(width - dw) * 0.5, (height - dh) * 0.5, dw, dh});
  } else {
    SetSourceColor(bg, kDeepBlue);
    cairo_rectangle(bg, 0.0, 0.0, width, height);
    cairo_fill(bg);
  }
  cairo_destroy(bg);
}

gboolean OnCanvasDraw(GtkWidget* widget, cairo_t* cr, gpointer user_data) {
  auto& app = *static_cast<LauncherWindow*>(user_data);
  const int width = std::max(1, gtk_widget_get_allocated_width(widget));
  const int height = std::max(1, gtk_widget_get_allocated_height(widget));
  const int scale_factor = std::max(1, gtk_widget_get_scale_factor(widget));

  app.layout.scale = std::max(0.05, std::min(width / kDesignW, height / kDesignH));
  app.layout.x = (width - kDesignW * app.layout.scale) * 0.5;
  app.layout.y = (height - kDesignH * app.layout.scale) * 0.5;

  EnsureBackgroundCache(app, width, height, scale_factor);
  cairo_set_source_surface(cr, app.bg_cache, 0.0, 0.0);
  cairo_paint(cr);

  if (app.page == Page::kMain) {
    const double top = app.layout.y + 620.0 * app.layout.scale;
    SetVerticalGradient(cr, top - 2.0, static_cast<double>(height) + 2.0, Color{0, 8, 36, 84},
                        Color{170, 8, 36, 84});
    cairo_rectangle(cr, 0.0, top, static_cast<double>(width), static_cast<double>(height) - top);
    cairo_fill(cr);
  }

  cairo_save(cr);
  cairo_translate(cr, app.layout.x, app.layout.y);
  cairo_scale(cr, app.layout.scale, app.layout.scale);
  app.hits.clear();

  DrawContext ctx;
  ctx.cr = cr;
  ctx.hits = &app.hits;
  ctx.hover = app.hover;
  ctx.on_settings_changed = [&app] { app.PersistSettings(); };
  ctx.on_open_info = [&app](const std::string& title, const std::string& text) {
    app.info = std::make_unique<InfoPopup>(InfoPopup{title, text});
  };
  ctx.window_icon = app.icon_pixbuf;

  const PageEnv env{
      app.root,
      app.settings,
      app.modes,
      app.gpus,
      app.logo,
      app.controller,
      app.example_supersample,
      app.example_fxaa,
      app.status,
      app.status_error,
      app.input,
      [&app](Page target) { app.page = target; },
      [&app] { LaunchGame(app); },
      [&app] {
        app.save_editor.Open(app.root);
        app.page = Page::kSaveEditor;
      },
      [&app] {
        app.mod_manager.Open(app.root, app.settings);
        app.page = Page::kMods;
      },
      app.mod_manager.MainButtonLabel(app.settings),
      [&app] { app.PersistSettings(); },
      [&app] { app.QueueRedraw(); },
  };

  switch (app.page) {
    case Page::kMain:
      PaintMain(ctx, env);
      break;
    case Page::kSettings:
      PaintSettings(ctx, env);
      break;
    case Page::kGraphics:
      PaintGraphics(ctx, env);
      break;
    case Page::kInput:
      PaintInput(ctx, env);
      break;
    case Page::kPhotos:
      PaintPhotos(ctx, env);
      break;
    case Page::kSaveEditor:
      app.save_editor.Paint(ctx, app.logo, GTK_WINDOW(app.window), app.IsGameRunning(),
                            [&app] { app.page = Page::kMain; });
      break;
    case Page::kMods:
      app.mod_manager.Paint(
          ctx, app.root, app.settings, app.logo, GTK_WINDOW(app.window), app.IsGameRunning(),
          [&app] { app.PersistSettings(); },
          [&app] { app.page = Page::kMain; });
      break;
  }
  DrawInfoPopupOverlay(ctx, app.info);
  cairo_restore(cr);
  return FALSE;
}

int HitTest(const LauncherWindow& app, double px, double py) {
  const double dx = (px - app.layout.x) / app.layout.scale;
  const double dy = (py - app.layout.y) / app.layout.scale;
  for (auto it = app.hits.rbegin(); it != app.hits.rend(); ++it) {
    if (it->rect.Contains(dx, dy)) return it->id;
  }
  return -1;
}

void UpdateCursor(const LauncherWindow& app, int hover) {
  if (!app.canvas) return;
  if (GdkWindow* win = gtk_widget_get_window(app.canvas)) {
    gdk_window_set_cursor(win, hover >= 0 ? app.hand_cursor : nullptr);
  }
}

gboolean OnMotion(GtkWidget*, GdkEventMotion* event, gpointer user_data) {
  auto& app = *static_cast<LauncherWindow*>(user_data);
  const int hover = HitTest(app, event->x, event->y);
  if (hover != app.hover) {
    app.hover = hover;
    UpdateCursor(app, hover);
    app.QueueRedraw();
  }
  return FALSE;
}

gboolean OnLeave(GtkWidget*, GdkEventCrossing*, gpointer user_data) {
  auto& app = *static_cast<LauncherWindow*>(user_data);
  if (app.hover != -1) {
    app.hover = -1;
    UpdateCursor(app, -1);
    app.QueueRedraw();
  }
  return FALSE;
}

gboolean OnScroll(GtkWidget*, GdkEventScroll* event, gpointer user_data) {
  auto& app = *static_cast<LauncherWindow*>(user_data);
  if (app.page != Page::kSaveEditor && app.page != Page::kMods) return FALSE;
  double delta = 0.0;
  if (event->direction == GDK_SCROLL_UP) {
    delta = -1.0;
  } else if (event->direction == GDK_SCROLL_DOWN) {
    delta = 1.0;
  } else if (event->direction == GDK_SCROLL_SMOOTH) {
    delta = event->delta_y;
  } else {
    return FALSE;
  }
  const bool handled = app.page == Page::kSaveEditor ? app.save_editor.HandleScroll(delta)
                                                     : app.mod_manager.HandleScroll(delta);
  if (handled) {
    app.QueueRedraw();
    return TRUE;
  }
  return FALSE;
}

gboolean OnButtonRelease(GtkWidget*, GdkEventButton* event, gpointer user_data) {
  if (event->button != 1 && event->button != 3) return FALSE;
  auto& app = *static_cast<LauncherWindow*>(user_data);
  const bool was_capturing = app.input.IsCapturing();
  app.input.CancelCapture();
  const int hit = HitTest(app, event->x, event->y);
  if (app.page == Page::kSaveEditor && app.save_editor.HandleClickBeforeHit(hit)) return TRUE;
  if (app.page == Page::kMods && app.mod_manager.HandleClickBeforeHit(hit)) return TRUE;

  if (hit >= 0 && hit < static_cast<int>(app.hits.size())) {
    const Page before = app.page;
    auto action = event->button == 1 ? app.hits[static_cast<std::size_t>(hit)].action
                                     : app.hits[static_cast<std::size_t>(hit)].right;
    if (action) action();
    if (app.page != before) {
      app.SetStatus("", false);
      app.info.reset();
      app.input.ClearNote();
    }
    app.hover = -1;
    UpdateCursor(app, -1);
    app.QueueRedraw();
  } else if (was_capturing || app.page == Page::kSaveEditor || app.page == Page::kMods) {
    app.QueueRedraw();
  }
  return TRUE;
}

gboolean OnKeyPress(GtkWidget*, GdkEventKey* event, gpointer user_data) {
  auto& app = *static_cast<LauncherWindow*>(user_data);
  const guint kv = event->keyval;
  if (app.input.IsCapturing()) {
    bool changed = false;
    app.input.HandleKey(kv, app.settings, changed);
    if (changed) app.PersistSettings();
    app.QueueRedraw();
    return TRUE;
  }
  if (kv == GDK_KEY_Escape && app.info) {
    app.info.reset();
    app.QueueRedraw();
    return TRUE;
  }
  if (app.page == Page::kSaveEditor) {
    bool leave = false;
    if (app.save_editor.HandleKey(kv, GTK_WINDOW(app.window), app.IsGameRunning(), leave)) {
      if (leave) app.page = Page::kMain;
      app.QueueRedraw();
      return TRUE;
    }
  }
  if (app.page == Page::kMods) {
    bool leave = false;
    if (app.mod_manager.HandleKey(kv, event->string, GTK_WINDOW(app.window), leave)) {
      if (leave) app.page = Page::kMain;
      app.QueueRedraw();
      return TRUE;
    }
  }
  if (kv == GDK_KEY_Escape && app.page != Page::kMain) {
    app.page = Page::kMain;
    app.QueueRedraw();
    return TRUE;
  }
  if ((kv == GDK_KEY_Return || kv == GDK_KEY_KP_Enter) && app.page == Page::kMain) {
    LaunchGame(app);
    app.QueueRedraw();
    return TRUE;
  }
  return FALSE;
}

gboolean OnDeleteEvent(GtkWidget*, GdkEvent*, gpointer user_data) {
  auto& app = *static_cast<LauncherWindow*>(user_data);
  if (!app.save_editor.RequestClose(GTK_WINDOW(app.window), "closing the launcher",
                                    app.IsGameRunning())) {
    return TRUE;
  }
  app.PersistSettings();
  return FALSE;
}

}

int main(int argc, char** argv) {
  gtk_init(&argc, &argv);
  std::setlocale(LC_NUMERIC, "C");

  LauncherWindow app;
  const auto exe = doax2_launcher::ExecutablePath();
  app.exe_dir = exe.empty() ? std::filesystem::current_path() : exe.parent_path();
  app.root = doax2_launcher::ResolveProjectRoot(app.exe_dir);
  doax2_launcher::BackupSaves(app.root);

  app.icon_pixbuf = doax2_launcher::DecodePixbuf(doax2_launcher_assets::kAssetIconPng,
                                                 sizeof(doax2_launcher_assets::kAssetIconPng));
  app.background = doax2_launcher::LoadEmbeddedImage(
      doax2_launcher_assets::kAssetBackgroundJpg,
      sizeof(doax2_launcher_assets::kAssetBackgroundJpg));
  app.logo = doax2_launcher::LoadEmbeddedImage(doax2_launcher_assets::kAssetLogoPng,
                                               sizeof(doax2_launcher_assets::kAssetLogoPng));
  app.controller = doax2_launcher::LoadEmbeddedImage(
      doax2_launcher_assets::kAssetControllerPng,
      sizeof(doax2_launcher_assets::kAssetControllerPng));
  app.example_supersample = doax2_launcher::LoadEmbeddedImage(
      doax2_launcher_assets::kAssetPhotoSupersampleJpg,
      sizeof(doax2_launcher_assets::kAssetPhotoSupersampleJpg));
  app.example_fxaa = doax2_launcher::LoadEmbeddedImage(
      doax2_launcher_assets::kAssetPhotoFxaaJpg,
      sizeof(doax2_launcher_assets::kAssetPhotoFxaaJpg));

  app.settings = doax2_launcher::LoadSettings(app.root);
  app.mod_manager.RefreshSummary(app.root, app.settings);
  app.modes = CollectDisplayModes(app.settings.width, app.settings.height);
  app.gpus = doax2_launcher::EnumerateVulkanGpus();

  if (doax2_launcher::FindGameDataRoot(app.root).empty()) {
    app.SetStatus("Extract your game disc into \"extracted game files here\" (or \"game\") to play.",
                  true);
  }

  app.window = gtk_window_new(GTK_WINDOW_TOPLEVEL);
  gtk_window_set_title(GTK_WINDOW(app.window), "CCs-DOAX2-Linux-Recomp Launcher");
  if (app.icon_pixbuf) gtk_window_set_icon(GTK_WINDOW(app.window), app.icon_pixbuf);

  int initial_w = static_cast<int>(doax2_launcher::kDesignW);
  int initial_h = static_cast<int>(doax2_launcher::kDesignH);
  if (GdkDisplay* display = gdk_display_get_default()) {
    app.hand_cursor = gdk_cursor_new_from_name(display, "pointer");
    if (!app.hand_cursor) app.hand_cursor = gdk_cursor_new_from_name(display, "hand2");
    GdkMonitor* mon = gdk_display_get_primary_monitor(display);
    if (!mon && gdk_display_get_n_monitors(display) > 0) mon = gdk_display_get_monitor(display, 0);
    if (mon) {
      GdkRectangle work{};
      gdk_monitor_get_workarea(mon, &work);
      const double fit = std::min({1.0, (work.width - 40.0) / doax2_launcher::kDesignW,
                                   (work.height - 80.0) / doax2_launcher::kDesignH});
      if (fit > 0.25) {
        initial_w = static_cast<int>(std::lround(doax2_launcher::kDesignW * fit));
        initial_h = static_cast<int>(std::lround(doax2_launcher::kDesignH * fit));
      }
    }
  }
  gtk_window_set_default_size(GTK_WINDOW(app.window), initial_w, initial_h);
  gtk_widget_set_size_request(app.window, static_cast<int>(doax2_launcher::kDesignW / 2.0),
                              static_cast<int>(doax2_launcher::kDesignH / 2.0));
  gtk_window_set_position(GTK_WINDOW(app.window), GTK_WIN_POS_CENTER);

  app.canvas = gtk_drawing_area_new();
  gtk_widget_add_events(app.canvas, GDK_POINTER_MOTION_MASK | GDK_LEAVE_NOTIFY_MASK |
                                        GDK_BUTTON_PRESS_MASK | GDK_BUTTON_RELEASE_MASK |
                                        GDK_SCROLL_MASK | GDK_SMOOTH_SCROLL_MASK);
  gtk_container_add(GTK_CONTAINER(app.window), app.canvas);

  g_signal_connect(app.canvas, "draw", G_CALLBACK(OnCanvasDraw), &app);
  g_signal_connect(app.canvas, "motion-notify-event", G_CALLBACK(OnMotion), &app);
  g_signal_connect(app.canvas, "leave-notify-event", G_CALLBACK(OnLeave), &app);
  g_signal_connect(app.canvas, "scroll-event", G_CALLBACK(OnScroll), &app);
  g_signal_connect(app.canvas, "button-release-event", G_CALLBACK(OnButtonRelease), &app);
  g_signal_connect(app.window, "key-press-event", G_CALLBACK(OnKeyPress), &app);
  g_signal_connect(app.window, "delete-event", G_CALLBACK(OnDeleteEvent), &app);
  g_signal_connect(app.window, "destroy", G_CALLBACK(gtk_main_quit), nullptr);

  app.status_timer_id = g_timeout_add(1000, OnStatusPollTick, &app);

  gtk_widget_show_all(app.window);
  gtk_main();

  app.input.Shutdown();
  if (app.status_timer_id) {
    g_source_remove(app.status_timer_id);
    app.status_timer_id = 0;
  }
  if (app.game_watch_id) {
    g_source_remove(app.game_watch_id);
    app.game_watch_id = 0;
  }
  if (app.bg_cache) {
    cairo_surface_destroy(app.bg_cache);
    app.bg_cache = nullptr;
  }
  app.background.Reset();
  app.logo.Reset();
  app.controller.Reset();
  app.example_supersample.Reset();
  app.example_fxaa.Reset();
  if (app.icon_pixbuf) {
    g_object_unref(app.icon_pixbuf);
    app.icon_pixbuf = nullptr;
  }
  if (app.hand_cursor) {
    g_object_unref(app.hand_cursor);
    app.hand_cursor = nullptr;
  }
  return 0;
}
