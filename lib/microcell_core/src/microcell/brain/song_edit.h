#pragma once
// A song (song.h, song_clips.h) changed as one is made on a brain: scenes made, taken away, named and cut in two, their
// order built. Each keeps the place a conductor is at (`Spot`) on what it was at. The song stays one the family's contract
// takes. Pure; song_player.h does these to the song that plays.
#include <algorithm>
#include <cstdint>
#include <initializer_list>
#include <string>
#include <utility>
#include <vector>

#include "conductor.h"
#include "song_clips.h"

namespace mc {
namespace brain {
namespace songedit {

static constexpr size_t SCENES_MOST = 64, ORDER_MOST = 256;
static constexpr uint8_t BARS_MOST = 128, TIMES_MOST = 99;
using Spot = Conductor::Spot;
static constexpr uint16_t NONE = Conductor::NONE;

// A name none of `all` has: "bass-2" beside "bass" or "bass-1", the number the first free from `from` on.
template <typename T>
std::string freeName(const std::vector<T>& all, std::string stem, int from = 1) {
  const auto dash = stem.find_last_of('-');
  if (dash != std::string::npos && dash > 0 && dash + 1 < stem.size() && stem.find_first_not_of("0123456789", dash + 1) == std::string::npos) stem.resize(dash);
  if (stem.size() > 20) stem.resize(20);
  for (int n = from;; ++n) {
    const std::string id = stem + "-" + std::to_string(n);
    if (std::none_of(all.begin(), all.end(), [&](const T& one) { return one.id == id; })) return id;
  }
}
// What was typed as a name the contract takes: "Chorus 2!" is "chorus-2"; "" where nothing of it is left.
inline std::string nameFrom(const std::string& typed) {
  std::string out;
  for (char c : typed) {
    if (c >= 'A' && c <= 'Z') c = static_cast<char>(c - 'A' + 'a');
    const bool letter = c >= 'a' && c <= 'z', digit = c >= '0' && c <= '9';
    if (letter || (digit && !out.empty())) out += c;
    else if (!digit && !out.empty() && out.back() != '-') out += '-';
    if (out.size() == 24) break;
  }
  while (!out.empty() && out.back() == '-') out.pop_back();
  return out;
}
// A scene by what was typed; false where that is no name, or another's.
inline bool rename(Song& s, uint16_t scene, const std::string& typed) {
  const std::string id = nameFrom(typed);
  if (id.empty() || scene >= s.scenes.size()) return false;
  for (size_t i = 0; i < s.scenes.size(); ++i)
    if (i != scene && s.scenes[i].id == id) return false;
  s.scenes[scene].id = id;
  return true;
}

// Each place a spot names, given another by `to`
template <typename To>
void each(Spot& spot, To to) {
  for (uint16_t* e : {&spot.entry, &spot.goTo, &spot.onward})
    if (*e != NONE) *e = to(*e);
}

// A scene as another is, without the tracks of `off` (a bit each, by `trackAt`): its number, NONE where no more go in.
inline uint16_t copyScene(Song& s, uint16_t of, uint8_t off, const std::vector<int8_t>& trackAt) {
  if (s.scenes.size() >= SCENES_MOST) return NONE;
  SongScene one = s.scenes[of];
  one.id = freeName(s.scenes, "scene");
  one.play.erase(std::remove_if(one.play.begin(), one.play.end(), [&](const SongPlay& p) { return trackAt[p.track] >= 0 && (off >> trackAt[p.track] & 1); }), one.play.end());
  s.scenes.push_back(std::move(one));
  return static_cast<uint16_t>(s.scenes.size() - 1);
}

// A song of one scene with nothing on any track, four bars long.
inline SongData empty() {
  SongData d;
  d.song.scenes.push_back({"scene-1", 4, {}, {}});
  d.song.order.push_back({0, 1});
  return d;
}
// The controls an empty song sets: nothing muted, every track as long as new; `asNew` every other too, but for what goes
// with the gear: where a track goes and how it takes the keys, the mixer, and a cells instrument's knobs, its program's.
inline std::vector<std::pair<std::string, float>> fresh(const mc::ControlTable& table, bool asNew) {
  std::vector<std::pair<std::string, float>> out;
  for (uint16_t i = 0; i < table.size(); ++i) {
    const mc::Control& c = table.at(i);
    const std::string id = c.id;
    if (!inSet(c) || id.compare(0, 3, "l6.") == 0) continue;
    const bool track = trackOfName(id.substr(0, 2)) >= 0 && id.size() > 3 && id[2] == '.';
    const std::string what = track ? id.substr(3) : "";
    const auto is = [&](std::initializer_list<const char*> any) { return std::any_of(any.begin(), any.end(), [&](const char* one) { return what == one; }); };
    if (track && (is({"route", "channel", "transpose_follow", "scale_lock"}) || (what.size() == 2 && what[0] == 'k'))) continue;
    if (asNew || is({"mute", "solo", "length", "rate"})) out.emplace_back(id, c.def);
  }
  return out;
}
// One scene of a song by itself: a song of that one, with the clips it plays and the controls as it has them.
inline SongData alone(SongData&& d, uint16_t scene) {
  SongData out;
  Song& s = out.song;
  s = d.song;
  s.laps = 0, s.parts = 0, s.motion = SetMotion{};
  s.clips.clear(), s.tracks.clear();
  s.scenes.assign(1, d.song.scenes[scene]);
  s.order.assign(1, {0, 1});
  SongScene& one = s.scenes[0];
  for (const auto& [control, value] : one.set) s.controls[control].second = value;
  one.set.clear();
  std::vector<uint16_t> now(d.clips.size(), NONE);
  for (SongPlay& p : one.play) {
    if (now[p.clip] == NONE) {
      now[p.clip] = static_cast<uint16_t>(s.clips.size());
      s.clips.push_back(d.song.clips[p.clip]);
      out.clips.push_back(std::move(d.clips[p.clip]));
    }
    p.track = static_cast<uint8_t>(songdetail::indexOf(s.tracks, d.song.tracks[p.track]));
    p.clip = now[p.clip];
    p.part = s.parts++;
  }
  return out;
}

inline bool append(Song& s, uint16_t scene) {
  if (s.order.size() >= ORDER_MOST) return false;
  s.order.push_back({scene, 1});
  return true;
}
inline bool move(Song& s, uint16_t from, uint16_t to, Spot& spot) {
  if (from >= s.order.size() || to >= s.order.size() || from == to) return false;
  const SongEntry one = s.order[from];
  s.order.erase(s.order.begin() + from);
  s.order.insert(s.order.begin() + to, one);
  each(spot, [&](uint16_t e) -> uint16_t {
    if (Conductor::isAside(e)) return e;
    if (e == from) return to;
    if (from < e && e <= to) return static_cast<uint16_t>(e - 1);
    if (to <= e && e < from) return static_cast<uint16_t>(e + 1);
    return e;
  });
  return true;
}
// An entry out of the order; never the last one left. Where the song is in it, its scene is played to its end by itself.
inline bool takeOut(Song& s, uint16_t entry, Spot& spot) {
  if (entry >= s.order.size() || s.order.size() < 2) return false;
  const uint16_t scene = s.order[entry].scene;
  s.order.erase(s.order.begin() + entry);
  const uint16_t after = entry < s.order.size() ? entry : uint16_t(0);
  if (spot.goTo == entry) spot.goTo = NONE;
  if (spot.onward == entry) spot.onward = after;
  else if (!Conductor::isAside(spot.onward) && spot.onward != NONE && spot.onward > entry) --spot.onward;
  if (spot.entry == entry) spot.entry = Conductor::aside(scene), spot.time = 0, spot.onward = after;
  else if (!Conductor::isAside(spot.entry) && spot.entry > entry) --spot.entry;
  if (spot.goTo != NONE && !Conductor::isAside(spot.goTo) && spot.goTo > entry) --spot.goTo;
  return true;
}
// A scene out of the order everywhere, an order left empty given the first other scene; where the song is in it, it is
// played to its end by itself. False for the only scene there is.
inline bool takeOutAll(Song& s, uint16_t scene, Spot& spot) {
  if (scene >= s.scenes.size() || s.scenes.size() < 2) return false;
  if (std::none_of(s.order.begin(), s.order.end(), [&](const SongEntry& e) { return e.scene != scene; })) {
    if (s.order.size() >= ORDER_MOST) s.order.pop_back();
    s.order.push_back({static_cast<uint16_t>(scene ? 0 : 1), 1});
  }
  for (uint16_t e = static_cast<uint16_t>(s.order.size()); e-- > 0;)
    if (s.order[e].scene == scene) takeOut(s, e, spot);
  if (spot.goTo == Conductor::aside(scene)) spot.goTo = NONE;
  if (spot.entry == Conductor::aside(scene) && spot.onward == NONE) spot.onward = 0;
  return true;
}
// A scene the order no longer has and the song is not in, gone.
inline void erase(Song& s, uint16_t scene, Spot& spot) {
  s.scenes.erase(s.scenes.begin() + scene);
  for (auto& e : s.order)
    if (e.scene > scene) --e.scene;
  each(spot, [&](uint16_t e) -> uint16_t { return Conductor::isAside(e) && (e & ~Conductor::ASIDE) > scene ? static_cast<uint16_t>(e - 1) : e; });
}

// A clip begun `by` ticks in, for `bars`: its steps and lanes turned round, its notes moved, the end past them left out.
inline ClipData turned(const ClipData& c, uint32_t by, uint32_t bars) {
  ClipData out;
  if (c.grid) {
    out.grid = std::make_unique<Grid>(*c.grid);
    const uint8_t len = std::max<uint8_t>(1, c.grid->length), at = static_cast<uint8_t>(by / SONG_STEP_TICKS[c.grid->rate % 6] % len);
    for (uint8_t i = 0; i < len; ++i) out.grid->steps[i] = c.grid->steps[(i + at) % len], out.grid->steps[i].index = i;
    for (auto& l : out.grid->lanes) {
      const uint8_t n = l.len(), on = static_cast<uint8_t>(by / l.rateTicks() % n);
      if (!l.used || !on) continue;
      l.rotation = static_cast<uint8_t>((l.rotation % n + n - on) % n);
      const uint32_t flips = l.flips & mc::seq::stepsMask(n);
      l.flips = (flips >> on | flips << (n - on)) & mc::seq::stepsMask(n);
    }
    return out;
  }
  const uint32_t len = c.notes.length, at = by % len;
  out.notes.length = static_cast<uint16_t>(std::min(len, bars));
  for (SongNote n : c.notes.notes) {
    n.at -= static_cast<float>(at);
    if (n.at < 0) n.at += static_cast<float>(len);
    if (n.at < static_cast<float>(out.notes.length)) out.notes.notes.push_back(n);
  }
  std::stable_sort(out.notes.notes.begin(), out.notes.notes.end(), [](const SongNote& a, const SongNote& b) { return a.at < b.at; });
  return out;
}
// Whether a clip begun `by` ticks in is another than from its top.
inline bool turns(const ClipData& c, uint32_t by) {
  if (!c.grid) return by % c.notes.length != 0;
  if (by % (static_cast<uint32_t>(std::max<uint8_t>(1, c.grid->length)) * SONG_STEP_TICKS[c.grid->rate % 6])) return true;
  for (const auto& l : c.grid->lanes)
    if (l.used && by / l.rateTicks() % l.len()) return true;
  return false;
}

// A scene cut in two before bar `bars` (from 0): the second half a scene of its own, right after the first wherever the
// order has it, so the song sounds as it did. A clip that starts with its scene and is not at its top there is one of its
// own in the second half. `clipFor(play)` gives the clip and part for one of those. The new scene's number, or NONE.
template <typename ClipFor>
uint16_t cut(SongData& d, uint16_t scene, uint8_t bars, Spot& spot, ClipFor clipFor) {
  Song& s = d.song;
  size_t more = 0;
  for (const auto& e : s.order) more += e.scene == scene ? 2 * e.times - 1u : 0u;
  if (!bars || bars >= s.scenes[scene].bars || s.scenes.size() >= SCENES_MOST || s.order.size() + more > ORDER_MOST) return NONE;
  SongScene second = s.scenes[scene];
  second.id = freeName(s.scenes, second.id, 2);
  second.bars = static_cast<uint8_t>(second.bars - bars);
  const uint32_t by = static_cast<uint32_t>(bars) * s.barTicks();
  for (SongPlay& p : second.play)
    if (s.clips[p.clip].restart == Restart::Restart && turns(d.clips[p.clip], by)) p = clipFor(p, turned(d.clips[p.clip], by, static_cast<uint32_t>(second.bars) * s.barTicks()));
  s.scenes[scene].bars = bars;
  s.scenes.push_back(std::move(second));
  const auto made = static_cast<uint16_t>(s.scenes.size() - 1);
  std::vector<SongEntry> order;
  std::vector<uint16_t> at;
  for (const auto& e : s.order) {
    at.push_back(static_cast<uint16_t>(order.size()));
    if (e.scene != scene) {
      order.push_back(e);
      continue;
    }
    for (uint8_t n = 0; n < e.times; ++n) order.push_back({scene, 1}), order.push_back({made, 1});
  }
  const bool repeats = !Conductor::isAside(spot.entry) && s.order[spot.entry].scene == scene;
  each(spot, [&](uint16_t e) { return Conductor::isAside(e) ? e : at[e]; });
  if (repeats) spot.entry = static_cast<uint16_t>(spot.entry + 2 * spot.time), spot.time = 0;
  s.order = std::move(order);
  return made;
}

}  // namespace songedit
}  // namespace brain
}  // namespace mc
