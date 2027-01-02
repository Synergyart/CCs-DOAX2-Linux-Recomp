#include <dlfcn.h>
#include <gdk/gdkkeysyms.h>
#include <gtk/gtk.h>
#include <sys/types.h>

#include <algorithm>
#include <array>
#include <clocale>
#include <cmath>
#include <cstdlib>
#include <filesystem>
#include <limits>
#include <memory>
#include <set>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>

#include "launcher/config.h"
#include "launcher/draw.h"
#include "launcher/host.h"
#include "launcher/input_controller.h"
#include "launcher/mod_manager_ui.h"
#include "launcher/pages.h"
#include "launcher/save_core.h"
#include "launcher/save_editor_ui.h"
#include "launcher_assets_data.h"

namespace {

using namespace doax2_launcher;

constexpr const char* kRunningStatus = "DOAX2 is running. Logs are saved in out/game/logs.";
constexpr double kPageFadeMs = 160.0;
constexpr double kHoverInstantSeed = 0.42;
constexpr double kHoverReleaseSeed = 0.72;
constexpr double kHoverRate = 36.0;
constexpr double kAnimSnapEpsilon = 0.01;
constexpr std::array<const char*, doax2_save::kGirlCount> kGirlBackgroundSlugs = {
    "tina", "kasumi", "helena", "leifang", "ayane", "hitomi", "lisa", "christie", "kokoro"};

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
  int focus = -1;
  std::string status;
  bool status_error = false;
  Layout layout;

  LoadedImage active_girl_bg;
  int active_girl_bg_id = -1;
  LoadedImage preview_morning;
  LoadedImage preview_evening;
  LoadedImage preview_night;
  LoadedImage controller;
  LoadedImage example_supersample;
  LoadedImage example_fxaa;
  GirlPortraitCache portraits;
  VacationPreview vacation;

  cairo_surface_t* bg_cache_main = nullptr;
  cairo_surface_t* bg_cache_sub = nullptr;
  int bg_cache_w = 0;
  int bg_cache_h = 0;
  int bg_cache_scale = 1;

  cairo_surface_t* frame_cache = nullptr;
  int frame_cache_w = 0;
  int frame_cache_h = 0;
  int frame_cache_scale = 1;

  std::unordered_map<int, double> pill_anim;
  double page_fade_t = 1.0;
  gint64 page_fade_start_us = 0;
  gint64 anim_last_tick_us = 0;
  bool no_anim = false;
  guint anim_tick_id = 0;

  std::unique_ptr<InfoPopup> info;
  InputController input;
  SaveEditor save_editor;
  ModManagerUi mod_manager;
  guint status_timer_id = 0;
  guint nav_timer_id = 0;
  pid_t game_pid = 0;
  guint game_watch_id = 0;

