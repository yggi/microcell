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
inline void wheelsPattern(const uint8_t knob[KNOBS], uint8_t pattern[16]) {
  memset(pattern, 0, 16);
  for (int v = 0; v < KNOBS; ++v) {
    const uint32_t mask = mc::seq::euclidMask(16, uint8_t(wheelPegs(knob[v])), uint8_t(wheelTurn(knob[v])));
    for (int i = 0; i < 16; ++i)
      if (mask >> i & 1) pattern[i] = uint8_t(pattern[i] | (1 << v));
  }
}

// What a step holds, by role:
//   BASS    0 rest (the note stops), 1..14 the chord's root + (v - 1) scale degrees; +0x80 an
//           accent, +0x40 a slide (the note before is held under it: legato, gliding)
//   CHORDS  0 nothing, 1 strike the bar's chord, 2 let it ring on
//   DRUMS   KICK | SNARE | HAT | ZAP
//   MELODY  0 rest, 1..4 the chord's tone v - 1, an octave up
//   ARPS    0 rest, 1 the next note of the chord's arpeggio (its shape and span: knobs 2 and 3)
//   NOISE   0 rest, 1 a burst, 2 a long one
//   OFFICE  see above: eight steps of four machines, and their paces
inline void demoPattern(Role r, uint8_t out[16]) {
  static const uint8_t P[ROLE_COUNT][16] = {
      {1, 0, 1, 8, 0, 1, 0, 3, 1, 0, 8, 1, 0, 5, 8, 0},
      {1, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0},
      {KICK | HAT, 0, HAT, 0, SNARE | HAT, 0, HAT, KICK, KICK | HAT, 0, HAT | ZAP, 0, SNARE | HAT, 0, HAT, HAT},
      {3, 0, 0, 2, 0, 0, 1, 0, 0, 0, 2, 0, 3, 0, 0, 0},
      {1, 1, 1, 1, 0, 1, 1, 0, 1, 1, 1, 1, 0, 1, 0, 1},
      {0, 0, 0, 0, 0, 0, 0, 0, 2, 0, 0, 0, 0, 0, 1, 0},
      {1 | 8, 0, 4, 2, 1, 2, 4 | 8, 0, 1, 1, 1, 1, 0, 0, 0, 0},  // bin, stamp, stapler, shredder; paces 1/8
  };
  for (int i = 0; i < 16; ++i) out[i] = P[r][i];
}

// The chip preset a role's sound number picks: melody presets (chip/presets.h order) for the
// pitched roles, rhythm kits for DRUMS.
inline uint8_t soundPreset(Role r, uint8_t sound) {
  static const uint8_t M[ROLE_COUNT][3] = {
      {6, 2, 3},     // BASS: SID Filter Bass, Triangle Bass, Periodic Bass
      {7, 4, 10},    // CHORDS: PWM Strings, C64 Chord Arp, Power Fifths
      {0, 1, 5},     // DRUMS: NES, C64, Amiga crunch kits
      {0, 8, 5},     // MELODY: NES Lead, Game Boy Wave, SID Sync Lead
      {1, 9, 11},    // ARPS: Square Echo, Ring Bell, 1-bit Beeper (the jets' PROP, JET, ROCKET)
      {3, 11, 9},    // NOISE: Periodic Bass, 1-bit Beeper, Ring Bell
      {0, 1, 2},     // OFFICE: its own rooms (the office sounds' variants), not a chip preset
  };
  return M[r][sound % 3];
}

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
    case CHORDS:
      if (v == 1 || (step % 16 == 0 && v)) {
        out.allNotesOff();
        for (int i = 0; i < n && i < 3; ++i) out.noteOn(ns[i], 80);
      }
      return;
    case DRUMS:
      for (int i = 0; i < 4; ++i)
        if (v >> i & 1) out.hit(DRUM_NOTES[i], i == 2 ? 70 : 110);
      return;
    case MELODY:
      if (!v) return;
      out.allNotesOff();
      out.noteOn(uint8_t(ns[(v - 1) % n] + 12), 90);
      return;
    case ARPS: {  // knob 2 the arp's shape, knob 3 its span (128 each as built: up, two octaves)
      if (!v) return;
      out.allNotesOff();
      const int len = n * (1 + t.knob[3] * 3 / 256);
      int i;
      switch (t.knob[2] * 4 / 256) {
        case 0: i = len - 1 - int(step % uint32_t(len)); break;  // down
        case 1: {                                                 // up and down
          const int p = len > 1 ? 2 * len - 2 : 1, k = int(step % uint32_t(p));
          i = k < len ? k : p - k;
          break;
        }
        case 2: i = int(step % uint32_t(len)); break;                   // up
        default: i = int((step * 5 + step / 3) % uint32_t(len)); break;  // leaping
      }
      out.noteOn(uint8_t(ns[i % n] + 12 * (1 + i / n)), 70);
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
