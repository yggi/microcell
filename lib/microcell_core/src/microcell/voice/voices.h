#pragma once
#include <cstdint>

#include "../midi.h"
#include "gear.h"

namespace mc::voice {

// ============================================================================
// Voices: where notes and sound go. A device adds its output ports, each with the gear on it, and
// declares its routes: a route is a named set of ports ("SAM", "EXT", "A+C"), what a track, a loop's
// bus or a key plays on. Everything that plays (a sequencer, a loop, the keys) sends by route and
// channel; a sound parameter goes out as each port's gear spells it. Ports are sent to in the order
// they were added. Also kept: each route's and channel's last note, decaying, for pad flashes and
// meters. Pure, zero-heap.
// ============================================================================

using Mask = uint8_t;  // bit i = port i

struct Route {
  const char* shortName;  // 3-4 letters, for a pad or an encoder cell
  const char* name;
  Mask ports;
};

// The sink a note source writes to: a route (an index into the device's routes) and a message.
class Sink {
public:
  virtual ~Sink() = default;
  virtual void play(uint8_t route, const MidiMsg& m) = 0;
};

class Voices : public Sink {
public:
  static constexpr uint8_t MAX_PORTS = 8;
  static constexpr uint8_t MAX_ROUTES = 8;

  // Returns the port's index, or -1 when full.
  int addPort(MidiOut& out, Gear* gear = nullptr) {
    if (portCount >= MAX_PORTS) return -1;
    ports[portCount] = &out;
    gears[portCount] = gear ? gear : &gmGear();
    return portCount++;
  }

  void setRoutes(const Route* table, uint8_t count) {
    routes = table;
    routeCount = count > MAX_ROUTES ? MAX_ROUTES : count;
  }

  uint8_t routeTotal() const { return routeCount; }
  const Route& route(uint8_t r) const { return routes[r < routeCount ? r : 0]; }
  const char* routeShortName(uint8_t r) const { return routeCount ? route(r).shortName : ""; }
  const char* routeName(uint8_t r) const { return routeCount ? route(r).name : ""; }
  bool reaches(uint8_t r, uint8_t port) const { return routeCount && (route(r).ports & (1u << port)); }

  // More ports a route's channel also plays on (a track doubled onto other gear: a brain's "also"), after its
  // processors, as each port's gear spells it. Cleared and laid again whenever a track's route, channel or also changes.
  void clearAlso() {
    for (auto& r : also)
      for (auto& c : r) c = 0;
  }
  void addAlso(uint8_t r, uint8_t ch, Mask m) { also[r & (MAX_ROUTES - 1)][(ch - 1) & 0x0F] |= m; }
  Mask alsoOf(uint8_t r, uint8_t ch) const { return also[r & (MAX_ROUTES - 1)][(ch - 1) & 0x0F]; }

  uint8_t portTotal() const { return portCount; }
  MidiOut& port(uint8_t p) { return *ports[p]; }
  bool portActive(uint8_t p, uint32_t nowMs, uint32_t winMs = 120) const {
    return p < portCount && ports[p]->isActive(nowMs, winMs);
  }

  // --- Sink ---
  void play(uint8_t r, const MidiMsg& m) override {
    switch (m.type()) {
      case 0x90:
        if (m.data2 > 0) noteOn(r, m.channel(), m.data1, m.data2);
        else noteOff(r, m.channel(), m.data1, 0);
        return;
      case 0xC0: program(r, m.channel(), 0, m.data1); return;
      default: send(r, m); return;
    }
  }

  // The device's clock in milliseconds, which note-ons are stamped with (activity).
  void setClock(uint32_t (*msFn)()) { clockMs = msFn; }

