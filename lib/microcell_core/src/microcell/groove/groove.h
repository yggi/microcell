#pragma once
// The shared groove: what every app of a device that composes by switching (cell-phone) plays
// against, so nothing is out of time or out of key. One clock (tempo, swing, a step a sixteenth),
// one key and scale, one chord loop of four bars. Pure: no Arduino, no heap; the device steps the
// clock from its audio task and reads the rest from anywhere.
#include <cstddef>
#include <cstdint>

namespace mc::groove {

// --- scales: seven notes each, so every degree has a triad ---------------------------------------

enum Scale : uint8_t { MAJOR = 0, MINOR, DORIAN, MIXOLYDIAN, PHRYGIAN, HARMONIC_MINOR, SCALE_COUNT };
static const char* const SCALE_NAMES[SCALE_COUNT] = {"MAJOR", "MINOR", "DORIAN", "MIXOLYDIAN", "PHRYGIAN", "HARMONIC"};
static constexpr uint8_t SCALE_STEPS[SCALE_COUNT][7] = {
    {0, 2, 4, 5, 7, 9, 11}, {0, 2, 3, 5, 7, 8, 10}, {0, 2, 3, 5, 7, 9, 10}, {0, 2, 4, 5, 7, 9, 10},
    {0, 1, 3, 5, 7, 8, 10}, {0, 2, 3, 5, 7, 8, 11},
};
static const char* const KEY_NAMES[12] = {"C", "C#", "D", "Eb", "E", "F", "F#", "G", "Ab", "A", "Bb", "B"};

// --- chords ---------------------------------------------------------------------------------------

enum ChordKind : uint8_t { TRIAD = 0, SEVENTH, SUS4, SUS2, KIND_COUNT };
struct Chord {
  uint8_t degree = 0;  // 0..6, of the scale
  uint8_t kind = TRIAD;
};
static constexpr int LOOP_BARS = 4;
struct ChordLoop {
  Chord bar[LOOP_BARS];
};

struct LoopPreset {
  const char* name;
  ChordLoop loop;
};
// The named loops Options offers; Arcade edits a copy kept in the SIM.
static const LoopPreset LOOPS[] = {
    {"ARCADE", {{{0, TRIAD}, {4, TRIAD}, {5, TRIAD}, {3, TRIAD}}}},          // I V vi IV
    {"NIGHT DRIVE", {{{0, TRIAD}, {5, TRIAD}, {2, TRIAD}, {6, TRIAD}}}},     // i VI III VII
    {"BOSS FIGHT", {{{0, SEVENTH}, {0, SUS4}, {5, TRIAD}, {6, SEVENTH}}}},   // i i VI VII
    {"SUNDAY", {{{0, SEVENTH}, {3, SEVENTH}, {1, SEVENTH}, {4, SEVENTH}}}},  // I IV ii V
};
static constexpr uint8_t LOOP_COUNT = sizeof(LOOPS) / sizeof(LOOPS[0]);

// --- what the apps share --------------------------------------------------------------------------

struct Settings {
  uint8_t bpm = 120;   // 60..200
  uint8_t swing = 50;  // percent of a pair of sixteenths the first takes: 50 straight .. 75 hard
  uint8_t key = 0;     // 0 C .. 11 B
  uint8_t scale = MINOR;
  uint8_t loopPreset = 1;  // the loop it started from (LOOPS); `loop` may since have been edited
  ChordLoop loop = LOOPS[1].loop;
  uint8_t volume = 4;  // master, in 64ths (1/16 is comfortable on the CYD's amplifier)
  uint8_t calls = 1;   // how often the phone rings: 0 never, 1 rarely, 2 often

