#pragma once
// A USB host for tools/companion_golden: the session plugs a Launchkey in and plays it (inject),
// and everything sent to it is recorded on the session's tape.
#include <Arduino.h>
#include <deque>
#include <microcell/midi.h>
#include "../tape.h"

namespace mc {
class UsbMidiHost : public MidiIn {
public:
  bool begin() { return true; }
  void task() {}
  bool isConnected() const { return plugged; }
  bool poll(MidiMsg& out) override { return popEvent(out); }
  bool popEvent(MidiMsg& out) {
    if (q.empty()) return false;
    out = q.front();
    q.pop_front();
    return true;
  }
  bool send(uint8_t port, const uint8_t* data, size_t len) {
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
