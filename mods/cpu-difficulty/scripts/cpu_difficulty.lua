local DIFF_CHOICES = { "Chill", "Normal", "Hard" }

local ADDR_MINIGAME_ACTIVE = 0x834204BC
local ADDR_MINIGAME_ID = 0x833B7454

local ADDR_VB_MATCH_ACTIVE = 0x839528D8
local ADDR_VB_PHASE = 0x839528DC
local ADDR_VB_TEAM0_HUMAN = 0x839528FC
local ADDR_VB_TEAM1_HUMAN = 0x8395290C
local ADDR_VB_PLAYERS = 0x833B8520
local PLAYER_STRIDE = 152
local ADDR_VB_AI_BASE = 0x83947C70
local VB_AI_STRIDE = 80
local VB_AI_LEVEL_OFF = 47
local ADDR_VB_PROFILE_TABLE = 0x82B1CD58
local VB_PROFILE_STRIDE = 148

local ADDR_JET_LVL_TABLE = 0x82B76C90
local ADDR_JET_STUN_TABLE = 0x82B5EBC8
local ADDR_JET_RB_TABLE = 0x82B5EAD8
local ADDR_JET_LIVE_AI = 0x834C12A0
local JET_LIVE_STRIDE = 64

local ADDR_POOL_TABLE = 0x82AC0894

local ADDR_TUG_REACT = 0x82AC0594
local ADDR_TUG_CD = 0x82AC0900
local ADDR_TUG_MASH4 = 0x82AC08B8
local ADDR_TUG_MASH5 = 0x82AC0948

local ADDR_BUTT_TABLE = 0x82AC1BB8
local ADDR_FLAGS_TABLE = 0x82AB9478

local diff_idx = 1
local enabled = {
  volleyball = true,
  jetski = true,
  pool_hopping = true,
  tug_of_war = true,
  butt_battle = true,
  beach_flags = true,
}

local snapshot_ready = false
local vanilla = nil
local last_applied_sig = ""

local vb_match_orig = nil
local vb_human_team = 0
local vb_applied_sig = ""
local vb_status_note = "idle"

local jet_live_base = nil
local jet_live_applied_sig = ""
local cur_jet_spd_scale = 1.0
local cur_jet_acc_scale = 1.0

local function clamp_i(v, lo, hi)
  local r = math.floor(v + 0.5)
  if r < lo then return lo end
  if r > hi then return hi end
  return r
end

local function is_finite(v)
  return v ~= nil and v == v and v ~= math.huge and v ~= -math.huge
end

local function find_choice_index(list, value, fallback)
  for i = 1, #list do
    if list[i] == value then
      return i
    end
  end
  return fallback
end

local function build_config_sig()
  return tostring(diff_idx) .. ":" ..
         (enabled.volleyball and "1" or "0") ..
         (enabled.jetski and "1" or "0") ..
         (enabled.pool_hopping and "1" or "0") ..
         (enabled.tug_of_war and "1" or "0") ..
         (enabled.butt_battle and "1" or "0") ..
         (enabled.beach_flags and "1" or "0")
end

local XEX_VANILLA_FLAGS = {
  [0] = { dmin = 15, dmax = 20, mmin = 4, mmax = 6, dive = 0.40, gain = 0.60 },
  [1] = { dmin = 8, dmax = 12, mmin = 3, mmax = 6, dive = 0.60, gain = 0.70 },
  [2] = { dmin = 5, dmax = 6, mmin = 3, mmax = 6, dive = 0.90, gain = 0.85 },
  [3] = { dmin = 20, dmax = 25, mmin = 1, mmax = 1, dive = 0.90, gain = 0.85 },
  [4] = { dmin = 1, dmax = 3, mmin = 3, mmax = 3, dive = 0.70, gain = 0.85 },
}

local FLAGS_CHILL_TIERS = {
  [0] = { dmin = 32, dmax = 42, mmin = 7, mmax = 10, dive = 0.15, gain = 0.42 },
  [1] = { dmin = 28, dmax = 36, mmin = 7, mmax = 9, dive = 0.20, gain = 0.46 },
  [2] = { dmin = 24, dmax = 32, mmin = 6, mmax = 9, dive = 0.25, gain = 0.50 },
  [3] = { dmin = 34, dmax = 44, mmin = 5, mmax = 7, dive = 0.25, gain = 0.52 },
  [4] = { dmin = 22, dmax = 30, mmin = 6, mmax = 8, dive = 0.25, gain = 0.50 },
}

