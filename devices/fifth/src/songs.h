#pragma once
// fifth's songs on its card (lib microcell/brain/song_shelf.h: /songs/<name>/, a folder each), and the sets saved before
// there were any (/sets/<name>.json, never written now): one opens as a song of one scene. The song playing is kept as it
// changes in /songs/.playing/, so a restart loses nothing. Read and written on core 1, never by the brain's task, which
// takes and gives the song itself (brain_mode.h).
#include <algorithm>
#include <functional>
#include <memory>
#include <string>
#include <vector>

#include <microcell/brain/song_shelf.h>
#include <microcell/files/disk_fs.h>

#include "card.h"
#include "sets.h"
#include "songs_list.h"

namespace fifth {
namespace songs {

using mc::brain::SongData;
using mc::brain::SongShelf;

inline mc::files::FsDisk disk([] { return card::fs(); }, [] { return card::freeBytes(); });
inline SongShelf shelf(disk);
inline SongShelf scenes(disk, SongShelf::SCENES);  // scenes by themselves, a song of one each

// The songs, newest name first (a new one's starts with its date), then the sets.
inline std::vector<Kept> list() {
  std::vector<Kept> out;
  auto names = shelf.list();
  std::sort(names.begin(), names.end(), std::greater<std::string>());
  for (auto& n : names) out.push_back({std::move(n), false});
  for (auto& n : sets::list()) out.push_back({std::move(n), true});
  return out;
}

inline bool load(const Kept& k, SongData& d, std::string& err) {
  if (!k.set) return shelf.read(k.name, d, err);
  auto s = std::make_unique<mc::brain::Set>();
  if (!sets::load(k.name, *s, err)) return false;
  return d = mc::brain::songOfSet(*s), true;
}

// The song playing at the last stop: as kept, or by a firmware from before songs, as its set; false where there is none.
// `was`: that set, and what it came from.
inline bool loadPlaying(SongData& d, bool& was, std::string& from) {
  std::string text, err;
  if ((was = false, shelf.read(SongShelf::PLAYING, d, err))) return true;
  auto s = std::make_unique<mc::brain::Set>();
  if (!sets::readFile(sets::PLAYING, text) || !mc::brain::readSet(text, *s, err)) return false;
  was = true, from = s->name;
  return d = mc::brain::songOfSet(*s), true;
}

inline std::string newName() { return sets::newName(shelf.list(), "song"); }

}  // namespace songs
}  // namespace fifth
