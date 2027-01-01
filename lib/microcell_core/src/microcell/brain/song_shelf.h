#pragma once
// The songs on a card, a folder each (song.h says what is in one): listed, read, written, and the one playing kept as it
// changes. song.json is written last and names all the rest, so a card pulled in the middle leaves a folder that reads;
// a file that is there as it should be is not written again. On a files::Disk (../files/files.h). Pure.
#include <map>
#include <string>
#include <utility>
#include <vector>

#include "../files/files.h"
#include "song.h"
#include "song_clips.h"

namespace mc {
namespace brain {

// A song as its files, by their paths in its folder, song.json last.
struct SongFiles {
  std::vector<std::pair<std::string, files::Bytes>> all;
  uint32_t music = 0;  // the same for two that are the same music: name, time and firmware apart
};
inline files::Bytes bytesOf(const std::string& s) { return files::Bytes(s.begin(), s.end()); }

inline SongFiles filesOf(const SongData& d) {
  SongFiles out;
  auto hashed = [&](const std::string& s) { out.music = (out.music ^ files::hashOf(reinterpret_cast<const uint8_t*>(s.data()), s.size())) * 16777619u; };
  for (size_t i = 0; i < d.clips.size(); ++i) {
    const std::string text = writeClip(d.clips[i]);
    hashed(d.song.clips[i].id + "\n" + text);
    out.all.push_back({"clips/" + d.song.clips[i].id + ".json", bytesOf(text)});
  }
  Song bare = d.song;
  bare.name = bare.saved = bare.device = bare.firmware = "";
  hashed(writeSong(bare));
  out.all.push_back({"song.json", bytesOf(writeSong(d.song))});
  return out;
}

class SongShelf {
public:
  static constexpr const char* DIR = "/songs";
  static constexpr const char* SCENES = "/scenes";  // a scene by itself is a song of one, kept the same way
  static constexpr const char* PLAYING = ".playing";  // (a name no song has: files.h)

  explicit SongShelf(files::Disk& d, const char* in = DIR) : disk(d), dir(in) {}

  // The songs there, by name
  std::vector<std::string> list() {
    std::vector<files::Entry> in;
    std::vector<std::string> out;
    if (disk.there()) disk.list(dir, in);
    for (const auto& e : in)
      if (e.folder && files::nameFits(e.name) && has(e.name)) out.push_back(e.name);
    return out;
  }
  bool has(const std::string& name) {
    uint32_t n = 0;
    return disk.there() && disk.size(at(name, "song.json"), n);
  }

  // One read whole; false with why it can't be played
  bool read(const std::string& name, SongData& d, std::string& err) {
    d = SongData{};
    std::string text;
    if (!slurp(at(name, "song.json"), text)) return err = "it is not on the card", false;
    if (!readSong(text, d.song, err) || !songFits(d.song, err)) return false;
    for (const SongClip& c : d.song.clips) {
      d.clips.emplace_back();
      if (!slurp(at(name, "clips/" + c.id + ".json"), text)) return err = "its clip " + c.id + " is missing", false;
      if (!readClip(c.kind, text, d.clips.back(), err)) return err = "clip " + c.id + ": " + err, false;
    }
    return true;
  }
  // An instrument it brings along, in cells' bytecode, and a processor
  bool instrument(const std::string& name, const std::string& which, files::Bytes& code) {
    uint32_t n = 0;
    return disk.there() && disk.size(at(name, instrumentPath(which)), n) && disk.read(at(name, instrumentPath(which)), code);
  }
  bool processor(const std::string& name, const std::string& which, files::Bytes& code) {
    uint32_t n = 0;
    return disk.there() && disk.size(at(name, processorPath(which)), n) && disk.read(at(name, processorPath(which)), code);
  }
  static std::string processorPath(const std::string& which) { return "processors/" + setFileName(which) + ".celb"; }
  static std::string instrumentPath(const std::string& which) { return "instruments/" + setFileName(which) + ".celb"; }

  // The song as `name`, over what that was. What its folder has besides goes, once the rest is there.
  bool write(const std::string& name, const SongFiles& f, std::string& err) {
    if (!disk.there()) return err = "no card", false;
    const bool playing = name == PLAYING;  // (its folder is this shelf's alone: what it holds is known)
    for (const auto& [path, data] : f.all) {
      const uint32_t hash = files::hashOf(data.data(), data.size());
      const auto was = kept.find(path);
      if (playing && was != kept.end() && was->second == hash) continue;
      if (path == "song.json" || !same(at(name, path), data)) {
        if (playing) kept.erase(path);
        if (!disk.write(at(name, path), data)) return err = "the card is full or failed while writing", false;
      }
      if (playing) kept[path] = hash;
    }
    for (const char* in : {"clips", "instruments", "processors"}) {
      std::vector<files::Entry> old;
      disk.list(at(name, in), old);
      for (const auto& e : old) {
        const std::string path = std::string(in) + "/" + e.name;
        bool keep = e.folder;
        for (const auto& one : f.all) keep = keep || one.first == path;
        if (!keep) disk.erase(at(name, path));
        if (!keep && playing) kept.erase(path);
      }
    }
    return true;
  }

private:
  files::Disk& disk;
  const char* dir;
  std::map<std::string, uint32_t> kept;  // what the one playing's folder holds: each file's hash, by its path

  std::string at(const std::string& name, const std::string& path) const { return std::string(dir) + "/" + name + "/" + path; }
  bool slurp(const std::string& path, std::string& text) {
    uint32_t n = 0;
    files::Bytes b;
    if (!disk.there() || !disk.size(path, n) || !disk.read(path, b)) return false;
    text.assign(b.begin(), b.end());
    return true;
  }
  bool same(const std::string& path, const files::Bytes& data) {
    uint32_t n = 0;
    files::Bytes b;
    return disk.size(path, n) && n == data.size() && disk.read(path, b) && b == data;
  }
};

}  // namespace brain
}  // namespace mc
