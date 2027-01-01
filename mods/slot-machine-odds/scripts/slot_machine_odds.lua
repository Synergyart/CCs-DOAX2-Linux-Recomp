local WEIGHT_PTRS_ADDR = 0x82D69168
local COMBO_PTRS_ADDR = 0x82D69144
local WEIGHT_SENTINEL = 39321
local COMBO_SENTINEL = 153
local CASINO_ACTIVE_ADDR = 0x82E22540
local CASINO_MODE_ADDR = 0x82E22544
local SLOT_SPINS_BASE = 0x83A8D56C
local SLOT_LAST_MULT_ADDR = 0x83A8D5B4
local SLOT_LAST_COMBO_ADDR = 0x83A8D602
local SLOT_MACHINE_ADDR = 0x83A8D603

local PRESET_NAMES = {
  "Boosted",
  "Lucky",
  "Jackpot Fever",
  "Vanilla",
}

local FOCUS_NAMES = {
  "Top Jackpots (3-Girl & 777)",
  "Top Jackpot Only (Tier 1)",
  "Second Jackpot Only (Tier 2)",
  "All Positive Wins",
}

local MACHINE_NAMES = {
  [0] = "Ayane",
  [1] = "Kokoro",
  [2] = "Lisa",
  [3] = "Christie",
  [4] = "Lei Fang",
  [5] = "Helena",
  [6] = "Hitomi",
  [7] = "Tina",
  [8] = "Kasumi",
}

local PRESET_RATES = {
  [1] = { hi = 42, lo = 38 },
  [2] = { hi = 70, lo = 66 },
  [3] = { hi = 95, lo = 92 },
}

local state = {
  preset_idx = 1,
  focus_idx = 1,
  suppress_penalties = true,
  applied_key = "",
  machines = nil,
}

local function find_choice_index(list, value, fallback)
  for i = 1, #list do
    if list[i] == value then
      return i
    end
  end
  return fallback
end

local function to_s32(u)
  if u == nil then
    return 0
  end
  if u >= 0x80000000 then
    return u - 0x100000000
  end
  return u
end

local function valid_data_ptr(ptr)
  return ptr ~= nil and ptr >= 0x82A80000 and ptr < 0x83E90000
end

local function snapshot_vanilla_tables()
  local machines = {}
  for m = 0, 8 do
    local wgt_ptr = doax2.memory.read_u32(WEIGHT_PTRS_ADDR + m * 4)
    local cmb_ptr = doax2.memory.read_u32(COMBO_PTRS_ADDR + m * 4)
    if not valid_data_ptr(wgt_ptr) or not valid_data_ptr(cmb_ptr) then
      return nil
    end
    local w_sent = doax2.memory.read_u32(wgt_ptr + 9 * 8)
    local c_sent = doax2.memory.read_u32(cmb_ptr + 9 * 24)
    if w_sent ~= WEIGHT_SENTINEL or c_sent ~= COMBO_SENTINEL then
      return nil
    end
    local entries = {}
    for c = 0, 8 do
      local w = doax2.memory.read_u32(wgt_ptr + c * 8)
      local fp = doax2.memory.read_u32(wgt_ptr + c * 8 + 4)
      local raw_payout = doax2.memory.read_u32(cmb_ptr + c * 24 + 16)
      if w == nil or fp == nil or raw_payout == nil then
        return nil
      end
      entries[c] = {
        weight = w,
        fixed_pct = fp,
        payout = to_s32(raw_payout),
      }
    end
    machines[m] = {
      wgt_ptr = wgt_ptr,
      entries = entries,
    }
  end
  return machines
end

local function restore_vanilla_tables()
  if state.machines == nil then
    return false
  end
  for m = 0, 8 do
    local mach = state.machines[m]
    if doax2.memory.read_u32(mach.wgt_ptr + 9 * 8) == WEIGHT_SENTINEL then
      for c = 0, 8 do
        local orig = mach.entries[c]
        doax2.memory.write_u32(mach.wgt_ptr + c * 8, orig.weight)
        doax2.memory.write_u32(mach.wgt_ptr + c * 8 + 4, orig.fixed_pct)
      end
    end
  end
  return true
end

local function compute_combo_odds(c, orig, hi_pct, lo_pct)
  if orig.payout <= 0 then
    return state.suppress_penalties and 0 or orig.weight, orig.fixed_pct
  end
  if state.focus_idx == 1 then
    if c == 0 then return 48, hi_pct end
    if c == 1 then return 37, hi_pct end
    return 3, lo_pct
  end
  if state.focus_idx == 2 then
    if c == 0 then return 100, hi_pct end
    return 0, orig.fixed_pct
  end
  if state.focus_idx == 3 then
    if c == 1 then return 100, hi_pct end
    return 0, orig.fixed_pct
  end
  if c == 0 then return 22, hi_pct end
  if c == 1 then return 18, hi_pct end
  return orig.weight > 10 and orig.weight or 10, lo_pct
end

