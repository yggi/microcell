#pragma once
// One pin read any of sig/sense.h's three ways, nothing added to it but what is being sensed. An ESP32-S2 or S3: its
// touch counts rise, and its pull-ups work beside the ADC. The pin has to be a touch channel and an ADC channel both
// (GPIO 1 to 14; 11 to 14 are on ADC2, which Wi-Fi takes).
//
// One task alone may use every SensePin of a device: a way changed on one pin stops the chip's touch scan for a moment on
// all of them. The first readings after it are off: throw SETTLE_MS of them away.
#ifdef ARDUINO
#include <Arduino.h>
#include <driver/gpio.h>
#include <esp_cpu.h>
#include <soc/gpio_struct.h>
#include <soc/soc_caps.h>

#include "../sig/sense.h"

#if SOC_TOUCH_SENSOR_SUPPORTED && (CONFIG_IDF_TARGET_ESP32S3 || CONFIG_IDF_TARGET_ESP32S2)
namespace mc::in {

class SensePin {
public:
  static constexpr uint32_t SETTLE_MS = 30;
  static constexpr int FILLS = 8, FEWEST = 3;            // a reading's fills: as many as 150 us hold, 3 at least
  static constexpr uint32_t SPENT_US = 150, LONGEST_US = 1000;  // one fill at most: about 20 nF

  void begin(uint8_t gpio, sig::Way w) { pin = gpio, use(w); }
  void use(sig::Way w) {
    way = w;
    switch (way) {
      case sig::Way::Touch: touchRead(pin); break;
      case sig::Way::Resistance:
        analogReadMilliVolts(pin);  // (its first read makes the pin analog, and lets go of its pull-up)
        gpio_pullup_en(static_cast<gpio_num_t>(pin));
        break;
      case sig::Way::Charge:
        pinMode(pin, INPUT_PULLUP);
        GPIO.out_w1tc = 1u << pin;
        break;
    }
  }
  // Counts, microseconds or ohms, by its way
  float read() {
    switch (way) {
      case sig::Way::Touch: return static_cast<float>(touchRead(pin));
      case sig::Way::Resistance: {
        uint32_t mv = 0;
        for (int k = 0; k < 4; ++k) mv += analogReadMilliVolts(pin);
        return sig::ohms(static_cast<float>(mv) / 4);
      }
      default: return fill();
    }
  }

private:
  uint8_t pin = 0;
  sig::Way way = sig::Way::Touch;

  // Emptied, let go, and timed until it reads high. (Registers, not digitalWrite: a bare pin fills in half a microsecond.)
  float fill() {
    const uint32_t bit = 1u << pin, perUs = getCpuFrequencyMhz();
    uint32_t times[FILLS], spent = 0;
    int n = 0;
    while (n < FILLS && (n < FEWEST || spent < SPENT_US * perUs)) {
      GPIO.enable_w1ts = bit;
      delayMicroseconds(10);
      const uint32_t t0 = esp_cpu_get_cycle_count();
      GPIO.enable_w1tc = bit;
      uint32_t t = 0;
      while (!(GPIO.in & bit) && t < LONGEST_US * perUs) t = esp_cpu_get_cycle_count() - t0;
      times[n++] = esp_cpu_get_cycle_count() - t0;
      if (t >= LONGEST_US * perUs) return LONGEST_US;
      spent += t;
    }
    return sig::fillTime(times, n) / static_cast<float>(perUs);
  }
};

}  // namespace mc::in
#endif
#endif  // ARDUINO
