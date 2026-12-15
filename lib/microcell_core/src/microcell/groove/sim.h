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
static constexpr int SIM_SLOTS = 4;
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
static constexpr uint8_t SIM_VERSION = 3;  // 2: each track's knobs; 3: the contacts
// magic 4, version 1, settings 16, tracks 8 x 23, contacts 9 x 17, crc 2
static constexpr size_t SIM_BYTES = 4 + 1 + 16 + SIM_TRACKS * 23 + SIM_CONTACTS * 17 + 2;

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
  }
  for (const Contact& c : sim.book) {
    out[i++] = c.used;
    for (uint8_t v : c.pattern) out[i++] = v;
  }
  const uint16_t c = crc16(out, i);
  out[i++] = uint8_t(c), out[i++] = uint8_t(c >> 8);
}

// False, and `sim` untouched, unless the bytes are a SIM of this version.
inline bool unpack(const uint8_t in[SIM_BYTES], Sim& sim) {
  uint32_t magic = 0;
  for (int k = 0; k < 4; ++k) magic |= uint32_t(in[k]) << (8 * k);
  if (magic != SIM_MAGIC || in[4] != SIM_VERSION) return false;
  if (crc16(in, SIM_BYTES - 2) != uint16_t(in[SIM_BYTES - 2] | (in[SIM_BYTES - 1] << 8))) return false;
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
  }
  for (Contact& c : r.book) {
    c.used = in[i++] ? 1 : 0;
    for (uint8_t& v : c.pattern) v = in[i++];
  }
  s.clamp();
  sim = r;
  return true;
}

// The groove a new phone starts with: the defaults, every role's demo pattern, three contacts.
inline Sim freshSim() {
  Sim sim;
  for (int r = 0; r < ROLE_COUNT; ++r) demoPattern(Role(r), sim.tracks[r].pattern);
  sim.tracks[NOISE].mute = 1;  // the modem waits to be let in
  memcpy(sim.tracks[DRUMS].knob, DRUM_WHEELS, KNOBS);  // the lab's machine as it was left
  wheelsPattern(sim.tracks[DRUMS].knob, sim.tracks[DRUMS].pattern);
  static const uint8_t BOOK[3][16] = {
      {1, 0, 1, 0x88, 0, 1, 0x45, 0, 1, 0, 1, 0x88, 0, 3, 0x44, 0},           // octave jumps
      {0x81, 0x41, 3, 0, 5, 0x44, 0x83, 0, 1, 0x41, 7, 0, 0x85, 0x44, 3, 0},  // acid, slides
      {1, 1, 0, 1, 0, 0x81, 0, 1, 5, 5, 0, 5, 0, 0x85, 0, 4},                 // pumping
  };
  for (int k = 0; k < 3; ++k) sim.book[k].used = 1, memcpy(sim.book[k].pattern, BOOK[k], 16);
  return sim;
}

}  // namespace mc::groove
