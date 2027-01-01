#include "doax2_mod_lua.h"
#include "doax2_mod_runtime.h"

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <fstream>
#include <memory>
#include <mutex>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>

#if !defined(DOAX2_MOD_STANDALONE_TEST)
#include <SDL3/SDL_keyboard.h>
#include <rex/input/input.h>
#include <rex/input/input_system.h>
#include <rex/logging.h>
#include <rex/runtime.h>
#endif

#if defined(DOAX2_HAS_LUA_MODS)
extern "C" {
#include <lauxlib.h>
#include <lua.h>
#include <lualib.h>
}
#endif

namespace doax2_mods {

#if defined(DOAX2_HAS_LUA_MODS)

namespace {

constexpr size_t kMaxLuaScriptBytes = 256u * 1024u;
constexpr uint32_t kMaxLogMessagesPerSec = 64u;
constexpr size_t kKeyStateCount = 512u;

void LogHostInfo(const std::string& msg) {
#if !defined(DOAX2_MOD_STANDALONE_TEST)
  REXLOG_INFO("{}", msg);
#else
  (void)msg;
#endif
}

void LogHostError(const std::string& msg) {
#if !defined(DOAX2_MOD_STANDALONE_TEST)
  REXLOG_ERROR("{}", msg);
#else
  (void)msg;
#endif
}

#if !defined(DOAX2_MOD_STANDALONE_TEST)
float NormalizeStickAxis(int16_t raw) {
  if (raw < 0) {
    return std::max(-1.0f, float(raw) / 32768.0f);
  }
  return std::min(1.0f, float(raw) / 32767.0f);
}
#endif

bool ReadVec3Table(lua_State* L, int idx, std::array<float, 3>& out) {
  if (!lua_istable(L, idx)) return false;
  std::array<float, 3> tmp{};
  for (int i = 1; i <= 3; ++i) {
    lua_rawgeti(L, idx, i);
    if (!lua_isnumber(L, -1)) {
      lua_pop(L, 1);
      return false;
    }
    const float v = float(lua_tonumber(L, -1));
    lua_pop(L, 1);
    if (!std::isfinite(v)) return false;
    tmp[size_t(i - 1)] = v;
  }
  out = tmp;
  return true;
}

void PushVec3Table(lua_State* L, const std::array<float, 3>& v) {
  lua_createtable(L, 3, 0);
  for (int i = 0; i < 3; ++i) {
    lua_pushnumber(L, double(v[size_t(i)]));
    lua_rawseti(L, -2, i + 1);
  }
}

void PushCameraStateTable(lua_State* L, const CameraLiveState& st) {
  lua_createtable(L, 0, 11);
  lua_pushboolean(L, st.active ? 1 : 0);
  lua_setfield(L, -2, "active");
  lua_pushinteger(L, lua_Integer(st.cam_obj));
  lua_setfield(L, -2, "cam_obj");
  lua_pushinteger(L, lua_Integer(st.cam_index));
  lua_setfield(L, -2, "cam_index");
  lua_pushinteger(L, lua_Integer(st.cam_mode));
  lua_setfield(L, -2, "cam_mode");
  lua_pushinteger(L, lua_Integer(st.screen_id));
  lua_setfield(L, -2, "screen_id");
  PushVec3Table(L, st.eye);
  lua_setfield(L, -2, "eye");
  PushVec3Table(L, st.target);
  lua_setfield(L, -2, "target");
  lua_pushnumber(L, double(st.fov));
  lua_setfield(L, -2, "fov");
  lua_pushnumber(L, double(st.roll));
  lua_setfield(L, -2, "roll");
  lua_pushnumber(L, double(st.near_clip));
  lua_setfield(L, -2, "near_clip");
  lua_pushnumber(L, double(st.far_clip));
  lua_setfield(L, -2, "far_clip");
}

}

struct LuaModHost::Impl {
  struct PadSnapshot {
    bool valid = false;
    uint16_t buttons = 0;
    float lx = 0.0f;
    float ly = 0.0f;
    float rx = 0.0f;
    float ry = 0.0f;
    float lt = 0.0f;
    float rt = 0.0f;
  };

  struct CallContext {
    rex::memory::Memory* memory = nullptr;
    uint8_t* base = nullptr;
    uint64_t frame_count = 0;
    std::array<bool, kKeyStateCount> keys_now{};
    std::array<bool, kKeyStateCount> keys_prev{};
    std::array<PadSnapshot, 4> pads{};
  };

  struct ScriptInstance {
    std::string mod_id;
    std::string script_name;
    lua_State* L = nullptr;
    size_t allocated_bytes = 0;
    size_t max_memory_bytes = LuaModHost::kMaxScriptMemoryBytes;
    bool faulted = false;
    std::string last_error;
    std::unordered_map<std::string, ModOptionValue> options;
    std::chrono::steady_clock::time_point log_window_start = std::chrono::steady_clock::now();
    uint32_t log_window_count = 0;
    Impl* host = nullptr;
  };

  std::mutex mutex;
  std::vector<std::unique_ptr<ScriptInstance>> scripts;
  std::vector<LuaUiControl> controls;
  std::unordered_map<std::string, size_t> control_index;
  std::vector<HudCommand> staging_hud_commands;
  size_t current_script_hud_start = 0;
  CallContext call_ctx;

  LuaUiControl& FindOrCreateControl(const std::string& mod_id, const std::string& key,
                                    LuaUiControl::Kind kind, const std::string& label,
                                    bool& created) {
    const std::string composite = mod_id + ":" + key;
    auto it = control_index.find(composite);
    if (it != control_index.end()) {
      created = false;
      LuaUiControl& existing = controls[it->second];
      existing.label = label;
      return existing;
    }
    created = true;
    LuaUiControl ctrl;
    ctrl.kind = kind;
    ctrl.mod_id = mod_id;
    ctrl.key = key;
    ctrl.label = label;
    control_index[composite] = controls.size();
    controls.push_back(std::move(ctrl));
    return controls.back();
  }

  static void* SandboxLuaAlloc(void* ud, void* ptr, size_t osize, size_t nsize) {
    auto* inst = static_cast<ScriptInstance*>(ud);
    const size_t old_size = ptr ? osize : 0u;
    if (nsize == 0u) {
      if (ptr) {
        inst->allocated_bytes =
            inst->allocated_bytes >= old_size ? inst->allocated_bytes - old_size : 0u;
        std::free(ptr);
      }
      return nullptr;
    }
    if (nsize > old_size) {
      const size_t delta = nsize - old_size;
      if (delta > inst->max_memory_bytes || inst->allocated_bytes + delta > inst->max_memory_bytes) {
        return nullptr;
      }
    }
    void* next = std::realloc(ptr, nsize);
    if (!next) {
      return nullptr;
    }
    if (nsize >= old_size) {
      inst->allocated_bytes += (nsize - old_size);
    } else {
      const size_t shrink = old_size - nsize;
      inst->allocated_bytes = inst->allocated_bytes >= shrink ? inst->allocated_bytes - shrink : 0u;
    }
    return next;
  }

  static void BudgetCountHook(lua_State* L, lua_Debug*) {
    luaL_error(L, "instruction budget exceeded");
  }

  static ScriptInstance* GetInstance(lua_State* L) {
    void* ud = nullptr;
    lua_getallocf(L, &ud);
    return static_cast<ScriptInstance*>(ud);
  }

  static CallContext* GetActiveCallCtx(lua_State* L) {
    auto* inst = GetInstance(L);
    if (!inst || !inst->host || !inst->host->call_ctx.base) return nullptr;
    return &inst->host->call_ctx;
  }

  static const ModOptionValue* FindOption(lua_State* L, const char* key, size_t klen) {
    auto* inst = GetInstance(L);
    if (!inst) return nullptr;
    auto it = inst->options.find(std::string(key, klen));
    return it == inst->options.end() ? nullptr : &it->second;
  }