  void noteOn(uint8_t r, uint8_t ch, uint8_t note, uint8_t vel) {
    if (vel > 0) markNote(r, ch, vel, clockMs ? clockMs() : 0);
    send(r, MidiMsg::noteOn(ch, note, vel));
  }
  void noteOff(uint8_t r, uint8_t ch, uint8_t note, uint8_t vel = 0) { send(r, MidiMsg::noteOff(ch, note, vel)); }
  void cc(uint8_t r, uint8_t ch, uint8_t ctrl, uint8_t v) { send(r, MidiMsg::cc(ch, ctrl, v)); }
  void pitchBend(uint8_t r, uint8_t ch, uint8_t lsb, uint8_t msb) { send(r, MidiMsg::pitchBend(ch, lsb, msb)); }
  void channelPressure(uint8_t r, uint8_t ch, uint8_t p) { send(r, MidiMsg::channelPressure(ch, p)); }

  void program(uint8_t r, uint8_t ch, uint8_t bank, uint8_t prog) {
    forPorts(r, ch, [&](uint8_t p) { gears[p]->program(*ports[p], ch, bank, prog); });
  }
  void tone(uint8_t r, uint8_t ch, Tone t, uint8_t v) {
    forPorts(r, ch, [&](uint8_t p) { gears[p]->tone(*ports[p], ch, t, v); });
  }
  // Portamento: CC 5 (time) when on, then CC 65.
  void glide(uint8_t r, uint8_t ch, bool on, uint8_t time) {
    if (on) cc(r, ch, 5, time & 0x7F);
    cc(r, ch, 65, on ? 127 : 0);
  }

  // What a route's notes pass first, where a device has processors before its gear: `fn` takes a note on, a note off
  // or a key's pressure (true: it is the processor's, and goes no further). What the processors play comes back by past().
  void before(bool (*fn)(void*, uint8_t route, const MidiMsg& m), void* ctx) { beforeFn = fn, beforeCtx = ctx; }

  void send(uint8_t r, const MidiMsg& m) {
    const uint8_t type = m.type();
    if (beforeFn && (type == 0x80 || type == 0x90 || type == 0xA0) && beforeFn(beforeCtx, r, m)) return;
    past(r, m);
  }
  // Straight to the route's gear, past the processors
  void past(uint8_t r, const MidiMsg& m) {
    forPorts(r, m.status < 0xF0 ? m.channel() : 0, [&](uint8_t p) {
      if (gears[p]->pass(m)) ports[p]->send(m);
    });
  }

  void panic() {
    for (uint8_t p = 0; p < portCount; ++p) ports[p]->panic();
  }

  // Decaying note-on activity (0..127) of a route and channel: `decay` maps (velocity, age) to a level.
  template <typename Decay>
  uint8_t noteActivity(uint8_t r, uint8_t ch, uint32_t atMs, Decay&& decay) const {
    uint8_t ri = r & (MAX_ROUTES - 1), c = static_cast<uint8_t>((ch - 1) & 0x0F);
    return decay(lastVel[ri][c], atMs - lastMs[ri][c]);
  }

private:
  MidiOut* ports[MAX_PORTS] = {};
  Gear* gears[MAX_PORTS] = {};
  uint8_t portCount = 0;
  const Route* routes = nullptr;
  uint8_t routeCount = 0;
  uint32_t (*clockMs)() = nullptr;
  bool (*beforeFn)(void*, uint8_t, const MidiMsg&) = nullptr;
  void* beforeCtx = nullptr;
  Mask also[MAX_ROUTES][16] = {};
  volatile uint8_t lastVel[MAX_ROUTES][16] = {};
  volatile uint32_t lastMs[MAX_ROUTES][16] = {};

  void markNote(uint8_t r, uint8_t ch, uint8_t vel, uint32_t atMs) {
    uint8_t ri = r & (MAX_ROUTES - 1), c = static_cast<uint8_t>((ch - 1) & 0x0F);
    lastVel[ri][c] = vel;
    lastMs[ri][c] = atMs;
  }

  template <typename Fn>
  void forPorts(uint8_t r, uint8_t ch, Fn&& fn) {  // ch 0: none (a system message)
    if (!routeCount) return;
    const Mask m = route(r).ports | (ch ? alsoOf(r, ch) : 0);
    for (uint8_t p = 0; p < portCount; ++p)
      if (m & (1u << p)) fn(p);
  }
};

}  // namespace mc::voice
