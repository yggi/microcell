#pragma once
// A track's own steps as cells' Sequencer plays them (lib cells/steps.h): what fifth's sequencer (lib seq/sequencer.h)
// would play of a track, written into a Sequencer piece, so that the track's chain plays them in cells instead.
//   notes       each of a step's notes, its pitch offset added, as semitones over C4 (the Sequencer's key, transposed
//               by nothing: the brain transposes what the chain plays, as it does the sequencer's notes)
//   velocity    the step's first note's, as the sequencer scales it by the step's
//   gate        the step's share, ties held over the steps after; a gate of 100 % and more holds to the next step
//   chance      how often the step is left out, from its probability
//   repeats     its ratchets
//   rate, swing the track's division (1/4 to 1/32, and the triplets) and the more of its swing and the global one
//   locks       its cutoff, resonance and send locks, the track's own where one ends (Lanes' lock lines, a cells release
//               after v0.44.0; sent once microcell's interpreter sends a voice's controllers)
// Not carried: a note's own velocity past the first, the track's
// probability bias (cells#1315). The sequencer swings pairs of its own steps, cells' its sixteenths, so a swing is
// the same only at 1/16. Plan: https://claude.ai/artifact/MqCz6FCcKjcT17EAww9Ztj, step 6.
#include <microcell/cells/steps.h>
#include <microcell/seq/sequencer.h>

#include <algorithm>
#include <vector>

#include <microcell/gear/gm.h>