local FLAGS_HARD_TIERS = {
  [0] = { dmin = 6, dmax = 10, mmin = 2, mmax = 4, dive = 0.85, gain = 0.82 },
  [1] = { dmin = 4, dmax = 7, mmin = 2, mmax = 3, dive = 0.90, gain = 0.88 },
  [2] = { dmin = 2, dmax = 4, mmin = 2, mmax = 3, dive = 0.95, gain = 0.95 },
  [3] = { dmin = 6, dmax = 9, mmin = 1, mmax = 1, dive = 0.95, gain = 0.98 },
  [4] = { dmin = 1, dmax = 2, mmin = 1, mmax = 2, dive = 0.95, gain = 0.96 },
}

local XEX_VANILLA_BUTT = {
  [0] = { cnt = 20, cd = 14, fu1 = 85, fu2 = 60 },
  [1] = { cnt = 20, cd = 15, fu1 = 85, fu2 = 60 },
  [2] = { cnt = 25, cd = 16, fu1 = 85, fu2 = 60 },
  [3] = { cnt = 25, cd = 16, fu1 = 85, fu2 = 60 },
  [4] = { cnt = 20, cd = 14, fu1 = 85, fu2 = 60 },
  [5] = { cnt = 15, cd = 15, fu1 = 85, fu2 = 60 },
  [6] = { cnt = 20, cd = 16, fu1 = 85, fu2 = 60 },
  [7] = { cnt = 20, cd = 15, fu1 = 85, fu2 = 60 },
  [8] = { cnt = 15, cd = 14, fu1 = 85, fu2 = 60 },
}

local XEX_VANILLA_POOL = {
  [0] = { wmin = 4, wmax = 9, sdiv = 100, dbl = 50 },
  [1] = { wmin = 4, wmax = 7, sdiv = 100, dbl = 50 },
  [2] = { wmin = 4, wmax = 9, sdiv = 100, dbl = 50 },
  [3] = { wmin = 4, wmax = 8, sdiv = 100, dbl = 50 },
  [4] = { wmin = 4, wmax = 7, sdiv = 100, dbl = 50 },
  [5] = { wmin = 4, wmax = 8, sdiv = 100, dbl = 50 },
  [6] = { wmin = 4, wmax = 9, sdiv = 100, dbl = 50 },
  [7] = { wmin = 4, wmax = 9, sdiv = 100, dbl = 50 },
  [8] = { wmin = 4, wmax = 8, sdiv = 100, dbl = 50 },
}

local XEX_VANILLA_JET_RB = {
  [0] = { spd_mul = 0.90, spd_add = -5.0, acc_mul = 1.00 },
  [1] = { spd_mul = 0.92, spd_add = -4.0, acc_mul = 1.00 },
  [2] = { spd_mul = 0.94, spd_add = -3.0, acc_mul = 1.00 },
  [3] = { spd_mul = 0.96, spd_add = -2.0, acc_mul = 1.00 },
  [4] = { spd_mul = 0.98, spd_add = -1.0, acc_mul = 1.00 },
  [5] = { spd_mul = 1.00, spd_add = 0.0, acc_mul = 1.00 },
  [6] = { spd_mul = 1.00, spd_add = 0.0, acc_mul = 1.00 },
  [7] = { spd_mul = 1.04, spd_add = 1.0, acc_mul = 1.05 },
  [8] = { spd_mul = 1.08, spd_add = 2.0, acc_mul = 1.10 },
  [9] = { spd_mul = 1.12, spd_add = 3.0, acc_mul = 1.15 },
  [10] = { spd_mul = 1.16, spd_add = 4.0, acc_mul = 1.20 },
  [11] = { spd_mul = 1.20, spd_add = 5.0, acc_mul = 1.25 },
}

local XEX_VANILLA_VB_LVL0 = {
  u16 = { 2, 3, 5, 10, 5, 10, 5, 5, 8, 8, 1, 2, 8, 5, 65532, 10 },
  u32 = { 5, 30, 30, 15, 10, 10, 0, 40, 40, 20, 0, 0, 0, 0, 100, 0, 0, 0, 80, 20, 0, 50, 50, 0 },
  u8 = { 0, 20, 0, 0, 10, 100, 10, 20, 5, 10, 50, 10 },
  f140 = 1.0,
  f144 = 1.5,
}