  static void SampleHostInput(CallContext& call) {
    call.keys_prev = call.keys_now;
    call.keys_now.fill(false);
    for (auto& pad : call.pads) {
      pad = {};
    }
#if !defined(DOAX2_MOD_STANDALONE_TEST)
    if (SDL_GetKeyboardFocus() != nullptr) {
      int numkeys = 0;
      const bool* keys = SDL_GetKeyboardState(&numkeys);
      if (keys && numkeys > 0) {
        const size_t count = std::min(kKeyStateCount, size_t(numkeys));
        for (size_t i = 0; i < count; ++i) {
          call.keys_now[i] = keys[i];
        }
      }
    }
    if (rex::Runtime* runtime = rex::Runtime::instance()) {
      if (auto* input = dynamic_cast<rex::input::InputSystem*>(runtime->input_system())) {
        for (uint32_t user = 0; user < 4; ++user) {
          rex::input::X_INPUT_STATE state{};
          if (input->GetState(user, &state) == 0) {
            auto& pad = call.pads[user];
            pad.valid = true;
            pad.buttons = uint16_t(state.gamepad.buttons);
            pad.lx = NormalizeStickAxis(int16_t(state.gamepad.thumb_lx));
            pad.ly = NormalizeStickAxis(int16_t(state.gamepad.thumb_ly));
            pad.rx = NormalizeStickAxis(int16_t(state.gamepad.thumb_rx));
            pad.ry = NormalizeStickAxis(int16_t(state.gamepad.thumb_ry));
            pad.lt = float(state.gamepad.left_trigger) / 255.0f;
            pad.rt = float(state.gamepad.right_trigger) / 255.0f;
          }
        }
      }
    }
#endif
  }

  static int LuaCameraGetActive(lua_State* L) {
    PushCameraStateTable(L, GetCameraLiveSnapshot());
    return 1;
  }

  static int LuaCameraSetOverride(lua_State* L) {
    luaL_checktype(L, 1, LUA_TTABLE);
    CameraOverrideState st = GetCameraOverrideSnapshot();
    st.enabled = true;

    lua_getfield(L, 1, "eye");
    if (!lua_isnil(L, -1)) {
      std::array<float, 3> eye{};
      if (ReadVec3Table(L, -1, eye)) {
        st.eye = eye;
        st.override_eye = true;
      }
    }
    lua_pop(L, 1);

    lua_getfield(L, 1, "target");
    if (!lua_isnil(L, -1)) {
      std::array<float, 3> tgt{};
      if (ReadVec3Table(L, -1, tgt)) {
        st.target = tgt;
        st.override_target = true;
      }
    }
    lua_pop(L, 1);

    lua_getfield(L, 1, "fov");
    if (lua_isnumber(L, -1)) {
      const float fov = float(lua_tonumber(L, -1));
      if (std::isfinite(fov) && fov > 0.05f && fov < 3.05f) {
        st.fov = fov;
        st.override_fov = true;
      }
    }
    lua_pop(L, 1);

    lua_getfield(L, 1, "roll");
    if (lua_isnumber(L, -1)) {
      const float roll = float(lua_tonumber(L, -1));
      if (std::isfinite(roll)) {
        st.roll = roll;
        st.override_roll = true;
      }
    }
    lua_pop(L, 1);

    lua_getfield(L, 1, "near_clip");
    if (lua_isnumber(L, -1)) {
      const float near_c = float(lua_tonumber(L, -1));
      if (std::isfinite(near_c) && near_c > 0.001f) {
        st.near_clip = near_c;
        st.override_clip = true;
      }
    }
    lua_pop(L, 1);

    lua_getfield(L, 1, "far_clip");
    if (lua_isnumber(L, -1)) {
      const float far_c = float(lua_tonumber(L, -1));
      if (std::isfinite(far_c) && far_c > st.near_clip) {
        st.far_clip = far_c;
        st.override_clip = true;
      }
    }
    lua_pop(L, 1);

    lua_getfield(L, 1, "bypass_collision");
    if (lua_isboolean(L, -1)) {
      st.bypass_collision = lua_toboolean(L, -1) != 0;
    }
    lua_pop(L, 1);

    lua_getfield(L, 1, "suppress_input");
    if (lua_isboolean(L, -1)) {
      st.suppress_guest_input = lua_toboolean(L, -1) != 0;
    }
    lua_pop(L, 1);

    SetCameraOverrideSnapshot(st);
    return 0;
  }

  static int LuaCameraClearOverride(lua_State*) {
    ClearCameraOverride();
    return 0;
  }

  static int LuaCameraSetCollisionBypass(lua_State* L) {
    SetCameraCollisionBypass(lua_toboolean(L, 1) != 0);
    return 0;
  }

  static int LuaCameraSetInputSuppress(lua_State* L) {
    SetCameraInputSuppress(lua_toboolean(L, 1) != 0);
    return 0;
  }

  static int LuaCameraListBookmarks(lua_State* L) {
    const auto bms = ListCameraBookmarks();
    lua_createtable(L, int(bms.size()), 0);
    for (size_t i = 0; i < bms.size(); ++i) {
      const auto& bm = bms[i];
      lua_createtable(L, 0, 8);
      lua_pushlstring(L, bm.name.data(), bm.name.size());
      lua_setfield(L, -2, "name");
      lua_pushinteger(L, lua_Integer(bm.screen_id));
      lua_setfield(L, -2, "screen_id");
      PushVec3Table(L, bm.eye);
      lua_setfield(L, -2, "eye");
      PushVec3Table(L, bm.target);
      lua_setfield(L, -2, "target");
      lua_pushnumber(L, double(bm.fov));
      lua_setfield(L, -2, "fov");
      lua_pushnumber(L, double(bm.roll));
      lua_setfield(L, -2, "roll");
      lua_pushnumber(L, double(bm.near_clip));
      lua_setfield(L, -2, "near_clip");
      lua_pushnumber(L, double(bm.far_clip));
      lua_setfield(L, -2, "far_clip");
      lua_rawseti(L, -2, lua_Integer(i + 1));
    }
    return 1;
  }

  static int LuaCameraApplyBookmark(lua_State* L) {
    size_t len = 0;
    const char* name = luaL_checklstring(L, 1, &len);
    lua_pushboolean(L, ApplyCameraBookmark(std::string_view(name, len)) ? 1 : 0);
    return 1;
  }

  static int LuaCameraSaveBookmark(lua_State* L) {
    size_t len = 0;
    const char* name = luaL_checklstring(L, 1, &len);
    lua_pushboolean(L, SaveCameraBookmark(std::string_view(name, len)) ? 1 : 0);
    return 1;
  }

  static int LuaCameraWorldToScreen(lua_State* L) {
    const float x = float(luaL_checknumber(L, 1));
    const float y = float(luaL_checknumber(L, 2));
    const float z = float(luaL_checknumber(L, 3));
    float nx = 0.0f;
    float ny = 0.0f;
    float depth = 0.0f;
    const bool visible = WorldToScreen(x, y, z, nx, ny, depth);
    lua_pushboolean(L, visible ? 1 : 0);
    lua_pushnumber(L, visible ? double(nx) : 0.0);
    lua_pushnumber(L, visible ? double(ny) : 0.0);
    lua_pushnumber(L, visible ? double(depth) : 0.0);
    return 4;
  }

  static int LuaGameGetScreenId(lua_State* L) {
    auto* inst = GetInstance(L);
    uint8_t val = 0;
    if (inst && inst->host && inst->host->call_ctx.base &&
        ReadGuestU8Checked(inst->host->call_ctx.memory, inst->host->call_ctx.base,
                           kGuestScreenIdAddr, val)) {
      lua_pushinteger(L, lua_Integer(int8_t(val)));
      return 1;
    }
    lua_pushinteger(L, lua_Integer(GetLastScreenId()));
    return 1;
  }

  static int LuaGameGetFrameCount(lua_State* L) {
    auto* inst = GetInstance(L);
    const uint64_t fc =
        (inst && inst->host) ? inst->host->call_ctx.frame_count : GetLastFrameCount();
    lua_pushinteger(L, lua_Integer(fc));
    return 1;
  }

  static int LuaGameGetSpeedModifier(lua_State* L) {
    auto* inst = GetInstance(L);
    float val = 1.0f;
    if (inst && inst->host && inst->host->call_ctx.base &&
        ReadGuestF32Checked(inst->host->call_ctx.memory, inst->host->call_ctx.base,
                            kGuestSpeedModifierAddr, val)) {
      lua_pushnumber(L, double(val));
      return 1;
    }
    bool enabled = false;
    float ov = 1.0f;
    GetSpeedModifierOverride(enabled, ov);
    lua_pushnumber(L, double(enabled ? ov : 1.0f));
    return 1;
  }