  void QueueRedraw() const {
    if (canvas) gtk_widget_queue_draw(canvas);
  }
  void QueueDesignRect(const RectF& dr) const {
    if (!canvas) return;
    const int cw = gtk_widget_get_allocated_width(canvas);
    const int ch = gtk_widget_get_allocated_height(canvas);
    if (cw <= 0 || ch <= 0) {
      gtk_widget_queue_draw(canvas);
      return;
    }
    const int x0 = std::clamp(static_cast<int>(std::floor(layout.x + dr.x * layout.scale)), 0, cw);
    const int y0 = std::clamp(static_cast<int>(std::floor(layout.y + dr.y * layout.scale)), 0, ch);
    const int x1 =
        std::clamp(static_cast<int>(std::ceil(layout.x + (dr.x + dr.w) * layout.scale)), 0, cw);
    const int y1 =
        std::clamp(static_cast<int>(std::ceil(layout.y + (dr.y + dr.h) * layout.scale)), 0, ch);
    if (x1 > x0 && y1 > y0) {
      gtk_widget_queue_draw_area(canvas, x0, y0, x1 - x0, y1 - y0);
    }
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

void UpdateCursor(const LauncherWindow& app, int hover) {
  if (!app.canvas) return;
  if (GdkWindow* win = gtk_widget_get_window(app.canvas)) {
    gdk_window_set_cursor(win, hover >= 0 ? app.hand_cursor : nullptr);
  }
}

void ClearFocusAndRedraw(LauncherWindow& app, bool clear_pills = false) {
  app.focus = -1;
  if (clear_pills) app.pill_anim.clear();
  app.QueueRedraw();
}

LoadedImage LoadImageFromFile(const std::filesystem::path& path) {
  LoadedImage img;
  std::error_code ec;
  if (!std::filesystem::is_regular_file(path, ec) || ec) return img;
  GError* err = nullptr;
  GdkPixbuf* pixbuf = gdk_pixbuf_new_from_file(path.c_str(), &err);
  if (err) g_error_free(err);
  if (!pixbuf) return img;
  img.width = gdk_pixbuf_get_width(pixbuf);
  img.height = gdk_pixbuf_get_height(pixbuf);
  img.surface = gdk_cairo_surface_create_from_pixbuf(pixbuf, 1, nullptr);
  g_object_unref(pixbuf);
  return img;
}

void InvalidateBackgroundCache(LauncherWindow& app) {
  if (app.bg_cache_main) {
    cairo_surface_destroy(app.bg_cache_main);
    app.bg_cache_main = nullptr;
  }
  if (app.bg_cache_sub) {
    cairo_surface_destroy(app.bg_cache_sub);
    app.bg_cache_sub = nullptr;
  }
}

void InvalidateFrameCache(LauncherWindow& app) {
  if (app.frame_cache) {
    cairo_surface_destroy(app.frame_cache);
    app.frame_cache = nullptr;
  }
}

struct EmbeddedAssetView {
  const std::uint8_t* data;
  std::size_t size;
};

EmbeddedAssetView EmbeddedGirlBackground(int girl_id) {
  static constexpr std::array<EmbeddedAssetView, doax2_save::kGirlCount> kAssets = {{
      {doax2_launcher_assets::kAssetBgTinaJpg, sizeof(doax2_launcher_assets::kAssetBgTinaJpg)},
      {doax2_launcher_assets::kAssetBgKasumiJpg, sizeof(doax2_launcher_assets::kAssetBgKasumiJpg)},
      {doax2_launcher_assets::kAssetBgHelenaJpg, sizeof(doax2_launcher_assets::kAssetBgHelenaJpg)},
      {doax2_launcher_assets::kAssetBgLeifangJpg,
       sizeof(doax2_launcher_assets::kAssetBgLeifangJpg)},
      {doax2_launcher_assets::kAssetBgAyaneJpg, sizeof(doax2_launcher_assets::kAssetBgAyaneJpg)},
      {doax2_launcher_assets::kAssetBgHitomiJpg, sizeof(doax2_launcher_assets::kAssetBgHitomiJpg)},
      {doax2_launcher_assets::kAssetBgLisaJpg, sizeof(doax2_launcher_assets::kAssetBgLisaJpg)},
      {doax2_launcher_assets::kAssetBgChristieJpg,
       sizeof(doax2_launcher_assets::kAssetBgChristieJpg)},
      {doax2_launcher_assets::kAssetBgKokoroJpg, sizeof(doax2_launcher_assets::kAssetBgKokoroJpg)},
  }};
  const int idx = (girl_id >= 0 && girl_id < doax2_save::kGirlCount) ? girl_id : 5;
  return kAssets[static_cast<std::size_t>(idx)];
}

void RefreshGirlBackground(LauncherWindow& app) {
  const int target_girl =
      (app.vacation.active && app.vacation.player_girl >= 0 &&
       app.vacation.player_girl < doax2_save::kGirlCount)
          ? app.vacation.player_girl
          : 5;
  if (target_girl == app.active_girl_bg_id && app.active_girl_bg.surface) return;
  app.active_girl_bg_id = target_girl;
  app.active_girl_bg.Reset();
  InvalidateBackgroundCache(app);

  const std::filesystem::path bg_dir = app.root / "resources" / "launcher" / "backgrounds";
  std::error_code ec;
  if (std::filesystem::is_directory(bg_dir, ec) && !ec) {
    const char* slug = kGirlBackgroundSlugs[static_cast<std::size_t>(target_girl)];
    static constexpr std::array<const char*, 4> kExtensions = {".jpg", ".jpeg", ".png", ".webp"};
    for (const char* ext : kExtensions) {
      const std::filesystem::path candidate = bg_dir / (std::string(slug) + ext);
      if (!std::filesystem::is_regular_file(candidate, ec) || ec) continue;
      LoadedImage loaded = LoadImageFromFile(candidate);
      if (loaded.surface && loaded.width > 0 && loaded.height > 0) {
        app.active_girl_bg = loaded;
        return;
      }
      loaded.Reset();
    }
  }

  const EmbeddedAssetView embedded = EmbeddedGirlBackground(target_girl);
  app.active_girl_bg = LoadEmbeddedImage(embedded.data, embedded.size);
}

void ApplyPreviewGirlOverride(VacationPreview& vacation) {
  const char* raw = std::getenv("DOAX2_LAUNCHER_PREVIEW_GIRL");
  if (!raw || raw[0] == '\0') return;
  std::string norm;
  for (const char* p = raw; *p != '\0'; ++p) {
    const char ch = *p;
    if (ch >= 'A' && ch <= 'Z') {
      norm.push_back(static_cast<char>(ch - 'A' + 'a'));
    } else if (ch != ' ' && ch != '_' && ch != '-') {
      norm.push_back(ch);
    }
  }
  int girl_id = -1;
  if (norm.size() == 1 && norm[0] >= '0' && norm[0] <= '8') {
    girl_id = norm[0] - '0';
  } else {
    for (int i = 0; i < doax2_save::kGirlCount; ++i) {
      if (norm == kGirlBackgroundSlugs[static_cast<std::size_t>(i)]) {
        girl_id = i;
        break;
      }
    }
  }
  if (girl_id < 0 || girl_id >= doax2_save::kGirlCount) return;
  const int prev_player = vacation.player_girl;
  vacation.active = true;
  if (vacation.day <= 0) vacation.day = 1;
  vacation.player_girl = girl_id;
  if (vacation.partner_girl == girl_id) {
    vacation.partner_girl =
        (prev_player >= 0 && prev_player < doax2_save::kGirlCount && prev_player != girl_id)
            ? prev_player
            : (girl_id == 1 ? 5 : 1);
  }
}

void ApplyPreviewTimeOfDayOverride(VacationPreview& vacation) {
  const char* raw = std::getenv("DOAX2_LAUNCHER_PREVIEW_TOD");
  if (!raw || raw[0] == '\0') return;
  std::string val(raw);
  for (char& ch : val) {
    if (ch >= 'A' && ch <= 'Z') ch = static_cast<char>(ch - 'A' + 'a');
  }
  if (val == "morning") {
    vacation.time_of_day = 0;
  } else if (val == "noon" || val == "day" || val == "daytime") {
    vacation.time_of_day = 1;
  } else if (val == "evening") {
    vacation.time_of_day = 2;
  } else if (val == "night") {
    vacation.time_of_day = 3;
  }
}

void RefreshVacationPreview(LauncherWindow& app) {
  app.vacation = VacationPreview{};
  const auto save_path = doax2_save::FindRecompSaveFile(app.root);
  if (!save_path.empty()) {
    doax2_save::SaveDocument doc;
    std::string err;
    if (doc.Load(save_path, true, err)) {
      const doax2_save::VacationState vs = doc.InspectVacation();
      app.vacation.active = vs.active;
      app.vacation.day = vs.day;
      app.vacation.time_of_day = vs.active ? vs.time_of_day : 0;
      if (vs.active && vs.player_girl >= 0 && vs.player_girl < doax2_save::kGirlCount) {
        app.vacation.player_girl = vs.player_girl;
        app.vacation.partner_girl = vs.partner_girl;
        app.vacation.money = doc.Money(vs.player_girl);
      }
    }
  }
  ApplyPreviewGirlOverride(app.vacation);
  ApplyPreviewTimeOfDayOverride(app.vacation);
  RefreshGirlBackground(app);
}

void StopAnimTimer(LauncherWindow& app) {
  if (app.anim_tick_id) {
    if (app.canvas) gtk_widget_remove_tick_callback(app.canvas, app.anim_tick_id);
    app.anim_tick_id = 0;
  }
}

bool IsAnimatedHit(const LauncherWindow& app, int id) {
  return id >= 0 && id < static_cast<int>(app.hits.size()) &&
         app.hits[static_cast<std::size_t>(id)].animates;
}

bool NeedsAnimation(const LauncherWindow& app) {
  if (app.no_anim) return false;
  if (app.page_fade_t < 0.999) return true;
  for (const auto& [id, val] : app.pill_anim) {
    const double target = (id == app.hover || id == app.focus) ? 1.0 : 0.0;
    if (std::abs(val - target) >= kAnimSnapEpsilon) return true;
  }
  return false;
}

void QueuePillRect(const LauncherWindow& app, int id) {
  if (id < 0 || id >= static_cast<int>(app.hits.size())) return;
  const RectF& r = app.hits[static_cast<std::size_t>(id)].rect;
  app.QueueDesignRect(RectF{r.x - 18.0, r.y - 14.0, r.w + 56.0, r.h + 28.0});
}

gboolean OnAnimTick(GtkWidget*, GdkFrameClock*, gpointer user_data) {
  auto& app = *static_cast<LauncherWindow*>(user_data);
  if (app.no_anim) {
    app.page_fade_t = 1.0;
    app.pill_anim.clear();
    app.anim_tick_id = 0;
    app.QueueRedraw();
    return G_SOURCE_REMOVE;
  }

  const gint64 now_us = g_get_monotonic_time();
  const double dt = std::clamp(static_cast<double>(now_us - app.anim_last_tick_us) / 1000000.0,
                               0.0, 0.15);
  app.anim_last_tick_us = now_us;

  bool still_running = false;
  bool fading_step = false;
  if (app.page_fade_t < 1.0) {
    fading_step = true;
    const double raw =
        std::clamp(static_cast<double>(now_us - app.page_fade_start_us) / 1000.0 / kPageFadeMs,
                   0.0, 1.0);
    if (raw >= 1.0) {
      app.page_fade_t = 1.0;
    } else {
      const double inv = 1.0 - raw;
      app.page_fade_t = 1.0 - inv * inv * inv;
      still_running = true;
    }
  }

  const double step = dt > 0.0 ? (1.0 - std::exp(-kHoverRate * dt)) : 0.0;
  bool has_pill_box = false;
  double bx0 = 0.0;
  double by0 = 0.0;
  double bx1 = 0.0;
  double by1 = 0.0;
  auto include_pill = [&](int id) {
    if (id < 0 || id >= static_cast<int>(app.hits.size())) return;
    const RectF& r = app.hits[static_cast<std::size_t>(id)].rect;
    const double x0 = r.x - 18.0;
    const double y0 = r.y - 14.0;
    const double x1 = r.x + r.w + 38.0;
    const double y1 = r.y + r.h + 14.0;
    if (!has_pill_box) {
      bx0 = x0;
      by0 = y0;
      bx1 = x1;
      by1 = y1;
      has_pill_box = true;
    } else {
      bx0 = std::min(bx0, x0);
      by0 = std::min(by0, y0);
      bx1 = std::max(bx1, x1);
      by1 = std::max(by1, y1);
    }
  };

  for (auto it = app.pill_anim.begin(); it != app.pill_anim.end();) {
    const double target = (it->first == app.hover || it->first == app.focus) ? 1.0 : 0.0;
    const double prev_val = it->second;
    if (step > 0.0) it->second += (target - it->second) * step;
    if (std::abs(it->second - target) < kAnimSnapEpsilon) {
      it->second = target;
      if (std::abs(it->second - prev_val) > 1e-6) include_pill(it->first);
      if (target == 0.0) {
        it = app.pill_anim.erase(it);
        continue;
      }
    } else {
      include_pill(it->first);
      still_running = true;
    }
    ++it;
  }

  if (fading_step) {
    app.QueueRedraw();
  } else if (has_pill_box) {
    app.QueueDesignRect(RectF{bx0, by0, bx1 - bx0, by1 - by0});
  }
  if (!still_running) {
    app.anim_tick_id = 0;
    return G_SOURCE_REMOVE;
  }
  return G_SOURCE_CONTINUE;
}

void EnsureAnimRunning(LauncherWindow& app, bool queue_full = true) {
  if (app.no_anim) {
    app.page_fade_t = 1.0;
    app.pill_anim.clear();
    StopAnimTimer(app);
    if (queue_full) app.QueueRedraw();
    return;
  }
  if (NeedsAnimation(app) && !app.anim_tick_id && app.canvas) {
    app.anim_last_tick_us = g_get_monotonic_time();
    app.anim_tick_id = gtk_widget_add_tick_callback(app.canvas, OnAnimTick, &app, nullptr);
  }
  if (queue_full) app.QueueRedraw();
}

void NotifyPillTargetsChanged(LauncherWindow& app, int prev_hover = -2, int prev_focus = -2) {
  if (app.no_anim) {
    app.pill_anim.clear();
    StopAnimTimer(app);
    app.QueueRedraw();
    return;
  }
  for (auto& [id, val] : app.pill_anim) {
    const bool active = (id == app.hover || id == app.focus);
    if (!active && val > kHoverReleaseSeed) val = kHoverReleaseSeed;
  }
  if (IsAnimatedHit(app, app.hover)) {
    double& val = app.pill_anim[app.hover];
    if (val < kHoverInstantSeed) val = kHoverInstantSeed;
  }
  if (IsAnimatedHit(app, app.focus)) {
    double& val = app.pill_anim[app.focus];
    if (val < kHoverInstantSeed) val = kHoverInstantSeed;
  }

  auto pill_or_none = [&](int id) { return id == -1 || IsAnimatedHit(app, id); };
  const bool partial_main = app.page == Page::kMain && !app.info && app.page_fade_t >= 0.999 &&
                            prev_hover != -2 && pill_or_none(prev_hover) &&
                            pill_or_none(app.hover) && pill_or_none(prev_focus) &&
                            pill_or_none(app.focus);
  if (partial_main) {
    QueuePillRect(app, prev_hover);
    QueuePillRect(app, app.hover);
    QueuePillRect(app, prev_focus);
    QueuePillRect(app, app.focus);
    for (const auto& [id, val] : app.pill_anim) {
      (void)val;
      QueuePillRect(app, id);
    }
    app.QueueDesignRect(RectF{1032.0, 188.0, 536.0, 316.0});
    EnsureAnimRunning(app, false);
    return;
  }
  EnsureAnimRunning(app, true);
}

void SetPage(LauncherWindow& app, Page target) {
  if (target == app.page) return;
  const Page prev = app.page;
  app.page = target;
  app.SetStatus("", false);
  app.info.reset();
  app.input.CancelCapture();
  app.input.ClearNote();
  app.hover = -1;
  app.focus = -1;
  app.pill_anim.clear();
  UpdateCursor(app, -1);
  if (prev == Page::kSaveEditor && target == Page::kMain) RefreshVacationPreview(app);
  if (app.no_anim) {
    app.page_fade_t = 1.0;
  } else {
    app.page_fade_t = 0.0;
    app.page_fade_start_us = g_get_monotonic_time();
  }
  EnsureAnimRunning(app);
}

std::vector<std::pair<int, int>> CollectDisplayModes(int current_w, int current_h) {
  std::set<std::pair<int, int>> unique = {
      {1280, 720},  {1366, 768},  {1600, 900},  {1920, 1080}, {2560, 1440},
      {3840, 2160}, {1280, 800},  {1920, 1200}, {2560, 1600},
  };
  auto add_mode = [&](int w, int h) {
    if (w >= 640 && w <= 4095 && h >= 480 && h <= 4095) unique.emplace(w, h);
  };

  if (GdkDisplay* display = gdk_display_get_default()) {
    for (int i = 0, n = gdk_display_get_n_monitors(display); i < n; ++i) {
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
      int width, height, mwidth, mheight;
    };
    void* x11 = dlopen("libX11.so.6", RTLD_LAZY | RTLD_LOCAL);
    void* xrr = dlopen("libXrandr.so.2", RTLD_LAZY | RTLD_LOCAL);
    if (x11 && xrr) {
      auto open_display = reinterpret_cast<void* (*)(const char*)>(dlsym(x11, "XOpenDisplay"));
      auto close_display = reinterpret_cast<int (*)(void*)>(dlsym(x11, "XCloseDisplay"));
      auto default_root =
          reinterpret_cast<unsigned long (*)(void*)>(dlsym(x11, "XDefaultRootWindow"));
      auto get_info =
          reinterpret_cast<void* (*)(void*, unsigned long)>(dlsym(xrr, "XRRGetScreenInfo"));
      auto config_sizes =
          reinterpret_cast<XrrScreenSize* (*)(void*, int*)>(dlsym(xrr, "XRRConfigSizes"));
      auto free_info = reinterpret_cast<void (*)(void*)>(dlsym(xrr, "XRRFreeScreenConfigInfo"));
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

std::vector<int> CollectFocusables(const LauncherWindow& app) {
  std::vector<int> out;
  for (std::size_t i = 0; i < app.hits.size(); ++i) {
    const auto& h = app.hits[i];
    if (h.focusable && h.action && h.rect.w > 0.0 && h.rect.h > 0.0) {
      out.push_back(static_cast<int>(i));
    }
  }
  return out;
}

int CurrentOrHoverFocus(const LauncherWindow& app) {
  if (app.focus >= 0) return app.focus;
  if (app.hover >= 0 && app.hover < static_cast<int>(app.hits.size()) &&
      app.hits[static_cast<std::size_t>(app.hover)].focusable) {
    return app.hover;
  }
  return -1;
}

int PickInitialFocus(const LauncherWindow& app, const std::vector<int>& focusables, int dir_sign) {
  if (focusables.empty()) return -1;
  if (app.page == Page::kMain && dir_sign >= 0) {
    for (int id : focusables) {
      const RectF& r = app.hits[static_cast<std::size_t>(id)].rect;
      if (r.x < 480.0 && r.y >= 190.0) return id;
    }
  }
  return dir_sign < 0 ? focusables.back() : focusables.front();
}

void ApplyFocus(LauncherWindow& app, int next_focus) {
  if (next_focus == app.focus && app.hover == -1) return;
  const int prev_hover = app.hover;
  const int prev_focus = app.focus;
  app.focus = next_focus;
  if (app.hover != -1) {
    app.hover = -1;
    UpdateCursor(app, -1);
  }
  NotifyPillTargetsChanged(app, prev_hover, prev_focus);
}

void MoveFocusLinear(LauncherWindow& app, int delta) {
  const auto focusables = CollectFocusables(app);
  if (focusables.empty()) {
    ApplyFocus(app, -1);
    return;
  }
  auto it = std::find(focusables.begin(), focusables.end(), CurrentOrHoverFocus(app));
  if (it == focusables.end()) {
    ApplyFocus(app, PickInitialFocus(app, focusables, delta));
    return;
  }
  const int n = static_cast<int>(focusables.size());
  const int idx = (static_cast<int>(it - focusables.begin()) + delta + n) % n;
  ApplyFocus(app, focusables[static_cast<std::size_t>(idx)]);
}

bool IsSelectorFocus(const LauncherWindow& app, int focus_id) {
  if (focus_id <= 0 || focus_id + 1 >= static_cast<int>(app.hits.size())) return false;
  const auto& left = app.hits[static_cast<std::size_t>(focus_id - 1)];
  const auto& mid = app.hits[static_cast<std::size_t>(focus_id)];
  const auto& right = app.hits[static_cast<std::size_t>(focus_id + 1)];
  if (!mid.focusable || left.focusable || right.focusable || !left.action || !right.action) {
    return false;
  }
  return std::abs(left.rect.y - mid.rect.y) < 1.5 && std::abs(right.rect.y - mid.rect.y) < 1.5 &&
         std::abs(left.rect.h - mid.rect.h) < 1.5 && std::abs(right.rect.h - mid.rect.h) < 1.5 &&
         std::abs((left.rect.x + left.rect.w) - mid.rect.x) < 2.0 &&
         std::abs((mid.rect.x + mid.rect.w) - right.rect.x) < 2.0;
}

void MoveFocusSpatial(LauncherWindow& app, int dir_x, int dir_y) {
  const auto focusables = CollectFocusables(app);
  if (focusables.empty()) {
    ApplyFocus(app, -1);
    return;
  }
  const int current = CurrentOrHoverFocus(app);
  if (std::find(focusables.begin(), focusables.end(), current) == focusables.end()) {
    ApplyFocus(app, PickInitialFocus(app, focusables, (dir_y < 0 || dir_x < 0) ? -1 : 1));
    return;
  }

  const RectF& cur = app.hits[static_cast<std::size_t>(current)].rect;
  const double cx = cur.x + cur.w * 0.5;
  const double cy = cur.y + cur.h * 0.5;
  int best_id = -1;
  double best_score = std::numeric_limits<double>::max();
  int wrap_id = -1;
  double wrap_y =
      dir_y > 0 ? std::numeric_limits<double>::max() : std::numeric_limits<double>::lowest();

  for (int id : focusables) {
    if (id == current) continue;
    const RectF& cand = app.hits[static_cast<std::size_t>(id)].rect;
    const double nx = cand.x + cand.w * 0.5;
    const double ny = cand.y + cand.h * 0.5;
    const bool h_overlap = std::min(cur.x + cur.w, cand.x + cand.w) > std::max(cur.x, cand.x) + 4.0;
    const bool v_overlap = std::min(cur.y + cur.h, cand.y + cand.h) > std::max(cur.y, cand.y) + 4.0;
    if (dir_y != 0 && h_overlap && ((dir_y > 0 && ny < wrap_y) || (dir_y < 0 && ny > wrap_y))) {
      wrap_y = ny;
      wrap_id = id;
    }
    const double vx = nx - cx;
    const double vy = ny - cy;
    const double along = vx * static_cast<double>(dir_x) + vy * static_cast<double>(dir_y);
    if (along <= 4.0) continue;
    const double perp = std::abs(vx * static_cast<double>(dir_y) - vy * static_cast<double>(dir_x));
    const double score = along + perp * ((dir_y != 0 ? h_overlap : v_overlap) ? 0.35 : 2.5);
    if (score < best_score) {
      best_score = score;
      best_id = id;
    }
  }

  if (best_id >= 0) {
    ApplyFocus(app, best_id);
  } else if (dir_y != 0) {
    wrap_id >= 0 ? ApplyFocus(app, wrap_id) : MoveFocusLinear(app, dir_y > 0 ? 1 : -1);
  }
}

void HandleNavEvent(LauncherWindow& app, NavEvent ev) {
  if (ev == NavEvent::kNone) return;
  if (app.info) {
    if (ev == NavEvent::kConfirm || ev == NavEvent::kBack) {
      app.info.reset();
      ClearFocusAndRedraw(app);
    }
    return;
  }

  switch (ev) {
    case NavEvent::kNone:
      return;
    case NavEvent::kUp:
    case NavEvent::kDown:
      if (app.page == Page::kSaveEditor) {
        bool leave = false;
        const guint kv = ev == NavEvent::kUp ? GDK_KEY_Up : GDK_KEY_Down;
        if (app.save_editor.HandleKey(kv, GTK_WINDOW(app.window), app.IsGameRunning(), leave)) {
          leave ? SetPage(app, Page::kMain) : app.QueueRedraw();
          return;
        }
      }
      MoveFocusSpatial(app, 0, ev == NavEvent::kUp ? -1 : 1);
      return;
    case NavEvent::kLeft:
    case NavEvent::kRight:
      if (IsSelectorFocus(app, app.focus)) {
        const int target = ev == NavEvent::kLeft ? app.focus - 1 : app.focus + 1;
        if (auto action = app.hits[static_cast<std::size_t>(target)].action) action();
        app.QueueRedraw();
        return;
      }
      MoveFocusSpatial(app, ev == NavEvent::kLeft ? -1 : 1, 0);
      return;
    case NavEvent::kConfirm:
      if (app.focus >= 0 && app.focus < static_cast<int>(app.hits.size()) &&
          app.hits[static_cast<std::size_t>(app.focus)].focusable) {
        const Page before = app.page;
        if (auto action = app.hits[static_cast<std::size_t>(app.focus)].action) action();
        if (app.page == before) app.QueueRedraw();
        return;
      }
      if (app.page == Page::kMain) {
        LaunchGame(app);
        app.QueueRedraw();
      } else {
        MoveFocusLinear(app, 1);
      }
      return;
    case NavEvent::kBack:
      if (app.page == Page::kSaveEditor || app.page == Page::kMods) {
        bool leave = false;
        if (app.page == Page::kSaveEditor) {
          app.save_editor.HandleKey(GDK_KEY_Escape, GTK_WINDOW(app.window), app.IsGameRunning(),
                                    leave);
        } else {
          app.mod_manager.HandleKey(GDK_KEY_Escape, nullptr, GTK_WINDOW(app.window), leave);
        }
        leave ? SetPage(app, Page::kMain) : ClearFocusAndRedraw(app);
      } else if (app.page != Page::kMain) {
        SetPage(app, Page::kMain);
      }
      return;
    case NavEvent::kActionX:
      if (app.page == Page::kMain) {
        app.settings.frame_rate_mode = app.settings.frame_rate_mode == kMode60 ? kMode30 : kMode60;
        app.PersistSettings();
        app.QueueRedraw();
      } else if (app.page == Page::kSaveEditor) {
        app.save_editor.ToggleGuide();
        ClearFocusAndRedraw(app);
      } else if (app.page == Page::kMods && !app.mod_manager.IsModalOpen()) {
        app.mod_manager.TriggerRescan(app.root, app.settings);
        ClearFocusAndRedraw(app);
      }
      return;
    case NavEvent::kActionY:
      if (app.page == Page::kMain) {
        LaunchGame(app);
        app.QueueRedraw();
      } else if (app.page == Page::kSaveEditor) {
        app.save_editor.TriggerSave(GTK_WINDOW(app.window), app.IsGameRunning());
        app.QueueRedraw();
      } else if (app.page == Page::kMods && !app.mod_manager.IsModalOpen()) {
        app.mod_manager.OpenCreatorTools(app.root);
        ClearFocusAndRedraw(app, true);
      }
      return;
    case NavEvent::kStart:
      if (app.page == Page::kMain) {
        LaunchGame(app);
        app.QueueRedraw();
      }
      return;
    case NavEvent::kPrevTab:
    case NavEvent::kNextTab: {
      const int delta = ev == NavEvent::kNextTab ? 1 : -1;
      if (app.page == Page::kInput) {
        app.input.CycleTab();
        ClearFocusAndRedraw(app, true);
      } else if (app.page == Page::kSaveEditor) {
        app.save_editor.CycleTab(delta);
        ClearFocusAndRedraw(app, true);
      } else if (app.page == Page::kMods) {
        app.mod_manager.CycleFilter(delta);
        ClearFocusAndRedraw(app, true);
      }
      return;
    }
  }
}

gboolean OnNavPollTick(gpointer user_data) {
  auto& app = *static_cast<LauncherWindow*>(user_data);
  if (!app.window || !gtk_window_is_active(GTK_WINDOW(app.window)) || app.input.IsCapturing() ||
      (app.page == Page::kMods && app.mod_manager.IsTextEditing()) ||
      (app.page == Page::kSaveEditor && app.save_editor.IsTextEditing())) {
    app.input.ResetNavState();
    return G_SOURCE_CONTINUE;
  }
  if (const NavEvent ev = app.input.PollNavAction(); ev != NavEvent::kNone) {
    HandleNavEvent(app, ev);
  }
  return G_SOURCE_CONTINUE;
}

void DrawEdgeVignette(cairo_t* cr, double x0, double x1, double rx, double rw, double h, double a0,
                      double mid_pos, double a_mid, double a1) {
  cairo_pattern_t* pat = cairo_pattern_create_linear(x0, 0.0, x1, 0.0);
  cairo_pattern_add_color_stop_rgba(pat, 0.0, 10.0 / 255.0, 20.0 / 255.0, 38.0 / 255.0, a0);
  cairo_pattern_add_color_stop_rgba(pat, mid_pos, 10.0 / 255.0, 20.0 / 255.0, 38.0 / 255.0, a_mid);
  cairo_pattern_add_color_stop_rgba(pat, 1.0, 10.0 / 255.0, 20.0 / 255.0, 38.0 / 255.0, a1);
  cairo_set_source(cr, pat);
  cairo_rectangle(cr, rx, 0.0, rw, h);
  cairo_fill(cr);
  cairo_pattern_destroy(pat);
}

void DrawCornerRadialGlow(cairo_t* cr, const RectF& clip, double cx, double cy, double rx,
                          double ry, double a0, double s1, double a1, double s2, double a2) {
  cairo_save(cr);
  cairo_rectangle(cr, clip.x, clip.y, clip.w, clip.h);
  cairo_clip(cr);
  cairo_translate(cr, cx, cy);
  cairo_scale(cr, rx, ry);
  cairo_pattern_t* pat = cairo_pattern_create_radial(0.0, 0.0, 0.0, 0.0, 0.0, 1.0);
  cairo_pattern_add_color_stop_rgba(pat, 0.0, 8.0 / 255.0, 16.0 / 255.0, 30.0 / 255.0, a0);
  cairo_pattern_add_color_stop_rgba(pat, s1, 8.0 / 255.0, 16.0 / 255.0, 30.0 / 255.0, a1);
  cairo_pattern_add_color_stop_rgba(pat, s2, 8.0 / 255.0, 16.0 / 255.0, 30.0 / 255.0, a2);
  cairo_pattern_add_color_stop_rgba(pat, 1.0, 8.0 / 255.0, 16.0 / 255.0, 30.0 / 255.0, 0.0);
  cairo_set_source(cr, pat);
  cairo_arc(cr, 0.0, 0.0, 1.0, 0.0, 2.0 * kPi);
  cairo_fill(cr);
  cairo_pattern_destroy(pat);
  cairo_restore(cr);
}

void DrawAtmosphericBackdrop(cairo_t* cr, const Layout& layout, bool is_main, int width,
                             int height) {
  const double w = static_cast<double>(width);
  const double h = static_cast<double>(height);
  if (!is_main) {
    SetSourceColor(cr, Color{122, 10, 16, 28});
    cairo_rectangle(cr, 0.0, 0.0, w, h);
    cairo_fill(cr);
    return;
  }

  const double sx = layout.scale;
  const double lx = layout.x;
  const double ly = layout.y;
  const double left_end = lx + 485.0 * sx;
  if (left_end > 0.0) {
    DrawEdgeVignette(cr, lx, left_end, 0.0, left_end, h, 0.34, 0.68, 0.22, 0.0);
    DrawCornerRadialGlow(cr, RectF{0.0, 0.0, left_end, std::min(h, ly + 220.0 * sx)},
                         lx + 230.0 * sx, ly + 114.0 * sx, 255.0 * sx, 108.0 * sx, 0.48, 0.56,
                         0.34, 0.84, 0.12);
  }
  const double right_start = lx + 1035.0 * sx;
  if (right_start < w) {
    DrawEdgeVignette(cr, right_start, lx + kDesignW * sx, right_start, w - right_start, h, 0.0,
                     0.28, 0.24, 0.36);
    DrawCornerRadialGlow(cr, RectF{right_start, 0.0, w - right_start, std::min(h, ly + 190.0 * sx)},
                         lx + 1430.0 * sx, ly + 54.0 * sx, 395.0 * sx, 132.0 * sx, 0.58, 0.62,
                         0.44, 0.86, 0.16);
  }
  const double bot_start = ly + 815.0 * sx;
  if (bot_start < h) {
    SetVerticalGradient(cr, bot_start, std::max(bot_start + 1.0, ly + kDesignH * sx),
                        Color{0, 8, 16, 30}, Color{138, 8, 16, 30});
    cairo_rectangle(cr, 0.0, bot_start, w, h - bot_start);
    cairo_fill(cr);
  }
}

cairo_surface_t* EnsureBackgroundCache(LauncherWindow& app, int width, int height, int scale_factor,
                                       bool is_main) {
  if (app.bg_cache_w != width || app.bg_cache_h != height || app.bg_cache_scale != scale_factor) {
    InvalidateBackgroundCache(app);
    app.bg_cache_w = width;
    app.bg_cache_h = height;
    app.bg_cache_scale = scale_factor;
  }
  cairo_surface_t*& slot = is_main ? app.bg_cache_main : app.bg_cache_sub;
  if (slot) return slot;

  slot = cairo_image_surface_create(CAIRO_FORMAT_RGB24, width * scale_factor,
                                    height * scale_factor);
  cairo_surface_set_device_scale(slot, scale_factor, scale_factor);
  cairo_t* bg = cairo_create(slot);
  if (app.active_girl_bg.surface && app.active_girl_bg.width > 0 && app.active_girl_bg.height > 0) {
    const double iw = static_cast<double>(app.active_girl_bg.width);
    const double ih = static_cast<double>(app.active_girl_bg.height);
    const double dw = static_cast<double>(width);
    const double dh = static_cast<double>(height);
    const double sc = std::max(dw / iw, dh / ih);
    cairo_save(bg);
    cairo_set_operator(bg, CAIRO_OPERATOR_SOURCE);
    cairo_translate(bg, (dw - iw * sc) * 0.5, (dh - ih * sc) * 0.5);
    cairo_scale(bg, sc, sc);
    cairo_set_source_surface(bg, app.active_girl_bg.surface, 0.0, 0.0);
    cairo_pattern_set_filter(cairo_get_source(bg), CAIRO_FILTER_GOOD);
    cairo_paint(bg);
    cairo_restore(bg);
  } else {
    SetSourceColor(bg, kDeepBlue);
    cairo_rectangle(bg, 0.0, 0.0, width, height);
    cairo_fill(bg);
  }
  DrawAtmosphericBackdrop(bg, app.layout, is_main, width, height);
  cairo_destroy(bg);
  return slot;
}

cairo_surface_t* EnsureFrameCache(LauncherWindow& app, int width, int height, int scale_factor) {
  if (app.frame_cache && app.frame_cache_w == width && app.frame_cache_h == height &&
      app.frame_cache_scale == scale_factor) {
    return app.frame_cache;
  }
  InvalidateFrameCache(app);
  app.frame_cache_w = width;
  app.frame_cache_h = height;
  app.frame_cache_scale = scale_factor;
  app.frame_cache = cairo_image_surface_create(CAIRO_FORMAT_RGB24, width * scale_factor,
                                               height * scale_factor);
  cairo_surface_set_device_scale(app.frame_cache, scale_factor, scale_factor);
  return app.frame_cache;
}

gboolean OnCanvasDraw(GtkWidget* widget, cairo_t* cr, gpointer user_data) {
  auto& app = *static_cast<LauncherWindow*>(user_data);
  const int width = std::max(1, gtk_widget_get_allocated_width(widget));
  const int height = std::max(1, gtk_widget_get_allocated_height(widget));
  const int scale_factor = std::max(1, gtk_widget_get_scale_factor(widget));

  app.layout.scale = std::max(0.05, std::min(width / kDesignW, height / kDesignH));
  app.layout.x = (width - kDesignW * app.layout.scale) * 0.5;
  app.layout.y = (height - kDesignH * app.layout.scale) * 0.5;

  const bool use_frame_cache =
      cairo_surface_get_type(cairo_get_target(cr)) != CAIRO_SURFACE_TYPE_IMAGE;
  cairo_t* off_cr = nullptr;
  cairo_t* draw_cr = cr;
  if (use_frame_cache) {
    if (cairo_surface_t* fc = EnsureFrameCache(app, width, height, scale_factor)) {
      double cx0 = 0.0;
      double cy0 = 0.0;
      double cx1 = static_cast<double>(width);
      double cy1 = static_cast<double>(height);
      cairo_clip_extents(cr, &cx0, &cy0, &cx1, &cy1);
      off_cr = cairo_create(fc);
      const double fx0 = std::floor(cx0);
      const double fy0 = std::floor(cy0);
      const double fw = std::max(0.0, std::ceil(cx1) - fx0);
      const double fh = std::max(0.0, std::ceil(cy1) - fy0);
      cairo_rectangle(off_cr, fx0, fy0, fw, fh);
      cairo_clip(off_cr);
      draw_cr = off_cr;
    }
  }

  cairo_surface_t* bg_surf =
      EnsureBackgroundCache(app, width, height, scale_factor, app.page == Page::kMain);
  cairo_save(draw_cr);
  cairo_set_operator(draw_cr, CAIRO_OPERATOR_SOURCE);
  cairo_set_source_surface(draw_cr, bg_surf, 0.0, 0.0);
  cairo_paint(draw_cr);
  cairo_restore(draw_cr);

  const bool fading = !app.no_anim && app.page_fade_t < 0.999;
  if (fading) cairo_push_group(draw_cr);

  cairo_save(draw_cr);
  cairo_translate(draw_cr, app.layout.x, app.layout.y);
  cairo_scale(draw_cr, app.layout.scale, app.layout.scale);
  app.hits.clear();

  DrawContext ctx;
  ctx.cr = draw_cr;
  ctx.hits = &app.hits;
  ctx.hover = app.hover;
  ctx.focus = app.focus;
  ctx.portraits = &app.portraits;
  ctx.get_pill_anim = [&app](int id) -> double {
    const bool active = (id == app.hover || id == app.focus);
    if (app.no_anim) return active ? 1.0 : 0.0;
    auto it = app.pill_anim.find(id);
    if (it != app.pill_anim.end()) return it->second;
    return active ? kHoverInstantSeed : 0.0;
  };
  ctx.on_settings_changed = [&app] { app.PersistSettings(); };
  ctx.on_open_info = [&app](const std::string& title, const std::string& text) {
    app.info = std::make_unique<InfoPopup>(InfoPopup{title, text});
    app.focus = -1;
    app.pill_anim.clear();
  };
  ctx.window_icon = app.icon_pixbuf;

  const PageEnv env{
      .root = app.root,
      .settings = app.settings,
      .modes = app.modes,
      .gpus = app.gpus,
      .preview_morning = app.preview_morning,
      .preview_evening = app.preview_evening,
      .preview_night = app.preview_night,
      .controller = app.controller,
      .example_supersample = app.example_supersample,
      .example_fxaa = app.example_fxaa,
      .vacation = app.vacation,
      .status = app.status,
      .status_error = app.status_error,
      .active_mod_count = app.mod_manager.ActiveCount(),
      .input = app.input,
      .navigate = [&app](Page target) { SetPage(app, target); },
      .launch_game = [&app] { LaunchGame(app); },
      .open_save_editor =
          [&app] {
            app.save_editor.Open(app.root);
            SetPage(app, Page::kSaveEditor);
          },
      .open_mods =
          [&app] {
            app.mod_manager.Open(app.root, app.settings);
            SetPage(app, Page::kMods);
          },
      .persist_settings = [&app] { app.PersistSettings(); },
      .queue_redraw = [&app] { app.QueueRedraw(); },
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
      app.save_editor.Paint(ctx, GTK_WINDOW(app.window), app.IsGameRunning(),
                            [&app] { SetPage(app, Page::kMain); });
      break;
    case Page::kMods:
      app.mod_manager.Paint(
          ctx, app.root, app.settings, GTK_WINDOW(app.window), app.IsGameRunning(),
          [&app] { app.PersistSettings(); }, [&app] { SetPage(app, Page::kMain); });
      break;
  }
  DrawInfoPopupOverlay(ctx, app.info);
  cairo_restore(draw_cr);

  if (fading) {
    cairo_pop_group_to_source(draw_cr);
    cairo_paint_with_alpha(draw_cr, std::clamp(app.page_fade_t, 0.0, 1.0));
  }
  if (off_cr) {
    cairo_destroy(off_cr);
    cairo_save(cr);
    cairo_set_operator(cr, CAIRO_OPERATOR_SOURCE);
    cairo_set_source_surface(cr, app.frame_cache, 0.0, 0.0);
    cairo_paint(cr);
    cairo_restore(cr);
  }
  if (app.focus >= static_cast<int>(app.hits.size()) ||
      (app.focus >= 0 && !app.hits[static_cast<std::size_t>(app.focus)].focusable)) {
    app.focus = -1;
  }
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

gboolean OnMotion(GtkWidget*, GdkEventMotion* event, gpointer user_data) {
  auto& app = *static_cast<LauncherWindow*>(user_data);
  const int hover = HitTest(app, event->x, event->y);
  const bool clearing_focus = (hover >= 0 && app.focus != -1);
  if (hover != app.hover || clearing_focus) {
    const int prev_hover = app.hover;
    const int prev_focus = app.focus;
    if (clearing_focus) app.focus = -1;
    app.hover = hover;
    UpdateCursor(app, hover);
    NotifyPillTargetsChanged(app, prev_hover, prev_focus);
  }
  return FALSE;
}

gboolean OnLeave(GtkWidget*, GdkEventCrossing*, gpointer user_data) {
  auto& app = *static_cast<LauncherWindow*>(user_data);
  if (app.hover != -1) {
    const int prev_hover = app.hover;
    app.hover = -1;
    UpdateCursor(app, -1);
    NotifyPillTargetsChanged(app, prev_hover, app.focus);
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
    if (app.page == before) {
      app.hover = -1;
      app.focus = -1;
      UpdateCursor(app, -1);
      NotifyPillTargetsChanged(app);
    }
  } else if (was_capturing || app.page == Page::kSaveEditor || app.page == Page::kMods) {
    app.QueueRedraw();
  }
  return TRUE;
}

NavEvent KeyToNavEvent(guint kv) {
  if (kv == GDK_KEY_Escape) return NavEvent::kBack;
  if (kv == GDK_KEY_Up || kv == GDK_KEY_KP_Up) return NavEvent::kUp;
  if (kv == GDK_KEY_Down || kv == GDK_KEY_KP_Down) return NavEvent::kDown;
  if (kv == GDK_KEY_Left || kv == GDK_KEY_KP_Left) return NavEvent::kLeft;
  if (kv == GDK_KEY_Right || kv == GDK_KEY_KP_Right) return NavEvent::kRight;
  if (kv == GDK_KEY_Return || kv == GDK_KEY_KP_Enter || kv == GDK_KEY_space) {
    return NavEvent::kConfirm;
  }
  return NavEvent::kNone;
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
  if (app.info) {
    const NavEvent ev = KeyToNavEvent(kv);
    if (ev == NavEvent::kBack || ev == NavEvent::kConfirm) HandleNavEvent(app, ev);
    return TRUE;
  }
  if (app.page == Page::kSaveEditor) {
    bool leave = false;
    if (app.save_editor.HandleKey(kv, GTK_WINDOW(app.window), app.IsGameRunning(), leave)) {
      leave ? SetPage(app, Page::kMain) : app.QueueRedraw();
      return TRUE;
    }
  }
  if (app.page == Page::kMods) {
    bool leave = false;
    if (app.mod_manager.HandleKey(kv, event->string, GTK_WINDOW(app.window), leave)) {
      leave ? SetPage(app, Page::kMain) : app.QueueRedraw();
      return TRUE;
    }
    if (app.mod_manager.IsTextEditing()) return FALSE;
  }
  if (kv == GDK_KEY_Tab || kv == GDK_KEY_KP_Tab) {
    MoveFocusLinear(app, (event->state & GDK_SHIFT_MASK) ? -1 : 1);
    return TRUE;
  }
  if (kv == GDK_KEY_ISO_Left_Tab) {
    MoveFocusLinear(app, -1);
    return TRUE;
  }
  if (const NavEvent ev = KeyToNavEvent(kv); ev != NavEvent::kNone) {
    HandleNavEvent(app, ev);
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

void LoadLauncherAssets(LauncherWindow& app) {
  app.icon_pixbuf =
      DecodePixbuf(doax2_launcher_assets::kAssetIconPng, sizeof(doax2_launcher_assets::kAssetIconPng));
  app.preview_morning = LoadEmbeddedImage(doax2_launcher_assets::kAssetPreviewMorningJpg,
                                          sizeof(doax2_launcher_assets::kAssetPreviewMorningJpg));
  app.preview_evening = LoadEmbeddedImage(doax2_launcher_assets::kAssetPreviewEveningJpg,
                                          sizeof(doax2_launcher_assets::kAssetPreviewEveningJpg));
  app.preview_night = LoadEmbeddedImage(doax2_launcher_assets::kAssetPreviewNightJpg,
                                        sizeof(doax2_launcher_assets::kAssetPreviewNightJpg));
  app.controller = LoadEmbeddedImage(doax2_launcher_assets::kAssetControllerPng,
                                     sizeof(doax2_launcher_assets::kAssetControllerPng));
  app.example_supersample =
      LoadEmbeddedImage(doax2_launcher_assets::kAssetPhotoSupersampleJpg,
                        sizeof(doax2_launcher_assets::kAssetPhotoSupersampleJpg));
  app.example_fxaa = LoadEmbeddedImage(doax2_launcher_assets::kAssetPhotoFxaaJpg,
                                       sizeof(doax2_launcher_assets::kAssetPhotoFxaaJpg));
}

}

int main(int argc, char** argv) {
  gtk_init(&argc, &argv);
  std::setlocale(LC_NUMERIC, "C");

  LauncherWindow app;
  const char* no_anim_env = std::getenv("DOAX2_LAUNCHER_NO_ANIM");
  app.no_anim = (no_anim_env && no_anim_env[0] != '\0' && std::string(no_anim_env) != "0");

  const auto exe = doax2_launcher::ExecutablePath();
  app.exe_dir = exe.empty() ? std::filesystem::current_path() : exe.parent_path();
  app.root = doax2_launcher::ResolveProjectRoot(app.exe_dir);
  doax2_launcher::BackupSaves(app.root);

  LoadLauncherAssets(app);
  app.settings = doax2_launcher::LoadSettings(app.root);
  app.mod_manager.RefreshSummary(app.root, app.settings);
  app.modes = CollectDisplayModes(app.settings.width, app.settings.height);
  app.gpus = doax2_launcher::EnumerateVulkanGpus();

  const auto game_data_root = doax2_launcher::FindGameDataRoot(app.root);
  if (!game_data_root.empty()) {
    app.portraits.LoadFromGameRoot(game_data_root);
  } else {
    app.SetStatus("Extract your game disc into \"extracted game files here\" (or \"game\") to play.",
                  true);
  }
  RefreshVacationPreview(app);

  app.window = gtk_window_new(GTK_WINDOW_TOPLEVEL);
  gtk_window_set_title(GTK_WINDOW(app.window), "CC's DOAX2 Linux Recomp Launcher");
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
  g_signal_connect(
      app.canvas, "destroy",
      G_CALLBACK(+[](GtkWidget*, gpointer user_data) {
        auto& a = *static_cast<LauncherWindow*>(user_data);
        a.anim_tick_id = 0;
        a.canvas = nullptr;
      }),
      &app);
  g_signal_connect(app.window, "destroy", G_CALLBACK(gtk_main_quit), nullptr);

  app.input.WarmUp();
  app.status_timer_id = g_timeout_add(1000, OnStatusPollTick, &app);
  app.nav_timer_id = g_timeout_add(50, OnNavPollTick, &app);

  gtk_widget_show_all(app.window);
  gtk_main();

  app.input.Shutdown();
  StopAnimTimer(app);
  if (app.nav_timer_id) g_source_remove(app.nav_timer_id);
  if (app.status_timer_id) g_source_remove(app.status_timer_id);
  if (app.game_watch_id) g_source_remove(app.game_watch_id);
  InvalidateBackgroundCache(app);
  InvalidateFrameCache(app);
  app.portraits.Reset();
  app.active_girl_bg.Reset();
  app.preview_morning.Reset();
  app.preview_evening.Reset();
  app.preview_night.Reset();
  app.controller.Reset();
  app.example_supersample.Reset();
  app.example_fxaa.Reset();
  if (app.icon_pixbuf) g_object_unref(app.icon_pixbuf);
  if (app.hand_cursor) g_object_unref(app.hand_cursor);
  return 0;
}