local XEX_VANILLA_VB_LVL9 = {
  u16 = { 0, 0, 0, 0, 1, 3, 0, 3, 0, 0, 0, 0, 0, 0, 0, 0 },
  u32 = { 0, 15, 35, 50, 0, 0, 0, 10, 40, 50, 0, 0, 0, 0, 100, 0, 0, 0, 40, 60, 0, 20, 0, 80 },
  u8 = { 90, 10, 10, 10, 0, 0, 50, 10, 30, 75, 100, 40 },
  f140 = 0.0,
  f144 = 99.9,
}

local VB_CHILL_PROFILE = {
  u16 = { 5, 4, 9, 12, 9, 12, 8, 7, 12, 10, 3, 4, 11, 7, 65531, 11 },
  u32 = { 15, 35, 25, 10, 10, 5, 0, 55, 35, 10, 0, 0, 0, 0, 100, 0, 0, 0, 85, 15, 0, 60, 40, 0 },
  u8 = { 0, 12, 0, 0, 22, 100, 5, 12, 2, 5, 32, 5 },
  f140 = 1.35,
  f144 = 1.15,
}

local VB_HARD_PROFILE = {
  u16 = { 0, 0, 0, 0, 0, 1, 0, 1, 0, 0, 0, 0, 0, 0, 0, 0 },
  u32 = { 0, 5, 30, 65, 0, 0, 0, 5, 30, 65, 0, 0, 0, 0, 100, 0, 0, 0, 25, 75, 0, 10, 0, 90 },
  u8 = { 95, 10, 15, 15, 0, 0, 65, 10, 35, 90, 100, 55 },
  f140 = 0.0,
  f144 = 99.9,
}

local function read_vb_profile(level)
  local base = ADDR_VB_PROFILE_TABLE + level * VB_PROFILE_STRIDE
  local prof = { u16 = {}, u32 = {}, u8 = {} }
  for i = 0, 15 do
    local v = doax2.memory.read_u16(base + i * 2)
    if v == nil then return nil end
    prof.u16[i + 1] = v
  end
  for i = 0, 23 do
    local v = doax2.memory.read_u32(base + 32 + i * 4)
    if v == nil then return nil end
    prof.u32[i + 1] = v
  end
  for i = 0, 11 do
    local v = doax2.memory.read_u8(base + 128 + i)
    if v == nil then return nil end
    prof.u8[i + 1] = v
  end
  local f140 = doax2.memory.read_f32(base + 140)
  local f144 = doax2.memory.read_f32(base + 144)
  if not is_finite(f140) or not is_finite(f144) then
    return nil
  end
  prof.f140 = f140
  prof.f144 = f144
  return prof
end

local function write_vb_profile(level, prof)
  local base = ADDR_VB_PROFILE_TABLE + level * VB_PROFILE_STRIDE
  for i = 0, 15 do
    doax2.memory.write_u16(base + i * 2, math.floor(prof.u16[i + 1]) & 0xFFFF)
  end
  for i = 0, 23 do
    doax2.memory.write_u32(base + 32 + i * 4, math.floor(prof.u32[i + 1]))
  end
  for i = 0, 11 do
    doax2.memory.write_u8(base + 128 + i, math.floor(prof.u8[i + 1]) & 0xFF)
  end
  doax2.memory.write_f32(base + 140, prof.f140)
  doax2.memory.write_f32(base + 144, prof.f144)
end

local function build_xex_vanilla_snapshot()
  local snap = {
    flags = XEX_VANILLA_FLAGS,
    butt = XEX_VANILLA_BUTT,
    tug = {},
    pool = XEX_VANILLA_POOL,
    jetski_lvl = {},
    jetski_stun = {},
    jetski_rb = XEX_VANILLA_JET_RB,
    vb0 = XEX_VANILLA_VB_LVL0,
    vb9 = XEX_VANILLA_VB_LVL9,
  }
  for i = 0, 8 do
    snap.tug[i] = { react = 65, cd_min = 0, cd_max = 10, m4_min = 2, m4_max = 15, m5_min = 3, m5_max = 15 }
  end
  for l = 0, 9 do
    snap.jetski_lvl[l] = { spd = 0.82 + l * 0.02, acc = 1.0 }
    snap.jetski_stun[l] = 30
  end
  return snap
end