  static int LuaGameSetSpeedModifier(lua_State* L) {
    const float raw = float(luaL_checknumber(L, 1));
    if (!std::isfinite(raw)) {
      lua_pushboolean(L, 0);
      return 1;
    }
    const float clamped = std::clamp(raw, 0.0f, 4.0f);
    SetSpeedModifierOverride(true, clamped);
    auto* inst = GetInstance(L);
    if (inst && inst->host && inst->host->call_ctx.base) {
      WriteGuestF32Checked(inst->host->call_ctx.memory, inst->host->call_ctx.base,
                           kGuestSpeedModifierAddr, clamped);
    }
    lua_pushboolean(L, 1);
    return 1;
  }

  static int LuaGameGetMoney(lua_State* L) {
    const lua_Integer idx = luaL_checkinteger(L, 1);
    if (idx < 0 || idx >= 9) {
      lua_pushnil(L);
      return 1;
    }
    auto* inst = GetInstance(L);
    uint32_t money = 0;
    if (inst && inst->host && inst->host->call_ctx.base &&
        ReadGuestU32Checked(inst->host->call_ctx.memory, inst->host->call_ctx.base,
                            kGuestMoneyArrayAddr + uint32_t(idx) * 4u, money)) {
      lua_pushinteger(L, lua_Integer(money));
      return 1;
    }
    lua_pushnil(L);
    return 1;
  }

  static int LuaMemoryReadU8(lua_State* L) {
    const uint32_t addr = uint32_t(luaL_checkinteger(L, 1));
    auto* ctx = GetActiveCallCtx(L);
    uint8_t out = 0;
    if (!ctx || !ReadGuestU8Checked(ctx->memory, ctx->base, addr, out)) {
      lua_pushnil(L);
      return 1;
    }
    lua_pushinteger(L, lua_Integer(out));
    return 1;
  }

  static int LuaMemoryReadU16(lua_State* L) {
    const uint32_t addr = uint32_t(luaL_checkinteger(L, 1));
    auto* ctx = GetActiveCallCtx(L);
    uint16_t out = 0;
    if (!ctx || !ReadGuestU16Checked(ctx->memory, ctx->base, addr, out)) {
      lua_pushnil(L);
      return 1;
    }
    lua_pushinteger(L, lua_Integer(out));
    return 1;
  }

  static int LuaMemoryReadU32(lua_State* L) {
    const uint32_t addr = uint32_t(luaL_checkinteger(L, 1));
    auto* ctx = GetActiveCallCtx(L);
    uint32_t out = 0;
    if (!ctx || !ReadGuestU32Checked(ctx->memory, ctx->base, addr, out)) {
      lua_pushnil(L);
      return 1;
    }
    lua_pushinteger(L, lua_Integer(out));
    return 1;
  }

  static int LuaMemoryReadF32(lua_State* L) {
    const uint32_t addr = uint32_t(luaL_checkinteger(L, 1));
    auto* ctx = GetActiveCallCtx(L);
    float out = 0.0f;
    if (!ctx || !ReadGuestF32Checked(ctx->memory, ctx->base, addr, out)) {
      lua_pushnil(L);
      return 1;
    }
    lua_pushnumber(L, double(out));
    return 1;
  }

  static int LuaMemoryWriteU8(lua_State* L) {
    const uint32_t addr = uint32_t(luaL_checkinteger(L, 1));
    const uint8_t val = uint8_t(luaL_checkinteger(L, 2));
    auto* ctx = GetActiveCallCtx(L);
    const bool ok = ctx && WriteGuestU8Checked(ctx->memory, ctx->base, addr, val);
    lua_pushboolean(L, ok ? 1 : 0);
    return 1;
  }

  static int LuaMemoryWriteU16(lua_State* L) {
    const uint32_t addr = uint32_t(luaL_checkinteger(L, 1));
    const uint16_t val = uint16_t(luaL_checkinteger(L, 2));
    auto* ctx = GetActiveCallCtx(L);
    const bool ok = ctx && WriteGuestU16Checked(ctx->memory, ctx->base, addr, val);
    lua_pushboolean(L, ok ? 1 : 0);
    return 1;
  }

  static int LuaMemoryWriteU32(lua_State* L) {
    const uint32_t addr = uint32_t(luaL_checkinteger(L, 1));
    const uint32_t val = uint32_t(luaL_checkinteger(L, 2));
    auto* ctx = GetActiveCallCtx(L);
    const bool ok = ctx && WriteGuestU32Checked(ctx->memory, ctx->base, addr, val);
    lua_pushboolean(L, ok ? 1 : 0);
    return 1;
  }

  static int LuaMemoryWriteF32(lua_State* L) {
    const uint32_t addr = uint32_t(luaL_checkinteger(L, 1));
    const float val = float(luaL_checknumber(L, 2));
    if (!std::isfinite(val)) {
      lua_pushboolean(L, 0);
      return 1;
    }
    auto* ctx = GetActiveCallCtx(L);
    const bool ok = ctx && WriteGuestF32Checked(ctx->memory, ctx->base, addr, val);
    lua_pushboolean(L, ok ? 1 : 0);
    return 1;
  }

  static int LuaInputIsKeyDown(lua_State* L) {
    const lua_Integer scancode = luaL_checkinteger(L, 1);
    auto* inst = GetInstance(L);
    bool down = false;
    if (inst && inst->host && scancode >= 0 && size_t(scancode) < kKeyStateCount) {
      down = inst->host->call_ctx.keys_now[size_t(scancode)];
    }
    lua_pushboolean(L, down ? 1 : 0);
    return 1;
  }

  static int LuaInputWasKeyPressed(lua_State* L) {
    const lua_Integer scancode = luaL_checkinteger(L, 1);
    auto* inst = GetInstance(L);
    bool pressed = false;
    if (inst && inst->host && scancode >= 0 && size_t(scancode) < kKeyStateCount) {
      const size_t idx = size_t(scancode);
      pressed = inst->host->call_ctx.keys_now[idx] && !inst->host->call_ctx.keys_prev[idx];
    }
    lua_pushboolean(L, pressed ? 1 : 0);
    return 1;
  }

  static int LuaInputGetPadButtons(lua_State* L) {
    const lua_Integer port = luaL_optinteger(L, 1, 0);
    auto* inst = GetInstance(L);
    uint16_t buttons = 0;
    if (inst && inst->host && port >= 0 && port < 4 &&
        inst->host->call_ctx.pads[size_t(port)].valid) {
      buttons = inst->host->call_ctx.pads[size_t(port)].buttons;
    }
    lua_pushinteger(L, lua_Integer(buttons));
    return 1;
  }

  static int LuaInputGetPadSticks(lua_State* L) {
    const lua_Integer port = luaL_optinteger(L, 1, 0);
    auto* inst = GetInstance(L);
    float lx = 0.0f, ly = 0.0f, rx = 0.0f, ry = 0.0f;
    if (inst && inst->host && port >= 0 && port < 4 &&
        inst->host->call_ctx.pads[size_t(port)].valid) {
      const auto& p = inst->host->call_ctx.pads[size_t(port)];
      lx = p.lx;
      ly = p.ly;
      rx = p.rx;
      ry = p.ry;
    }
    lua_pushnumber(L, double(lx));
    lua_pushnumber(L, double(ly));
    lua_pushnumber(L, double(rx));
    lua_pushnumber(L, double(ry));
    return 4;
  }

  static int LuaInputGamepad(lua_State* L) {
    const lua_Integer port = luaL_optinteger(L, 1, 0);
    auto* inst = GetInstance(L);
    PadSnapshot pad{};
    if (inst && inst->host && port >= 0 && port < 4) {
      pad = inst->host->call_ctx.pads[size_t(port)];
    }
    lua_createtable(L, 0, 7);
    lua_pushinteger(L, lua_Integer(pad.buttons));
    lua_setfield(L, -2, "buttons");
    lua_pushnumber(L, double(pad.lx));
    lua_setfield(L, -2, "lx");
    lua_pushnumber(L, double(pad.ly));
    lua_setfield(L, -2, "ly");
    lua_pushnumber(L, double(pad.rx));
    lua_setfield(L, -2, "rx");
    lua_pushnumber(L, double(pad.ry));
    lua_setfield(L, -2, "ry");
    lua_pushnumber(L, double(pad.lt));
    lua_setfield(L, -2, "lt");
    lua_pushnumber(L, double(pad.rt));
    lua_setfield(L, -2, "rt");
    return 1;
  }

