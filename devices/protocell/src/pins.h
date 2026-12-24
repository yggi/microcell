#pragma once
// What the free pins play: each a note (its strike the velocity, its pressure polyphonic aftertouch; how near a hand is
// before that, the same message while no note is held, which a bowed or blown instrument plays by) or a controller (how
// near, how firm), from its contact (lib microcell/sig/contact.h). CC 70 to 77 are the instrument's knobs, 7 the
// volume, as from a host. While a kit is loaded a pin's note is one of its drums (drumNote). Pure; sensing.h reads the pins.
#include <microcell/midi.h>
#include <microcell/route/router.h>
#include <microcell/sig/approach.h>
#include <microcell/sig/contact.h>

#include <algorithm>
#include <cmath>

#include "board.h"
#include "controls.h"

namespace protocell::pins {

// How far a hold moves a pin's reading, in percent of its rest (its range is a logarithm); 0 while nothing has shown it
inline uint16_t percentOf(const mc::sig::Contact::Found& f) {
  if (!f.times()) return 0;
  const float p = 100 * (f.falls && f.way == mc::sig::Way::Resistance ? 1 - std::exp(-f.range()) : std::exp(f.range()) - 1);
  return static_cast<uint16_t>(std::min(16383.0f, p + 0.5f));
}

// A pin as it is set
struct Setup {
  uint8_t plays = PLAYS_OFF, number = 0;
};

// The note of a kit's `drum`th drum (from 1), of the `count` it answers to; round again past its last, so every pin
// sounds on a small kit. -1: it has none.
inline int drumNote(int drum, const uint8_t* notes, int count) { return count > 0 && drum > 0 ? notes[(drum - 1) % count] : -1; }

class Player {
public:
  static constexpr uint32_t GAP_MS = 10;    // between two values of one pin
  static constexpr float DEAD = 0.02f;      // a controller's rest: wandering stays under it
  static constexpr float NEAR = 0.3f;       // a hand leaving its note is gone once it is further off than this
  static constexpr float FAINT = 0.02f;     // and one coming is nowhere until it is nearer than this
  static constexpr uint8_t SOFTEST = 24;    // the lightest strike's velocity: heard, if only just

  // After every reading: the signal's state, how near a hand is (sig/approach.h), `events` in; messages out
  template <typename Send>
  void update(const mc::sig::Contact& s, float hand, uint8_t events, const Setup& set, uint32_t nowMs, Send&& send) {
    if (set.plays != was.plays || set.number != was.number) letGo(send), was = set, value = 0;
    if (set.plays == PLAYS_NOTE) {
      if (events & mc::sig::TOUCH_ON) {
        letGo(send);  // (and what the hand did by it before)
        note = set.number, pressure = 0, away = false, atMs = nowMs;
        send(mc::MidiMsg::noteOn(1, set.number, velocityOf(s.velocity())));
      } else if (events & mc::sig::TOUCH_OFF) {
        letGo(send);
      } else if (note >= 0) {
        const uint8_t p = seven(s.pressure());
        if (differs(p, pressure) && nowMs - atMs >= GAP_MS) {
          pressure = p, atMs = nowMs;
          send(mc::MidiMsg{0, 0xA0, static_cast<uint8_t>(note), p});
        }
      } else if (!s.open()) {
        away = away || hand < NEAR;  // (a hand leaving its note does nothing on its way)
        const uint8_t p = seven(!away || hand < FAINT ? 0 : hand);
        if (p != near && (!p || differs(p, near)) && nowMs - atMs >= GAP_MS) {
          near = p, atMs = nowMs;
          send(mc::MidiMsg{0, 0xA0, set.number, p});
        }
      }
    } else if (set.plays == PLAYS_CC) {
      const float a = s.amount();
      const uint8_t v = seven(a < DEAD ? 0 : (a - DEAD) / (1 - DEAD));
      // (its ends always, between them two steps: one is the reading's wandering)
      if (v != value && nowMs - atMs >= GAP_MS && (v == 0 || v == 127 || differs(v, value))) {
        value = v, atMs = nowMs;
        send(mc::MidiMsg::cc(1, set.number, v));
      }
    }
  }
  // The note it holds ended: the pin is about to be read for something else
  template <typename Send>
  void letGo(Send&& send) {
    if (note >= 0) send(mc::MidiMsg::noteOff(1, static_cast<uint8_t>(note)));
    else if (near) send(mc::MidiMsg{0, 0xA0, was.number, 0});
    note = -1, near = 0;
  }

  static uint8_t velocityOf(float v) { return static_cast<uint8_t>(SOFTEST + mc::sig::clamp01(v) * (127 - SOFTEST) + 0.5f); }

private:
  Setup was;
  int note = -1;
  uint8_t pressure = 0, value = 0, near = 0;
  bool away = true;  // no hand by it since its last note
  uint32_t atMs = 0;

