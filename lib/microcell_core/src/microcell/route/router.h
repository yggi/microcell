#pragma once
#include <cmath>
#include <cstdint>
#include <cstring>

#include "../midi.h"
#include "bus.h"
#include "decl.h"

namespace mc::route {

// ============================================================================
// The live route table and the router that plays it.
//
//   RouteTable  up to MAX_ROUTES routes: the device's defaults, edited by a host, saved to and
//               loaded from bytes (NVS), refused when the inputs they were made for changed.
//   Router      reads what is pending on the bus and sends it where the table says, through a
//               Sink: controls set, stepped or modulated (modulation summed per control), MIDI
//               sent only when its value on the wire changes. Pure.
// ============================================================================

class RouteTable {
public:
  static constexpr uint8_t MAX_ROUTES = 32;
  static constexpr uint8_t BLOB_MAGIC0 = 'R', BLOB_MAGIC1 = 'T', BLOB_VERSION = 1;
  static constexpr size_t BLOB_HEADER = 8;  // magic(2) version(1) count(1) inputsHash(4)
  static constexpr size_t BLOB_MAX = BLOB_HEADER + MAX_ROUTES * ROUTE_BYTES;

  RouteTable(const InputDecl* in, uint8_t inCount, const Route* defs, uint8_t defCount)
      : inputs(in), inputCount(inCount), defaults(defs), defaultCount(defCount) {
    reset();
  }

  uint8_t size() const { return count; }
  const Route& at(uint8_t i) const { return r[i]; }
  uint16_t revision() const { return rev; }

  void reset() {
    count = 0;
    for (uint8_t i = 0; i < defaultCount && count < MAX_ROUTES; ++i) if (valid(defaults[i])) r[count++] = defaults[i];
    ++rev;
  }

  // A route at `index`: replaces one, or appends at index == size(). An empty route (source
  // NO_SOURCE or target T_NONE) removes the one at index. False when out of range or invalid.
  bool set(uint8_t index, const Route& route) {
    if (route.empty()) {
      if (index >= count) return false;
      for (uint8_t i = index; i + 1 < count; ++i) r[i] = r[i + 1];
      --count;
      ++rev;
      return true;
    }
    if (!valid(route) || index > count || index >= MAX_ROUTES) return false;
    r[index] = route;
    if (index == count) ++count;
    ++rev;
    return true;
  }

  bool valid(const Route& route) const {
    if (route.empty() || route.source >= inputCount || route.target >= T_COUNT) return false;
    if (route.channel < 1 || route.channel > 16) return false;
    if (route.number > 0x3FFF) return false;
    if ((route.target == T_CC || route.target == T_CC_RELATIVE) && route.number > 127) return false;
    if (route.target == T_NOTE && route.number > 127 && route.number != NOTE_FROM_SIGNAL) return false;
    if (route.target == T_POLY_PRESSURE && route.number > 127 && route.number != NOTE_FROM_SIGNAL) return false;
    return true;
  }

  // Bytes for NVS: a header naming the inputs (by hash) and the routes as on the wire.
  size_t save(uint8_t* out, size_t cap) const {
    size_t need = BLOB_HEADER + static_cast<size_t>(count) * ROUTE_BYTES;
    if (cap < need) return 0;
    uint32_t h = inputsHash(inputs, inputCount);
    out[0] = BLOB_MAGIC0; out[1] = BLOB_MAGIC1; out[2] = BLOB_VERSION; out[3] = count;
    out[4] = static_cast<uint8_t>(h >> 24); out[5] = static_cast<uint8_t>(h >> 16);
    out[6] = static_cast<uint8_t>(h >> 8); out[7] = static_cast<uint8_t>(h);
    for (uint8_t i = 0; i < count; ++i) encode(r[i], out + BLOB_HEADER + i * ROUTE_BYTES);
    return need;
  }

