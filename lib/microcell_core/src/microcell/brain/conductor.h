#pragma once
// What a song (song.h) plays at each bar line: which scene, how far each of its clips is from its top, which controls to
// set, and what comes next, by yggi/music-commons contracts/song, version 1 (test/test_song runs its vectors). It holds
// no clip and makes no sound: whoever plays asks it at every bar line. It allocates in begin() alone, so bar() may run
// where the clock ticks. The song outlives it. Pure.
#include <cstdint>
#include <vector>

#include "song.h"

namespace mc {
namespace brain {

class Conductor {
public:
  enum class Bar : uint8_t { GoesOn, Starts, Ends };  // the scene goes on, one starts (the same again too), the song is over

  // The song's first bar line, its tick 0: the first scene starts, or that of another entry.
  void begin(const Song& s, uint16_t entry = 0) {
    song = &s;
    entryNow = entry < s.order.size() ? entry : 0;
    timeNow = barsNow = 0;
    lap = 1;
    tick = 0;
    goTo = NONE;
    held = false;
    isReady = true;
    over = false;
    from = nullptr;
    ats.assign(s.parts, 0);
    played.assign(s.parts, 0);
    start();
  }

  // The next bar line. After Ends, nothing more until begin().
  Bar bar() {
    if (!song || over) return Bar::Ends;
    const uint16_t ticks = song->barTicks();
    tick += ticks;
    for (const SongPlay& p : scene().play) {
      ats[p.part] += ticks;
      played[p.part] += ticks;
    }
    ++barsNow;
    from = &scene();
    if (goTo == NONE && barsNow < scene().bars) return Bar::GoesOn;
    const Place to = next();
    if (to.entry == NONE) return over = true, Bar::Ends;
    if (!isReady && song->order[to.entry].scene != song->order[entryNow].scene) return Bar::GoesOn;
    entryNow = to.entry;
    timeNow = to.time;
    lap = to.lap;
    goTo = NONE;
    start();
    return Bar::Starts;
  }

  // The song has more parts than it began with (a clip was put on a track of a scene).
  void grew() {
    ats.resize(song->parts, 0);
    played.resize(song->parts, 0);
  }

  // What a player does, heard at the next bar line.
  void go(uint16_t entry) {
    if (song && entry < song->order.size()) goTo = entry;
  }
  void hold(bool on) { held = on; }
  // Whether the scene next() names is made ready: false puts it off by the bar.
  void ready(bool on) { isReady = on; }

  const SongScene& scene() const { return song->scenes[song->order[entryNow].scene]; }
  uint16_t entry() const { return entryNow; }
  uint8_t time() const { return static_cast<uint8_t>(timeNow); }
  uint16_t barOfScene() const { return barsNow; }  // from 0; past its bars where the next is waited for
  bool holding() const { return held; }
  bool ended() const { return over; }
  // How far a clip playing now is from its top at this bar line, in ticks, not yet brought round at its length.
  uint32_t at(const SongPlay& p) const { return ats[p.part]; }

  static constexpr uint16_t NONE = 0xFFFF;
  struct Place {
    uint16_t entry, time;
    uint32_t lap;
  };
  // What the next start is, as things stand: its entry NONE where the song ends. The scene to make ready.
  Place next() const {
    if (goTo != NONE) return {goTo, 0, lap};
    if (held) return {entryNow, timeNow, lap};
    if (timeNow + 1 < song->order[entryNow].times) return {entryNow, static_cast<uint16_t>(timeNow + 1), lap};
    if (entryNow + 1u < song->order.size()) return {static_cast<uint16_t>(entryNow + 1), 0, lap};
    if (song->laps && lap >= song->laps) return {NONE, 0, lap};
    return {0, 0, lap + 1};
  }

  // The controls that differ from what the scene before had, right after a start: each(index in Song::controls, value).
  template <typename Each>
  void changes(Each each) const { changes(*song, from, scene(), each); }
  // The same between any two scenes; `from` null: the song's own controls.
  template <typename Each>
  static void changes(const Song& s, const SongScene* from, const SongScene& to, Each each) {
    for (const auto& c : to.set)
      if (c.second != value(s, from, c.first)) each(c.first, c.second);
    if (!from) return;
    for (const auto& c : from->set)
      if (!sets(to, c.first) && c.second != s.controls[c.first].second) each(c.first, s.controls[c.first].second);
  }

private:
  const Song* song = nullptr;
  const SongScene* from = nullptr;  // the scene the last bar line came from
  uint16_t entryNow = 0, timeNow = 0, barsNow = 0, goTo = NONE;
  uint32_t lap = 1, tick = 0;
  bool held = false, isReady = true, over = false;
  std::vector<uint32_t> ats, played;  // by part: from its clip's top; how long it has played

  void start() {
    barsNow = 0;
    for (const SongPlay& p : scene().play) {
      const Restart r = song->clips[p.clip].restart;
      ats[p.part] = r == Restart::Resume ? played[p.part] : r == Restart::Free ? tick : 0;
    }
  }
  static bool sets(const SongScene& s, uint16_t control) {
    for (const auto& c : s.set)
      if (c.first == control) return true;
    return false;
  }
  static float value(const Song& s, const SongScene* scene, uint16_t control) {
    if (scene)
      for (const auto& c : scene->set)
        if (c.first == control) return c.second;
    return s.controls[control].second;
  }
};

}  // namespace brain
}  // namespace mc
