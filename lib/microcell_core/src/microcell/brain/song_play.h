#pragma once
// A song (song.h) as one whole play (../cells/play.h), for a device that has a player of those and no brain: its order
// played through once, its steps and lanes as the notes they give, on cells' instruments. conductor.h says what plays
// at each bar line, as on a brain; tools/brain_song holds the notes to those a brain plays.
//
//   A track plays where the song names an instrument of cells for it and the device has one of that name. Left out, and
// named in `left`: tracks on other sounds, those past the parts the device plays at once (the ones with the fewest
// notes), chains of processors, and what a scene sets but mute, solo, swing and chance. A chance is rolled once, so it
// falls the same each time round. A song that comes round, whose clips that run on are not at their tops by then, is
// played through as often as it takes, LAPS at most; past that they start again with it. Pure.
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <memory>
#include <string>
#include <utility>
#include <vector>

#include "../cells/instrument.h"
#include "../cells/play.h"
#include "../gear/gm.h"
#include "../seq/euclid.h"
#include "conductor.h"
#include "song_clips.h"

namespace mc::brain::songplay {

using Bytes = std::vector<uint8_t>;

static constexpr uint32_t FINE = 20;                 // parts of a clock's tick a note starts on: 480 a beat
static constexpr uint32_t LAPS = 16, MOST_BARS = 2048;
static constexpr size_t MOST_NOTES = 12000;          // some 60 KB

struct Made {
  Bytes play;                     // what cells/play.h reads
  std::vector<std::string> left;  // what of the song isn't in it, a line each
};

namespace detail {

struct Note {
  uint32_t at, lasts;  // in parts of a tick
  uint8_t key, velocity;
};

inline float valueOf(const Song& s, const SongScene* scene, const std::string& id, float rest) {
  for (uint16_t i = 0; i < s.controls.size(); ++i) {
    if (s.controls[i].first != id) continue;
    if (scene)
      for (const auto& c : scene->set)
        if (c.first == i) return c.second;
    return s.controls[i].second;
  }
  return rest;
}

// One track of the song, its notes written as it goes
class Track {
public:
  std::string name;       // "t1"
  int number = 0;         // from 0
  std::vector<Note> notes;

  // What its controls are in this scene
  void scene(const Song& s, const SongScene& in) {
    const auto of = [&](const char* what, float rest) { return valueOf(s, &in, name + what, rest); };
    muted = of(".mute", 0) >= 0.5f, solo = of(".solo", 0) >= 0.5f;
    bias = static_cast<int>(of(".prob_bias", 0));
    swing = static_cast<uint8_t>(std::min(75.0f, std::max({50.0f, of(".swing", 50), valueOf(s, &in, "clock.swing", 50)})));
  }
  // The scene starts here, its clip `in` ticks from its top: as SongPlayer::enter()
  void enter(const SongData& d, const SongPlay* p, uint32_t tick, uint32_t in) {
    const int to = p ? p->clip : -1;
    const bool other = to != clip;
    if (!other && !p) return;
    if (!other && d.song.clips[p->clip].restart != Restart::Restart && in != 0) return void(origin = tick - in);
    cut(tick);
    clip = to, origin = tick - in;
    data = p ? &d.clips[p->clip] : nullptr;
    if (data && data->grid) lay(d.song.clips[p->clip].restart, in, other);
  }
  // What is still sounding, or yet to, ends here
  void cut(uint32_t tick) {
    const uint32_t at = tick * FINE;
    notes.erase(std::remove_if(notes.begin(), notes.end(), [&](const Note& n) { return n.at >= at; }), notes.end());
    for (Note& n : notes) n.lasts = std::min(n.lasts, at - n.at);
  }
  // A bar from here
  void bar(uint32_t tick, uint32_t ticks, bool heard) {
    if (!data) return;
    if (!data->grid) return heard ? free(tick, ticks) : void();
    for (uint32_t k = 0; k < ticks; ++k) steps(tick + k, heard), lanes(tick + k, heard);
  }
  void inOrder() {
    std::stable_sort(notes.begin(), notes.end(), [](const Note& a, const Note& b) { return a.at < b.at; });
  }
  bool muted = false, solo = false;

private:
  const ClipData* data = nullptr;
  int clip = -1, bias = 0;
  uint32_t origin = 0, rolls = 0x12345678U;
  uint8_t swing = 50;
  std::vector<std::pair<uint8_t, mc::seq::EuclidLane>> run;  // the lanes in use, where each is

