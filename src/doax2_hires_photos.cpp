#include "generated/default/doax2_pch.h"
#include "doax2_hires_photos.h"
#include "doax2_paths.h"

#include <atomic>
#include <chrono>
#include <cstdint>
#include <ctime>
#include <filesystem>
#include <string>
#include <string_view>

#include <rex/cvar.h>
#include <rex/filesystem.h>
#include <rex/hook.h>
#include <rex/logging.h>

REXCVAR_DEFINE_BOOL(doax2_hires_photos, false, "DOAX2",
                    "Also save each in-game photo as a full-resolution PNG in photos/")
    .lifecycle(rex::cvar::Lifecycle::kRequiresRestart);

namespace hires_photos {

inline std::atomic<int32_t> g_arm_counter{1000};
inline std::atomic<int32_t> g_request_counter{0};

inline std::filesystem::path PhotoFolder() {
  const auto install_root = doax2::ResolveInstallRootFrom(
      rex::filesystem::GetExecutableFolder(), std::filesystem::current_path());
  return doax2::ResolvePhotoFolder(rex::cvar::GetFlagByName("user_data_root"), install_root);
}

inline std::string SanitizeTag(std::string_view tag) {
  std::string out;
  out.reserve(32);
  for (char ch : tag) {
    const bool ok = (ch >= 'a' && ch <= 'z') || (ch >= 'A' && ch <= 'Z') ||
                    (ch >= '0' && ch <= '9') || ch == '_' || ch == '-';
    if (!ok) continue;
    out.push_back(ch);
    if (out.size() >= 32) break;
  }
  return out;
}

inline void SaveWithOptionalTag(std::string_view tag) {
  const auto now = std::chrono::system_clock::now();
  const std::time_t t = std::chrono::system_clock::to_time_t(now);
  std::tm local{};
  localtime_r(&t, &local);
  const auto folder = PhotoFolder();
  std::error_code folder_ec;
  std::filesystem::create_directories(folder, folder_ec);
  std::string stamp = fmt::format("{:04}-{:02}-{:02}_{:02}-{:02}-{:02}", local.tm_year + 1900,
                                  local.tm_mon + 1, local.tm_mday, local.tm_hour, local.tm_min,
                                  local.tm_sec);
  const std::string clean_tag = SanitizeTag(tag);
  if (!clean_tag.empty()) {
    stamp += '_';
    stamp += clean_tag;
  }
  auto path = folder / (stamp + ".png");
  for (int n = 2; std::filesystem::exists(path) && n < 100; ++n) {
    path = folder / fmt::format("{}_{}.png", stamp, n);
  }
  const int32_t req = g_request_counter.fetch_add(1, std::memory_order_relaxed) + 1;
  const auto u8 = path.u8string();
  rex::cvar::SetFlagByName("hires_resolve_capture_path", std::string(u8.begin(), u8.end()));
  rex::cvar::SetFlagByName("hires_resolve_capture_request", std::to_string(req));
  REXLOG_INFO("DOAX2 photo: -> {}", std::string(u8.begin(), u8.end()));
}

inline void Request(uint8_t* base) {
  const uint32_t index = REX_LOAD_U32(0x83296D30);
  if (index > 8) return;
  const uint32_t buffer = 0x82E96CA0 + (index << 20);
  if (REX_LOAD_U32(buffer) != 0x5054432B) return;
  SaveWithOptionalTag({});
}

}

void Doax2ArmStudioPhotoCapture() {
  if (rex::cvar::GetFlagInfo("hires_resolve_capture") != nullptr) {
    rex::cvar::SetFlagByName("hires_resolve_capture", "true");
  }
  const int32_t arm = hires_photos::g_arm_counter.fetch_add(1, std::memory_order_relaxed) + 1;
  rex::cvar::SetFlagByName("hires_resolve_capture_arm", std::to_string(arm));
}

void Doax2RequestStudioPhotoSave(std::string_view tag) {
  hires_photos::SaveWithOptionalTag(tag);
}

REX_EXTERN(__imp__sub_82781150);
REX_HOOK_RAW(sub_82781150) {
  constexpr uint32_t kAlbumThumbnailBuffer = 0x834A3AC8;
  constexpr uint32_t kAlbumThumbnailSize = 0x82E71D10;
  constexpr uint32_t kAlbumThumbnailCapacity = 16384;
  if (ctx.r5.u32 == kAlbumThumbnailBuffer && ctx.r6.u32 == kAlbumThumbnailSize) {
    REX_STORE_U32(kAlbumThumbnailSize, kAlbumThumbnailCapacity);
  }
  __imp__sub_82781150(ctx, base);
}

REX_EXTERN(__imp__sub_824110C0);
REX_HOOK_RAW(sub_824110C0) {
  if (REXCVAR_GET(doax2_hires_photos)) {
    const int32_t arm = hires_photos::g_arm_counter.fetch_add(1, std::memory_order_relaxed) + 1;
    rex::cvar::SetFlagByName("hires_resolve_capture_arm", std::to_string(arm));
  }
  __imp__sub_824110C0(ctx, base);
}

REX_EXTERN(__imp__sub_82411360);
REX_HOOK_RAW(sub_82411360) {
  std::string path;
  for (uint32_t i = 0; ctx.r3.u32 && i < 260; ++i) {
    const char c = char(REX_LOAD_U8(ctx.r3.u32 + i));
    if (!c) break;
    path += c;
  }
  __imp__sub_82411360(ctx, base);
  constexpr std::string_view kPhoto = "photodata.ptc";
  if (REXCVAR_GET(doax2_hires_photos) && ctx.r3.u32 != 0 && path.size() >= kPhoto.size() &&
      path.compare(path.size() - kPhoto.size(), kPhoto.size(), kPhoto) == 0) {
    hires_photos::Request(base);
  }
}

REX_EXTERN(__imp__sub_827D0FB8);
REX_HOOK_RAW(sub_827D0FB8) {
  const uint32_t cinfo = ctx.r3.u32;
  const uint32_t err = REX_LOAD_U32(cinfo);
  const int32_t code = int32_t(REX_LOAD_U32(err + 20));
  const uint32_t table = REX_LOAD_U32(err + 112);
  std::string message;
  if (table && code >= 0 && code < 200) {
    const uint32_t text = REX_LOAD_U32(table + code * 4);
    for (uint32_t i = 0; text && i < 120; ++i) {
      const char ch = char(REX_LOAD_U8(text + i));
      if (!ch) break;
      message += ch;
    }
  }
  const uint32_t src = REX_LOAD_U32(cinfo + 24);
  const uint32_t next = src ? REX_LOAD_U32(src) : 0, left = src ? REX_LOAD_U32(src + 4) : 0;
  std::string bytes;
  for (uint32_t i = 0; next && i < 16 && i < left; ++i) {
    bytes += fmt::format(" {:02X}", REX_LOAD_U8(next + i));
  }
  REXLOG_ERROR("DOAX2 libjpeg error: code={} \"{}\" parm={} {} src next={:08X} left={} bytes:{} lr={:08X}",
               code, message, int32_t(REX_LOAD_U32(err + 24)), int32_t(REX_LOAD_U32(err + 28)),
               next, left, bytes, uint32_t(ctx.lr));
  __imp__sub_827D0FB8(ctx, base);
}
