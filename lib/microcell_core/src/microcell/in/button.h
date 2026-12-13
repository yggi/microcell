#pragma once
// A push button on any GPIO (to ground, the internal pull-up on): debounced, then gestures (tap,
// double, hold, long). The joystick's click and the encoder's push are buttons.
#ifdef ARDUINO
#include <Arduino.h>

#include "../sig/gesture.h"

namespace mc::in {

class Button {
public:
  sig::Debounce debounce;
  sig::Gestures gestures;

  void begin(uint8_t gpio, bool activeLow = true) {
    pin = gpio;
    low = activeLow;
    pinMode(pin, activeLow ? INPUT_PULLUP : INPUT_PULLDOWN);
    debounce.reset(read());
  }

  // Call every scan; returns a mask of sig::Gesture.
  uint8_t update(uint32_t nowMs) {
    debounce.update(read(), nowMs);
    return gestures.update(debounce.state, nowMs);
  }

  bool pressed() const { return debounce.state; }

private:
  bool read() const { return (digitalRead(pin) == LOW) == low; }
  uint8_t pin = 0;
  bool low = true;
};

}  // namespace mc::in
#endif  // ARDUINO