  // Loads saved bytes; false (the table unchanged) when they don't fit these inputs.
  bool load(const uint8_t* in, size_t len) {
    if (len < BLOB_HEADER || in[0] != BLOB_MAGIC0 || in[1] != BLOB_MAGIC1 || in[2] != BLOB_VERSION) return false;
    uint8_t n = in[3];
    uint32_t h = (static_cast<uint32_t>(in[4]) << 24) | (static_cast<uint32_t>(in[5]) << 16) |
                 (static_cast<uint32_t>(in[6]) << 8) | in[7];
    if (n > MAX_ROUTES || len < BLOB_HEADER + static_cast<size_t>(n) * ROUTE_BYTES) return false;
    if (h != inputsHash(inputs, inputCount)) return false;
    Route tmp[MAX_ROUTES];
    for (uint8_t i = 0; i < n; ++i) {
      if (!decode(in + BLOB_HEADER + i * ROUTE_BYTES, tmp[i]) || !valid(tmp[i])) return false;
    }
    for (uint8_t i = 0; i < n; ++i) r[i] = tmp[i];
    count = n;
    ++rev;
    return true;
  }

private:
  const InputDecl* inputs;
  uint8_t inputCount;
  const Route* defaults;
  uint8_t defaultCount;
  Route r[MAX_ROUTES];
  uint8_t count = 0;
  uint16_t rev = 0;
};

// Where routed values go. The device implements it: controls through its control table (by
// NRPN), MIDI to its outputs.
class Sink {
public:
  virtual ~Sink() = default;
  // A control set to `normalized` (0..1 of its range).
  virtual void setControl(uint16_t nrpn, float normalized) = 0;
  // A control stepped by `steps` (its own step: 1 for int and enum, a fine step for float).
  virtual void stepControl(uint16_t nrpn, int steps) = 0;
  // The summed modulation on a control: -1..1 of its range, added to its set value.
  virtual void modulate(uint16_t nrpn, float amount) = 0;
  virtual void midi(const MidiMsg& m) = 0;
};

class Router {
public:
  explicit Router(const RouteTable& t) : table(t) {}

  // Routes everything pending on the bus, then clears it.
  void process(Bus& bus, Sink& sink) {
    if (seenRev != table.revision()) {
      changed(sink);
      // Every value goes out again on the new table (steps and gates are events, not state).
      for (uint8_t i = 0; i < bus.size(); ++i) {
        if (bus.decl(i).kind != KIND_RELATIVE) bus.slot(i).pending |= P_CHANGED;
      }
    }
    for (uint8_t i = 0; i < bus.size(); ++i) {
      Signal& s = bus.slot(i);
      uint8_t p = s.pending;
      if (!p) continue;
      bool on = p & P_ON, off = p & P_OFF;
      // Both since the last routing: the gate's state says which came last.
      if (on && off && s.gate) {
        routeGate(bus, i, false, sink);
        routeGate(bus, i, true, sink);
        routeValue(bus, i, sink);
      } else {
        if (on) routeGate(bus, i, true, sink);
        if ((p & P_CHANGED) || on) routeValue(bus, i, sink);
        if (off) routeGate(bus, i, false, sink);
      }
      s.pending = 0;
      s.steps = 0;
    }
  }

  // Note-offs for every note the router holds (panic, or before the table changes).
  void releaseAll(Sink& sink) {
    for (uint8_t k = 0; k < RouteTable::MAX_ROUTES; ++k) {
      if (held[k] == NONE) continue;
      sink.midi(MidiMsg::noteOff(heldCh[k], held[k]));
      held[k] = NONE;
    }
  }

private:
  static constexpr uint8_t NONE = 0xFF;
  static constexpr int32_t UNSENT = -1;

  const RouteTable& table;
  uint16_t seenRev = 0xFFFF;
  int32_t last[RouteTable::MAX_ROUTES];
  float mod[RouteTable::MAX_ROUTES] = {};
  uint16_t modNrpn[RouteTable::MAX_ROUTES] = {};
  uint8_t held[RouteTable::MAX_ROUTES];
  uint8_t heldCh[RouteTable::MAX_ROUTES] = {};

  // The table changed: held notes are released, modulation taken off, the wire forgotten.
  void changed(Sink& sink) {
    if (seenRev != 0xFFFF) {
      releaseAll(sink);
      for (uint8_t k = 0; k < RouteTable::MAX_ROUTES; ++k) {
        if (mod[k] != 0.0f) sink.modulate(modNrpn[k], 0.0f);
      }
    } else {
      for (uint8_t k = 0; k < RouteTable::MAX_ROUTES; ++k) held[k] = NONE;
    }
    for (uint8_t k = 0; k < RouteTable::MAX_ROUTES; ++k) { last[k] = UNSENT; mod[k] = 0.0f; }
    seenRev = table.revision();
  }