  static int LuaPhotoCaptureHires(lua_State* L) {
    size_t len = 0;
    const char* tag = luaL_optlstring(L, 1, "studio", &len);
    RequestStudioPhotoCapture(std::string_view(tag, len));
    return 0;
  }

  static int LuaOptionsGetString(lua_State* L) {
    size_t klen = 0;
    const char* key = luaL_checklstring(L, 1, &klen);
    size_t dlen = 0;
    const char* def = luaL_optlstring(L, 2, "", &dlen);
    const ModOptionValue* v = FindOption(L, key, klen);
    if (!v) {
      lua_pushlstring(L, def, dlen);
      return 1;
    }
    if (v->kind == ModOptionValue::Kind::kString) {
      lua_pushlstring(L, v->string_val.data(), v->string_val.size());
      return 1;
    }
    if (v->kind == ModOptionValue::Kind::kBool) {
      lua_pushstring(L, v->bool_val ? "true" : "false");
      return 1;
    }
    if (v->kind == ModOptionValue::Kind::kInt) {
      const std::string s = std::to_string(v->int_val);
      lua_pushlstring(L, s.data(), s.size());
      return 1;
    }
    if (v->kind == ModOptionValue::Kind::kFloat) {
      const std::string s = std::to_string(v->float_val);
      lua_pushlstring(L, s.data(), s.size());
      return 1;
    }
    lua_pushlstring(L, def, dlen);
    return 1;
  }

  static int LuaOptionsGetInt(lua_State* L) {
    size_t klen = 0;
    const char* key = luaL_checklstring(L, 1, &klen);
    const lua_Integer def = luaL_optinteger(L, 2, 0);
    const ModOptionValue* v = FindOption(L, key, klen);
    if (!v) {
      lua_pushinteger(L, def);
      return 1;
    }
    if (v->kind == ModOptionValue::Kind::kInt) {
      lua_pushinteger(L, lua_Integer(v->int_val));
      return 1;
    }
    if (v->kind == ModOptionValue::Kind::kFloat) {
      lua_pushinteger(L, lua_Integer(v->float_val));
      return 1;
    }
    if (v->kind == ModOptionValue::Kind::kBool) {
      lua_pushinteger(L, v->bool_val ? 1 : 0);
      return 1;
    }
    if (v->kind == ModOptionValue::Kind::kString) {
      try {
        lua_pushinteger(L, lua_Integer(std::stoll(v->string_val)));
        return 1;
      } catch (...) {
      }
    }
    lua_pushinteger(L, def);
    return 1;
  }

  static int LuaOptionsGetFloat(lua_State* L) {
    size_t klen = 0;
    const char* key = luaL_checklstring(L, 1, &klen);
    const lua_Number def = luaL_optnumber(L, 2, 0.0);
    const ModOptionValue* v = FindOption(L, key, klen);
    if (!v) {
      lua_pushnumber(L, def);
      return 1;
    }
    if (v->kind == ModOptionValue::Kind::kFloat) {
      lua_pushnumber(L, lua_Number(v->float_val));
      return 1;
    }
    if (v->kind == ModOptionValue::Kind::kInt) {
      lua_pushnumber(L, lua_Number(v->int_val));
      return 1;
    }
    if (v->kind == ModOptionValue::Kind::kString) {
      try {
        lua_pushnumber(L, lua_Number(std::stod(v->string_val)));
        return 1;
      } catch (...) {
      }
    }
    lua_pushnumber(L, def);
    return 1;
  }

  static int LuaOptionsGetBool(lua_State* L) {
    size_t klen = 0;
    const char* key = luaL_checklstring(L, 1, &klen);
    const bool def = lua_toboolean(L, 2) != 0;
    const ModOptionValue* v = FindOption(L, key, klen);
    if (!v) {
      lua_pushboolean(L, def ? 1 : 0);
      return 1;
    }
    if (v->kind == ModOptionValue::Kind::kBool) {
      lua_pushboolean(L, v->bool_val ? 1 : 0);
      return 1;
    }
    if (v->kind == ModOptionValue::Kind::kInt) {
      lua_pushboolean(L, v->int_val != 0 ? 1 : 0);
      return 1;
    }
    if (v->kind == ModOptionValue::Kind::kString) {
      lua_pushboolean(L, (v->string_val == "true" || v->string_val == "1") ? 1 : 0);
      return 1;
    }
    lua_pushboolean(L, def ? 1 : 0);
    return 1;
  }

  static int LuaUiCheckbox(lua_State* L) {
    const char* key = luaL_checkstring(L, 1);
    const char* label = luaL_checkstring(L, 2);
    const bool def = lua_toboolean(L, 3) != 0;
    auto* inst = GetInstance(L);
    if (!inst || !inst->host) {
      lua_pushboolean(L, def ? 1 : 0);
      return 1;
    }
    std::lock_guard lock(inst->host->mutex);
    bool created = false;
    LuaUiControl& ctrl = inst->host->FindOrCreateControl(
        inst->mod_id, key, LuaUiControl::Kind::kCheckbox, label, created);
    if (created) {
      ctrl.bool_val = def;
    }
    lua_pushboolean(L, ctrl.bool_val ? 1 : 0);
    return 1;
  }

  static int LuaUiSliderFloat(lua_State* L) {
    const char* key = luaL_checkstring(L, 1);
    const char* label = luaL_checkstring(L, 2);
    const float min_v = float(luaL_checknumber(L, 3));
    const float max_v = float(luaL_checknumber(L, 4));
    const float def = float(luaL_checknumber(L, 5));
    auto* inst = GetInstance(L);
    if (!inst || !inst->host) {
      lua_pushnumber(L, double(def));
      return 1;
    }
    std::lock_guard lock(inst->host->mutex);
    bool created = false;
    LuaUiControl& ctrl = inst->host->FindOrCreateControl(
        inst->mod_id, key, LuaUiControl::Kind::kFloatSlider, label, created);
    ctrl.min_val = min_v;
    ctrl.max_val = max_v;
    if (created) {
      ctrl.float_val = std::clamp(def, min_v, max_v);
    }
    lua_pushnumber(L, double(ctrl.float_val));
    return 1;
  }

  static int LuaUiSliderInt(lua_State* L) {
    const char* key = luaL_checkstring(L, 1);
    const char* label = luaL_checkstring(L, 2);
    const int32_t min_v = int32_t(luaL_checkinteger(L, 3));
    const int32_t max_v = int32_t(luaL_checkinteger(L, 4));
    const int32_t def = int32_t(luaL_checkinteger(L, 5));
    auto* inst = GetInstance(L);
    if (!inst || !inst->host) {
      lua_pushinteger(L, lua_Integer(def));
      return 1;
    }
    std::lock_guard lock(inst->host->mutex);
    bool created = false;
    LuaUiControl& ctrl = inst->host->FindOrCreateControl(
        inst->mod_id, key, LuaUiControl::Kind::kIntSlider, label, created);
    ctrl.min_int = min_v;
    ctrl.max_int = max_v;
    if (created) {
      ctrl.int_val = std::clamp(def, min_v, max_v);
    }
    lua_pushinteger(L, lua_Integer(ctrl.int_val));
    return 1;
  }

  static int LuaUiCombo(lua_State* L) {
    const char* key = luaL_checkstring(L, 1);
    const char* label = luaL_checkstring(L, 2);
    luaL_checktype(L, 3, LUA_TTABLE);
    const int32_t def = int32_t(luaL_optinteger(L, 4, 1));
    std::vector<std::string> items;
    const lua_Integer n = luaL_len(L, 3);
    const lua_Integer capped = std::min<lua_Integer>(n, 64);
    for (lua_Integer i = 1; i <= capped; ++i) {
      lua_rawgeti(L, 3, i);
      if (lua_isstring(L, -1)) {
        size_t slen = 0;
        const char* s = lua_tolstring(L, -1, &slen);
        items.emplace_back(s, slen);
      }
      lua_pop(L, 1);
    }
    auto* inst = GetInstance(L);
    if (!inst || !inst->host || items.empty()) {
      lua_pushinteger(L, lua_Integer(def));
      return 1;
    }
    std::lock_guard lock(inst->host->mutex);
    bool created = false;
    LuaUiControl& ctrl = inst->host->FindOrCreateControl(
        inst->mod_id, key, LuaUiControl::Kind::kCombo, label, created);
    ctrl.combo_items = std::move(items);
    const int32_t max_idx = int32_t(ctrl.combo_items.size());
    ctrl.int_val = std::clamp(created ? def : ctrl.int_val, 1, max_idx);
    lua_pushinteger(L, lua_Integer(ctrl.int_val));
    return 1;
  }

