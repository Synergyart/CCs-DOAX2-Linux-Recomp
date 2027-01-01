local MINIGAME_ACTIVE_ADDR = 0x834204BC
local MINIGAME_ID_ADDR = 0x833B7454
local PAUSED_ADDR = 0x833B74B1
local PH_STATE_ADDR = 0x83952DE0
local PH_PAD_COUNT_ADDR = 0x83952DE8
local PH_LANE0_BASE = 0x83952E40
local PH_PAD_STRIDE = 160
local PH_START_GATE_ADDR = 0x8395758C
local PH_FINISHED_ADDR = 0x83957598
local PH_CUR_PAD_ADDR = 0x839575CC
local PH_P0_STATUS_ADDR = 0x839575EC

local BUTTON_BY_ID = {
  [0] = "A",
  [1] = "B",
  [2] = "X",
  [3] = "Y",
}

local state = {
  enabled = true,
  lookahead_pads = 3,
  show_action_hint = true,
  badge_scale = 1.0,
  height_offset = 0.22,
  pulse_next = true,
  pulse_time = 0.0,
  logged_active = false,
}

local function read_pad(idx)
  local base = PH_LANE0_BASE + idx * PH_PAD_STRIDE
  local btn_id = doax2.memory.read_u32(base + 8)
  local exists = doax2.memory.read_u32(base + 12)
  if btn_id == nil or exists == nil then
    return nil
  end
  local x = doax2.memory.read_f32(base + 32)
  local y = doax2.memory.read_f32(base + 36)
  local z = doax2.memory.read_f32(base + 40)
  local dx = doax2.memory.read_f32(base + 64)
  local dy = doax2.memory.read_f32(base + 68)
  local dz = doax2.memory.read_f32(base + 72)
  if x == nil or y == nil or z == nil or dx == nil or dy == nil or dz == nil then
    return nil
  end
  return {
    btn = BUTTON_BY_ID[btn_id],
    exists = exists ~= 0,
    x = x + dx,
    y = y + dy,
    z = z + dz,
  }
end

local function is_pad_gap(idx)
  return doax2.memory.read_u32(PH_LANE0_BASE + idx * PH_PAD_STRIDE + 12) == 0
end

local function project_on_screen(x, y, z)
  local vis, nx, ny = doax2.camera.world_to_screen(x, y, z)
  if not vis or nx < 0.02 or nx > 0.98 or ny < 0.04 or ny > 0.96 then
    return nil, nil
  end
  return nx, ny
end

local function is_pool_hopping_live()
  return (doax2.memory.read_u32(MINIGAME_ACTIVE_ADDR) or 0) ~= 0 and
         doax2.memory.read_u32(MINIGAME_ID_ADDR) == 2 and
         doax2.memory.read_u8(PAUSED_ADDR) == 0 and
         doax2.memory.read_u32(PH_STATE_ADDR) == 3 and
         doax2.memory.read_u32(PH_FINISHED_ADDR) == 0 and
         doax2.memory.read_u32(PH_P0_STATUS_ADDR) == 0
end

local function draw_finish_prompt(cur, pad_count, base_alpha)
  local anchor_pad = read_pad(cur)
  if anchor_pad == nil or not anchor_pad.exists then
    return false
  end

  local step_x, step_z = 0.0, 0.0
  local prev1 = cur > 1 and read_pad(cur - 1) or nil
  if prev1 ~= nil and prev1.exists then
    step_x = anchor_pad.x - prev1.x
    step_z = anchor_pad.z - prev1.z
  else
    local prev2 = cur > 2 and read_pad(cur - 2) or nil
    if prev2 ~= nil and prev2.exists then
      step_x = (anchor_pad.x - prev2.x) * 0.5
      step_z = (anchor_pad.z - prev2.z) * 0.5
    end
  end

  local is_single = (cur == pad_count - 1)
  local mult = is_single and 1.0 or 2.0
  local nx, ny = project_on_screen(
      anchor_pad.x + step_x * mult,
      anchor_pad.y + state.height_offset,
      anchor_pad.z + step_z * mult)
  if nx == nil then
    return false
  end

  doax2.hud.draw_text(nx, ny, is_single and "FINISH (TAP)" or "FINISH (HOLD)", {
    size = 18.0 * state.badge_scale,
    color = { 1.0, 0.94, 0.45, 1.0 },
    alpha = base_alpha,
    bg_alpha = 0.82,
  })
  return true
end

