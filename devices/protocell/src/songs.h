#pragma once
// Songs as the family keeps them (/songs/<name>/: the contract in yggi/music-commons contracts/song), sent by a host as
// files over SysEx 52 to 5F (lib microcell/files/files.h) into the library's partition. One chosen (controls.h play.song)
// is made into a whole play (lib brain/song_play.h) and played as any other (plays.h). All of it on the loop.
#include <LittleFS.h>
#include <microcell/brain/song_play.h>
#include <microcell/brain/song_reads.h>
#include <microcell/brain/song_shelf.h>
#include <microcell/files/disk_fs.h>
#include <microcell/files/files.h>
#include <microcell/log.h>
#include <microcell/rt/memory.h>

#include <algorithm>
#include <memory>
#include <string>
#include <vector>

#include "controls.h"
#include "instruments.h"
#include "slots.h"

namespace protocell::songs {

using Bytes = mc::files::Bytes;

inline bool ready = false;  // the partition is there
inline mc::files::FsDisk disk([]() -> fs::FS* { return ready ? &LittleFS : nullptr; }, [] { return static_cast<uint64_t>(slots::freeBytes()); });
inline mc::brain::SongShelf shelf(disk);
inline std::vector<std::string> names;  // by name; play.song counts in them from 1
inline std::vector<std::string> touched;  // the songs a file of which came or went, and nobody has looked since
inline uint32_t changedMs = 0;          // when the last one did; 0: none

class Keeper : public mc::files::Keeper {
public:
  bool reads(const std::string& path, const Bytes& data, std::string& why) override {
    mc::rt::memory::toPsram(true);
    const bool good = mc::brain::card::detail::song(path.substr(std::string(SONG_FOLDERS[0]).size() + 1), std::string(data.begin(), data.end()), why);
    mc::rt::memory::toPsram(false);
    return good;
  }
  void changed(const std::string& path, const Bytes&) override { touch(path); }
  void erased(const std::string& path) override { touch(path); }

private:
  static void touch(const std::string& path) {
    const size_t from = std::string(SONG_FOLDERS[0]).size() + 1;
    const std::string name = path.size() > from ? path.substr(from, path.find('/', from) - from) : "";
    if (std::find(touched.begin(), touched.end(), name) == touched.end()) touched.push_back(name);
    changedMs = millis() | 1;
  }
};
inline Keeper keeper;
inline mc::files::AtOnce worker;
inline mc::files::Files files(disk, keeper, worker, FILES_DECL.folders, FILES_DECL.count, FILES_DECL.largest);

inline void look() {
  names = shelf.list();
  if (names.size() > SONGS) names.resize(SONGS);
}
inline void begin(bool there) {
  ready = there;
  if (!there) return;
  look();
  files.begin();
}
// The number a song has, 0: it is gone
inline uint8_t numberOf(const std::string& name) {
  const auto at = std::find(names.begin(), names.end(), name);
  return at == names.end() ? 0 : static_cast<uint8_t>(at - names.begin() + 1);
}

// Once no more files have come for a while, those there are; true then
inline bool settled(uint32_t nowMs) {
  if (!changedMs || nowMs - changedMs < 700) return false;
  changedMs = 0;
  look();
  return true;
}

// Song `n` as the bytes of a whole play; false and why. What isn't played of it, the log says.
inline bool read(uint8_t n, std::string& name, Bytes& play, std::string& why) {
  if (!n || n > names.size()) return why = "there is no such song", false;
  name = names[n - 1];
  mc::rt::memory::toPsram(true);
  bool good = false;
  {
    auto d = std::make_unique<mc::brain::SongData>();
    auto made = std::make_unique<mc::brain::songplay::Made>();
    // (one it brings; then a slot's, which was put there by hand; then the firmware's)
    const auto code = [&](const std::string& called, Bytes& bytes) {
      if (shelf.instrument(name, called, bytes)) return true;
      for (int p = SLOT_FIRST; p <= PROGRAM_LAST; ++p)
        if (const auto* e = slots::shelf.find(static_cast<uint16_t>(p)); e && e->name == called) return slots::shelf.read(static_cast<uint16_t>(p), bytes);
      for (int p = 0; p < instruments::COUNT; ++p)
        if (called == instruments::NAMES[p]) return bytes.assign(instruments::BYTECODE[p].data, instruments::BYTECODE[p].data + instruments::BYTECODE[p].size), true;
      return false;
    };
    good = shelf.read(name, *d, why) && mc::brain::songplay::playOf(*d, PARTS, code, *made, why);
    for (const std::string& left : made->left) mc::logPrintf("song %u, not played: %s", n, left.c_str());
    if (good) play = std::move(made->play);
  }
  mc::rt::memory::toPsram(false);
  return good;
}

}  // namespace protocell::songs
