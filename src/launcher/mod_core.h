#pragma once

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <map>
#include <string>
#include <string_view>
#include <vector>

#include "doax2_afs_catalog.h"

namespace doax2_mods {

enum class BadgeKind : std::uint8_t {
  kAfs,
  kFiles,
  kTextures,
  kPostFx,
  kGuestShader,
  kPatch,
  kLua,
  kNativeSo,
};

enum class DiagLevel : std::uint8_t { kInfo, kWarning, kError };

enum class ModTemplateKind : std::uint8_t {
  kStandard = 0,
  kPhotoStudio = 1,
  kPostFx = 2,
};

struct ModDiagnostic {
  DiagLevel level = DiagLevel::kInfo;
  std::string code;
  std::string message;
};

struct ModOptionDef {
  std::string key;
  std::string type;
  std::string label;
  std::string default_value;
  std::vector<std::string> choices;
  int min_val = 0;
  int max_val = 100;
  int step_val = 1;
  double float_min = 0.0;
  double float_max = 1.0;
  double float_step = 0.1;
};

struct ModConflict {
  std::string target_key;
  std::string other_mod_id;
  bool current_wins = false;
};

struct ModEntry {
  std::string id;
  std::string folder_name;
  std::filesystem::path root_dir;
  std::filesystem::path preview_path;
  std::string name;
  std::string version;
  std::string author;
  std::string description;
  std::string min_recomp_version;
  int default_priority = 100;
  bool enabled = false;
  bool valid = false;
  bool has_afs = false;
  bool has_files = false;
  bool has_textures = false;
  bool has_postfx = false;
  bool has_guest_shaders = false;
  bool has_patches = false;
  bool has_scripts = false;
  bool has_native_so = false;
  bool native_so_trusted = false;
  bool has_slab_warning = false;
  std::size_t file_count = 0;
  std::vector<BadgeKind> badges;
  std::vector<std::string> requires_ids;
  std::vector<std::string> conflicts_ids;
  std::vector<ModOptionDef> options;
  std::map<std::string, std::string> option_values;
  std::map<std::string, std::string> afs_aliases;
  std::map<std::string, std::string> native_so_sha256;
  std::vector<std::string> target_keys;
  std::vector<ModConflict> conflicts;
  std::vector<ModDiagnostic> diagnostics;
};

struct ModProfile {
  std::string name = "Default";
  std::vector<std::string> order;
  std::vector<std::string> enabled;
};

struct ModState {
  std::string active_profile = "Default";
  std::vector<ModProfile> profiles;
  std::map<std::string, std::map<std::string, std::string>> option_overrides;
  std::map<std::string, std::string> trusted_plugin_sha256;
};

struct ScanResult {
  std::filesystem::path mods_dir;
  std::vector<ModEntry> mods;
  std::size_t ignored_non_doax2_dirs = 0;
};

bool IsSafeModId(std::string_view id);
bool IsSafeRelativeAssetPath(std::string_view rel);
bool IsContainedInRoot(const std::filesystem::path& canonical_root,
                       const std::filesystem::path& candidate);
bool Sha256FileHex(const std::filesystem::path& path, std::string& out_hex);
const char* BadgeLabel(BadgeKind kind);
const char* ModTemplateKindLabel(ModTemplateKind kind);

ModState LoadModState(const std::filesystem::path& project_root);
bool SaveModState(const std::filesystem::path& project_root, const ModState& state,
                  std::string& error);
void EnsureDefaultProfiles(ModState& state);
ModProfile* FindProfile(ModState& state, std::string_view name);
const ModProfile* FindProfile(const ModState& state, std::string_view name);
bool CreateProfile(ModState& state, std::string_view name, std::string_view copy_from);
bool DeleteProfile(ModState& state, std::string_view name);
bool ApplyProfilePreset(ModState& state, const ScanResult& scan, std::string_view preset_name);
void SyncProfileFromScan(ModState& state, const ScanResult& scan);
bool ApproveModNativePlugins(ModState& state, const ModEntry& mod);
void RevokeModNativePlugins(ModState& state, const ModEntry& mod);

ScanResult DiscoverMods(const std::filesystem::path& mods_dir, const ModState& state,
                        const doax2::AfsCatalog& catalog, bool require_manifest);
void AnalyzeConflictsAndDiagnostics(ScanResult& scan, const doax2::AfsCatalog& catalog,
                                    bool top_wins = true);
bool WriteActiveModsManifest(const std::filesystem::path& project_root,
                             const ScanResult& scan,
                             const ModState& state,
                             bool allow_native_plugins,
                             std::filesystem::path& out_manifest_path,
                             std::string& error);
bool CreateModTemplate(const std::filesystem::path& mods_dir, std::string_view raw_name,
                       std::filesystem::path& out_dir, std::string& error,
                       ModTemplateKind kind = ModTemplateKind::kStandard);

}