local function try_capture_vanilla_snapshot()
  local f0_dmin = doax2.memory.read_u32(ADDR_FLAGS_TABLE + 4)
  local tug0_react = doax2.memory.read_u32(ADDR_TUG_REACT)
  local f0_pad = doax2.memory.read_u32(ADDR_FLAGS_TABLE)
  if f0_dmin == nil or tug0_react == nil or f0_pad ~= 0 or f0_dmin == 0 or tug0_react == 0 then
    return false
  end

  local pool0_wmin = doax2.memory.read_u8(ADDR_POOL_TABLE)
  local butt0_cd = doax2.memory.read_u32(ADDR_BUTT_TABLE + 16)
  local jet0_stun = doax2.memory.read_u32(ADDR_JET_STUN_TABLE)
  local vb0_d0 = doax2.memory.read_u16(ADDR_VB_PROFILE_TABLE)
  local vb9_p0 = doax2.memory.read_u8(ADDR_VB_PROFILE_TABLE + 9 * VB_PROFILE_STRIDE + 128)
  if f0_dmin ~= 15 or tug0_react ~= 65 or pool0_wmin ~= 4 or butt0_cd ~= 14 or
     jet0_stun ~= 30 or vb0_d0 ~= 2 or vb9_p0 ~= 90 then
    vanilla = build_xex_vanilla_snapshot()
    snapshot_ready = true
    doax2.log("hot-reload detected (flags_t0_dmin=" .. tostring(f0_dmin) ..
              " tug0_react=" .. tostring(tug0_react) ..
              " vb0_d0=" .. tostring(vb0_d0) .. "), restored XEX vanilla baseline")
    return true
  end

  local vb0 = read_vb_profile(0)
  local vb9 = read_vb_profile(9)
  if not vb0 or not vb9 then
    return false
  end

  local snap = {
    flags = {},
    butt = {},
    tug = {},
    pool = {},
    jetski_lvl = {},
    jetski_stun = {},
    jetski_rb = {},
    vb0 = vb0,
    vb9 = vb9,
  }

  for t = 0, 4 do
    local base = ADDR_FLAGS_TABLE + t * 36
    local dmin = doax2.memory.read_u32(base + 4)
    local dmax = doax2.memory.read_u32(base + 8)
    local mmin = doax2.memory.read_u32(base + 12)
    local mmax = doax2.memory.read_u32(base + 16)
    local dive = doax2.memory.read_f32(base + 28)
    local gain = doax2.memory.read_f32(base + 32)
    if not dmin or not dmax or not mmin or not mmax or not is_finite(dive) or not is_finite(gain) then
      return false
    end
    snap.flags[t] = { dmin = dmin, dmax = dmax, mmin = mmin, mmax = mmax, dive = dive, gain = gain }
  end

  for i = 0, 8 do
    local base = ADDR_BUTT_TABLE + i * 28
    local cnt = doax2.memory.read_u32(base + 12)
    local cd = doax2.memory.read_u32(base + 16)
    local fu1 = doax2.memory.read_u32(base + 20)
    local fu2 = doax2.memory.read_u32(base + 24)
    if not cnt or not cd or not fu1 or not fu2 then
      return false
    end
    snap.butt[i] = { cnt = cnt, cd = cd, fu1 = fu1, fu2 = fu2 }
  end

  for i = 0, 8 do
    local react = doax2.memory.read_u32(ADDR_TUG_REACT + i * 4)
    local cd_min = doax2.memory.read_u32(ADDR_TUG_CD + i * 8)
    local cd_max = doax2.memory.read_u32(ADDR_TUG_CD + i * 8 + 4)
    local m4_min = doax2.memory.read_u32(ADDR_TUG_MASH4 + i * 8)
    local m4_max = doax2.memory.read_u32(ADDR_TUG_MASH4 + i * 8 + 4)
    local m5_min = doax2.memory.read_u32(ADDR_TUG_MASH5 + i * 8)
    local m5_max = doax2.memory.read_u32(ADDR_TUG_MASH5 + i * 8 + 4)
    if not react or not cd_min or not cd_max or not m4_min or not m4_max or not m5_min or not m5_max then
      return false
    end
    snap.tug[i] = {
      react = react,
      cd_min = cd_min,
      cd_max = cd_max,
      m4_min = m4_min,
      m4_max = m4_max,
      m5_min = m5_min,
      m5_max = m5_max,
    }
  end

  for i = 0, 8 do
    local base = ADDR_POOL_TABLE + i * 4
    local wmin = doax2.memory.read_u8(base + 0)
    local wmax = doax2.memory.read_u8(base + 1)
    local sdiv = doax2.memory.read_u8(base + 2)
    local dbl = doax2.memory.read_u8(base + 3)
    if not wmin or not wmax or not sdiv or not dbl then
      return false
    end
    snap.pool[i] = { wmin = wmin, wmax = wmax, sdiv = sdiv, dbl = dbl }
  end

  for l = 0, 9 do
    local base = ADDR_JET_LVL_TABLE + l * 16
    local spd = doax2.memory.read_f32(base + 0)
    local acc = doax2.memory.read_f32(base + 4)
    local stun = doax2.memory.read_u32(ADDR_JET_STUN_TABLE + l * 4)
    if not is_finite(spd) or not is_finite(acc) or not stun then
      return false
    end
    snap.jetski_lvl[l] = { spd = spd, acc = acc }
    snap.jetski_stun[l] = stun
  end

  for r = 0, 11 do
    local base = ADDR_JET_RB_TABLE + r * 20
    local spd_mul = doax2.memory.read_f32(base + 4)
    local spd_add = doax2.memory.read_f32(base + 8)
    local acc_mul = doax2.memory.read_f32(base + 12)
    if not is_finite(spd_mul) or not is_finite(spd_add) or not is_finite(acc_mul) then
      return false
    end
    snap.jetski_rb[r] = { spd_mul = spd_mul, spd_add = spd_add, acc_mul = acc_mul }
  end

  vanilla = snap
  snapshot_ready = true
  doax2.log("vanilla AI tables snapshotted (flags_t0_dmin=" .. tostring(f0_dmin) ..
            " tug0_react=" .. tostring(tug0_react) ..
            " vb0_f140=" .. string.format("%.2f", vb0.f140) .. ")")
  return true
