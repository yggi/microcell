#pragma once
// A device's pads as keys: each plays its step, a note or a chord, for as long as it is touched. A note two pads share
// starts with the first of them and ends with the last. Pure; one task's.
#include <cstdint>

#include "../midi.h"
#include "spec.h"

namespace mc::device {

class Keys {
public:
  static constexpr uint8_t MOST = 14;

  explicit Keys(const Pads& p) : pads(p) {}

  template <typename Put>
  void press(uint8_t pad, float velocity, Put&& put) {
    if (pad >= pads.count || pad >= MOST || down[pad]) return;
    down[pad] = true;
    const int v = static_cast<int>(velocity * 127 + 0.5f);
    each(pad, [&](uint8_t note) {
      if (held[note]++ == 0) put(MidiMsg::noteOn(1, note, static_cast<uint8_t>(v < 1 ? 1 : v > 127 ? 127 : v)));
    });
  }
  template <typename Put>
  void release(uint8_t pad, Put&& put) {
    if (pad >= pads.count || pad >= MOST || !down[pad]) return;
    down[pad] = false;
    each(pad, [&](uint8_t note) {
      if (--held[note] == 0) put(MidiMsg::noteOff(1, note));
    });
  }
  bool isDown(uint8_t pad) const { return pad < MOST && down[pad]; }

private:
  const Pads& pads;
  bool down[MOST] = {};
  uint8_t held[128] = {};

  template <typename Do>
  void each(uint8_t pad, Do&& on) {
    const Step& s = pads.plays[pad];
    for (uint8_t k = 0; k < s.count && k < Step::MOST; ++k)
      if (const int n = pads.key + s.notes[k]; n >= 0 && n < 128) on(static_cast<uint8_t>(n));
  }
};

}  // namespace mc::device
