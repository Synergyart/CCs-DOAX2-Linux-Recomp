#include "doax2_mod_runtime.h"

#include <dlfcn.h>
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <bit>
#include <chrono>
#include <cmath>
#include <cstring>
#include <mutex>
#include <string>
#include <string_view>
#include <unordered_map>
#include <utility>
#include <vector>

#include <toml++/toml.hpp>

#include "doax2_mod_lua.h"
#include "doax2_mod_memory_guard.h"

#if !defined(DOAX2_MOD_STANDALONE_TEST)
#include <rex/cvar.h>
#include <rex/filesystem.h>
#include <rex/logging.h>
#include <rex/system/xmemory.h>

#include "doax2_afs_catalog.h"
#include "doax2_hires_photos.h"
#include "doax2_mod_renderer.h"
#include "doax2_paths.h"

REXCVAR_DEFINE_BOOL(doax2_mods_enabled, false, "DOAX2",
                    "Enable DOAX2 Mod Manager runtime overrides")
    .lifecycle(rex::cvar::Lifecycle::kRequiresRestart);
REXCVAR_DEFINE_STRING(doax2_mods_manifest, "", "DOAX2",
                      "Path to resolved active_mods.toml launch snapshot")
    .lifecycle(rex::cvar::Lifecycle::kRequiresRestart);
REXCVAR_DEFINE_STRING(doax2_mods_dir, "", "DOAX2",
                      "Resolved mods root directory for containment checks")
    .lifecycle(rex::cvar::Lifecycle::kRequiresRestart);
REXCVAR_DEFINE_BOOL(doax2_mods_dump_textures, false, "DOAX2",
                    "Enable async dumping of seen guest textures");
REXCVAR_DEFINE_STRING(doax2_mods_dump_dir, "", "DOAX2",
                      "Output folder for dumped guest textures");
REXCVAR_DEFINE_STRING(doax2_mods_dump_format, "png", "DOAX2",
                      "Texture dump format: png (auto DDS fallback) or dds");
REXCVAR_DEFINE_BOOL(doax2_mods_postfx_in_photos, true, "DOAX2",
                    "Apply active Post-FX shaders to hi-res PNG photo captures");
REXCVAR_DEFINE_UINT32(doax2_mods_vram_budget_mb, 1024u, "DOAX2",
                      "Dedicated VRAM cap in MiB for HD texture overrides");
REXCVAR_DEFINE_BOOL(doax2_mods_allow_native_plugins, false, "DOAX2",
                    "Allow loading SHA-256 pinned native .so plugins (opt-in)")
    .lifecycle(rex::cvar::Lifecycle::kRequiresRestart);
#endif

namespace doax2_mods {

namespace {

#if !defined(DOAX2_MOD_STANDALONE_TEST)
constexpr size_t kMaxScannedFilesPerMod = 50000u;
constexpr int kMaxScanDepth = 12;
#endif
constexpr float kDegToRad = 3.14159265358979323846f / 180.0f;

struct Sha256State {
  uint32_t h[8] = {
      0x6a09e667u, 0xbb67ae85u, 0x3c6ef372u, 0xa54ff53au,
      0x510e527fu, 0x9b05688cu, 0x1f83d9abu, 0x5be0cd19u,
  };
  uint64_t total_bits = 0;
  uint8_t buf[64] = {};
  size_t buf_len = 0;
};

constexpr uint32_t kSha256K[64] = {
    0x428a2f98u, 0x71374491u, 0xb5c0fbcfu, 0xe9b5dba5u, 0x3956c25bu, 0x59f111f1u, 0x923f82a4u,
    0xab1c5ed5u, 0xd807aa98u, 0x12835b01u, 0x243185beu, 0x550c7dc3u, 0x72be5d74u, 0x80deb1feu,
    0x9bdc06a7u, 0xc19bf174u, 0xe49b69c1u, 0xefbe4786u, 0x0fc19dc6u, 0x240ca1ccu, 0x2de92c6fu,
    0x4a7484aau, 0x5cb0a9dcu, 0x76f988dau, 0x983e5152u, 0xa831c66du, 0xb00327c8u, 0xbf597fc7u,
    0xc6e00bf3u, 0xd5a79147u, 0x06ca6351u, 0x14292967u, 0x27b70a85u, 0x2e1b2138u, 0x4d2c6dfcu,
    0x53380d13u, 0x650a7354u, 0x766a0abbu, 0x81c2c92eu, 0x92722c85u, 0xa2bfe8a1u, 0xa81a664bu,
    0xc24b8b70u, 0xc76c51a3u, 0xd192e819u, 0xd6990624u, 0xf40e3585u, 0x106aa070u, 0x19a4c116u,
    0x1e376c08u, 0x2748774cu, 0x34b0bcb5u, 0x391c0cb3u, 0x4ed8aa4au, 0x5b9cca4fu, 0x682e6ff3u,
    0x748f82eeu, 0x78a5636fu, 0x84c87814u, 0x8cc70208u, 0x90befffau, 0xa4506cebu, 0xbef9a3f7u,
    0xc67178f2u,
};

inline uint32_t RotR(uint32_t x, uint32_t n) {
  return (x >> n) | (x << (32u - n));
}

void Sha256Transform(Sha256State& st, const uint8_t block[64]) {
  uint32_t w[64];
  for (int i = 0; i < 16; ++i) {
    w[i] = (uint32_t(block[i * 4]) << 24) | (uint32_t(block[i * 4 + 1]) << 16) |
           (uint32_t(block[i * 4 + 2]) << 8) | uint32_t(block[i * 4 + 3]);
  }
  for (int i = 16; i < 64; ++i) {
    const uint32_t s0 = RotR(w[i - 15], 7) ^ RotR(w[i - 15], 18) ^ (w[i - 15] >> 3);
    const uint32_t s1 = RotR(w[i - 2], 17) ^ RotR(w[i - 2], 19) ^ (w[i - 2] >> 10);
    w[i] = w[i - 16] + s0 + w[i - 7] + s1;
  }
  uint32_t a = st.h[0], b = st.h[1], c = st.h[2], d = st.h[3];
  uint32_t e = st.h[4], f = st.h[5], g = st.h[6], h = st.h[7];
  for (int i = 0; i < 64; ++i) {
    const uint32_t s1 = RotR(e, 6) ^ RotR(e, 11) ^ RotR(e, 25);
    const uint32_t ch = (e & f) ^ ((~e) & g);
    const uint32_t t1 = h + s1 + ch + kSha256K[i] + w[i];
    const uint32_t s0 = RotR(a, 2) ^ RotR(a, 13) ^ RotR(a, 22);
    const uint32_t maj = (a & b) ^ (a & c) ^ (b & c);
    const uint32_t t2 = s0 + maj;
    h = g;
    g = f;
    f = e;
    e = d + t1;
    d = c;
    c = b;
    b = a;
    a = t1 + t2;
  }
  st.h[0] += a;
  st.h[1] += b;
  st.h[2] += c;
  st.h[3] += d;
  st.h[4] += e;
  st.h[5] += f;
  st.h[6] += g;
  st.h[7] += h;
}

void Sha256Update(Sha256State& st, const uint8_t* data, size_t len) {
  st.total_bits += uint64_t(len) * 8ull;
  size_t off = 0;
  if (st.buf_len > 0) {
    const size_t take = std::min(64u - st.buf_len, len);
    std::memcpy(st.buf + st.buf_len, data, take);
    st.buf_len += take;
    off += take;
    if (st.buf_len == 64u) {
      Sha256Transform(st, st.buf);
      st.buf_len = 0;
    }
  }
  while (off + 64u <= len) {
    Sha256Transform(st, data + off);
    off += 64u;
  }
  if (off < len) {
    st.buf_len = len - off;
    std::memcpy(st.buf, data + off, st.buf_len);
  }
}

std::string Sha256FinishHex(Sha256State& st) {
  st.buf[st.buf_len++] = 0x80u;
  if (st.buf_len > 56u) {
    while (st.buf_len < 64u) st.buf[st.buf_len++] = 0u;
    Sha256Transform(st, st.buf);
    st.buf_len = 0;
  }
  while (st.buf_len < 56u) st.buf[st.buf_len++] = 0u;
  for (int i = 7; i >= 0; --i) {
    st.buf[st.buf_len++] = uint8_t((st.total_bits >> (i * 8)) & 0xFFu);
  }
  Sha256Transform(st, st.buf);
  static constexpr char kHex[] = "0123456789abcdef";
  std::string out(64, '0');
  for (int i = 0; i < 8; ++i) {
    for (int j = 0; j < 8; ++j) {
      out[size_t(i * 8 + j)] = kHex[(st.h[i] >> ((7 - j) * 4)) & 0xFu];
    }
  }
  return out;
}

std::string ToLowerAscii(std::string_view s) {
  std::string out(s.size(), '\0');
  for (size_t i = 0; i < s.size(); ++i) {
    const unsigned char c = static_cast<unsigned char>(s[i]);
    out[i] = static_cast<char>((c >= 'A' && c <= 'Z') ? (c - 'A' + 'a') : c);
  }
  return out;
}

bool ConstantTimeEqualLowerHex(std::string_view a, std::string_view b) {
  if (a.size() != b.size()) return false;
  auto lower_ascii = [](char ch) noexcept -> uint8_t {
    const unsigned char c = static_cast<unsigned char>(ch);
    return uint8_t((c >= 'A' && c <= 'Z') ? (c - 'A' + 'a') : c);
  };
  uint8_t diff = 0;
  for (size_t i = 0; i < a.size(); ++i) {
    diff |= uint8_t(lower_ascii(a[i]) ^ lower_ascii(b[i]));
  }
  return diff == 0;
}

bool ParseHexOrU64Node(const toml::node* node, uint64_t& out) {
  if (!node) return false;
  if (auto iv = node->value<int64_t>()) {
    if (*iv < 0) return false;
    out = uint64_t(*iv);
    return true;
  }
  if (auto sv = node->value<std::string>()) {
    std::string_view s = *sv;
    if (s.starts_with("0x") || s.starts_with("0X")) {
      s.remove_prefix(2);
    }
    if (s.empty() || s.size() > 16) return false;
    uint64_t acc = 0;
    for (char ch : s) {
      uint8_t d = 0;
      if (ch >= '0' && ch <= '9') d = uint8_t(ch - '0');
      else if (ch >= 'a' && ch <= 'f') d = uint8_t(ch - 'a' + 10);
      else if (ch >= 'A' && ch <= 'F') d = uint8_t(ch - 'A' + 10);
      else return false;
      acc = (acc << 4) | d;
    }
    out = acc;
    return true;
  }
  return false;
}

bool ParseVec3Array(const toml::array* arr, std::array<float, 3>& out) {
  if (!arr || arr->size() != 3) return false;
  std::array<float, 3> tmp{};
  for (size_t i = 0; i < 3; ++i) {
    auto v = (*arr)[i].value<double>();
    if (!v || !std::isfinite(*v)) return false;
    tmp[i] = float(*v);
  }
  out = tmp;
  return true;
}

bool ParseVec4Array(const toml::array* arr, std::array<float, 4>& out) {
  if (!arr || arr->size() != 4) return false;
  std::array<float, 4> tmp{};
  for (size_t i = 0; i < 4; ++i) {
    auto v = (*arr)[i].value<double>();
    if (!v || !std::isfinite(*v)) return false;
    tmp[i] = float(*v);
  }
  out = tmp;
  return true;
}

inline uint16_t Swap16(uint16_t v) { return __builtin_bswap16(v); }
inline uint32_t Swap32(uint32_t v) { return __builtin_bswap32(v); }

bool CheckRuntimeMemoryAccess(rex::memory::Memory* memory, uint32_t addr, uint32_t size,
                              bool write_access) {
#if !defined(DOAX2_MOD_STANDALONE_TEST)
  if (!memory) return false;
  rex::memory::BaseHeap* heap = memory->LookupHeap(addr);
  if (!heap) return false;
  const rex::memory::PageAccess access = heap->QueryRangeAccess(addr, addr + size - 1u);
  if (write_access) {
    return access == rex::memory::PageAccess::kReadWrite ||
           access == rex::memory::PageAccess::kExecuteReadWrite;
  }
  return access != rex::memory::PageAccess::kNoAccess;
#else
  (void)memory;
  (void)addr;
  (void)size;
  (void)write_access;
  return true;
#endif
}

struct LoadedNativePlugin {
  std::string mod_id;
  std::string rel_path;
  void* dl_handle = nullptr;
  Doax2PluginCallbacksV1 callbacks{};
};

struct RuntimeState {
  std::atomic<bool> active{false};
  std::atomic<bool> reload_requested{false};
  std::atomic<uint64_t> last_frame_count{0};
  std::atomic<int32_t> last_screen_id{-1};

