#include "launcher/mod_core.h"

#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>

#include <algorithm>
#include <array>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <set>
#include <sstream>
#include <toml++/toml.hpp>

#include "launcher/host.h"

namespace doax2_mods {

namespace {

constexpr std::uintmax_t kMaxManifestBytes = 256u * 1024u;
constexpr std::uintmax_t kMaxPreviewBytes = 2u * 1024u * 1024u;
constexpr std::size_t kMaxFilesPerMod = 50000u;
constexpr int kMaxScanDepth = 12;

std::string ToLowerAscii(std::string_view s) {
  std::string out;
  out.reserve(s.size());
  for (unsigned char c : s) {
    out.push_back(static_cast<char>(std::tolower(c)));
  }
  return out;
}

std::string EscapeTomlString(std::string_view input) {
  std::string out;
  out.reserve(input.size() + 8);
  for (unsigned char c : input) {
    switch (c) {
      case '\\':
        out += "\\\\";
        break;
      case '"':
        out += "\\\"";
        break;
      case '\n':
        out += "\\n";
        break;
      case '\r':
        out += "\\r";
        break;
      case '\t':
        out += "\\t";
        break;
      default:
        if (c >= 0x20u) out.push_back(static_cast<char>(c));
        break;
    }
  }
  return out;
}

std::string FormatTomlOptionValue(const ModOptionDef* def, std::string_view raw) {
  if (def && def->type == "bool") {
    return (raw == "true" || raw == "1") ? "true" : "false";
  }
  if (def && def->type == "int") {
    const int parsed = doax2_launcher::ParseInt(raw, def->min_val);
    return doax2_launcher::FormatInt(std::clamp(parsed, def->min_val, def->max_val));
  }
  if (def && def->type == "float") {
    char* end = nullptr;
    const std::string copy(raw);
    const double val = std::strtod(copy.c_str(), &end);
    if (end && *end == '\0' && std::isfinite(val)) {
      const double clamped = std::clamp(val, def->float_min, def->float_max);
      char buf[64];
      std::snprintf(buf, sizeof(buf), "%.4f", clamped);
      return buf;
    }
    char buf[64];
    std::snprintf(buf, sizeof(buf), "%.4f", def->float_min);
    return buf;
  }
  return "\"" + EscapeTomlString(raw) + "\"";
}

std::string NodeToStringValue(const toml::node& node) {
  if (const auto* s = node.as_string()) return s->get();
  if (const auto* b = node.as_boolean()) return b->get() ? "true" : "false";
  if (const auto* i = node.as_integer()) return std::to_string(i->get());
  if (const auto* f = node.as_floating_point()) {
    char buf[64];
    std::snprintf(buf, sizeof(buf), "%.4f", f->get());
    return buf;
  }
  return {};
}

bool HasBadge(const ModEntry& mod, BadgeKind kind) {
  return std::find(mod.badges.begin(), mod.badges.end(), kind) != mod.badges.end();
}

void AddBadge(ModEntry& mod, BadgeKind kind) {
  if (!HasBadge(mod, kind)) mod.badges.push_back(kind);
}

bool IsRegularNonWorldWritable(const std::filesystem::path& path) {
  struct stat st{};
  if (lstat(path.c_str(), &st) != 0) return false;
  if (!S_ISREG(st.st_mode)) return false;
  return (st.st_mode & 0002) == 0;
}

std::string PluginTrustKey(const std::string& mod_id, const std::string& rel_path) {
  return mod_id + ":" + rel_path;
}

struct Sha256Ctx {
  std::uint32_t h[8] = {
      0x6a09e667u, 0xbb67ae85u, 0x3c6ef372u, 0xa54ff53au,
      0x510e527fu, 0x9b05688cu, 0x1f83d9abu, 0x5be0cd19u,
  };
  std::uint64_t total_bits = 0;
  std::uint8_t buf[64] = {};
  std::size_t buf_len = 0;

  static std::uint32_t Rotr(std::uint32_t x, std::uint32_t n) {
    return (x >> n) | (x << (32u - n));
  }

  void Compress(const std::uint8_t block[64]) {
    static constexpr std::uint32_t kK[64] = {
        0x428a2f98u, 0x71374491u, 0xb5c0fbcfu, 0xe9b5dba5u, 0x3956c25bu, 0x59f111f1u, 0x923f82a4u,
        0xab1c5ed5u, 0xd807aa98u, 0x12835b01u, 0x243185beu, 0x550c7dc3u, 0x72be5d74u, 0x80deb1feu,
        0x9bdc06a7u, 0xc19bf174u, 0xe49b69c1u, 0xefbe4786u, 0x0fc19dc6u, 0x240ca1ccu, 0x2de92c6fu,
        0x4a7484aau, 0x5cb0a9dcu, 0x76f988dau, 0x983e5152u, 0xa831c66du, 0xb00327c8u, 0xbf597fc7u,
        0xc6e00bf3u, 0xd5a79147u, 0x06ca6351u, 0x14292967u, 0x27b70a85u, 0x2e1b2138u, 0x4d2c6dfcu,
        0x53380d13u, 0x650a7354u, 0x766a0abbu, 0x81c2c92eu, 0x92722c85u, 0xa2bfe8a1u, 0xa81a664bu,
        0xc24b8b70u, 0xc76c51a3u, 0xd192e819u, 0xd6990624u, 0xf40e3585u, 0x106aa070u, 0x19a4c116u,
        0x1e376c08u, 0x2748774cu, 0x34b0bcb5u, 0x391c0cb3u, 0x4ed8aa4au, 0x5b9cca4fu, 0x682e6ff3u,
        0x748f82eeu, 0x78a5636fu, 0x84c87814u, 0x8cc70208u, 0x90befffau, 0xa4506cebu, 0xbef9a3f7u,
        0xc67178f2u,
    };
    std::uint32_t w[64];
    for (int i = 0; i < 16; ++i) {
      w[i] = (static_cast<std::uint32_t>(block[i * 4]) << 24) |
             (static_cast<std::uint32_t>(block[i * 4 + 1]) << 16) |
             (static_cast<std::uint32_t>(block[i * 4 + 2]) << 8) |
             static_cast<std::uint32_t>(block[i * 4 + 3]);
    }
    for (int i = 16; i < 64; ++i) {
      const std::uint32_t s0 = Rotr(w[i - 15], 7) ^ Rotr(w[i - 15], 18) ^ (w[i - 15] >> 3);
      const std::uint32_t s1 = Rotr(w[i - 2], 17) ^ Rotr(w[i - 2], 19) ^ (w[i - 2] >> 10);
      w[i] = w[i - 16] + s0 + w[i - 7] + s1;
    }
    std::uint32_t a = h[0], b = h[1], c = h[2], d = h[3];
    std::uint32_t e = h[4], f = h[5], g = h[6], hh = h[7];
    for (int i = 0; i < 64; ++i) {
      const std::uint32_t s1 = Rotr(e, 6) ^ Rotr(e, 11) ^ Rotr(e, 25);
      const std::uint32_t ch = (e & f) ^ ((~e) & g);
      const std::uint32_t t1 = hh + s1 + ch + kK[i] + w[i];
      const std::uint32_t s0 = Rotr(a, 2) ^ Rotr(a, 13) ^ Rotr(a, 22);
      const std::uint32_t maj = (a & b) ^ (a & c) ^ (b & c);
      const std::uint32_t t2 = s0 + maj;
      hh = g;
      g = f;
      f = e;
      e = d + t1;
      d = c;
      c = b;
      b = a;
      a = t1 + t2;
    }
    h[0] += a;
    h[1] += b;
    h[2] += c;
    h[3] += d;
    h[4] += e;
    h[5] += f;
    h[6] += g;
    h[7] += hh;
  }

