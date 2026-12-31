#pragma once
// The files a brain keeps on its card, as a host may reach them (files/files.h, docs/control-protocol.md "Files"): one
// row a kind, its folder and what reads it. A file is taken only where the brain's own reader takes it, so what a host
// writes, the screen can load. A new kind of file is a row here. Pure.
#include <memory>
#include <string>

#include "../files/files.h"
#include "../ui/face.h"
#include "patch.h"
#include "pattern.h"
#include "set.h"
#include "touch_presets.h"

namespace mc::brain::card {

struct Kind {
  const char* folder;
  const char* what;                                                                     // as a page may call them
  bool (*reads)(const std::string& name, const std::string& text, std::string& why);  // `name`: past the folder
};

namespace detail {
// "<name>.json", straight in its folder
inline bool named(const std::string& name, std::string& why) {
  if (name.find('/') == std::string::npos && name.size() > 5 && name.compare(name.size() - 5, 5, ".json") == 0) return true;
  return why = "only <name>.json is kept in this folder", false;
}
inline bool only(const std::string& name, const char* one, std::string& why) {
  if (name == one) return true;
  return why = std::string("only ") + one + " is kept in this folder", false;
}
// (each of them too large for a task's stack)
inline bool set(const std::string& name, const std::string& text, std::string& why) {
  return named(name, why) && readSet(text, *std::make_unique<Set>(), why);
}
inline bool pattern(const std::string& name, const std::string& text, std::string& why) {
  return named(name, why) && readPattern(text, *std::make_unique<Pattern>(), why);
}
inline bool patch(const std::string& name, const std::string& text, std::string& why) {
  const size_t slash = name.find('/');
  const std::string kind = name.substr(0, slash);
  uint8_t k = 0;
  while (k < static_cast<uint8_t>(PatchFor::COUNT) && kind != PATCH_FOR[k]) ++k;
  if (slash == std::string::npos || k == static_cast<uint8_t>(PatchFor::COUNT)) return why = "a patch is kept in the folder of what plays it", false;
  auto p = std::make_unique<Patch>();
  if (!named(name.substr(slash + 1), why) || !readPatch(text, *p, why)) return false;
  if (p->what == static_cast<PatchFor>(k)) return true;
  return why = std::string("a patch for ") + PATCH_FOR[static_cast<uint8_t>(p->what)] + " in another's folder", false;
}
inline bool touch(const std::string& name, const std::string& text, std::string& why) {
  auto all = std::make_unique<TouchPreset[]>(TOUCH_PRESET_COUNT);
  return only(name, "presets.json", why) && readTouchPresets(text, all.get(), why);
}
inline bool layout(const std::string& name, const std::string& text, std::string& why) {
  ui::Face face;
  if (!only(name, "face.json", why) || !ui::readFace(text, face, why)) return false;
  const auto problems = ui::faceProblems(face);
  return problems.empty() || (why = problems[0], false);
}
}  // namespace detail

inline constexpr Kind KINDS[] = {
  {"/sets", "Sets", detail::set},
  {"/patterns", "Patterns", detail::pattern},
  {"/patches", "Patches", detail::patch},
  {"/touch", "Touch presets", detail::touch},
  {"/layouts", "Layout", detail::layout},
};
inline constexpr uint8_t KIND_COUNT = sizeof(KINDS) / sizeof(KINDS[0]);

// Their folders alone, as files.h and the manifest take them
inline const char* const* folders() {
  struct All {
    const char* at[KIND_COUNT];
    All() {
      for (uint8_t i = 0; i < KIND_COUNT; ++i) at[i] = KINDS[i].folder;
    }
  };
  static const All all;
  return all.at;
}

inline bool reads(const std::string& path, const files::Bytes& data, std::string& why) {
  for (const Kind& k : KINDS) {
    const std::string top = std::string(k.folder) + "/";
    if (path.compare(0, top.size(), top) == 0) return k.reads(path.substr(top.size()), std::string(data.begin(), data.end()), why);
  }
  return why = "no folder of this device's", false;
}

}  // namespace mc::brain::card
