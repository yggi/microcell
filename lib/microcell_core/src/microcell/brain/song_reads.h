#pragma once
// What a file of a song's folder must be for a device that plays songs to take it: song.json, its clips, and the
// instruments and processors it brings. Pure.
#include <memory>
#include <string>

#include "../cells/instrument.h"
#include "../cells/processor.h"
#include "pattern.h"
#include "song.h"

namespace mc::brain::card::detail {

// "<name>.json", straight in its folder
inline bool named(const std::string& name, std::string& why) {
  if (name.find('/') == std::string::npos && name.size() > 5 && name.compare(name.size() - 5, 5, ".json") == 0) return true;
  return why = "only <name>.json is kept in this folder", false;
}
// "<song>/song.json", and beside it its clips and what it brings (each too large for a task's stack)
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

}  // namespace mc::brain::card::detail
