#pragma once

#include <cstdint>
#include <filesystem>
#include <string>
#include <unordered_map>
#include <vector>

namespace rex::memory {
class Memory;
}

namespace doax2_mods {

struct ModOptionValue;

struct LuaUiControl {
  enum class Kind : uint8_t {
    kCheckbox = 0,
    kFloatSlider = 1,
    kIntSlider = 2,
    kCombo = 3,
    kButton = 4,
    kText = 5,
  };
  Kind kind = Kind::kCheckbox;
  std::string mod_id;
  std::string key;
  std::string label;
  float min_val = 0.0f;
  float max_val = 1.0f;
  float float_val = 0.0f;
  int32_t min_int = 0;
  int32_t max_int = 100;
  int32_t int_val = 0;
  bool bool_val = false;
  bool button_clicked = false;
  std::vector<std::string> combo_items;
  std::string text_val;
};

struct LuaScriptStatus {
  std::string mod_id;
  std::string script_name;
  bool faulted = false;
  std::string last_error;
  size_t memory_bytes = 0;
};

class LuaModHost {
 public:
  static constexpr size_t kMaxScriptMemoryBytes = 16u * 1024u * 1024u;
  static constexpr int kMaxInstructionsPerCall = 50000;

  LuaModHost();
  ~LuaModHost();

  LuaModHost(const LuaModHost&) = delete;
  LuaModHost& operator=(const LuaModHost&) = delete;

  bool LoadScript(const std::string& mod_id,
                  const std::filesystem::path& script_path,
                  const std::filesystem::path& mod_root,
                  const std::unordered_map<std::string, ModOptionValue>& options);
  bool LoadScriptFromStringForTest(const std::string& mod_id,
                                   const std::string& script_name,
                                   const std::string& source,
                                   const std::unordered_map<std::string, ModOptionValue>& options);
  void TickFrame(rex::memory::Memory* memory, uint8_t* base, uint64_t frame_count, float dt);
  void OnPreCameraBuild(rex::memory::Memory* memory, uint8_t* base);
  std::vector<LuaUiControl> SnapshotControls();
  void ApplyControlUpdate(const LuaUiControl& updated);
  std::vector<LuaScriptStatus> SnapshotStatus();
  void Clear(rex::memory::Memory* memory = nullptr, uint8_t* base = nullptr);

 private:
  struct Impl;
  Impl* impl_ = nullptr;
};

}