namespace mc::brain {

static constexpr int TRACK_CELLS_KEY = 60;                       // the Sequencer's key, transposed by nothing
static constexpr float KEY_VELOCITY = 100;                       // and its velocity (processor.h MIDDLE_C, STRUCK)
static constexpr double TRACK_CELLS_RATES[6] = {1, 2, 4, 8, 3, 6};  // steps a beat of each division (Sequencer::DIV_NAMES)

// False where a step holds a note the Sequencer can't (too far from C4, or more notes than a step has)
inline bool trackSequence(const mc::seq::Sequencer& seq, uint8_t t, mc::cells::steps::Sequence& out) {
  const mc::seq::Track& tr = seq.track(t);
  out = mc::cells::steps::Sequence{};
  out.size = std::clamp<int>(tr.length, 1, mc::cells::steps::MOST);
  out.rate = TRACK_CELLS_RATES[tr.clockDivIdx % 6];
  out.swing = std::max<int>(tr.swing, seq.globalSwing()) / 100.0;
  out.transpose = 0;
  out.locked = true;  // (where the piece has lines for them: the Sequencer, and Lanes after cells v0.44.0)
  out.sound[mc::cells::steps::CUTOFF] = tr.cutoff / 127.0f, out.sound[mc::cells::steps::RESONANCE] = tr.resonance / 127.0f;
  out.sound[mc::cells::steps::SEND] = tr.reverb / 127.0f;
  bool fits = true;
  for (int i = 0; i < out.size; ++i) {
    mc::seq::StepClipboard c;
    seq.copyStep(t, static_cast<uint8_t>(i), c);
    mc::cells::steps::Step& s = out.steps[i];
    if (!c.active || !c.noteCount) continue;
    for (uint8_t k = 0; k < c.noteCount; ++k) {
      const int n = std::clamp(c.notes[k] + c.pitchOff, 0, 127) - TRACK_CELLS_KEY;
      if (n < -128 || n > 127 || (!s.has(n) && !s.add(n))) fits = false;
    }
    // (cells plays a note at 127 x the root of its level, the lane's value times the level of the key it is over, which
    // is 100 where no key is held: live.h velocityOf, processor.h STRUCK)
    const float v = static_cast<float>(std::clamp((c.vels[0] * c.vel) / 100, 1, 127)) / KEY_VELOCITY;
    s.velocity = v * v;
    const int gate = c.gatePct ? c.gatePct : tr.defaultGate;
    const int tie = std::clamp<int>(c.tieSteps, 1, out.size - i);
    const int ratchets = std::clamp<int>(c.ratchet, 1, 4);
    s.gate = ratchets > 1 ? gate / 100.0f : gate >= 100 ? static_cast<float>(tie) : static_cast<float>(tie - 1) + gate / 100.0f;
    s.chance = 1.0f - std::clamp<int>(c.prob, 0, 100) / 100.0f;
    s.repeats = static_cast<uint8_t>(ratchets);
    const uint8_t locks[mc::cells::steps::LOCKS] = {c.cutLock, c.resLock, c.fxLock};
    for (int k = 0; k < mc::cells::steps::LOCKS; ++k)
      if (locks[k] != 0xFF) s.locks[k] = locks[k] / 127.0f;
  }
  return fits;
}

// A track's Euclidean lanes (lib seq/euclid.h) as lanes of cells' Lanes, each on a clock of its own: lane `li` its hits
// over its length at its rate, each hit's velocity (the lap's first accented), gate (a drum's ratchets struck in the
// step), chance and notes (a drum lane its pad's; a melodic lane's all of them, or the next of its arpeggio, over as
// many laps as it takes to come round, as many as steps::MOST hold: 96 on fifth). One unused, muted or without hits rests. Not
// carried: the lanes' drift at the lap (cells' lap_walk), a random arpeggio's draw (a fixed one here). False where a
// lane holds what a lane of steps can't (a note too far from C4, an arpeggio longer than steps::MOST).
inline bool euclidLane(const mc::seq::Sequencer& seq, uint8_t t, uint8_t li, mc::cells::steps::Sequence& out) {
  using mc::seq::Arp;
  const mc::seq::Track& tr = seq.track(t);
  const mc::seq::EuclidLane& l = seq.euclidLane(t, li);
  const mc::seq::EuclidGlobals& g = seq.euclidGlobals();
  const bool drums = tr.midiCh == 10;
  out = mc::cells::steps::Sequence{};
  out.size = 1;
  out.rate = 24.0 / l.rateTicks();
  out.swing = .5;
  if (!l.used || l.muted || !l.hits() || (!drums && !l.noteCount)) return true;
  const int len = l.len(), hits = __builtin_popcount(l.hits());
  int laps = 1;
  if (!drums && l.arp != Arp::Chord && l.noteCount > 1) {
    const int period = l.arp == Arp::UpDown ? 2 * (l.noteCount - 1) : l.noteCount;
    int a = hits, b = period;
    while (b) a %= b, std::swap(a, b);
    laps = period / a;
  }
  bool fits = true;
  if (len * laps > mc::cells::steps::MOST) fits = false, laps = std::max(1, mc::cells::steps::MOST / len);
  out.size = len * laps;
  uint32_t rng = 0x5EED0000u + t * 16u + li, ordinal = 0;
  const int prob = mc::seq::hitProbability(l, g);
  for (int i = 0; i < out.size; ++i) {
    const uint8_t pos = static_cast<uint8_t>(i % len);
    if (!l.hitAt(pos)) continue;
    mc::cells::steps::Step& s = out.steps[i];
    uint8_t notes[mc::seq::EuclidLane::MAX_NOTES];
    const uint8_t n = drums ? (notes[0] = mc::gm::DRUM_PAD_NOTES[li], 1) : mc::seq::arpNotes(l, ordinal++, rng, notes);
    for (uint8_t k = 0; k < n; ++k)
      if (const int x = notes[k] - TRACK_CELLS_KEY; !s.has(x) && !s.add(x)) fits = false;
    const float v = mc::seq::hitVelocity(l, pos, g) / KEY_VELOCITY;
    s.velocity = v * v;
    s.repeats = drums ? l.ratchets() : 1;
    s.gate = drums && s.repeats > 1 ? .5f : std::max(1, static_cast<int>(l.gate)) / 100.0f;
    s.chance = 1.0f - std::clamp(prob, 0, 100) / 100.0f;
  }
  return fits;
}

// A track's whole sequencing for cells' Lanes: its own steps the first lane, its Euclidean lanes the ones after
inline bool trackLanes(const mc::seq::Sequencer& seq, uint8_t t, std::vector<mc::cells::steps::Sequence>& out) {
  out.assign(1 + mc::seq::EuclidRig::LANES, mc::cells::steps::Sequence{});
  bool fits = trackSequence(seq, t, out[0]);
  for (uint8_t li = 0; li < mc::seq::EuclidRig::LANES; ++li) {
    if (li < mc::seq::Sequencer::euclidLaneCount(seq.track(t))) fits = euclidLane(seq, t, li, out[1 + li]) && fits;
    else out[1 + li].size = 1;
  }
  return fits;
}

// A fingerprint of what trackSequence() reads, to know when it changed
inline uint32_t trackStepsHash(const mc::seq::Sequencer& seq, uint8_t t) {
  const mc::seq::Track& tr = seq.track(t);
  uint32_t h = 2166136261u;
  const auto mix = [&](uint32_t v) { h = (h ^ v) * 16777619u; };
  mix(tr.length), mix(tr.clockDivIdx), mix(tr.swing), mix(seq.globalSwing()), mix(tr.defaultGate);
  bool locked = false;  // (where a lock ends, the track's own is written)
  for (uint8_t i = 0; i < tr.length && i < 32; ++i) {
    mc::seq::StepClipboard c;
    seq.copyStep(t, i, c);
    mix(c.active), mix(static_cast<uint8_t>(c.pitchOff)), mix(c.vel), mix(c.gatePct), mix(c.tieSteps), mix(c.prob), mix(c.ratchet);
    mix(c.cutLock | c.resLock << 8 | c.fxLock << 16);
    locked = locked || c.cutLock != 0xFF || c.resLock != 0xFF || c.fxLock != 0xFF;
    for (uint8_t k = 0; k < c.noteCount; ++k) mix(c.notes[k] | c.vels[k] << 8);
  }
  if (locked) mix(tr.cutoff), mix(tr.resonance), mix(tr.reverb);
  // (and what euclidLane() reads)
  const mc::seq::EuclidGlobals& g = seq.euclidGlobals();
  mix(g.prob), mix(g.accent), mix(tr.midiCh);
  for (uint8_t li = 0; li < mc::seq::EuclidRig::LANES; ++li) {
    const mc::seq::EuclidLane& l = seq.euclidLane(t, li);
    mix(l.used | l.muted << 1), mix(l.steps), mix(l.pulses), mix(l.rotation), mix(l.vel), mix(l.gate), mix(l.prob), mix(l.rate);
    mix(static_cast<uint8_t>(l.arp)), mix(l.flips);
    for (uint8_t k = 0; k < l.noteCount; ++k) mix(l.notes[k]);
  }
  return h;
}

}  // namespace mc::brain
