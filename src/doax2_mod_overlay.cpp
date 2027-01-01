#include "doax2_mod_overlay.h"

#include <imgui.h>
#include <rex/cvar.h>
#include <rex/kernel/xboxkrnl/video.h>
#include <rex/ui/flags.h>
#include <rex/ui/immediate_drawer.h>

#include <algorithm>
#include <array>
#include <cfloat>
#include <cmath>
#include <memory>
#include <mutex>
#include <string>
#include <vector>

#include "doax2_girl_icons.h"
#include "doax2_mod_renderer.h"
#include "doax2_mod_runtime.h"

namespace doax2_mods {

ModControlsDialog::ModControlsDialog(rex::ui::ImGuiDrawer* imgui_drawer)
    : rex::ui::ImGuiDialog(imgui_drawer) {
  GetSpeedModifierOverride(speed_override_enabled_, speed_override_value_);
}

ModControlsDialog::~ModControlsDialog() = default;

void ModControlsDialog::OnDraw(ImGuiIO& io) {
  ImGui::SetNextWindowSize(ImVec2(560.0f, 520.0f), ImGuiCond_FirstUseEver);
  ImGui::SetNextWindowPos(ImVec2(std::max(16.0f, io.DisplaySize.x - 580.0f), 40.0f),
                          ImGuiCond_FirstUseEver);

  bool open = true;
  if (!ImGui::Begin("DOAX2 Mod Controls (F8)", &open)) {
    ImGui::End();
    if (!open) Close();
    return;
  }

  if (ImGui::Button("Reload TOML / Lua / Post-FX / Textures")) {
    RequestHotReload();
  }
  ImGui::SameLine();
  ImGui::Text("Active: %s | Screen: %d | Frame: %llu",
              IsActive() ? "ON" : "OFF",
              GetLastScreenId(),
              static_cast<unsigned long long>(GetLastFrameCount()));

  ImGui::Separator();

  if (ImGui::BeginTabBar("##doax2_mod_tabs")) {
    if (ImGui::BeginTabItem("Mods")) {
      const auto mods = SnapshotLoadedMods();
      if (mods.empty()) {
        ImGui::TextUnformatted("No active mods loaded.");
      } else {
        for (const auto& mod : mods) {
          ImGui::BulletText("#%d %s", mod.priority, mod.id.c_str());
          for (const auto& warn : mod.warnings) {
            ImGui::TextColored(ImVec4(1.0f, 0.85f, 0.3f, 1.0f), "  WARN: %s", warn.c_str());
          }
          for (const auto& err : mod.errors) {
            ImGui::TextColored(ImVec4(1.0f, 0.35f, 0.35f, 1.0f), "  ERR: %s", err.c_str());
          }
        }
      }

      ImGui::Separator();
      ImGui::TextUnformatted("Lua Scripts");
      const auto scripts = SnapshotLuaStatus();
      if (scripts.empty()) {
        ImGui::TextUnformatted("No Lua scripts loaded.");
      } else {
        for (const auto& sc : scripts) {
          if (sc.faulted) {
            ImGui::TextColored(ImVec4(1.0f, 0.35f, 0.35f, 1.0f),
                               "[FAULT] %s/%s: %s",
                               sc.mod_id.c_str(), sc.script_name.c_str(), sc.last_error.c_str());
          } else {
            ImGui::Text("[OK] %s/%s (%.1f KiB)",
                        sc.mod_id.c_str(), sc.script_name.c_str(),
                        double(sc.memory_bytes) / 1024.0);
          }
        }
      }

      const auto plugins = SnapshotPluginStatus();
      if (!plugins.empty()) {
        ImGui::Separator();
        ImGui::TextUnformatted("Native Plugins");
        for (const auto& pl : plugins) {
          ImGui::Text("[%s] %s:%s (%s)",
                      pl.loaded ? "LOADED" : "SKIPPED",
                      pl.mod_id.c_str(), pl.rel_path.c_str(), pl.status_message.c_str());
        }
      }
      ImGui::EndTabItem();
    }

    if (ImGui::BeginTabItem("Photo Studio")) {
      const CameraLiveState live = GetCameraLiveSnapshot();
      ImGui::Text("Live Camera: %s | Mode: %u | Index: %u",
                  live.active ? "Active" : "Idle", live.cam_mode, live.cam_index);
      ImGui::Text("Eye: (%.3f, %.3f, %.3f)  Target: (%.3f, %.3f, %.3f)",
                  live.eye[0], live.eye[1], live.eye[2],
                  live.target[0], live.target[1], live.target[2]);
      ImGui::Text("FOV: %.3f rad  Roll: %.3f rad  Clip: %.3f..%.1f",
                  live.fov, live.roll, live.near_clip, live.far_clip);

      ImGui::Separator();
      CameraOverrideState ov = GetCameraOverrideSnapshot();
      bool changed = false;
      changed |= ImGui::Checkbox("Enable Camera Override", &ov.enabled);
      ImGui::SameLine();
      if (ImGui::Button("Copy Live Pose")) {
        ov.eye = live.eye;
        ov.target = live.target;
        ov.fov = live.fov;
        ov.roll = live.roll;
        ov.near_clip = live.near_clip;
        ov.far_clip = live.far_clip;
        ov.override_eye = true;
        ov.override_target = true;
        ov.override_fov = true;
        ov.override_roll = true;
        ov.override_clip = true;
        changed = true;
      }

      changed |= ImGui::Checkbox("Bypass Camera Collision", &ov.bypass_collision);
      ImGui::SameLine();
      changed |= ImGui::Checkbox("Suppress Guest Camera Sticks", &ov.suppress_guest_input);

      changed |= ImGui::Checkbox("Override Eye", &ov.override_eye);
      if (ov.override_eye) {
        changed |= ImGui::DragFloat3("Eye XYZ", ov.eye.data(), 0.05f);
      }
      changed |= ImGui::Checkbox("Override Target", &ov.override_target);
      if (ov.override_target) {
        changed |= ImGui::DragFloat3("Target XYZ", ov.target.data(), 0.05f);
      }
      changed |= ImGui::Checkbox("Override FOV", &ov.override_fov);
      if (ov.override_fov) {
        changed |= ImGui::SliderFloat("FOV (rad)", &ov.fov, 0.20f, 2.00f);
      }
      changed |= ImGui::Checkbox("Override Roll", &ov.override_roll);
      if (ov.override_roll) {
        changed |= ImGui::SliderFloat("Roll (rad)", &ov.roll, -3.14159f, 3.14159f);
      }
      changed |= ImGui::Checkbox("Override Near/Far Clip", &ov.override_clip);
      if (ov.override_clip) {
        changed |= ImGui::SliderFloat("Near Clip", &ov.near_clip, 0.01f, 5.0f);
        changed |= ImGui::SliderFloat("Far Clip", &ov.far_clip, 100.0f, 10000.0f);
      }
      if (changed) {
        SetCameraOverrideSnapshot(ov);
      }

      ImGui::Separator();
      bool speed_changed = false;
      speed_changed |= ImGui::Checkbox("Override Game Speed (0x834262A4)", &speed_override_enabled_);
      if (speed_override_enabled_) {
        speed_changed |= ImGui::SliderFloat("Speed Multiplier", &speed_override_value_, 0.0f, 2.0f);
        if (ImGui::Button("Pause (0.0)")) {
          speed_override_value_ = 0.0f;
          speed_changed = true;
        }
        ImGui::SameLine();
        if (ImGui::Button("Slow-Mo (0.25)")) {
          speed_override_value_ = 0.25f;
          speed_changed = true;
        }
        ImGui::SameLine();
        if (ImGui::Button("Normal (1.0)")) {
          speed_override_value_ = 1.0f;
          speed_changed = true;
        }
      }
      if (speed_changed) {
        SetSpeedModifierOverride(speed_override_enabled_, speed_override_value_);
      }

      ImGui::Separator();
      const auto bookmarks = ListCameraBookmarks();
      if (!bookmarks.empty()) {
        if (selected_bookmark_ >= int(bookmarks.size())) {
          selected_bookmark_ = 0;
        }
        if (ImGui::BeginCombo("Camera Bookmark", bookmarks[size_t(selected_bookmark_)].name.c_str())) {
          for (int i = 0; i < int(bookmarks.size()); ++i) {
            const bool sel = (i == selected_bookmark_);
            if (ImGui::Selectable(bookmarks[size_t(i)].name.c_str(), sel)) {
              selected_bookmark_ = i;
            }
            if (sel) ImGui::SetItemDefaultFocus();
          }
          ImGui::EndCombo();
        }
        ImGui::SameLine();
        if (ImGui::Button("Apply")) {
          ApplyCameraBookmark(bookmarks[size_t(selected_bookmark_)].name);
        }
      }
      ImGui::InputText("Bookmark Name", bookmark_name_, sizeof(bookmark_name_));
      ImGui::SameLine();
      if (ImGui::Button("Save Pose")) {
        SaveCameraBookmark(bookmark_name_);
      }

      ImGui::Separator();
      ImGui::InputText("Photo Tag", photo_tag_, sizeof(photo_tag_));
      ImGui::SameLine();
      if (ImGui::Button("Capture Hi-Res Photo")) {
        RequestStudioPhotoCapture(photo_tag_);
      }
      ImGui::EndTabItem();
    }

    if (ImGui::BeginTabItem("Script Controls")) {
      auto controls = SnapshotLuaControls();
      if (controls.empty()) {
        ImGui::TextUnformatted("No Lua script UI controls registered.");
      } else {
        std::string current_mod;
        for (auto& ctrl : controls) {
          if (ctrl.mod_id != current_mod) {
            current_mod = ctrl.mod_id;
            ImGui::Separator();
            ImGui::TextColored(ImVec4(0.4f, 0.85f, 1.0f, 1.0f), "%s", current_mod.c_str());
          }
          ImGui::PushID((ctrl.mod_id + ":" + ctrl.key).c_str());
          bool updated = false;
          switch (ctrl.kind) {
            case LuaUiControl::Kind::kCheckbox:
              updated = ImGui::Checkbox(ctrl.label.c_str(), &ctrl.bool_val);
              break;
            case LuaUiControl::Kind::kFloatSlider:
              updated = ImGui::SliderFloat(ctrl.label.c_str(), &ctrl.float_val,
                                           ctrl.min_val, ctrl.max_val);
              break;
            case LuaUiControl::Kind::kIntSlider:
              updated = ImGui::SliderInt(ctrl.label.c_str(), &ctrl.int_val,
                                         ctrl.min_int, ctrl.max_int);
              break;
            case LuaUiControl::Kind::kCombo: {
              if (!ctrl.combo_items.empty()) {
                int zero_idx = std::clamp(ctrl.int_val - 1, 0, int(ctrl.combo_items.size()) - 1);
                if (ImGui::BeginCombo(ctrl.label.c_str(),
                                      ctrl.combo_items[size_t(zero_idx)].c_str())) {
                  for (int i = 0; i < int(ctrl.combo_items.size()); ++i) {
                    const bool sel = (i == zero_idx);
                    if (ImGui::Selectable(ctrl.combo_items[size_t(i)].c_str(), sel)) {
                      ctrl.int_val = i + 1;
                      updated = true;
                    }
                    if (sel) ImGui::SetItemDefaultFocus();
                  }
                  ImGui::EndCombo();
                }
              }
              break;
            }
            case LuaUiControl::Kind::kButton:
              if (ImGui::Button(ctrl.label.c_str())) {
                ctrl.button_clicked = true;
                updated = true;
              }
              break;
            case LuaUiControl::Kind::kText:
              ImGui::TextUnformatted(ctrl.text_val.c_str());
              break;
          }
          ImGui::PopID();
          if (updated) {
            ApplyLuaControlUpdate(ctrl);
          }
        }
      }
      ImGui::EndTabItem();
    }

    if (ImGui::BeginTabItem("Renderer Inspector")) {
      DrawModRendererInspector();
      ImGui::EndTabItem();
    }

    ImGui::EndTabBar();
  }

  ImGui::End();
  if (!open) {
    Close();
  }
}

namespace {

ImU32 ToImColor(float r, float g, float b, float a) {
  const auto c = [](float v) -> int {
    return int(std::clamp(v, 0.0f, 1.0f) * 255.0f + 0.5f);
  };
  return IM_COL32(c(r), c(g), c(b), c(a));
}

ImU32 ToImColor(const std::array<float, 4>& rgba, float alpha_mul) {
  return ToImColor(rgba[0], rgba[1], rgba[2], rgba[3] * alpha_mul);
}

std::array<float, 3> XboxButtonRgb(HudButtonType button) {
  switch (button) {
    case HudButtonType::kA:
      return {0.133f, 0.773f, 0.369f};
    case HudButtonType::kB:
      return {0.937f, 0.267f, 0.267f};
    case HudButtonType::kX:
      return {0.231f, 0.510f, 0.965f};
    case HudButtonType::kY:
      return {0.918f, 0.702f, 0.031f};
    default:
      return {0.278f, 0.333f, 0.412f};
  }
}

const char* ShoulderButtonText(HudButtonType button) {
  switch (button) {
    case HudButtonType::kLB: return "LB";
    case HudButtonType::kRB: return "RB";
    case HudButtonType::kLT: return "LT";
    case HudButtonType::kRT: return "RT";
    default: return "";
  }
}

void DrawStrokeWithShadow(ImDrawList* dl, ImVec2 a, ImVec2 b, float thickness, float ui_scale,
                          float alpha) {
  const ImVec2 off(1.0f * ui_scale, 1.5f * ui_scale);
  dl->AddLine(ImVec2(a.x + off.x, a.y + off.y), ImVec2(b.x + off.x, b.y + off.y),
              ToImColor(0.0f, 0.0f, 0.0f, 0.55f * alpha), thickness + 1.4f * ui_scale);
  dl->AddLine(a, b, ToImColor(1.0f, 1.0f, 1.0f, alpha), thickness);
}

void DrawPolylineWithShadow(ImDrawList* dl, const ImVec2* pts, int count, float thickness,
                            float ui_scale, float alpha) {
  const int n = std::min(count, 16);
  ImVec2 shadow_pts[16];
  const ImVec2 off(1.0f * ui_scale, 1.5f * ui_scale);
  for (int i = 0; i < n; ++i) {
    shadow_pts[i] = ImVec2(pts[i].x + off.x, pts[i].y + off.y);
  }
  dl->AddPolyline(shadow_pts, n, ToImColor(0.0f, 0.0f, 0.0f, 0.55f * alpha),
                  ImDrawFlags_None, thickness + 1.4f * ui_scale);
  dl->AddPolyline(pts, n, ToImColor(1.0f, 1.0f, 1.0f, alpha), ImDrawFlags_None, thickness);
}

void DrawVectorButtonGlyph(ImDrawList* dl, ImVec2 c, float r, HudButtonType button, float ui_scale,
                           float alpha) {
  const float w = std::max(2.0f * ui_scale, r * 0.19f);
  switch (button) {
    case HudButtonType::kA: {
      const ImVec2 apex(c.x, c.y - 0.42f * r);
      const ImVec2 bl(c.x - 0.34f * r, c.y + 0.42f * r);
      const ImVec2 br(c.x + 0.34f * r, c.y + 0.42f * r);
      const ImVec2 cl(c.x - 0.21f * r, c.y + 0.14f * r);
      const ImVec2 cr(c.x + 0.21f * r, c.y + 0.14f * r);
      const ImVec2 legs[3] = {bl, apex, br};
      DrawPolylineWithShadow(dl, legs, 3, w, ui_scale, alpha);
      DrawStrokeWithShadow(dl, cl, cr, w * 0.92f, ui_scale, alpha);
      break;
    }
    case HudButtonType::kB: {
      const float lx = c.x - 0.24f * r;
      const ImVec2 stem_top(lx, c.y - 0.42f * r);
      const ImVec2 stem_bot(lx, c.y + 0.42f * r);
      const ImVec2 top_loop[7] = {
          stem_top,
          ImVec2(c.x + 0.08f * r, c.y - 0.42f * r),
          ImVec2(c.x + 0.24f * r, c.y - 0.34f * r),
          ImVec2(c.x + 0.27f * r, c.y - 0.21f * r),
          ImVec2(c.x + 0.22f * r, c.y - 0.08f * r),
          ImVec2(c.x + 0.08f * r, c.y - 0.02f * r),
          ImVec2(lx, c.y - 0.02f * r),
      };
      const ImVec2 bot_loop[7] = {
          ImVec2(lx, c.y - 0.02f * r),
          ImVec2(c.x + 0.11f * r, c.y - 0.02f * r),
          ImVec2(c.x + 0.28f * r, c.y + 0.07f * r),
          ImVec2(c.x + 0.31f * r, c.y + 0.21f * r),
          ImVec2(c.x + 0.25f * r, c.y + 0.35f * r),
          ImVec2(c.x + 0.10f * r, c.y + 0.42f * r),
          stem_bot,
      };
      DrawStrokeWithShadow(dl, stem_top, stem_bot, w, ui_scale, alpha);
      DrawPolylineWithShadow(dl, top_loop, 7, w * 0.94f, ui_scale, alpha);
      DrawPolylineWithShadow(dl, bot_loop, 7, w * 0.94f, ui_scale, alpha);
      break;
    }
    case HudButtonType::kX: {
      DrawStrokeWithShadow(dl, ImVec2(c.x - 0.30f * r, c.y - 0.38f * r),
                           ImVec2(c.x + 0.30f * r, c.y + 0.38f * r), w, ui_scale, alpha);
      DrawStrokeWithShadow(dl, ImVec2(c.x + 0.30f * r, c.y - 0.38f * r),
                           ImVec2(c.x - 0.30f * r, c.y + 0.38f * r), w, ui_scale, alpha);
      break;
    }
    case HudButtonType::kY: {
      const ImVec2 mid(c.x, c.y + 0.02f * r);
      const ImVec2 v_pts[3] = {
          ImVec2(c.x - 0.33f * r, c.y - 0.40f * r),
          mid,
          ImVec2(c.x + 0.33f * r, c.y - 0.40f * r),
      };
      DrawPolylineWithShadow(dl, v_pts, 3, w, ui_scale, alpha);
      DrawStrokeWithShadow(dl, mid, ImVec2(c.x, c.y + 0.44f * r), w, ui_scale, alpha);
      break;
    }
    default: {
      const char* txt = ShoulderButtonText(button);
      ImFont* font = ImGui::GetFont();
      const float fsz = std::clamp(r * 0.92f, 10.0f, 36.0f);
      const ImVec2 tsz = font->CalcTextSizeA(fsz, FLT_MAX, 0.0f, txt);
      const ImVec2 pos(c.x - tsz.x * 0.5f, c.y - tsz.y * 0.5f);
      dl->AddText(font, fsz, ImVec2(pos.x + 1.0f * ui_scale, pos.y + 1.0f * ui_scale),
                  ToImColor(0.0f, 0.0f, 0.0f, 0.65f * alpha), txt);
      dl->AddText(font, fsz, pos, ToImColor(1.0f, 1.0f, 1.0f, alpha), txt);
      break;
    }
  }
}

void DrawChevronTriangle(ImDrawList* dl, ImVec2 center, float size, bool up, ImU32 fill_col,
                         ImU32 border_col, float ui_scale) {
  const float half_w = size * 0.78f;
  const float half_h = size * 0.52f;
  const ImVec2 p0 = up ? ImVec2(center.x, center.y - half_h) : ImVec2(center.x, center.y + half_h);
  const ImVec2 p1 = up ? ImVec2(center.x - half_w, center.y + half_h)
                       : ImVec2(center.x - half_w, center.y - half_h);
  const ImVec2 p2 = up ? ImVec2(center.x + half_w, center.y + half_h)
                       : ImVec2(center.x + half_w, center.y - half_h);
  dl->AddTriangleFilled(p0, p1, p2, fill_col);
  dl->AddTriangle(p0, p1, p2, border_col, std::max(1.2f, 1.6f * ui_scale));
}

void DrawHudTextCommand(ImDrawList* dl, const HudCommand& cmd, ImVec2 pos, float ui_scale) {
  ImFont* font = ImGui::GetFont();
  const float fsz = std::clamp(cmd.radius * ui_scale, 10.0f, 48.0f);
  const ImVec2 tsz = font->CalcTextSizeA(fsz, FLT_MAX, 0.0f, cmd.text.c_str(),
                                         cmd.text.c_str() + cmd.text.size());
  ImVec2 draw_pos = pos;
  if (cmd.align == HudTextAlign::kCenter) {
    draw_pos.x -= tsz.x * 0.5f;
  } else if (cmd.align == HudTextAlign::kRight) {
    draw_pos.x -= tsz.x;
  }
  draw_pos.y -= tsz.y * 0.5f;

  if (cmd.bg_alpha > 0.01f) {
    const float pad_x = 7.0f * ui_scale;
    const float pad_y = 3.0f * ui_scale;
    dl->AddRectFilled(ImVec2(draw_pos.x - pad_x, draw_pos.y - pad_y),
                      ImVec2(draw_pos.x + tsz.x + pad_x, draw_pos.y + tsz.y + pad_y),
                      ToImColor(0.06f, 0.09f, 0.16f, cmd.bg_alpha * cmd.alpha), 5.0f * ui_scale);
  }
  if (cmd.shadow) {
    dl->AddText(font, fsz, ImVec2(draw_pos.x + 1.2f * ui_scale, draw_pos.y + 1.4f * ui_scale),
                ToImColor(0.0f, 0.0f, 0.0f, 0.80f * cmd.alpha),
                cmd.text.c_str(), cmd.text.c_str() + cmd.text.size());
  }
  dl->AddText(font, fsz, draw_pos, ToImColor(cmd.color, cmd.alpha),
              cmd.text.c_str(), cmd.text.c_str() + cmd.text.size());
}

void DrawXboxButtonCommand(ImDrawList* dl, const HudCommand& cmd, ImVec2 center, float ui_scale) {
  const float r = cmd.radius * cmd.scale * ui_scale;
  const auto rgb = XboxButtonRgb(cmd.button);
  const float a = cmd.alpha;

  if (cmd.pulse > 0.01f) {
    const float ring_r = r + (3.5f + 5.5f * cmd.pulse) * ui_scale;
    dl->AddCircle(center, ring_r, ToImColor(rgb[0], rgb[1], rgb[2], a * (0.25f + 0.55f * cmd.pulse)),
                  32, 2.4f * ui_scale);
  }

  dl->AddCircleFilled(ImVec2(center.x, center.y + 2.0f * ui_scale), r + 2.6f * ui_scale,
                      ToImColor(0.0f, 0.0f, 0.0f, 0.45f * a), 32);
  dl->AddCircleFilled(center, r + 2.2f * ui_scale, ToImColor(0.05f, 0.07f, 0.11f, 0.90f * a), 32);
  dl->AddCircleFilled(center, r, ToImColor(rgb[0], rgb[1], rgb[2], a), 32);

  dl->AddCircleFilled(ImVec2(center.x, center.y - r * 0.28f), r * 0.62f,
                      ToImColor(1.0f, 1.0f, 1.0f, 0.22f * a), 24);
  dl->AddCircle(center, r - 0.6f * ui_scale, ToImColor(1.0f, 1.0f, 1.0f, 0.45f * a), 32,
                std::max(1.0f, 1.4f * ui_scale));

  DrawVectorButtonGlyph(dl, center, r, cmd.button, ui_scale, a);

  if (cmd.chevron) {
    const float chev_sz = std::max(7.0f * ui_scale, r * 0.48f);
    const ImVec2 chev_c(center.x, center.y + r + chev_sz * 0.85f + 2.0f * ui_scale);
    DrawChevronTriangle(dl, chev_c, chev_sz, false,
                        ToImColor(rgb[0], rgb[1], rgb[2], a),
                        ToImColor(0.05f, 0.07f, 0.11f, 0.92f * a), ui_scale);
  }

  if (!cmd.text.empty()) {
    ImFont* font = ImGui::GetFont();
    const float fsz = std::clamp(13.0f * cmd.scale * ui_scale, 10.0f, 26.0f);
    const ImVec2 tsz = font->CalcTextSizeA(fsz, FLT_MAX, 0.0f, cmd.text.c_str(),
                                           cmd.text.c_str() + cmd.text.size());
    const float pad_x = 6.0f * cmd.scale * ui_scale;
    const float pad_y = 2.5f * cmd.scale * ui_scale;
    const float pill_w = tsz.x + pad_x * 2.0f;
    const float pill_h = tsz.y + pad_y * 2.0f;
    const ImVec2 pmin(center.x - pill_w * 0.5f, center.y - r - pill_h - 4.5f * ui_scale);
    const ImVec2 pmax(pmin.x + pill_w, pmin.y + pill_h);
    dl->AddRectFilled(pmin, pmax, ToImColor(0.06f, 0.09f, 0.16f, 0.88f * a), 5.0f * ui_scale);
    dl->AddRect(pmin, pmax, ToImColor(rgb[0], rgb[1], rgb[2], 0.95f * a), 5.0f * ui_scale,
                ImDrawFlags_None, std::max(1.0f, 1.4f * ui_scale));
    const ImVec2 tpos(pmin.x + pad_x, pmin.y + pad_y);
    dl->AddText(font, fsz, ImVec2(tpos.x + 1.0f * ui_scale, tpos.y + 1.0f * ui_scale),
                ToImColor(0.0f, 0.0f, 0.0f, 0.75f * a),
                cmd.text.c_str(), cmd.text.c_str() + cmd.text.size());
    dl->AddText(font, fsz, tpos, ToImColor(1.0f, 1.0f, 1.0f, a),
                cmd.text.c_str(), cmd.text.c_str() + cmd.text.size());
  }
}

class ModHudIconCache {
 public:
  void SetResources(rex::ui::ImmediateDrawer* immediate_drawer,
                    const std::filesystem::path& game_data_root) {
    std::lock_guard lock(mutex_);
    if (immediate_drawer) {
      immediate_drawer_ = immediate_drawer;
    }
    if (!game_data_root.empty() && game_data_root != game_data_root_) {
      game_data_root_ = game_data_root;
      spr_afs_path_.clear();
      spr_path_resolved_ = false;
      attempted_.fill(false);
    }
  }