  static int LuaUiButton(lua_State* L) {
    const char* key = luaL_checkstring(L, 1);
    const char* label = luaL_checkstring(L, 2);
    auto* inst = GetInstance(L);
    if (!inst || !inst->host) {
      lua_pushboolean(L, 0);
      return 1;
    }
    std::lock_guard lock(inst->host->mutex);
    bool created = false;
    LuaUiControl& ctrl = inst->host->FindOrCreateControl(
        inst->mod_id, key, LuaUiControl::Kind::kButton, label, created);
    const bool clicked = ctrl.button_clicked;
    ctrl.button_clicked = false;
    lua_pushboolean(L, clicked ? 1 : 0);
    return 1;
  }

  static int LuaUiText(lua_State* L) {
    const char* key = luaL_checkstring(L, 1);
    size_t len = 0;
    const char* txt = luaL_checklstring(L, 2, &len);
    auto* inst = GetInstance(L);
    if (!inst || !inst->host) {
      return 0;
    }
    std::lock_guard lock(inst->host->mutex);
    bool created = false;
    LuaUiControl& ctrl = inst->host->FindOrCreateControl(
        inst->mod_id, key, LuaUiControl::Kind::kText, key, created);
    ctrl.text_val.assign(txt, std::min<size_t>(len, 512u));
    return 0;
  }

  static bool ParseHudColor(lua_State* L, int idx, std::array<float, 4>& out) {
    if (lua_type(L, idx) == LUA_TNUMBER) {
      int isint = 0;
      const lua_Integer raw = lua_tointegerx(L, idx, &isint);
      uint32_t rgb = 0u;
      if (isint) {
        rgb = static_cast<uint32_t>(raw) & 0xFFFFFFu;
      } else {
        const double dv = lua_tonumber(L, idx);
        if (!std::isfinite(dv)) return false;
        rgb = static_cast<uint32_t>(static_cast<int64_t>(dv)) & 0xFFFFFFu;
      }
      out[0] = float((rgb >> 16) & 0xFFu) / 255.0f;
      out[1] = float((rgb >> 8) & 0xFFu) / 255.0f;
      out[2] = float(rgb & 0xFFu) / 255.0f;
      out[3] = 1.0f;
      return true;
    }
    if (!lua_istable(L, idx)) return false;
    std::array<float, 4> tmp = out;
    for (int i = 1; i <= 4; ++i) {
      lua_rawgeti(L, idx, i);
      if (lua_isnumber(L, -1)) {
        const float v = float(lua_tonumber(L, -1));
        if (std::isfinite(v)) {
          tmp[size_t(i - 1)] = std::clamp(v, 0.0f, 1.0f);
        }
      } else if (i <= 3) {
        lua_pop(L, 1);
        return false;
      }
      lua_pop(L, 1);
    }
    out = tmp;
    return true;
  }

  static bool ParseGirlExpression(lua_State* L, int idx, uint8_t& out) {
    if (lua_isnil(L, idx)) {
      return true;
    }
    if (lua_type(L, idx) == LUA_TNUMBER) {
      int isint = 0;
      const lua_Integer v = lua_tointegerx(L, idx, &isint);
      if (!isint || v < 0 || v > 2) return false;
      out = static_cast<uint8_t>(v);
      return true;
    }
    if (lua_type(L, idx) == LUA_TSTRING) {
      size_t len = 0;
      const char* s = lua_tolstring(L, idx, &len);
      if (!s) return false;
      std::string low;
      low.reserve(len);
      for (size_t i = 0; i < len; ++i) {
        const unsigned char c = static_cast<unsigned char>(s[i]);
        low.push_back(static_cast<char>((c >= 'A' && c <= 'Z') ? (c - 'A' + 'a') : c));
      }
      if (low == "neutral") { out = 0u; return true; }
      if (low == "happy") { out = 1u; return true; }
      if (low == "unhappy") { out = 2u; return true; }
      return false;
    }
    return false;
  }

  static bool ParseHudButtonName(std::string_view name, HudButtonType& out) {
    std::string up;
    up.reserve(name.size());
    for (char ch : name) {
      const unsigned char c = static_cast<unsigned char>(ch);
      up.push_back(static_cast<char>((c >= 'a' && c <= 'z') ? (c - 'a' + 'A') : c));
    }
    if (up == "A") { out = HudButtonType::kA; return true; }
    if (up == "B") { out = HudButtonType::kB; return true; }
    if (up == "X") { out = HudButtonType::kX; return true; }
    if (up == "Y") { out = HudButtonType::kY; return true; }
    if (up == "LB") { out = HudButtonType::kLB; return true; }
    if (up == "RB") { out = HudButtonType::kRB; return true; }
    if (up == "LT") { out = HudButtonType::kLT; return true; }
    if (up == "RT") { out = HudButtonType::kRT; return true; }
    return false;
  }

  static int LuaHudClear(lua_State* L) {
    auto* inst = GetInstance(L);
    if (!inst || !inst->host) return 0;
    auto& cmds = inst->host->staging_hud_commands;
    if (cmds.size() > inst->host->current_script_hud_start) {
      cmds.resize(inst->host->current_script_hud_start);
    }
    return 0;
  }

  static Impl* BeginHudCommand(lua_State* L, float& out_nx, float& out_ny) {
    auto* inst = GetInstance(L);
    if (!inst || !inst->host ||
        inst->host->staging_hud_commands.size() >= kMaxHudCommandsPerFrame) {
      return nullptr;
    }
    const float nx = float(luaL_checknumber(L, 1));
    const float ny = float(luaL_checknumber(L, 2));
    if (!std::isfinite(nx) || !std::isfinite(ny) ||
        nx < -0.5f || nx > 1.5f || ny < -0.5f || ny > 1.5f) {
      return nullptr;
    }
    out_nx = nx;
    out_ny = ny;
    return inst->host;
  }

  static void ReadOptFloat(lua_State* L, int idx, const char* key, float min_v, float max_v,
                           float& out) {
    lua_getfield(L, idx, key);
    if (lua_isnumber(L, -1)) {
      const float v = float(lua_tonumber(L, -1));
      if (std::isfinite(v)) out = std::clamp(v, min_v, max_v);
    }
    lua_pop(L, 1);
  }

  static void ReadOptBool(lua_State* L, int idx, const char* key, bool& out) {
    lua_getfield(L, idx, key);
    if (lua_isboolean(L, -1)) {
      out = lua_toboolean(L, -1) != 0;
    }
    lua_pop(L, 1);
  }

  static bool ReadOptColor(lua_State* L, int idx, const char* key, std::array<float, 4>& out) {
    lua_getfield(L, idx, key);
    bool parsed = false;
    if (!lua_isnil(L, -1)) {
      parsed = ParseHudColor(L, -1, out);
    }
    lua_pop(L, 1);
    return parsed;
  }

  static int LuaHudDrawXboxButton(lua_State* L) {
    float nx = 0.0f;
    float ny = 0.0f;
    auto* host = BeginHudCommand(L, nx, ny);
    if (!host) {
      lua_pushboolean(L, 0);
      return 1;
    }
    size_t blen = 0;
    const char* bstr = luaL_checklstring(L, 3, &blen);
    HudButtonType btn = HudButtonType::kA;
    if (!ParseHudButtonName(std::string_view(bstr, blen), btn)) {
      lua_pushboolean(L, 0);
      return 1;
    }
    HudCommand cmd;
    cmd.kind = HudCommandKind::kXboxButton;
    cmd.button = btn;
    cmd.nx = nx;
    cmd.ny = ny;
    cmd.radius = 18.0f;
    if (lua_istable(L, 4)) {
      ReadOptFloat(L, 4, "radius", 6.0f, 64.0f, cmd.radius);
      ReadOptFloat(L, 4, "scale", 0.25f, 3.0f, cmd.scale);
      ReadOptFloat(L, 4, "alpha", 0.0f, 1.0f, cmd.alpha);
      ReadOptFloat(L, 4, "pulse", 0.0f, 1.0f, cmd.pulse);
      ReadOptBool(L, 4, "chevron", cmd.chevron);
      lua_getfield(L, 4, "label");
      if (lua_isstring(L, -1)) {
        size_t llen = 0;
        const char* lstr = lua_tolstring(L, -1, &llen);
        if (lstr && llen > 0) {
          cmd.text.assign(lstr, std::min<size_t>(llen, 32u));
        }
      }
      lua_pop(L, 1);
    }
    host->staging_hud_commands.push_back(std::move(cmd));
    lua_pushboolean(L, 1);
    return 1;
  }

