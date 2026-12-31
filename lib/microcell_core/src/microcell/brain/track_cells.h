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
// Not carried: a step's locks (the sequencer still sends them), a note's own velocity past the first, the track's
// probability bias (cells#1315). The sequencer swings pairs of its own steps, cells' its sixteenths, so a swing is
// the same only at 1/16. Plan: https://claude.ai/artifact/MqCz6FCcKjcT17EAww9Ztj, step 6.
#include <microcell/cells/steps.h>
#include <microcell/seq/sequencer.h>

#include <algorithm>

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
  }
  return fits;
}

// A fingerprint of what trackSequence() reads, to know when it changed
inline uint32_t trackStepsHash(const mc::seq::Sequencer& seq, uint8_t t) {
  const mc::seq::Track& tr = seq.track(t);
  uint32_t h = 2166136261u;
  const auto mix = [&](uint32_t v) { h = (h ^ v) * 16777619u; };
  mix(tr.length), mix(tr.clockDivIdx), mix(tr.swing), mix(seq.globalSwing()), mix(tr.defaultGate);
  for (uint8_t i = 0; i < tr.length && i < 32; ++i) {
    mc::seq::StepClipboard c;
    seq.copyStep(t, i, c);
    mix(c.active), mix(static_cast<uint8_t>(c.pitchOff)), mix(c.vel), mix(c.gatePct), mix(c.tieSteps), mix(c.prob), mix(c.ratchet);
    for (uint8_t k = 0; k < c.noteCount; ++k) mix(c.notes[k] | c.vels[k] << 8);
  }
  return h;
}

}  // namespace mc::brain
