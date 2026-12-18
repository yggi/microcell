#pragma once
// Capacitive touch on the chip's touch channels: pads (sig::TouchSignal: a gate, a strike, a
// pressure; SoundPal's five thumb pads) and an antenna (sig::Proximity: how near a hand is, for a
// theremin-like control; the cell-phone's wire on the CYD's GPIO 27). The touch peripheral scans
// on its own (Arduino starts its timer-driven FSM), so a read is a register fetch, cheap enough
// to scan every pad each millisecond. The ESP32-S3's (and S2's) counts rise with touch, on
// GPIO 1..14; the original ESP32's fall, on GPIO 4, 0, 2, 15, 13, 12, 14, 27, 33, 32 (T0..T9),
// and the signals are set for that here. Chips without a touch sensor (the C3) get none of this.
#ifdef ARDUINO
#include <Arduino.h>
#include <soc/soc_caps.h>

#include "../sig/proximity.h"
#include "../sig/touch.h"

#if SOC_TOUCH_SENSOR_SUPPORTED
namespace mc::in {

#if CONFIG_IDF_TARGET_ESP32
static constexpr bool TOUCH_FALLS = true;  // the original ESP32: a touch lowers the count
#else
static constexpr bool TOUCH_FALLS = false;
#endif

class TouchPads {
public:
  static constexpr uint8_t MAX_PADS = 14;

  // `pins` are touch-capable GPIOs (see above). Settings apply to every pad (`falling` set for
  // the chip); change pad(i).cfg after begin() for one pad.
  bool begin(const uint8_t* pinList, uint8_t n, const sig::TouchConfig& cfg = sig::TouchConfig()) {
    count = n > MAX_PADS ? MAX_PADS : n;
    for (uint8_t i = 0; i < count; ++i) {
      pins[i] = pinList[i];
      pads[i].cfg = cfg;
      pads[i].cfg.falling = TOUCH_FALLS;
      pads[i].recalibrate();
      events[i] = 0;
      if (digitalPinToTouchChannel(pins[i]) < 0) return false;
    }
    return true;
  }

  // Reads every pad; returns true when any pad has an event (see events(i)).
  bool scan(uint32_t nowMs) {
    bool any = false;
    for (uint8_t i = 0; i < count; ++i) {
      raw[i] = static_cast<uint32_t>(touchRead(pins[i]));
      events[i] = pads[i].update(static_cast<float>(raw[i]), nowMs);
      any |= events[i] != 0;
    }
    return any;
  }

  void recalibrate() { for (uint8_t i = 0; i < count; ++i) pads[i].recalibrate(); }

  uint8_t size() const { return count; }
  sig::TouchSignal& pad(uint8_t i) { return pads[i]; }
  const sig::TouchSignal& pad(uint8_t i) const { return pads[i]; }
  uint8_t eventsOf(uint8_t i) const { return events[i]; }
  uint32_t rawOf(uint8_t i) const { return raw[i]; }

private:
  sig::TouchSignal pads[MAX_PADS];
  uint8_t pins[MAX_PADS] = {};
  uint8_t events[MAX_PADS] = {};
  uint32_t raw[MAX_PADS] = {};
  uint8_t count = 0;
};

// An antenna on one touch pin: read it as often as the device likes (each read a register
// fetch); closeness() is how near a hand is, 0..1.
class TouchAntenna {
public:
  bool begin(uint8_t pinNumber, const sig::ProximityConfig& cfg = sig::ProximityConfig()) {
    pin = pinNumber;
    signal.cfg = cfg;
    signal.cfg.falling = TOUCH_FALLS;
    signal.recalibrate();
    return digitalPinToTouchChannel(pin) >= 0;
  }
  float scan(uint32_t nowMs) {
    raw = static_cast<uint32_t>(touchRead(pin));
    return signal.update(static_cast<float>(raw), nowMs);
  }
  float closeness() const { return signal.closeness(); }
  uint32_t rawCount() const { return raw; }
  sig::Proximity& proximity() { return signal; }
  void recalibrate() { signal.recalibrate(); }

private:
  sig::Proximity signal;
  uint8_t pin = 0;
  uint32_t raw = 0;
};

}  // namespace mc::in
#endif  // SOC_TOUCH_SENSOR_SUPPORTED
#endif  // ARDUINO