  void Update(const std::uint8_t* data, std::size_t len) {
    total_bits += static_cast<std::uint64_t>(len) * 8u;
    std::size_t i = 0;
    if (buf_len > 0) {
      const std::size_t take = std::min(len, 64u - buf_len);
      std::memcpy(buf + buf_len, data, take);
      buf_len += take;
      i += take;
      if (buf_len == 64u) {
        Compress(buf);
        buf_len = 0;
      }
    }
    while (i + 64u <= len) {
      Compress(data + i);
      i += 64u;
    }
    if (i < len) {
      buf_len = len - i;
      std::memcpy(buf, data + i, buf_len);
    }
  }

  std::string FinalHex() {
    buf[buf_len++] = 0x80u;
    if (buf_len > 56u) {
      std::memset(buf + buf_len, 0, 64u - buf_len);
      Compress(buf);
      buf_len = 0;
    }
    std::memset(buf + buf_len, 0, 56u - buf_len);
    for (int i = 0; i < 8; ++i) {
      buf[56 + i] = static_cast<std::uint8_t>((total_bits >> (56 - i * 8)) & 0xFFu);
    }
    Compress(buf);
    static constexpr char kHex[] = "0123456789abcdef";
    std::string out;
    out.reserve(64);
    for (int i = 0; i < 8; ++i) {
      for (int s = 28; s >= 0; s -= 4) {
        out.push_back(kHex[(h[i] >> s) & 0xFu]);
      }
    }
    return out;
  }
};

std::string NormalizeRelPosix(const std::filesystem::path& rel) {
  std::string s = rel.generic_string();
  while (!s.empty() && s.front() == '/') s.erase(0, 1);
  return s;
}

bool ParseTextureHashHex(std::string_view stem, std::string& out_hex) {
  if (stem.size() < 16) return false;
  std::string hex;
  hex.reserve(16);
  for (std::size_t i = 0; i < 16; ++i) {
    const unsigned char c = static_cast<unsigned char>(stem[i]);
    if (!std::isxdigit(c)) return false;
    hex.push_back(static_cast<char>(std::tolower(c)));
  }
  if (stem.size() > 16 && stem[16] != '_' && stem[16] != '-') return false;
  out_hex = std::move(hex);
  return true;
}

void ScanModAssets(ModEntry& mod, const std::filesystem::path& canon_mod_root,
                   const ModState& state, const doax2::AfsCatalog& catalog) {
  namespace fs = std::filesystem;
  std::error_code ec;
  std::size_t visited = 0;
  std::set<std::string> unique_targets;

  for (const char* preview_name : {"preview.png", "preview.jpg", "preview.jpeg"}) {
    const fs::path candidate = canon_mod_root / preview_name;
    if (!fs::is_regular_file(candidate, ec) || ec) continue;
    if (!IsContainedInRoot(canon_mod_root, candidate)) continue;
    const auto sz = fs::file_size(candidate, ec);
    if (ec || sz == 0 || sz > kMaxPreviewBytes) continue;
    mod.preview_path = candidate;
    break;
  }

  for (const auto& [lhs, rhs] : mod.afs_aliases) {
    std::string alias_err;
    const auto parsed = doax2::ParseAfsAliasPair(catalog, lhs, rhs, alias_err);
    if (!parsed) {
      mod.diagnostics.push_back(
          {DiagLevel::kWarning, "INVALID_AFS_ALIAS",
           "Invalid [afs.alias] \"" + lhs + "\" = \"" + rhs + "\": " + alias_err});
      continue;
    }
    mod.has_afs = true;
    AddBadge(mod, BadgeKind::kAfs);
    unique_targets.insert("afs:" + std::to_string(parsed->ptid) + ":" +
                          std::to_string(parsed->target_fid));
  }

  auto scan_subdir = [&](std::string_view sub_name, auto&& on_file) {
    const fs::path sub_dir = canon_mod_root / sub_name;
    std::error_code sub_ec;
    if (!fs::is_directory(sub_dir, sub_ec) || sub_ec) return;
    if (!IsContainedInRoot(canon_mod_root, sub_dir)) {
      mod.diagnostics.push_back(
          {DiagLevel::kError, "ESCAPING_SYMLINK",
           "Subfolder escapes mod root: " + std::string(sub_name)});
      mod.valid = false;
      return;
    }
    fs::recursive_directory_iterator it(sub_dir, fs::directory_options::skip_permission_denied,
                                        sub_ec);
    for (; !sub_ec && it != fs::recursive_directory_iterator(); it.increment(sub_ec)) {
      if (it.depth() > kMaxScanDepth) {
        it.disable_recursion_pending();
        continue;
      }
      if (++visited > kMaxFilesPerMod) {
        mod.diagnostics.push_back(
            {DiagLevel::kWarning, "FILE_LIMIT", "Mod exceeds 50,000 scanned files cap."});
        break;
      }
      const fs::path entry_path = it->path();
      if (!IsContainedInRoot(canon_mod_root, entry_path)) {
        mod.diagnostics.push_back(
            {DiagLevel::kError, "ESCAPING_SYMLINK",
             "Symlink escapes mod folder: " + entry_path.filename().string()});
        mod.valid = false;
        if (it->is_directory(sub_ec)) it.disable_recursion_pending();
        continue;
      }
      if (!it->is_regular_file(sub_ec) || sub_ec) continue;
      const fs::path rel_sub = fs::relative(entry_path, sub_dir, sub_ec);
      if (sub_ec) continue;
      const std::string rel_str = NormalizeRelPosix(rel_sub);
      if (!IsSafeRelativeAssetPath(rel_str)) {
        mod.diagnostics.push_back(
            {DiagLevel::kError, "UNSAFE_PATH", "Unsafe relative path: " + rel_str});
        mod.valid = false;
        continue;
      }
      ++mod.file_count;
      on_file(entry_path, rel_str);
    }
  };

  scan_subdir("afs", [&](const fs::path& full, const std::string& rel) {
    const std::size_t slash = rel.find('/');
    if (slash == std::string::npos || slash == 0 || slash + 1 >= rel.size()) {
      mod.diagnostics.push_back(
          {DiagLevel::kWarning, "AFS_LAYOUT",
           "Expected afs/<archive>/<entry>: " + rel});
      return;
    }
    const std::string archive = rel.substr(0, slash);
    const std::string entry_spec = rel.substr(slash + 1);
    mod.has_afs = true;
    AddBadge(mod, BadgeKind::kAfs);
    if (const auto resolved = catalog.ResolveEntry(archive, entry_spec)) {
      unique_targets.insert("afs:" + std::to_string(resolved->ptid) + ":" +
                            std::to_string(resolved->fid));
      const std::uint32_t slab = doax2::GetAfsEntrySlabBudget(resolved->ptid, resolved->fid);
      std::error_code sz_ec;
      const auto fsz = fs::file_size(full, sz_ec);
      if (!sz_ec && slab > 0 && fsz > slab) {
        mod.has_slab_warning = true;
        mod.diagnostics.push_back(
            {DiagLevel::kWarning, "SLAB_OVERFLOW",
             "Oversize AFS override (will warn and load): " + rel + " (" +
                 std::to_string(fsz) + " B > " + std::to_string(slab) + " B slab)."});
      }
    } else {
      unique_targets.insert("afs_raw:" + ToLowerAscii(archive) + "/" + ToLowerAscii(entry_spec));
    }
  });

  scan_subdir("files", [&](const fs::path&, const std::string& rel) {
    const std::string low = ToLowerAscii(rel);
    if (low.size() >= 4 && low.compare(low.size() - 4, 4, ".afs") == 0) {
      mod.diagnostics.push_back(
          {DiagLevel::kError, "MONOLITHIC_AFS",
           "Rejected monolithic files/*.afs override (" + rel +
               "): use per-entry afs/<archive>/ files instead."});
      mod.valid = false;
      return;
    }
    mod.has_files = true;
    AddBadge(mod, BadgeKind::kFiles);
    unique_targets.insert("file:" + low);
  });

  scan_subdir("textures", [&](const fs::path& full, const std::string& rel) {
    const std::string ext = ToLowerAscii(full.extension().string());
    if (ext != ".png" && ext != ".dds" && ext != ".jpg" && ext != ".jpeg") return;
    mod.has_textures = true;
    AddBadge(mod, BadgeKind::kTextures);
    std::string hex;
    if (ParseTextureHashHex(full.stem().string(), hex)) {
      unique_targets.insert("tex:" + hex);
    } else {
      unique_targets.insert("tex_raw:" + ToLowerAscii(rel));
    }
  });

  scan_subdir("shaders/postfx", [&](const fs::path& full, const std::string& rel) {
    const std::string ext = ToLowerAscii(full.extension().string());
    if (ext != ".glsl" && ext != ".toml") return;
    mod.has_postfx = true;
    AddBadge(mod, BadgeKind::kPostFx);
    if (ext == ".glsl") {
      unique_targets.insert("postfx:" + ToLowerAscii(rel));
    }
  });

  scan_subdir("shaders/guest", [&](const fs::path& full, const std::string& rel) {
    const std::string ext = ToLowerAscii(full.extension().string());
    if (ext != ".spv") return;
    mod.has_guest_shaders = true;
    AddBadge(mod, BadgeKind::kGuestShader);
    unique_targets.insert("guest_shader:" + ToLowerAscii(rel));
  });

  scan_subdir("patches", [&](const fs::path& full, const std::string& rel) {
    if (ToLowerAscii(full.extension().string()) != ".toml") return;
    mod.has_patches = true;
    AddBadge(mod, BadgeKind::kPatch);
    unique_targets.insert("patch:" + ToLowerAscii(rel));
  });

  scan_subdir("scripts", [&](const fs::path& full, const std::string& rel) {
    if (ToLowerAscii(full.extension().string()) != ".lua") return;
    mod.has_scripts = true;
    AddBadge(mod, BadgeKind::kLua);
    unique_targets.insert("script:" + ToLowerAscii(rel));
  });

  bool all_so_trusted = true;
  scan_subdir("plugins", [&](const fs::path& full, const std::string& rel) {
    if (ToLowerAscii(full.extension().string()) != ".so") return;
    mod.has_native_so = true;
    AddBadge(mod, BadgeKind::kNativeSo);
    const std::string rel_with_dir = "plugins/" + rel;
    if (!IsRegularNonWorldWritable(full)) {
      all_so_trusted = false;
      mod.diagnostics.push_back(
          {DiagLevel::kError, "UNSAFE_PLUGIN_PERMS",
           "Native plugin is world-writable or non-regular: " + rel_with_dir});
      return;
    }
    std::string sha;
    if (!Sha256FileHex(full, sha)) {
      all_so_trusted = false;
      mod.diagnostics.push_back(
          {DiagLevel::kError, "PLUGIN_HASH_FAIL",
           "Failed hashing native plugin: " + rel_with_dir});
      return;
    }
    mod.native_so_sha256[rel_with_dir] = sha;
    const auto trust_it = state.trusted_plugin_sha256.find(PluginTrustKey(mod.id, rel_with_dir));
    if (trust_it == state.trusted_plugin_sha256.end() || trust_it->second != sha) {
      all_so_trusted = false;
      mod.diagnostics.push_back(
          {DiagLevel::kWarning, "NATIVE_PLUGIN_UNTRUSTED",
           "Native .so plugin requires explicit trust approval: " + rel_with_dir});
    }
  });
  mod.native_so_trusted = mod.has_native_so && all_so_trusted && !mod.native_so_sha256.empty();

  mod.target_keys.assign(unique_targets.begin(), unique_targets.end());
}

bool ParseManifestToml(const std::filesystem::path& manifest_path,
                       const std::filesystem::path& canon_mod_root,
                       bool require_doax2_marker,
                       ModEntry& out,
                       bool& out_non_doax2) {
  out_non_doax2 = false;
  std::error_code ec;
  const auto sz = std::filesystem::file_size(manifest_path, ec);
  if (ec || sz == 0 || sz > kMaxManifestBytes) {
    out.diagnostics.push_back(
        {DiagLevel::kError, "MANIFEST_SIZE", "mod.toml is empty or exceeds 256 KiB limit."});
    return false;
  }
  if (!IsContainedInRoot(canon_mod_root, manifest_path)) {
    out.diagnostics.push_back(
        {DiagLevel::kError, "ESCAPING_SYMLINK", "mod.toml symlink escapes mod folder."});
    return false;
  }

  toml::table tbl;
  try {
    tbl = toml::parse_file(manifest_path.string());
  } catch (const toml::parse_error& err) {
    out.diagnostics.push_back(
        {DiagLevel::kError, "MANIFEST_PARSE",
         std::string("mod.toml parse error: ") + std::string(err.description())});
    return false;
  }

  const auto* mod_tbl = tbl["mod"].as_table();
  if (!mod_tbl) {
    if (require_doax2_marker) {
      out_non_doax2 = true;
      return false;
    }
    out.diagnostics.push_back(
        {DiagLevel::kError, "MANIFEST_SCHEMA", "mod.toml missing [mod] section."});
    return false;
  }

  auto get_str = [](const toml::table* t, std::string_view key, std::string fallback) {
    if (const auto* v = t->get_as<std::string>(key)) return v->get();
    return fallback;
  };

  const std::string game = ToLowerAscii(get_str(mod_tbl, "game", {}));
  const std::string title_id = ToLowerAscii(get_str(mod_tbl, "title_id", {}));
  if (game != "doax2" && title_id != "544307d2") {
    out_non_doax2 = true;
    return false;
  }

  const std::string raw_id = get_str(mod_tbl, "id", ToLowerAscii(out.folder_name));
  if (!IsSafeModId(raw_id)) {
    out.diagnostics.push_back(
        {DiagLevel::kError, "INVALID_MOD_ID",
         "Invalid mod id \"" + raw_id + "\": use lowercase a-z, 0-9, ., _, -."});
    return false;
  }
  out.id = raw_id;
  out.name = get_str(mod_tbl, "name", out.id);
  if (out.name.size() > 96) out.name.resize(96);
  out.version = get_str(mod_tbl, "version", "1.0.0");
  out.author = get_str(mod_tbl, "author", "Unknown");
  out.description = get_str(mod_tbl, "description", {});
  if (out.description.size() > 512) out.description.resize(512);
  out.min_recomp_version = get_str(mod_tbl, "min_recomp_version", {});
  if (const auto* prio = mod_tbl->get_as<std::int64_t>("default_priority")) {
    out.default_priority = static_cast<int>(std::clamp<std::int64_t>(prio->get(), -9999, 9999));
  }

  auto read_str_list = [](const toml::table* t, std::string_view key,
                          std::vector<std::string>& dst) {
    if (!t) return;
    if (const auto* arr = (*t)[key].as_array()) {
      for (const auto& item : *arr) {
        if (const auto* s = item.as_string()) {
          if (!s->get().empty()) dst.push_back(s->get());
        }
      }
    }
  };
  read_str_list(mod_tbl, "requires", out.requires_ids);
  read_str_list(mod_tbl, "conflicts", out.conflicts_ids);

  if (const auto* afs_tbl = tbl["afs"].as_table()) {
    if (const auto* alias_tbl = (*afs_tbl)["alias"].as_table()) {
      for (const auto& [k, v] : *alias_tbl) {
        if (const auto* s = v.as_string()) {
          out.afs_aliases[std::string(k.str())] = s->get();
        }
      }
    }
  }

  if (const auto* opts_tbl = tbl["options"].as_table()) {
    for (const auto& [k, node] : *opts_tbl) {
      const auto* opt = node.as_table();
      if (!opt) continue;
      ModOptionDef def;
      def.key = std::string(k.str());
      if (!IsSafeModId(def.key)) continue;
      def.type = ToLowerAscii(get_str(opt, "type", "bool"));
      def.label = get_str(opt, "label", def.key);
      if (const auto* d = opt->get("default")) {
        def.default_value = NodeToStringValue(*d);
      }
      if (const auto* ch = (*opt)["choices"].as_array()) {
        for (const auto& item : *ch) {
          if (const auto* s = item.as_string()) def.choices.push_back(s->get());
        }
      }
      if (const auto* mn = opt->get_as<std::int64_t>("min")) {
        def.min_val = static_cast<int>(mn->get());
        def.float_min = static_cast<double>(mn->get());
      } else if (const auto* mnf = opt->get_as<double>("min")) {
        def.float_min = mnf->get();
        def.min_val = static_cast<int>(std::lround(mnf->get()));
      }
      if (const auto* mx = opt->get_as<std::int64_t>("max")) {
        def.max_val = static_cast<int>(mx->get());
        def.float_max = static_cast<double>(mx->get());
      } else if (const auto* mxf = opt->get_as<double>("max")) {
        def.float_max = mxf->get();
        def.max_val = static_cast<int>(std::lround(mxf->get()));
      }
      if (const auto* st = opt->get_as<std::int64_t>("step")) {
        def.step_val = std::max(1, static_cast<int>(st->get()));
        def.float_step = std::max(0.01, static_cast<double>(st->get()));
      } else if (const auto* stf = opt->get_as<double>("step")) {
        def.float_step = std::max(0.001, stf->get());
      }
      if (def.type == "choice" && def.default_value.empty() && !def.choices.empty()) {
        def.default_value = def.choices.front();
      }
      if (def.type == "bool" && def.default_value.empty()) {
        def.default_value = "false";
      }
      out.option_values[def.key] = def.default_value;
      out.options.push_back(std::move(def));
    }
  }

  out.valid = true;
  return true;
}

}

bool IsSafeModId(std::string_view id) {
  if (id.empty() || id.size() > 64) return false;
  const unsigned char first = static_cast<unsigned char>(id.front());
  if (!std::islower(first) && !std::isdigit(first)) return false;
  if (id.find("..") != std::string_view::npos) return false;
  for (unsigned char c : id) {
    if (!std::islower(c) && !std::isdigit(c) && c != '.' && c != '_' && c != '-') {
      return false;
    }
  }
  return true;
}

bool IsSafeRelativeAssetPath(std::string_view rel) {
  if (rel.empty() || rel.front() == '/' || rel.front() == '\\') return false;
  for (unsigned char c : rel) {
    if (c < 0x20u || c == ':' || c == '\\') return false;
  }
  std::size_t pos = 0;
  while (pos <= rel.size()) {
    const std::size_t next = rel.find('/', pos);
    const std::string_view seg =
        next == std::string_view::npos ? rel.substr(pos) : rel.substr(pos, next - pos);
    if (seg.empty() || seg == "." || seg == "..") return false;
    if (next == std::string_view::npos) break;
    pos = next + 1;
  }
  return true;
}

bool IsContainedInRoot(const std::filesystem::path& canonical_root,
                       const std::filesystem::path& candidate) {
  if (canonical_root.empty() || candidate.empty()) return false;
  std::error_code ec;
  const auto norm_root = std::filesystem::weakly_canonical(canonical_root, ec);
  if (ec || norm_root.empty()) return false;
  const auto norm_cand = std::filesystem::weakly_canonical(candidate, ec);
  if (ec || norm_cand.empty()) return false;
  auto rit = norm_root.begin();
  auto cit = norm_cand.begin();
  for (; rit != norm_root.end(); ++rit, ++cit) {
    if (cit == norm_cand.end() || *rit != *cit) return false;
  }
  return true;
}

bool Sha256FileHex(const std::filesystem::path& path, std::string& out_hex) {
  const int fd = open(path.c_str(), O_RDONLY | O_NOFOLLOW);
  if (fd < 0) return false;
  struct stat st{};
  if (fstat(fd, &st) != 0 || !S_ISREG(st.st_mode)) {
    close(fd);
    return false;
  }
  Sha256Ctx ctx;
  std::array<std::uint8_t, 65536> buf{};
  for (;;) {
    const ssize_t n = read(fd, buf.data(), buf.size());
    if (n < 0) {
      if (errno == EINTR) continue;
      close(fd);
      return false;
    }
    if (n == 0) break;
    ctx.Update(buf.data(), static_cast<std::size_t>(n));
  }
  close(fd);
  out_hex = ctx.FinalHex();
  return true;
}

const char* BadgeLabel(BadgeKind kind) {
  switch (kind) {
    case BadgeKind::kAfs:
      return "AFS";
    case BadgeKind::kFiles:
      return "FILES";
    case BadgeKind::kTextures:
      return "TEX";
    case BadgeKind::kPostFx:
      return "POSTFX";
    case BadgeKind::kGuestShader:
      return "SHADER";
    case BadgeKind::kPatch:
      return "PATCH";
    case BadgeKind::kLua:
      return "LUA";
    case BadgeKind::kNativeSo:
      return "NATIVE .SO";
  }
  return "MOD";
}

const char* ModTemplateKindLabel(ModTemplateKind kind) {
  switch (kind) {
    case ModTemplateKind::kStandard:
      return "Standard Mod";
    case ModTemplateKind::kPhotoStudio:
      return "Photo Studio Free-Cam";
    case ModTemplateKind::kPostFx:
      return "Post-FX Preset";
  }
  return "Standard Mod";
}

void EnsureDefaultProfiles(ModState& state) {
  static constexpr const char* kStarters[] = {"Default", "Vanilla", "HD Pack", "Photo Mode"};
  for (const char* name : kStarters) {
    if (!FindProfile(state, name)) {
      ModProfile p;
      p.name = name;
      state.profiles.push_back(std::move(p));
    }
  }
  if (!FindProfile(state, state.active_profile)) {
    state.active_profile = "Default";
  }
}

ModProfile* FindProfile(ModState& state, std::string_view name) {
  for (auto& p : state.profiles) {
    if (p.name == name) return &p;
  }
  return nullptr;
}

const ModProfile* FindProfile(const ModState& state, std::string_view name) {
  for (const auto& p : state.profiles) {
    if (p.name == name) return &p;
  }
  return nullptr;
}

bool CreateProfile(ModState& state, std::string_view name, std::string_view copy_from) {
  const std::string trimmed = doax2_launcher::TrimWhitespace(name);
  if (trimmed.empty() || trimmed.size() > 40 || FindProfile(state, trimmed)) return false;
  ModProfile p;
  p.name = trimmed;
  if (const ModProfile* src = FindProfile(state, copy_from)) {
    p.order = src->order;
    p.enabled = src->enabled;
  }
  state.profiles.push_back(std::move(p));
  state.active_profile = trimmed;
  return true;
}

bool DeleteProfile(ModState& state, std::string_view name) {
  if (name == "Default" || name == "Vanilla" || name == "HD Pack" || name == "Photo Mode") {
    return false;
  }
  auto it = std::find_if(state.profiles.begin(), state.profiles.end(),
                         [&](const ModProfile& p) { return p.name == name; });
  if (it == state.profiles.end()) return false;
  state.profiles.erase(it);
  if (state.active_profile == name) state.active_profile = "Default";
  return true;
}

bool ApplyProfilePreset(ModState& state, const ScanResult& scan, std::string_view preset_name) {
  EnsureDefaultProfiles(state);
  ModProfile* prof = FindProfile(state, preset_name);
  if (!prof) return false;
  state.active_profile = prof->name;
  if (preset_name == "Vanilla") {
    prof->enabled.clear();
    return true;
  }
  if (preset_name == "HD Pack") {
    prof->enabled.clear();
    for (const auto& m : scan.mods) {
      if (m.valid && !m.has_native_so && (m.has_textures || m.has_postfx)) {
        prof->enabled.push_back(m.id);
      }
    }
    return true;
  }
  if (preset_name == "Photo Mode") {
    prof->enabled.clear();
    for (const auto& m : scan.mods) {
      if (m.valid && !m.has_native_so &&
          (m.has_scripts || m.has_patches || m.has_postfx || m.has_textures)) {
        prof->enabled.push_back(m.id);
      }
    }
    return true;
  }
  return true;
}

void SyncProfileFromScan(ModState& state, const ScanResult& scan) {
  EnsureDefaultProfiles(state);
  ModProfile* prof = FindProfile(state, state.active_profile);
  if (!prof) return;
  prof->order.clear();
  prof->enabled.clear();
  for (const auto& m : scan.mods) {
    if (m.id.empty()) continue;
    prof->order.push_back(m.id);
    if (m.enabled && m.valid) prof->enabled.push_back(m.id);
  }
}

bool ApproveModNativePlugins(ModState& state, const ModEntry& mod) {
  if (!mod.has_native_so || mod.native_so_sha256.empty()) return false;
  for (const auto& [rel, sha] : mod.native_so_sha256) {
    state.trusted_plugin_sha256[PluginTrustKey(mod.id, rel)] = sha;
  }
  return true;
}

void RevokeModNativePlugins(ModState& state, const ModEntry& mod) {
  const std::string prefix = mod.id + ":";
  for (auto it = state.trusted_plugin_sha256.begin(); it != state.trusted_plugin_sha256.end();) {
    if (it->first.rfind(prefix, 0) == 0) {
      it = state.trusted_plugin_sha256.erase(it);
    } else {
      ++it;
    }
  }
}

ModState LoadModState(const std::filesystem::path& project_root) {
  ModState state;
  const auto path = project_root / "config" / "mods.toml";
  std::error_code ec;
  if (!std::filesystem::is_regular_file(path, ec) || ec) {
    EnsureDefaultProfiles(state);
    return state;
  }
  toml::table tbl;
  try {
    tbl = toml::parse_file(path.string());
  } catch (const toml::parse_error&) {
    EnsureDefaultProfiles(state);
    return state;
  }
  if (const auto* active = tbl.get_as<std::string>("active_profile")) {
    if (!active->get().empty()) state.active_profile = active->get();
  }
  if (const auto* arr = tbl["profiles"].as_array()) {
    for (const auto& elem : *arr) {
      const auto* pt = elem.as_table();
      if (!pt) continue;
      const auto* name = pt->get_as<std::string>("name");
      if (!name || name->get().empty()) continue;
      ModProfile prof;
      prof.name = name->get();
      if (const auto* ord = (*pt)["order"].as_array()) {
        for (const auto& v : *ord) {
          if (const auto* s = v.as_string()) prof.order.push_back(s->get());
        }
      }
      if (const auto* en = (*pt)["enabled"].as_array()) {
        for (const auto& v : *en) {
          if (const auto* s = v.as_string()) prof.enabled.push_back(s->get());
        }
      }
      state.profiles.push_back(std::move(prof));
    }
  }
  if (const auto* ov_tbl = tbl["option_overrides"].as_table()) {
    for (const auto& [mod_key, mod_node] : *ov_tbl) {
      const auto* kv = mod_node.as_table();
      if (!kv) continue;
      auto& dst = state.option_overrides[std::string(mod_key.str())];
      for (const auto& [opt_k, opt_v] : *kv) {
        dst[std::string(opt_k.str())] = NodeToStringValue(opt_v);
      }
    }
  }
  if (const auto* tr_tbl = tbl["trusted_plugins"].as_table()) {
    for (const auto& [k, v] : *tr_tbl) {
      if (const auto* s = v.as_string()) {
        state.trusted_plugin_sha256[std::string(k.str())] = s->get();
      }
    }
  }
  EnsureDefaultProfiles(state);
  return state;
}

bool SaveModState(const std::filesystem::path& project_root, const ModState& state,
                  std::string& error) {
  std::ostringstream out;
  out << "schema_version = 1\n"
      << "active_profile = \"" << EscapeTomlString(state.active_profile) << "\"\n\n";
  for (const auto& prof : state.profiles) {
    out << "[[profiles]]\n"
        << "name = \"" << EscapeTomlString(prof.name) << "\"\n"
        << "order = [";
    for (std::size_t i = 0; i < prof.order.size(); ++i) {
      if (i > 0) out << ", ";
      out << '"' << EscapeTomlString(prof.order[i]) << '"';
    }
    out << "]\nenabled = [";
    for (std::size_t i = 0; i < prof.enabled.size(); ++i) {
      if (i > 0) out << ", ";
      out << '"' << EscapeTomlString(prof.enabled[i]) << '"';
    }
    out << "]\n\n";
  }
  for (const auto& [mod_id, opts] : state.option_overrides) {
    if (opts.empty()) continue;
    out << "[option_overrides.\"" << EscapeTomlString(mod_id) << "\"]\n";
    for (const auto& [k, v] : opts) {
      out << '"' << EscapeTomlString(k) << "\" = \"" << EscapeTomlString(v) << "\"\n";
    }
    out << '\n';
  }
  out << "[trusted_plugins]\n";
  for (const auto& [k, sha] : state.trusted_plugin_sha256) {
    out << '"' << EscapeTomlString(k) << "\" = \"" << EscapeTomlString(sha) << "\"\n";
  }
  return doax2_launcher::WriteFileAtomic(project_root / "config" / "mods.toml", out.str(), error);
}

ScanResult DiscoverMods(const std::filesystem::path& mods_dir, const ModState& state,
                        const doax2::AfsCatalog& catalog, bool require_manifest) {
  namespace fs = std::filesystem;
  ScanResult result;
  result.mods_dir = mods_dir;

  std::error_code ec;
  if (mods_dir.empty() || !fs::is_directory(mods_dir, ec) || ec) {
    return result;
  }

  const ModProfile* active_prof = FindProfile(state, state.active_profile);
  std::set<std::string> enabled_set;
  std::map<std::string, std::size_t> order_rank;
  if (active_prof) {
    for (std::size_t i = 0; i < active_prof->order.size(); ++i) {
      order_rank.emplace(active_prof->order[i], i);
    }
    for (const auto& id : active_prof->enabled) {
      enabled_set.insert(id);
    }
  }

  std::set<std::string> seen_ids;
  for (auto it = fs::directory_iterator(mods_dir, ec); !ec && it != fs::directory_iterator();
       it.increment(ec)) {
    std::error_code ent_ec;
    if (!it->is_directory(ent_ec) || ent_ec) continue;
    const std::string folder = it->path().filename().string();
    if (folder.empty() || folder.front() == '.') continue;
    const fs::path canon_mod = fs::weakly_canonical(it->path(), ent_ec);
    if (ent_ec || canon_mod.empty()) continue;

    const fs::path manifest = canon_mod / "mod.toml";
    if (!fs::is_regular_file(manifest, ent_ec) || ent_ec) {
      if (require_manifest) ++result.ignored_non_doax2_dirs;
      continue;
    }

    ModEntry entry;
    entry.folder_name = folder;
    entry.root_dir = canon_mod;
    bool non_doax2 = false;
    const bool parsed_ok = ParseManifestToml(manifest, canon_mod, require_manifest, entry, non_doax2);
    if (non_doax2) {
      ++result.ignored_non_doax2_dirs;
      continue;
    }
    if (!parsed_ok) {
      entry.id = IsSafeModId(ToLowerAscii(folder)) ? ToLowerAscii(folder) : folder;
      entry.name = folder;
      entry.valid = false;
      result.mods.push_back(std::move(entry));
      continue;
    }
    if (!seen_ids.insert(entry.id).second) {
      entry.diagnostics.push_back(
          {DiagLevel::kError, "DUPLICATE_MOD_ID", "Duplicate mod id: " + entry.id});
      entry.valid = false;
      result.mods.push_back(std::move(entry));
      continue;
    }

    if (auto ov_it = state.option_overrides.find(entry.id); ov_it != state.option_overrides.end()) {
      for (const auto& [ok, ov] : ov_it->second) {
        if (entry.option_values.count(ok)) {
          entry.option_values[ok] = ov;
        }
      }
    }

    ScanModAssets(entry, canon_mod, state, catalog);
    entry.enabled = entry.valid && (enabled_set.count(entry.id) > 0);
    result.mods.push_back(std::move(entry));
  }

  std::sort(result.mods.begin(), result.mods.end(), [&](const ModEntry& a, const ModEntry& b) {
    const auto ra = order_rank.find(a.id);
    const auto rb = order_rank.find(b.id);
    const bool has_a = ra != order_rank.end();
    const bool has_b = rb != order_rank.end();
    if (has_a != has_b) return has_a;
    if (has_a && has_b && ra->second != rb->second) return ra->second < rb->second;
    if (a.default_priority != b.default_priority) return a.default_priority < b.default_priority;
    return a.id < b.id;
  });

  return result;
}

void AnalyzeConflictsAndDiagnostics(ScanResult& scan, const doax2::AfsCatalog&,
                                    bool top_wins) {
  struct Winner {
    std::size_t mod_index = 0;
    std::string mod_id;
  };
  std::map<std::string, Winner> winners;
  std::map<std::uint32_t, Winner> afs_winners;
  std::set<std::string> enabled_ids;

  for (auto& mod : scan.mods) {
    mod.conflicts.clear();
    mod.diagnostics.erase(
        std::remove_if(mod.diagnostics.begin(), mod.diagnostics.end(),
                       [](const ModDiagnostic& d) {
                         return d.code == "SPLIT_PAIR_MISSING" ||
                                d.code == "SPLIT_PAIR_MISMATCH" ||
                                d.code == "MISSING_REQUIREMENT" ||
                                d.code == "DECLARED_CONFLICT";
                       }),
        mod.diagnostics.end());
    if (mod.enabled && mod.valid) enabled_ids.insert(mod.id);
  }

  auto visit_index = [&](std::size_t idx) {
    auto& mod = scan.mods[idx];
    if (!mod.enabled || !mod.valid) return;
    for (const auto& target : mod.target_keys) {
      auto it = winners.find(target);
      if (it == winners.end()) {
        winners.emplace(target, Winner{idx, mod.id});
      } else {
        mod.conflicts.push_back({target, it->second.mod_id, false});
        scan.mods[it->second.mod_index].conflicts.push_back({target, mod.id, true});
      }
      if (target.rfind("afs:", 0) == 0) {
        const std::size_t sep = target.find(':', 4);
        if (sep != std::string::npos) {
          const int ptid_i = doax2_launcher::ParseInt(target.substr(4, sep - 4), -1);
          const int fid_i = doax2_launcher::ParseInt(target.substr(sep + 1), -1);
          if (ptid_i >= 0 && ptid_i <= 255 && fid_i >= 0 && fid_i <= 65535) {
            const std::uint32_t key =
                (static_cast<std::uint32_t>(ptid_i) << 16) | static_cast<std::uint32_t>(fid_i);
            afs_winners.emplace(key, Winner{idx, mod.id});
          }
        }
      }
    }
    for (const auto& req : mod.requires_ids) {
      if (!enabled_ids.count(req)) {
        mod.diagnostics.push_back(
            {DiagLevel::kWarning, "MISSING_REQUIREMENT", "Requires enabled mod: " + req});
      }
    }
    for (const auto& conf : mod.conflicts_ids) {
      if (enabled_ids.count(conf)) {
        mod.diagnostics.push_back(
            {DiagLevel::kWarning, "DECLARED_CONFLICT", "Declared incompatible with: " + conf});
      }
    }
  };

  if (top_wins) {
    for (std::size_t i = 0; i < scan.mods.size(); ++i) visit_index(i);
  } else {
    for (std::size_t i = scan.mods.size(); i-- > 0;) visit_index(i);
  }

  for (const auto& [packed, owner] : afs_winners) {
    const auto ptid = static_cast<std::uint8_t>(packed >> 16);
    const auto fid = static_cast<std::uint16_t>(packed & 0xFFFFu);
    const auto partner = doax2::GetPairedAfsEntry(ptid, fid);
    if (!partner) continue;
    const std::uint32_t partner_key =
        (static_cast<std::uint32_t>(partner->ptid) << 16) | partner->fid;
    auto pit = afs_winners.find(partner_key);
    if (pit == afs_winners.end()) {
      scan.mods[owner.mod_index].diagnostics.push_back(
          {DiagLevel::kWarning, "SPLIT_PAIR_MISSING",
           "Overrides paired AFS entry without companion .tpr/.cat or .xwb/.xsb."});
    } else if (pit->second.mod_index != owner.mod_index) {
      scan.mods[owner.mod_index].diagnostics.push_back(
          {DiagLevel::kWarning, "SPLIT_PAIR_MISMATCH",
           "Companion entry owned by different mod: " + pit->second.mod_id});
    }
  }
}

bool WriteActiveModsManifest(const std::filesystem::path& project_root,
                             const ScanResult& scan,
                             const ModState& state,
                             bool allow_native_plugins,
                             std::filesystem::path& out_manifest_path,
                             std::string& error) {
  out_manifest_path.clear();
  std::vector<const ModEntry*> active;
  for (const auto& mod : scan.mods) {
    if (mod.enabled && mod.valid) {
      active.push_back(&mod);
    }
  }
  if (active.empty()) {
    error.clear();
    return true;
  }

  std::error_code ec;
  const auto canon_mods_root = std::filesystem::weakly_canonical(scan.mods_dir, ec);
  std::ostringstream out;
  out << "schema_version = 1\n"
      << "mods_root = \"" << EscapeTomlString(canon_mods_root.string()) << "\"\n"
      << "allow_native_plugins = " << (allow_native_plugins ? "true" : "false") << "\n"
      << "priority_order = \"top_wins\"\n\n";

  int priority = 1;
  for (const ModEntry* mod : active) {
    const bool enable_plugins =
        allow_native_plugins && mod->has_native_so && mod->native_so_trusted;
    out << "[[mods]]\n"
        << "id = \"" << EscapeTomlString(mod->id) << "\"\n"
        << "priority = " << priority++ << "\n"
        << "root_dir = \"" << EscapeTomlString(mod->root_dir.string()) << "\"\n"
        << "has_afs = " << (mod->has_afs ? "true" : "false") << "\n"
        << "has_files = " << (mod->has_files ? "true" : "false") << "\n"
        << "has_textures = " << (mod->has_textures ? "true" : "false") << "\n"
        << "has_postfx = " << (mod->has_postfx ? "true" : "false") << "\n"
        << "has_guest_shaders = " << (mod->has_guest_shaders ? "true" : "false") << "\n"
        << "has_patches = " << (mod->has_patches ? "true" : "false") << "\n"
        << "has_scripts = " << (mod->has_scripts ? "true" : "false") << "\n"
        << "has_native_plugins = " << (enable_plugins ? "true" : "false") << "\n\n";

    out << "[mods.afs_alias]\n";
    for (const auto& [k, v] : mod->afs_aliases) {
      out << '"' << EscapeTomlString(k) << "\" = \"" << EscapeTomlString(v) << "\"\n";
    }
    out << "\n[mods.options]\n";
    for (const auto& [k, v] : mod->option_values) {
      const ModOptionDef* def = nullptr;
      for (const auto& d : mod->options) {
        if (d.key == k) {
          def = &d;
          break;
        }
      }
      out << '"' << EscapeTomlString(k) << "\" = " << FormatTomlOptionValue(def, v) << '\n';
    }
    out << "\n[mods.trusted_plugins]\n";
    if (enable_plugins) {
      for (const auto& [rel, sha] : mod->native_so_sha256) {
        const auto tr = state.trusted_plugin_sha256.find(PluginTrustKey(mod->id, rel));
        if (tr != state.trusted_plugin_sha256.end() && tr->second == sha) {
          out << '"' << EscapeTomlString(rel) << "\" = \"" << EscapeTomlString(sha) << "\"\n";
        }
      }
    }
    out << '\n';
  }

  const auto target = project_root / "config" / "active_mods.toml";
  if (!doax2_launcher::WriteFileAtomic(target, out.str(), error)) {
    return false;
  }
  out_manifest_path = target;
  return true;
}

bool CreateModTemplate(const std::filesystem::path& mods_dir, std::string_view raw_name,
                       std::filesystem::path& out_dir, std::string& error,
                       ModTemplateKind kind) {
  std::string slug;
  for (unsigned char ch : raw_name) {
    if (std::isalnum(ch)) {
      slug.push_back(static_cast<char>(std::tolower(ch)));
    } else if (ch == ' ' || ch == '-' || ch == '_') {
      if (!slug.empty() && slug.back() != '-') slug.push_back('-');
    }
  }
  while (!slug.empty() && slug.back() == '-') slug.pop_back();
  if (!IsSafeModId(slug)) {
    error = "Enter a mod name with letters or numbers.";
    return false;
  }

  std::error_code ec;
  std::filesystem::create_directories(mods_dir, ec);
  if (ec) {
    error = "Could not create mods folder: " + ec.message();
    return false;
  }
  const auto canon_root = std::filesystem::weakly_canonical(mods_dir, ec);
  const auto target = canon_root / slug;
  if (ec || !IsContainedInRoot(canon_root, target)) {
    error = "Invalid template destination path.";
    return false;
  }
  if (std::filesystem::exists(target, ec)) {
    error = "A mod folder named \"" + slug + "\" already exists.";
    return false;
  }

  for (const char* sub : {"afs", "files", "textures", "shaders/postfx", "patches", "scripts"}) {
    std::filesystem::create_directories(target / sub, ec);
    if (ec) {
      error = "Could not create mod subfolders: " + ec.message();
      return false;
    }
  }

  const std::string display = raw_name.empty() ? slug : EscapeTomlString(raw_name);
  std::ostringstream toml;
  toml << "[mod]\n"
       << "schema_version = 1\n"
       << "id = \"" << slug << "\"\n"
       << "name = \"" << display << "\"\n"
       << "version = \"1.0.0\"\n"
       << "author = \"Local Author\"\n";

  if (kind == ModTemplateKind::kPhotoStudio) {
    toml << "description = \"Photo Studio 6-DOF Free-Cam, orbit, pause/slow-mo, bookmarks, and hi-res capture (press F8 in-game).\"\n"
         << "game = \"doax2\"\n"
         << "title_id = \"544307D2\"\n"
         << "min_recomp_version = \"1.1.0\"\n"
         << "tags = [\"lua\", \"patches\"]\n"
         << "default_priority = 100\n"
         << "requires = []\n"
         << "conflicts = []\n\n"
         << "[capabilities]\n"
         << "afs_overlay = false\n"
         << "file_overlay = false\n"
         << "texture_override = false\n"
         << "postfx_shader = false\n"
         << "guest_shader = false\n"
         << "declarative_patch = true\n"
         << "lua_script = true\n"
         << "native_plugin = false\n\n"
         << "[options.default_fov]\n"
         << "type = \"int\"\n"
         << "label = \"Default FOV (deg)\"\n"
         << "default = 48\n"
         << "min = 20\n"
         << "max = 100\n"
         << "step = 2\n\n"
         << "[options.start_collision_bypass]\n"
         << "type = \"bool\"\n"
         << "label = \"Bypass Camera Collision\"\n"
         << "default = true\n";
  } else if (kind == ModTemplateKind::kPostFx) {
    toml << "description = \"Starter Post-FX compute shader preset (vibrance and contrast).\"\n"
         << "game = \"doax2\"\n"
         << "title_id = \"544307D2\"\n"
         << "min_recomp_version = \"1.1.0\"\n"
         << "tags = [\"postfx\"]\n"
         << "default_priority = 100\n"
         << "requires = []\n"
         << "conflicts = []\n\n"
         << "[capabilities]\n"
         << "afs_overlay = false\n"
         << "file_overlay = false\n"
         << "texture_override = false\n"
         << "postfx_shader = true\n"
         << "guest_shader = false\n"
         << "declarative_patch = false\n"
         << "lua_script = false\n"
         << "native_plugin = false\n";
  } else {
    toml << "description = \"Custom DOAX2 mod.\"\n"
         << "game = \"doax2\"\n"
         << "title_id = \"544307D2\"\n"
         << "min_recomp_version = \"1.1.0\"\n"
         << "tags = []\n"
         << "default_priority = 100\n"
         << "requires = []\n"
         << "conflicts = []\n";
  }

  if (!doax2_launcher::WriteFileAtomic(target / "mod.toml", toml.str(), error)) {
    return false;
  }

  if (kind == ModTemplateKind::kPhotoStudio) {
    static constexpr const char* kLuaScript =
        "local state = {\n"
        "  active = false,\n"
        "  orbit = false,\n"
        "  collision_bypass = true,\n"
        "  speed_mod = 1.0,\n"
        "  eye = {0.0, 1.5, 3.0},\n"
        "  yaw = 0.0,\n"
        "  pitch = 0.0,\n"
        "  roll = 0.0,\n"
        "  fov = 0.84,\n"
        "  pivot = {0.0, 1.2, 0.0},\n"
        "  dolly_t = 0.0,\n"
        "  dolly_playing = false,\n"
        "  init_done = false\n"
        "}\n\n"
        "local function catmull_rom(p0, p1, p2, p3, t)\n"
        "  local t2 = t * t\n"
        "  local t3 = t2 * t\n"
        "  return 0.5 * ((2.0 * p1) + (-p0 + p2) * t + (2.0 * p0 - 5.0 * p1 + 4.0 * p2 - p3) * t2 + (-p0 + 3.0 * p1 - 3.0 * p2 + p3) * t3)\n"
        "end\n\n"
        "function on_frame(dt)\n"
        "  if not state.init_done then\n"
        "    state.init_done = true\n"
        "    if doax2.options then\n"
        "      local deg = doax2.options.get_int(\"default_fov\", 48)\n"
        "      state.fov = deg * 3.14159265 / 180.0\n"
        "      state.collision_bypass = doax2.options.get_bool(\"start_collision_bypass\", true)\n"
        "    end\n"
        "  end\n"
        "  state.active = doax2.ui.checkbox(\"freecam\", \"Free-Cam Active\", state.active)\n"
        "  state.orbit = doax2.ui.checkbox(\"orbit\", \"Orbit Pivot Mode\", state.orbit)\n"
        "  state.collision_bypass = doax2.ui.checkbox(\"nocollide\", \"Bypass Camera Collision\", state.collision_bypass)\n"
        "  state.fov = doax2.ui.slider_float(\"fov\", \"FOV (rad)\", 0.25, 1.80, state.fov)\n"
        "  state.roll = doax2.ui.slider_float(\"roll\", \"Roll (rad)\", -1.57, 1.57, state.roll)\n"
        "  state.speed_mod = doax2.ui.slider_float(\"timescale\", \"Game Speed\", 0.0, 2.0, state.speed_mod)\n"
        "  if doax2.ui.button(\"snap\", \"Capture Hi-Res Photo\") then\n"
        "    doax2.photo.capture_hires(\"studio\")\n"
        "  end\n"
        "  if doax2.ui.button(\"dolly\", \"Toggle Spline Dolly\") then\n"
        "    state.dolly_playing = not state.dolly_playing\n"
        "    state.dolly_t = 0.0\n"
        "  end\n"
        "  doax2.game.set_speed_modifier(state.speed_mod)\n"
        "  doax2.camera.set_collision_bypass(state.active or state.collision_bypass)\n"
        "  doax2.camera.set_input_suppress(state.active)\n"
        "  if not state.active then\n"
        "    doax2.camera.clear_override()\n"
        "    return\n"
        "  end\n"
        "  local move = 2.5 * dt\n"
        "  if doax2.input.is_key_down(26) then state.eye[3] = state.eye[3] - move end\n"
        "  if doax2.input.is_key_down(22) then state.eye[3] = state.eye[3] + move end\n"
        "  if doax2.input.is_key_down(4) then state.eye[1] = state.eye[1] - move end\n"
        "  if doax2.input.is_key_down(7) then state.eye[1] = state.eye[1] + move end\n"
        "  if doax2.input.is_key_down(20) then state.eye[2] = state.eye[2] - move end\n"
        "  if doax2.input.is_key_down(8) then state.eye[2] = state.eye[2] + move end\n"
        "  if state.dolly_playing then\n"
        "    local bms = doax2.camera.list_bookmarks()\n"
        "    if #bms >= 2 then\n"
        "      state.dolly_t = state.dolly_t + dt * 0.25\n"
        "      if state.dolly_t >= (#bms - 1) then\n"
        "        state.dolly_playing = false\n"
        "      else\n"
        "        local i = math.floor(state.dolly_t) + 1\n"
        "        local f = state.dolly_t - math.floor(state.dolly_t)\n"
        "        local p0 = bms[math.max(1, i - 1)]\n"
        "        local p1 = bms[i]\n"
        "        local p2 = bms[math.min(#bms, i + 1)]\n"
        "        local p3 = bms[math.min(#bms, i + 2)]\n"
        "        for c = 1, 3 do\n"
        "          state.eye[c] = catmull_rom(p0.eye[c], p1.eye[c], p2.eye[c], p3.eye[c], f)\n"
        "          state.pivot[c] = catmull_rom(p0.target[c], p1.target[c], p2.target[c], p3.target[c], f)\n"
        "        end\n"
        "      end\n"
        "    end\n"
        "  end\n"
        "  local tgt = {\n"
        "    state.eye[1] + math.sin(state.yaw) * math.cos(state.pitch),\n"
        "    state.eye[2] + math.sin(state.pitch),\n"
        "    state.eye[3] - math.cos(state.yaw) * math.cos(state.pitch)\n"
        "  }\n"
        "  if state.orbit or state.dolly_playing then\n"
        "    tgt = state.pivot\n"
        "  end\n"
        "  doax2.camera.set_override({\n"
        "    eye = state.eye,\n"
        "    target = tgt,\n"
        "    fov = state.fov,\n"
        "    roll = state.roll,\n"
        "    near_clip = 0.05,\n"
        "    far_clip = 4000.0\n"
        "  })\n"
        "end\n";
    static constexpr const char* kBookmarksToml =
        "schema_version = 1\n\n"
        "[[camera_bookmark]]\n"
        "name = \"portrait_close\"\n"
        "screen_id = -1\n"
        "eye = [0.0, 1.45, 2.2]\n"
        "target = [0.0, 1.25, 0.0]\n"
        "fov_deg = 42.0\n"
        "roll_deg = 0.0\n"
        "near_clip = 0.05\n"
        "far_clip = 2000.0\n";
    if (!doax2_launcher::WriteFileAtomic(target / "scripts" / "photo_studio.lua", kLuaScript,
                                         error) ||
        !doax2_launcher::WriteFileAtomic(target / "patches" / "camera_bookmarks.toml",
                                         kBookmarksToml, error)) {
      return false;
    }
  } else if (kind == ModTemplateKind::kPostFx) {
    static constexpr const char* kGlsl =
        "#version 450\n"
        "layout(local_size_x = 16, local_size_y = 8, local_size_z = 1) in;\n"
        "layout(push_constant) uniform ModPostFxConstants {\n"
        "  uvec2 u_size;\n"
        "  vec2 u_size_inv;\n"
        "  float u_time;\n"
        "  uint u_frame;\n"
        "  vec4 u_params[4];\n"
        "};\n"
        "layout(set = 0, binding = 0) uniform sampler2D u_source;\n"
        "layout(set = 1, binding = 0, rgba16f) writeonly uniform image2D u_dest;\n"
        "void main() {\n"
        "  uvec2 pixel = gl_GlobalInvocationID.xy;\n"
        "  if (any(greaterThanEqual(pixel, u_size))) return;\n"
        "  vec2 uv = (vec2(pixel) + vec2(0.5)) * u_size_inv;\n"
        "  vec4 col = textureLod(u_source, uv, 0.0);\n"
        "  float vibrance = u_params[0].x;\n"
        "  float contrast = u_params[0].y;\n"
        "  float luma = dot(col.rgb, vec3(0.2126, 0.7152, 0.0722));\n"
        "  vec3 sat = mix(vec3(luma), col.rgb, 1.0 + vibrance);\n"
        "  vec3 out_rgb = clamp((sat - 0.5) * (1.0 + contrast) + 0.5, 0.0, 1.0);\n"
        "  imageStore(u_dest, ivec2(pixel), vec4(out_rgb, col.a));\n"
        "}\n";
    static constexpr const char* kPostFxToml =
        "schema_version = 1\n\n"
        "[[pass]]\n"
        "id = \"vibrance\"\n"
        "shader = \"vibrance.glsl\"\n"
        "enabled = true\n"
        "params = [0.18, 0.06, 0.0, 0.0, 0.0, 0.0, 0.0, 0.0, 0.0, 0.0, 0.0, 0.0, 0.0, 0.0, 0.0, 0.0]\n";
    if (!doax2_launcher::WriteFileAtomic(target / "shaders" / "postfx" / "vibrance.glsl", kGlsl,
                                         error) ||
        !doax2_launcher::WriteFileAtomic(target / "shaders" / "postfx" / "vibrance.toml",
                                         kPostFxToml, error)) {
      return false;
    }
  }

  out_dir = target;
  error.clear();
  return true;
}

}
