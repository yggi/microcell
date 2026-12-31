#pragma once
// A song: clips put together as scenes, the scenes in an order, as one folder on the card
// (/songs/<name>/song.json, clips/<clip>.json, instruments/<name>.celb, processors/<name>.celb). Its shape, what is wrong with one and what
// plays are yggi/music-commons contracts/song, version 1, whose vectors test/test_song holds this to; conductor.h plays
// it. Read whole into indexes here, so that the conductor looks nothing up by name while it plays. Pure.
//
//   {"format":"microcell-song","version":1,"name":"Night drive","beats":4,"laps":1,
//    "controls":{"clock.bpm":120,"t1.cutoff":100},"instruments":{"t1":"bass"},
//    "clips":{"bass-a":{"kind":"steps"},"lead":{"kind":"notes","restart":"resume"}},
//    "scenes":{"intro":{"bars":4,"play":{"t1":"bass-a"},"set":{"t1.cutoff":40}}},
//    "order":["intro",["verse",2]]}
#include <cstdint>
#include <initializer_list>
#include <string>
#include <utility>
#include <vector>

#include <microcell/ui/json.h>
#include "set.h"

namespace mc {
namespace brain {

static constexpr int SONG_FORMAT_VERSION = 1, NOTES_FORMAT_VERSION = 1;
static constexpr uint8_t SONG_TICKS_PER_BEAT = 24;
static constexpr uint8_t SONG_STEP_TICKS[] = {24, 12, 6, 3, 8, 4};  // a steps clip's step, by its pattern's rate
static constexpr uint16_t SONG_NOTES_LONGEST = 12288;               // ticks: 128 bars of four

enum class Restart : uint8_t { Restart, Resume, Free, COUNT };
static constexpr const char* RESTARTS[] = {"restart", "resume", "free"};

struct SongClip {
  std::string id, kind;
  Restart restart = Restart::Restart;
};
// A clip on a track. `part` is the same wherever the same clip is on the same track: whose time `resume` keeps.
struct SongPlay {
  uint8_t track = 0;  // of Song::tracks
  uint16_t clip = 0, part = 0;
};
struct SongScene {
  std::string id;
  uint8_t bars = 1;
  std::vector<SongPlay> play;
  std::vector<std::pair<uint16_t, float>> set;  // a control of Song::controls, and its value here
};
struct SongEntry {
  uint16_t scene = 0;
  uint8_t times = 1;
};
struct Song {
  std::string name;
  uint8_t beats = 4;
  uint8_t laps = 0;  // 0: round and round
  std::vector<std::pair<std::string, float>> controls;
  std::vector<std::pair<std::string, std::string>> instruments;  // by track name
  std::vector<std::pair<std::string, std::vector<std::string>>> processors;  // likewise: what its notes pass, "" a link its controls say
  std::vector<SongClip> clips;
  std::vector<std::string> tracks;  // those a scene plays, as the device calls them
  std::vector<SongScene> scenes;
  std::vector<SongEntry> order;
  uint16_t parts = 0;
  // Beside the contract, for a brain alone: when it was saved, by what, and a touch surface's motion going round.
  std::string saved, device, firmware;
  SetMotion motion;

