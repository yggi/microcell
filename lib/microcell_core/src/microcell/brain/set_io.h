#pragma once
// A set (set.h) taken from the brain and given back to it. Run both in the brain's own task: taking
// reads the sequencer under its lock, giving sends what every control's set sends (host.h), so the
// gear hears the set as it would hear the same knobs turned. tools/brain_set proves a set given back
// is the set taken.
#include <microcell/brain/brain.h>
#include "pattern.h"
#include "set.h"
#include "song.h"

namespace mc {
namespace brain {

static_assert(Sequencer::NUM_TRACKS == SET_TRACKS && Sequencer::MAX_STEPS == SET_STEPS, "a set holds every track and step");
static_assert(EuclidRig::LANES == SET_LANES, "a set holds every Euclid lane");
constexpr bool stepTicksAgree() {
  for (uint8_t i = 0; i < sizeof(SONG_STEP_TICKS); ++i)
    if (SONG_STEP_TICKS[i] != Sequencer::DIV_TICKS[i]) return false;
  return sizeof(SONG_STEP_TICKS) == sizeof(Sequencer::DIV_TICKS);
}
static_assert(stepTicksAgree(), "a song's steps are as long as the sequencer's");
static_assert(StepClipboard::MAX_NOTES == SET_STEP_NOTES, "a set's step holds what the clipboard does");

// One step as a set keeps it, its lowest note first (the sequencer keeps them newest first). It allocates nothing.
inline SetStep takeStep(const Sequencer& seq, uint8_t t, uint8_t i) {
  StepClipboard c;
  seq.copyStep(t, i, c);
  SetStep st;
  st.index = i;
  st.active = c.active;
  st.pitchOff = c.pitchOff;
  st.vel = c.vel;
  st.gatePct = c.gatePct;
  st.tieSteps = c.tieSteps;
  st.prob = c.prob;
  st.cutLock = c.cutLock;
  st.resLock = c.resLock;
  st.fxLock = c.fxLock;
  st.ratchet = c.ratchet;
  st.noteCount = c.noteCount;
  for (uint8_t n = 0; n < c.noteCount; ++n) {
    uint8_t k = n;
    for (; k > 0 && st.notes[k - 1] > c.notes[n]; --k) {
      st.notes[k] = st.notes[k - 1];
      st.vels[k] = st.vels[k - 1];
    }
    st.notes[k] = c.notes[n];
    st.vels[k] = c.vels[n];
  }
  return st;
}
inline void giveStep(Sequencer& seq, uint8_t t, const SetStep& st) {
  StepClipboard c;
  c.valid = true;
  c.active = st.active;
  c.pitchOff = st.pitchOff;
  c.vel = st.vel;
  c.gatePct = st.gatePct;
  c.tieSteps = st.tieSteps;
  c.prob = st.prob;
  c.cutLock = st.cutLock;
  c.resLock = st.resLock;
  c.fxLock = st.fxLock;
  c.ratchet = st.ratchet;
  c.noteCount = st.noteCount;
  for (uint8_t n = 0; n < st.noteCount; ++n) {
    c.notes[n] = st.notes[n];
    c.vels[n] = st.vels[n];
  }
  seq.pasteStep(t, st.index, c);
}

// A track's steps that hold anything.
inline void takeSteps(Brain& b, uint8_t t, std::vector<SetStep>& steps) {
  for (uint8_t i = 0; i < SET_STEPS; ++i) {
    const SetStep st = takeStep(b.sequencer, t, i);
    if (st.worthKeeping()) steps.push_back(st);
  }
}

// A track's steps replaced by these.
inline void giveSteps(Brain& b, uint8_t t, const std::vector<SetStep>& steps) {
  b.sequencer.clearTrackPattern(t);
  for (const SetStep& st : steps) giveStep(b.sequencer, t, st);
}

// (The names below are copies: they may be the ones in what is written over.)
// What the brain plays now, as a set named `name` (`saved` is when, ISO 8601, or empty).
inline void takeSet(Brain& b, const char* device, const char* firmware, std::string name, std::string saved,
                    Set& s) {
  s = Set{};
  s.device = device;
  s.firmware = firmware;
  s.name = name;
  s.saved = saved;
  for (uint16_t i = 0; i < b.controlTable.size(); ++i) {
    const mc::Control& c = b.controlTable.at(i);
    if (inSet(c)) s.controls.emplace_back(c.id, b.host.get(i));
  }
  if (b.touch.looping()) {
    s.motion.tracks = b.shape.reached(0);
    s.motion.tracksUp = b.shape.reached(1);
    s.motion.channel = b.shape.reachedChannel();
    s.motion.track = b.touch.motionTrack();
    for (uint16_t i = 0; i < b.touch.ticks(); ++i) writePoint(s.motion.path, b.touch.point(i).x, b.touch.point(i).y);
  }
  auto& seq = b.sequencer;
  for (uint8_t t = 0; t < SET_TRACKS; ++t) {
    takeSteps(b, t, s.tracks[t].steps);
    seq.withLock([&] {
      const auto& lanes = seq.track(t).euclid.lanes;
      for (uint8_t l = 0; l < SET_LANES; ++l) {
        if (!lanes[l].used) continue;
        SetLane sl;
        sl.index = l;
        sl.lane = lanes[l];
        sl.lane.restart();  // the runtime fields are the moment's
        s.tracks[t].lanes.push_back(sl);
      }
    });
  }
}

// The set, played from now on: every track's steps and lanes replaced, then every control the set
// names set (length last, so the set's length stands). A control the set does not name keeps its value.
inline void giveSet(Brain& b, const Set& s) {
  b.touch.release();  // laid over the sound that goes
  const uint8_t channel = b.shape.channelUsed();
  auto& seq = b.sequencer;
  for (uint8_t t = 0; t < SET_TRACKS; ++t) {
    giveSteps(b, t, s.tracks[t].steps);
    seq.withLock([&] {
      auto& lanes = seq.track(t).euclid.lanes;
      for (auto& l : lanes) l.reset();
      for (const SetLane& sl : s.tracks[t].lanes) {
        lanes[sl.index] = sl.lane;
        lanes[sl.index].restart();
      }
    });
  }
  for (const auto& c : s.controls) {
    const int i = b.controlTable.indexOf(c.first.c_str());
    if (i >= 0 && inSet(b.controlTable.at(static_cast<uint16_t>(i)))) b.host.set(static_cast<uint16_t>(i), c.second);
  }
  b.shape.setChannel(channel);  // every strip was just set: none of them by hand
  if (!s.motion.path.empty()) {
    Touch::Point points[Touch::TICKS_MAX];
    const uint16_t n = readMotion(s.motion.path, points, Touch::TICKS_MAX);
    if (b.touch.map().plays()) b.surface.selectTrack(s.motion.track);  // its notes are played there
    b.touch.giveMotion(points, n, s.motion.tracks, s.motion.tracksUp, s.motion.channel);
  }
  b.surface.notifyExternalConfigChanged();
}

// A track's pattern: its steps, length and rate.
inline void takePattern(Brain& b, uint8_t t, std::string name, Pattern& p) {
  p = Pattern{};
  p.name = name;
  const auto& tr = b.sequencer.track(t);
  p.drums = tr.midiCh == 10;
  p.length = tr.length;
  p.rate = tr.clockDivIdx;
  takeSteps(b, t, p.steps);
}

// A pattern into track `t`: its steps replace the track's, its length and rate set as their controls
// set them. The track's sound, its Euclidean lanes and the rest stay.
inline void givePattern(Brain& b, uint8_t t, const Pattern& p) {
  giveSteps(b, t, p.steps);
  char id[16];
  std::snprintf(id, sizeof(id), "t%u.length", t + 1u);
  int i = b.controlTable.indexOf(id);
  if (i >= 0) b.host.set(static_cast<uint16_t>(i), p.length);
  std::snprintf(id, sizeof(id), "t%u.rate", t + 1u);
  i = b.controlTable.indexOf(id);
  if (i >= 0) b.host.set(static_cast<uint16_t>(i), p.rate);
  b.surface.notifyExternalConfigChanged();
}

}  // namespace brain
}  // namespace mc
