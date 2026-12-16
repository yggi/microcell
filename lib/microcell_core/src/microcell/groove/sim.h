#pragma once
// A SIM card: a saved groove (the shared settings and every track), as bytes for NVS. Fixed size,
// a magic, a version and a CRC, so a slot that is empty, from another version or damaged reads as
// nothing rather than as noise. Pure.
#include <cstddef>
#include <cstdint>
#include <cstring>

#include "groove.h"
#include "tracks.h"

namespace mc::groove {

static constexpr int SIM_TRACKS = 8;  // six apps today, room for two more
static constexpr int SIM_SLOTS = 5;
static constexpr int SIM_CONTACTS = 9;  // the phone's speed-dial keys 1..9

// A contact on the SIM, as a real phone keeps them there: a number, stored as the bassline it
// dials (BASS steps, see tracks.h).
struct Contact {
  uint8_t used = 0;
  uint8_t pattern[16] = {};
};

struct Sim {
  Settings settings;
  Track tracks[SIM_TRACKS];
  Contact book[SIM_CONTACTS];
};

static constexpr uint32_t SIM_MAGIC = 0x314D4953;  // "SIM1"
static constexpr uint8_t SIM_VERSION = 4;  // 2: each track's knobs; 3: the contacts; 4: each track's two sliders
// magic 4, version 1, settings 16, tracks 8 x 25, contacts 9 x 17, crc 2
static constexpr size_t SIM_TRACK_BYTES = 25;
static constexpr size_t SIM_BYTES = 4 + 1 + 16 + SIM_TRACKS * SIM_TRACK_BYTES + SIM_CONTACTS * 17 + 2;
// a version 3 SIM (no sliders) is still read
static constexpr size_t SIM_BYTES_V3 = 4 + 1 + 16 + SIM_TRACKS * 23 + SIM_CONTACTS * 17 + 2;

inline uint16_t crc16(const uint8_t* p, size_t n) {
  uint16_t c = 0xFFFF;
  for (size_t i = 0; i < n; ++i) {
    c ^= uint16_t(p[i] << 8);
    for (int b = 0; b < 8; ++b) c = (c & 0x8000) ? uint16_t((c << 1) ^ 0x1021) : uint16_t(c << 1);
  }
  return c;
}

inline void pack(const Sim& sim, uint8_t out[SIM_BYTES]) {
  size_t i = 0;
  for (int k = 0; k < 4; ++k) out[i++] = uint8_t(SIM_MAGIC >> (8 * k));
  out[i++] = SIM_VERSION;
  const Settings& s = sim.settings;
  out[i++] = s.bpm, out[i++] = s.swing, out[i++] = s.key, out[i++] = s.scale, out[i++] = s.loopPreset;
  for (const Chord& c : s.loop.bar) out[i++] = c.degree, out[i++] = c.kind;
  out[i++] = s.volume, out[i++] = s.calls, out[i++] = 0;  // 16 in all
  for (const Track& t : sim.tracks) {
    out[i++] = t.level, out[i++] = t.mute, out[i++] = t.sound;
    for (uint8_t v : t.pattern) out[i++] = v;
    for (uint8_t v : t.knob) out[i++] = v;
    for (uint8_t v : t.slide) out[i++] = v;
  }
  for (const Contact& c : sim.book) {
    out[i++] = c.used;
    for (uint8_t v : c.pattern) out[i++] = v;
  }
  const uint16_t c = crc16(out, i);
  out[i++] = uint8_t(c), out[i++] = uint8_t(c >> 8);
}

// False, and `sim` untouched, unless the `n` bytes are a SIM of this version (or of version 3,
// its sliders then as the presets have them).
inline bool unpack(const uint8_t* in, size_t n, Sim& sim) {
  if (n < 5) return false;
  uint32_t magic = 0;
  for (int k = 0; k < 4; ++k) magic |= uint32_t(in[k]) << (8 * k);
  const bool v3 = in[4] == 3;
  const size_t size = v3 ? SIM_BYTES_V3 : SIM_BYTES;
  if (magic != SIM_MAGIC || (in[4] != SIM_VERSION && !v3) || n != size) return false;
  if (crc16(in, size - 2) != uint16_t(in[size - 2] | (in[size - 1] << 8))) return false;
  Sim r;
  size_t i = 5;
  Settings& s = r.settings;
  s.bpm = in[i++], s.swing = in[i++], s.key = in[i++], s.scale = in[i++], s.loopPreset = in[i++];
  for (Chord& c : s.loop.bar) c.degree = in[i++], c.kind = in[i++];
  s.volume = in[i++], s.calls = in[i++];
  i += 1;
  for (Track& t : r.tracks) {
    t.level = in[i++], t.mute = in[i++], t.sound = in[i++];
    for (uint8_t& v : t.pattern) v = in[i++];
    for (uint8_t& v : t.knob) v = in[i++];
    if (!v3)
      for (uint8_t& v : t.slide) v = in[i++];
  }
  for (Contact& c : r.book) {
    c.used = in[i++] ? 1 : 0;
    for (uint8_t& v : c.pattern) v = in[i++];
  }
  s.clamp();
  sim = r;
  return true;
}
inline bool unpack(const uint8_t in[SIM_BYTES], Sim& sim) { return unpack(in, SIM_BYTES, sim); }

// A new SIM: every voice empty (no steps, the lab's wheels without pegs), the shared defaults,
// and four contacts a new phone knows. The handset starts with one at every power-on.
inline Sim freshSim() {
  Sim sim;
  sim.tracks[NOISE].mute = 1;  // the modem waits to be let in
  for (int m = 0; m < OFFICE_MACHINES; ++m) sim.tracks[OFFICE].pattern[8 + m] = OFFICE_PACE_DEFAULT;
  for (int v = 0; v < KNOBS; ++v) sim.tracks[DRUMS].knob[v] = wheel(0, wheelTurn(DRUM_WHEELS[v]));
  static const uint8_t BOOK[4][16] = {
      {1, 0, 1, 0x88, 0, 1, 0x45, 0, 1, 0, 1, 0x88, 0, 3, 0x44, 0},           // octave jumps
      {0x81, 0x41, 3, 0, 5, 0x44, 0x83, 0, 1, 0x41, 7, 0, 0x85, 0x44, 3, 0},  // acid, slides
      {1, 1, 0, 1, 0, 0x81, 0, 1, 5, 5, 0, 5, 0, 0x85, 0, 4},                 // pumping
      {0x81, 0, 0, 1, 0, 0, 5, 0, 0x81, 0, 0, 1, 0, 0x46, 0x45, 0},           // a mate: easy, a slide home
  };
  for (int k = 0; k < 4; ++k) sim.book[k].used = 1, memcpy(sim.book[k].pattern, BOOK[k], 16);
  return sim;
}

// The five SIM slots as a new phone has them: a groove each, to load from Options and play over.
// A slot saved to holds the saved groove instead.
static const char* const SIM_NAMES[SIM_SLOTS] = {"NIGHT DRIVE", "ARCADE", "BOSS FIGHT", "SUNDAY", "DIAL-UP"};
inline Sim presetSim(int slot) {
  struct Preset {
    uint8_t bpm, swing, key, scale, loop;
    uint8_t sounds[ROLE_COUNT];
    uint8_t wheels[KNOBS];
    uint8_t bass[16], chords[16], melody[16], arps[16], noise[16], office[16];
    bool modem;
  };
  static const Preset P[SIM_SLOTS] = {
      {96, 50, 9, MINOR, 1, {0, 0, 0, 0, 0, 0, 0}, {0x40, 0x24, 0x80, 0x00},
       {1, 0, 0, 1, 0, 0, 8, 0, 1, 0, 0, 1, 0, 5, 0, 0}, {1, 2, 2, 2, 2, 2, 2, 2, 2, 2, 2, 2, 2, 2, 2, 2},
       {3, 0, 0, 2, 0, 0, 1, 0, 0, 0, 2, 0, 3, 0, 0, 0}, {1, 0, 2, 3, 0, 2, 4, 0, 3, 0, 2, 3, 0, 5, 0, 4},
       {}, {0, 8, 2, 8, 0, 8, 2, 8, 1, 1, 1, 1, 0, 0, 0, 0}, false},
      {112, 54, 0, MAJOR, 0, {1, 2, 0, 0, 0, 0, 0}, {0x40, 0x24, 0xB0, 0x1A},
       {1, 0, 8, 0, 1, 0, 8, 0, 5, 0, 0x85, 0, 6, 0, 0x45, 0}, {1, 0, 0, 1, 0, 0, 1, 0, 0, 0, 1, 0, 0, 1, 0, 0},
       {1, 0, 2, 0, 3, 0, 4, 0, 3, 0, 2, 0, 1, 0, 0, 0}, {}, {},
       {0, 2, 0, 2, 0, 2, 0, 2, 0, 1, 2, 1, 0, 0, 0, 0}, false},
      {124, 50, 4, HARMONIC_MINOR, 2, {0, 2, 2, 2, 0, 0, 2}, {0x60, 0x23, 0xC0, 0x31},
       {0x81, 0x41, 1, 0, 0x81, 0x41, 2, 0, 0x81, 0x41, 1, 0, 0x88, 0x47, 0x46, 0x45}, {1, 0, 0, 0, 0, 0, 0, 0, 1, 0, 0, 0, 1, 0, 1, 0},
       {4, 0, 0, 0, 3, 0, 0, 0, 2, 0, 0, 3, 0, 0, 4, 0}, {1, 2, 3, 4, 3, 2, 1, 2, 1, 2, 3, 4, 5, 4, 3, 2}, {},
       {1, 0, 1, 2, 1, 0, 1, 2, 0, 0, 0, 0, 0, 0, 0, 0}, false},
      {88, 60, 5, MAJOR, 3, {1, 0, 1, 1, 1, 0, 0}, {0x30, 0x22, 0x60, 0x00},
       {1, 0, 0, 0, 5, 0, 0, 0, 1, 0, 0, 3, 0, 0, 5, 0}, {1, 2, 2, 2, 2, 2, 2, 2, 2, 2, 2, 2, 2, 2, 2, 2},
       {0, 0, 3, 0, 0, 2, 0, 0, 0, 0, 3, 0, 4, 0, 0, 0}, {1, 0, 0, 3, 0, 0, 2, 0, 0, 4, 0, 0, 3, 0, 0, 0}, {},
       {4, 0, 4, 2, 4, 0, 4, 2, 3, 3, 3, 3, 0, 0, 0, 0}, false},
      {100, 52, 2, DORIAN, 1, {0, 1, 1, 2, 1, 0, 1}, {0x40, 0x14, 0x90, 0x22},
       {1, 0, 1, 0, 0, 1, 0, 0x87, 1, 0, 1, 0, 0, 0x85, 0x44, 0}, {1, 0, 0, 0, 0, 0, 1, 0, 0, 0, 0, 0, 1, 0, 0, 0},
       {2, 0, 0, 3, 0, 0, 1, 0, 2, 0, 0, 0, 0, 0, 0, 0}, {1, 3, 0, 2, 4, 0, 3, 5, 0, 4, 6, 0, 5, 0, 3, 0},
       {3, 0, 0, 0, 1, 1, 0, 1, 2, 0, 0, 0, 1, 0, 1, 1}, {1, 0, 4, 2, 9, 0, 4, 2, 1, 1, 1, 1, 0, 0, 0, 0}, true},
  };
  Sim sim = freshSim();
  if (slot < 0 || slot >= SIM_SLOTS) return sim;
  const Preset& p = P[slot];
  Settings& st = sim.settings;
  st.bpm = p.bpm, st.swing = p.swing, st.key = p.key, st.scale = p.scale, st.loopPreset = p.loop, st.loop = LOOPS[p.loop].loop;
  for (int t = 0; t < ROLE_COUNT; ++t) sim.tracks[t].sound = p.sounds[t];
  memcpy(sim.tracks[DRUMS].knob, p.wheels, KNOBS);
  wheelsPattern(sim.tracks[DRUMS].knob, sim.tracks[DRUMS].pattern);
  memcpy(sim.tracks[BASS].pattern, p.bass, 16), memcpy(sim.tracks[CHORDS].pattern, p.chords, 16);
  memcpy(sim.tracks[MELODY].pattern, p.melody, 16), memcpy(sim.tracks[ARPS].pattern, p.arps, 16);
  memcpy(sim.tracks[NOISE].pattern, p.noise, 16), memcpy(sim.tracks[OFFICE].pattern, p.office, 16);
  sim.tracks[NOISE].mute = p.modem ? 0 : 1;
  return sim;
}

}  // namespace mc::groove
