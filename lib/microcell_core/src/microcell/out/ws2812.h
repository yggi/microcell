#pragma once
// WS2812 (NeoPixel) LEDs on one GPIO by the RMT peripheral, for a light output's bytes (3 a LED,
// in chain order, as Light::flush writes them). No FastLED: the Arduino core's RMT API, one symbol
// a bit at 10 MHz (T0H 0.4 us, T0L 0.85 us; T1H 0.8 us, T1L 0.45 us, the WS2812B datasheet's
// typical values). Sized at compile time; 64 LEDs take 6 KB of symbols. Not yet run on hardware.
#ifdef ARDUINO
#include <Arduino.h>

namespace mc::out {

template <int MaxLeds>
class Ws2812 {
public:
  bool begin(int gpio, int leds) {
    pin = gpio;
    n = leds > MaxLeds ? MaxLeds : leds;
    ok = rmtInit(pin, RMT_TX_MODE, RMT_MEM_NUM_BLOCKS_1, 10000000);
    return ok;
  }

  // Sends the bytes (blocks for the frame's 30 us a LED: 1.9 ms for 64).
  bool show(const uint8_t* bytes) {
    if (!ok) return false;
    size_t k = 0;
    for (int i = 0; i < n * 3; ++i) {
      uint8_t v = bytes[i];
      for (int bit = 7; bit >= 0; --bit) {
        bool one = (v >> bit) & 1;
        rmt_data_t& s = sym[k++];
        s.level0 = 1;
        s.duration0 = one ? 8 : 4;
        s.level1 = 0;
        s.duration1 = one ? 5 : 9;
      }
    }
    return rmtWrite(pin, sym, k, RMT_WAIT_FOR_EVER);
  }

private:
  rmt_data_t sym[MaxLeds * 24];
  int pin = -1, n = 0;
  bool ok = false;
};

}  // namespace mc::out
#endif  // ARDUINO