  rex::memory::Memory* memory = nullptr;
  uint8_t* guest_base = nullptr;
  bool allow_native_manifest = false;

  std::mutex state_mutex;
  std::vector<LoadedModInfo> loaded_mods;
  DeclarativePatchSet patch_set;
  CameraOverrideState camera_override;
  CameraLiveState camera_live;
  CameraProjectionSnapshot camera_proj;
  std::unordered_map<uint32_t, CameraSavedOriginals> camera_saved_originals;
  std::vector<CameraBookmark> bookmarks;
  std::vector<HudCommand> hud_commands;
  HudVisibilityCallback hud_visibility_cb;
  bool hud_visible_notified = false;
  bool speed_override_enabled = false;
  float speed_override_value = 1.0f;

  int photo_stage = 0;
  uint64_t photo_save_frame = 0;
  std::string photo_tag;

  std::chrono::steady_clock::time_point last_tick_time = std::chrono::steady_clock::now();
  bool tick_clock_started = false;

  LuaModHost lua_host;
  std::vector<LoadedNativePlugin> native_plugins;
  std::vector<NativePluginStatus> plugin_statuses;
};

RuntimeState& State() {
  static RuntimeState state;
  return state;
}

void LogInfo(const std::string& msg) {
#if !defined(DOAX2_MOD_STANDALONE_TEST)
  REXLOG_INFO("{}", msg);
#else
  (void)msg;
#endif
}

void LogWarn(const std::string& msg) {
#if !defined(DOAX2_MOD_STANDALONE_TEST)
  REXLOG_WARN("{}", msg);
#else
  (void)msg;
#endif
}

void PluginHostLogInfo(const char* message) {
  if (!message) return;
  LogInfo(std::string("DOAX2 plugin: ") + message);
}

int PluginHostReadU32(uint32_t address, uint32_t* out_value) {
  if (!out_value) return 0;
  auto& st = State();
  return ReadGuestU32Checked(st.memory, st.guest_base, address, *out_value) ? 1 : 0;
}

int PluginHostWriteU32(uint32_t address, uint32_t value) {
  auto& st = State();
  return WriteGuestU32Checked(st.memory, st.guest_base, address, value) ? 1 : 0;
}

int PluginHostGetScreenId() {
  return int(GetLastScreenId());
}

uint64_t PluginHostGetFrameCount() {
  return GetLastFrameCount();
}

int PluginHostSetSpeedModifier(float value) {
  if (!std::isfinite(value)) return 0;
  const float clamped = std::clamp(value, 0.0f, 4.0f);
  SetSpeedModifierOverride(true, clamped);
  auto& st = State();
  if (st.guest_base) {
    WriteGuestF32Checked(st.memory, st.guest_base, kGuestSpeedModifierAddr, clamped);
  }
  return 1;
}

void UnloadAllNativePlugins(RuntimeState& st) {
  for (auto& pl : st.native_plugins) {
    if (pl.callbacks.on_shutdown) {
      pl.callbacks.on_shutdown();
    }
    if (pl.dl_handle) {
      dlclose(pl.dl_handle);
      pl.dl_handle = nullptr;
    }
  }
  st.native_plugins.clear();
}

using LuaLoadJob = std::tuple<std::string, std::filesystem::path, std::filesystem::path,
                              std::unordered_map<std::string, ModOptionValue>>;

void LoadModPatches(const LoadedModInfo& mod, DeclarativePatchSet& combined) {
  if (!mod.has_patches) return;
  const auto patches_dir = mod.root_dir / "patches";
  std::error_code ec;
  if (!std::filesystem::is_directory(patches_dir, ec) ||
      !IsPathStrictlyInside(mod.root_dir, patches_dir)) {
    return;
  }
  std::vector<std::filesystem::path> files;
  for (const auto& ent : std::filesystem::directory_iterator(patches_dir, ec)) {
    if (!ent.is_regular_file(ec)) continue;
    if (ToLowerAscii(ent.path().extension().string()) == ".toml") {
      files.push_back(ent.path());
    }
  }
  std::sort(files.begin(), files.end());
  for (const auto& p : files) {
    DeclarativePatchSet one;
    std::string err;
    if (!ParseDeclarativePatchFile(p, mod.root_dir, one, err)) {
      LogWarn("DOAX2 mod patch skipped [" + mod.id + "]: " + err);
      continue;
    }
    combined.boot_patches.insert(combined.boot_patches.end(), one.boot_patches.begin(),
                                 one.boot_patches.end());
    combined.tick_patches.insert(combined.tick_patches.end(), one.tick_patches.begin(),
                                 one.tick_patches.end());
    if (!combined.has_camera_preset && one.has_camera_preset) {
      combined.has_camera_preset = true;
      combined.camera_preset = one.camera_preset;
    }
    combined.bookmarks.insert(combined.bookmarks.end(), one.bookmarks.begin(), one.bookmarks.end());
    combined.material_presets.insert(combined.material_presets.end(), one.material_presets.begin(),
                                     one.material_presets.end());
    combined.slab_overrides.insert(combined.slab_overrides.end(), one.slab_overrides.begin(),
                                   one.slab_overrides.end());
  }
}

void CollectModLuaScripts(const LoadedModInfo& mod, std::vector<LuaLoadJob>& lua_jobs) {
  if (!mod.has_scripts) return;
  const auto scripts_dir = mod.root_dir / "scripts";
  std::error_code ec;
  if (!std::filesystem::is_directory(scripts_dir, ec) ||
      !IsPathStrictlyInside(mod.root_dir, scripts_dir)) {
    return;
  }
  std::vector<std::filesystem::path> scripts;
  for (const auto& ent : std::filesystem::directory_iterator(scripts_dir, ec)) {
    if (!ent.is_regular_file(ec)) continue;
    if (ToLowerAscii(ent.path().extension().string()) == ".lua") {
      scripts.push_back(ent.path());
    }
  }
  std::sort(scripts.begin(), scripts.end());
  for (const auto& sp : scripts) {
    lua_jobs.emplace_back(mod.id, sp, mod.root_dir, mod.options);
  }
}

void LoadModNativePlugins(RuntimeState& st, const LoadedModInfo& mod,
                          bool allow_native_runtime_flag,
                          std::vector<NativePluginStatus>& new_plugin_statuses) {
  if (!mod.has_native_plugins) return;
  const auto plugins_dir = mod.root_dir / "plugins";
  std::error_code ec;
  if (!std::filesystem::is_directory(plugins_dir, ec) ||
      !IsPathStrictlyInside(mod.root_dir, plugins_dir)) {
    return;
  }
  std::vector<std::filesystem::path> plugins;
  for (const auto& ent : std::filesystem::directory_iterator(plugins_dir, ec)) {
    if (ToLowerAscii(ent.path().extension().string()) == ".so") {
      plugins.push_back(ent.path());
    }
  }
  std::sort(plugins.begin(), plugins.end());
  for (const auto& so_path : plugins) {
    const std::string rel = "plugins/" + so_path.filename().string();
    const std::string trust_key = mod.id + ":" + rel;
    std::string pinned;
    if (auto it = mod.trusted_plugins.find(trust_key); it != mod.trusted_plugins.end()) {
      pinned = it->second;
    } else if (auto it2 = mod.trusted_plugins.find(rel); it2 != mod.trusted_plugins.end()) {
      pinned = it2->second;
    }
    std::filesystem::path canonical_so;
    std::string err;
    if (!ValidateNativePluginGate(mod.root_dir, rel, pinned, allow_native_runtime_flag,
                                  st.allow_native_manifest, canonical_so, err)) {
      new_plugin_statuses.push_back(NativePluginStatus{mod.id, rel, false, err});
      LogWarn("DOAX2 native plugin rejected [" + trust_key + "]: " + err);
      continue;
    }
    void* handle = dlopen(canonical_so.c_str(), RTLD_NOW | RTLD_LOCAL);
    if (!handle) {
      const char* dlerr = dlerror();
      new_plugin_statuses.push_back(
          NativePluginStatus{mod.id, rel, false, dlerr ? dlerr : "dlopen failed"});
      continue;
    }
    auto init_fn = reinterpret_cast<Doax2PluginInitV1Fn>(dlsym(handle, "doax2_plugin_init_v1"));
    if (!init_fn) {
      dlclose(handle);
      new_plugin_statuses.push_back(
          NativePluginStatus{mod.id, rel, false, "missing doax2_plugin_init_v1"});
      continue;
    }
    Doax2PluginHostApiV1 host_api{};
    host_api.abi_version = DOAX2_PLUGIN_ABI_VERSION;
    host_api.struct_size = sizeof(Doax2PluginHostApiV1);
    host_api.log_info = PluginHostLogInfo;
    host_api.read_guest_u32 = PluginHostReadU32;
    host_api.write_guest_u32 = PluginHostWriteU32;
    host_api.get_screen_id = PluginHostGetScreenId;
    host_api.get_frame_count = PluginHostGetFrameCount;
    host_api.set_speed_modifier = PluginHostSetSpeedModifier;

    Doax2PluginCallbacksV1 cbs{};
    if (init_fn(&host_api, &cbs) == 0 ||
        cbs.abi_version != DOAX2_PLUGIN_ABI_VERSION ||
        cbs.struct_size != sizeof(Doax2PluginCallbacksV1)) {
      dlclose(handle);
      new_plugin_statuses.push_back(
          NativePluginStatus{mod.id, rel, false, "plugin init or ABI mismatch"});
      continue;
    }
    st.native_plugins.push_back(LoadedNativePlugin{mod.id, rel, handle, cbs});
    new_plugin_statuses.push_back(NativePluginStatus{mod.id, rel, true, "ok"});
    LogInfo("DOAX2 native plugin loaded: " + trust_key);
  }
}

void LoadDeclarativeAndLuaFromMods(RuntimeState& st, bool allow_native_runtime_flag) {
  DeclarativePatchSet combined;
  std::vector<LuaLoadJob> lua_jobs;
  std::vector<NativePluginStatus> new_plugin_statuses;

  std::vector<LoadedModInfo> mods_copy;
  {
    std::lock_guard lock(st.state_mutex);
    mods_copy = st.loaded_mods;
  }

  for (const auto& mod : mods_copy) {
    LoadModPatches(mod, combined);
    CollectModLuaScripts(mod, lua_jobs);
    LoadModNativePlugins(st, mod, allow_native_runtime_flag, new_plugin_statuses);
  }

  st.lua_host.Clear(st.memory, st.guest_base);
  for (const auto& [mod_id, sp, root, opts] : lua_jobs) {
    st.lua_host.LoadScript(mod_id, sp, root, opts);
  }

  {
    std::lock_guard lock(st.state_mutex);
    st.patch_set = std::move(combined);
    st.bookmarks = st.patch_set.bookmarks;
    st.camera_override = st.patch_set.has_camera_preset ? st.patch_set.camera_preset
                                                        : CameraOverrideState{};
    st.plugin_statuses = std::move(new_plugin_statuses);
  }
}

void WriteRawBootBytes(rex::memory::Memory* memory, uint8_t* base, uint32_t addr,
                       const uint8_t* data, uint32_t size) {
  if (!base || !data || !IsGuestBootPatchAddressAllowed(addr, size)) return;
#if !defined(DOAX2_MOD_STANDALONE_TEST)
  if (!memory) return;
  rex::memory::BaseHeap* heap = memory->LookupHeap(addr);
  if (!heap) return;
  const bool need_protect = IsGuestRdataBootAddress(addr, size) ||
                            heap->QueryRangeAccess(addr, addr + size - 1u) ==
                                rex::memory::PageAccess::kReadOnly;
  uint32_t page_base = 0;
  uint32_t page_len = 0;
  uint32_t old_protect = 0;
  bool unprotected = false;
  if (need_protect) {
    const uint32_t page_size = std::max<uint32_t>(heap->page_size(), 0x1000u);
    page_base = addr & ~(page_size - 1u);
    const uint32_t end_aligned = ((addr + size + page_size - 1u) & ~(page_size - 1u));
    page_len = end_aligned - page_base;
    unprotected = heap->Protect(
        page_base, page_len,
        rex::memory::kMemoryProtectRead | rex::memory::kMemoryProtectWrite, &old_protect);
    if (!unprotected) {
      LogWarn("DOAX2 boot patch failed to unprotect guest page");
      return;
    }
  }
  std::memcpy(base + addr, data, size);
  if (unprotected) {
    heap->Protect(page_base, page_len, old_protect, nullptr);
  }
#else
  (void)memory;
  std::memcpy(base + addr, data, size);
#endif
}

}

bool IsValidModId(std::string_view id) noexcept {
  if (id.empty() || id.size() > 64) return false;
  auto is_first = [](char c) {
    return (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9');
  };
  auto is_body = [&](char c) {
    return is_first(c) || c == '.' || c == '_' || c == '-';
  };
  if (!is_first(id[0])) return false;
  for (size_t i = 1; i < id.size(); ++i) {
    if (!is_body(id[i])) return false;
  }
  return true;
}

bool IsSafeRelativePath(std::string_view rel) noexcept {
  if (rel.empty() || rel.size() > 512) return false;
  if (rel[0] == '/' || rel[0] == '\\') return false;
  for (char c : rel) {
    if (c == '\0' || static_cast<unsigned char>(c) < 0x20u || c == '\\' || c == ':') {
      return false;
    }
  }
  size_t pos = 0;
  while (pos < rel.size()) {
    const size_t slash = rel.find('/', pos);
    const std::string_view seg =
        slash == std::string_view::npos ? rel.substr(pos) : rel.substr(pos, slash - pos);
    if (seg.empty() || seg == "." || seg == "..") return false;
    if (slash == std::string_view::npos) break;
    pos = slash + 1;
  }
  return true;
}

bool IsPathStrictlyInside(const std::filesystem::path& root, const std::filesystem::path& target) {
  std::error_code ec;
  const auto canon_root = std::filesystem::weakly_canonical(root, ec);
  if (ec || canon_root.empty()) return false;
  const auto canon_target = std::filesystem::weakly_canonical(target, ec);
  if (ec || canon_target.empty()) return false;

  auto rit = canon_root.begin();
  auto tit = canon_target.begin();
  for (; rit != canon_root.end(); ++rit, ++tit) {
    if (tit == canon_target.end() || *rit != *tit) return false;
  }
  return true;
}

bool IsMonolithicAfsRelativePath(std::string_view rel) noexcept {
  const std::string lower = ToLowerAscii(rel);
  return lower.ends_with(".afs");
}

bool IsHexSha256(std::string_view hex) noexcept {
  if (hex.size() != 64u) return false;
  for (char c : hex) {
    const bool ok = (c >= '0' && c <= '9') || (c >= 'a' && c <= 'f') || (c >= 'A' && c <= 'F');
    if (!ok) return false;
  }
  return true;
}

bool ComputeFileSha256Secure(const std::filesystem::path& path, std::string& out_hex,
                             std::string& out_error) {
  const int fd = open(path.c_str(), O_RDONLY | O_NOFOLLOW | O_CLOEXEC);
  if (fd < 0) {
    out_error = "open failed or symlink blocked";
    return false;
  }
  struct stat st{};
  if (fstat(fd, &st) != 0) {
    close(fd);
    out_error = "fstat failed";
    return false;
  }
  if (!S_ISREG(st.st_mode)) {
    close(fd);
    out_error = "not a regular file";
    return false;
  }
  if ((st.st_mode & 0002) != 0) {
    close(fd);
    out_error = "world-writable file rejected";
    return false;
  }
  Sha256State sha;
  std::array<uint8_t, 65536> buf{};
  for (;;) {
    const ssize_t n = read(fd, buf.data(), buf.size());
    if (n < 0) {
      close(fd);
      out_error = "read failed";
      return false;
    }
    if (n == 0) break;
    Sha256Update(sha, buf.data(), size_t(n));
  }
  close(fd);
  out_hex = Sha256FinishHex(sha);
  return true;
}

bool ParseActiveModsSnapshot(const std::filesystem::path& manifest_path,
                             const std::filesystem::path& mods_root_override,
                             std::vector<LoadedModInfo>& out_mods,
                             bool& out_allow_native,
                             std::string& out_error) {
  out_mods.clear();
  out_allow_native = false;
  std::error_code ec;
  if (!std::filesystem::is_regular_file(manifest_path, ec)) {
    out_error = "active_mods.toml not found";
    return false;
  }
  const uint64_t fsize = std::filesystem::file_size(manifest_path, ec);
  if (ec || fsize == 0u || fsize > kMaxModTextFileBytes) {
    out_error = "active_mods.toml exceeds size cap or is empty";
    return false;
  }

  toml::table doc;
  try {
    doc = toml::parse_file(manifest_path.string());
  } catch (const toml::parse_error& e) {
    out_error = e.what();
    return false;
  }

  if (doc["schema_version"].value_or(0) != 1) {
    out_error = "unsupported active_mods schema_version";
    return false;
  }

  std::filesystem::path mods_root = mods_root_override;
  if (mods_root.empty()) {
    mods_root = doc["mods_root"].value_or(std::string{});
  }
#if !defined(DOAX2_MOD_STANDALONE_TEST)
  if (!mods_root.empty() && !mods_root.is_absolute()) {
    const auto install_root = doax2::ResolveInstallRootFrom(
        rex::filesystem::GetExecutableFolder(), std::filesystem::current_path());
    mods_root = doax2::ResolveModsDir(mods_root.string(), install_root, doax2::ResolveHomeDir());
  }
#endif
  if (mods_root.empty() || !std::filesystem::is_directory(mods_root, ec)) {
    out_error = "invalid mods_root directory";
    return false;
  }

  out_allow_native = doc["allow_native_plugins"].value_or(false);
  const auto* mods_arr = doc["mods"].as_array();
  if (!mods_arr) {
    return true;
  }

  for (const auto& elem : *mods_arr) {
    const auto* tbl = elem.as_table();
    if (!tbl) continue;

    LoadedModInfo info;
    info.id = (*tbl)["id"].value_or(std::string{});
    if (!IsValidModId(info.id)) {
      continue;
    }
    info.priority = int32_t((*tbl)["priority"].value_or(100));
    const std::string root_str = (*tbl)["root_dir"].value_or(std::string{});
    if (root_str.empty()) continue;
    info.root_dir = std::filesystem::path(root_str);
    if (!IsPathStrictlyInside(mods_root, info.root_dir) ||
        !std::filesystem::is_directory(info.root_dir, ec)) {
      continue;
    }

    info.has_afs = (*tbl)["has_afs"].value_or(false);
    info.has_files = (*tbl)["has_files"].value_or(false);
    info.has_textures = (*tbl)["has_textures"].value_or(false);
    info.has_postfx = (*tbl)["has_postfx"].value_or(false);
    info.has_guest_shaders = (*tbl)["has_guest_shaders"].value_or(false);
    info.has_patches = (*tbl)["has_patches"].value_or(false);
    info.has_scripts = (*tbl)["has_scripts"].value_or(false);
    info.has_native_plugins = (*tbl)["has_native_plugins"].value_or(false);

    if (const auto* alias_tbl = (*tbl)["afs_alias"].as_table()) {
      for (const auto& [k, v] : *alias_tbl) {
        if (auto sv = v.value<std::string>()) {
          info.afs_aliases[std::string(k.str())] = *sv;
        }
      }
    }

    if (const auto* opt_tbl = (*tbl)["options"].as_table()) {
      for (const auto& [k, v] : *opt_tbl) {
        ModOptionValue ov;
        if (v.is_boolean()) {
          ov.kind = ModOptionValue::Kind::kBool;
          ov.bool_val = v.as_boolean()->get();
        } else if (v.is_integer()) {
          ov.kind = ModOptionValue::Kind::kInt;
          ov.int_val = v.as_integer()->get();
        } else if (v.is_floating_point()) {
          ov.kind = ModOptionValue::Kind::kFloat;
          ov.float_val = v.as_floating_point()->get();
        } else if (v.is_string()) {
          ov.kind = ModOptionValue::Kind::kString;
          ov.string_val = v.as_string()->get();
        } else {
          continue;
        }
        info.options[std::string(k.str())] = std::move(ov);
      }
    }

    if (const auto* tp_tbl = (*tbl)["trusted_plugins"].as_table()) {
      for (const auto& [k, v] : *tp_tbl) {
        if (auto sv = v.value<std::string>(); sv && IsHexSha256(*sv)) {
          info.trusted_plugins[std::string(k.str())] = ToLowerAscii(*sv);
        }
      }
    }

    out_mods.push_back(std::move(info));
  }

  std::stable_sort(out_mods.begin(), out_mods.end(),
                   [](const LoadedModInfo& a, const LoadedModInfo& b) {
                     return a.priority < b.priority;
                   });
  return true;
}

bool ParseDeclarativePatchFile(const std::filesystem::path& patch_path,
                               const std::filesystem::path& mod_root,
                               DeclarativePatchSet& out_set,
                               std::string& out_error) {
  out_set = {};
  if (!IsPathStrictlyInside(mod_root, patch_path)) {
    out_error = "patch path escapes mod root";
    return false;
  }
  std::error_code ec;
  if (!std::filesystem::is_regular_file(patch_path, ec)) {
    out_error = "patch file not found";
    return false;
  }
  const uint64_t fsize = std::filesystem::file_size(patch_path, ec);
  if (ec || fsize == 0u || fsize > kMaxModTextFileBytes) {
    out_error = "patch file empty or exceeds size limit";
    return false;
  }

  toml::table doc;
  try {
    doc = toml::parse_file(patch_path.string());
  } catch (const toml::parse_error& e) {
    out_error = e.what();
    return false;
  }

  auto parse_mem_patch = [](const toml::table& tbl, WritePhase phase,
                            DeclarativeMemoryPatch& out_patch) -> bool {
    uint64_t addr64 = 0;
    if (!ParseHexOrU64Node(tbl.get("address"), addr64) || addr64 > 0xFFFFFFFFull) return false;
    out_patch.address = uint32_t(addr64);
    out_patch.only_screen = int32_t(tbl["only_screen"].value_or(-1));
    const std::string tstr = ToLowerAscii(tbl["type"].value_or(std::string("u32")));
    uint32_t size = 4u;
    if (tstr == "u8") {
      out_patch.type = PatchValueType::kU8;
      auto v = tbl["value"].value<int64_t>();
      if (!v) return false;
      out_patch.u32_val = uint32_t(*v) & 0xFFu;
      size = 1u;
    } else if (tstr == "u16") {
      out_patch.type = PatchValueType::kU16;
      auto v = tbl["value"].value<int64_t>();
      if (!v) return false;
      out_patch.u32_val = uint32_t(*v) & 0xFFFFu;
      size = 2u;
    } else if (tstr == "u32") {
      out_patch.type = PatchValueType::kU32;
      uint64_t v = 0;
      if (!ParseHexOrU64Node(tbl.get("value"), v)) return false;
      out_patch.u32_val = uint32_t(v);
      size = 4u;
    } else if (tstr == "f32") {
      out_patch.type = PatchValueType::kF32;
      auto v = tbl["value"].value<double>();
      if (!v || !std::isfinite(*v)) return false;
      out_patch.f32_val = float(*v);
      size = 4u;
    } else if (tstr == "bytes" && phase == WritePhase::kBootData) {
      out_patch.type = PatchValueType::kBytes;
      const auto* arr = tbl["value"].as_array();
      if (!arr || arr->empty() || arr->size() > 64u) return false;
      out_patch.bytes.clear();
      for (const auto& bnode : *arr) {
        auto bv = bnode.value<int64_t>();
        if (!bv || *bv < 0 || *bv > 255) return false;
        out_patch.bytes.push_back(uint8_t(*bv));
      }
      size = uint32_t(out_patch.bytes.size());
    } else {
      return false;
    }
    return IsGuestWriteAddressAllowed(out_patch.address, size, phase);
  };

  if (const auto* boot_arr = doc["boot_patch"].as_array()) {
    for (const auto& elem : *boot_arr) {
      if (const auto* tbl = elem.as_table()) {
        DeclarativeMemoryPatch p;
        if (parse_mem_patch(*tbl, WritePhase::kBootData, p)) {
          out_set.boot_patches.push_back(std::move(p));
        }
      }
    }
  }

  if (const auto* tick_arr = doc["tick_patch"].as_array()) {
    for (const auto& elem : *tick_arr) {
      if (const auto* tbl = elem.as_table()) {
        DeclarativeMemoryPatch p;
        if (parse_mem_patch(*tbl, WritePhase::kRuntimeTick, p)) {
          out_set.tick_patches.push_back(std::move(p));
        }
      }
    }
  }

  if (const auto* cam_tbl = doc["camera_preset"].as_table()) {
    CameraOverrideState preset;
    preset.enabled = (*cam_tbl)["enabled"].value_or(true);
    preset.bypass_collision = (*cam_tbl)["bypass_collision"].value_or(false);
    preset.suppress_guest_input = (*cam_tbl)["suppress_guest_input"].value_or(false);
    preset.only_screen = int32_t((*cam_tbl)["only_screen"].value_or(-1));
    if (const auto* arr = (*cam_tbl)["eye"].as_array()) {
      preset.override_eye = ParseVec3Array(arr, preset.eye);
    }
    if (const auto* arr = (*cam_tbl)["target"].as_array()) {
      preset.override_target = ParseVec3Array(arr, preset.target);
    }
    if (auto fov_deg = (*cam_tbl)["fov_deg"].value<double>(); fov_deg && std::isfinite(*fov_deg)) {
      preset.fov = float(*fov_deg) * kDegToRad;
      preset.override_fov = true;
    } else if (auto fov = (*cam_tbl)["fov"].value<double>(); fov && std::isfinite(*fov)) {
      preset.fov = float(*fov);
      preset.override_fov = true;
    }
    if (auto roll_deg = (*cam_tbl)["roll_deg"].value<double>(); roll_deg && std::isfinite(*roll_deg)) {
      preset.roll = float(*roll_deg) * kDegToRad;
      preset.override_roll = true;
    } else if (auto roll = (*cam_tbl)["roll"].value<double>(); roll && std::isfinite(*roll)) {
      preset.roll = float(*roll);
      preset.override_roll = true;
    }
    if (auto near_c = (*cam_tbl)["near_clip"].value<double>(); near_c && *near_c > 0.001) {
      preset.near_clip = float(*near_c);
      preset.override_clip = true;
    }
    if (auto far_c = (*cam_tbl)["far_clip"].value<double>(); far_c && *far_c > preset.near_clip) {
      preset.far_clip = float(*far_c);
      preset.override_clip = true;
    }
    out_set.has_camera_preset = true;
    out_set.camera_preset = preset;
  }

  if (const auto* bm_arr = doc["camera_bookmark"].as_array()) {
    for (const auto& elem : *bm_arr) {
      const auto* tbl = elem.as_table();
      if (!tbl) continue;
      CameraBookmark bm;
      bm.name = (*tbl)["name"].value_or(std::string{});
      if (bm.name.empty()) continue;
      bm.screen_id = int32_t((*tbl)["screen_id"].value_or(-1));
      if (!ParseVec3Array((*tbl)["eye"].as_array(), bm.eye)) continue;
      if (!ParseVec3Array((*tbl)["target"].as_array(), bm.target)) continue;
      if (auto fov_deg = (*tbl)["fov_deg"].value<double>(); fov_deg && std::isfinite(*fov_deg)) {
        bm.fov = float(*fov_deg) * kDegToRad;
      } else if (auto fov = (*tbl)["fov"].value<double>(); fov && std::isfinite(*fov)) {
        bm.fov = float(*fov);
      }
      if (auto roll_deg = (*tbl)["roll_deg"].value<double>(); roll_deg && std::isfinite(*roll_deg)) {
        bm.roll = float(*roll_deg) * kDegToRad;
      } else if (auto roll = (*tbl)["roll"].value<double>(); roll && std::isfinite(*roll)) {
        bm.roll = float(*roll);
      }
      if (auto nc = (*tbl)["near_clip"].value<double>(); nc && *nc > 0.001) {
        bm.near_clip = float(*nc);
      }
      if (auto fc = (*tbl)["far_clip"].value<double>(); fc && *fc > bm.near_clip) {
        bm.far_clip = float(*fc);
      }
      out_set.bookmarks.push_back(std::move(bm));
    }
  }

  auto parse_material_array = [&](const toml::array* arr) {
    if (!arr) return;
    for (const auto& elem : *arr) {
      const auto* tbl = elem.as_table();
      if (!tbl) continue;
      MaterialPresetSpec spec;
      if (!ParseHexOrU64Node(tbl->get("shader_hash"), spec.shader_hash)) continue;
      if (auto stage = (*tbl)["stage"].value<std::string>()) {
        const std::string low = ToLowerAscii(*stage);
        spec.is_pixel = (low != "vs" && low != "vertex");
      } else {
        spec.is_pixel = (*tbl)["is_pixel"].value_or(true);
      }
      spec.reg_index = uint32_t((*tbl)["reg_index"].value_or(0));
      spec.write_mask = uint8_t((*tbl)["write_mask"].value_or(0xF) & 0xFu);
      const std::string op_str = ToLowerAscii((*tbl)["op"].value_or(std::string("set")));
      if (op_str == "mul") spec.op = MaterialOp::kMul;
      else if (op_str == "add") spec.op = MaterialOp::kAdd;
      else spec.op = MaterialOp::kSet;
      if (!ParseVec4Array((*tbl)["value"].as_array(), spec.value)) continue;
      out_set.material_presets.push_back(spec);
    }
  };
  parse_material_array(doc["material_preset"].as_array());
  parse_material_array(doc["material"].as_array());

  if (const auto* slab_tbl = doc["slab_override"].as_table()) {
    if (const auto* slots = (*slab_tbl)["ui_slots"].as_array()) {
      for (const auto& elem : *slots) {
        const auto* stbl = elem.as_table();
        if (!stbl) continue;
        const int64_t slot = (*stbl)["slot"].value_or(-1);
        const int64_t bytes = (*stbl)["size_bytes"].value_or(0);
        if (slot < 0 || slot >= int64_t(kGuestUiSlabSlotCount)) continue;
        if (bytes < 65536 || uint64_t(bytes) > kGuestUiSlabMaxTotalBytes) continue;
        out_set.slab_overrides.push_back(SlabOverrideSpec{uint32_t(slot), uint32_t(bytes)});
      }
    }
  }

  return true;
}

bool ValidateNativePluginGate(const std::filesystem::path& mod_root,
                              std::string_view rel_path,
                              std::string_view pinned_sha256,
                              bool runtime_flag_allowed,
                              bool manifest_flag_allowed,
                              std::filesystem::path& out_canonical_path,
                              std::string& out_error) {
  if (!runtime_flag_allowed || !manifest_flag_allowed) {
    out_error = "native plugins disabled by policy";
    return false;
  }
  if (!IsSafeRelativePath(rel_path) || !ToLowerAscii(rel_path).ends_with(".so")) {
    out_error = "unsafe or non-.so plugin relative path";
    return false;
  }
  if (!IsHexSha256(pinned_sha256)) {
    out_error = "missing or malformed pinned sha256";
    return false;
  }
  const auto full_path = mod_root / std::filesystem::path(rel_path);
  if (!IsPathStrictlyInside(mod_root, full_path)) {
    out_error = "plugin path escapes mod root";
    return false;
  }
  std::string actual_sha256;
  if (!ComputeFileSha256Secure(full_path, actual_sha256, out_error)) {
    return false;
  }
  if (!ConstantTimeEqualLowerHex(actual_sha256, pinned_sha256)) {
    out_error = "plugin sha256 mismatch";
    return false;
  }
  std::error_code ec;
  out_canonical_path = std::filesystem::weakly_canonical(full_path, ec);
  if (ec || !IsPathStrictlyInside(mod_root, out_canonical_path)) {
    out_error = "failed canonicalizing plugin path";
    return false;
  }
  return true;
}

bool ReadGuestU8Checked(rex::memory::Memory* memory, uint8_t* base, uint32_t addr, uint8_t& out) {
  if (!base || !IsGuestReadAddressAllowed(addr, 1u) ||
      !CheckRuntimeMemoryAccess(memory, addr, 1u, false)) {
    return false;
  }
  out = *(volatile uint8_t*)(base + addr);
  return true;
}

bool ReadGuestU16Checked(rex::memory::Memory* memory, uint8_t* base, uint32_t addr, uint16_t& out) {
  if (!base || !IsGuestReadAddressAllowed(addr, 2u) ||
      !CheckRuntimeMemoryAccess(memory, addr, 2u, false)) {
    return false;
  }
  uint16_t raw = 0;
  std::memcpy(&raw, base + addr, 2u);
  out = Swap16(raw);
  return true;
}

bool ReadGuestU32Checked(rex::memory::Memory* memory, uint8_t* base, uint32_t addr, uint32_t& out) {
  if (!base || !IsGuestReadAddressAllowed(addr, 4u) ||
      !CheckRuntimeMemoryAccess(memory, addr, 4u, false)) {
    return false;
  }
  uint32_t raw = 0;
  std::memcpy(&raw, base + addr, 4u);
  out = Swap32(raw);
  return true;
}

bool ReadGuestF32Checked(rex::memory::Memory* memory, uint8_t* base, uint32_t addr, float& out) {
  uint32_t bits = 0;
  if (!ReadGuestU32Checked(memory, base, addr, bits)) return false;
  out = std::bit_cast<float>(bits);
  return true;
}

bool WriteGuestU8Checked(rex::memory::Memory* memory, uint8_t* base, uint32_t addr, uint8_t val) {
  if (!base || !IsGuestWriteAddressAllowed(addr, 1u, WritePhase::kRuntimeTick) ||
      !CheckRuntimeMemoryAccess(memory, addr, 1u, true)) {
    return false;
  }
  *(volatile uint8_t*)(base + addr) = val;
  return true;
}

bool WriteGuestU16Checked(rex::memory::Memory* memory, uint8_t* base, uint32_t addr, uint16_t val) {
  if (!base || !IsGuestWriteAddressAllowed(addr, 2u, WritePhase::kRuntimeTick) ||
      !CheckRuntimeMemoryAccess(memory, addr, 2u, true)) {
    return false;
  }
  const uint16_t be = Swap16(val);
  std::memcpy(base + addr, &be, 2u);
  return true;
}

bool WriteGuestU32Checked(rex::memory::Memory* memory, uint8_t* base, uint32_t addr, uint32_t val) {
  if (!base || !IsGuestWriteAddressAllowed(addr, 4u, WritePhase::kRuntimeTick) ||
      !CheckRuntimeMemoryAccess(memory, addr, 4u, true)) {
    return false;
  }
  const uint32_t be = Swap32(val);
  std::memcpy(base + addr, &be, 4u);
  return true;
}

bool WriteGuestF32Checked(rex::memory::Memory* memory, uint8_t* base, uint32_t addr, float val) {
  return WriteGuestU32Checked(memory, base, addr, std::bit_cast<uint32_t>(val));
}

bool IsActive() noexcept {
  return State().active.load(std::memory_order_acquire);
}

bool InitializeFromManifest(rex::memory::Memory* memory) {
  auto& st = State();
  Shutdown();
#if !defined(DOAX2_MOD_STANDALONE_TEST)
  if (!REXCVAR_GET(doax2_mods_enabled)) {
    return false;
  }
  const std::string manifest_str = REXCVAR_GET(doax2_mods_manifest);
  const std::string mods_dir_str = REXCVAR_GET(doax2_mods_dir);
  const bool allow_native_runtime = REXCVAR_GET(doax2_mods_allow_native_plugins);
#else
  const std::string manifest_str;
  const std::string mods_dir_str;
  const bool allow_native_runtime = false;
#endif
  if (manifest_str.empty()) {
    return false;
  }

  std::filesystem::path resolved_mods_dir;
  if (!mods_dir_str.empty()) {
#if !defined(DOAX2_MOD_STANDALONE_TEST)
    const auto install_root = doax2::ResolveInstallRootFrom(
        rex::filesystem::GetExecutableFolder(), std::filesystem::current_path());
    resolved_mods_dir = doax2::ResolveModsDir(mods_dir_str, install_root, doax2::ResolveHomeDir());
#else
    resolved_mods_dir = mods_dir_str;
#endif
  }

  std::vector<LoadedModInfo> parsed_mods;
  bool allow_native_manifest = false;
  std::string err;
  if (!ParseActiveModsSnapshot(manifest_str, resolved_mods_dir, parsed_mods, allow_native_manifest, err)) {
    LogWarn("DOAX2 Mod Manager: failed loading active_mods.toml: " + err);
    return false;
  }

  st.memory = memory;
  st.allow_native_manifest = allow_native_manifest;
  {
    std::lock_guard lock(st.state_mutex);
    st.loaded_mods = std::move(parsed_mods);
  }

  LoadDeclarativeAndLuaFromMods(st, allow_native_runtime);
  st.active.store(true, std::memory_order_release);
  LogInfo("DOAX2 Mod Manager active: loaded " + std::to_string(SnapshotLoadedMods().size()) +
          " mod(s)");
  return true;
}

#if !defined(DOAX2_MOD_STANDALONE_TEST)
namespace {

void ScanModLooseFiles(const LoadedModInfo& mod, doax2::ModVfsConfig& cfg) {
  if (!mod.has_files) return;
  const auto files_dir = mod.root_dir / "files";
  std::error_code ec;
  if (!std::filesystem::is_directory(files_dir, ec) ||
      !IsPathStrictlyInside(mod.root_dir, files_dir)) {
    return;
  }
  size_t scanned = 0;
  auto it = std::filesystem::recursive_directory_iterator(
      files_dir, std::filesystem::directory_options::none, ec);
  for (; !ec && it != std::filesystem::recursive_directory_iterator(); it.increment(ec)) {
    if (it.depth() > kMaxScanDepth) {
      it.disable_recursion_pending();
      continue;
    }
    if (++scanned > kMaxScannedFilesPerMod) break;
    if (!it->is_regular_file(ec)) continue;
    const auto rel_path = std::filesystem::relative(it->path(), files_dir, ec);
    if (ec) continue;
    const std::string rel = rel_path.generic_string();
    if (!IsSafeRelativePath(rel)) continue;
    if (IsMonolithicAfsRelativePath(rel)) {
      LogWarn("DOAX2 Mod VFS rejected monolithic files/*.afs override [" + mod.id + "]: " + rel);
      continue;
    }
    if (!IsPathStrictlyInside(mod.root_dir, it->path())) continue;
    const auto canon = std::filesystem::weakly_canonical(it->path(), ec);
    if (ec) continue;
    cfg.loose_overrides.emplace(ToLowerAscii(rel), canon);
  }
}

void ScanModAfsEntries(const LoadedModInfo& mod, const doax2::AfsCatalog& catalog,
                       doax2::ModVfsConfig& cfg) {
  if (!mod.has_afs) return;
  const auto afs_dir = mod.root_dir / "afs";
  std::error_code ec;
  if (!std::filesystem::is_directory(afs_dir, ec) ||
      !IsPathStrictlyInside(mod.root_dir, afs_dir)) {
    return;
  }
  for (const auto& arch_dir : std::filesystem::directory_iterator(afs_dir, ec)) {
    if (!arch_dir.is_directory(ec)) continue;
    const std::string stem = arch_dir.path().filename().string();
    const doax2::AfsPartitionInfo* part = doax2::FindAfsPartitionByName(stem);
    if (!part) continue;
    auto& spec = cfg.afs_overrides[std::string(part->archive_name)];
    size_t scanned = 0;
    auto it = std::filesystem::recursive_directory_iterator(
        arch_dir.path(), std::filesystem::directory_options::none, ec);
    for (; !ec && it != std::filesystem::recursive_directory_iterator(); it.increment(ec)) {
      if (it.depth() > kMaxScanDepth) {
        it.disable_recursion_pending();
        continue;
      }
      if (++scanned > kMaxScannedFilesPerMod) break;
      if (!it->is_regular_file(ec)) continue;
      if (!IsPathStrictlyInside(mod.root_dir, it->path())) continue;
      const auto rel_path = std::filesystem::relative(it->path(), arch_dir.path(), ec);
      if (ec) continue;
      const std::string rel = rel_path.generic_string();
      if (!IsSafeRelativePath(rel)) continue;
      const auto resolved = catalog.ResolveEntry(stem, rel);
      if (!resolved || resolved->ptid != part->ptid) continue;
      const auto canon = std::filesystem::weakly_canonical(it->path(), ec);
      if (ec) continue;
      spec.file_overrides.emplace(resolved->fid, canon);
    }
  }
}

}

doax2::ModVfsConfig BuildActiveModVfsConfig(const std::filesystem::path& game_data_root,
                                            const std::filesystem::path& cache_root) {
  doax2::ModVfsConfig cfg;
  cfg.game_data_root = game_data_root;
  auto& st = State();
  if (!IsActive()) return cfg;

  doax2::AfsCatalog catalog;
  if (!cache_root.empty()) {
    catalog.LoadFromTsv(cache_root / "afs_catalog.tsv");
  }
  if (catalog.size() == 0u && st.guest_base) {
    catalog.LoadFromGuestMemory(st.guest_base);
  }

  std::vector<LoadedModInfo> mods_copy;
  {
    std::lock_guard lock(st.state_mutex);
    mods_copy = st.loaded_mods;
  }

  for (const auto& mod : mods_copy) {
    ScanModLooseFiles(mod, cfg);
    ScanModAfsEntries(mod, catalog, cfg);

    for (const auto& [lhs, rhs] : mod.afs_aliases) {
      std::string err;
      const auto parsed = doax2::ParseAfsAliasPair(catalog, lhs, rhs, err);
      if (!parsed) {
        LogWarn("DOAX2 Mod VFS invalid afs_alias [" + mod.id + "]: " + lhs + " = " + rhs + " (" +
                err + ")");
        continue;
      }
      const doax2::AfsPartitionInfo* part = doax2::FindAfsPartitionById(parsed->ptid);
      if (!part) continue;
      cfg.afs_overrides[std::string(part->archive_name)].aliases.emplace(parsed->target_fid,
                                                                         parsed->source_fid);
    }
  }

  return cfg;
}
#endif

void ApplyBootPatches(rex::memory::Memory* memory, uint8_t* base) {
  auto& st = State();
  st.memory = memory;
  st.guest_base = base;
  if (!IsActive() || !base) return;

  DeclarativePatchSet copy;
  {
    std::lock_guard lock(st.state_mutex);
    copy = st.patch_set;
  }

  for (const auto& p : copy.boot_patches) {
    switch (p.type) {
      case PatchValueType::kU8: {
        const uint8_t v = uint8_t(p.u32_val & 0xFFu);
        WriteRawBootBytes(memory, base, p.address, &v, 1u);
        break;
      }
      case PatchValueType::kU16: {
        const uint16_t be = Swap16(uint16_t(p.u32_val & 0xFFFFu));
        WriteRawBootBytes(memory, base, p.address, reinterpret_cast<const uint8_t*>(&be), 2u);
        break;
      }
      case PatchValueType::kU32: {
        const uint32_t be = Swap32(p.u32_val);
        WriteRawBootBytes(memory, base, p.address, reinterpret_cast<const uint8_t*>(&be), 4u);
        break;
      }
      case PatchValueType::kF32: {
        const uint32_t be = Swap32(std::bit_cast<uint32_t>(p.f32_val));
        WriteRawBootBytes(memory, base, p.address, reinterpret_cast<const uint8_t*>(&be), 4u);
        break;
      }
      case PatchValueType::kBytes: {
        if (!p.bytes.empty()) {
          WriteRawBootBytes(memory, base, p.address, p.bytes.data(), uint32_t(p.bytes.size()));
        }
        break;
      }
    }
  }

  if (!copy.slab_overrides.empty()) {
    std::array<uint32_t, kGuestUiSlabSlotCount> sizes{};
    bool read_ok = true;
    for (uint32_t i = 0; i < kGuestUiSlabSlotCount; ++i) {
      if (!ReadGuestU32Checked(memory, base, kGuestUiSlabTableBase + i * 8u + 4u, sizes[i])) {
        read_ok = false;
        break;
      }
    }
    if (read_ok) {
      for (const auto& ov : copy.slab_overrides) {
        if (ov.slot < kGuestUiSlabSlotCount && ov.size_bytes > sizes[ov.slot]) {
          sizes[ov.slot] = ov.size_bytes;
        }
      }
      uint64_t total = 0;
      for (uint32_t s : sizes) total += s;
      if (total <= kGuestUiSlabMaxTotalBytes) {
        for (uint32_t i = 0; i < kGuestUiSlabSlotCount; ++i) {
          const uint32_t be = Swap32(sizes[i]);
          WriteRawBootBytes(memory, base, kGuestUiSlabTableBase + i * 8u + 4u,
                            reinterpret_cast<const uint8_t*>(&be), 4u);
        }
      } else {
        LogWarn("DOAX2 slab_override rejected: combined UI slab total exceeds 96 MiB safety cap");
      }
    }
  }
}

void OnEngineFrameTick(uint8_t* base, uint64_t frame_count) {
  if (!IsActive() || !base) return;
  auto& st = State();
  st.guest_base = base;
  st.last_frame_count.store(frame_count, std::memory_order_relaxed);

  if (st.reload_requested.exchange(false, std::memory_order_acq_rel)) {
    UnloadAllNativePlugins(st);
#if !defined(DOAX2_MOD_STANDALONE_TEST)
    const bool allow_native_runtime = REXCVAR_GET(doax2_mods_allow_native_plugins);
#else
    const bool allow_native_runtime = false;
#endif
    LoadDeclarativeAndLuaFromMods(st, allow_native_runtime);
#if !defined(DOAX2_MOD_STANDALONE_TEST)
    ConfigureModRendererFromManifest();
#endif
  }

  uint8_t screen_u8 = 0;
  int32_t screen_id = -1;
  if (ReadGuestU8Checked(st.memory, base, kGuestScreenIdAddr, screen_u8)) {
    screen_id = int32_t(int8_t(screen_u8));
    st.last_screen_id.store(screen_id, std::memory_order_relaxed);
  }

  const auto now = std::chrono::steady_clock::now();
  float dt = 1.0f / 60.0f;
  if (st.tick_clock_started) {
    dt = std::clamp(std::chrono::duration<float>(now - st.last_tick_time).count(),
                    1.0f / 240.0f, 0.1f);
  }
  st.last_tick_time = now;
  st.tick_clock_started = true;

  std::vector<DeclarativeMemoryPatch> tick_patches;
  bool speed_en = false;
  float speed_val = 1.0f;
  int photo_action = 0;
  std::string photo_tag_copy;
  {
    std::lock_guard lock(st.state_mutex);
    tick_patches = st.patch_set.tick_patches;
    speed_en = st.speed_override_enabled;
    speed_val = st.speed_override_value;
    if (st.photo_stage == 1) {
      st.photo_stage = 2;
      st.photo_save_frame = frame_count + 2u;
      photo_action = 1;
    } else if (st.photo_stage == 2 && frame_count >= st.photo_save_frame) {
      st.photo_stage = 0;
      photo_action = 2;
      photo_tag_copy = st.photo_tag;
    }
  }

  for (const auto& p : tick_patches) {
    if (p.only_screen >= 0 && p.only_screen != screen_id) continue;
    switch (p.type) {
      case PatchValueType::kU8:
        WriteGuestU8Checked(st.memory, base, p.address, uint8_t(p.u32_val & 0xFFu));
        break;
      case PatchValueType::kU16:
        WriteGuestU16Checked(st.memory, base, p.address, uint16_t(p.u32_val & 0xFFFFu));
        break;
      case PatchValueType::kU32:
        WriteGuestU32Checked(st.memory, base, p.address, p.u32_val);
        break;
      case PatchValueType::kF32:
        WriteGuestF32Checked(st.memory, base, p.address, p.f32_val);
        break;
      case PatchValueType::kBytes:
        break;
    }
  }

  if (speed_en) {
    WriteGuestF32Checked(st.memory, base, kGuestSpeedModifierAddr,
                         std::clamp(speed_val, 0.0f, 4.0f));
  }

  st.lua_host.TickFrame(st.memory, base, frame_count, dt);

  for (auto& pl : st.native_plugins) {
    if (pl.callbacks.on_frame) {
      pl.callbacks.on_frame(frame_count, dt);
    }
  }

#if !defined(DOAX2_MOD_STANDALONE_TEST)
  if (photo_action == 1) {
    Doax2ArmStudioPhotoCapture();
  } else if (photo_action == 2) {
    Doax2RequestStudioPhotoSave(photo_tag_copy);
  }
#else
  (void)photo_action;
  (void)photo_tag_copy;
#endif
}

uint32_t RestoreCameraLensOriginals(CameraSavedOriginals& saved, CameraLensValues& lens) noexcept {
  auto float_bits_eq = [](float a, float b) noexcept {
    return std::bit_cast<uint32_t>(a) == std::bit_cast<uint32_t>(b);
  };
  uint32_t restored_mask = 0u;
  if (saved.euler_overridden) {
    if (float_bits_eq(lens.pitch, saved.last_written_pitch)) {
      lens.pitch = saved.orig_pitch;
      restored_mask |= kCameraLensPitch;
    }
    if (float_bits_eq(lens.yaw, saved.last_written_yaw)) {
      lens.yaw = saved.orig_yaw;
      restored_mask |= kCameraLensYaw;
    }
    saved.euler_overridden = false;
  }
  if (saved.fov_overridden) {
    if (float_bits_eq(lens.fov, saved.last_written_fov)) {
      lens.fov = saved.orig_fov;
      restored_mask |= kCameraLensFov;
    }
    saved.fov_overridden = false;
  }
  if (saved.roll_overridden) {
    if (float_bits_eq(lens.roll, saved.last_written_roll)) {
      lens.roll = saved.orig_roll;
      restored_mask |= kCameraLensRoll;
    }
    saved.roll_overridden = false;
  }
  if (saved.clip_overridden) {
    if (float_bits_eq(lens.near_clip, saved.last_written_near_clip)) {
      lens.near_clip = saved.orig_near_clip;
      restored_mask |= kCameraLensNearClip;
    }
    if (float_bits_eq(lens.far_clip, saved.last_written_far_clip)) {
      lens.far_clip = saved.orig_far_clip;
      restored_mask |= kCameraLensFarClip;
    }
    saved.clip_overridden = false;
  }
  return restored_mask;
}

uint32_t ApplyCameraLensOverride(const CameraOverrideState& ov, int32_t screen_id,
                                 const std::array<float, 3>& live_eye,
                                 const std::array<float, 3>& live_target,
                                 CameraSavedOriginals& saved, CameraLensValues& lens) noexcept {
  if (!ov.enabled) return 0u;
  if (ov.only_screen >= 0 && ov.only_screen != screen_id) return 0u;
  uint32_t written_mask = 0u;
  if (ov.override_eye || ov.override_target) {
    const std::array<float, 3> eff_eye = ov.override_eye ? ov.eye : live_eye;
    const std::array<float, 3> eff_target = ov.override_target ? ov.target : live_target;
    const float dx = eff_eye[0] - eff_target[0];
    const float dy = eff_eye[1] - eff_target[1];
    const float dz = eff_eye[2] - eff_target[2];
    if (std::isfinite(dx) && std::isfinite(dy) && std::isfinite(dz)) {
      const float horiz = std::hypot(dx, dz);
      const float pitch = std::atan2(dy, horiz > 1e-5f ? horiz : 1.0f);
      const float yaw = std::atan2(dx, dz);
      if (std::isfinite(pitch) && std::isfinite(yaw)) {
        saved.orig_pitch = lens.pitch;
        saved.orig_yaw = lens.yaw;
        saved.last_written_pitch = pitch;
        saved.last_written_yaw = yaw;
        saved.euler_overridden = true;
        lens.pitch = pitch;
        lens.yaw = yaw;
        written_mask |= (kCameraLensPitch | kCameraLensYaw);
      }
    }
  }
  if (ov.override_fov && std::isfinite(ov.fov) && ov.fov > 0.05f && ov.fov < 3.05f) {
    saved.orig_fov = lens.fov;
    saved.last_written_fov = ov.fov;
    saved.fov_overridden = true;
    lens.fov = ov.fov;
    written_mask |= kCameraLensFov;
  }
  if (ov.override_roll && std::isfinite(ov.roll)) {
    saved.orig_roll = lens.roll;
    saved.last_written_roll = ov.roll;
    saved.roll_overridden = true;
    lens.roll = ov.roll;
    written_mask |= kCameraLensRoll;
  }
  if (ov.override_clip && std::isfinite(ov.near_clip) && std::isfinite(ov.far_clip) &&
      ov.near_clip > 0.001f && ov.far_clip > ov.near_clip) {
    saved.orig_near_clip = lens.near_clip;
    saved.orig_far_clip = lens.far_clip;
    saved.last_written_near_clip = ov.near_clip;
    saved.last_written_far_clip = ov.far_clip;
    saved.clip_overridden = true;
    lens.near_clip = ov.near_clip;
    lens.far_clip = ov.far_clip;
    written_mask |= (kCameraLensNearClip | kCameraLensFarClip);
  }
  return written_mask;
}

void OnPreCameraBuildMatrices(uint8_t* base, uint32_t cam_obj) {
  if (!IsActive() || !base || !cam_obj) return;
  auto& st = State();
  st.guest_base = base;

  uint32_t cam_index = 0;
  uint32_t objects_ptr = 0;
  if (!ReadGuestU32Checked(st.memory, base, kGuestSceneCameraMgrAddr + 968u, cam_index) ||
      !ReadGuestU32Checked(st.memory, base, kGuestSceneCameraMgrAddr + 928u, objects_ptr)) {
    return;
  }
  if (!objects_ptr || cam_index >= 8u) return;
  const uint32_t selected = objects_ptr + cam_index * 4144u;
  if (selected != cam_obj) return;

  CameraLiveState live;
  live.active = true;
  live.cam_obj = cam_obj;
  live.cam_index = cam_index;
  live.screen_id = st.last_screen_id.load(std::memory_order_relaxed);
  float live_pitch = 0.0f;
  float live_yaw = 0.0f;
  ReadGuestU32Checked(st.memory, base, cam_obj + 3580u, live.cam_mode);
  ReadGuestF32Checked(st.memory, base, cam_obj + 192u, live.eye[0]);
  ReadGuestF32Checked(st.memory, base, cam_obj + 196u, live.eye[1]);
  ReadGuestF32Checked(st.memory, base, cam_obj + 200u, live.eye[2]);
  ReadGuestF32Checked(st.memory, base, cam_obj + 208u, live.target[0]);
  ReadGuestF32Checked(st.memory, base, cam_obj + 212u, live.target[1]);
  ReadGuestF32Checked(st.memory, base, cam_obj + 216u, live.target[2]);
  ReadGuestF32Checked(st.memory, base, cam_obj + 224u, live_pitch);
  ReadGuestF32Checked(st.memory, base, cam_obj + 228u, live_yaw);
  ReadGuestF32Checked(st.memory, base, cam_obj + 240u, live.fov);
  ReadGuestF32Checked(st.memory, base, cam_obj + 244u, live.roll);
  ReadGuestF32Checked(st.memory, base, cam_obj + 3564u, live.near_clip);
  ReadGuestF32Checked(st.memory, base, cam_obj + 3568u, live.far_clip);

  CameraLensValues lens{live_pitch, live_yaw, live.fov, live.roll, live.near_clip, live.far_clip};
  auto write_lens_mask = [&](uint32_t mask) {
    if (mask & kCameraLensPitch) WriteGuestF32Checked(st.memory, base, cam_obj + 224u, lens.pitch);
    if (mask & kCameraLensYaw) WriteGuestF32Checked(st.memory, base, cam_obj + 228u, lens.yaw);
    if (mask & kCameraLensFov) WriteGuestF32Checked(st.memory, base, cam_obj + 240u, lens.fov);
    if (mask & kCameraLensRoll) WriteGuestF32Checked(st.memory, base, cam_obj + 244u, lens.roll);
    if (mask & kCameraLensNearClip) WriteGuestF32Checked(st.memory, base, cam_obj + 3564u, lens.near_clip);
    if (mask & kCameraLensFarClip) WriteGuestF32Checked(st.memory, base, cam_obj + 3568u, lens.far_clip);
  };

  uint32_t restore_mask = 0u;
  {
    std::lock_guard lock(st.state_mutex);
    auto it = st.camera_saved_originals.find(cam_obj);
    if (it != st.camera_saved_originals.end()) {
      restore_mask = RestoreCameraLensOriginals(it->second, lens);
    }
  }
  write_lens_mask(restore_mask);

  live.fov = lens.fov;
  live.roll = lens.roll;
  live.near_clip = lens.near_clip;
  live.far_clip = lens.far_clip;

  {
    std::lock_guard lock(st.state_mutex);
    st.camera_live = live;
  }

  st.lua_host.OnPreCameraBuild(st.memory, base);

  CameraOverrideState ov;
  uint32_t apply_mask = 0u;
  {
    std::lock_guard lock(st.state_mutex);
    ov = st.camera_override;
    if (ov.enabled && (ov.only_screen < 0 || ov.only_screen == live.screen_id)) {
      apply_mask = ApplyCameraLensOverride(
          ov, live.screen_id, live.eye, live.target, st.camera_saved_originals[cam_obj], lens);
    }
  }
  if (!ov.enabled) return;
  if (ov.only_screen >= 0 && ov.only_screen != live.screen_id) return;

  if (ov.override_eye) {
    WriteGuestF32Checked(st.memory, base, cam_obj + 192u, ov.eye[0]);
    WriteGuestF32Checked(st.memory, base, cam_obj + 196u, ov.eye[1]);
    WriteGuestF32Checked(st.memory, base, cam_obj + 200u, ov.eye[2]);
  }
  if (ov.override_target) {
    WriteGuestF32Checked(st.memory, base, cam_obj + 208u, ov.target[0]);
    WriteGuestF32Checked(st.memory, base, cam_obj + 212u, ov.target[1]);
    WriteGuestF32Checked(st.memory, base, cam_obj + 216u, ov.target[2]);
  }
  write_lens_mask(apply_mask);
}

bool ProjectWorldPoint(const std::array<float, 16>& vp, float x, float y, float z,
                       float& out_nx, float& out_ny, float& out_depth) noexcept {
  if (!std::isfinite(x) || !std::isfinite(y) || !std::isfinite(z)) {
    return false;
  }
  const float cx = x * vp[0] + y * vp[4] + z * vp[8] + vp[12];
  const float cy = x * vp[1] + y * vp[5] + z * vp[9] + vp[13];
  const float cz = x * vp[2] + y * vp[6] + z * vp[10] + vp[14];
  const float cw = x * vp[3] + y * vp[7] + z * vp[11] + vp[15];
  if (!std::isfinite(cw) || cw <= 1e-4f) {
    return false;
  }
  const float inv_w = 1.0f / cw;
  const float ndc_x = cx * inv_w;
  const float ndc_y = cy * inv_w;
  const float ndc_z = cz * inv_w;
  if (!std::isfinite(ndc_x) || !std::isfinite(ndc_y) || !std::isfinite(ndc_z) ||
      ndc_z < 0.0f || ndc_z > 1.0f) {
    return false;
  }
  out_nx = 0.5f + 0.5f * ndc_x;
  out_ny = 0.5f - 0.5f * ndc_y;
  out_depth = ndc_z;
  return true;
}

GuestViewportRect ComputeGuestViewportRect(float display_w, float display_h, bool letterbox,
                                           float guest_aspect) noexcept {
  if (!std::isfinite(display_w) || !std::isfinite(display_h) ||
      display_w <= 0.0f || display_h <= 0.0f) {
    return GuestViewportRect{0.0f, 0.0f, 0.0f, 0.0f};
  }
  if (!letterbox) {
    return GuestViewportRect{0.0f, 0.0f, display_w, display_h};
  }
  const float aspect =
      (std::isfinite(guest_aspect) && guest_aspect > 0.1f && guest_aspect < 10.0f)
          ? guest_aspect
          : (16.0f / 9.0f);
  if (display_w > display_h * aspect) {
    const float vp_h = display_h;
    const float vp_w = display_h * aspect;
    return GuestViewportRect{(display_w - vp_w) * 0.5f, 0.0f, vp_w, vp_h};
  }
  const float vp_w = display_w;
  const float vp_h = display_w / aspect;
  return GuestViewportRect{0.0f, (display_h - vp_h) * 0.5f, vp_w, vp_h};
}

void OnPostCameraBuildMatrices(uint8_t* base, uint32_t cam_obj) {
  if (!IsActive() || !base || !cam_obj) return;
  auto& st = State();
  st.guest_base = base;

  uint32_t cam_index = 0;
  uint32_t objects_ptr = 0;
  if (!ReadGuestU32Checked(st.memory, base, kGuestSceneCameraMgrAddr + 968u, cam_index) ||
      !ReadGuestU32Checked(st.memory, base, kGuestSceneCameraMgrAddr + 928u, objects_ptr)) {
    return;
  }
  if (!objects_ptr || cam_index >= 8u) return;
  if (objects_ptr + cam_index * 4144u != cam_obj) return;

  CameraProjectionSnapshot proj;
  for (uint32_t i = 0; i < 16u; ++i) {
    if (!ReadGuestF32Checked(st.memory, base, cam_obj + 640u + i * 4u, proj.vp[i])) {
      return;
    }
  }
  float p00 = 0.0f;
  float p11 = 0.0f;
  if (ReadGuestF32Checked(st.memory, base, cam_obj + 576u, p00) &&
      ReadGuestF32Checked(st.memory, base, cam_obj + 596u, p11) &&
      std::isfinite(p00) && std::isfinite(p11) &&
      std::abs(p00) > 1e-4f && std::abs(p11) > 1e-4f) {
    proj.guest_aspect = std::clamp(std::abs(p11 / p00), 0.5f, 4.0f);
  }
  proj.valid = true;

  std::lock_guard lock(st.state_mutex);
  st.camera_proj = proj;
}

bool WorldToScreen(float x, float y, float z, float& out_nx, float& out_ny, float& out_depth) {
  CameraProjectionSnapshot proj;
  {
    auto& st = State();
    std::lock_guard lock(st.state_mutex);
    proj = st.camera_proj;
  }
  if (!proj.valid) return false;
  return ProjectWorldPoint(proj.vp, x, y, z, out_nx, out_ny, out_depth);
}

float GetCameraGuestAspect() {
  auto& st = State();
  std::lock_guard lock(st.state_mutex);
  return st.camera_proj.valid ? st.camera_proj.guest_aspect : (16.0f / 9.0f);
}

void SetHudVisibilityCallback(HudVisibilityCallback callback) {
  auto& st = State();
  HudVisibilityCallback cb_copy;
  bool notify_visible = false;
  {
    std::lock_guard lock(st.state_mutex);
    st.hud_visibility_cb = std::move(callback);
    if (st.hud_visible_notified && st.hud_visibility_cb) {
      cb_copy = st.hud_visibility_cb;
      notify_visible = true;
    }
  }
  if (notify_visible && cb_copy) {
    cb_copy(true);
  }
}

void PublishHudCommands(std::vector<HudCommand> commands) {
  if (commands.size() > kMaxHudCommandsPerFrame) {
    commands.resize(kMaxHudCommandsPerFrame);
  }
  auto& st = State();
  HudVisibilityCallback cb_copy;
  bool notify = false;
  const bool want_visible = !commands.empty();
  {
    std::lock_guard lock(st.state_mutex);
    st.hud_commands = std::move(commands);
    if (want_visible != st.hud_visible_notified) {
      st.hud_visible_notified = want_visible;
      if (st.hud_visibility_cb) {
        cb_copy = st.hud_visibility_cb;
        notify = true;
      }
    }
  }
  if (notify && cb_copy) {
    cb_copy(want_visible);
  }
}

std::vector<HudCommand> SnapshotHudCommands() {
  auto& st = State();
  std::lock_guard lock(st.state_mutex);
  return st.hud_commands;
}

bool ShouldSuppressCameraInput(uint32_t cam_obj) noexcept {
  if (!IsActive() || !cam_obj) return false;
  auto& st = State();
  std::lock_guard lock(st.state_mutex);
  if (st.camera_live.active && st.camera_live.cam_obj != cam_obj) return false;
  return st.camera_override.suppress_guest_input;
}

bool ShouldBypassCameraCollision(uint32_t cam_obj) noexcept {
  if (!IsActive() || !cam_obj) return false;
  auto& st = State();
  std::lock_guard lock(st.state_mutex);
  if (st.camera_live.active && st.camera_live.cam_obj != cam_obj) return false;
  return st.camera_override.bypass_collision;
}

void RequestHotReload() noexcept {
  State().reload_requested.store(true, std::memory_order_release);
}

void RequestStudioPhotoCapture(std::string_view tag) {
  auto& st = State();
  std::lock_guard lock(st.state_mutex);
  st.photo_tag.assign(tag.data(), std::min<size_t>(tag.size(), 32u));
  st.photo_stage = 1;
}

CameraOverrideState GetCameraOverrideSnapshot() {
  auto& st = State();
  std::lock_guard lock(st.state_mutex);
  return st.camera_override;
}

void SetCameraOverrideSnapshot(const CameraOverrideState& state) {
  auto& st = State();
  std::lock_guard lock(st.state_mutex);
  st.camera_override = state;
}

void ClearCameraOverride() {
  auto& st = State();
  std::lock_guard lock(st.state_mutex);
  st.camera_override.enabled = false;
  st.camera_override.override_eye = false;
  st.camera_override.override_target = false;
  st.camera_override.override_fov = false;
  st.camera_override.override_roll = false;
  st.camera_override.override_clip = false;
}

void SetCameraCollisionBypass(bool bypass) {
  auto& st = State();
  std::lock_guard lock(st.state_mutex);
  st.camera_override.bypass_collision = bypass;
}

void SetCameraInputSuppress(bool suppress) {
  auto& st = State();
  std::lock_guard lock(st.state_mutex);
  st.camera_override.suppress_guest_input = suppress;
}

CameraLiveState GetCameraLiveSnapshot() {
  auto& st = State();
  std::lock_guard lock(st.state_mutex);
  return st.camera_live;
}

std::vector<CameraBookmark> ListCameraBookmarks() {
  auto& st = State();
  std::lock_guard lock(st.state_mutex);
  return st.bookmarks;
}

bool ApplyCameraBookmark(std::string_view name) {
  auto& st = State();
  std::lock_guard lock(st.state_mutex);
  for (const auto& bm : st.bookmarks) {
    if (bm.name == name) {
      st.camera_override.enabled = true;
      st.camera_override.override_eye = true;
      st.camera_override.override_target = true;
      st.camera_override.override_fov = true;
      st.camera_override.override_roll = true;
      st.camera_override.override_clip = true;
      st.camera_override.eye = bm.eye;
      st.camera_override.target = bm.target;
      st.camera_override.fov = bm.fov;
      st.camera_override.roll = bm.roll;
      st.camera_override.near_clip = bm.near_clip;
      st.camera_override.far_clip = bm.far_clip;
      return true;
    }
  }
  return false;
}

bool SaveCameraBookmark(std::string_view name) {
  if (name.empty() || name.size() > 64) return false;
  auto& st = State();
  std::lock_guard lock(st.state_mutex);
  CameraBookmark bm;
  bm.name = std::string(name);
  bm.screen_id = st.camera_live.screen_id;
  const bool ov_on = st.camera_override.enabled;
  bm.eye = (ov_on && st.camera_override.override_eye) ? st.camera_override.eye : st.camera_live.eye;
  bm.target = (ov_on && st.camera_override.override_target) ? st.camera_override.target : st.camera_live.target;
  bm.fov = (ov_on && st.camera_override.override_fov) ? st.camera_override.fov : st.camera_live.fov;
  bm.roll = (ov_on && st.camera_override.override_roll) ? st.camera_override.roll : st.camera_live.roll;
  bm.near_clip = (ov_on && st.camera_override.override_clip) ? st.camera_override.near_clip : st.camera_live.near_clip;
  bm.far_clip = (ov_on && st.camera_override.override_clip) ? st.camera_override.far_clip : st.camera_live.far_clip;
  for (auto& existing : st.bookmarks) {
    if (existing.name == bm.name) {
      existing = std::move(bm);
      return true;
    }
  }
  st.bookmarks.push_back(std::move(bm));
  return true;
}

void SetSpeedModifierOverride(bool enabled, float value) {
  auto& st = State();
  std::lock_guard lock(st.state_mutex);
  st.speed_override_enabled = enabled;
  st.speed_override_value = std::isfinite(value) ? std::clamp(value, 0.0f, 4.0f) : 1.0f;
}

void GetSpeedModifierOverride(bool& out_enabled, float& out_value) {
  auto& st = State();
  std::lock_guard lock(st.state_mutex);
  out_enabled = st.speed_override_enabled;
  out_value = st.speed_override_value;
}

std::vector<LoadedModInfo> SnapshotLoadedMods() {
  auto& st = State();
  std::lock_guard lock(st.state_mutex);
  return st.loaded_mods;
}

std::vector<MaterialPresetSpec> SnapshotMaterialPresets() {
  auto& st = State();
  std::lock_guard lock(st.state_mutex);
  return st.patch_set.material_presets;
}

std::vector<LuaUiControl> SnapshotLuaControls() {
  return State().lua_host.SnapshotControls();
}

void ApplyLuaControlUpdate(const LuaUiControl& updated) {
  State().lua_host.ApplyControlUpdate(updated);
}

std::vector<LuaScriptStatus> SnapshotLuaStatus() {
  return State().lua_host.SnapshotStatus();
}

std::vector<NativePluginStatus> SnapshotPluginStatus() {
  auto& st = State();
  std::lock_guard lock(st.state_mutex);
  return st.plugin_statuses;
}

uint64_t GetLastFrameCount() noexcept {
  return State().last_frame_count.load(std::memory_order_relaxed);
}

int32_t GetLastScreenId() noexcept {
  return State().last_screen_id.load(std::memory_order_relaxed);
}

void Shutdown() {
  auto& st = State();
  st.active.store(false, std::memory_order_release);
  st.reload_requested.store(false, std::memory_order_release);
  UnloadAllNativePlugins(st);
  st.lua_host.Clear(st.memory, st.guest_base);
  PublishHudCommands({});
#if !defined(DOAX2_MOD_STANDALONE_TEST)
  ShutdownModRenderer();
#endif
  std::lock_guard lock(st.state_mutex);
  st.loaded_mods.clear();
  st.patch_set = {};
  st.camera_override = {};
  st.camera_live = {};
  st.camera_proj = {};
  st.camera_saved_originals.clear();
  st.bookmarks.clear();
  st.plugin_statuses.clear();
  st.speed_override_enabled = false;
  st.speed_override_value = 1.0f;
  st.photo_stage = 0;
  st.tick_clock_started = false;
  st.memory = nullptr;
  st.guest_base = nullptr;
}

}
