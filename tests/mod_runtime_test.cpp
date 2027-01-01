#include "../src/doax2_girl_icons.h"
#include "../src/doax2_mod_lua.h"
#include "../src/doax2_mod_memory_guard.h"
#include "../src/doax2_mod_runtime.h"

#include <sys/stat.h>
#include <unistd.h>

#include <array>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <string>
#include <unordered_map>
#include <vector>

namespace {

void Check(bool condition, const char* message) {
  if (!condition) {
    std::cerr << "mod_runtime_test failed: " << message << '\n';
    std::exit(1);
  }
}

void WriteTextFile(const std::filesystem::path& path, const std::string& content) {
  std::filesystem::create_directories(path.parent_path());
  std::ofstream out(path, std::ios::binary | std::ios::trunc);
  Check(static_cast<bool>(out), "write test file");
  out.write(content.data(), std::streamsize(content.size()));
  out.close();
}

void TestMemoryGuard() {
  using doax2_mods::IsGuestBootPatchAddressAllowed;
  using doax2_mods::IsGuestRdataBootAddress;
  using doax2_mods::IsGuestReadAddressAllowed;
  using doax2_mods::IsGuestWriteAddressAllowed;
  using doax2_mods::WritePhase;

  Check(!IsGuestWriteAddressAllowed(0x00000000u, 4u), "null denied");
  Check(!IsGuestWriteAddressAllowed(0x0000FFFCu, 4u), "low guard denied");
  Check(!IsGuestWriteAddressAllowed(0x7F000000u, 4u), "MMIO start denied");
  Check(!IsGuestWriteAddressAllowed(0x7FFFFFFCu, 4u), "MMIO end denied");
  Check(!IsGuestWriteAddressAllowed(0x80000000u, 4u), "pre-image denied");
  Check(!IsGuestWriteAddressAllowed(0x82000000u, 4u), "rdata runtime write denied");
  Check(!IsGuestWriteAddressAllowed(0x823EC1B8u, 4u), "rdata float runtime write denied");
  Check(!IsGuestWriteAddressAllowed(0x82410000u, 4u), "text start denied");
  Check(!IsGuestWriteAddressAllowed(0x82A7FFFCu, 4u), "text end denied");
  Check(!IsGuestWriteAddressAllowed(0x83E90000u, 4u), "func table start denied");
  Check(!IsGuestWriteAddressAllowed(0x84B8FFFCu, 4u), "func table end denied");
  Check(!IsGuestWriteAddressAllowed(0x83E8FFFEu, 4u), "straddling func table denied");
  Check(!IsGuestWriteAddressAllowed(0xFFFFFFFEu, 4u), "u32 overflow wraparound denied");
  Check(!IsGuestWriteAddressAllowed(0x839BC1D0u, 0u), "zero size denied");
  Check(!IsGuestWriteAddressAllowed(0x839BC1D0u, 65u), "oversize write denied");

  Check(IsGuestWriteAddressAllowed(0x839BC1D0u, 4u), "camera matrix allowed");
  Check(IsGuestWriteAddressAllowed(0x834262A4u, 4u), "speed modifier allowed");
  Check(IsGuestWriteAddressAllowed(0x83E8FFFCu, 4u), "last word before func table allowed");

  Check(IsGuestBootPatchAddressAllowed(0x823EC1B8u, 4u), "boot patch rdata allowed");
  Check(IsGuestRdataBootAddress(0x823EC1B8u, 4u), "rdata detected for boot protect");
  Check(IsGuestBootPatchAddressAllowed(0x82BFC8A4u, 4u), "boot patch ui slab table allowed");
  Check(!IsGuestRdataBootAddress(0x82BFC8A4u, 4u), "data segment not rdata");
  Check(!IsGuestBootPatchAddressAllowed(0x82410000u, 4u), "boot patch text denied");
  Check(!IsGuestBootPatchAddressAllowed(0x83E90000u, 4u), "boot patch func table denied");
  Check(!IsGuestBootPatchAddressAllowed(0x84B90000u, 4u), "boot patch outside image denied");

  Check(!IsGuestReadAddressAllowed(0x83E90000u, 8u), "func table read denied");
  Check(IsGuestReadAddressAllowed(0x839BC1D0u, 4u), "camera read allowed");
}

void TestToctouAndTomlParsing(const std::filesystem::path& tmp_root) {
  Check(doax2_mods::IsValidModId("photo-studio_v1.0"), "valid mod id");
  Check(!doax2_mods::IsValidModId("../escape"), "traversal mod id rejected");
  Check(!doax2_mods::IsValidModId("BadCaps"), "uppercase mod id rejected");
  Check(!doax2_mods::IsValidModId("--flag"), "leading dash mod id rejected");

  Check(doax2_mods::IsSafeRelativePath("patches/cam.toml"), "safe rel path");
  Check(!doax2_mods::IsSafeRelativePath("../evil.toml"), "dotdot rel path rejected");
  Check(!doax2_mods::IsSafeRelativePath("/etc/passwd"), "absolute path rejected");
  Check(!doax2_mods::IsSafeRelativePath("a\\b.toml"), "backslash path rejected");
  Check(doax2_mods::IsMonolithicAfsRelativePath("WERONE.AFS"), "monolithic afs detected");
  Check(!doax2_mods::IsMonolithicAfsRelativePath("dat/sound/song.mp3"), "mp3 allowed");

  const auto mods_root = tmp_root / "mods";
  const auto mod_dir = mods_root / "demo-mod";
  const auto outside_file = tmp_root / "outside.toml";
  WriteTextFile(outside_file, "schema_version = 1\n");
  std::filesystem::create_directories(mod_dir / "patches");
  const auto escaping_link = mod_dir / "patches" / "escape.toml";
  std::filesystem::create_symlink(outside_file, escaping_link);

  Check(!doax2_mods::IsPathStrictlyInside(mod_dir, escaping_link), "escaping symlink rejected");
  Check(doax2_mods::IsPathStrictlyInside(mods_root, mod_dir), "contained mod dir accepted");

  const auto valid_patch = mod_dir / "patches" / "test.toml";
  WriteTextFile(valid_patch,
                "schema_version = 1\n"
                "[[boot_patch]]\n"
                "address = 0x823EC1B8\n"
                "type = \"f32\"\n"
                "value = 0.25\n"
                "[[boot_patch]]\n"
                "address = 0x83E90000\n"
                "type = \"u32\"\n"
                "value = 0xDEADBEEF\n"
                "[[tick_patch]]\n"
                "address = 0x834262A4\n"
                "type = \"f32\"\n"
                "value = 0.5\n"
                "only_screen = 7\n"
                "[camera_preset]\n"
                "enabled = true\n"
                "bypass_collision = true\n"
                "fov_deg = 60.0\n"
                "[[camera_bookmark]]\n"
                "name = \"shot1\"\n"
                "screen_id = 7\n"
                "eye = [1.0, 2.0, 3.0]\n"
                "target = [0.0, 1.0, 0.0]\n"
                "fov_deg = 45.0\n"
                "[[material_preset]]\n"
                "shader_hash = \"0123456789ABCDEF\"\n"
                "stage = \"ps\"\n"
                "reg_index = 12\n"
                "op = \"mul\"\n"
                "value = [1.1, 1.0, 0.9, 1.0]\n"
                "[slab_override]\n"
                "ui_slots = [{ slot = 1, size_bytes = 262144 }]\n");

  doax2_mods::DeclarativePatchSet pset;
  std::string err;
  Check(doax2_mods::ParseDeclarativePatchFile(valid_patch, mod_dir, pset, err),
        "valid patch file parsed");
  Check(pset.boot_patches.size() == 1u && pset.boot_patches[0].address == 0x823EC1B8u,
        "func-table boot patch filtered while rdata kept");
  Check(pset.tick_patches.size() == 1u && pset.tick_patches[0].only_screen == 7,
        "tick patch parsed");
  Check(pset.has_camera_preset && pset.camera_preset.bypass_collision &&
            pset.camera_preset.override_fov,
        "camera preset parsed");
  Check(pset.bookmarks.size() == 1u && pset.bookmarks[0].name == "shot1",
        "camera bookmark parsed");
  Check(pset.material_presets.size() == 1u &&
            pset.material_presets[0].shader_hash == 0x0123456789ABCDEFull,
        "material preset parsed");
  Check(pset.slab_overrides.size() == 1u && pset.slab_overrides[0].slot == 1u,
        "slab override parsed");

  const auto snapshot_path = tmp_root / "active_mods.toml";
  WriteTextFile(snapshot_path,
                "schema_version = 1\n"
                "mods_root = \"" + mods_root.string() + "\"\n"
                "allow_native_plugins = false\n"
                "[[mods]]\n"
                "id = \"demo-mod\"\n"
                "priority = 1\n"
                "root_dir = \"" + mod_dir.string() + "\"\n"
                "has_patches = true\n"
                "[mods.options]\n"
                "view_mode = \"Back\"\n"
                "difficulty = 3\n"
                "scale = 1.25\n"
                "flag = true\n"
                "[mods.afs_alias]\n"
                "\"werone:2\" = \"werone:160\"\n");

  std::vector<doax2_mods::LoadedModInfo> mods;
  bool allow_native = true;
  Check(doax2_mods::ParseActiveModsSnapshot(snapshot_path, mods_root, mods, allow_native, err),
        "active_mods snapshot parsed");
  Check(!allow_native && mods.size() == 1u && mods[0].id == "demo-mod",
        "snapshot mod metadata");
  Check(mods[0].options.at("view_mode").string_val == "Back", "string option");
  Check(mods[0].options.at("difficulty").int_val == 3, "int option");
  Check(std::abs(mods[0].options.at("scale").float_val - 1.25) < 1e-6, "float option");
  Check(mods[0].options.at("flag").bool_val, "bool option");
  Check(mods[0].afs_aliases.at("werone:2") == "werone:160", "afs alias parsed");
}

void TestNativePluginGate(const std::filesystem::path& tmp_root) {
  const auto mod_dir = tmp_root / "mods" / "native-mod";
  const auto so_path = mod_dir / "plugins" / "sample.so";
  WriteTextFile(so_path, "dummy-plugin-bytes");
  chmod(so_path.c_str(), 0644);

  std::string sha256;
  std::string err;
  Check(doax2_mods::ComputeFileSha256Secure(so_path, sha256, err), "sha256 computed");
  Check(doax2_mods::IsHexSha256(sha256), "sha256 hex valid");

  std::filesystem::path canon;
  Check(!doax2_mods::ValidateNativePluginGate(mod_dir, "plugins/sample.so", sha256, false, true,
                                              canon, err),
        "rejected when runtime flag disabled");
  Check(!doax2_mods::ValidateNativePluginGate(mod_dir, "plugins/sample.so", sha256, true, false,
                                              canon, err),
        "rejected when manifest flag disabled");
  Check(!doax2_mods::ValidateNativePluginGate(
            mod_dir, "plugins/sample.so",
            "0000000000000000000000000000000000000000000000000000000000000000", true, true, canon,
            err),
        "rejected on sha256 mismatch");
  Check(doax2_mods::ValidateNativePluginGate(mod_dir, "plugins/sample.so", sha256, true, true,
                                             canon, err),
        "accepted when both flags enabled and sha256 pinned");

  chmod(so_path.c_str(), 0666);
  Check(!doax2_mods::ValidateNativePluginGate(mod_dir, "plugins/sample.so", sha256, true, true,
                                              canon, err),
        "world-writable plugin rejected");
  chmod(so_path.c_str(), 0644);

  const auto link_so = mod_dir / "plugins" / "link.so";
  std::filesystem::create_symlink(so_path, link_so);
  Check(!doax2_mods::ValidateNativePluginGate(mod_dir, "plugins/link.so", sha256, true, true,
                                              canon, err),
        "symlink plugin blocked by O_NOFOLLOW");
}

void TestLuaSandboxAndApi() {
  doax2_mods::LuaModHost host;

  std::unordered_map<std::string, doax2_mods::ModOptionValue> opts;
  opts["mode"] = {doax2_mods::ModOptionValue::Kind::kString, false, 0, 0.0, "Top"};
  opts["level"] = {doax2_mods::ModOptionValue::Kind::kInt, false, 3, 0.0, ""};
  opts["mult"] = {doax2_mods::ModOptionValue::Kind::kFloat, false, 0, 1.5, ""};
  opts["enabled"] = {doax2_mods::ModOptionValue::Kind::kBool, true, 0, 0.0, ""};

  const std::string sandbox_script =
      "assert(os == nil)\n"
      "assert(io == nil)\n"
      "assert(package == nil)\n"
      "assert(debug == nil)\n"
      "assert(coroutine == nil)\n"
      "assert(dofile == nil)\n"
      "assert(loadfile == nil)\n"
      "assert(load == nil)\n"
      "assert(doax2.options.get_string('mode', 'Vanilla') == 'Top')\n"
      "assert(doax2.options.get_int('level', 2) == 3)\n"
      "assert(math.abs(doax2.options.get_float('mult', 1.0) - 1.5) < 0.001)\n"
      "assert(doax2.options.get_bool('enabled', false) == true)\n"
      "function on_frame(dt)\n"
      "  local sel = doax2.ui.combo('view', 'Camera View', {'Back', 'Vanilla', 'Top'}, 2)\n"
      "  doax2.ui.text('status', 'selected=' .. tostring(sel))\n"
      "  assert(doax2.memory.write_u32(0x83E90000, 0x12345678) == false)\n"
      "  if sel == 3 then\n"
      "    doax2.camera.set_override({ eye = {0.0, 8.0, 0.0}, target = {0.0, 0.0, 0.0}, fov = 0.9 })\n"
      "  end\n"
      "end\n";

  Check(host.LoadScriptFromStringForTest("cam-mod", "cam.lua", sandbox_script, opts),
        "sandbox + options script loaded");

  std::array<uint8_t, 64> dummy_mem{};
  host.TickFrame(nullptr, dummy_mem.data(), 1u, 1.0f / 60.0f);
  auto controls = host.SnapshotControls();
  Check(controls.size() == 2u, "combo and text controls registered");
  Check(controls[0].kind == doax2_mods::LuaUiControl::Kind::kCombo && controls[0].int_val == 2,
        "combo initialized to default 2");

  controls[0].int_val = 3;
  host.ApplyControlUpdate(controls[0]);
  host.TickFrame(nullptr, dummy_mem.data(), 2u, 1.0f / 60.0f);
  const auto cam = doax2_mods::GetCameraOverrideSnapshot();
  Check(cam.enabled && cam.override_eye && std::abs(cam.eye[1] - 8.0f) < 1e-4f,
        "combo update triggered Lua camera override");

  const auto statuses_ok = host.SnapshotStatus();
  Check(statuses_ok.size() == 1u && !statuses_ok[0].faulted, "valid script not faulted");

  const std::string loop_script =
      "function on_frame(dt)\n"
      "  while true do end\n"
      "end\n";
  Check(host.LoadScriptFromStringForTest("loop-mod", "loop.lua", loop_script, {}),
        "infinite loop script compiled");
  host.TickFrame(nullptr, dummy_mem.data(), 3u, 1.0f / 60.0f);
  const auto statuses_loop = host.SnapshotStatus();
  Check(statuses_loop.size() == 2u && statuses_loop[1].faulted,
        "infinite loop halted by 50k instruction budget");

  const std::string oom_script =
      "local t = {}\n"
      "for i = 1, 200000 do t[i] = string.rep('A', 1024) end\n";
  Check(!host.LoadScriptFromStringForTest("oom-mod", "oom.lua", oom_script, {}),
        "16 MiB memory cap aborted OOM script");
  const auto statuses_oom = host.SnapshotStatus();
  Check(statuses_oom.size() == 3u && statuses_oom[2].faulted, "oom script marked faulted");

  doax2_mods::ClearCameraOverride();
}

void TestCameraLensRestore() {
  doax2_mods::CameraSavedOriginals saved;
  doax2_mods::CameraLensValues guest_lens{0.22f, -1.5707963f, 0.785f, 0.0f, 0.5f, 5000.0f};
  const std::array<float, 3> live_eye{-10.0f, 3.0f, 0.0f};
  const std::array<float, 3> live_target{0.0f, 1.0f, 0.0f};

  doax2_mods::CameraOverrideState ov;
  ov.enabled = true;
  ov.only_screen = 11;
  ov.override_fov = true;
  ov.fov = 0.95f;
  ov.override_roll = true;
  ov.roll = 0.12f;
  ov.override_clip = true;
  ov.near_clip = 0.1f;
  ov.far_clip = 500.0f;

  Check(doax2_mods::RestoreCameraLensOriginals(saved, guest_lens) == 0u,
        "no restore before first override");
  const uint32_t apply1 =
      doax2_mods::ApplyCameraLensOverride(ov, 11, live_eye, live_target, saved, guest_lens);
  Check(apply1 == (doax2_mods::kCameraLensFov | doax2_mods::kCameraLensRoll |
                   doax2_mods::kCameraLensNearClip | doax2_mods::kCameraLensFarClip),
        "all lens fields applied on active frame");
  Check(std::abs(guest_lens.far_clip - 500.0f) < 1e-4f &&
            std::abs(guest_lens.fov - 0.95f) < 1e-4f,
        "guest lens holds overridden values");

  const uint32_t restore2 = doax2_mods::RestoreCameraLensOriginals(saved, guest_lens);
  Check(restore2 == (doax2_mods::kCameraLensFov | doax2_mods::kCameraLensRoll |
                     doax2_mods::kCameraLensNearClip | doax2_mods::kCameraLensFarClip),
        "vanilla lens restored prior to next frame update");
  Check(std::abs(guest_lens.far_clip - 5000.0f) < 1e-4f &&
            std::abs(guest_lens.near_clip - 0.5f) < 1e-4f &&
            std::abs(guest_lens.fov - 0.785f) < 1e-4f,
        "vanilla values exposed to frame 2 before re-override");
  const uint32_t apply2 =
      doax2_mods::ApplyCameraLensOverride(ov, 11, live_eye, live_target, saved, guest_lens);
  Check(apply2 != 0u && std::abs(guest_lens.far_clip - 500.0f) < 1e-4f,
        "override re-applied cleanly on frame 2");

  ov.enabled = false;
  const uint32_t restore3 = doax2_mods::RestoreCameraLensOriginals(saved, guest_lens);
  Check(restore3 == (doax2_mods::kCameraLensFov | doax2_mods::kCameraLensRoll |
                     doax2_mods::kCameraLensNearClip | doax2_mods::kCameraLensFarClip),
        "clear_override restores original fov/roll/near/far");
  Check(doax2_mods::ApplyCameraLensOverride(ov, 11, live_eye, live_target, saved, guest_lens) ==
            0u,
        "inactive override performs no lens writes");
  Check(std::abs(guest_lens.far_clip - 5000.0f) < 1e-4f &&
            std::abs(guest_lens.near_clip - 0.5f) < 1e-4f &&
            std::abs(guest_lens.fov - 0.785f) < 1e-4f &&
            std::abs(guest_lens.roll - 0.0f) < 1e-4f,
        "exact vanilla lens restored after clear_override");
  Check(doax2_mods::RestoreCameraLensOriginals(saved, guest_lens) == 0u,
        "subsequent inactive frame performs zero restores");

  ov.enabled = true;
  Check(doax2_mods::ApplyCameraLensOverride(ov, 11, live_eye, live_target, saved, guest_lens) !=
            0u,
        "re-enable override on screen 11");
  const uint32_t restore_mismatch = doax2_mods::RestoreCameraLensOriginals(saved, guest_lens);
  Check(restore_mismatch != 0u &&
            doax2_mods::ApplyCameraLensOverride(ov, 7, live_eye, live_target, saved, guest_lens) ==
                0u &&
            std::abs(guest_lens.far_clip - 5000.0f) < 1e-4f,
        "screen mismatch restores vanilla clip and suppresses override");

  Check(doax2_mods::ApplyCameraLensOverride(ov, 11, live_eye, live_target, saved, guest_lens) !=
            0u,
        "apply override before scene clip change");
  guest_lens.far_clip = 8000.0f;
  ov.enabled = false;
  const uint32_t restore_scene = doax2_mods::RestoreCameraLensOriginals(saved, guest_lens);
  Check((restore_scene & doax2_mods::kCameraLensFarClip) == 0u &&
            std::abs(guest_lens.far_clip - 8000.0f) < 1e-4f &&
            std::abs(guest_lens.near_clip - 0.5f) < 1e-4f,
        "fresh game-written far_clip preserved while untouched near_clip restored");

  ov.enabled = true;
  ov.override_clip = false;
  ov.override_roll = false;
  const uint32_t apply_fov_only =
      doax2_mods::ApplyCameraLensOverride(ov, 11, live_eye, live_target, saved, guest_lens);
  Check(apply_fov_only == doax2_mods::kCameraLensFov &&
            std::abs(guest_lens.fov - 0.95f) < 1e-4f &&
            std::abs(guest_lens.far_clip - 8000.0f) < 1e-4f,
        "fov-only override leaves native clip planes untouched");
}

void TestCameraEulerYawAndRestore() {
  auto compute_volleyball_quadrant = [](float yaw_rad, uint32_t court_side) -> uint32_t {
    const uint16_t yaw_u16 = static_cast<uint16_t>(static_cast<int32_t>(yaw_rad * 10430.3779296875f));
    const uint32_t side_off = (court_side << 15) ^ 32768u;
    return (((static_cast<uint32_t>(yaw_u16) - side_off) + 8192u) >> 14) & 3u;
  };

  constexpr float kOrigPitch = 0.22f;
  constexpr float kOrigYaw = -1.5707963f;
  doax2_mods::CameraSavedOriginals saved;
  doax2_mods::CameraLensValues guest_lens{kOrigPitch, kOrigYaw, 0.785f, 0.0f, 0.5f, 5000.0f};
  const std::array<float, 3> live_eye{-10.0f, 3.0f, 0.0f};
  const std::array<float, 3> live_target{0.0f, 1.0f, 0.0f};

  doax2_mods::CameraOverrideState ov;
  ov.enabled = true;
  ov.only_screen = 11;
  ov.override_eye = true;
  ov.override_target = true;

  ov.eye = {-0.05f, 3.2f, -10.5f};
  ov.target = {0.0f, 1.3f, 1.5f};
  const uint32_t m_back_neg =
      doax2_mods::ApplyCameraLensOverride(ov, 11, live_eye, live_target, saved, guest_lens);
  Check((m_back_neg & (doax2_mods::kCameraLensPitch | doax2_mods::kCameraLensYaw)) ==
            (doax2_mods::kCameraLensPitch | doax2_mods::kCameraLensYaw),
        "back view s=-1 writes pitch and yaw");
  const float expected_pitch_neg = std::atan2(1.9f, std::hypot(-0.05f, -12.0f));
  Check(std::abs(guest_lens.pitch - expected_pitch_neg) < 1e-4f,
        "back view s=-1 pitch matches sub_8241D278");
  Check(compute_volleyball_quadrant(guest_lens.yaw, 0u) == 0u,
        "back view s=-1 wraps cleanly to quadrant 0 for court_side 0");

  Check((doax2_mods::RestoreCameraLensOriginals(saved, guest_lens) &
         (doax2_mods::kCameraLensPitch | doax2_mods::kCameraLensYaw)) ==
            (doax2_mods::kCameraLensPitch | doax2_mods::kCameraLensYaw),
        "restore prior to back view s=+1 restores vanilla pitch/yaw");
  Check(std::abs(guest_lens.pitch - kOrigPitch) < 1e-6f &&
            std::abs(guest_lens.yaw - kOrigYaw) < 1e-6f,
        "vanilla pitch/yaw restored cleanly between frames");

  ov.eye = {0.05f, 3.2f, 10.5f};
  ov.target = {0.0f, 1.3f, -1.5f};
  const uint32_t m_back_pos =
      doax2_mods::ApplyCameraLensOverride(ov, 11, live_eye, live_target, saved, guest_lens);
  Check((m_back_pos & (doax2_mods::kCameraLensPitch | doax2_mods::kCameraLensYaw)) ==
            (doax2_mods::kCameraLensPitch | doax2_mods::kCameraLensYaw),
        "back view s=+1 writes pitch and yaw");
  Check(std::abs(guest_lens.yaw - std::atan2(0.05f, 12.0f)) < 1e-4f &&
            compute_volleyball_quadrant(guest_lens.yaw, 1u) == 0u,
        "back view s=+1 yields quadrant 0 for court_side 1");

  doax2_mods::RestoreCameraLensOriginals(saved, guest_lens);
  ov.eye = {11.2f, 11.0f, 0.0f};
  ov.target = {0.0f, 0.5f, 0.0f};
  const uint32_t m_broadcast =
      doax2_mods::ApplyCameraLensOverride(ov, 11, live_eye, live_target, saved, guest_lens);
  Check((m_broadcast & (doax2_mods::kCameraLensPitch | doax2_mods::kCameraLensYaw)) ==
            (doax2_mods::kCameraLensPitch | doax2_mods::kCameraLensYaw),
        "broadcast +X side writes pitch and yaw");
  Check(std::abs(guest_lens.pitch - std::atan2(10.5f, 11.2f)) < 1e-4f &&
            std::abs(guest_lens.yaw - 1.5707963f) < 1e-4f &&
            compute_volleyball_quadrant(guest_lens.yaw, 0u) == 3u &&
            compute_volleyball_quadrant(guest_lens.yaw, 1u) == 1u,
        "broadcast +X side yields quadrant 3 for court_side 0 and quadrant 1 for court_side 1");

  doax2_mods::RestoreCameraLensOriginals(saved, guest_lens);
  ov.override_target = false;
  ov.eye = {0.0f, 5.0f, 10.0f};
  const uint32_t m_eye_only =
      doax2_mods::ApplyCameraLensOverride(ov, 11, live_eye, live_target, saved, guest_lens);
  Check((m_eye_only & (doax2_mods::kCameraLensPitch | doax2_mods::kCameraLensYaw)) ==
            (doax2_mods::kCameraLensPitch | doax2_mods::kCameraLensYaw) &&
            std::abs(guest_lens.pitch - std::atan2(4.0f, 10.0f)) < 1e-4f &&
            std::abs(guest_lens.yaw) < 1e-4f,
        "eye-only override derives pitch/yaw against live_target");

  ov.enabled = false;
  const uint32_t r_clear = doax2_mods::RestoreCameraLensOriginals(saved, guest_lens);
  Check(r_clear == (doax2_mods::kCameraLensPitch | doax2_mods::kCameraLensYaw) &&
            doax2_mods::ApplyCameraLensOverride(ov, 11, live_eye, live_target, saved, guest_lens) ==
                0u &&
            std::abs(guest_lens.pitch - kOrigPitch) < 1e-6f &&
            std::abs(guest_lens.yaw - kOrigYaw) < 1e-6f,
        "clear_override restores exact vanilla pitch and yaw");
  Check(doax2_mods::RestoreCameraLensOriginals(saved, guest_lens) == 0u,
        "subsequent inactive frame performs zero pitch/yaw restores");

  ov.enabled = true;
  ov.override_target = true;
  ov.eye = {0.0f, 3.2f, -10.5f};
  ov.target = {0.0f, 1.3f, 1.5f};
  Check(doax2_mods::ApplyCameraLensOverride(ov, 11, live_eye, live_target, saved, guest_lens) !=
            0u,
        "re-apply before fresh game yaw write");
  guest_lens.yaw = 0.75f;
  ov.enabled = false;
  const uint32_t r_fresh = doax2_mods::RestoreCameraLensOriginals(saved, guest_lens);
  Check((r_fresh & doax2_mods::kCameraLensYaw) == 0u &&
            (r_fresh & doax2_mods::kCameraLensPitch) != 0u &&
            std::abs(guest_lens.yaw - 0.75f) < 1e-6f &&
            std::abs(guest_lens.pitch - kOrigPitch) < 1e-6f,
        "fresh game-written yaw preserved while untouched pitch restored");
}

void TestCameraProjectionAndViewport() {
  constexpr float kNear = 0.5f;
  constexpr float kFar = 100.0f;
  constexpr float kAspect = 16.0f / 9.0f;
  std::array<float, 16> vp{};
  vp[0] = 1.0f / kAspect;
  vp[5] = 1.0f;
  vp[10] = kFar / (kFar - kNear);
  vp[11] = 1.0f;
  vp[14] = (-kNear * kFar) / (kFar - kNear);

  float nx = 0.0f;
  float ny = 0.0f;
  float depth = 0.0f;
  Check(doax2_mods::ProjectWorldPoint(vp, 0.0f, 0.0f, 10.0f, nx, ny, depth),
        "center world point projects");
  Check(std::abs(nx - 0.5f) < 1e-4f && std::abs(ny - 0.5f) < 1e-4f &&
            depth > 0.0f && depth < 1.0f,
        "center projects to (0.5, 0.5) with valid D3D depth");

  Check(doax2_mods::ProjectWorldPoint(vp, 5.0f * kAspect, 5.0f, 10.0f, nx, ny, depth),
        "upper-right point projects");
  Check(std::abs(nx - 0.75f) < 1e-4f && std::abs(ny - 0.25f) < 1e-4f,
        "upper-right point maps to (0.75, 0.25)");

  Check(!doax2_mods::ProjectWorldPoint(vp, 0.0f, 0.0f, -5.0f, nx, ny, depth),
        "behind camera point rejected");
  Check(!doax2_mods::ProjectWorldPoint(vp, 0.0f, 0.0f, 0.1f, nx, ny, depth),
        "closer than near plane rejected");
  Check(!doax2_mods::ProjectWorldPoint(vp, 0.0f, 0.0f, 200.0f, nx, ny, depth),
        "beyond far plane rejected");
  Check(!doax2_mods::ProjectWorldPoint(vp, NAN, 0.0f, 10.0f, nx, ny, depth),
        "NaN world coordinate rejected");

  const auto r_native = doax2_mods::ComputeGuestViewportRect(1280.0f, 720.0f, true, kAspect);
  Check(std::abs(r_native.x) < 1e-3f && std::abs(r_native.y) < 1e-3f &&
            std::abs(r_native.width - 1280.0f) < 1e-3f &&
            std::abs(r_native.height - 720.0f) < 1e-3f,
        "16:9 native viewport exact");

  const auto r_ultra = doax2_mods::ComputeGuestViewportRect(2560.0f, 1080.0f, true, kAspect);
  Check(std::abs(r_ultra.x - 320.0f) < 1e-2f && std::abs(r_ultra.y) < 1e-2f &&
            std::abs(r_ultra.width - 1920.0f) < 1e-2f &&
            std::abs(r_ultra.height - 1080.0f) < 1e-2f,
        "21:9 pillarboxed viewport exact");

  const auto r_43 = doax2_mods::ComputeGuestViewportRect(1024.0f, 768.0f, true, kAspect);
  Check(std::abs(r_43.x) < 1e-2f && std::abs(r_43.y - 96.0f) < 1e-2f &&
            std::abs(r_43.width - 1024.0f) < 1e-2f &&
            std::abs(r_43.height - 576.0f) < 1e-2f,
        "4:3 letterboxed viewport exact");

  const auto r_stretch = doax2_mods::ComputeGuestViewportRect(2560.0f, 1080.0f, false, kAspect);
  Check(std::abs(r_stretch.x) < 1e-3f && std::abs(r_stretch.y) < 1e-3f &&
            std::abs(r_stretch.width - 2560.0f) < 1e-3f &&
            std::abs(r_stretch.height - 1080.0f) < 1e-3f,
        "unletterboxed viewport stretches to full surface");
}

void TestLuaHudAndUnload() {
  std::vector<bool> vis_events;
  doax2_mods::PublishHudCommands({});
  doax2_mods::SetHudVisibilityCallback([&vis_events](bool v) { vis_events.push_back(v); });

  doax2_mods::LuaModHost host;
  const std::string hud_script =
      "function on_frame(dt)\n"
      "  local vis, x, y, d = doax2.camera.world_to_screen(0, 0, 10)\n"
      "  assert(vis == false)\n"
      "  assert(doax2.hud.draw_xbox_button(0.5, 0.5, 'Z') == false)\n"
      "  assert(doax2.hud.draw_xbox_button(0.25, 0.5, 'A', { radius = 20, label = 'TAP', chevron = true }) == true)\n"
      "  doax2.hud.clear()\n"
      "  assert(doax2.hud.draw_xbox_button(0.4, 0.5, 'B', { radius = 22, label = 'HOLD', pulse = 0.8, chevron = true }) == true)\n"
      "  assert(doax2.hud.draw_text(0.4, 0.3, 'NEXT', { size = 18, bg_alpha = 0.7 }) == true)\n"
      "  assert(doax2.hud.draw_circle(0.6, 0.5, 12, { filled = false, thickness = 3 }) == true)\n"
      "  assert(doax2.hud.draw_chevron(0.6, 0.6, { size = 10, direction = 'down' }) == true)\n"
      "end\n"
      "function on_unload()\n"
      "  doax2.camera.set_collision_bypass(true)\n"
      "end\n";

  const std::string fault_script =
      "function on_frame(dt)\n"
      "  doax2.hud.draw_xbox_button(0.8, 0.8, 'X')\n"
      "  error('simulated hud script fault')\n"
      "end\n";

  Check(host.LoadScriptFromStringForTest("hud-mod", "hud.lua", hud_script, {}),
        "hud script loaded");
  Check(host.LoadScriptFromStringForTest("fault-hud", "fault.lua", fault_script, {}),
        "faulting hud script loaded");

  std::array<uint8_t, 64> dummy_mem{};
  host.TickFrame(nullptr, dummy_mem.data(), 1u, 1.0f / 60.0f);
  const auto cmds1 = doax2_mods::SnapshotHudCommands();
  Check(cmds1.size() == 4u, "clear + fault rollback leaves exactly 4 healthy commands");
  Check(cmds1[0].kind == doax2_mods::HudCommandKind::kXboxButton &&
            cmds1[0].button == doax2_mods::HudButtonType::kB &&
            cmds1[0].text == "HOLD" && cmds1[0].chevron,
        "xbox button command fields parsed cleanly");
  Check(vis_events.size() == 1u && vis_events[0] == true,
        "hud visibility transitioned false -> true once");

  host.TickFrame(nullptr, dummy_mem.data(), 2u, 1.0f / 60.0f);
  Check(vis_events.size() == 1u,
        "steady non-empty frame triggers zero extra visibility callbacks");

  const std::string cap_script =
      "function on_frame(dt)\n"
      "  local ok_count = 0\n"
      "  for i = 1, 600 do\n"
      "    if doax2.hud.draw_circle(0.5, 0.5, 4) then ok_count = ok_count + 1 end\n"
      "  end\n"
      "  assert(ok_count <= 512)\n"
      "end\n";
  Check(host.LoadScriptFromStringForTest("cap-mod", "cap.lua", cap_script, {}),
        "hud cap script loaded");
  host.TickFrame(nullptr, dummy_mem.data(), 3u, 1.0f / 60.0f);
  Check(doax2_mods::SnapshotHudCommands().size() == doax2_mods::kMaxHudCommandsPerFrame,
        "hud draw list strictly capped at 512 commands");

  doax2_mods::SetCameraCollisionBypass(false);
  host.Clear(nullptr, dummy_mem.data());
  Check(doax2_mods::GetCameraOverrideSnapshot().bypass_collision,
        "on_unload callback invoked during Clear()");
  Check(doax2_mods::SnapshotHudCommands().empty(),
        "Clear() flushes published HUD commands");
  Check(vis_events.size() == 2u && vis_events[1] == false,
        "hud visibility transitioned true -> false on Clear()");

  doax2_mods::SetCameraCollisionBypass(false);
  doax2_mods::SetHudVisibilityCallback({});
}

void WriteBe32Buf(uint8_t* dst, uint32_t v) {
  dst[0] = static_cast<uint8_t>((v >> 24) & 0xFFu);
  dst[1] = static_cast<uint8_t>((v >> 16) & 0xFFu);
  dst[2] = static_cast<uint8_t>((v >> 8) & 0xFFu);
  dst[3] = static_cast<uint8_t>(v & 0xFFu);
}

void WriteLe32Buf(uint8_t* dst, uint32_t v) {
  dst[0] = static_cast<uint8_t>(v & 0xFFu);
  dst[1] = static_cast<uint8_t>((v >> 8) & 0xFFu);
  dst[2] = static_cast<uint8_t>((v >> 16) & 0xFFu);
  dst[3] = static_cast<uint8_t>((v >> 24) & 0xFFu);
}

void TestLuaGirlIconsAndRectHud() {
  doax2_mods::PublishHudCommands({});
  doax2_mods::LuaModHost host;
  const std::string script =
      "function on_frame(dt)\n"
      "  assert(doax2.hud.draw_girl_icon(0.5, 0.5, -1) == false)\n"
      "  assert(doax2.hud.draw_girl_icon(0.5, 0.5, 9) == false)\n"
      "  assert(doax2.hud.draw_girl_icon(0.5, 0.5, 1, { expression = 'angry' }) == false)\n"
      "  assert(doax2.hud.draw_girl_icon(0.5, 0.5, 1, { expression = 3 }) == false)\n"
      "  assert(doax2.hud.draw_rect(0.2, 0.3, 0.0, 0.1) == false)\n"
      "  assert(doax2.hud.draw_rect(0.2, 0.3, 0.1, 2.0) == false)\n"
      "  assert(doax2.hud.draw_girl_icon(0.25, 0.4, 1, {\n"
      "    size = 32, expression = 'happy', alpha = 0.8, align = 'left',\n"
      "    ring_color = 0xFFD54F, ring_thickness = 2.0\n"
      "  }) == true)\n"
      "  assert(doax2.hud.draw_girl_icon(0.5, 0.5, 5, { expression = 2 }) == true)\n"
      "  assert(doax2.hud.draw_rect(0.1, 0.2, 0.3, 0.08, {\n"
      "    color = 0x102030, alpha = 0.75, border_color = 0xFF8000,\n"
      "    border_alpha = 0.9, border_thickness = 2.5, rounding = 8.0, align = 'left'\n"
      "  }) == true)\n"
      "  assert(doax2.hud.draw_rect(0.6, 0.7, 0.2, 0.05) == true)\n"
      "end\n";

  Check(host.LoadScriptFromStringForTest("shop-hud", "shop_hud.lua", script, {}),
        "girl icon + rect script loaded");
  std::array<uint8_t, 64> dummy_mem{};
  host.TickFrame(nullptr, dummy_mem.data(), 1u, 1.0f / 60.0f);
  const auto cmds = doax2_mods::SnapshotHudCommands();
  Check(cmds.size() == 4u, "expected 4 valid girl icon and rect commands");

  Check(cmds[0].kind == doax2_mods::HudCommandKind::kGirlIcon &&
            cmds[0].girl_id == 1u && cmds[0].expression == 1u &&
            cmds[0].align == doax2_mods::HudTextAlign::kLeft &&
            std::abs(cmds[0].radius - 32.0f) < 1e-3f &&
            std::abs(cmds[0].alpha - 0.8f) < 1e-3f &&
            std::abs(cmds[0].border_alpha - 0.95f) < 1e-3f &&
            std::abs(cmds[0].thickness - 2.0f) < 1e-3f &&
            std::abs(cmds[0].border_color[0] - 1.0f) < 0.01f &&
            std::abs(cmds[0].border_color[1] - (213.0f / 255.0f)) < 0.01f &&
            std::abs(cmds[0].border_color[2] - (79.0f / 255.0f)) < 0.01f,
        "draw_girl_icon options and ring defaults parsed accurately");

  Check(cmds[1].kind == doax2_mods::HudCommandKind::kGirlIcon &&
            cmds[1].girl_id == 5u && cmds[1].expression == 2u &&
            cmds[1].align == doax2_mods::HudTextAlign::kCenter &&
            std::abs(cmds[1].radius - 28.0f) < 1e-3f &&
            std::abs(cmds[1].border_alpha - 0.0f) < 1e-3f,
        "draw_girl_icon default size/align/ring_alpha match contract");

  Check(cmds[2].kind == doax2_mods::HudCommandKind::kRect &&
            cmds[2].align == doax2_mods::HudTextAlign::kLeft &&
            std::abs(cmds[2].nw - 0.3f) < 1e-3f &&
            std::abs(cmds[2].nh - 0.08f) < 1e-3f &&
            std::abs(cmds[2].alpha - 0.75f) < 1e-3f &&
            std::abs(cmds[2].border_alpha - 0.9f) < 1e-3f &&
            std::abs(cmds[2].thickness - 2.5f) < 1e-3f &&
            std::abs(cmds[2].rounding - 8.0f) < 1e-3f &&
            std::abs(cmds[2].color[0] - (16.0f / 255.0f)) < 0.01f &&
            std::abs(cmds[2].color[1] - (32.0f / 255.0f)) < 0.01f &&
            std::abs(cmds[2].color[2] - (48.0f / 255.0f)) < 0.01f,
        "draw_rect options parsed accurately");

  Check(cmds[3].kind == doax2_mods::HudCommandKind::kRect &&
            cmds[3].align == doax2_mods::HudTextAlign::kTopLeft &&
            std::abs(cmds[3].alpha - 0.65f) < 1e-3f &&
            std::abs(cmds[3].border_alpha - 0.0f) < 1e-3f &&
            std::abs(cmds[3].rounding - 6.0f) < 1e-3f,
        "draw_rect defaults match contract");

  host.Clear(nullptr, dummy_mem.data());
}

void TestGirlIconXpr2Decoder(const std::filesystem::path& tmp_root) {
  Check(doax2_mods::GetGirlFaceSprFid(0, 0) == 237u, "Tina neutral fid");
  Check(doax2_mods::GetGirlFaceSprFid(1, 1) == 226u, "Kasumi happy fid");
  Check(doax2_mods::GetGirlFaceSprFid(8, 2) == 269u, "Kokoro unhappy fid");
  Check(doax2_mods::GetGirlFaceSprFid(9, 0) == 0xFFFFFFFFu, "invalid girl id rejected");
  Check(doax2_mods::GetGirlFaceSprFid(0, 3) == 0xFFFFFFFFu, "invalid expression rejected");

  std::vector<uint8_t> seen(256u * 256u, 0u);
  for (uint32_t y = 0; y < 256u; ++y) {
    for (uint32_t x = 0; x < 256u; ++x) {
      const uint32_t off = doax2_mods::GetTiledOffset2D_256x32bpp(x, y);
      Check((off & 3u) == 0u && off < 256u * 256u * 4u, "tiled offset in range and aligned");
      const uint32_t idx = off >> 2;
      Check(seen[idx] == 0u, "tiled offset mapping is bijective");
      seen[idx] = 1u;
    }
  }

  std::vector<uint8_t> xpr(0x41000u, 0u);
  std::memcpy(xpr.data(), "XPR2", 4);
  WriteBe32Buf(xpr.data() + 0x04u, 0x0FF4u);
  WriteBe32Buf(xpr.data() + 0x08u, 0x040000u);
  WriteBe32Buf(xpr.data() + 0x0Cu, 1u);
  WriteBe32Buf(xpr.data() + 0x10u, 0x54583244u);
  WriteBe32Buf(xpr.data() + 0x14u, 0x14u);
  WriteBe32Buf(xpr.data() + 0x18u, 0x34u);
  WriteBe32Buf(xpr.data() + 0x3Cu, 0x82000002u);
  WriteBe32Buf(xpr.data() + 0x40u, 0x00000086u);
  WriteBe32Buf(xpr.data() + 0x44u, 0x001FE0FFu);

  uint8_t* payload = xpr.data() + 0x1000u;
  for (uint32_t y = 0; y < 256u; ++y) {
    for (uint32_t x = 0; x < 256u; ++x) {
      const uint32_t off = doax2_mods::GetTiledOffset2D_256x32bpp(x, y);
      if (x >= 100u && x < 160u && y >= 80u && y < 180u) {
        payload[off + 0u] = 200u;
        payload[off + 1u] = 40u;
        payload[off + 2u] = 120u;
        payload[off + 3u] = 220u;
      } else {
        payload[off + 0u] = 0u;
        payload[off + 1u] = 255u;
        payload[off + 2u] = 255u;
        payload[off + 3u] = 255u;
      }
    }
  }

  doax2_mods::DecodedGirlIcon icon;
  Check(doax2_mods::DecodeGirlFaceXpr2(xpr.data(), xpr.size(), icon), "valid XPR2 decoded");
  Check(icon.width == doax2_mods::kGirlIconOutW && icon.height == doax2_mods::kGirlIconOutH,
        "decoded icon dimensions 84x100");
  Check(icon.rgba.size() == size_t(icon.width) * size_t(icon.height) * 4u,
        "decoded rgba buffer size exact");

  for (uint32_t x = 0; x < icon.width; ++x) {
    const size_t top = size_t(x) * 4u;
    const size_t bot = (size_t(icon.height - 1u) * size_t(icon.width) + size_t(x)) * 4u;
    Check(icon.rgba[top + 0u] == 0u && icon.rgba[top + 3u] == 0u,
          "top border transparent black with zero white halo");
    Check(icon.rgba[bot + 0u] == 0u && icon.rgba[bot + 3u] == 0u,
          "bottom border transparent black with zero white halo");
  }
  const size_t mid = (50u * size_t(icon.width) + 42u) * 4u;
  Check(icon.rgba[mid + 0u] == 40u && icon.rgba[mid + 1u] == 120u &&
            icon.rgba[mid + 2u] == 220u && icon.rgba[mid + 3u] == 200u,
        "ARGB -> RGBA swizzle and downsample color accuracy verified");

  const size_t empty_in = (5u * size_t(icon.width) + 5u) * 4u;
  Check(icon.rgba[empty_in + 0u] == 0u && icon.rgba[empty_in + 1u] == 0u &&
            icon.rgba[empty_in + 2u] == 0u && icon.rgba[empty_in + 3u] == 0u,
        "transparent white background zeroed to transparent black");

  std::vector<uint8_t> bad_xpr = xpr;
  bad_xpr[0] = 'X' + 1;
  Check(!doax2_mods::DecodeGirlFaceXpr2(bad_xpr.data(), bad_xpr.size(), icon),
        "bad XPR2 magic rejected");

  const uint32_t afs_count = 270u;
  const uint32_t entry_off = 0x1000u;
  std::vector<uint8_t> fake_afs(entry_off + xpr.size(), 0u);
  std::memcpy(fake_afs.data(), "AFS\0", 4);
  WriteLe32Buf(fake_afs.data() + 4u, afs_count);
  const uint32_t kasumi_happy_fid = doax2_mods::GetGirlFaceSprFid(1u, 1u);
  WriteLe32Buf(fake_afs.data() + 8u + kasumi_happy_fid * 8u, entry_off);
  WriteLe32Buf(fake_afs.data() + 8u + kasumi_happy_fid * 8u + 4u, uint32_t(xpr.size()));
  std::memcpy(fake_afs.data() + entry_off, xpr.data(), xpr.size());

  const auto afs_path = tmp_root / "SPR.AFS";
  {
    std::ofstream out(afs_path, std::ios::binary | std::ios::trunc);
    Check(static_cast<bool>(out), "write fake spr.afs");
    out.write(reinterpret_cast<const char*>(fake_afs.data()), std::streamsize(fake_afs.size()));
  }
  Check(doax2_mods::FindSprAfsPath(tmp_root) == afs_path, "case-insensitive spr.afs discovery");
  doax2_mods::DecodedGirlIcon afs_icon;
  Check(doax2_mods::LoadGirlFaceIconFromSprAfs(afs_path, 1u, 1u, afs_icon),
        "load girl icon from AFS TOC");
  Check(afs_icon.rgba[mid + 0u] == 40u && afs_icon.rgba[mid + 3u] == 200u,
        "AFS loaded icon matches decoded pixels");
}

}

int main() {
  const auto tmp_root =
      std::filesystem::temp_directory_path() /
      ("doax2_mod_runtime_test_" + std::to_string(getpid()));
  std::error_code ec;
  std::filesystem::remove_all(tmp_root, ec);
  std::filesystem::create_directories(tmp_root, ec);

  TestMemoryGuard();
  TestToctouAndTomlParsing(tmp_root);
  TestNativePluginGate(tmp_root);
  TestLuaSandboxAndApi();
  TestCameraLensRestore();
  TestCameraEulerYawAndRestore();
  TestCameraProjectionAndViewport();
  TestLuaHudAndUnload();
  TestLuaGirlIconsAndRectHud();
  TestGirlIconXpr2Decoder(tmp_root);

  std::filesystem::remove_all(tmp_root, ec);
  std::cout << "mod_runtime_test passed\n";
  return 0;
}
