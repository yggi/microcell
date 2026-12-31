#pragma once
// A song (song.h) with what its clips hold, each read and written as its kind: a pattern of steps (pattern.h) or notes at
// any time. A new kind of clip is a member of ClipData, read in readClip and written in writeClip. Pure.
#include <array>
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

#include "pattern.h"
#include "set.h"
#include "song.h"

namespace mc {
namespace brain {

// A steps clip held so that the clock's task can move it without allocating.
struct Grid {
  uint8_t length = 16, rate = 2;
  bool drums = false;
  std::array<SetStep, SET_STEPS> steps;
  std::array<mc::seq::EuclidLane, SET_LANES> lanes;
};
struct ClipData {
  std::string name;
  std::unique_ptr<Grid> grid;  // a steps clip's; none for a notes clip
  NotesClip notes;
};
// A song with what its clips hold.
struct SongData {
  Song song;
  std::vector<ClipData> clips;  // as Song::clips
};

inline Pattern patternOf(const Grid& g, const std::string& name) {
  Pattern p;
  p.name = name;
  p.drums = g.drums;
  p.length = g.length;
  p.rate = g.rate;
  for (const SetStep& st : g.steps)
    if (st.worthKeeping()) p.steps.push_back(st);
  for (uint8_t i = 0; i < SET_LANES; ++i)
    if (g.lanes[i].used) p.lanes.push_back({i, g.lanes[i]});
  return p;
}
inline std::unique_ptr<Grid> gridOf(const Pattern& p) {
  auto g = std::make_unique<Grid>();
  g->length = p.length;
  g->rate = p.rate;
  g->drums = p.drums;
  for (uint8_t i = 0; i < SET_STEPS; ++i) g->steps[i].index = i;
  for (const SetStep& st : p.steps) g->steps[st.index] = st;
  for (const SetLane& l : p.lanes) g->lanes[l.index] = l.lane;
  return g;
}

// A clip's file, read as its kind; false with why not.
inline bool readClip(const std::string& kind, const std::string& text, ClipData& c, std::string& err) {
  if (kind == "notes") {
    if (!readNotes(text, c.notes, err)) return false;
    c.name = c.notes.name;
    return true;
  }
  Pattern p;
  if (!readPattern(text, p, err)) return false;
  c.name = p.name;
  c.grid = gridOf(p);
  return true;
}
inline std::string writeClip(const ClipData& c) { return c.grid ? writePattern(patternOf(*c.grid, c.name)) : writeNotes(c.notes); }

// A set (set.h) as a song: one scene, each track that holds anything a clip in it. Its clips run on as they did, never
// started again at a bar line, so it sounds as the set did.
inline SongData songOfSet(const Set& s) {
  SongData d;
  Song& g = d.song;
  g.name = s.name;
  g.saved = s.saved;
  g.device = s.device;
  g.firmware = s.firmware;
  g.motion = s.motion;
  for (const auto& c : s.controls) g.controls.push_back(c);
  SongScene scene;
  scene.id = "scene-1";
  scene.bars = 4;
  for (uint8_t t = 0; t < SET_TRACKS; ++t) {
    if (s.tracks[t].steps.empty() && s.tracks[t].lanes.empty()) continue;
    const std::string track = "t" + std::to_string(t + 1);
    Pattern p;
    p.name = track + "-1";
    p.steps = s.tracks[t].steps;
    p.lanes = s.tracks[t].lanes;
    if (const float* v = s.control((track + ".length").c_str())) p.length = static_cast<uint8_t>(*v < 1 ? 1 : *v > SET_STEPS ? SET_STEPS : *v);
    if (const float* v = s.control((track + ".rate").c_str())) p.rate = static_cast<uint8_t>(*v < 0 ? 0 : *v > 5 ? 5 : *v);
    if (const float* v = s.control((track + ".channel").c_str())) p.drums = *v == 10;
    SongPlay play;
    play.track = static_cast<uint8_t>(g.tracks.size());
    play.clip = static_cast<uint16_t>(g.clips.size());
    play.part = g.parts++;
    g.tracks.push_back(track);
    g.clips.push_back({p.name, "steps", Restart::Free});
    d.clips.push_back({p.name, gridOf(p), {}});
    scene.play.push_back(play);
  }
  g.scenes.push_back(scene);
  g.order.push_back({0, 1});
  return d;
}

}  // namespace brain
}  // namespace mc
