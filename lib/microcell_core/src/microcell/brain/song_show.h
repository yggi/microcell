#pragma once
// A song playing (song_player.h) put into what a screen shows of it (song_view.h). In the brain's task. Pure.
#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <string>

#include "song_player.h"
#include "song_view.h"

namespace mc {
namespace brain {

namespace songview {
// "scene-1" as "Scene 1"; any other name as it is
inline void name(char* out, const std::string& id) {
  std::snprintf(out, SongView::NAME, "%s", id.c_str());
  if (out[0] >= 'a' && out[0] <= 'z') out[0] = static_cast<char>(out[0] - 'a' + 'A');
  for (char* c = out; *c; ++c)
    if (*c == '-') *c = ' ';
}

// Notes as bits in columns: twelve heights, the lowest note at the bottom, one key a height where that is enough.
struct Drawn {
  static constexpr int HEIGHTS = SongView::HEIGHTS;
  uint8_t lo = 127, hi = 0;
  void reach(uint8_t key) { lo = std::min(lo, key), hi = std::max(hi, key); }
  uint16_t heightOf(uint8_t key) const {
    const int span = std::max(HEIGHTS - 1, hi - lo), up = (HEIGHTS - 1 - std::min(HEIGHTS - 1, hi - lo)) / 2;
    return static_cast<uint16_t>(1u << (up + (key - lo) * (HEIGHTS - 1) / span));
  }
};
inline void columns(const ClipData& c, SongView::Clip& v) {
  Drawn d;
  for (auto& one : v.columns) one = 0;
  if (!c.grid) {
    for (const SongNote& n : c.notes.notes) d.reach(n.key);
    for (const SongNote& n : c.notes.notes) {
      const int from = static_cast<int>(n.at * SongView::COLUMNS / c.notes.length);
      const int to = static_cast<int>((n.at + n.lasts - 1) * SongView::COLUMNS / c.notes.length);
      for (int i = from; i <= std::max(from, to) && i < SongView::COLUMNS; ++i) v.columns[i] |= d.heightOf(n.key);
    }
  }
}
// A track's steps, as they are now (its clip's own copy is taken only as it goes)
inline void columns(Sequencer& seq, uint8_t t, SongView::Clip& v) {
  Drawn d;
  const int len = std::max<int>(1, seq.track(t).length);
  SetStep steps[SET_STEPS];
  for (uint8_t i = 0; i < len && i < SET_STEPS; ++i) {
    steps[i] = takeStep(seq, t, i);
    if (steps[i].active)
      for (uint8_t n = 0; n < steps[i].noteCount; ++n) d.reach(steps[i].notes[n]);
  }
  for (int c = 0; c < SongView::COLUMNS; ++c) {
    const SetStep& s = steps[c * len / SongView::COLUMNS % SET_STEPS];
    v.columns[c] = 0;
    if (s.active)
      for (uint8_t n = 0; n < s.noteCount; ++n) v.columns[c] |= d.heightOf(s.notes[n]);
  }
}
}  // namespace songview

// Fills `v`. In the brain's task.
inline void viewSong(SongPlayer& p, Sequencer& seq, SongView& v) {
  const SongData* d = p.song();
  v.on = d != nullptr;
  if (!d) return;
  const Song& s = d->song;
  const Conductor& at = p.at();
  v.held = p.holding();
  v.ended = p.ended();
  v.entries = static_cast<uint16_t>(std::min<size_t>(s.order.size(), SongView::ENTRIES));
  v.scenes = static_cast<uint8_t>(std::min<size_t>(s.scenes.size(), SongView::SCENES));
  v.entry = at.entry();
  v.time = at.time();
  v.bar = static_cast<uint8_t>(at.barOfScene());
  v.next = at.next().entry;
  v.vary = p.varying();
  v.soon = p.isSoon();
  v.canCut = seq.isPlaying() && at.barOfScene() && at.barOfScene() < at.scene().bars;
  v.writing = p.writingOrder();
  v.offered = p.orderOffered();
  for (uint8_t i = 0; i < v.scenes; ++i) {
    auto& c = v.scene[i];
    songview::name(c.name, s.scenes[i].id);
    c.bars = s.scenes[i].bars;
    c.entry = SongView::NONE;
    c.tracks = 0;
    for (const SongPlay& one : s.scenes[i].play)
      if (const int t = trackOfName(s.tracks[one.track]); t >= 0) c.tracks |= static_cast<uint8_t>(1u << t);
  }
  v.songBars = v.songBar = 0;
  for (uint16_t i = 0; i < v.entries; ++i) {
    v.order[i] = {static_cast<uint8_t>(s.order[i].scene), s.order[i].times};
    if (i == v.entry) v.songBar = v.songBars + static_cast<uint32_t>(v.time) * s.scenes[s.order[i].scene].bars + v.bar;
    v.songBars += static_cast<uint32_t>(s.order[i].times) * s.scenes[s.order[i].scene].bars;
  }
  for (uint16_t k = 1; k <= v.entries; ++k) {
    const uint16_t i = static_cast<uint16_t>((v.aside() ? k - 1 : v.entry + k) % v.entries);
    auto& c = v.scene[v.order[i].scene % SongView::SCENES];
    if (c.entry == SongView::NONE) c.entry = i;
  }
  for (uint8_t t = 0; t < SET_TRACKS; ++t) {
    auto& c = v.clip[t];
    const uint16_t on = p.clipOn(t);
    if (on == SongPlayer::NONE) c = SongView::Clip{};
    p.choices(t, c.which, c.of);
    c.joins = p.isJoining(t);
    if (on == SongPlayer::NONE) continue;
    c.scenes = p.scenesWith(t);
    const ClipData& data = d->clips[on];
    if (data.grid) songview::columns(seq, t, c);
    else songview::columns(data, c);
    songview::name(c.name, data.name.empty() ? s.clips[on].id : data.name);
    c.at = static_cast<uint8_t>(p.into(t) * 255 / std::max<uint32_t>(1, p.clipTicks(t)));
  }
}

}  // namespace brain
}  // namespace mc