  void note(uint32_t tick, uint32_t lasts, int key, int velocity) {
    notes.push_back({tick * FINE, std::max<uint32_t>(1, lasts) * FINE, static_cast<uint8_t>(std::min(127, std::max(0, key))), static_cast<uint8_t>(std::min(127, std::max(1, velocity)))});
  }
  bool falls(int chance) {
    if (chance >= 100) return true;
    rolls = rolls * 1664525U + 1013904223U;
    return static_cast<int>((rolls >> 16) % 100U) < chance;
  }

  void lay(Restart r, uint32_t in, bool other) {
    if (!other)
      for (auto& l : run) l.second.restart();
    if (!other) return;
    run.clear();
    for (uint8_t i = 0; i < (data->grid->drums ? SET_LANES : 8); ++i) {
      mc::seq::EuclidLane l = data->grid->lanes[i];
      if (!l.used) continue;
      l.restart();
      if (in && r != Restart::Restart) l.nextPos = static_cast<uint8_t>((in + l.rateTicks() - 1) / l.rateTicks() % l.curLen());
      run.push_back({i, l});
    }
  }

  // The sequencer's own rules, seq/sequencer.h onClockTick() and fireEuclidLanes()
  void steps(uint32_t tick, bool heard) {
    const Grid& g = *data->grid;
    const uint32_t step = SONG_STEP_TICKS[g.rate % 6], at = tick - origin, in = at % (step * 2), late = (swing - 50U) * step / 50U;
    const bool odd = in == step + late;
    if ((in && !odd) || !heard) return;
    const uint8_t length = std::min<uint8_t>(SET_STEPS, std::max<uint8_t>(1, g.length));
    const uint8_t i = static_cast<uint8_t>((at / (step * 2) * 2 + odd) % length);
    const SetStep& s = g.steps[i];
    if (!s.active || !s.noteCount || !falls(std::max(0, s.prob + bias))) return;
    const uint32_t ratchet = std::min(4, std::max<int>(1, s.ratchet)), tie = std::min<uint32_t>(std::max<uint8_t>(1, s.tieSteps), length - i);
    const uint32_t each = std::max<uint32_t>(1, step / ratchet);
    uint32_t lasts = std::max<uint32_t>(1, each * s.gatePct / 100);
    if (ratchet == 1) lasts = s.gatePct >= 100 ? tie * step + 1 : (tie - 1) * step + lasts;
    for (uint32_t k = 0; k < ratchet; ++k)
      for (uint8_t n = 0; n < s.noteCount; ++n) note(tick + k * each, lasts, s.notes[n] + s.pitchOff, s.vels[n] * s.vel / 100);
  }
  void lanes(uint32_t tick, bool heard) {
    static constexpr mc::seq::EuclidGlobals ALL{};
    const uint32_t at = tick - origin;
    for (auto& [i, l] : run) {
      const uint32_t step = l.rateTicks();
      if (at % step) continue;
      const uint8_t pos = l.advance(rolls);
      if (!heard || !l.isActive() || !l.hitAt(pos) || !falls(mc::seq::hitProbability(l, ALL))) continue;
      const uint8_t velocity = mc::seq::hitVelocity(l, pos, ALL);
      if (data->grid->drums) {
        const uint32_t times = l.ratchets(), each = std::max<uint32_t>(1, step / times);
        for (uint32_t k = 0; k < times; ++k) note(tick + k * each, times > 1 ? each / 2 : step * l.gate / 100, mc::gm::DRUM_PAD_NOTES[i], velocity);
        continue;
      }
      uint8_t keys[mc::seq::EuclidLane::MAX_NOTES];
      const uint8_t n = mc::seq::arpNotes(l, l.arpPos++, rolls, keys);
      for (uint8_t k = 0; k < n; ++k) note(tick, step * l.gate / 100, keys[k], velocity);
    }
  }
  // A notes clip's, where they are, not at the nearest tick
  void free(uint32_t tick, uint32_t ticks) {
    const NotesClip& c = data->notes;
    for (uint32_t k = 0; k < ticks;) {
      const uint32_t at = (tick + k - origin) % c.length, until = std::min<uint32_t>(c.length, at + ticks - k);
      for (const SongNote& n : c.notes) {
        const uint32_t from = fine(n.at);
        if (from >= at * FINE && from < until * FINE)
          notes.push_back({(tick + k - at) * FINE + from, std::max<uint32_t>(1, fine(n.lasts)), n.key, n.velocity});
      }
      k += until - at;
    }
  }
  static uint32_t fine(float ticks) { return static_cast<uint32_t>(ticks * FINE + 0.5f); }
};

// After how many ticks a clip is as at its top: its steps, its swing's pairs, its lanes' cycles; false: a lane drifts
inline bool comesRound(const ClipData& c, uint64_t ticks) {
  if (!c.grid) return ticks % c.notes.length == 0;
  const uint32_t length = std::min<uint32_t>(SET_STEPS, std::max<uint32_t>(1, c.grid->length));
  if (ticks % (length * SONG_STEP_TICKS[c.grid->rate % 6] * (length % 2 ? 2 : 1))) return false;
  for (const auto& l : c.grid->lanes)
    if (l.used && ticks % (static_cast<uint32_t>(l.len()) * l.rateTicks())) return false;
  return true;
}

// How often a song that comes round is played through before all that runs on is at its top again
inline uint32_t lapsOf(const SongData& d, uint32_t ticks) {
  std::vector<uint32_t> played(d.song.parts, 0);
  for (const SongEntry& e : d.song.order)
    for (const SongPlay& p : d.song.scenes[e.scene].play) played[p.part] += static_cast<uint32_t>(d.song.scenes[e.scene].bars) * e.times * d.song.barTicks();
  for (uint32_t laps = 1; laps <= LAPS && laps * ticks <= MOST_BARS * d.song.barTicks(); ++laps) {
    bool round = true;
    for (const SongScene& s : d.song.scenes)
      for (const SongPlay& p : s.play) {
        const Restart r = d.song.clips[p.clip].restart;
        if (r != Restart::Restart && played[p.part]) round = round && comesRound(d.clips[p.clip], static_cast<uint64_t>(laps) * (r == Restart::Resume ? played[p.part] : ticks));
      }
    if (round) return laps;
  }
  return 1;
}

inline void number(Bytes& b, uint32_t v, int size) {
  for (int k = 0; k < size; ++k) b.push_back(static_cast<uint8_t>(v >> 8 * k));
}
inline void text(Bytes& b, const std::string& s) {
  const size_t n = std::min<size_t>(255, s.size());
  b.push_back(static_cast<uint8_t>(n)), b.insert(b.end(), s.begin(), s.begin() + n);
}
inline void time(Bytes& b, uint32_t v) {
  for (; v > 127; v >>= 7) b.push_back(static_cast<uint8_t>(v | 128));
  b.push_back(static_cast<uint8_t>(v));
}
inline const SongPlay* playOf(const SongScene& s, size_t track) {
  const SongPlay* out = nullptr;
  for (const SongPlay& p : s.play)
    if (p.track == track) out = &p;
  return out;
}

}  // namespace detail

// The song's notes, a track each as Song::tracks; `ticks` how long it is, in the clock's. False where it is too long.
inline bool notesOf(const SongData& d, std::vector<detail::Track>& tracks, uint32_t& ticks) {
  const Song& s = d.song;
  const uint32_t barTicks = s.barTicks();
  uint64_t lap = 0;
  for (const SongEntry& e : s.order) lap += static_cast<uint64_t>(s.scenes[e.scene].bars) * e.times * barTicks;
  if (lap * std::max<uint32_t>(1, s.laps) > static_cast<uint64_t>(MOST_BARS) * barTicks) return false;
  for (uint32_t laps = s.laps ? s.laps : detail::lapsOf(d, static_cast<uint32_t>(lap));; laps = 1) {
    ticks = static_cast<uint32_t>(lap) * laps;
    tracks.assign(s.tracks.size(), {});
    Conductor c;
    c.begin(s);
    bool starts = true, fits = true;
    for (uint32_t tick = 0;; tick += barTicks) {
      const SongScene& scene = c.scene();
      const bool end = tick >= ticks;
      bool solo = false;
      for (size_t t = 0; t < tracks.size(); ++t) {
        if (!starts && !end) break;
        detail::Track& one = tracks[t];
        if (!tick) one.name = s.tracks[t], one.number = trackOfName(s.tracks[t]);
        const SongPlay* p = detail::playOf(scene, t);
        if (end && s.laps) one.cut(tick);
        else one.enter(d, p, tick, p ? c.at(*p) : 0);
        one.scene(s, scene);
      }
      if (end) break;
      for (const auto& one : tracks) solo = solo || one.solo;
      size_t count = 0;
      for (auto& one : tracks) one.bar(tick, barTicks, !one.muted && (!solo || one.solo)), count += one.notes.size();
      if (!(fits = count <= MOST_NOTES)) break;
      starts = c.bar() != Conductor::Bar::GoesOn;
    }
    for (auto& one : tracks) one.inOrder();
    if (fits || s.laps || laps == 1) return fits;
  }
}

// The song as a play of at most `parts` parts. `code(name, bytes)` gives the instrument the song calls that, one it brings
// or one the device has; false: none. False with why where nothing of it can be played.
template <typename Code>
bool playOf(const SongData& d, size_t parts, Code&& code, Made& out, std::string& why) {
  using namespace detail;
  const Song& s = d.song;
  out = Made{};
  std::vector<Track> tracks;
  uint32_t ticks = 0;
  if (!notesOf(d, tracks, ticks)) return why = "it is longer than " + std::to_string(MOST_NOTES) + " notes or " + std::to_string(MOST_BARS) + " bars", false;
  struct Part {
    const Track* track;
    const std::string* name;
    Bytes code;
    std::vector<std::string> knobs;
  };
  std::vector<Part> all;
  for (const Track& t : tracks) {
    if (t.notes.empty()) continue;
    Part p{&t, nullptr, {}, {}};
    for (const auto& i : s.instruments)
      if (i.first == t.name) p.name = &i.second;
    if (!p.name) {
      out.left.push_back(t.name + ": its sound is no instrument of cells");
      continue;
    }
    auto in = std::make_unique<cells::Instrument>();
    if (!code(*p.name, p.code)) out.left.push_back(t.name + ": there is no " + *p.name + " here");
    else if (!in->check(p.code.data(), p.code.size())) out.left.push_back(t.name + ": " + *p.name + ": " + in->why());
    else {
      for (int k = 0; k < in->knobs(); ++k) p.knobs.push_back(in->knobName(k));
      all.push_back(std::move(p));
    }
  }
  std::stable_sort(all.begin(), all.end(), [](const Part& a, const Part& b) { return a.track->notes.size() > b.track->notes.size(); });
  for (; all.size() > parts; all.pop_back()) out.left.push_back(all.back().track->name + ": only " + std::to_string(parts) + " play at once here");
  std::sort(all.begin(), all.end(), [](const Part& a, const Part& b) { return a.track->number < b.track->number; });
  if (all.empty()) return why = out.left.empty() ? "it has no notes" : out.left[0], false;
  for (const auto& p : s.processors)
    for (const Part& one : all)
      if (one.track->name == p.first) out.left.push_back(p.first + ": its processors");
  size_t sets = 0;
  for (const SongScene& scene : s.scenes)
    for (const auto& c : scene.set) {
      const std::string& id = s.controls[c.first].first;
      const std::string what = id.substr(id.find('.') + 1);
      sets += what != "mute" && what != "solo" && what != "swing" && what != "prob_bias";
    }
  if (sets) out.left.push_back("what its scenes set: " + std::to_string(sets) + (sets == 1 ? " control" : " controls"));

  Bytes& b = out.play;
  b = {'C', 'P', 'L', '1'};
  const float bpm = std::min(240.0f, std::max(40.0f, valueOf(s, nullptr, "clock.bpm", 120)));
  number(b, SONG_TICKS_PER_BEAT * FINE, 2), number(b, static_cast<uint32_t>(std::lround(bpm * 100)), 2), number(b, ticks * FINE, 4);
  b.push_back(s.laps ? 0 : 1), b.push_back(static_cast<uint8_t>(all.size()));
  for (const Part& p : all) {
    const float volume = std::min(127.0f, std::max(0.0f, valueOf(s, nullptr, p.track->name + ".volume", 105))) / 127;
    b.push_back(static_cast<uint8_t>(p.track->number + 1)), b.push_back(static_cast<uint8_t>(volume * volume * 255 + 0.5f));  // (GM's)
    text(b, *p.name);
    std::vector<std::pair<std::string, uint8_t>> knobs;
    for (size_t k = 0; k < p.knobs.size(); ++k) {
      const float v = valueOf(s, nullptr, p.track->name + ".k" + std::to_string(k + 1), -1);
      if (v >= 0) knobs.push_back({p.knobs[k], static_cast<uint8_t>(std::min(127.0f, v) * 255 / 127 + 0.5f)});
    }
    b.push_back(static_cast<uint8_t>(knobs.size()));
    for (const auto& k : knobs) text(b, k.first), b.push_back(k.second);
    number(b, static_cast<uint32_t>(p.code.size()), 2), b.insert(b.end(), p.code.begin(), p.code.end());
    const size_t size = b.size();
    number(b, 0, 4);
    uint32_t last = 0;
    for (const Note& n : p.track->notes) {
      time(b, n.at - last), b.push_back(n.key), b.push_back(n.velocity), time(b, std::max<uint32_t>(1, n.lasts));
      last = n.at;
    }
    for (int k = 0; k < 4; ++k) b[size + static_cast<size_t>(k)] = static_cast<uint8_t>((b.size() - size - 4) >> 8 * k);
  }
  return true;
}

}  // namespace mc::brain::songplay
