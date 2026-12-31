#pragma once
// The files a brain keeps on its card, as a host may reach them (files/files.h, docs/control-protocol.md "Files"): one
// row a kind, its folder and what reads it. A file is taken only where the brain's own reader takes it, so what a host
// writes, the screen can load. A new kind of file is a row here and its folder in card_folders.h. Pure.
#include <memory>
#include <string>

#include "../cells/instrument.h"
#include "../cells/processor.h"
#include "../files/files.h"
#include "../ui/face.h"
#include "card_folders.h"
#include "patch.h"
#include "pattern.h"
#include "set.h"
#include "song.h"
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
// "<song>/song.json", and beside it its clips and the instruments and processors it brings
inline bool song(const std::string& name, const std::string& text, std::string& why) {
  const size_t slash = name.find('/');
  const std::string in = slash == std::string::npos ? "" : name.substr(slash + 1);
  if (in == "song.json") {
    auto s = std::make_unique<Song>();
    return readSong(text, *s, why) && songFits(*s, why);
  }
  if (in.compare(0, 6, "clips/") == 0) {
    if (!named(in.substr(6), why)) return false;
    std::string other;
    return readPattern(text, *std::make_unique<Pattern>(), why) || readNotes(text, *std::make_unique<NotesClip>(), other) ||
           (why = "neither steps (" + why + ") nor notes (" + other + ")", false);
  }
  const auto piece = [&](const std::string& of) {
    return in.compare(0, of.size(), of) == 0 && in.find('/', of.size()) == std::string::npos && in.size() > of.size() + 5 && in.compare(in.size() - 5, 5, ".celb") == 0;
  };
  if (piece("processors/")) return cells::Processor::check(reinterpret_cast<const uint8_t*>(text.data()), text.size(), why);
  if (piece("instruments/")) {
    auto one = std::make_unique<cells::Instrument>();
    return one->check(reinterpret_cast<const uint8_t*>(text.data()), text.size()) || (why = one->why(), false);
  }
  return why = "a song's folder keeps song.json, clips/<name>.json, instruments/<name>.celb and processors/<name>.celb", false;
}
inline bool layout(const std::string& name, const std::string& text, std::string& why) {
  ui::Face face;
  if (!only(name, "face.json", why) || !ui::readFace(text, face, why)) return false;
  const auto problems = ui::faceProblems(face);
  return problems.empty() || (why = problems[0], false);
}
}  // namespace detail

inline constexpr Kind KINDS[] = {
  {"/songs", "Songs", detail::song},
  {"/scenes", "Scenes", detail::song},
  {"/sets", "Sets", detail::set},
  {"/patterns", "Patterns", detail::pattern},
  {"/patches", "Patches", detail::patch},
  {"/touch", "Touch presets", detail::touch},
  {"/layouts", "Layout", detail::layout},
};
static_assert(sizeof(KINDS) / sizeof(KINDS[0]) == KIND_COUNT, "a row a folder of card_folders.h");
namespace detail {
constexpr bool same(const char* a, const char* b) { return *a == *b && (*a == 0 || same(a + 1, b + 1)); }
constexpr bool inOrder(uint8_t i = 0) { return i == KIND_COUNT || (same(KINDS[i].folder, FOLDERS[i]) && inOrder(i + 1)); }
}  // namespace detail
static_assert(detail::inOrder(), "the rows in card_folders.h's order");

inline bool reads(const std::string& path, const files::Bytes& data, std::string& why) {
  for (const Kind& k : KINDS) {
    const std::string top = std::string(k.folder) + "/";
    if (path.compare(0, top.size(), top) == 0) return k.reads(path.substr(top.size()), std::string(data.begin(), data.end()), why);
  }
  return why = "no folder of this device's", false;
}

}  // namespace mc::brain::card