  static int LuaHudDrawText(lua_State* L) {
    float nx = 0.0f;
    float ny = 0.0f;
    auto* host = BeginHudCommand(L, nx, ny);
    if (!host) {
      lua_pushboolean(L, 0);
      return 1;
    }
    size_t tlen = 0;
    const char* txt = luaL_checklstring(L, 3, &tlen);
    if (tlen == 0u) {
      lua_pushboolean(L, 0);
      return 1;
    }
    HudCommand cmd;
    cmd.kind = HudCommandKind::kText;
    cmd.nx = nx;
    cmd.ny = ny;
    cmd.radius = 16.0f;
    cmd.text.assign(txt, std::min<size_t>(tlen, 128u));
    if (lua_istable(L, 4)) {
      ReadOptFloat(L, 4, "size", 8.0f, 48.0f, cmd.radius);
      ReadOptColor(L, 4, "color", cmd.color);
      ReadOptFloat(L, 4, "alpha", 0.0f, 1.0f, cmd.alpha);
      ReadOptBool(L, 4, "shadow", cmd.shadow);
      ReadOptFloat(L, 4, "bg_alpha", 0.0f, 1.0f, cmd.bg_alpha);
      lua_getfield(L, 4, "align");
      if (lua_isstring(L, -1)) {
        const char* al = lua_tostring(L, -1);
        if (al) {
          const std::string_view sv(al);
          if (sv == "left") cmd.align = HudTextAlign::kLeft;
          else if (sv == "right") cmd.align = HudTextAlign::kRight;
          else cmd.align = HudTextAlign::kCenter;
        }
      }
      lua_pop(L, 1);
    }
    host->staging_hud_commands.push_back(std::move(cmd));
    lua_pushboolean(L, 1);
    return 1;
  }

  static int LuaHudDrawCircle(lua_State* L) {
    float nx = 0.0f;
    float ny = 0.0f;
    auto* host = BeginHudCommand(L, nx, ny);
    if (!host) {
      lua_pushboolean(L, 0);
      return 1;
    }
    const float radius = float(luaL_checknumber(L, 3));
    if (!std::isfinite(radius)) {
      lua_pushboolean(L, 0);
      return 1;
    }
    HudCommand cmd;
    cmd.kind = HudCommandKind::kCircle;
    cmd.nx = nx;
    cmd.ny = ny;
    cmd.radius = std::clamp(radius, 1.0f, 200.0f);
    if (lua_istable(L, 4)) {
      ReadOptColor(L, 4, "color", cmd.color);
      ReadOptFloat(L, 4, "alpha", 0.0f, 1.0f, cmd.alpha);
      ReadOptBool(L, 4, "filled", cmd.filled);
      ReadOptFloat(L, 4, "thickness", 0.5f, 16.0f, cmd.thickness);
    }
    host->staging_hud_commands.push_back(std::move(cmd));
    lua_pushboolean(L, 1);
    return 1;
  }

  static int LuaHudDrawChevron(lua_State* L) {
    float nx = 0.0f;
    float ny = 0.0f;
    auto* host = BeginHudCommand(L, nx, ny);
    if (!host) {
      lua_pushboolean(L, 0);
      return 1;
    }
    HudCommand cmd;
    cmd.kind = HudCommandKind::kChevron;
    cmd.nx = nx;
    cmd.ny = ny;
    cmd.radius = 10.0f;
    if (lua_istable(L, 3)) {
      ReadOptFloat(L, 3, "size", 4.0f, 40.0f, cmd.radius);
      ReadOptColor(L, 3, "color", cmd.color);
      ReadOptFloat(L, 3, "alpha", 0.0f, 1.0f, cmd.alpha);
      lua_getfield(L, 3, "direction");
      if (lua_isstring(L, -1)) {
        const char* dir = lua_tostring(L, -1);
        cmd.pointing_up = (dir && std::string_view(dir) == "up");
      }
      lua_pop(L, 1);
    }
    host->staging_hud_commands.push_back(std::move(cmd));
    lua_pushboolean(L, 1);
    return 1;
  }

  static int LuaHudDrawRect(lua_State* L) {
    float nx = 0.0f;
    float ny = 0.0f;
    auto* host = BeginHudCommand(L, nx, ny);
    if (!host) {
      lua_pushboolean(L, 0);
      return 1;
    }
    const float nw = float(luaL_checknumber(L, 3));
    const float nh = float(luaL_checknumber(L, 4));
    if (!std::isfinite(nw) || !std::isfinite(nh) ||
        nw <= 0.0f || nw > 1.5f || nh <= 0.0f || nh > 1.5f) {
      lua_pushboolean(L, 0);
      return 1;
    }
    HudCommand cmd;
    cmd.kind = HudCommandKind::kRect;
    cmd.align = HudTextAlign::kTopLeft;
    cmd.nx = nx;
    cmd.ny = ny;
    cmd.nw = nw;
    cmd.nh = nh;
    cmd.color = {0.0f, 0.0f, 0.0f, 1.0f};
    cmd.alpha = 0.65f;
    cmd.border_color = {1.0f, 1.0f, 1.0f, 1.0f};
    cmd.border_alpha = 0.0f;
    cmd.thickness = 1.0f;
    cmd.rounding = 6.0f;
    if (lua_istable(L, 5)) {
      ReadOptColor(L, 5, "color", cmd.color);
      ReadOptFloat(L, 5, "alpha", 0.0f, 1.0f, cmd.alpha);
      ReadOptColor(L, 5, "border_color", cmd.border_color);
      ReadOptFloat(L, 5, "border_alpha", 0.0f, 1.0f, cmd.border_alpha);
      ReadOptFloat(L, 5, "border_thickness", 0.0f, 8.0f, cmd.thickness);
      ReadOptFloat(L, 5, "rounding", 0.0f, 32.0f, cmd.rounding);
      lua_getfield(L, 5, "align");
      if (lua_isstring(L, -1)) {
        const char* al = lua_tostring(L, -1);
        if (al) {
          const std::string_view sv(al);
          if (sv == "center") cmd.align = HudTextAlign::kCenter;
          else if (sv == "left") cmd.align = HudTextAlign::kLeft;
          else if (sv == "right") cmd.align = HudTextAlign::kRight;
          else cmd.align = HudTextAlign::kTopLeft;
        }
      }
      lua_pop(L, 1);
    }
    host->staging_hud_commands.push_back(std::move(cmd));
    lua_pushboolean(L, 1);
    return 1;
  }

  static int LuaHudDrawGirlIcon(lua_State* L) {
    float nx = 0.0f;
    float ny = 0.0f;
    auto* host = BeginHudCommand(L, nx, ny);
    if (!host) {
      lua_pushboolean(L, 0);
      return 1;
    }
    int isint = 0;
    const lua_Integer gid = lua_tointegerx(L, 3, &isint);
    if (!isint || gid < 0 || gid > 8) {
      lua_pushboolean(L, 0);
      return 1;
    }
    HudCommand cmd;
    cmd.kind = HudCommandKind::kGirlIcon;
    cmd.align = HudTextAlign::kCenter;
    cmd.girl_id = static_cast<uint8_t>(gid);
    cmd.expression = 0u;
    cmd.nx = nx;
    cmd.ny = ny;
    cmd.radius = 28.0f;
    cmd.alpha = 1.0f;
    cmd.border_color = {1.0f, 1.0f, 1.0f, 1.0f};
    cmd.border_alpha = 0.0f;
    cmd.thickness = 1.5f;
    if (lua_istable(L, 4)) {
      ReadOptFloat(L, 4, "size", 10.0f, 128.0f, cmd.radius);
      lua_getfield(L, 4, "expression");
      const bool expr_ok = ParseGirlExpression(L, -1, cmd.expression);
      lua_pop(L, 1);
      if (!expr_ok) {
        lua_pushboolean(L, 0);
        return 1;
      }
      ReadOptFloat(L, 4, "alpha", 0.0f, 1.0f, cmd.alpha);
      lua_getfield(L, 4, "align");
      if (lua_isstring(L, -1)) {
        const char* al = lua_tostring(L, -1);
        if (al) {
          const std::string_view sv(al);
          if (sv == "left") cmd.align = HudTextAlign::kLeft;
          else if (sv == "right") cmd.align = HudTextAlign::kRight;
          else cmd.align = HudTextAlign::kCenter;
        }
      }
      lua_pop(L, 1);
      const bool has_ring_color = ReadOptColor(L, 4, "ring_color", cmd.border_color);
      cmd.border_alpha = has_ring_color ? 0.95f : 0.0f;
      ReadOptFloat(L, 4, "ring_alpha", 0.0f, 1.0f, cmd.border_alpha);
      ReadOptFloat(L, 4, "ring_thickness", 0.0f, 6.0f, cmd.thickness);
    }
    host->staging_hud_commands.push_back(std::move(cmd));
    lua_pushboolean(L, 1);
    return 1;
  }

