#pragma once
// A USB host for tools/companion_golden: the session plugs a Launchkey in and plays it (inject),
// and everything sent to it is recorded on the session's tape.
#include <Arduino.h>
#include <deque>
#include <microcell/midi.h>
#include "../tape.h"

// Companion before the brain moved to lib (old.cpp) has no mc::UsbMidiLink; after, the Launchkey takes one.
#if __has_include(<microcell/usb_midi_link.h>)
#include <microcell/usb_midi_link.h>
#define GOLDEN_USB_BASE UsbMidiLink
#define GOLDEN_OVERRIDE override
#else
#define GOLDEN_USB_BASE MidiIn
#define GOLDEN_OVERRIDE
#endif

namespace mc {
class UsbMidiHost : public GOLDEN_USB_BASE {
public:
  bool begin() GOLDEN_OVERRIDE { return true; }
  void task() GOLDEN_OVERRIDE {}
  bool isConnected() const GOLDEN_OVERRIDE { return plugged; }
  bool poll(MidiMsg& out) override { return popEvent(out); }
  bool popEvent(MidiMsg& out) GOLDEN_OVERRIDE {
    if (q.empty()) return false;
    out = q.front();
    q.pop_front();
    return true;
  }
  bool send(uint8_t port, const uint8_t* data, size_t len) GOLDEN_OVERRIDE {
    golden::tape().put("lk", port, data, len);
    return true;
  }
  bool sendMsg(const MidiMsg& m) {
    const uint8_t b[3] = {m.status, m.data1, m.data2};
    return send(m.port, b, m.byteLength());
  }
  // The session's side.
  void plug(bool on) { plugged = on; }
  void inject(const MidiMsg& m) { q.push_back(m); }
private:
  bool plugged = false;
  std::deque<MidiMsg> q;
};
}  // namespace mc