  static uint8_t seven(float v) { return static_cast<uint8_t>(mc::sig::clamp01(v) * 127 + 0.5f); }
  static bool differs(uint8_t a, uint8_t b) { return a > b ? a - b >= 2 : b - a >= 2; }
};

// How near a hand is to a pin: its zone's (sig/approach.h), or beside a pin that is touched, where the rest of that hand
// is near them all, only what the contact takes for about to touch. So too with the zone turned off (`reach` 0), or a pin
// not read by touch, which feels nothing from afar.
inline float handBy(const mc::sig::Contact& s, float zone, bool others, float reach) {
  if (!others && reach > 0 && (s.ways() & 1 << static_cast<int>(mc::sig::Way::Touch))) return zone;
  return s.proximity() < Player::NEAR ? 0 : s.proximity();
}

// What else the pins move, by the routes a host has set: each a pad of the bus, its value the hold's pressure (a
// controller's: how near). A table that changed is taken up unheard: a route speaks once its pin is pressed.
class Routed {
public:
  static constexpr uint32_t GAP_MS = 12;  // between two values of one route

  explicit Routed(const mc::route::RouteTable& t) : table(t), router(t) {}

  void update(uint8_t pin, const mc::sig::Contact& s, uint8_t events, const Setup& set) {
    if (events & mc::sig::TOUCH_ON) bus.gateOn(pin, s.velocity(), set.number);
    if (events & mc::sig::TOUCH_OFF) bus.gateOff(pin);
    if (bus.at(pin).gate) bus.set(pin, set.plays == PLAYS_CC ? s.amount() : s.pressure());
  }
  // The pins let go without a touch's end: read anew, or for something else
  void letGo() {
    for (uint8_t i = 0; i < bus.size(); ++i) bus.gateOff(i);
  }
  void letGo(int pin) { bus.gateOff(static_cast<uint8_t>(pin)); }
  void process(mc::route::Sink& to, uint32_t nowMs) {
    if (seen != table.revision()) {
      seen = table.revision();
      Unheard nobody(to);
      return router.process(bus, nobody);
    }
    if (nowMs - atMs < GAP_MS) return;
    atMs = nowMs;
    router.process(bus, to);
  }

private:
  // (but the end of a note a route holds is heard)
  struct Unheard : mc::route::Sink {
    explicit Unheard(mc::route::Sink& s) : to(s) {}
    void setControl(uint16_t, float) override {}
    void stepControl(uint16_t, int) override {}
    void modulate(uint16_t, float) override {}
    void midi(const mc::MidiMsg& m) override {
      if (m.isNoteOff()) to.midi(m);
    }
    mc::route::Sink& to;
  };
  const mc::route::RouteTable& table;
  mc::route::Bus bus{INPUTS, INPUT_COUNT};
  mc::route::Router router;
  int32_t seen = -1;
  uint32_t atMs = 0;
};
static_assert(INPUT_COUNT == board::PAD_COUNT, "an input for every free pin");

// The pins as a controller on a computer: their messages on its channel, a key's pressure as the instrument there wants
// it. A note ends on the channel it began on, and ends too where the pins have been turned away from the computer since.
class Controller {
public:
  // A Player's message of pin `pin`; `on`: the pins play the computer now
  template <typename Send>
  void take(int pin, const mc::MidiMsg& m, bool on, uint8_t channel, uint8_t pressure, Send&& send) {
    Key& k = keys[pin];
    if (m.isNoteOff()) {
      if (k.note >= 0) send(mc::MidiMsg::noteOff(k.channel, static_cast<uint8_t>(k.note)));
      k = Key{};
    } else if (!on) {
      return;
    } else if (m.isNoteOn()) {
      k = {m.data1, channel, 0};
      send(mc::MidiMsg::noteOn(channel, m.data1, m.data2));
    } else if (m.isCc()) {
      send(mc::MidiMsg::cc(channel, m.data1, m.data2));
    } else if (k.note >= 0 && pressure == PRESSURE_KEY) {
      send(mc::MidiMsg{0, static_cast<uint8_t>(0xA0 | mc::MidiMsg::chNib(k.channel)), static_cast<uint8_t>(k.note), m.data2});
    } else if (k.note >= 0 && pressure == PRESSURE_CHANNEL) {
      // (one for all the keys: the firmest one's)
      k.pressure = m.data2;
      uint8_t most = 0;
      for (const Key& x : keys)
        if (x.note >= 0 && x.channel == k.channel && x.pressure > most) most = x.pressure;
      send(mc::MidiMsg::channelPressure(k.channel, most));
    }
  }

private:
  struct Key {
    int note = -1;
    uint8_t channel = 1, pressure = 0;
  };
  Key keys[board::PAD_COUNT];
};

}  // namespace protocell::pins