end

local function apply_volleyball_profiles(mode)
  if mode == 1 then
    write_vb_profile(0, VB_CHILL_PROFILE)
    write_vb_profile(9, vanilla.vb9)
  elseif mode == 3 then
    write_vb_profile(0, vanilla.vb0)
    write_vb_profile(9, VB_HARD_PROFILE)
  else
    write_vb_profile(0, vanilla.vb0)
    write_vb_profile(9, vanilla.vb9)
  end
end

local function apply_beach_flags(mode)
  for t = 0, 4 do
    local base = ADDR_FLAGS_TABLE + t * 36
    local src
    if mode == 1 then
      src = FLAGS_CHILL_TIERS[t]
    elseif mode == 3 then
      src = FLAGS_HARD_TIERS[t]
    else
      src = vanilla.flags[t]
    end
    doax2.memory.write_u32(base + 4, src.dmin)
    doax2.memory.write_u32(base + 8, src.dmax)
    doax2.memory.write_u32(base + 12, src.mmin)
    doax2.memory.write_u32(base + 16, src.mmax)
    doax2.memory.write_f32(base + 28, src.dive)
    doax2.memory.write_f32(base + 32, src.gain)
  end
end

local function apply_butt_battle(mode)
  for i = 0, 8 do
    local base = ADDR_BUTT_TABLE + i * 28
    local v = vanilla.butt[i]
    local cnt, cd, fu1, fu2
    if mode == 1 then
      cnt = clamp_i(v.cnt * 0.35, 0, 100)
      cd = clamp_i(v.cd * 2.20, 1, 90)
      fu1 = clamp_i(v.fu1 * 0.55, 0, 100)
      fu2 = clamp_i(v.fu2 * 0.55, 0, 100)
    elseif mode == 3 then
      cnt = clamp_i(v.cnt * 2.00, 0, 75)
      cd = clamp_i(v.cd * 0.45, 4, 60)
      fu1 = clamp_i(v.fu1 * 1.15, 0, 98)
      fu2 = clamp_i(v.fu2 * 1.35, 0, 95)
    else
      cnt, cd, fu1, fu2 = v.cnt, v.cd, v.fu1, v.fu2
    end
    doax2.memory.write_u32(base + 12, cnt)
    doax2.memory.write_u32(base + 16, cd)
    doax2.memory.write_u32(base + 20, fu1)
    doax2.memory.write_u32(base + 24, fu2)
  end
end

