#pragma once
// What the free pins play: each a note (its strike the velocity, its pressure polyphonic aftertouch) or a controller (how
// near, how firm), from its touch signal (lib microcell/sig/self_touch.h). CC 70 to 77 are the instrument's knobs, 7 the
// volume, as from a host. While a kit is loaded a pin's note is one of its drums (drumNote). Pure; sensing.h reads the pins.
#include <microcell/midi.h>
#include <microcell/sig/self_touch.h>

#include "board.h"
#include "controls.h"

namespace protocell::pins {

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
  static constexpr uint8_t SOFTEST = 24;    // the lightest strike's velocity: heard, if only just

  // After every reading: `events` and the signal's state in, messages out
  template <typename Send>
  void update(const mc::sig::SelfTouch& s, uint8_t events, const Setup& set, uint32_t nowMs, Send&& send) {
    if (set.plays != was.plays || set.number != was.number) letGo(send), was = set, value = 0;
    if (set.plays == PLAYS_NOTE) {
      if (events & mc::sig::TOUCH_ON) {
        letGo(send);
        note = set.number, pressure = 0, atMs = nowMs;
        send(mc::MidiMsg::noteOn(1, set.number, velocityOf(s.velocity())));
      } else if (events & mc::sig::TOUCH_OFF) {
        letGo(send);
      } else if (note >= 0) {
        const uint8_t p = seven(s.pressure());
        if (differs(p, pressure) && nowMs - atMs >= GAP_MS) {
          pressure = p, atMs = nowMs;
          send(mc::MidiMsg{0, 0xA0, static_cast<uint8_t>(note), p});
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
    note = -1;
  }

  static uint8_t velocityOf(float v) { return static_cast<uint8_t>(SOFTEST + mc::sig::clamp01(v) * (127 - SOFTEST) + 0.5f); }

private:
  Setup was;
  int note = -1;
  uint8_t pressure = 0, value = 0;
  uint32_t atMs = 0;

  static uint8_t seven(float v) { return static_cast<uint8_t>(mc::sig::clamp01(v) * 127 + 0.5f); }
  static bool differs(uint8_t a, uint8_t b) { return a > b ? a - b >= 2 : b - a >= 2; }
};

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