  static int LuaLog(lua_State* L) {
    size_t len = 0;
    const char* msg = luaL_checklstring(L, 1, &len);
    auto* inst = GetInstance(L);
    if (!inst) return 0;
    const auto now = std::chrono::steady_clock::now();
    if (now - inst->log_window_start >= std::chrono::seconds(1)) {
      inst->log_window_start = now;
      inst->log_window_count = 0;
    }
    if (++inst->log_window_count > kMaxLogMessagesPerSec) {
      return 0;
    }
    const std::string line =
        "DOAX2 mod [" + inst->mod_id + "/" + inst->script_name + "]: " +
        std::string(msg, std::min<size_t>(len, 512u));
    LogHostInfo(line);
    return 0;
  }

  static void RegisterSafeLibrariesAndApi(lua_State* L) {
    luaL_requiref(L, LUA_GNAME, luaopen_base, 1);
    lua_pop(L, 1);
    luaL_requiref(L, LUA_MATHLIBNAME, luaopen_math, 1);
    lua_pop(L, 1);
    luaL_requiref(L, LUA_STRLIBNAME, luaopen_string, 1);
    lua_pop(L, 1);
    luaL_requiref(L, LUA_TABLIBNAME, luaopen_table, 1);
    lua_pop(L, 1);
    luaL_requiref(L, LUA_UTF8LIBNAME, luaopen_utf8, 1);
    lua_pop(L, 1);

    for (const char* forbidden : {"dofile", "loadfile", "load", "collectgarbage", "os", "io",
                                  "package", "debug", "coroutine", "require"}) {
      lua_pushnil(L);
      lua_setglobal(L, forbidden);
    }

    lua_newtable(L);

    static const luaL_Reg kCameraFuncs[] = {
        {"get_active", LuaCameraGetActive},
        {"get_state", LuaCameraGetActive},
        {"set_override", LuaCameraSetOverride},
        {"clear_override", LuaCameraClearOverride},
        {"set_collision_bypass", LuaCameraSetCollisionBypass},
        {"set_input_suppress", LuaCameraSetInputSuppress},
        {"list_bookmarks", LuaCameraListBookmarks},
        {"apply_bookmark", LuaCameraApplyBookmark},
        {"save_bookmark", LuaCameraSaveBookmark},
        {"world_to_screen", LuaCameraWorldToScreen},
        {nullptr, nullptr},
    };
    luaL_newlib(L, kCameraFuncs);
    lua_setfield(L, -2, "camera");

    static const luaL_Reg kHudFuncs[] = {
        {"clear", LuaHudClear},
        {"draw_xbox_button", LuaHudDrawXboxButton},
        {"draw_text", LuaHudDrawText},
        {"draw_circle", LuaHudDrawCircle},
        {"draw_chevron", LuaHudDrawChevron},
        {"draw_rect", LuaHudDrawRect},
        {"draw_girl_icon", LuaHudDrawGirlIcon},
        {nullptr, nullptr},
    };
    luaL_newlib(L, kHudFuncs);
    lua_setfield(L, -2, "hud");

    static const luaL_Reg kGameFuncs[] = {
        {"get_screen_id", LuaGameGetScreenId},
        {"screen_id", LuaGameGetScreenId},
        {"get_frame_count", LuaGameGetFrameCount},
        {"frame_count", LuaGameGetFrameCount},
        {"get_speed_modifier", LuaGameGetSpeedModifier},
        {"set_speed_modifier", LuaGameSetSpeedModifier},
        {"get_money", LuaGameGetMoney},
        {nullptr, nullptr},
    };
    luaL_newlib(L, kGameFuncs);
    lua_setfield(L, -2, "game");

    static const luaL_Reg kMemoryFuncs[] = {
        {"read_u8", LuaMemoryReadU8},
        {"read_u16", LuaMemoryReadU16},
        {"read_u32", LuaMemoryReadU32},
        {"read_f32", LuaMemoryReadF32},
        {"write_u8", LuaMemoryWriteU8},
        {"write_u16", LuaMemoryWriteU16},
        {"write_u32", LuaMemoryWriteU32},
        {"write_f32", LuaMemoryWriteF32},
        {nullptr, nullptr},
    };
    luaL_newlib(L, kMemoryFuncs);
    lua_setfield(L, -2, "memory");
    luaL_newlib(L, kMemoryFuncs);
    lua_setfield(L, -2, "mem");

    static const luaL_Reg kInputFuncs[] = {
        {"is_key_down", LuaInputIsKeyDown},
        {"was_key_pressed", LuaInputWasKeyPressed},
        {"get_pad_buttons", LuaInputGetPadButtons},
        {"get_pad_sticks", LuaInputGetPadSticks},
        {"gamepad", LuaInputGamepad},
        {nullptr, nullptr},
    };
    luaL_newlib(L, kInputFuncs);
    lua_setfield(L, -2, "input");

    static const luaL_Reg kPhotoFuncs[] = {
        {"capture_hires", LuaPhotoCaptureHires},
        {nullptr, nullptr},
    };
    luaL_newlib(L, kPhotoFuncs);
    lua_setfield(L, -2, "photo");

    static const luaL_Reg kOptionFuncs[] = {
        {"get_string", LuaOptionsGetString},
        {"get_int", LuaOptionsGetInt},
        {"get_float", LuaOptionsGetFloat},
        {"get_bool", LuaOptionsGetBool},
        {nullptr, nullptr},
    };
    luaL_newlib(L, kOptionFuncs);
    lua_setfield(L, -2, "options");

    static const luaL_Reg kUiFuncs[] = {
        {"checkbox", LuaUiCheckbox},
        {"slider_float", LuaUiSliderFloat},
        {"slider_int", LuaUiSliderInt},
        {"combo", LuaUiCombo},
        {"button", LuaUiButton},
        {"text", LuaUiText},
        {nullptr, nullptr},
    };
    luaL_newlib(L, kUiFuncs);
    lua_setfield(L, -2, "ui");

    lua_pushcfunction(L, LuaLog);
    lua_setfield(L, -2, "log");

    lua_setglobal(L, "doax2");
  }

  static bool ProtectedCallWithBudget(ScriptInstance& inst, int nargs, int nresults) {
    lua_sethook(inst.L, BudgetCountHook, LUA_MASKCOUNT, LuaModHost::kMaxInstructionsPerCall);
    const int status = lua_pcall(inst.L, nargs, nresults, 0);
    lua_sethook(inst.L, nullptr, 0, 0);
    if (status != LUA_OK) {
      const char* err = lua_tostring(inst.L, -1);
      inst.faulted = true;
      inst.last_error = err ? err : "lua execution error";
      lua_pop(inst.L, 1);
      LogHostError("DOAX2 Lua mod faulted [" + inst.mod_id + "/" + inst.script_name +
                   "]: " + inst.last_error);
      return false;
    }
    return true;
  }