  uint16_t barTicks() const { return static_cast<uint16_t>(beats * SONG_TICKS_PER_BEAT); }
};

namespace songdetail {
using Json = mc::ui::json::Value;

inline bool within(const Json& v, long lo, long hi) {
  return v.isNumber() && v.n >= static_cast<double>(lo) && v.n <= static_cast<double>(hi) && v.n == static_cast<double>(static_cast<long>(v.n));
}
inline bool has(const Json& in, const std::string& key) {
  for (const auto& m : in.members)
    if (m.first == key) return true;
  return false;
}
inline bool isName(const std::string& id) {
  if (id.empty() || id.size() > 24 || id[0] < 'a' || id[0] > 'z') return false;
  for (char ch : id)
    if (!((ch >= 'a' && ch <= 'z') || (ch >= '0' && ch <= '9') || ch == '-')) return false;
  return true;
}
// Its index, added where it is not there yet.
inline uint16_t indexOf(std::vector<std::string>& all, const std::string& one) {
  for (size_t i = 0; i < all.size(); ++i)
    if (all[i] == one) return static_cast<uint16_t>(i);
  all.push_back(one);
  return static_cast<uint16_t>(all.size() - 1);
}
template <typename T, typename Name>
uint16_t find(const std::vector<T>& all, const std::string& one, Name name) {
  uint16_t i = 0;
  while (i < all.size() && name(all[i]) != one) ++i;
  return i;
}
inline bool known(const std::string& kind, std::initializer_list<const char*> kinds) {
  for (const char* k : kinds)
    if (kind == k) return true;
  return false;
}
inline std::string number(const Json& v) {
  std::string out;
  setdetail::num(out, static_cast<float>(v.num(0)));
  return out;
}
constexpr const char* NAMED = ": a name is a letter, then a-z, 0-9 and -, at most 24";
}  // namespace songdetail

// The kinds of clip a brain plays: a song with another is refused.
inline std::vector<std::string> songProblems(const mc::ui::json::Value& v, std::initializer_list<const char*> kinds = {"steps", "notes"}) {
  using namespace songdetail;
  if (!v.isObject() || v["format"].str() != "microcell-song") return {"not a song"};
  if (!within(v["version"], 1, SONG_FORMAT_VERSION)) return {"a song of version " + number(v["version"]) + ", read here to " + std::to_string(SONG_FORMAT_VERSION)};
  std::vector<std::string> out;
  if (has(v, "beats") && !within(v["beats"], 1, 16)) out.push_back("beats is 1 to 16");
  if (has(v, "laps") && !within(v["laps"], 1, 99)) out.push_back("laps is 1 to 99, or left out");
  for (const auto& [id, clip] : v["clips"].members) {
    const std::string who = "clip " + id;
    if (!isName(id)) out.push_back(who + NAMED);
    if (!known(clip["kind"].str(), kinds)) out.push_back(who + ": no kind " + clip["kind"].str() + " here");
    if (has(clip, "restart") && !known(clip["restart"].str(), {RESTARTS[0], RESTARTS[1], RESTARTS[2]}))
      out.push_back(who + ": restart is restart, resume or free");
  }
  for (const auto& [id, scene] : v["scenes"].members) {
    const std::string who = "scene " + id;
    if (!isName(id)) out.push_back(who + NAMED);
    if (!within(scene["bars"], 1, 128)) out.push_back(who + ": bars is 1 to 128");
    for (const auto& [track, clip] : scene["play"].members)
      if (!has(v["clips"], clip.str())) out.push_back(who + ": no clip " + clip.str() + " for " + track);
    for (const auto& [control, value] : scene["set"].members)
      if (!has(v["controls"], control)) out.push_back(who + ": controls gives no " + control + " to go back to");
  }
  const auto& order = v["order"].items;
  if (order.empty() || order.size() > 256) out.push_back("order is 1 to 256 entries");
  for (size_t i = 0; i < order.size(); ++i) {
    const std::string who = "order " + std::to_string(i + 1);
    const bool repeated = order[i].isArray();
    const std::string& scene = repeated ? order[i][size_t(0)].str() : order[i].str();
    if (!has(v["scenes"], scene)) out.push_back(who + ": no scene " + scene);
    if (repeated && !within(order[i][size_t(1)], 1, 99)) out.push_back(who + ": a scene is played 1 to 99 times");
  }
  return out;
}

// A song from its song.json; false with the first thing wrong with it in `err`.
inline bool readSong(const std::string& text, Song& s, std::string& err, std::initializer_list<const char*> kinds = {"steps", "notes"}) {
  using namespace songdetail;
  Json v;
  mc::ui::json::Reader r;
  if (!r.parse(text, v)) return err = r.error, false;
  const auto problems = songProblems(v, kinds);
  if (!problems.empty()) return err = problems[0], false;
  s = Song{};
  s.name = v["name"].str();
  s.saved = v["saved"].str();
  s.device = v["device"].str();
  s.firmware = v["firmware"].str();
  setdetail::readMotion(v["motion"], s.motion);
  s.beats = static_cast<uint8_t>(v["beats"].num(4));
  s.laps = static_cast<uint8_t>(v["laps"].num(0));
  for (const auto& [id, value] : v["controls"].members) s.controls.emplace_back(id, static_cast<float>(value.num()));
  for (const auto& [track, name] : v["instruments"].members) s.instruments.emplace_back(track, name.str());
  for (const auto& [track, links] : v["processors"].members) {
    std::vector<std::string> names;
    for (const auto& one : links.items) names.push_back(one.str());  // (null: "")
    if (!names.empty()) s.processors.emplace_back(track, std::move(names));
  }
  for (const auto& [id, clip] : v["clips"].members) {
    SongClip c;
    c.id = id;
    c.kind = clip["kind"].str();
    for (uint8_t k = 0; k < static_cast<uint8_t>(Restart::COUNT); ++k)
      if (clip["restart"].str() == RESTARTS[k]) c.restart = static_cast<Restart>(k);
    s.clips.push_back(c);
  }
  std::vector<std::string> parts;
  for (const auto& [id, scene] : v["scenes"].members) {
    SongScene one;
    one.id = id;
    one.bars = static_cast<uint8_t>(scene["bars"].n);
    for (const auto& [track, clip] : scene["play"].members) {
      SongPlay p;
      p.track = static_cast<uint8_t>(indexOf(s.tracks, track));
      p.clip = find(s.clips, clip.str(), [](const SongClip& c) { return c.id; });
      p.part = indexOf(parts, track + " " + clip.str());
      one.play.push_back(p);
    }
    for (const auto& [control, value] : scene["set"].members)
      one.set.emplace_back(find(s.controls, control, [](const auto& c) { return c.first; }), static_cast<float>(value.num()));
    s.scenes.push_back(one);
  }
  s.parts = static_cast<uint16_t>(parts.size());
  for (const auto& e : v["order"].items) {
    SongEntry entry;
    entry.scene = find(s.scenes, e.isArray() ? e[size_t(0)].str() : e.str(), [](const SongScene& c) { return c.id; });
    entry.times = static_cast<uint8_t>(e.isArray() ? e[size_t(1)].n : 1);
    s.order.push_back(entry);
  }
  return true;
}

// A track's number from its name in a song played on a brain, "t1" to "t8"; -1 none.
inline int trackOfName(const std::string& name) { return name.size() == 2 && name[0] == 't' && name[1] >= '1' && name[1] <= '0' + SET_TRACKS ? name[1] - '1' : -1; }
// Whether a brain can play it: each of its tracks is one of the eight.
inline bool songFits(const Song& s, std::string& why) {
  for (const auto& t : s.tracks)
    if (trackOfName(t) < 0) return why = "no track " + t + " here", false;
  return true;
}

// The song as its song.json holds it: what is the contract's default is left out.
inline std::string writeSong(const Song& s) {
  using namespace setdetail;
  std::string out = "{\"format\":\"microcell-song\",\"version\":";
  out += std::to_string(SONG_FORMAT_VERSION);
  out += ",\"name\":";
  esc(out, s.name);
  for (const auto& [key, value] : {std::pair<const char*, const std::string&>{",\"saved\":", s.saved}, {",\"device\":", s.device}, {",\"firmware\":", s.firmware}})
    if (!value.empty()) out += key, esc(out, value);
  field(out, "beats", s.beats);
  if (s.laps) field(out, "laps", s.laps);
  writeMotion(out, s.motion);
  // one object, a member to each of `all`, `each` writing its key and value
  auto object = [&out](const char* key, const auto& all, auto each) {
    if (all.empty()) return;
    out += key;
    out += '{';
    for (size_t i = 0; i < all.size(); ++i) {
      if (i) out += ',';
      each(all[i]);
    }
    out += '}';
  };
  object(",\n\"controls\":", s.controls, [&](const auto& c) { esc(out, c.first), out += ':', num(out, c.second); });
  object(",\n\"instruments\":", s.instruments, [&](const auto& i) { esc(out, i.first), out += ':', esc(out, i.second); });
  object(",\n\"processors\":", s.processors, [&](const auto& p) {
    esc(out, p.first);
    for (size_t k = 0; k < p.second.size(); ++k) {
      out += k ? "," : ":[";
      if (p.second[k].empty()) out += "null";
      else esc(out, p.second[k]);
    }
    out += ']';
  });
  object(",\n\"clips\":", s.clips, [&](const SongClip& c) {
    esc(out, c.id);
    out += ":{\"kind\":";
    esc(out, c.kind);
    if (c.restart != Restart::Restart) out += ",\"restart\":", esc(out, RESTARTS[static_cast<uint8_t>(c.restart)]);
    out += '}';
  });
  object(",\n\"scenes\":", s.scenes, [&](const SongScene& c) {
    out += '\n';
    esc(out, c.id);
    out += ":{\"bars\":";
    out += std::to_string(c.bars);
    object(",\"play\":", c.play, [&](const SongPlay& p) { esc(out, s.tracks[p.track]), out += ':', esc(out, s.clips[p.clip].id); });
    object(",\"set\":", c.set, [&](const auto& v) { esc(out, s.controls[v.first].first), out += ':', num(out, v.second); });
    out += '}';
  });
  out += ",\n\"order\":[";
  for (size_t i = 0; i < s.order.size(); ++i) {
    const SongEntry& e = s.order[i];
    if (i) out += ',';
    if (e.times > 1) out += '[';
    esc(out, s.scenes[e.scene].id);
    if (e.times > 1) out += ',', out += std::to_string(e.times), out += ']';
  }
  out += "]}\n";
  return out;
}

// A clip of any notes at any time, in ticks (a decimal where a note is off them), in the order they start.
//   {"format":"microcell-notes","version":1,"name":"Tune","length":96,"notes":[[0,12,60,100],[24.5,6,67,80]]}
struct SongNote {
  float at = 0, lasts = 0;
  uint8_t key = 60, velocity = 100;
};
struct NotesClip {
  std::string name;
  uint16_t length = 0;
  std::vector<SongNote> notes;
};

inline std::vector<std::string> notesProblems(const mc::ui::json::Value& v) {
  using namespace songdetail;
  if (!v.isObject() || v["format"].str() != "microcell-notes") return {"not a notes clip"};
  if (!within(v["version"], 1, NOTES_FORMAT_VERSION)) return {"a notes clip of version " + number(v["version"]) + ", read here to " + std::to_string(NOTES_FORMAT_VERSION)};
  std::vector<std::string> out;
  if (!within(v["length"], 1, SONG_NOTES_LONGEST)) out.push_back("length is 1 to 12288 ticks");
  double before = 0;
  const auto& notes = v["notes"].items;
  for (size_t i = 0; i < notes.size(); ++i) {
    const std::string who = "note " + std::to_string(i + 1);
    const double at = notes[i][size_t(0)].num(-1);
    if (at < 0 || at >= v["length"].num()) out.push_back(who + ": it starts outside the clip");
    else if (at < before) out.push_back(who + ": it starts before the one before it");
    else before = at;
    if (!(notes[i][size_t(1)].num() > 0)) out.push_back(who + ": it lasts no time");
    if (!within(notes[i][size_t(2)], 0, 127) || !within(notes[i][size_t(3)], 1, 127)) out.push_back(who + ": a key is 0 to 127, a velocity 1 to 127");
  }
  return out;
}

inline bool readNotes(const std::string& text, NotesClip& c, std::string& err) {
  mc::ui::json::Value v;
  mc::ui::json::Reader r;
  if (!r.parse(text, v)) return err = r.error, false;
  const auto problems = notesProblems(v);
  if (!problems.empty()) return err = problems[0], false;
  c = NotesClip{};
  c.name = v["name"].str();
  c.length = static_cast<uint16_t>(v["length"].n);
  c.notes.reserve(v["notes"].size());
  for (const auto& n : v["notes"].items)
    c.notes.push_back({static_cast<float>(n[size_t(0)].n), static_cast<float>(n[size_t(1)].n), static_cast<uint8_t>(n[size_t(2)].n), static_cast<uint8_t>(n[size_t(3)].n)});
  return true;
}

inline std::string writeNotes(const NotesClip& c) {
  using namespace setdetail;
  std::string out = "{\"format\":\"microcell-notes\",\"version\":";
  out += std::to_string(NOTES_FORMAT_VERSION);
  out += ",\"name\":";
  esc(out, c.name);
  field(out, "length", c.length);
  out += ",\n\"notes\":[";
  for (size_t i = 0; i < c.notes.size(); ++i) {
    const SongNote& n = c.notes[i];
    char b[48];
    std::snprintf(b, sizeof(b), "%s[%.7g,%.7g,%u,%u]", i ? "," : "", static_cast<double>(n.at), static_cast<double>(n.lasts), n.key, n.velocity);
    out += b;
  }
  out += "]}\n";
  return out;
}

}  // namespace brain
}  // namespace mc
