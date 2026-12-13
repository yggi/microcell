#pragma once
#include <cstdint>

// Digital outputs: a status LED, a sync or clock pulse out, a PWM level (through an RC, a slow
// control voltage). Pulse is pure (when a pulse is high); the drivers below are thin.

namespace mc::out {

// A pulse of `widthMs` from each trigger; a trigger while high restarts it.
struct Pulse {
  uint16_t widthMs = 10;
  bool high = false;
  uint32_t at = 0;

  void trigger(uint32_t nowMs) { high = true; at = nowMs; }
  // The level now.
  bool update(uint32_t nowMs) {
    if (high && static_cast<uint32_t>(nowMs - at) >= widthMs) high = false;
    return high;
  }
};

// A blink pattern for a status LED: `onMs` lit then `offMs` dark, `count` times, then `pauseMs`
// dark (count 0: steady on, offMs 0: steady off when onMs is 0 too).
struct Blink {
  uint16_t onMs = 0, offMs = 0, pauseMs = 0;
  uint8_t count = 1;

  bool level(uint32_t nowMs) const {
    if (count == 0) return true;
    uint32_t cycle = static_cast<uint32_t>(onMs + offMs) * count + pauseMs;
    if (cycle == 0 || onMs == 0) return false;
    uint32_t t = nowMs % cycle;
    if (t >= static_cast<uint32_t>(onMs + offMs) * count) return false;
    return (t % (onMs + offMs)) < onMs;
  }
};

}  // namespace mc::out

#ifdef ARDUINO
#include <Arduino.h>

namespace mc::out {

class DigitalOut {
public:
  void begin(uint8_t gpio, bool activeHigh = true) {
    pin = gpio;
    hi = activeHigh;
    pinMode(pin, OUTPUT);
    write(false);
  }
  void write(bool on) {
    if (known && on == last) return;
    known = true;
    last = on;
    digitalWrite(pin, on == hi ? HIGH : LOW);
  }

private:
  uint8_t pin = 0;
  bool hi = true, known = false, last = false;
};

// PWM by the LEDC peripheral: 0..1 to the duty.
class PwmOut {
public:
  bool begin(uint8_t gpio, uint32_t freqHz = 20000, uint8_t bits = 10) {
    pin = gpio;
    maxDuty = (1u << bits) - 1;
    return ledcAttach(pin, freqHz, bits);
  }
  void write(float level) {
    if (level < 0) level = 0;
    if (level > 1) level = 1;
    ledcWrite(pin, static_cast<uint32_t>(level * maxDuty + 0.5f));
  }

private:
  uint8_t pin = 0;
  uint32_t maxDuty = 1023;
};

}  // namespace mc::out
#endif  // ARDUINO
