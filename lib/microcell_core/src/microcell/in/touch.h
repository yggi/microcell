#pragma once
// Capacitive pads on the ESP32-S3's (or S2's) touch channels: the readings to sig::TouchSignal.
// The touch peripheral scans on its own (Arduino starts its timer-driven FSM), so a read is a
// register fetch, cheap enough to scan every pad each millisecond. Chips without a touch sensor
// (the C3) get none of this.
#ifdef ARDUINO
#include <Arduino.h>
#include <soc/soc_caps.h>

#include "../sig/touch.h"

#if SOC_TOUCH_SENSOR_SUPPORTED
namespace mc::in {

class TouchPads {
public:
  static constexpr uint8_t MAX_PADS = 14;

  // `pins` are touch-capable GPIOs (on the S3: 1..14). Settings apply to every pad; change
  // pad(i).cfg after begin() for one pad.
  bool begin(const uint8_t* pinList, uint8_t n, const sig::TouchConfig& cfg = sig::TouchConfig()) {
    count = n > MAX_PADS ? MAX_PADS : n;
    for (uint8_t i = 0; i < count; ++i) {
      pins[i] = pinList[i];
      pads[i].cfg = cfg;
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

}  // namespace mc::in
#endif  // SOC_TOUCH_SENSOR_SUPPORTED
#endif  // ARDUINO
