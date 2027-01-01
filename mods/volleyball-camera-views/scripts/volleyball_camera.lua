local VIEW_CHOICES = { "Back View", "In-Game View", "Top View" }
local TOP_STYLE_CHOICES = { "Behind Court", "Broadcast Side" }
local KEY_F6 = 63

local ADDR_MINIGAME_ACTIVE = 0x834204BC
local ADDR_MINIGAME_ID = 0x833B7454
local ADDR_VB_MATCH_ACTIVE = 0x839528D8
local ADDR_VB_PHASE = 0x839528DC
local ADDR_VB_SIDE_FLIP = 0x839528C0
local ADDR_VB_TEAM0_HUMAN = 0x839528FC
local ADDR_VB_TEAM1_HUMAN = 0x8395290C
local ADDR_VB_PLAYERS = 0x833B8520
local PLAYER_STRIDE = 152
local ADDR_VB_BALL = 0x8394E878
local ADDR_PAUSE_A = 0x833B74B1
local ADDR_PAUSE_B = 0x833B8515
local ADDR_PAUSE_C = 0x833B4C68
local ADDR_PAUSE_D = 0x82E2DD3C

local active_view_idx = 1
local last_combo_idx = 1
local active_top_idx = 1
local smoothing = 8.0
local last_dt = 1.0 / 60.0
local last_smooth_frame = -1
local override_active = false
local snap_next = true
local last_side_sign = -1.0
local last_live_state = false
local last_phase = -1

local cur_ex, cur_ey, cur_ez = 0.0, 3.7, -11.2
local cur_tx, cur_ty, cur_tz = 0.0, 1.35, 0.5
local cur_fov = 0.8378

local function clamp(v, lo, hi)
  if v < lo then return lo end
  if v > hi then return hi end
  return v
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

local function lerp(a, b, t)
  return a + (b - a) * t
end

local function check_volleyball_live(cam)
  if not cam or not cam.active then
    return false, -1
  end
  if cam.screen_id ~= 11 or cam.cam_mode ~= 4 then
    return false, -1
  end
  local mg_active = doax2.memory.read_u32(ADDR_MINIGAME_ACTIVE)
  local mg_id = doax2.memory.read_u32(ADDR_MINIGAME_ID)
  if (mg_active or 0) == 0 or mg_id ~= 0 then
    return false, -1
  end
  local match_active = doax2.memory.read_u8(ADDR_VB_MATCH_ACTIVE)
  if (match_active or 0) == 0 then
    return false, -1
  end
  local phase = doax2.memory.read_u32(ADDR_VB_PHASE)
  if phase ~= 2 and phase ~= 3 then
    return false, phase or -1
  end
  local pa = doax2.memory.read_u8(ADDR_PAUSE_A)
  local pb = doax2.memory.read_u8(ADDR_PAUSE_B)
  local pc = doax2.memory.read_u8(ADDR_PAUSE_C)
  local pd = doax2.memory.read_u32(ADDR_PAUSE_D)
  if pa ~= 0 or pb ~= 0 or pc ~= 0 or pd ~= 0 then
    return false, phase
  end
  return true, phase
end

local function compute_human_side_sign()
  local human_p = nil
  local human_team = nil
  for p = 0, 3 do
    local cpu_flag = doax2.memory.read_u8(ADDR_VB_PLAYERS + p * PLAYER_STRIDE)
    if cpu_flag == 0 then
      human_p = p
      human_team = p & 1
      break
    end
  end
  if human_team == nil then
    if doax2.memory.read_u8(ADDR_VB_TEAM0_HUMAN) == 1 then
      human_team = 0
    elseif doax2.memory.read_u8(ADDR_VB_TEAM1_HUMAN) == 1 then
      human_team = 1
    else
      human_team = 0
    end
  end
  local flip = (doax2.memory.read_u32(ADDR_VB_SIDE_FLIP) or 0) & 1
  local side = ((human_team ~ flip) == 0) and -1.0 or 1.0
  if human_p ~= nil then
    local hz = doax2.memory.read_f32(ADDR_VB_PLAYERS + human_p * PLAYER_STRIDE + 20)
    if is_finite(hz) and math.abs(hz) > 0.35 then
      side = (hz < 0.0) and -1.0 or 1.0
    end
  end
  return side
end

local function release_override_if_owned()
  if override_active then
    doax2.camera.clear_override()
    override_active = false
    snap_next = true
  end
end

function on_init()
  local opt_view = doax2.options.get_string("view", "Back View")
  local opt_top = doax2.options.get_string("top_style", "Behind Court")
  local opt_smooth = doax2.options.get_float("smoothing", 8.0)

  active_view_idx = find_choice_index(VIEW_CHOICES, opt_view, 1)
  last_combo_idx = active_view_idx
  active_top_idx = find_choice_index(TOP_STYLE_CHOICES, opt_top, 1)
  if is_finite(opt_smooth) then
    smoothing = clamp(opt_smooth, 1.0, 25.0)
  end

  doax2.log("init view=" .. VIEW_CHOICES[active_view_idx] ..
            " top_style=" .. TOP_STYLE_CHOICES[active_top_idx] ..
            " smoothing=" .. string.format("%.1f", smoothing))
