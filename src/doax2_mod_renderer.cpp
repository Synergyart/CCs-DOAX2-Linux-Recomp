#include "doax2_mod_renderer.h"

#include <imgui.h>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <filesystem>
#include <string>
#include <string_view>
#include <unordered_set>
#include <vector>

#include <rex/cvar.h>
#include <rex/filesystem.h>
#include <rex/graphics/mod_renderer_registry.h>
#include <rex/logging.h>
#include <toml++/toml.hpp>

#include "doax2_mod_runtime.h"
#include "doax2_paths.h"

REXCVAR_DECLARE(bool, doax2_mods_enabled);
REXCVAR_DECLARE(bool, doax2_mods_dump_textures);
REXCVAR_DECLARE(std::string, doax2_mods_dump_dir);
REXCVAR_DECLARE(std::string, doax2_mods_dump_format);
REXCVAR_DECLARE(bool, doax2_mods_postfx_in_photos);
REXCVAR_DECLARE(uint32_t, doax2_mods_vram_budget_mb);

namespace doax2_mods {

namespace {

std::string ToLowerStr(std::string_view s) {
  std::string out(s.size(), '\0');
  for (size_t i = 0; i < s.size(); ++i) {
    const unsigned char c = static_cast<unsigned char>(s[i]);
    out[i] = static_cast<char>((c >= 'A' && c <= 'Z') ? (c - 'A' + 'a') : c);
  }
  return out;
}

bool ParseHex64Prefix(std::string_view stem, uint64_t& out_hash) {
  if (stem.size() < 16u) return false;
  uint64_t acc = 0;
  for (size_t i = 0; i < 16u; ++i) {
    const char ch = stem[i];
    uint8_t d = 0;
    if (ch >= '0' && ch <= '9') d = uint8_t(ch - '0');
    else if (ch >= 'a' && ch <= 'f') d = uint8_t(ch - 'a' + 10);
    else if (ch >= 'A' && ch <= 'F') d = uint8_t(ch - 'A' + 10);
    else return false;
    acc = (acc << 4) | d;
  }
  if (stem.size() > 16u && stem[16] != '_') return false;
  out_hash = acc;
  return true;
}

bool ParseGuestSpirvName(std::string_view stem, uint64_t& out_ucode, uint64_t& out_mod_bits) {
  if (!ParseHex64Prefix(stem, out_ucode)) return false;
  out_mod_bits = rex::graphics::ModRendererRegistry::kAnyShaderModification;
  if (stem.size() > 17u && stem[16] == '_') {
    const std::string_view rest = stem.substr(17u);
    if (rest.size() >= 16u) {
      uint64_t mod_val = 0;
      if (ParseHex64Prefix(rest.substr(0, 16), mod_val)) {
        out_mod_bits = mod_val;
      }
    }
  }
  return true;
}

std::filesystem::path ResolveDumpDirPath() {
  const std::string configured = REXCVAR_GET(doax2_mods_dump_dir);
  if (!configured.empty()) {
    return std::filesystem::path(configured);
  }
  const auto install_root = doax2::ResolveInstallRootFrom(
      rex::filesystem::GetExecutableFolder(), std::filesystem::current_path());
  return install_root / "textures-dump";
}

rex::graphics::ModDumpFormat ResolveDumpFormat() {
  const std::string fmt = ToLowerStr(REXCVAR_GET(doax2_mods_dump_format));
  if (fmt == "dds") {
    return rex::graphics::ModDumpFormat::kRawDds;
  }
  return rex::graphics::ModDumpFormat::kPngAutoDds;
}

void RegisterModTextures(const LoadedModInfo& mod,
                         rex::graphics::ModRendererRegistry& reg,
                         std::unordered_set<uint64_t>& claimed_textures) {
  if (!mod.has_textures) return;
  const auto tex_dir = mod.root_dir / "textures";
  std::error_code ec;
  if (!std::filesystem::is_directory(tex_dir, ec) ||
      !IsPathStrictlyInside(mod.root_dir, tex_dir)) {
    return;
  }
  std::vector<std::filesystem::path> files;
  for (const auto& ent : std::filesystem::directory_iterator(tex_dir, ec)) {
    if (!ent.is_regular_file(ec)) continue;
    const std::string ext = ToLowerStr(ent.path().extension().string());
    if (ext == ".dds" || ext == ".png" || ext == ".jpg" || ext == ".jpeg") {
      files.push_back(ent.path());
    }
  }
  std::sort(files.begin(), files.end());
  for (const auto& fp : files) {
    if (!IsPathStrictlyInside(mod.root_dir, fp)) continue;
    uint64_t hash = 0;
    if (!ParseHex64Prefix(fp.stem().string(), hash)) continue;
    if (claimed_textures.insert(hash).second) {
      reg.RegisterTextureOverride(hash, fp);
    }
  }
}

void CollectModPostFxPasses(const LoadedModInfo& mod,
                            std::vector<rex::graphics::ModPostFxPassDesc>& postfx_passes,
                            std::unordered_set<std::string>& claimed_postfx_ids) {
  if (!mod.has_postfx) return;
  const auto pfx_dir = mod.root_dir / "shaders" / "postfx";
  std::error_code ec;
  if (!std::filesystem::is_directory(pfx_dir, ec) ||
      !IsPathStrictlyInside(mod.root_dir, pfx_dir)) {
    return;
  }
  std::vector<std::filesystem::path> toml_files;
  std::vector<std::filesystem::path> glsl_files;
  for (const auto& ent : std::filesystem::directory_iterator(pfx_dir, ec)) {
    if (!ent.is_regular_file(ec)) continue;
    const std::string ext = ToLowerStr(ent.path().extension().string());
    if (ext == ".toml") toml_files.push_back(ent.path());
    else if (ext == ".glsl" || ext == ".comp") glsl_files.push_back(ent.path());
  }
  std::sort(toml_files.begin(), toml_files.end());
  std::sort(glsl_files.begin(), glsl_files.end());

  std::unordered_set<std::string> referenced_glsl;
  auto add_pass = [&](const toml::table& tbl) {
    const std::string shader_rel = tbl["shader"].value_or(std::string{});
    if (!IsSafeRelativePath(shader_rel)) return;
    const auto glsl_path = pfx_dir / shader_rel;
    if (!IsPathStrictlyInside(mod.root_dir, glsl_path) ||
        !std::filesystem::is_regular_file(glsl_path, ec)) {
      return;
    }
    rex::graphics::ModPostFxPassDesc desc;
    desc.id = mod.id + ":" + tbl["id"].value_or(glsl_path.stem().string());
    if (!claimed_postfx_ids.insert(desc.id).second) return;
    desc.glsl_path = glsl_path;
    desc.enabled = tbl["enabled"].value_or(true);
    if (const auto* params = tbl["params"].as_array()) {
      const size_t n = std::min<size_t>(params->size(), 16u);
      for (size_t i = 0; i < n; ++i) {
        if (auto v = (*params)[i].value<double>(); v && std::isfinite(*v)) {
          desc.params[i] = float(*v);
        }
      }
    }
    referenced_glsl.insert(glsl_path.filename().string());
    postfx_passes.push_back(std::move(desc));
  };

  for (const auto& tf : toml_files) {
    if (!IsPathStrictlyInside(mod.root_dir, tf)) continue;
    const uint64_t sz = std::filesystem::file_size(tf, ec);
    if (ec || sz == 0u || sz > kMaxModTextFileBytes) continue;
    try {
      toml::table doc = toml::parse_file(tf.string());
      if (const auto* arr = doc["pass"].as_array()) {
        for (const auto& el : *arr) {
          if (const auto* t = el.as_table()) add_pass(*t);
        }
      } else if (const auto* tbl = doc["pass"].as_table()) {
        add_pass(*tbl);
      }
    } catch (const toml::parse_error& e) {
      REXLOG_WARN("DOAX2 Post-FX TOML parse error in {}: {}", tf.string(), e.what());
    }
  }

  for (const auto& gf : glsl_files) {
    if (!IsPathStrictlyInside(mod.root_dir, gf)) continue;
    if (referenced_glsl.count(gf.filename().string())) continue;
    rex::graphics::ModPostFxPassDesc desc;
    desc.id = mod.id + ":" + gf.stem().string();
    if (!claimed_postfx_ids.insert(desc.id).second) continue;
    desc.glsl_path = gf;
    desc.enabled = true;
    postfx_passes.push_back(std::move(desc));
  }
}

void RegisterModGuestShaders(const LoadedModInfo& mod, rex::graphics::ModRendererRegistry& reg) {
  if (!mod.has_guest_shaders) return;
  const auto gdir = mod.root_dir / "shaders" / "guest";
  std::error_code ec;
  if (!std::filesystem::is_directory(gdir, ec) ||
      !IsPathStrictlyInside(mod.root_dir, gdir)) {
    return;
  }
  std::vector<std::filesystem::path> spvs;
  for (const auto& ent : std::filesystem::directory_iterator(gdir, ec)) {
    if (!ent.is_regular_file(ec)) continue;
    if (ToLowerStr(ent.path().extension().string()) == ".spv") {
      spvs.push_back(ent.path());
    }
  }
  std::sort(spvs.begin(), spvs.end());
  for (const auto& sp : spvs) {
    if (!IsPathStrictlyInside(mod.root_dir, sp)) continue;
    uint64_t ucode = 0;
    uint64_t mod_bits = rex::graphics::ModRendererRegistry::kAnyShaderModification;
    if (!ParseGuestSpirvName(sp.stem().string(), ucode, mod_bits)) continue;
    if (!reg.FindGuestSpirvOverride(ucode, mod_bits).has_value()) {
      reg.RegisterGuestSpirvOverride(ucode, mod_bits, sp);
    }
  }
}

}

void ConfigureModRendererFromManifest() {
  auto& reg = rex::graphics::ModRendererRegistry::Instance();
  reg.Clear();

  const bool mods_on = REXCVAR_GET(doax2_mods_enabled);
  const bool dump_on = REXCVAR_GET(doax2_mods_dump_textures);
  if (!mods_on && !dump_on) {
    reg.SetEnabled(false);
    return;
  }

  reg.SetDumpConfig(dump_on, ResolveDumpDirPath(), ResolveDumpFormat());
  reg.SetPostFxApplyToPhotos(REXCVAR_GET(doax2_mods_postfx_in_photos));
  const uint64_t budget_mb = std::clamp<uint64_t>(REXCVAR_GET(doax2_mods_vram_budget_mb), 64u, 16384u);
  reg.SetOverrideVramBudgetBytes(budget_mb * 1024ull * 1024ull);

  std::unordered_set<uint64_t> claimed_textures;
  std::vector<rex::graphics::ModPostFxPassDesc> postfx_passes;
  std::unordered_set<std::string> claimed_postfx_ids;

  for (const auto& mod : SnapshotLoadedMods()) {
    RegisterModTextures(mod, reg, claimed_textures);
    CollectModPostFxPasses(mod, postfx_passes, claimed_postfx_ids);
    RegisterModGuestShaders(mod, reg);
  }

  reg.SetPostFxPasses(std::move(postfx_passes));

  const auto presets = SnapshotMaterialPresets();
  std::vector<rex::graphics::ModMaterialRule> rules;
  rules.reserve(presets.size());
  for (const auto& p : presets) {
    rex::graphics::ModMaterialRule r;
    r.shader_hash = p.shader_hash;
    r.is_pixel = p.is_pixel;
    r.reg_index = p.reg_index;
    r.write_mask = p.write_mask;
    if (p.op == MaterialOp::kMul) r.op = rex::graphics::ModConstantOp::kMul;
    else if (p.op == MaterialOp::kAdd) r.op = rex::graphics::ModConstantOp::kAdd;
    else r.op = rex::graphics::ModConstantOp::kSet;
    for (size_t i = 0; i < 4; ++i) r.value[i] = p.value[i];
    rules.push_back(r);
  }
  reg.SetMaterialRules(std::move(rules));

  reg.SetEnabled(true);
  reg.IncrementReloadSerial();
}

void DrawModRendererInspector() {
  auto& reg = rex::graphics::ModRendererRegistry::Instance();
  const auto snap = reg.GetInspectorSnapshot();
  const double used_mb = double(snap.override_vram_bytes) / (1024.0 * 1024.0);
  const double cap_mb = double(reg.OverrideVramBudgetBytes()) / (1024.0 * 1024.0);

  ImGui::Text("Override VRAM: %.1f / %.0f MiB", used_mb, cap_mb);
  bool dump_on = reg.DumpTexturesEnabled();
  if (ImGui::Checkbox("Dump Seen Textures", &dump_on)) {
    reg.SetDumpConfig(dump_on, ResolveDumpDirPath(), reg.DumpFormat());
  }
  ImGui::SameLine();
  bool postfx_photos = reg.PostFxApplyToPhotos();
  if (ImGui::Checkbox("Post-FX in Hi-Res Photos", &postfx_photos)) {
    reg.SetPostFxApplyToPhotos(postfx_photos);
  }

  ImGui::Separator();
  auto passes = reg.GetPostFxPasses();
  if (ImGui::CollapsingHeader("Post-FX Passes", ImGuiTreeNodeFlags_DefaultOpen)) {
    if (passes.empty()) {
      ImGui::TextUnformatted("No Post-FX passes loaded.");
    } else {
      for (auto& pass : passes) {
        ImGui::PushID(pass.id.c_str());
        bool changed = ImGui::Checkbox(pass.id.c_str(), &pass.enabled);
        if (pass.enabled) {
          changed |= ImGui::SliderFloat4("Params 0..3", &pass.params[0], -2.0f, 4.0f);
          changed |= ImGui::SliderFloat4("Params 4..7", &pass.params[4], -2.0f, 4.0f);
        }
        if (changed) {
          reg.UpdatePostFxPassParams(pass.id, pass.enabled, pass.params);
        }
        ImGui::PopID();
      }
    }
  }

  if (ImGui::CollapsingHeader("Seen Textures", ImGuiTreeNodeFlags_DefaultOpen)) {
    ImGui::BeginChild("##seen_textures_list", ImVec2(0.0f, 170.0f), true);
    for (const auto& tex : snap.recent_textures) {
      char row_buf[128];
      std::snprintf(row_buf, sizeof(row_buf), "%016llX  %ux%u (fmt %u)%s",
                    static_cast<unsigned long long>(tex.content_hash),
                    tex.width, tex.height, tex.format,
                    tex.overridden ? " [HD]" : "");
      ImGui::PushID(static_cast<int>(tex.content_hash ^ (tex.content_hash >> 32)));
      if (ImGui::SmallButton("Dump")) {
        reg.RequestSingleTextureDump(tex.content_hash);
      }
      ImGui::SameLine();
      ImGui::TextUnformatted(row_buf);
      ImGui::PopID();
    }
    ImGui::EndChild();
  }

  if (ImGui::CollapsingHeader("Seen Shaders")) {
    ImGui::Text("Vertex Shaders (%zu) | Pixel Shaders (%zu)",
                snap.recent_vs_hashes.size(), snap.recent_ps_hashes.size());
    ImGui::BeginChild("##seen_shaders_list", ImVec2(0.0f, 110.0f), true);
    for (uint64_t h : snap.recent_ps_hashes) {
      ImGui::Text("PS %016llX", static_cast<unsigned long long>(h));
    }
    for (uint64_t h : snap.recent_vs_hashes) {
      ImGui::Text("VS %016llX", static_cast<unsigned long long>(h));
    }
    ImGui::EndChild();
  }
}

void ShutdownModRenderer() {
  auto& reg = rex::graphics::ModRendererRegistry::Instance();
  reg.SetEnabled(false);
  reg.Clear();
}

}