local function apply_tug_of_war(mode)
  for i = 0, 8 do
    local v = vanilla.tug[i]
    local react, cd_min, cd_max, m4_min, m4_max, m5_min, m5_max
    if mode == 1 then
      react, cd_min, cd_max = 28, 12, 28
      m4_min, m4_max = 1, 7
      m5_min, m5_max = 1, 8
    elseif mode == 3 then
      react, cd_min, cd_max = 88, 0, 4
      m4_min, m4_max = 6, 24
      m5_min, m5_max = 7, 24
    else
      react = v.react
      cd_min, cd_max = v.cd_min, v.cd_max
      m4_min, m4_max = v.m4_min, v.m4_max
      m5_min, m5_max = v.m5_min, v.m5_max
    end
    doax2.memory.write_u32(ADDR_TUG_REACT + i * 4, react)
    doax2.memory.write_u32(ADDR_TUG_CD + i * 8, cd_min)
    doax2.memory.write_u32(ADDR_TUG_CD + i * 8 + 4, cd_max)
    doax2.memory.write_u32(ADDR_TUG_MASH4 + i * 8, m4_min)
    doax2.memory.write_u32(ADDR_TUG_MASH4 + i * 8 + 4, m4_max)
    doax2.memory.write_u32(ADDR_TUG_MASH5 + i * 8, m5_min)
    doax2.memory.write_u32(ADDR_TUG_MASH5 + i * 8 + 4, m5_max)
  end
end

local function apply_pool_hopping(mode)
  for i = 0, 8 do
    local base = ADDR_POOL_TABLE + i * 4
    local v = vanilla.pool[i]
    local wmin, wmax, sdiv, dbl
    if mode == 1 then
      wmin = clamp_i(v.wmin * 4.0, 12, 60)
      wmax = math.max(wmin + 4, clamp_i(v.wmax * 4.0, 20, 90))
      sdiv = 100
      dbl = 12
    elseif mode == 3 then
      wmin = 1
      wmax = clamp_i(v.wmax * 0.40, 2, 5)
      sdiv = 150
      dbl = 65
    else
      wmin, wmax, sdiv, dbl = v.wmin, v.wmax, v.sdiv, v.dbl
    end
    doax2.memory.write_u8(base + 0, wmin)
    doax2.memory.write_u8(base + 1, wmax)
    doax2.memory.write_u8(base + 2, sdiv)
    doax2.memory.write_u8(base + 3, dbl)
  end
end

local function get_jetski_scales(mode)
  if mode == 1 then
    return 0.80, 0.78
  elseif mode == 3 then
    return 1.09, 1.12
  end
  return 1.0, 1.0
end

local function apply_jetski_tables(mode)
  local spd_scale, acc_scale = get_jetski_scales(mode)
  for l = 0, 9 do
    local base = ADDR_JET_LVL_TABLE + l * 16
    local v = vanilla.jetski_lvl[l]
    local spd, acc, stun
    if mode == 1 then
      spd = v.spd * 0.80
      acc = v.acc * 0.78
      stun = 60
    elseif mode == 3 then
      spd = math.min(1.10, v.spd * 1.09)
      acc = 1.12
      stun = 12
    else
      spd = v.spd
      acc = v.acc
      stun = vanilla.jetski_stun[l]
    end
    doax2.memory.write_f32(base + 0, spd)
    doax2.memory.write_f32(base + 4, acc)
    doax2.memory.write_u32(ADDR_JET_STUN_TABLE + l * 4, stun)
  end

  for r = 0, 11 do
    local base = ADDR_JET_RB_TABLE + r * 20
    local rb = vanilla.jetski_rb[r]
    local sm, sa, am = rb.spd_mul, rb.spd_add, rb.acc_mul
    if mode == 1 and r >= 7 then
      sm = 1.0 + (rb.spd_mul - 1.0) * 0.20
      sa = rb.spd_add * 0.20
      am = 1.0 + (rb.acc_mul - 1.0) * 0.20
    elseif mode == 3 and r <= 4 then
      sm = 1.0 - (1.0 - rb.spd_mul) * 0.25
      sa = rb.spd_add * 0.25
    elseif mode == 3 and r >= 7 then
      sm = rb.spd_mul + 0.06
      sa = rb.spd_add + 1.5
      am = rb.acc_mul + 0.08
    end
    doax2.memory.write_f32(base + 4, sm)
    doax2.memory.write_f32(base + 8, sa)
    doax2.memory.write_f32(base + 12, am)
  end

  cur_jet_spd_scale = spd_scale
  cur_jet_acc_scale = acc_scale
end