end

function on_frame(dt)
  if is_finite(dt) then
    last_dt = clamp(dt, 0.001, 0.1)
  end

  local ui_view = doax2.ui.combo("view", "Camera View", VIEW_CHOICES, active_view_idx)
  if ui_view ~= last_combo_idx then
    last_combo_idx = ui_view
    active_view_idx = ui_view
    snap_next = true
    doax2.log("view changed (UI) -> " .. VIEW_CHOICES[active_view_idx])
  end

  if doax2.ui.button("cycle_view", "Cycle View (F6)") or doax2.input.was_key_pressed(KEY_F6) then
    active_view_idx = (active_view_idx % #VIEW_CHOICES) + 1
    snap_next = true
    doax2.log("view cycled -> " .. VIEW_CHOICES[active_view_idx])
  end

  local ui_top = doax2.ui.combo("top_style", "Top View Style", TOP_STYLE_CHOICES, active_top_idx)
  if ui_top ~= active_top_idx then
    active_top_idx = ui_top
    snap_next = true
    doax2.log("top_style changed -> " .. TOP_STYLE_CHOICES[active_top_idx])
  end

  smoothing = doax2.ui.slider_float("smoothing", "Camera Smoothing", 1.0, 25.0, smoothing)

  local state_str = last_live_state and "Active" or "Yielded"
  if active_view_idx == 2 then
    state_str = "Vanilla"
  end
  local side_str = (last_side_sign < 0.0) and "-Z" or "+Z"
  doax2.ui.text("status",
                "Active View: " .. VIEW_CHOICES[active_view_idx] ..
                " | Status: " .. state_str ..
                " | Phase: " .. tostring(last_phase) ..
                " | Side: " .. side_str ..
                " | F6: Cycle")
end

function on_camera(cam)
  if active_view_idx == 2 then
    last_live_state = false
    release_override_if_owned()
    return
  end

  local live, phase = check_volleyball_live(cam)
  last_live_state = live
  last_phase = phase
  if not live then
    release_override_if_owned()
    return
  end

  local bx = doax2.memory.read_f32(ADDR_VB_BALL + 0)
  local by = doax2.memory.read_f32(ADDR_VB_BALL + 4)
  local bz = doax2.memory.read_f32(ADDR_VB_BALL + 8)
  if not is_finite(bx) then bx = 0.0 end
  if not is_finite(by) then by = 1.5 end
  if not is_finite(bz) then bz = 0.0 end

  bx = clamp(bx, -3.5, 3.5)
  by = clamp(by, 0.0, 6.0)
  bz = clamp(bz, -6.5, 6.5)

  local s = compute_human_side_sign()
  local ex, ey, ez, tx, ty, tz, fov

  if active_view_idx == 1 then
    if phase == 2 then
      ex = 0.20 * bx
      ey = 3.8
      ez = s * 11.8
      tx = 0.30 * bx
      ty = 1.30 + 0.12 * math.max(0.0, by - 1.5)
      tz = s * 0.5
      fov = 0.8727
    else
      ex = 0.25 * bx
      ey = 3.7
      ez = s * 11.2
      tx = 0.35 * bx
      ty = 1.35 + 0.15 * math.max(0.0, by - 1.5)
      tz = -s * 0.5 + 0.12 * bz
      fov = 0.8378
    end
  elseif active_top_idx == 1 then
    ex = 0.15 * bx
    ey = 13.5
    ez = s * 11.5
    tx = 0.15 * bx
    ty = 0.50
    tz = s * 0.5 + 0.10 * bz
    fov = 0.90
  else
    ex = 11.2
    ey = 11.0
    ez = 0.15 * bz
    tx = 0.15 * bx
    ty = 0.50 + 0.08 * math.max(0.0, by - 1.5)
    tz = 0.15 * bz
    fov = 0.78
  end

  local frame = doax2.game.get_frame_count()
  if snap_next or not override_active or s ~= last_side_sign then
    cur_ex, cur_ey, cur_ez = ex, ey, ez
    cur_tx, cur_ty, cur_tz = tx, ty, tz
    cur_fov = fov
    snap_next = false
    last_side_sign = s
    last_smooth_frame = frame
  elseif frame ~= last_smooth_frame then
    local alpha = 1.0 - math.exp(-smoothing * last_dt)
    cur_ex = lerp(cur_ex, ex, alpha)
    cur_ey = lerp(cur_ey, ey, alpha)
    cur_ez = lerp(cur_ez, ez, alpha)
    cur_tx = lerp(cur_tx, tx, alpha)
    cur_ty = lerp(cur_ty, ty, alpha)
    cur_tz = lerp(cur_tz, tz, alpha)
    cur_fov = lerp(cur_fov, fov, alpha)
    last_smooth_frame = frame
  end

  doax2.camera.set_override({
    eye = { cur_ex, cur_ey, cur_ez },
    target = { cur_tx, cur_ty, cur_tz },
    fov = cur_fov,
    roll = 0.0,
    bypass_collision = false,
    suppress_input = false,
  })
  override_active = true
end