  rex::ui::ImmediateTexture* GetOrLoad(uint8_t girl_id, uint8_t expression) {
    if (girl_id >= kGirlIconCount || expression >= kGirlIconExpressionCount) {
      return nullptr;
    }
    const size_t slot = size_t(girl_id) * size_t(kGirlIconExpressionCount) + size_t(expression);
    rex::ui::ImmediateDrawer* drawer = nullptr;
    std::filesystem::path spr_path;
    {
      std::lock_guard lock(mutex_);
      if (attempted_[slot]) {
        return textures_[slot].get();
      }
      if (!immediate_drawer_ || game_data_root_.empty()) {
        return nullptr;
      }
      if (!spr_path_resolved_) {
        spr_afs_path_ = FindSprAfsPath(game_data_root_);
        spr_path_resolved_ = true;
      }
      attempted_[slot] = true;
      drawer = immediate_drawer_;
      spr_path = spr_afs_path_;
    }

    if (spr_path.empty()) {
      return nullptr;
    }
    DecodedGirlIcon icon;
    if (!LoadGirlFaceIconFromSprAfs(spr_path, girl_id, expression, icon)) {
      return nullptr;
    }
    auto tex = drawer->CreateTexture(icon.width, icon.height,
                                     rex::ui::ImmediateTextureFilter::kLinear, false,
                                     icon.rgba.data());
    std::lock_guard lock(mutex_);
    if (drawer != immediate_drawer_) {
      return nullptr;
    }
    textures_[slot] = std::move(tex);
    return textures_[slot].get();
  }