local function apply_all_static_tables()
  apply_volleyball_profiles(enabled.volleyball and diff_idx or 2)
  apply_beach_flags(enabled.beach_flags and diff_idx or 2)
  apply_butt_battle(enabled.butt_battle and diff_idx or 2)
  apply_tug_of_war(enabled.tug_of_war and diff_idx or 2)
  apply_pool_hopping(enabled.pool_hopping and diff_idx or 2)
  apply_jetski_tables(enabled.jetski and diff_idx or 2)

  local flags_chk = doax2.memory.read_u32(ADDR_FLAGS_TABLE + 4)
  local flags_gain = doax2.memory.read_f32(ADDR_FLAGS_TABLE + 32)
  local butt_chk = doax2.memory.read_u32(ADDR_BUTT_TABLE + 16)
  local tug_chk = doax2.memory.read_u32(ADDR_TUG_REACT)
  local pool_wmin = doax2.memory.read_u8(ADDR_POOL_TABLE)
  local pool_sdiv = doax2.memory.read_u8(ADDR_POOL_TABLE + 2)
  local pool_dbl = doax2.memory.read_u8(ADDR_POOL_TABLE + 3)
  local jet_chk = doax2.memory.read_u32(ADDR_JET_STUN_TABLE)
  local vb0_slop = doax2.memory.read_f32(ADDR_VB_PROFILE_TABLE + 140)
  doax2.log("applied difficulty=" .. DIFF_CHOICES[diff_idx] ..
            " flags_dmin0=" .. tostring(flags_chk) ..
            " flags_gain0=" .. string.format("%.2f", flags_gain or 0.0) ..
            " butt_cd0=" .. tostring(butt_chk) ..
            " tug_react0=" .. tostring(tug_chk) ..
            " pool0=[" .. tostring(pool_wmin) .. "," .. tostring(pool_sdiv) .. "," .. tostring(pool_dbl) .. "]" ..
            " jet_stun0=" .. tostring(jet_chk) ..
            " vb0_slop=" .. string.format("%.2f", vb0_slop or 0.0))
end

local function detect_vb_human_team()
  for p = 0, 3 do
    if doax2.memory.read_u8(ADDR_VB_PLAYERS + p * PLAYER_STRIDE) == 0 then
      return p & 1
    end
  end
  if doax2.memory.read_u8(ADDR_VB_TEAM0_HUMAN) == 1 then
    return 0
  end
  if doax2.memory.read_u8(ADDR_VB_TEAM1_HUMAN) == 1 then
    return 1
  end
  return 0
end

local function tick_volleyball_live(mg_active, mg_id, sig)
  local match_active = doax2.memory.read_u8(ADDR_VB_MATCH_ACTIVE)
  if mg_active == 0 or mg_id ~= 0 or (match_active or 0) == 0 then
    vb_match_orig = nil
    vb_applied_sig = ""
    vb_status_note = "idle"
    return
  end

  local phase = doax2.memory.read_u32(ADDR_VB_PHASE) or 0
  if phase == 0 then
    vb_match_orig = nil
    vb_applied_sig = ""
    vb_status_note = "init"
    return
  end

  if vb_match_orig == nil then
    vb_human_team = detect_vb_human_team()
    local orig = {}
    for p = 0, 3 do
      local lv = doax2.memory.read_u8(ADDR_VB_AI_BASE + p * VB_AI_STRIDE + VB_AI_LEVEL_OFF)
      if lv == nil then return end
      orig[p] = lv
    end
    vb_match_orig = orig
    vb_applied_sig = ""
    doax2.log("volleyball match captured human_team=" .. tostring(vb_human_team) ..
              " orig_lvls=[" .. tostring(orig[0]) .. "," .. tostring(orig[1]) .. "," ..
              tostring(orig[2]) .. "," .. tostring(orig[3]) .. "]")
  end

  if vb_applied_sig == sig then
    return
  end

  local mode = enabled.volleyball and diff_idx or 2
  local applied = {}
  for p = 0, 3 do
    local orig = vb_match_orig[p]
    local target = orig
    local is_adversary = ((p & 1) ~= vb_human_team)
    local is_human_slot = (doax2.memory.read_u8(ADDR_VB_PLAYERS + p * PLAYER_STRIDE) == 0)
    if is_adversary then
      if mode == 1 then
        target = 0
      elseif mode == 3 then
        target = 9
      else
        target = orig
      end
      doax2.memory.write_u8(ADDR_VB_AI_BASE + p * VB_AI_STRIDE + VB_AI_LEVEL_OFF, target)
    elseif not is_human_slot then
      if mode == 1 and orig == 0 then
        target = 1
      elseif mode == 3 and orig == 9 then
        target = 8
      else
        target = orig
      end
      doax2.memory.write_u8(ADDR_VB_AI_BASE + p * VB_AI_STRIDE + VB_AI_LEVEL_OFF, target)
    end
    applied[p] = target
  end
  vb_applied_sig = sig
  vb_status_note = "T" .. tostring(vb_human_team) .. " lvls=[" ..
                   tostring(applied[0]) .. "," .. tostring(applied[1]) .. "," ..
                   tostring(applied[2]) .. "," .. tostring(applied[3]) .. "]"
  doax2.log("volleyball adversaries updated mode=" .. DIFF_CHOICES[mode] .. " " .. vb_status_note)