local function draw_pad_prompt(k, idx, next1_is_gap, pulse_wave, base_alpha)
  local pad = read_pad(idx)
  if pad == nil or not pad.exists or pad.btn == nil then
    return false, nil
  end
  local nx, ny = project_on_screen(pad.x, pad.y + state.height_offset, pad.z)
  if nx == nil then
    return false, nil
  end

  local sc, alpha, pulse, chevron, label, summary
  if k == 1 then
    sc = state.badge_scale * 1.12
    alpha = base_alpha
    pulse = pulse_wave
    chevron = true
    label = state.show_action_hint and "TAP" or nil
    summary = pad.btn .. " (TAP)"
  elseif k == 2 and next1_is_gap then
    sc = state.badge_scale * 1.15
    alpha = base_alpha
    pulse = pulse_wave
    chevron = true
    label = state.show_action_hint and "HOLD" or nil
    summary = pad.btn .. " (HOLD over gap)"
  elseif k == 2 then
    sc = state.badge_scale * 0.88
    alpha = base_alpha * 0.88
    pulse = 0.0
    chevron = true
    label = state.show_action_hint and "HOLD" or nil
  elseif k == 3 then
    sc = state.badge_scale * 0.72
    alpha = base_alpha * 0.68
    pulse = 0.0
    chevron = false
  else
    sc = state.badge_scale * 0.60
    alpha = base_alpha * 0.50
    pulse = 0.0
    chevron = false
  end

  doax2.hud.draw_xbox_button(nx, ny, pad.btn, {
    radius = 18.0,
    scale = sc,
    alpha = alpha,
    pulse = pulse,
    chevron = chevron,
    label = label,
  })
  return true, summary
end

function on_init()
  state.enabled = doax2.options.get_bool("enabled", true)
  state.lookahead_pads = doax2.options.get_int("lookahead_pads", 3)
  state.show_action_hint = doax2.options.get_bool("show_action_hint", true)
  state.badge_scale = doax2.options.get_float("badge_scale", 1.0)
  state.height_offset = doax2.options.get_float("height_offset", 0.22)
  state.pulse_next = doax2.options.get_bool("pulse_next", true)
  doax2.log("initialized enabled=" .. tostring(state.enabled) ..
            " lookahead=" .. tostring(state.lookahead_pads) ..
            " hints=" .. tostring(state.show_action_hint))
end

function on_frame(dt)
  state.enabled = doax2.ui.checkbox("enabled", "Show Floating Prompts", state.enabled)
  state.lookahead_pads = doax2.ui.slider_int("lookahead_pads", "Lookahead Pads", 1, 4, state.lookahead_pads)
  state.show_action_hint = doax2.ui.checkbox("show_action_hint", "Show TAP / HOLD Hints", state.show_action_hint)
  state.badge_scale = doax2.ui.slider_float("badge_scale", "Badge Scale", 0.6, 1.8, state.badge_scale)
  state.height_offset = doax2.ui.slider_float("height_offset", "Float Height (m)", 0.05, 1.0, state.height_offset)
  state.pulse_next = doax2.ui.checkbox("pulse_next", "Pulse Next Target", state.pulse_next)

  if not state.enabled then
    state.logged_active = false
    doax2.ui.text("status", "Prompts: Disabled")
    return
  end

  if not is_pool_hopping_live() then
    state.logged_active = false
    doax2.ui.text("status", "Pool Hopping: Waiting for active race")
    return
  end

  local pad_count = doax2.memory.read_u32(PH_PAD_COUNT_ADDR) or 0
  local cur = doax2.memory.read_u32(PH_CUR_PAD_ADDR) or 0
  if pad_count < 2 or pad_count > 57 or cur >= pad_count then
    doax2.ui.text("status", "Pool Hopping: Waiting for course pads")
    return
  end

  state.pulse_time = state.pulse_time + (dt or (1.0 / 60.0))
  local pulse_wave = 0.0
  if state.pulse_next then
    pulse_wave = 0.5 + 0.5 * math.sin(state.pulse_time * 7.0)
  end

  local start_gate = doax2.memory.read_u32(PH_START_GATE_ADDR) or 0
  local base_alpha = start_gate > 1 and 0.68 or 1.0

  local next1_is_gap = (cur + 1 < pad_count) and is_pad_gap(cur + 1)
  local drawn = 0
  local next_summary = "FINISH"

  if (cur == pad_count - 1 or (cur == pad_count - 2 and next1_is_gap)) and
     draw_finish_prompt(cur, pad_count, base_alpha) then
    drawn = drawn + 1
  end

  local max_k = state.lookahead_pads
  if next1_is_gap and max_k < 2 then
    max_k = 2
  end

  for k = max_k, 1, -1 do
    local idx = cur + k
    if idx >= 1 and idx < pad_count then
      local ok, summary = draw_pad_prompt(k, idx, next1_is_gap, pulse_wave, base_alpha)
      if ok then
        drawn = drawn + 1
        if summary ~= nil then
          next_summary = summary
        end
      end
    end
  end

  if not state.logged_active and drawn > 0 then
    state.logged_active = true
    doax2.log("active Pool Hopping prompts cur=" .. tostring(cur) .. "/" .. tostring(pad_count) ..
              " drawn=" .. tostring(drawn) .. " next=" .. next_summary)
  end

  doax2.ui.text("status", "Pad " .. tostring(cur) .. "/" .. tostring(pad_count) ..
                " | Next: " .. next_summary .. " | Badges: " .. tostring(drawn))
end
