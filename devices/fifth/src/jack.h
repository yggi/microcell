#pragma once
// Where fifth's own sound is heard. The ES8388 drives the headphone jack and the speaker's amplifier with
// the same signal at once, so the amplifier off is the headphones alone. Pure; audio.h reads the jack and
// switches the amplifier.
#include <cstdint>

namespace fifth {

class JackSwitch {
 public:
  static constexpr uint8_t STEADY = 2;  // reads in a row that say the same before it counts: a plug bounces

  // One read of the jack. `amplifier(on)` is called where the speaker has to change, and again at the next
  // read where it says the write failed.
  template <class Amplifier>
  void read(bool plugged, Amplifier&& amplifier) {
    if (plugged != last_) last_ = plugged, same_ = 0;
    if (same_ < STEADY) ++same_;
    if (same_ == STEADY && speaker_ == plugged && amplifier(!plugged)) speaker_ = !plugged;
  }

  // The amplifier was just switched on (M5Unified does it as the speaker begins).
  void speakerBegan() { speaker_ = true; }
  bool speaker() const { return speaker_; }

 private:
  bool last_ = false;
  bool speaker_ = true;
  uint8_t same_ = 0;
};

}  // namespace fifth
