#pragma once
#include <cstdint>

// Pure Euclidean lane engine (no Arduino deps, natively unit-tested).
//
// A track owns LANES independent Euclidean lanes that run next to (never inside) its step pattern:
//   drum track     -> 16 lanes, lane i plays drum voice i (same order as the drum pads)
//   melodic track  ->  8 lanes, each holds a small note set played as a chord or an arpeggio
// Every lane has its own length, pulses, rotation, velocity, gate, probability and manual flips,
// so lanes run polymetrically against each other and against the step pattern.
namespace ux {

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

// Defaults a lane takes when it is first used, plus the probability applied to every lane.
struct EuclidGlobals {
  uint8_t prob     = 100; // global Euclid probability, multiplies each lane's own
  uint8_t accent   = 20;  // velocity added to the first hit of each lane cycle
  uint8_t defSteps = 16;
  uint8_t defVel   = 100;
  uint8_t defGate  = 50;  // % of one step
  uint8_t defProb  = 100;
};

struct EuclidLane {
  static constexpr uint8_t MAX_NOTES = 4;

  bool     used      = false; // false = untouched: shows/takes the global defaults on first edit
  bool     muted     = false;
  uint8_t  steps     = 16;    // 1..32
  uint8_t  pulses    = 0;     // 0..steps
  uint8_t  rotation  = 0;     // 0..steps-1
  uint8_t  vel       = 100;
  uint8_t  gate      = 50;    // % of one step (5..100)
  uint8_t  prob      = 100;   // %
  Arp      arp       = Arp::Chord;
  uint8_t  noteCount = 0;     // melodic lanes only
  uint8_t  notes[MAX_NOTES] = {};
  uint32_t flips     = 0;     // manual step toggles on top of the generated pattern
  uint8_t  arpPos    = 0;     // runtime: hits played since start (arp cursor)

  void reset() { *this = EuclidLane{}; }

  // First edit of an untouched lane: start from the global defaults.
  void touch(const EuclidGlobals& g) {
    if (used) return;
    used  = true;
    steps = g.defSteps;
    vel   = g.defVel;
    gate  = g.defGate;
    prob  = g.defProb;
  }

  uint8_t len() const { return steps < 1 ? 1 : (steps > 32 ? 32 : steps); }
  uint32_t hits() const { return (euclidMask(len(), pulses, rotation) ^ flips) & stepsMask(len()); }
  bool hitAt(uint8_t step) const { return (hits() >> (step % len())) & 1U; }
  bool isActive() const { return used && !muted && hits() != 0; }

  // Position of this lane at global step `stepNum` (lanes of different length drift: polymeter).
  uint8_t posAt(uint32_t stepNum) const { return static_cast<uint8_t>(stepNum % len()); }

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

// Effective probability (0..100) of a lane hit: lane % x global %.
inline uint8_t hitProbability(const EuclidLane& l, const EuclidGlobals& g) {
  return static_cast<uint8_t>((static_cast<uint16_t>(l.prob) * g.prob) / 100U);
}

} // namespace ux