end

local function tick_jetski_live(mg_active, mg_id, sig)
  if mg_active == 0 or mg_id ~= 1 then
    jet_live_base = nil
    jet_live_applied_sig = ""
    return
  end

  if jet_live_base == nil then
    local base_tbl = {}
    for k = 1, 3 do
      local rec = ADDR_JET_LIVE_AI + k * JET_LIVE_STRIDE
      local spd = doax2.memory.read_f32(rec + 24)
      local acc = doax2.memory.read_f32(rec + 28)
      if not is_finite(spd) or not is_finite(acc) or spd <= 1.0 then
        return
      end
      base_tbl[k] = {
        spd = spd / cur_jet_spd_scale,
        acc = acc / cur_jet_acc_scale,
      }
    end
    jet_live_base = base_tbl
    jet_live_applied_sig = sig
    return
  end

  if jet_live_applied_sig == sig then
    return
  end

  local mode = enabled.jetski and diff_idx or 2
  local spd_scale, acc_scale = get_jetski_scales(mode)
  for k = 1, 3 do
    local rec = ADDR_JET_LIVE_AI + k * JET_LIVE_STRIDE
    doax2.memory.write_f32(rec + 24, jet_live_base[k].spd * spd_scale)
    doax2.memory.write_f32(rec + 28, jet_live_base[k].acc * acc_scale)
  end
  jet_live_applied_sig = sig
  doax2.log("jetski live CPU racers 1..3 updated mode=" .. DIFF_CHOICES[mode])
end

function on_init()
  local opt_diff = doax2.options.get_string("difficulty", "Chill")
  diff_idx = find_choice_index(DIFF_CHOICES, opt_diff, 1)
  enabled.volleyball = doax2.options.get_bool("volleyball", true)
  enabled.jetski = doax2.options.get_bool("jetski", true)
  enabled.pool_hopping = doax2.options.get_bool("pool_hopping", true)
  enabled.tug_of_war = doax2.options.get_bool("tug_of_war", true)
  enabled.butt_battle = doax2.options.get_bool("butt_battle", true)
  enabled.beach_flags = doax2.options.get_bool("beach_flags", true)

  doax2.log("init difficulty=" .. DIFF_CHOICES[diff_idx])
end

function on_frame(dt)
  diff_idx = doax2.ui.combo("difficulty", "CPU Difficulty", DIFF_CHOICES, diff_idx)
  enabled.volleyball = doax2.ui.checkbox("volleyball", "Beach Volleyball", enabled.volleyball)
  enabled.jetski = doax2.ui.checkbox("jetski", "Marine Race (Jet Ski)", enabled.jetski)
  enabled.pool_hopping = doax2.ui.checkbox("pool_hopping", "Pool Hopping", enabled.pool_hopping)
  enabled.tug_of_war = doax2.ui.checkbox("tug_of_war", "Tug of War", enabled.tug_of_war)
  enabled.butt_battle = doax2.ui.checkbox("butt_battle", "Butt Battle", enabled.butt_battle)
  enabled.beach_flags = doax2.ui.checkbox("beach_flags", "Beach Flags", enabled.beach_flags)

  if not snapshot_ready and not try_capture_vanilla_snapshot() then
    doax2.ui.text("status", "Difficulty: " .. DIFF_CHOICES[diff_idx] .. " | Waiting for guest memory")
    return
  end

  local sig = build_config_sig()
  if sig ~= last_applied_sig then
    apply_all_static_tables()
    last_applied_sig = sig
  end

  local mg_active = doax2.memory.read_u32(ADDR_MINIGAME_ACTIVE) or 0
  local mg_id = doax2.memory.read_u32(ADDR_MINIGAME_ID) or 255
  tick_volleyball_live(mg_active, mg_id, sig)
  tick_jetski_live(mg_active, mg_id, sig)

  doax2.ui.text("status",
                "Difficulty: " .. DIFF_CHOICES[diff_idx] ..
                " | Tables: Ready | VB: " .. vb_status_note)
end
