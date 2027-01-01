#pragma once

#include <array>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

#include "doax2_mod_lua.h"
#include "doax2_mod_memory_guard.h"

#if !defined(DOAX2_MOD_STANDALONE_TEST)
#include "doax2_mod_vfs.h"
#endif

namespace rex::memory {
class Memory;
}

extern "C" {

#define DOAX2_PLUGIN_ABI_VERSION 1u

struct Doax2PluginHostApiV1 {
  uint32_t abi_version;
  uint32_t struct_size;
  void (*log_info)(const char* message);
  int (*read_guest_u32)(uint32_t address, uint32_t* out_value);
  int (*write_guest_u32)(uint32_t address, uint32_t value);
  int (*get_screen_id)();
  uint64_t (*get_frame_count)();
  int (*set_speed_modifier)(float value);
};

struct Doax2PluginCallbacksV1 {
  uint32_t abi_version;
  uint32_t struct_size;
  const char* mod_id;
  void (*on_frame)(uint64_t frame_count, float dt);
  void (*on_shutdown)();
};

using Doax2PluginInitV1Fn = int (*)(const Doax2PluginHostApiV1* host,
                                    Doax2PluginCallbacksV1* out_callbacks);

}

namespace doax2_mods {

inline constexpr uint32_t kGuestScreenIdAddr = 0x834BCFE0u;
inline constexpr uint32_t kGuestSpeedModifierAddr = 0x834262A4u;
inline constexpr uint32_t kGuestMoneyArrayAddr = 0x83986D9Cu;
inline constexpr uint32_t kGuestSceneCameraMgrAddr = 0x839BC0F0u;
inline constexpr size_t kMaxModTextFileBytes = 256u * 1024u;
inline constexpr size_t kMaxHudCommandsPerFrame = 512u;

enum class HudCommandKind : uint8_t {
  kXboxButton = 0,
  kText = 1,
  kCircle = 2,
  kChevron = 3,
  kRect = 4,
  kGirlIcon = 5,
};

enum class HudButtonType : uint8_t {
  kA = 0,
  kB = 1,
  kX = 2,
  kY = 3,
  kLB = 4,
  kRB = 5,
  kLT = 6,
  kRT = 7,
};

enum class HudTextAlign : uint8_t {
  kCenter = 0,
  kLeft = 1,
  kRight = 2,
  kTopLeft = 3,
};

struct HudCommand {
  HudCommandKind kind = HudCommandKind::kXboxButton;
  HudButtonType button = HudButtonType::kA;
  HudTextAlign align = HudTextAlign::kCenter;
  uint8_t girl_id = 0;
  uint8_t expression = 0;
  float nx = 0.5f;
  float ny = 0.5f;
  float nw = 0.0f;
  float nh = 0.0f;
  float radius = 18.0f;
  float scale = 1.0f;
  float alpha = 1.0f;
  float pulse = 0.0f;
  float thickness = 2.0f;
  float rounding = 0.0f;
  float bg_alpha = 0.0f;
  float border_alpha = 0.0f;
  std::array<float, 4> color{1.0f, 1.0f, 1.0f, 1.0f};
  std::array<float, 4> border_color{1.0f, 1.0f, 1.0f, 1.0f};
  bool chevron = false;
  bool filled = true;
  bool shadow = true;
  bool pointing_up = false;
  std::string text;
};

struct CameraProjectionSnapshot {
  bool valid = false;
  std::array<float, 16> vp{};
  float guest_aspect = 16.0f / 9.0f;
};

struct GuestViewportRect {
  float x = 0.0f;
  float y = 0.0f;
  float width = 1280.0f;
  float height = 720.0f;
};

using HudVisibilityCallback = std::function<void(bool visible)>;

struct ModOptionValue {
  enum class Kind : uint8_t { kBool, kInt, kFloat, kString };
  Kind kind = Kind::kString;
  bool bool_val = false;
  int64_t int_val = 0;
  double float_val = 0.0;
  std::string string_val;
};

struct LoadedModInfo {
  std::string id;
  int32_t priority = 100;
  std::filesystem::path root_dir;
  bool has_afs = false;
  bool has_files = false;
  bool has_textures = false;
  bool has_postfx = false;
  bool has_guest_shaders = false;
  bool has_patches = false;
  bool has_scripts = false;
  bool has_native_plugins = false;
  std::unordered_map<std::string, std::string> afs_aliases;
  std::unordered_map<std::string, ModOptionValue> options;
  std::unordered_map<std::string, std::string> trusted_plugins;
  std::vector<std::string> warnings;
  std::vector<std::string> errors;
};

enum class PatchValueType : uint8_t {
  kU8 = 0,
  kU16 = 1,
  kU32 = 2,
  kF32 = 3,
  kBytes = 4,
};

struct DeclarativeMemoryPatch {
  uint32_t address = 0;
  PatchValueType type = PatchValueType::kU32;
  uint32_t u32_val = 0;
  float f32_val = 0.0f;
  std::vector<uint8_t> bytes;
  int32_t only_screen = -1;
};

struct CameraOverrideState {
  bool enabled = false;
  bool override_eye = false;
  bool override_target = false;
  bool override_fov = false;
  bool override_roll = false;
  bool override_clip = false;
  bool bypass_collision = false;
  bool suppress_guest_input = false;
  int32_t only_screen = -1;
  std::array<float, 3> eye{0.0f, 0.0f, 0.0f};
  std::array<float, 3> target{0.0f, 0.0f, 1.0f};
  float fov = 0.785398f;
  float roll = 0.0f;
  float near_clip = 0.1f;
  float far_clip = 2000.0f;
};

struct CameraLiveState {
  bool active = false;
  uint32_t cam_obj = 0;
  uint32_t cam_index = 0;
  uint32_t cam_mode = 0;
  int32_t screen_id = -1;
  std::array<float, 3> eye{0.0f, 0.0f, 0.0f};
  std::array<float, 3> target{0.0f, 0.0f, 1.0f};
  float fov = 0.785398f;
  float roll = 0.0f;
  float near_clip = 0.1f;
  float far_clip = 2000.0f;
};

struct CameraLensValues {
  float pitch = 0.0f;
  float yaw = 0.0f;
  float fov = 0.785398f;
  float roll = 0.0f;
  float near_clip = 0.1f;
  float far_clip = 2000.0f;
};

struct CameraSavedOriginals {
  bool euler_overridden = false;
  bool fov_overridden = false;
  bool roll_overridden = false;
  bool clip_overridden = false;
  float orig_pitch = 0.0f;
  float orig_yaw = 0.0f;
  float orig_fov = 0.0f;
  float orig_roll = 0.0f;
  float orig_near_clip = 0.0f;
  float orig_far_clip = 0.0f;
  float last_written_pitch = 0.0f;
  float last_written_yaw = 0.0f;
  float last_written_fov = 0.0f;
  float last_written_roll = 0.0f;
  float last_written_near_clip = 0.0f;
  float last_written_far_clip = 0.0f;
};

inline constexpr uint32_t kCameraLensFov = 1u << 0;
inline constexpr uint32_t kCameraLensRoll = 1u << 1;
inline constexpr uint32_t kCameraLensNearClip = 1u << 2;
inline constexpr uint32_t kCameraLensFarClip = 1u << 3;
inline constexpr uint32_t kCameraLensPitch = 1u << 4;
inline constexpr uint32_t kCameraLensYaw = 1u << 5;

uint32_t RestoreCameraLensOriginals(CameraSavedOriginals& saved, CameraLensValues& lens) noexcept;
uint32_t ApplyCameraLensOverride(const CameraOverrideState& ov, int32_t screen_id,
                                 const std::array<float, 3>& live_eye,
                                 const std::array<float, 3>& live_target,
                                 CameraSavedOriginals& saved, CameraLensValues& lens) noexcept;
bool ProjectWorldPoint(const std::array<float, 16>& vp, float x, float y, float z,
                       float& out_nx, float& out_ny, float& out_depth) noexcept;
GuestViewportRect ComputeGuestViewportRect(float display_w, float display_h, bool letterbox,
                                           float guest_aspect) noexcept;

struct CameraBookmark {
  std::string name;
  int32_t screen_id = -1;
  std::array<float, 3> eye{0.0f, 0.0f, 0.0f};
  std::array<float, 3> target{0.0f, 0.0f, 1.0f};
  float fov = 0.785398f;
  float roll = 0.0f;
  float near_clip = 0.1f;
  float far_clip = 2000.0f;
};

enum class MaterialOp : uint8_t {
  kSet = 0,
  kMul = 1,
  kAdd = 2,
};

struct MaterialPresetSpec {
  uint64_t shader_hash = 0;
  bool is_pixel = true;
  uint32_t reg_index = 0;
  uint8_t write_mask = 0xF;
  MaterialOp op = MaterialOp::kSet;
  std::array<float, 4> value{0.0f, 0.0f, 0.0f, 0.0f};
};

struct SlabOverrideSpec {
  uint32_t slot = 0;
  uint32_t size_bytes = 0;
};

struct DeclarativePatchSet {
  std::vector<DeclarativeMemoryPatch> boot_patches;
  std::vector<DeclarativeMemoryPatch> tick_patches;
  bool has_camera_preset = false;
  CameraOverrideState camera_preset;
  std::vector<CameraBookmark> bookmarks;
  std::vector<MaterialPresetSpec> material_presets;
  std::vector<SlabOverrideSpec> slab_overrides;
};

struct NativePluginStatus {
  std::string mod_id;
  std::string rel_path;
  bool loaded = false;
  std::string status_message;
};

bool IsValidModId(std::string_view id) noexcept;
bool IsSafeRelativePath(std::string_view rel) noexcept;
bool IsPathStrictlyInside(const std::filesystem::path& root, const std::filesystem::path& target);
bool IsMonolithicAfsRelativePath(std::string_view rel) noexcept;
bool IsHexSha256(std::string_view hex) noexcept;
bool ComputeFileSha256Secure(const std::filesystem::path& path, std::string& out_hex,
                             std::string& out_error);
bool ParseActiveModsSnapshot(const std::filesystem::path& manifest_path,
                             const std::filesystem::path& mods_root_override,
                             std::vector<LoadedModInfo>& out_mods,
                             bool& out_allow_native,
                             std::string& out_error);
bool ParseDeclarativePatchFile(const std::filesystem::path& patch_path,
                               const std::filesystem::path& mod_root,
                               DeclarativePatchSet& out_set,
                               std::string& out_error);
bool ValidateNativePluginGate(const std::filesystem::path& mod_root,
                              std::string_view rel_path,
                              std::string_view pinned_sha256,
                              bool runtime_flag_allowed,
                              bool manifest_flag_allowed,
                              std::filesystem::path& out_canonical_path,
                              std::string& out_error);

bool ReadGuestU8Checked(rex::memory::Memory* memory, uint8_t* base, uint32_t addr, uint8_t& out);
bool ReadGuestU16Checked(rex::memory::Memory* memory, uint8_t* base, uint32_t addr, uint16_t& out);
bool ReadGuestU32Checked(rex::memory::Memory* memory, uint8_t* base, uint32_t addr, uint32_t& out);
bool ReadGuestF32Checked(rex::memory::Memory* memory, uint8_t* base, uint32_t addr, float& out);
bool WriteGuestU8Checked(rex::memory::Memory* memory, uint8_t* base, uint32_t addr, uint8_t val);
bool WriteGuestU16Checked(rex::memory::Memory* memory, uint8_t* base, uint32_t addr, uint16_t val);
bool WriteGuestU32Checked(rex::memory::Memory* memory, uint8_t* base, uint32_t addr, uint32_t val);
bool WriteGuestF32Checked(rex::memory::Memory* memory, uint8_t* base, uint32_t addr, float val);

bool IsActive() noexcept;
bool InitializeFromManifest(rex::memory::Memory* memory);
#if !defined(DOAX2_MOD_STANDALONE_TEST)
doax2::ModVfsConfig BuildActiveModVfsConfig(const std::filesystem::path& game_data_root,
                                            const std::filesystem::path& cache_root);
#endif
void ApplyBootPatches(rex::memory::Memory* memory, uint8_t* base);
void OnEngineFrameTick(uint8_t* base, uint64_t frame_count);
void OnPreCameraBuildMatrices(uint8_t* base, uint32_t cam_obj);
void OnPostCameraBuildMatrices(uint8_t* base, uint32_t cam_obj);
bool WorldToScreen(float x, float y, float z, float& out_nx, float& out_ny, float& out_depth);
float GetCameraGuestAspect();
void SetHudVisibilityCallback(HudVisibilityCallback callback);
void PublishHudCommands(std::vector<HudCommand> commands);
std::vector<HudCommand> SnapshotHudCommands();
bool ShouldSuppressCameraInput(uint32_t cam_obj) noexcept;
bool ShouldBypassCameraCollision(uint32_t cam_obj) noexcept;
void RequestHotReload() noexcept;
void RequestStudioPhotoCapture(std::string_view tag);

CameraOverrideState GetCameraOverrideSnapshot();
void SetCameraOverrideSnapshot(const CameraOverrideState& state);
void ClearCameraOverride();
void SetCameraCollisionBypass(bool bypass);
void SetCameraInputSuppress(bool suppress);
CameraLiveState GetCameraLiveSnapshot();
std::vector<CameraBookmark> ListCameraBookmarks();
bool ApplyCameraBookmark(std::string_view name);
bool SaveCameraBookmark(std::string_view name);

void SetSpeedModifierOverride(bool enabled, float value);
void GetSpeedModifierOverride(bool& out_enabled, float& out_value);

std::vector<LoadedModInfo> SnapshotLoadedMods();
std::vector<MaterialPresetSpec> SnapshotMaterialPresets();
std::vector<LuaUiControl> SnapshotLuaControls();
void ApplyLuaControlUpdate(const LuaUiControl& updated);
std::vector<LuaScriptStatus> SnapshotLuaStatus();
std::vector<NativePluginStatus> SnapshotPluginStatus();
uint64_t GetLastFrameCount() noexcept;
int32_t GetLastScreenId() noexcept;
void Shutdown();

}
