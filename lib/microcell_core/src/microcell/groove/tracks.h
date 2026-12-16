#pragma once
// A track: one app's part of the shared groove, its level, mute, sound and a pattern of 16 steps,
// and what a step of it plays on its chip. Until an app's own screen exists, its track plays the
// pattern below (a demo of its role), so the shell already composes a groove by mixing. Pure.
#include <cstdint>
#include <cstring>

#include "../seq/euclid.h"

#include "groove.h"

namespace mc::groove {

enum Role : uint8_t { BASS = 0, CHORDS, DRUMS, MELODY, ARPS, NOISE, OFFICE, ROLE_COUNT };
static const char* const ROLE_NAMES[ROLE_COUNT] = {"BASS", "CHORDS", "DRUMS", "MELODY", "ARPS", "NOISE", "OFFICE"};
// Voices a role's chip uses (docs/cell-phone.md); NOISE and OFFICE play on synths of their own
// (the device's line and office sounds), not on a chip.
static constexpr uint8_t ROLE_VOICES[ROLE_COUNT] = {1, 3, 3, 2, 2, 0, 0};

// The office: four machines, each with eight steps of its own and its own pace (sixteenths a
// step), so they phase against each other and the bar. In an OFFICE track, pattern[0..7] are the
// steps (bit i: machine i), pattern[8..11] each machine's pace as an index of OFFICE_PACES.
static constexpr int OFFICE_MACHINES = 4, OFFICE_STEPS = 8;
static constexpr uint8_t OFFICE_PACES[6] = {1, 2, 3, 4, 6, 8};
static constexpr uint8_t OFFICE_PACE_COUNT = 6, OFFICE_PACE_DEFAULT = 1;  // an eighth: the eight steps are a bar
inline int officePace(const uint8_t pattern[16], int machine) {
  const uint8_t i = pattern[8 + machine];
  return OFFICE_PACES[i < OFFICE_PACE_COUNT ? i : OFFICE_PACE_DEFAULT];
}
// The step machine `m` is on at `step` (sixteenths from the start), or -1 between its steps.
inline int officeStep(const uint8_t pattern[16], int machine, uint32_t step) {
  const int pace = officePace(pattern, machine);
  return step % uint32_t(pace) ? -1 : int((step / uint32_t(pace)) % OFFICE_STEPS);
}

// Drum bits in a DRUMS step, and the General MIDI notes the chip's kits answer to.
static constexpr uint8_t KICK = 1, SNARE = 2, HAT = 4, ZAP = 8;
static constexpr uint8_t DRUM_NOTES[4] = {36, 38, 42, 60};

static constexpr int KNOBS = 4;
struct Track {
  uint8_t level = 32;  // 0..64 (half to start)
  uint8_t mute = 0;
  uint8_t sound = 0;   // the role's sound (a chip preset, see soundPreset)
  uint8_t pattern[16] = {};
  // the app's own macros, 128 the sound as its preset has it (the phone: cutoff, resonance,
  // filter envelope, decay)
  uint8_t knob[KNOBS] = {128, 128, 128, 128};
  // two sliders, 128 the preset's value (the lab: the Tesla coils, the kit's pitch and decay)
  static constexpr int SLIDES = 2;
  uint8_t slide[SLIDES] = {128, 128};
};

// The lab's machine: the drum track's knobs are its four peg wheels, one a voice (KICK, SNARE,
// HAT, ZAP in that order), each Euclidean: its pegs (0..15) in the high nibble, how far it is
// turned (0..15 steps) in the low one. The pattern follows from them.
static constexpr uint8_t WHEELS_UNSET = 128;  // knobs never set: the machine was never opened
static constexpr uint8_t DRUM_WHEELS[KNOBS] = {0x40, 0x24, 0xB0, 0x1A};  // 4 kicks, 2 snares, 11 hats, 1 zap
inline constexpr uint8_t wheel(int pegs, int turn) { return uint8_t((pegs & 15) << 4 | (turn & 15)); }
inline constexpr int wheelPegs(uint8_t w) { return w >> 4; }
inline constexpr int wheelTurn(uint8_t w) { return w & 15; }
// Which drum each part plays: the high nibble of the pattern's steps 0..3 (step v for part v),
// kept when the wheels change; 0 the part's own drum. The hammer: kick, low tom, high tom, crash;
// the vent: snare, clap, open hat, low tom; the coils: hat, open hat, crash, clap; the tanks: the
// kit's twelve effects.
static constexpr int DRUM_VARIANTS[KNOBS] = {4, 4, 4, 12};
inline uint8_t drumNote(const uint8_t pattern[16], int part) {
  static const uint8_t NOTES[3][4] = {{36, 41, 48, 49}, {38, 39, 46, 45}, {42, 46, 49, 39}};
  const int v = (pattern[part] >> 4) % DRUM_VARIANTS[part];
  return part < 3 ? NOTES[part][v] : uint8_t(60 + v);
}
inline void setDrumVariant(uint8_t pattern[16], int part, int variant) {
  pattern[part] = uint8_t((pattern[part] & 0x0F) | (variant % DRUM_VARIANTS[part]) << 4);
}
inline void wheelsPattern(const uint8_t knob[KNOBS], uint8_t pattern[16]) {
  for (int i = 0; i < 16; ++i) pattern[i] = uint8_t(i < KNOBS ? pattern[i] & 0xF0 : 0);  // the parts' drums stay
  for (int v = 0; v < KNOBS; ++v) {
    const uint32_t mask = mc::seq::euclidMask(16, uint8_t(wheelPegs(knob[v])), uint8_t(wheelTurn(knob[v])));
    for (int i = 0; i < 16; ++i)
      if (mask >> i & 1) pattern[i] = uint8_t(pattern[i] | (1 << v));
  }
}

// What a step holds, by role:
//   BASS    0 rest (the note stops), 1..14 the chord's root + (v - 1) scale degrees; +0x80 an
//           accent, +0x40 a slide (the note before is held under it: legato, gliding)
//   CHORDS  0 nothing, 1 strike the bar's chord (voiced close), 2 let it ring on, 3..7 one tone of
//           it, broken (3 the lowest, upward)
//   DRUMS   KICK | SNARE | HAT | ZAP (the low nibble; steps 0..3's high nibble: the parts' drums)
//   MELODY  0 rest, 1..4 the chord's tone v - 1, an octave up
//   ARPS    0 rest (or an echo, by knob 2), 1..12 a rung of the chord's ladder (see arpNote)
//   NOISE   0 rest, 1 a burst, 2 a long one
//   OFFICE  see above: eight steps of four machines, and their paces
inline void demoPattern(Role r, uint8_t out[16]) {
  static const uint8_t P[ROLE_COUNT][16] = {
      {1, 0, 1, 8, 0, 1, 0, 3, 1, 0, 8, 1, 0, 5, 8, 0},
      {1, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0},
      {KICK | HAT, 0, HAT, 0, SNARE | HAT, 0, HAT, KICK, KICK | HAT, 0, HAT | ZAP, 0, SNARE | HAT, 0, HAT, HAT},
      {3, 0, 0, 2, 0, 0, 1, 0, 0, 0, 2, 0, 3, 0, 0, 0},
      {1, 2, 3, 4, 0, 3, 2, 0, 1, 2, 3, 5, 0, 4, 0, 3},
      {0, 0, 0, 0, 0, 0, 0, 0, 2, 0, 0, 0, 0, 0, 1, 0},
      {1 | 8, 0, 4, 2, 1, 2, 4 | 8, 0, 1, 1, 1, 1, 0, 0, 0, 0},  // bin, stamp, stapler, shredder; paces 1/8
  };
  for (int i = 0; i < 16; ++i) out[i] = P[r][i];
}

// The chip preset a role's sound number picks: melody presets (chip/presets.h order) for the
// pitched roles, rhythm kits for DRUMS.
inline uint8_t soundPreset(Role r, uint8_t sound) {
  static const uint8_t M[ROLE_COUNT][3] = {
      {6, 6, 2},     // BASS: (the phone's own DTMF line, not a chip), SID Filter Bass, Triangle Bass
      {7, 4, 10},    // CHORDS: PWM Strings, C64 Chord Arp, Power Fifths
      {0, 1, 5},     // DRUMS: NES, C64, Amiga crunch kits
      {0, 8, 5},     // MELODY: NES Lead, Game Boy Wave, SID Sync Lead
      {1, 9, 11},    // ARPS: Square Echo, Ring Bell, 1-bit Beeper (the jets' PROP, JET, ROCKET)
      {3, 11, 9},    // NOISE: Periodic Bass, 1-bit Beeper, Ring Bell
      {0, 1, 2},     // OFFICE: its own rooms (the office sounds' variants), not a chip preset
  };
  return M[r][sound % 3];
}

// A chord voiced close: each tone moved by octaves into middle C's octave (60..71) and sorted, so
// one chord moves to the next by steps, the way a player's hand would (voice leading), not by
// the root's leaps. Returns how many (3, or 4 for a seventh).
inline int voicedChord(const Settings& s, Chord c, uint8_t out[4]) {
  uint8_t ns[4];
  const int n = chordNotes(s, c, 4, ns);
  for (int i = 0; i < n; ++i) {
    int v = ns[i];
    while (v >= 72) v -= 12;
    while (v < 60) v += 12;
    out[i] = uint8_t(v);
    for (int j = i; j > 0 && out[j] < out[j - 1]; --j) {
      const uint8_t t = out[j];
      out[j] = out[j - 1], out[j - 1] = t;
    }
  }
  return n;
}

// The jets' arp: a step's value is a rung of the chord's ladder (1 its root an octave up, then
// each chord tone above it), so a line written once follows every chord. Knob 2 is how the gaps
// between the steps are filled: PLAIN, BOUNCE (every other note an octave up) or ECHO (a rest
// repeats the note two steps back, softer), as the NES composers faked a delay.
enum ArpMotion : uint8_t { PLAIN = 0, BOUNCE, ECHO };
inline ArpMotion arpMotion(const Track& t) { return ArpMotion(t.knob[2] * 3 / 256); }
inline uint8_t arpNote(const uint8_t ns[4], int n, int rung) { return uint8_t(ns[rung % n] + 12 * (1 + rung / n)); }

// What one step of a track plays, into anything with noteOn(note, vel), noteOff(note),
// hit(note, vel) and allNotesOff() (a chip, or a recorder in tests). `step` counts from the start.
template <class Out>
inline void play(Role r, const Track& t, const Settings& s, uint32_t step, Out& out) {
  const uint8_t v = t.pattern[step % 16];
  const Chord chord = s.loop.bar[(step / 16) % LOOP_BARS];
  uint8_t ns[4];
  const int n = chordNotes(s, chord, 4, ns);
  switch (r) {
    case BASS:
      if (!(v & 0x3F)) {
        out.allNotesOff();
        return;
      }
      if (!(v & 0x40)) out.allNotesOff();
      out.noteOn(uint8_t(note(s, chord.degree + ((v & 0x3F) - 1), 2)), (v & 0x80) ? 127 : 96);
      return;
    case CHORDS: {  // 1 strikes the chord, 2 holds it (struck again on a bar's one), 3..7 a tone of it broken
      uint8_t vs[4];
      const int vn = voicedChord(s, chord, vs);
      if (v == 1 || (step % 16 == 0 && v == 2)) {
        out.allNotesOff();
        for (int i = 0; i < vn; ++i) out.noteOn(vs[i], vn > 3 ? 70 : 80);
      } else if (v >= 3 && v <= 7) {
        out.allNotesOff();
        const int k = v - 3;
        out.noteOn(uint8_t(vs[k % vn] + 12 * (k / vn)), 84);
      }
      return;
    }
    case DRUMS:
      for (int i = 0; i < 4; ++i)
        if (v >> i & 1) out.hit(drumNote(t.pattern, i), i == 2 ? 70 : 110);
      return;
    case MELODY:
      if (!v) return;
      out.allNotesOff();
      out.noteOn(uint8_t(ns[(v - 1) % n] + 12), 90);
      return;
    case ARPS: {
      const ArpMotion m = arpMotion(t);
      if (!v) {  // the echo of the note two steps back
        const uint8_t back = t.pattern[(step + 14) % 16];
        if (m == ECHO && back && back <= 12) out.allNotesOff(), out.noteOn(arpNote(ns, n, back - 1), 40);
        return;
      }
      out.allNotesOff();
      const int rung = (v - 1) % 12;
      out.noteOn(uint8_t(arpNote(ns, n, rung) + (m == BOUNCE && step % 2 ? 12 : 0)), 72);
      return;
    }
    case OFFICE:  // a machine's hit is note 0..3
      for (int m = 0; m < OFFICE_MACHINES; ++m) {
        const int i = officeStep(t.pattern, m, step);
        if (i >= 0 && (t.pattern[i] >> m & 1)) out.hit(uint8_t(m), 100);
      }
      return;
    case NOISE:
      if (!v) return;
      out.allNotesOff();
      out.noteOn(uint8_t(note(s, chord.degree, v == 2 ? 3 : 5)), v == 2 ? 60 : 50);
      return;
    default:
      return;
  }
}

}  // namespace mc::groove
