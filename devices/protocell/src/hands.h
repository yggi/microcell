#pragma once
// The pins as strikes and gestures before an instrument (lib microcell/keys/strikes.h), instead of a note each: pin 7 is
// the first degree of its scale, pin 13 the seventh, whatever notes the pins are set to. The firmest press and the nearest
// hand lift a knob each of that instrument for as long as they last. The midi task's. Pure.
#include <microcell/keys/strikes.h>

#include "board.h"
#include "controls.h"

namespace protocell {

class Hands {
public:
  static_assert(mc::keys::Stack::KEYS == board::PAD_COUNT, "a degree for every pin");
  mc::keys::Strikes strikes;
  uint8_t pressKnob = 1, nearKnob = 4;  // from 1; 0: none

  // Another scale: what is held is let go, ringing on, since its tones are others now
  template <typename Play, typename Lift>
  void scale(const mc::keys::Stack::Scale& s, Play&& play, Lift&& lift) {
    if (strikes.stack.scale == s) return;
    if (on) strikes.letGo(to(play)), field.clear(), lifts(0, 0, lift);
    strikes.stack.scale = s;
  }
  // The channel they play, 0: none
  uint8_t channel() const { return on; }

  // Every millisecond, before the pins' messages: `ch` the channel to be played now (0: the pins are plain notes).
  // `play` takes messages, `lift(channel, knob, value)` a knob's lift, the knob from 0
  template <typename Play, typename Lift>
  void run(uint8_t ch, uint32_t nowMs, Play&& play, Lift&& lift) {
    if (ch != on) {
      if (on) strikes.letGo(to(play)), field.clear(), lifts(0, 0, lift);
      on = ch;
    }
    if (!on) return;
    strikes.run(nowMs, field.press(), to(play));
    lifts(pressKnob, nearKnob, lift);
  }
  // Pin `pin`'s message; false where it is none of theirs
  template <typename Play>
  bool take(int pin, const mc::MidiMsg& m, uint32_t nowMs, Play&& play) {
    if (!on || (!m.isNoteOn() && !strikes.struck(pin) && m.type() != 0xA0)) return false;
    if (m.isNoteOn()) field.touch(pin, 0), strikes.press(pin, m.data2, nowMs, to(play));
    else if (m.isNoteOff()) field.touch(pin, 0), strikes.lift(pin, nowMs, to(play));
    else if (m.type() != 0xA0) return false;
    else if (strikes.struck(pin)) field.touch(pin, m.data2 / 127.0f);
    else field.hover(pin, m.data2 / 127.0f), strikes.near(pin, m.data2, to(play));
    return true;
  }
  // Everything was silenced: nothing is held any more
  template <typename Lift>
  void clear(Lift&& lift) {
    strikes.letGo([](const mc::MidiMsg&) {}), field.clear(), lifts(0, 0, lift);
  }

private:
  mc::keys::Field field;
  uint8_t on = 0;
  float lifted[KNOBS] = {};

  template <typename Play>
  auto to(Play& play) {
    return [this, &play](mc::MidiMsg m) { m.status = static_cast<uint8_t>((m.status & 0xF0) | mc::MidiMsg::chNib(on)), play(m); };
  }
  template <typename Lift>
  void lifts(uint8_t byPress, uint8_t byNear, Lift&& lift) {
    for (int k = 0; k < KNOBS; ++k) {
      const float v = std::max(byPress == k + 1 ? field.press() : 0.0f, byNear == k + 1 ? field.near() : 0.0f);
      if (v != lifted[k]) lifted[k] = v, lift(on, k, v);
    }
  }
};

}  // namespace protocell
