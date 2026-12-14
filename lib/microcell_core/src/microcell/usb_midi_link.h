#pragma once
#include <cstddef>
#include <cstdint>
#include "midi.h"

namespace mc {

// One USB MIDI device seen from the host side, whatever host stack reaches it: what a control surface
// (surface/launchkey_mk4.h) needs to talk to its controller. mc::UsbMidiHost implements it on ESP-IDF's
// host library (companion); fifth implements it on TinyUSB's host. Pure.
class UsbMidiLink : public MidiIn {
public:
  virtual bool begin() = 0;
  // Runs the stack's events and flushes what is queued; called from the loop.
  virtual void task() = 0;
  virtual bool isConnected() const = 0;
  // The next message from the device, its cable in `port`.
  virtual bool popEvent(MidiMsg& out) = 0;
  // Bytes to the device on cable `port`: one message, or a whole SysEx.
  virtual bool send(uint8_t port, const uint8_t* data, size_t len) = 0;

  bool poll(MidiMsg& out) override { return popEvent(out); }
};

}  // namespace mc
