#pragma once
#include <cmath>
#include <cstdint>
#include <cstring>

#include "../sig/curve.h"

namespace mc::route {

// ============================================================================
// What a device declares about its inputs and routes, beside its controls (controls.h):
//
//   inputs  the signals its input modules publish on the bus, each with a stable id
//           ("pad.1", "joy.x", "enc.turn"), never reused, in a fixed order (a route names its
//           source by index, so new inputs go at the end).
//   routes  where signals go: a control (set, stepped or modulated), or MIDI out (note, CC,
//           14-bit NRPN, pitch bend, poly or channel pressure). The table in the firmware is the
//           default; a host edits the live table (SysEx 30..35) and the device keeps it in NVS.
//
// Pure, zero-heap: declarations are static data, a route a 20-byte value.
// ============================================================================

enum Kind : uint8_t {
  KIND_UNIPOLAR = 0,  // 0..1: a pot, a fader, pressure
  KIND_BIPOLAR,       // -1..1: a joystick axis, a centred knob
  KIND_GATE,          // 0 or 1 with a gate: a button
  KIND_RELATIVE,      // steps (+/-) a turn: an encoder
  KIND_PAD,           // a gate with a velocity, a note and a pressure (value 0..1): a touch pad, a key
  KIND_COUNT
};

struct InputDecl {
  const char* id;
  const char* label;
  Kind kind;
};

enum Target : uint8_t {
  T_NONE = 0,
  T_CONTROL,           // sets a control (number: its NRPN) to lo..hi of its range; a relative
                       // source steps it instead
  T_MOD,               // adds lo..hi (fractions of the range, -1..1) to a control, summed over routes
  T_CC,                // MIDI CC (number) 0..127 over lo..hi
  T_CC_RELATIVE,       // MIDI CC (number) as relative steps, 64 +/- n (a relative source)
  T_NRPN,              // MIDI NRPN (number) 14-bit over lo..hi
  T_BEND,              // MIDI pitch bend over lo..hi (0.5 the centre)
  T_NOTE,              // MIDI note on/off by the gate (number: the note, or NOTE_FROM_SIGNAL)
  T_POLY_PRESSURE,     // MIDI poly pressure on the gate's note, over lo..hi
  T_CHANNEL_PRESSURE,  // MIDI channel pressure over lo..hi
  T_COUNT
};

static constexpr uint8_t NO_SOURCE = 0x7F;
static constexpr uint16_t NOTE_FROM_SIGNAL = 0x3FFF;  // the note the device gave the signal

enum RouteFlag : uint8_t {
  ROUTE_ON = 1 << 0,  // off: kept but silent
};

struct Route {
  uint8_t source = NO_SOURCE;  // index into the device's inputs
  Target target = T_NONE;
  uint16_t number = 0;         // control NRPN, CC, NRPN or note number (0..16383)
  uint8_t channel = 1;         // MIDI channel 1..16
  float lo = 0.0f;             // -1..1: the output at the source's minimum
  float hi = 1.0f;             // -1..1: the output at its maximum
  sig::Curve curve = sig::CURVE_LIN;
  float amount = 0.0f;         // the curve's amount, 0..1
  uint8_t flags = ROUTE_ON;

  bool empty() const { return source == NO_SOURCE || target == T_NONE; }
  bool on() const { return !empty() && (flags & ROUTE_ON); }
  bool toMidi() const { return target >= T_CC; }
};

inline const char* kindName(Kind k) {
  static const char* const N[KIND_COUNT] = {"unipolar", "bipolar", "gate", "relative", "pad"};
  return k < KIND_COUNT ? N[k] : "unipolar";
}
inline const char* targetName(Target t) {
  static const char* const N[T_COUNT] = {"none", "control", "mod", "cc", "cc_relative", "nrpn",
                                         "bend", "note", "poly_pressure", "channel_pressure"};
  return t < T_COUNT ? N[t] : "none";
}
inline const char* curveName(sig::Curve c) {
  static const char* const N[sig::CURVE_COUNT] = {"lin", "exp", "log", "s"};
  return c < sig::CURVE_COUNT ? N[c] : "lin";
}

// The source's value (0..1, or -1..1 when bipolar) through the route's curve to lo..hi.
inline float mapValue(const Route& r, float x, bool bipolar) {
  if (bipolar) {
    float s = sig::shapeBipolar(sig::clamp(x, -1.0f, 1.0f), r.curve, r.amount);
    return r.lo + (r.hi - r.lo) * (s + 1.0f) * 0.5f;
  }
  return r.lo + (r.hi - r.lo) * sig::shape(x, r.curve, r.amount);
}

// ---------------------------------------------------------------- the wire and NVS form
// A route as 12 bytes of 7 bits (SysEx carries it as it is; NVS keeps the same bytes):
//   source, target, number (u14), channel (1..16), lo (u14), hi (u14), curve, amount (0..127), flags
// lo and hi are -1..1 as 8192 +/- 8191, so 0 is exact.
static constexpr uint8_t ROUTE_BYTES = 12;

inline uint16_t unitToU14(float v) {
  v = sig::clamp(v, -1.0f, 1.0f);
  return static_cast<uint16_t>(8192 + std::lround(v * 8191.0f));
}
inline float u14ToUnit(uint16_t w) {
  return sig::clamp((static_cast<float>(w & 0x3FFF) - 8192.0f) / 8191.0f, -1.0f, 1.0f);
}

inline void encode(const Route& r, uint8_t out[ROUTE_BYTES]) {
  uint16_t lo = unitToU14(r.lo), hi = unitToU14(r.hi);
  out[0] = r.source & 0x7F;
  out[1] = r.target & 0x7F;
  out[2] = (r.number >> 7) & 0x7F;
  out[3] = r.number & 0x7F;
  out[4] = r.channel & 0x7F;
  out[5] = (lo >> 7) & 0x7F;
  out[6] = lo & 0x7F;
  out[7] = (hi >> 7) & 0x7F;
  out[8] = hi & 0x7F;
  out[9] = r.curve & 0x7F;
  out[10] = static_cast<uint8_t>(std::lround(sig::clamp01(r.amount) * 127.0f));
  out[11] = r.flags & 0x7F;
}

// False when a byte is out of range (the route is left as it was).
inline bool decode(const uint8_t* in, Route& r) {
  for (uint8_t i = 0; i < ROUTE_BYTES; ++i) if (in[i] & 0x80) return false;
  if (in[1] >= T_COUNT || in[9] >= sig::CURVE_COUNT) return false;
  if (in[4] < 1 || in[4] > 16) return false;
  Route d;
  d.source = in[0];
  d.target = static_cast<Target>(in[1]);
  d.number = static_cast<uint16_t>((in[2] << 7) | in[3]);
  d.channel = in[4];
  d.lo = u14ToUnit(static_cast<uint16_t>((in[5] << 7) | in[6]));
  d.hi = u14ToUnit(static_cast<uint16_t>((in[7] << 7) | in[8]));
  d.curve = static_cast<sig::Curve>(in[9]);
  d.amount = in[10] / 127.0f;
  d.flags = in[11];
  r = d;
  return true;
}

// FNV-1a over the inputs' ids in order: stored routes are only loaded onto the inputs they
// were made for.
inline uint32_t inputsHash(const InputDecl* inputs, uint8_t count) {
  uint32_t h = 2166136261u;
  for (uint8_t i = 0; i < count; ++i) {
    for (const char* s = inputs[i].id; s && *s; ++s) h = (h ^ static_cast<uint8_t>(*s)) * 16777619u;
    h = (h ^ 0u) * 16777619u;
  }
  return h;
}

}  // namespace mc::route