local function apply_machine_odds(mach, hi_pct, lo_pct)
  if doax2.memory.read_u32(mach.wgt_ptr + 9 * 8) ~= WEIGHT_SENTINEL then
    return
  end

  local new_w = {}
  local new_fp = {}
  local total_w = 0

  for c = 0, 8 do
    local w, fp = compute_combo_odds(c, mach.entries[c], hi_pct, lo_pct)
    new_w[c] = w
    new_fp[c] = fp
    total_w = total_w + w
  end

  if total_w <= 0 then
    new_w[0] = 100
    new_fp[0] = hi_pct
  end

  for c = 0, 8 do
    doax2.memory.write_u32(mach.wgt_ptr + c * 8, new_w[c])
    doax2.memory.write_u32(mach.wgt_ptr + c * 8 + 4, new_fp[c])
  end
end

local function apply_current_odds()
  if state.machines == nil then
    return
  end
  local key = (state.preset_idx == 4) and "4" or
              (tostring(state.preset_idx) .. ":" .. tostring(state.focus_idx) .. ":" .. tostring(state.suppress_penalties))
  if state.applied_key == key then
    return
  end

  if state.preset_idx == 4 then
    restore_vanilla_tables()
    state.applied_key = key
    doax2.log("restored vanilla odds across all 9 slot machines")
    return
  end

  local rates = PRESET_RATES[state.preset_idx]
  for m = 0, 8 do
    apply_machine_odds(state.machines[m], rates.hi, rates.lo)
  end

  state.applied_key = key
  local m4 = state.machines[4]
  local m5 = state.machines[5]
  local m4_w0 = doax2.memory.read_u32(m4.wgt_ptr) or 0
  local m4_fp0 = doax2.memory.read_u32(m4.wgt_ptr + 4) or 0
  local m5_w1 = doax2.memory.read_u32(m5.wgt_ptr + 8) or 0
  local m5_fp1 = doax2.memory.read_u32(m5.wgt_ptr + 12) or 0
  doax2.log("applied preset=" .. PRESET_NAMES[state.preset_idx] ..
            " focus=" .. FOCUS_NAMES[state.focus_idx] ..
            " suppress_penalties=" .. tostring(state.suppress_penalties) ..
            " m4_c0=(" .. tostring(m4_w0) .. "," .. tostring(m4_fp0) .. "%)" ..
            " m5_c1=(" .. tostring(m5_w1) .. "," .. tostring(m5_fp1) .. "%)")
end

function on_init()
  local opt_preset = doax2.options.get_string("preset", "Boosted")
  local opt_focus = doax2.options.get_string("focus", "Top Jackpots (3-Girl & 777)")
  state.preset_idx = find_choice_index(PRESET_NAMES, opt_preset, 1)
  state.focus_idx = find_choice_index(FOCUS_NAMES, opt_focus, 1)
  state.suppress_penalties = doax2.options.get_bool("suppress_penalties", true)
  doax2.log("initialized preset=" .. PRESET_NAMES[state.preset_idx] ..
            " focus=" .. FOCUS_NAMES[state.focus_idx] ..
            " suppress_penalties=" .. tostring(state.suppress_penalties))
end

function on_frame(dt)
  state.preset_idx = doax2.ui.combo("preset", "Odds Preset", PRESET_NAMES, state.preset_idx)
  state.focus_idx = doax2.ui.combo("focus", "Jackpot Focus", FOCUS_NAMES, state.focus_idx)
  state.suppress_penalties = doax2.ui.checkbox("suppress_penalties", "Suppress Penalty Spins", state.suppress_penalties)

  if state.machines == nil then
    local snapped = snapshot_vanilla_tables()
    if snapped ~= nil then
      state.machines = snapped
      local m4_orig = snapped[4].entries[0]
      local m5_orig = snapped[5].entries[1]
      doax2.log("snapshotted 9 slot machines m4_c0_orig=(" .. tostring(m4_orig.weight) .. "," ..
                tostring(m4_orig.fixed_pct) .. ") m5_c1_orig=(" .. tostring(m5_orig.weight) .. "," ..
                tostring(m5_orig.fixed_pct) .. ")")
    end
  end

  apply_current_odds()

  doax2.ui.text("status", "Preset: " .. PRESET_NAMES[state.preset_idx] .. " | Focus: " .. FOCUS_NAMES[state.focus_idx])

  local in_slots = (doax2.memory.read_u32(CASINO_ACTIVE_ADDR) == 1) and
                   (doax2.memory.read_u32(CASINO_MODE_ADDR) == 4)
  if in_slots then
    local m = doax2.memory.read_u8(SLOT_MACHINE_ADDR) or 4
    if m > 8 then
      m = 4
    end
    local spins = doax2.memory.read_u32(SLOT_SPINS_BASE + m * 4) or 0
    local last_combo = doax2.memory.read_u8(SLOT_LAST_COMBO_ADDR) or 255
    local last_mult = to_s32(doax2.memory.read_u32(SLOT_LAST_MULT_ADDR))
    local res = "Loss"
    if last_combo < 9 then
      res = "Combo #" .. tostring(last_combo) .. " (" .. tostring(last_mult) .. "x)"
    end
    doax2.ui.text("machine", "Machine: " .. MACHINE_NAMES[m] ..
                  " | Spins: " .. tostring(spins) .. " | Last: " .. res)
  else
    doax2.ui.text("machine", "Casino Slots: Idle (enter Casino -> Slot Machines)")
  end
end

function on_unload()
  if restore_vanilla_tables() then
    doax2.log("unloaded and restored vanilla slot odds")
  end
end