  static uint8_t noteOf(const Route& r, const Signal& s) {
    return r.number == NOTE_FROM_SIGNAL ? s.note : static_cast<uint8_t>(r.number & 0x7F);
  }
  static uint8_t to7(float v) { return static_cast<uint8_t>(std::lround(sig::clamp01(v) * 127.0f)); }
  static uint16_t to14(float v) { return static_cast<uint16_t>(std::lround(sig::clamp01(v) * 16383.0f)); }

  void routeGate(Bus& bus, uint8_t src, bool on, Sink& sink) {
    const Signal& s = bus.at(src);
    for (uint8_t k = 0; k < table.size(); ++k) {
      const Route& r = table.at(k);
      if (!r.on() || r.source != src || r.target != T_NOTE) continue;
      if (held[k] != NONE) { sink.midi(MidiMsg::noteOff(heldCh[k], held[k])); held[k] = NONE; }
      if (on) {
        uint8_t n = noteOf(r, s);
        uint8_t v = to7(s.velocity);
        sink.midi(MidiMsg::noteOn(r.channel, n, v ? v : 1));
        held[k] = n;
        heldCh[k] = r.channel;
      }
    }
  }

  void routeValue(Bus& bus, uint8_t src, Sink& sink) {
    const Signal& s = bus.at(src);
    const bool bip = bus.bipolar(src);
    const bool rel = bus.decl(src).kind == KIND_RELATIVE;
    for (uint8_t k = 0; k < table.size(); ++k) {
      const Route& r = table.at(k);
      if (!r.on() || r.source != src) continue;
      if (rel) {
        if (s.steps == 0) continue;
        if (r.target == T_CONTROL) sink.stepControl(r.number, s.steps);
        else if (r.target == T_CC_RELATIVE) {
          int v = 64 + s.steps;
          v = v < 1 ? 1 : (v > 127 ? 127 : v);
          sink.midi(MidiMsg::cc(r.channel, static_cast<uint8_t>(r.number), static_cast<uint8_t>(v)));
        }
        continue;
      }
      float v = mapValue(r, s.value, bip);
      switch (r.target) {
        case T_CONTROL:
          if (changedTo(k, to14(v))) sink.setControl(r.number, sig::clamp01(v));
          break;
        case T_MOD: {
          mod[k] = sig::clamp(v, -1.0f, 1.0f);
          modNrpn[k] = r.number;
          float sum = 0.0f;
          for (uint8_t j = 0; j < table.size(); ++j) {
            const Route& o = table.at(j);
            if (o.on() && o.target == T_MOD && o.number == r.number) sum += mod[j];
          }
          sink.modulate(r.number, sig::clamp(sum, -1.0f, 1.0f));
          break;
        }
        case T_CC:
          if (changedTo(k, to7(v))) sink.midi(MidiMsg::cc(r.channel, static_cast<uint8_t>(r.number), to7(v)));
          break;
        case T_NRPN: {
          uint16_t w = to14(v);
          if (!changedTo(k, w)) break;
          sink.midi(MidiMsg::cc(r.channel, 99, static_cast<uint8_t>((r.number >> 7) & 0x7F)));
          sink.midi(MidiMsg::cc(r.channel, 98, static_cast<uint8_t>(r.number & 0x7F)));
          sink.midi(MidiMsg::cc(r.channel, 6, static_cast<uint8_t>(w >> 7)));
          sink.midi(MidiMsg::cc(r.channel, 38, static_cast<uint8_t>(w & 0x7F)));
          break;
        }
        case T_BEND: {
          uint16_t w = to14(v);
          if (changedTo(k, w)) sink.midi(MidiMsg::pitchBend(r.channel, static_cast<uint8_t>(w & 0x7F), static_cast<uint8_t>(w >> 7)));
          break;
        }
        case T_POLY_PRESSURE: {
          if (!s.gate) break;  // pressure belongs to a held note
          uint8_t p = to7(v);
          if (!changedTo(k, p)) break;
          MidiMsg m;
          m.status = static_cast<uint8_t>(0xA0 | MidiMsg::chNib(r.channel));
          m.data1 = noteOf(r, s);
          m.data2 = p;
          sink.midi(m);
          break;
        }
        case T_CHANNEL_PRESSURE:
          if (changedTo(k, to7(v))) sink.midi(MidiMsg::channelPressure(r.channel, to7(v)));
          break;
        default: break;
      }
    }
  }

  bool changedTo(uint8_t k, int32_t w) {
    if (last[k] == w) return false;
    last[k] = w;
    return true;
  }
};

}  // namespace mc::route
