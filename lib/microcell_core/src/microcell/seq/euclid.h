#pragma once
#include <cstdint>
#include <cstdio>

// Euclidean lanes, pure: a pattern, its accents, probability, mutation and arpeggios.
// Moved here from companion (devices/companion/src/ux/euclid.h), its sequencer the first user.
//
// A track owns LANES independent Euclidean lanes that run next to (never inside) its step pattern:
//   drum track     -> 16 lanes, lane i plays drum voice i (same order as the drum pads)
//   melodic track  ->  8 lanes, each holds a small note set played as a chord or an arpeggio
// Every lane has its own length, pulses, rotation, velocity, gate, probability and manual flips,
// so lanes run polymetrically against each other and against the step pattern.
namespace mc::seq {

// Downbeat-first Bresenham distribution of `pulses` over `steps`, rotated right by `rotation`.
// Returns a bitmask (bit i = step i). E(4,16) -> steps 0,4,8,12; E(3,8) -> 0,3,6 (tresillo).
inline uint32_t euclidMask(uint8_t steps, uint8_t pulses, uint8_t rotation) {
  if (steps == 0) return 0;
  if (steps > 32) steps = 32;
  if (pulses > steps) pulses = steps;
  if (pulses == 0) return 0;
  uint8_t rot = rotation % steps;
  uint32_t mask = 0;
  int bucket = steps - pulses;
  for (uint8_t i = 0; i < steps; ++i) {
    bucket += pulses;
    if (bucket >= steps) {
      bucket -= steps;
      mask |= (1UL << ((i + rot) % steps));
    }
  }
  return mask;
}

inline uint32_t stepsMask(uint8_t steps) {
  return steps >= 32 ? 0xFFFFFFFFUL : ((1UL << steps) - 1UL);
}

// How a melodic lane spends its notes on its hits.
enum class Arp : uint8_t { Chord, Up, Down, UpDown, Random, COUNT };
constexpr const char* ARP_NAMES[static_cast<uint8_t>(Arp::COUNT)] = {"Chord", "Up", "Down", "UpDn", "Rand"};

// Lane step rate (24 PPQN ticks per step), ordered from slow to fast; new lanes default to 1/8.
constexpr uint8_t RATE_COUNT = 8;
constexpr uint8_t RATE_TICKS[RATE_COUNT] = {48, 24, 16, 12, 8, 6, 4, 3};
constexpr const char* RATE_NAMES[RATE_COUNT] = {"1/2", "1/4", "1/4T", "1/8", "1/8T", "1/16", "1/16T", "1/32"};
constexpr uint8_t RATE_8TH = 3;

// Defaults a lane takes when it is first used, plus the probability applied to every lane.
struct EuclidGlobals {
  uint8_t prob     = 100; // global Euclid probability, multiplies each lane's own
  uint8_t accent   = 20;  // velocity added to the first hit of each lane cycle
  uint8_t defSteps = 16;
  uint8_t defVel   = 100;
  uint8_t defGate  = 50;  // % of one step
  uint8_t defProb  = 100;
  uint8_t defRate  = RATE_8TH;
};

struct EuclidLane {
  static constexpr uint8_t MAX_NOTES = 4;

  bool     used      = false; // false = untouched: shows/takes the global defaults on first edit
  bool     muted     = false;
  uint8_t  steps     = 16;    // 1..32
  uint8_t  pulses    = 0;     // 0..steps
  uint8_t  rotation  = 0;     // 0..steps-1
  uint8_t  vel       = 100;
  uint16_t gate      = 50;    // % of one step: 5..100, above = drums ratchet (200/300/400 = 2x..4x),
                              // melodic notes tie over several steps (up to 800 = 8 steps)
  uint8_t  prob      = 100;   // %
  uint8_t  rate      = RATE_8TH; // index into RATE_TICKS: each lane runs at its own step rate
  uint8_t  mutate    = 0;     // 0 = constant · then the lane drifts per cycle, adding with the amount:
                              // rotation (1+), probability (MUT_PROB+), pulses (MUT_PULSES+), steps (MUT_STEPS+)
  Arp      arp       = Arp::Chord;
  uint8_t  noteCount = 0;     // melodic lanes only
  uint8_t  notes[MAX_NOTES] = {};
  uint32_t flips     = 0;     // manual step toggles on top of the generated pattern

  // --- runtime (not part of the lane settings) ---
  uint8_t  arpPos    = 0;     // hits played since start (arp cursor)
  uint8_t  pos       = 0;     // step playing now
  uint8_t  nextPos   = 0;
  int8_t   mRot = 0, mProb = 0, mPulses = 0, mSteps = 0; // mutation offsets around the settings

  static constexpr uint8_t MUT_PROB   = 26;
  static constexpr uint8_t MUT_PULSES = 51;
  static constexpr uint8_t MUT_STEPS  = 76;

  void reset() { *this = EuclidLane{}; }
  void restart() { arpPos = pos = nextPos = 0; mRot = mProb = mPulses = mSteps = 0; }

  // First edit of an untouched lane: start from the global defaults.
  void touch(const EuclidGlobals& g) {
    if (used) return;
    used  = true;
    steps = g.defSteps;
    vel   = g.defVel;
    gate  = g.defGate;
    prob  = g.defProb;
    rate  = g.defRate;
  }

  static int clampi(int v, int lo, int hi) { return v < lo ? lo : (v > hi ? hi : v); }

