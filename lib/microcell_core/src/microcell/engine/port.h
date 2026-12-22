#pragma once
#include <atomic>
#include <cstddef>
#include <cstdint>

#include "../midi.h"
#include "queue.h"

namespace mc::engine {

// A message for an engine and the frame it is due at.
struct Event {
  uint32_t frame = 0;
  MidiMsg msg;
};

using Events = Queue<Event, 256>;

// Frames the stage has rendered: written by the audio task, read by the ports. Wraps after 24.8 hours
// at 48 kHz; every comparison is a signed difference.
struct FrameClock {
  std::atomic<uint32_t> rendered{0};
  uint32_t lead = 128;  // frames ahead a port stamps a message: one block, so none arrives late
  uint32_t due() const { return rendered.load(std::memory_order_acquire) + lead; }
};

inline bool before(uint32_t a, uint32_t b) { return static_cast<int32_t>(a - b) < 0; }

// An engine as the voices see it: a MIDI output whose bytes become events, each stamped with the
// frame it is due at, queued for the audio task. One writer: the task that plays the voices.
// SysEx and realtime bytes are skipped; running status isn't sent by mc::MidiOut and isn't read.
class Port : public MidiOut {
public:
  Port(Events& q, const FrameClock& c) : queue(q), clock(c) {}

  void writeRaw(const uint8_t* data, size_t len, bool markActivity = true) override {
    for (size_t i = 0; i < len; ++i) take(data[i]);
    if (markActivity) active = true;
  }
  bool isActive(uint32_t, uint32_t) const override { return active; }

  // A message for a frame of its own (beat.h), instead of the soonest. The queue is read in order: what is sent after it
  // for an earlier frame waits for it.
  bool put(const MidiMsg& m, uint32_t frame) {
    if (queue.push(Event{frame, m})) return true;
    return ++dropped_, false;
  }

  // Messages lost to a full queue.
  uint32_t dropped() const { return dropped_; }

private:
  Events& queue;
  const FrameClock& clock;
  MidiMsg msg;
  uint8_t need = 0, have = 0;
  bool inSysEx = false, active = false;
  uint32_t dropped_ = 0;

  void take(uint8_t b) {
    if (b >= 0xF8) return;  // realtime
    if (b == 0xF0) return void(inSysEx = true);
    if (b == 0xF7) return void(inSysEx = false);
    if (b & 0x80) {
      inSysEx = false;
      msg = MidiMsg{0, b, 0, 0};
      need = b >= 0xF0 ? 0 : static_cast<uint8_t>(msg.byteLength() - 1);
      have = 0;
      return;
    }
    if (inSysEx || need == 0 || have >= need) return;
    (have == 0 ? msg.data1 : msg.data2) = b;
    if (++have == need && !queue.push(Event{clock.due(), msg})) ++dropped_;
  }
};

}  // namespace mc::engine
