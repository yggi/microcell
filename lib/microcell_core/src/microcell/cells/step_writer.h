#pragma once
// Keys written into a sequence's steps (steps.h): while the pattern plays, a key goes to the step nearest to where it was
// struck, held over as many as it is held through; while it stands, to the step chosen, and once every key is up the one
// after is chosen. A step's velocity is its notes' together, so of several struck the hardest counts. Notes are kept
// counted from C4, as the pattern is written. Told the steps as they are, it changes them. Pure.
//
// Lifted from yggi/cell-universe src/core/perform/step-writer.ts @ 2c1197b (its decision 204), whose cases the test has.
#include <algorithm>
#include <cmath>
#include <cstdint>

#include "steps.h"

namespace mc::cells::steps {

class Writer {
public:
  static constexpr int32_t STANDS = -1;  // the place of a pattern that isn't playing

  int chosen = 0;        // the step written on while the pattern stands
  bool toggles = false;  // whether a note already on that step is taken off by its key

  // How many ticks a step takes
  static double every(const Sequence& s) { return s.rate > 0 ? 24 / s.rate : 6; }
  // For how many ticks from a key's strike its note on the step nearest is still to come: struck by hand, it isn't again
  static double stillToCome(int32_t place, double every) {
    return place < 0 ? 0 : std::max(0.0, nearest(place, every) * every - place + every / 2);
  }

  // A key struck `place` ticks into the pattern, over every lap. True where a step changed
  bool strike(uint8_t key, uint8_t velocity, int32_t place, Sequence& s) {
    const long note = noteOf(key, s);
    if (s.size < 1 || std::labs(note) > FAR) return false;
    const bool playing = place >= 0;
    const int i = playing ? static_cast<int>(nearest(place, every(s)) % s.size) : std::min(chosen, s.size - 1);
    down[key] = {playing ? WRITTEN : HELD, static_cast<uint8_t>(i), place};
    Step& x = s.steps[i];
    const int n = static_cast<int>(note);
    if (!playing && toggles && x.take(n)) return true;
    const bool there = x.has(n);
    if (there || x.count == NOTES_MOST) return added = added || (there && !playing), false;
    const float hard = std::clamp(velocity / FULL, .05f, 1.0f);
    x.velocity = x.count ? std::max(x.velocity, hard) : hard;
    x.add(n);
    added = added || !playing;
    return true;
  }
  // A key let go. True where its note is held further than it was
  bool letGo(uint8_t key, int32_t place, Sequence& s) {
    const Down was = down[key];
    if (was.how == UP) return false;
    down[key] = {};
    if (was.how == HELD) {
      const bool all = std::none_of(down, down + 128, [](const Down& d) { return d.how != UP; });
      if (all && added && s.size > 0) chosen = (std::min(chosen, s.size - 1) + 1) % s.size, added = false;
      return false;
    }
    const double held = place < 0 ? 0 : (place - was.place) / every(s);
    if (held < HOLDS || was.step >= s.size) return false;
    Step& x = s.steps[was.step];
    const long over = std::lround(held);
    if (!x.has(static_cast<int>(noteOf(key, s))) || x.gate >= static_cast<float>(over)) return false;
    // (no further than the last step)
    const float gate = static_cast<float>(std::min<long>(over, s.size - was.step));
    if (x.gate == gate) return false;
    return x.gate = gate, true;
  }
  // Every key taken as let go, writing nothing: recording switched off or on
  void rest() {
    std::fill(down, down + 128, Down{});
    added = false;
  }

private:
  static constexpr int C4 = 60, FAR = 48;
  static constexpr float FULL = 100;     // a step at 1 is heard as hard as that (contracts/sequencer)
  static constexpr double HOLDS = 1.5;   // how far a key is held before it lasts more than its own step, in steps
  enum How : uint8_t { UP, HELD, WRITTEN };
  struct Down {
    How how = UP;
    uint8_t step = 0;
    int32_t place = 0;
  } down[128];
  bool added = false;  // a note was, since the last time every key was up

  static long nearest(int32_t place, double every) { return std::lround(place / every); }
  static long noteOf(uint8_t key, const Sequence& s) { return key - C4 - std::lround(s.transpose); }
};

}  // namespace mc::cells::steps