  void Clear() {
    std::array<std::unique_ptr<rex::ui::ImmediateTexture>,
               size_t(kGirlIconCount) * size_t(kGirlIconExpressionCount)>
        to_release;
    {
      std::lock_guard lock(mutex_);
      to_release.swap(textures_);
      attempted_.fill(false);
      immediate_drawer_ = nullptr;
      spr_afs_path_.clear();
      spr_path_resolved_ = false;
    }
  }

 private:
  std::mutex mutex_;
  rex::ui::ImmediateDrawer* immediate_drawer_ = nullptr;
  std::filesystem::path game_data_root_;
  std::filesystem::path spr_afs_path_;
  bool spr_path_resolved_ = false;
  std::array<std::unique_ptr<rex::ui::ImmediateTexture>,
             size_t(kGirlIconCount) * size_t(kGirlIconExpressionCount)>
      textures_;
  std::array<bool, size_t(kGirlIconCount) * size_t(kGirlIconExpressionCount)> attempted_{};
};

ModHudIconCache& HudIconCache() {
  static ModHudIconCache cache;
  return cache;
}

float ResolveGuestDisplayAspect() {
  rex::system::X_VIDEO_MODE mode{};
  rex::kernel::xboxkrnl::VdQueryVideoMode(&mode);
  const uint32_t dw = static_cast<uint32_t>(mode.display_width);
  const uint32_t dh = static_cast<uint32_t>(mode.display_height);
  if (dw > 0u && dh > 0u) {
    const float aspect = float(dw) / float(dh);
    if (std::isfinite(aspect) && aspect > 0.5f && aspect < 4.0f) {
      return aspect;
    }
  }
  return 16.0f / 9.0f;
}

void DrawHudRectCommand(ImDrawList* dl, const HudCommand& cmd, const GuestViewportRect& vp,
                        ImVec2 pos, float ui_scale) {
  const float w = cmd.nw * vp.width;
  const float h = cmd.nh * vp.height;
  ImVec2 pmin = pos;
  if (cmd.align == HudTextAlign::kCenter) {
    pmin.x -= w * 0.5f;
    pmin.y -= h * 0.5f;
  } else if (cmd.align == HudTextAlign::kLeft) {
    pmin.y -= h * 0.5f;
  } else if (cmd.align == HudTextAlign::kRight) {
    pmin.x -= w;
    pmin.y -= h * 0.5f;
  }
  const ImVec2 pmax(pmin.x + w, pmin.y + h);
  const float rounding = cmd.rounding * ui_scale;
  if (cmd.alpha > 0.005f) {
    dl->AddRectFilled(pmin, pmax, ToImColor(cmd.color, cmd.alpha), rounding);
  }
  if (cmd.border_alpha > 0.005f && cmd.thickness > 0.01f) {
    dl->AddRect(pmin, pmax, ToImColor(cmd.border_color, cmd.border_alpha), rounding,
                ImDrawFlags_None, std::max(0.5f, cmd.thickness * ui_scale));
  }
}

void DrawGirlIconCommand(ImDrawList* dl, const HudCommand& cmd, ImVec2 pos, float ui_scale) {
  const float h = cmd.radius * ui_scale;
  const float w = h * kGirlIconNaturalAspect;
  ImVec2 pmin(pos.x - w * 0.5f, pos.y - h * 0.5f);
  if (cmd.align == HudTextAlign::kLeft) {
    pmin.x = pos.x;
  } else if (cmd.align == HudTextAlign::kRight) {
    pmin.x = pos.x - w;
  }
  const ImVec2 pmax(pmin.x + w, pmin.y + h);
  const ImVec2 center((pmin.x + pmax.x) * 0.5f, (pmin.y + pmax.y) * 0.5f);

  rex::ui::ImmediateTexture* tex = HudIconCache().GetOrLoad(cmd.girl_id, cmd.expression);
  if (tex) {
    dl->AddImage(reinterpret_cast<ImTextureID>(tex), pmin, pmax, ImVec2(0.0f, 0.0f),
                 ImVec2(1.0f, 1.0f), ToImColor(1.0f, 1.0f, 1.0f, cmd.alpha));
  } else {
    const auto rgb = GetGirlFallbackRgb(cmd.girl_id);
    const float rx = w * 0.46f;
    const float ry = h * 0.46f;
    dl->AddEllipseFilled(ImVec2(center.x, center.y + 1.5f * ui_scale),
                         ImVec2(rx + 1.5f * ui_scale, ry + 1.5f * ui_scale),
                         ToImColor(0.0f, 0.0f, 0.0f, 0.50f * cmd.alpha), 0.0f, 28);
    dl->AddEllipseFilled(center, ImVec2(rx, ry),
                         ToImColor(rgb[0], rgb[1], rgb[2], cmd.alpha), 0.0f, 28);
    dl->AddEllipse(center, ImVec2(rx, ry), ToImColor(1.0f, 1.0f, 1.0f, 0.75f * cmd.alpha), 0.0f,
                   28, std::max(1.0f, 1.2f * ui_scale));
    const char* init = GetGirlFallbackInitials(cmd.girl_id);
    ImFont* font = ImGui::GetFont();
    const float fsz = std::clamp(h * 0.42f, 9.0f, 36.0f);
    const ImVec2 tsz = font->CalcTextSizeA(fsz, FLT_MAX, 0.0f, init);
    const ImVec2 tpos(center.x - tsz.x * 0.5f, center.y - tsz.y * 0.5f);
    dl->AddText(font, fsz, ImVec2(tpos.x + 1.0f * ui_scale, tpos.y + 1.0f * ui_scale),
                ToImColor(0.0f, 0.0f, 0.0f, 0.85f * cmd.alpha), init);
    dl->AddText(font, fsz, tpos, ToImColor(1.0f, 1.0f, 1.0f, cmd.alpha), init);
  }

  if (cmd.border_alpha > 0.005f && cmd.thickness > 0.01f) {
    const float ring_a = cmd.border_alpha * cmd.alpha;
    const float ring_t = std::max(1.0f, cmd.thickness * ui_scale);
    const ImVec2 ring_r(w * 0.475f, h * 0.475f);
    dl->AddEllipse(center, ring_r, ToImColor(0.0f, 0.0f, 0.0f, 0.65f * ring_a), 0.0f, 32,
                   ring_t + 1.4f * ui_scale);
    dl->AddEllipse(center, ring_r, ToImColor(cmd.border_color, ring_a), 0.0f, 32, ring_t);
  }
}

}

void SetHudOverlayResources(rex::ui::ImmediateDrawer* immediate_drawer,
                            const std::filesystem::path& game_data_root) {
  HudIconCache().SetResources(immediate_drawer, game_data_root);
}

void ClearHudOverlayResources() {
  HudIconCache().Clear();
}

ModHudDialog::ModHudDialog(rex::ui::ImGuiDrawer* imgui_drawer)
    : rex::ui::ImGuiDialog(imgui_drawer) {}

ModHudDialog::~ModHudDialog() = default;

void ModHudDialog::OnDraw(ImGuiIO& io) {
  const auto cmds = SnapshotHudCommands();
  if (cmds.empty()) return;

  const bool letterbox = REXCVAR_GET(present_letterbox);
  const GuestViewportRect vp = ComputeGuestViewportRect(
      io.DisplaySize.x, io.DisplaySize.y, letterbox, ResolveGuestDisplayAspect());
  if (vp.width <= 1.0f || vp.height <= 1.0f) return;

  ImDrawList* dl = ImGui::GetBackgroundDrawList();
  if (!dl) return;

  const float ui_scale = std::clamp(vp.height / 720.0f, 0.5f, 4.0f);
  dl->PushClipRect(ImVec2(vp.x, vp.y), ImVec2(vp.x + vp.width, vp.y + vp.height), true);

  for (const auto& cmd : cmds) {
    if (cmd.kind == HudCommandKind::kRect) {
      if (cmd.alpha <= 0.005f && cmd.border_alpha <= 0.005f) continue;
    } else if (cmd.alpha <= 0.005f) {
      continue;
    }
    const ImVec2 pos(vp.x + cmd.nx * vp.width, vp.y + cmd.ny * vp.height);
    switch (cmd.kind) {
      case HudCommandKind::kXboxButton:
        DrawXboxButtonCommand(dl, cmd, pos, ui_scale);
        break;
      case HudCommandKind::kText:
        DrawHudTextCommand(dl, cmd, pos, ui_scale);
        break;
      case HudCommandKind::kCircle: {
        const float r = cmd.radius * ui_scale;
        if (cmd.filled) {
          dl->AddCircleFilled(pos, r, ToImColor(cmd.color, cmd.alpha), 32);
        } else {
          dl->AddCircle(pos, r, ToImColor(cmd.color, cmd.alpha), 32, cmd.thickness * ui_scale);
        }
        break;
      }
      case HudCommandKind::kChevron:
        DrawChevronTriangle(dl, pos, cmd.radius * ui_scale, cmd.pointing_up,
                            ToImColor(cmd.color, cmd.alpha),
                            ToImColor(0.05f, 0.07f, 0.11f, 0.90f * cmd.alpha), ui_scale);
        break;
      case HudCommandKind::kRect:
        DrawHudRectCommand(dl, cmd, vp, pos, ui_scale);
        break;
      case HudCommandKind::kGirlIcon:
        DrawGirlIconCommand(dl, cmd, pos, ui_scale);
        break;
    }
  }

  dl->PopClipRect();
}

}
