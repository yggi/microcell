#pragma once
// SysEx taken on the task that reads MIDI and answered on another: a manifest is many messages, and a DIN port sends
// three bytes a millisecond. Lifted from four devices' main.cpp, which each had it.
#include <Arduino.h>
#include <freertos/FreeRTOS.h>
#include <freertos/queue.h>

#include <cstring>

#include "midi.h"

namespace mc {

class SysExInbox {
public:
  struct Request {
    uint8_t src;  // where it came in and its answer goes: a USB cable, or the device's own number for a port
    uint8_t len;
    uint8_t data[SysExAssembler::CAP];
  };
  static_assert(SysExAssembler::CAP <= 255, "a SysEx's length fits its byte");

  void begin(uint8_t depth) { queue = xQueueCreate(depth, sizeof(Request)); }

  // Dropped where the inbox is full: a host asks again.
  void put(uint8_t src, const uint8_t* d, size_t n) {
    if (!queue || n > SysExAssembler::CAP) return;
    Request r;
    r.src = src;
    r.len = static_cast<uint8_t>(n);
    std::memcpy(r.data, d, n);
    xQueueSend(queue, &r, 0);
  }
  bool take(Request& r) { return queue && xQueueReceive(queue, &r, 0) == pdTRUE; }

private:
  QueueHandle_t queue = nullptr;
};

}  // namespace mc