  void clamp() {
    bpm = bpm < 60 ? 60 : (bpm > 200 ? 200 : bpm);
    swing = swing < 50 ? 50 : (swing > 75 ? 75 : swing);
    key %= 12;
    if (scale >= SCALE_COUNT) scale = MINOR;
    if (loopPreset >= LOOP_COUNT) loopPreset = 0;
    for (auto& c : loop.bar) c.degree %= 7, c.kind = c.kind < KIND_COUNT ? c.kind : uint8_t(TRIAD);
    volume = volume < 1 ? 1 : (volume > 128 ? 128 : volume);
    calls = calls > 2 ? 2 : calls;
  }
};

// The MIDI note of scale degree `degree` (any integer: 7 is the octave above 0) from octave
// `octave` (4: middle C's octave) in the key.
inline int note(const Settings& s, int degree, int octave = 4) {
  int o = degree >= 0 ? degree / 7 : -((-degree + 6) / 7);
  const int d = degree - o * 7;
  return 12 * (octave + 1 + o) + s.key + SCALE_STEPS[s.scale % SCALE_COUNT][d];
}

// A chord's notes (3 or 4) from `octave`, in the key and scale: stacked thirds of the scale, a
// sus replacing the third. Returns how many.
inline int chordNotes(const Settings& s, Chord c, int octave, uint8_t out[4]) {
  const int d = c.degree;
  int n = 0;
  out[n++] = uint8_t(note(s, d, octave));
  if (c.kind == SUS4) out[n++] = uint8_t(note(s, d + 3, octave));
  else if (c.kind == SUS2) out[n++] = uint8_t(note(s, d + 1, octave));
  else out[n++] = uint8_t(note(s, d + 2, octave));
  out[n++] = uint8_t(note(s, d + 4, octave));
  if (c.kind == SEVENTH) out[n++] = uint8_t(note(s, d + 6, octave));
  return n;
}

// A chord's name in the key, e.g. "Cm", "Ab", "Gsus", "Bb7", "Ddim" (at most 6 characters).
inline void chordName(const Settings& s, Chord c, char out[8]) {
  uint8_t ns[4];
  chordNotes(s, c, 4, ns);
  const int root = ns[0] % 12;
  const int third = (ns[1] - ns[0] + 12) % 12, fifth = (ns[2] - ns[0] + 12) % 12;
  const char* r = KEY_NAMES[root];
  int i = 0;
  while (*r) out[i++] = *r++;
  const char* q = "";
  if (c.kind == SUS4) q = "sus";
  else if (c.kind == SUS2) q = "sus2";
  else if (fifth == 6) q = "dim";
  else if (third == 3) q = c.kind == SEVENTH ? "m7" : "m";
  else if (c.kind == SEVENTH) q = (ns[3] - ns[0] + 12) % 12 == 11 ? "M7" : "7";
  while (*q && i < 7) out[i++] = *q++;
  out[i] = 0;
}

// --- the clock --------------------------------------------------------------------------------------

// Steps of a sixteenth, swung: the first of each pair takes swing% of the pair. Counted in
// samples, so the audio task can split its blocks exactly where a step begins.
class Clock {
public:
  explicit Clock(uint32_t sampleRate = 32000) : rate_(sampleRate) {}
  void set(const Settings& s) { bpm_ = s.bpm, swing_ = s.swing; }

  // Samples until the next step begins (at least 1).
  uint32_t untilStep() const { return length(step_) - pos_; }
  // `n` samples go by (n <= untilStep()); true when a new step begins at the end of them.
  bool advance(uint32_t n) {
    pos_ += n;
    if (pos_ < length(step_)) return false;
    pos_ = 0;
    ++step_;
    return true;
  }
  uint32_t step() const { return step_; }  // since the start
  void restart() { step_ = 0, pos_ = 0; }
  // The step's place in the loop: bar 0..3, beat 0..3, sixteenth 0..15 of the bar.
  uint8_t bar() const { return uint8_t((step_ / 16) % LOOP_BARS); }
  uint8_t beat() const { return uint8_t((step_ / 4) % 4); }
  uint8_t sixteenth() const { return uint8_t(step_ % 16); }

  // A step's length in samples: a pair of sixteenths is half a beat.
  uint32_t length(uint32_t step) const {
    const uint32_t pair = uint32_t(uint64_t(rate_) * 30 / bpm_);  // samples in two sixteenths
    const uint32_t first = pair * swing_ / 100;
    return (step & 1) ? pair - first : first;
  }

private:
  uint32_t rate_;
  uint8_t bpm_ = 120, swing_ = 50;
  uint32_t step_ = 0, pos_ = 0;
};

}  // namespace mc::groove
