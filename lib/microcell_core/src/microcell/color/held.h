#pragma once
// The notes held, for one LED: the first of them still down has its colour, by the family's pitch colour (wheel.h).
// Written by one task, first() read by any. Pure.
// Lifted from devices/protocell/src/held.h @ b158c77, which shows its notes by it.
#include <algorithm>
#include <atomic>

#include "../midi.h"
#include "wheel.h"

namespace mc::color {

class HeldNotes {
public:
  static constexpr int MOST = 16;  // more than that held at once go unseen

  void take(const mc::MidiMsg& m) {
    const uint8_t ch = m.channel();
    if (m.isNoteOn()) drop(ch, m.data1), count += count < MOST && (held[count] = {ch, m.data1}, true);
    else if (m.isNoteOff()) drop(ch, m.data1);
    else if (m.isCc() && m.data1 >= 120) letGo(ch);  // (sound off, notes off, and what implies it)
    show();
  }
  void clear() { count = 0, show(); }
  // The note held longest, -1 for none
  int first() const { return now; }

private:
  struct Note {
    uint8_t channel, note;
  };
  Note held[MOST] = {};
  int count = 0;
  std::atomic<int> now{-1};

  template <typename Is>
  void remove(Is&& is) { count = static_cast<int>(std::remove_if(held, held + count, is) - held); }
  void drop(uint8_t ch, uint8_t n) { remove([=](const Note& x) { return x.channel == ch && x.note == n; }); }
  void letGo(uint8_t ch) { remove([=](const Note& x) { return x.channel == ch; }); }
  void show() { now = count ? held[0].note : -1; }
};

// A note's colour for an LED, its strongest channel at `level`: the hue of its pitch class, C rose-red and a semitone 30
// degrees. Linear, as an LED's current is, where a screen's bytes are encoded.
inline void ledColour(int note, uint8_t level, uint8_t rgb[3]) {
  const float hue = pitchAngle(note);
  float c[3];
  oklchLinear(RING_LIGHT, maxChroma(RING_LIGHT, hue), hue, c);
  const float most = std::max({c[0], c[1], c[2]});
  for (int i = 0; i < 3; ++i) rgb[i] = static_cast<uint8_t>(std::max(0.0f, c[i]) / most * level + 0.5f);
}

}  // namespace mc::color