  // Settings as edited (len) and as currently playing, mutation included (cur*).
  uint8_t len() const { return static_cast<uint8_t>(clampi(steps, 1, 32)); }
  uint8_t curLen() const { return static_cast<uint8_t>(clampi(len() + mSteps, 1, 32)); }
  uint8_t curPulses() const { return pulses ? static_cast<uint8_t>(clampi(pulses + mPulses, 1, curLen())) : 0; }
  uint8_t curRotation() const { int n = curLen(); return static_cast<uint8_t>(((rotation + mRot) % n + n) % n); }
  uint8_t curProb() const { return static_cast<uint8_t>(clampi(prob + mProb, 0, 100)); }

  uint32_t hits() const { return (euclidMask(curLen(), curPulses(), curRotation()) ^ flips) & stepsMask(curLen()); }
  bool hitAt(uint8_t step) const { return (hits() >> (step % curLen())) & 1U; }
  bool isActive() const { return used && !muted && hits() != 0; }

  uint8_t rateTicks() const { return RATE_TICKS[rate % RATE_COUNT]; }

  // Drums: hits per step (gate 200/300/400 = 2x..4x ratchet).
  uint8_t ratchets() const { return gate > 100 ? static_cast<uint8_t>(clampi(gate / 100, 2, 4)) : 1; }

  // Advance one step: returns the step to play now; at the cycle end the lane mutates.
  uint8_t advance(uint32_t& rng) {
    pos = static_cast<uint8_t>(nextPos % curLen());
    nextPos = static_cast<uint8_t>(pos + 1);
    if (nextPos >= curLen()) {
      nextPos = 0;
      mutateCycle(rng);
    }
    return pos;
  }

  // One random-walk step per enabled dimension, each with a chance of `mutate` %. Offsets stay
  // bounded around the settings, so mutate = 0 snaps the lane back to exactly what was edited.
  void mutateCycle(uint32_t& rng) {
    if (mutate == 0) { mRot = mProb = mPulses = mSteps = 0; return; }
    auto roll = [&rng]() { rng = rng * 1664525U + 1013904223U; return static_cast<uint8_t>((rng >> 16) % 100U); };
    auto walk = [&](int8_t& v, int step, int lim) {
      if (roll() >= mutate) return;
      int d = (roll() & 1U) ? step : -step;
      if (v + d > lim || v + d < -lim) d = -d;
      v = static_cast<int8_t>(v + d);
    };
    walk(mRot, 1, 31);
    if (mutate >= MUT_PROB) walk(mProb, 10, 50); else mProb = 0;
    if (mutate >= MUT_PULSES) walk(mPulses, 1, 3); else mPulses = 0;
    if (mutate >= MUT_STEPS) walk(mSteps, 1, 4); else mSteps = 0;
  }

  // True if `step` is the first hit of the lane cycle (gets the accent).
  bool isFirstHit(uint8_t step) const {
    uint32_t h = hits();
    return h != 0 && ((h >> step) & 1U) && (h & ((1UL << step) - 1UL)) == 0;
  }

  // Sorted insert, ignoring duplicates; a full lane drops the new note.
  void addNote(uint8_t note) {
    for (uint8_t i = 0; i < noteCount; ++i) if (notes[i] == note) return;
    if (noteCount >= MAX_NOTES) return;
    uint8_t i = noteCount++;
    while (i > 0 && notes[i - 1] > note) { notes[i] = notes[i - 1]; --i; }
    notes[i] = note;
  }
};

// Notes of a melodic lane for its `ordinal`-th hit: all of them (Chord) or one (arpeggios).
// Returns how many notes were written to `out` (MAX_NOTES capacity).
inline uint8_t arpNotes(const EuclidLane& l, uint32_t ordinal, uint32_t& rng, uint8_t* out) {
  uint8_t n = l.noteCount;
  if (n == 0) return 0;
  if (l.arp == Arp::Chord) {
    for (uint8_t i = 0; i < n; ++i) out[i] = l.notes[i];
    return n;
  }
  uint8_t idx = 0;
  switch (l.arp) {
    case Arp::Up:   idx = static_cast<uint8_t>(ordinal % n); break;
    case Arp::Down: idx = static_cast<uint8_t>(n - 1 - ordinal % n); break;
    case Arp::UpDown: {
      uint32_t period = (n > 1) ? 2U * (n - 1U) : 1U; // 0 1 2 3 2 1 | 0 1 ...
      uint32_t p = ordinal % period;
      idx = static_cast<uint8_t>(p < n ? p : period - p);
      break;
    }
    case Arp::Random:
      rng = rng * 1664525U + 1013904223U;
      idx = static_cast<uint8_t>((rng >> 24) % n);
      break;
    default: break;
  }
  out[0] = l.notes[idx];
  return 1;
}

// Velocity of a hit: lane velocity, first hit of the cycle accented.
inline uint8_t hitVelocity(const EuclidLane& l, uint8_t step, const EuclidGlobals& g) {
  int v = l.vel + (l.isFirstHit(step) ? g.accent : 0);
  return static_cast<uint8_t>(v < 1 ? 1 : (v > 127 ? 127 : v));
}

// Lane gate text: "50%" · drums above 100 % = "2x".."4x" ratchet · melodic = "2.5st" tie length.
inline void formatGate(const EuclidLane& l, bool drums, char* buf, size_t len) {
  if (l.gate <= 100) snprintf(buf, len, "%d%%", l.gate);
  else if (drums) snprintf(buf, len, "%dx", l.ratchets());
  else snprintf(buf, len, "%d.%dst", l.gate / 100, (l.gate % 100) / 10);
}

// Effective probability (0..100) of a lane hit: lane % x global %.
inline uint8_t hitProbability(const EuclidLane& l, const EuclidGlobals& g) {
  return static_cast<uint8_t>((static_cast<uint16_t>(l.curProb()) * g.prob) / 100U);
}

} // namespace mc::seq
