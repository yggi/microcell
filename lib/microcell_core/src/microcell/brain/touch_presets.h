#pragma once
// A touch surface's presets as a file, those that differ from the built-in ones (TOUCH_DEFAULTS):
//
//   {"format":"microcell-touch","version":1,"presets":[
//   {"slot":11,"name":"Wide pad","set":{"x":20,"y":21,"octave":2, ...}}]}
//
// `set` says values by their control id without "touch.", enums by their place. A value not said is the
// slot's built-in one; a slot not named is built-in. Pure.
#include <string>
#include "set.h"
#include "touch_rows.h"

namespace mc {
namespace brain {

static constexpr int TOUCH_FORMAT_VERSION = 1;
struct TouchPresetField { const char* id; uint8_t lo, hi; };
inline constexpr TouchPresetField TOUCH_PRESET_IDS[TOUCH_FIELD_COUNT] = {  // TOUCH_PRESET_FIELDS' order
  {"x", 0, 21}, {"y", 0, 21}, {"reach", 0, 2}, {"reach_y", 0, 2}, {"octave", 0, 7}, {"range", 1, 3},
  {"chords", 0, 2}, {"beat", 0, 6}, {"hits", 1, 16}, {"length", 5, 100}, {"bars", 0, 2}};

inline bool samePreset(const TouchPreset& a, const TouchPreset& b) {
  return std::strcmp(a.name, b.name) == 0 && std::memcmp(a.values, b.values, sizeof(a.values)) == 0;
}

inline std::string writeTouchPresets(const TouchPreset* presets) {
  std::string out = "{\"format\":\"microcell-touch\",\"version\":" + std::to_string(TOUCH_FORMAT_VERSION) + ",\"presets\":[";
  bool first = true;
  for (uint8_t i = 0; i < TOUCH_PRESET_COUNT; ++i) {
    if (samePreset(presets[i], TOUCH_DEFAULTS[i])) continue;
    out += first ? "\n" : ",\n";
    first = false;
    out += "{\"slot\":" + std::to_string(i + 1) + ",\"name\":";
    setdetail::esc(out, presets[i].name);
    out += ",\"set\":{";
    for (uint8_t k = 0; k < TOUCH_FIELD_COUNT; ++k) {
      if (k) out += ',';
      setdetail::esc(out, TOUCH_PRESET_IDS[k].id);
      out += ':' + std::to_string(presets[i].values[k]);
    }
    out += "}}";
  }
  return out + "]}\n";
}

// Every slot, from a file: false and all built-in where it is not one.
inline bool readTouchPresets(const std::string& text, TouchPreset* presets, std::string& err) {
  for (uint8_t i = 0; i < TOUCH_PRESET_COUNT; ++i) presets[i] = TOUCH_DEFAULTS[i];
  mc::ui::json::Value v;
  mc::ui::json::Reader r;
  if (!r.parse(text, v)) {
    err = r.error;
    return false;
  }
  if (!v.isObject() || v["format"].str() != "microcell-touch") {
    err = "not a touch surface's presets";
    return false;
  }
  if (v["version"].num(0) > TOUCH_FORMAT_VERSION) {
    err = "presets from a newer firmware";
    return false;
  }
  const auto& list = v["presets"];
  for (size_t i = 0; i < list.size(); ++i) {
    const int slot = static_cast<int>(list[i]["slot"].num(0)) - 1;
    if (slot < 0 || slot >= TOUCH_PRESET_COUNT) continue;
    TouchPreset& p = presets[slot];
    const std::string name = list[i]["name"].str();
    if (!name.empty()) {
      std::strncpy(p.name, name.c_str(), TOUCH_PRESET_NAME);
      p.name[TOUCH_PRESET_NAME] = 0;
    }
    const auto& set = list[i]["set"];
    for (uint8_t k = 0; k < TOUCH_FIELD_COUNT; ++k)
      p.values[k] = setdetail::u8(set[TOUCH_PRESET_IDS[k].id], p.values[k], TOUCH_PRESET_IDS[k].lo, TOUCH_PRESET_IDS[k].hi);
  }
  return true;
}

}  // namespace brain
}  // namespace mc