  bool CompileAndInitScript(const std::string& mod_id,
                            const std::string& script_name,
                            const std::string& source,
                            const std::unordered_map<std::string, ModOptionValue>& options) {
    auto inst = std::make_unique<ScriptInstance>();
    inst->mod_id = mod_id;
    inst->script_name = script_name;
    inst->options = options;
    inst->host = this;

    inst->L = lua_newstate(SandboxLuaAlloc, inst.get());
    if (!inst->L) {
      inst->faulted = true;
      inst->last_error = "failed to allocate lua state";
      std::lock_guard lock(mutex);
      scripts.push_back(std::move(inst));
      return false;
    }

    RegisterSafeLibrariesAndApi(inst->L);

    const std::string chunk_name = "@" + mod_id + "/" + script_name;
    const int load_status = luaL_loadbufferx(inst->L, source.data(), source.size(),
                                             chunk_name.c_str(), "t");
    if (load_status != LUA_OK) {
      const char* err = lua_tostring(inst->L, -1);
      inst->faulted = true;
      inst->last_error = err ? err : "lua syntax error";
      lua_pop(inst->L, 1);
      LogHostError("DOAX2 Lua mod load failed [" + mod_id + "/" + script_name +
                   "]: " + inst->last_error);
      std::lock_guard lock(mutex);
      scripts.push_back(std::move(inst));
      return false;
    }

    if (ProtectedCallWithBudget(*inst, 0, 0)) {
      lua_getglobal(inst->L, "on_init");
      if (lua_isfunction(inst->L, -1)) {
        ProtectedCallWithBudget(*inst, 0, 0);
      } else {
        lua_pop(inst->L, 1);
      }
    }

    const bool ok = !inst->faulted;
    std::lock_guard lock(mutex);
    scripts.push_back(std::move(inst));
    return ok;
  }
};

LuaModHost::LuaModHost() : impl_(new Impl()) {}

LuaModHost::~LuaModHost() {
  Clear();
  delete impl_;
}

bool LuaModHost::LoadScript(const std::string& mod_id,
                            const std::filesystem::path& script_path,
                            const std::filesystem::path& mod_root,
                            const std::unordered_map<std::string, ModOptionValue>& options) {
  if (!IsPathStrictlyInside(mod_root, script_path)) {
    return false;
  }
  std::error_code ec;
  if (!std::filesystem::is_regular_file(script_path, ec)) {
    return false;
  }
  const uint64_t fsize = std::filesystem::file_size(script_path, ec);
  if (ec || fsize == 0u || fsize > kMaxLuaScriptBytes) {
    return false;
  }
  std::ifstream in(script_path, std::ios::binary);
  if (!in) {
    return false;
  }
  std::string source(size_t(fsize), '\0');
  in.read(source.data(), std::streamsize(fsize));
  if (!in) {
    return false;
  }
  return impl_->CompileAndInitScript(mod_id, script_path.filename().string(), source, options);
}

bool LuaModHost::LoadScriptFromStringForTest(
    const std::string& mod_id,
    const std::string& script_name,
    const std::string& source,
    const std::unordered_map<std::string, ModOptionValue>& options) {
  if (source.size() > kMaxLuaScriptBytes) {
    return false;
  }
  return impl_->CompileAndInitScript(mod_id, script_name, source, options);
}

void LuaModHost::TickFrame(rex::memory::Memory* memory, uint8_t* base, uint64_t frame_count,
                           float dt) {
  impl_->call_ctx.memory = memory;
  impl_->call_ctx.base = base;
  impl_->call_ctx.frame_count = frame_count;
  impl_->staging_hud_commands.clear();
  Impl::SampleHostInput(impl_->call_ctx);

  for (auto& inst : impl_->scripts) {
    if (!inst || inst->faulted || !inst->L) continue;
    impl_->current_script_hud_start = impl_->staging_hud_commands.size();
    lua_getglobal(inst->L, "on_frame");
    if (!lua_isfunction(inst->L, -1)) {
      lua_pop(inst->L, 1);
      continue;
    }
    lua_pushnumber(inst->L, double(dt));
    if (!Impl::ProtectedCallWithBudget(*inst, 1, 0)) {
      impl_->staging_hud_commands.resize(impl_->current_script_hud_start);
    }
  }

  PublishHudCommands(std::move(impl_->staging_hud_commands));
  impl_->staging_hud_commands.clear();
  impl_->current_script_hud_start = 0;
}

void LuaModHost::OnPreCameraBuild(rex::memory::Memory* memory, uint8_t* base) {
  impl_->call_ctx.memory = memory;
  impl_->call_ctx.base = base;
  const CameraLiveState live = GetCameraLiveSnapshot();

  for (auto& inst : impl_->scripts) {
    if (!inst || inst->faulted || !inst->L) continue;
    lua_getglobal(inst->L, "on_camera");
    if (!lua_isfunction(inst->L, -1)) {
      lua_pop(inst->L, 1);
      continue;
    }
    PushCameraStateTable(inst->L, live);
    Impl::ProtectedCallWithBudget(*inst, 1, 0);
  }
}

std::vector<LuaUiControl> LuaModHost::SnapshotControls() {
  std::lock_guard lock(impl_->mutex);
  return impl_->controls;
}

void LuaModHost::ApplyControlUpdate(const LuaUiControl& updated) {
  std::lock_guard lock(impl_->mutex);
  const std::string composite = updated.mod_id + ":" + updated.key;
  auto it = impl_->control_index.find(composite);
  if (it == impl_->control_index.end()) return;
  LuaUiControl& target = impl_->controls[it->second];
  switch (target.kind) {
    case LuaUiControl::Kind::kCheckbox:
      target.bool_val = updated.bool_val;
      break;
    case LuaUiControl::Kind::kFloatSlider:
      target.float_val = std::clamp(updated.float_val, target.min_val, target.max_val);
      break;
    case LuaUiControl::Kind::kIntSlider:
      target.int_val = std::clamp(updated.int_val, target.min_int, target.max_int);
      break;
    case LuaUiControl::Kind::kCombo:
      if (!target.combo_items.empty()) {
        target.int_val = std::clamp(updated.int_val, 1, int32_t(target.combo_items.size()));
      }
      break;
    case LuaUiControl::Kind::kButton:
      if (updated.button_clicked) {
        target.button_clicked = true;
      }
      break;
    case LuaUiControl::Kind::kText:
      break;
  }
}

std::vector<LuaScriptStatus> LuaModHost::SnapshotStatus() {
  std::lock_guard lock(impl_->mutex);
  std::vector<LuaScriptStatus> out;
  out.reserve(impl_->scripts.size());
  for (const auto& inst : impl_->scripts) {
    if (!inst) continue;
    out.push_back(LuaScriptStatus{
        inst->mod_id,
        inst->script_name,
        inst->faulted,
        inst->last_error,
        inst->allocated_bytes,
    });
  }
  return out;
}

void LuaModHost::Clear(rex::memory::Memory* memory, uint8_t* base) {
  if (memory) impl_->call_ctx.memory = memory;
  if (base) impl_->call_ctx.base = base;

  std::vector<std::unique_ptr<Impl::ScriptInstance>> to_close;
  {
    std::lock_guard lock(impl_->mutex);
    to_close.swap(impl_->scripts);
    impl_->controls.clear();
    impl_->control_index.clear();
  }

  impl_->staging_hud_commands.clear();
  impl_->current_script_hud_start = 0;

  for (auto& inst : to_close) {
    if (!inst || !inst->L) continue;
    if (!inst->faulted) {
      lua_getglobal(inst->L, "on_unload");
      if (lua_isfunction(inst->L, -1)) {
        Impl::ProtectedCallWithBudget(*inst, 0, 0);
      } else {
        lua_pop(inst->L, 1);
      }
    }
    lua_close(inst->L);
    inst->L = nullptr;
  }

  PublishHudCommands({});
}

#else

struct LuaModHost::Impl {};

LuaModHost::LuaModHost() : impl_(new Impl()) {}
LuaModHost::~LuaModHost() { delete impl_; }

bool LuaModHost::LoadScript(const std::string&, const std::filesystem::path&,
                            const std::filesystem::path&,
                            const std::unordered_map<std::string, ModOptionValue>&) {
  return false;
}

bool LuaModHost::LoadScriptFromStringForTest(
    const std::string&, const std::string&, const std::string&,
    const std::unordered_map<std::string, ModOptionValue>&) {
  return false;
}

void LuaModHost::TickFrame(rex::memory::Memory*, uint8_t*, uint64_t, float) {}
void LuaModHost::OnPreCameraBuild(rex::memory::Memory*, uint8_t*) {}
std::vector<LuaUiControl> LuaModHost::SnapshotControls() { return {}; }
void LuaModHost::ApplyControlUpdate(const LuaUiControl&) {}
std::vector<LuaScriptStatus> LuaModHost::SnapshotStatus() { return {}; }
void LuaModHost::Clear(rex::memory::Memory*, uint8_t*) {}

#endif

}
