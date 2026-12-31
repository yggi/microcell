#pragma once
// A library's slots (library.h) as files of an Arduino file system, on the flash (LittleFS) or a card:
// <folder>/<slot>.celb. What they are is read once, at begin(); a file that isn't whole is left out and said in the log.
#include <Arduino.h>
#include <FS.h>

#include <functional>
#include <map>

#include "../log.h"
#include "library.h"

namespace mc::cells::library {

class FsShelf : public Shelf {
public:
  // Slots `first` to `last`; `room` says how many bytes are free
  // (a folder a kind of piece, where a device keeps more than instruments)
  FsShelf(fs::FS& f, const char* folder, uint16_t first, uint16_t last, std::function<uint32_t()> room)
      : fs(f), dir(folder), lo(first), hi(last), room(std::move(room)) {}

  // Before begin(): the files of slots from `from` on moved `by` slots up, where a firmware has come to hold more of its
  // own. One whose place is past the last stays where it was, and the log says it.
  void move(uint16_t from, uint16_t by) {
    for (int s = hi; s >= from; --s) {
      const std::string at = path(static_cast<uint16_t>(s));
      if (!fs.exists(at.c_str())) continue;
      if (s + by > hi || !fs.rename(at.c_str(), path(static_cast<uint16_t>(s + by)).c_str())) mc::logPrintf("library: %s has no room %u slots further", at.c_str(), by);
    }
  }
  // The files read; false where the folder can't be made
  bool begin() {
    entries.clear();
    for (size_t at = 0; at != std::string::npos;) {  // (each folder on the way)
      at = dir.find('/', at + 1);
      const std::string part = dir.substr(0, at);
      if (!fs.exists(part.c_str()) && !fs.mkdir(part.c_str())) return false;
    }
    fs.remove(temporary().c_str());
    for (uint16_t s = lo; s <= hi; ++s) {
      std::vector<uint8_t> f;
      if (!fs.exists(path(s).c_str())) continue;
      Entry e;
      e.slot = s;
      if (slurp(path(s), f) && fromFile(f, e)) entries[s] = e;
      else mc::logPrintf("library: %s is not a whole piece, left out", path(s).c_str());
    }
    return ready = true;
  }

  uint16_t first() const override { return lo; }
  uint16_t last() const override { return hi; }
  const Entry* find(uint16_t slot) const override {
    const auto it = entries.find(slot);
    return it == entries.end() ? nullptr : &it->second;
  }
  const Entry* from(uint16_t slot) const override {
    const auto it = entries.lower_bound(slot);
    return it == entries.end() ? nullptr : &it->second;
  }
  bool read(uint16_t slot, std::vector<uint8_t>& code) override {
    std::vector<uint8_t> f;
    Entry e;
    const Entry* was = find(slot);
    return was && slurp(path(slot), f) && fromFile(f, e, &code) && e.hash == was->hash;
  }
  bool write(uint16_t slot, const std::string& name, const std::vector<uint8_t>& code) override { return put(slot, name, code) && note(slot, name, code); }
  bool put(uint16_t slot, const std::string& name, const std::vector<uint8_t>& code) override {
    if (!ready || slot < lo || slot > hi) return false;
    const std::vector<uint8_t> f = toFile(name, code);
    {
      File out = fs.open(temporary().c_str(), FILE_WRITE);
      if (!out) return false;
      const bool whole = out.write(f.data(), f.size()) == f.size();
      out.close();
      std::vector<uint8_t> back;
      if (!whole || !slurp(temporary(), back) || back != f) return fs.remove(temporary().c_str()), false;
    }
    // (put in the old one's place in one step: LittleFS replaces what is there, a card's FAT doesn't)
    if (!fs.rename(temporary().c_str(), path(slot).c_str()) &&
        !(fs.remove(path(slot).c_str()) && fs.rename(temporary().c_str(), path(slot).c_str())))
      return false;
    return true;
  }
  bool note(uint16_t slot, const std::string& name, const std::vector<uint8_t>& code) override {
    Entry& e = entries[slot];
    e.slot = slot, e.name = name, e.size = static_cast<uint32_t>(code.size()), e.hash = hashOf(code.data(), code.size());
    return true;
  }
  bool erase(uint16_t slot) override {
    if (!find(slot)) return true;
    if (!fs.remove(path(slot).c_str())) return false;
    entries.erase(slot);
    return true;
  }
  uint32_t freeBytes() override { return ready ? room() : 0; }

private:
  std::string path(uint16_t slot) const {
    char n[16];
    snprintf(n, sizeof(n), "/%03u.celb", slot);
    return dir + n;
  }
  std::string temporary() const { return dir + "/new.tmp"; }
  bool slurp(const std::string& from, std::vector<uint8_t>& to) {
    File f = fs.open(from.c_str(), FILE_READ);
    if (!f || f.size() > LARGEST + LONGEST_NAME + 9) return false;
    to.resize(f.size());
    const bool whole = f.read(to.data(), to.size()) == to.size();
    f.close();
    return whole;
  }

  fs::FS& fs;
  std::string dir;
  uint16_t lo, hi;
  std::function<uint32_t()> room;
  std::map<uint16_t, Entry> entries;
  bool ready = false;
};

}  // namespace mc::cells::library
