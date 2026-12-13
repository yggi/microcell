#pragma once
// Analog inputs (pots, faders, joystick axes, ribbons, FSRs, a battery divider): oversampled ADC
// reads in millivolts, for a sig::Axis (or Ribbon) to calibrate and smooth. Use ADC1 pins (on the
// S3: GPIO 1..10): ADC2 can't be read while Wi-Fi runs.
#ifdef ARDUINO
#include <Arduino.h>

namespace mc::in {

class AnalogInputs {
public:
  static constexpr uint8_t MAX_INPUTS = 10;

  // `oversample` reads are averaged a scan (each about 20 µs on the S3).
  void begin(const uint8_t* pinList, uint8_t n, uint8_t oversample = 8) {
    count = n > MAX_INPUTS ? MAX_INPUTS : n;
    over = oversample ? oversample : 1;
    analogReadResolution(12);
    for (uint8_t i = 0; i < count; ++i) {
      pins[i] = pinList[i];
      analogSetPinAttenuation(pins[i], ADC_11db);  // the full 0..3.1 V range
    }
  }

  void scan() { for (uint8_t i = 0; i < count; ++i) mv[i] = readMv(pins[i], over); }

  // Millivolts, calibrated by the chip's eFuse data where it has some.
  static float readMv(uint8_t pin, uint8_t n) {
    uint32_t sum = 0;
    for (uint8_t k = 0; k < n; ++k) sum += analogReadMilliVolts(pin);
    return static_cast<float>(sum) / n;
  }

  uint8_t size() const { return count; }
  float mvOf(uint8_t i) const { return mv[i]; }

private:
  uint8_t pins[MAX_INPUTS] = {};
  float mv[MAX_INPUTS] = {};
  uint8_t count = 0, over = 8;
};

}  // namespace mc::in
#endif  // ARDUINO
