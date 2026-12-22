#pragma once
// The USB connection watched from the device's side: when the computer lets go of it, how long for, whether the pins were
// being touched, and a way back. A static discharge into a bare wire can make a computer drop the port while the board
// plays on; some computers then leave the port alone until the device is plugged in again. So a connection that goes
// while the pins are touched and doesn't come back is let go of and offered anew, as a cable pulled and plugged in
// would be, a few times. One that goes with nobody touching is left alone: a cable pulled, or a computer asleep that
// this would wake. Pure; the loop steps it.
#include <cstdint>

namespace protocell {

class UsbWatch {
public:
  enum Act : uint8_t { NOTHING, LOST, BACK, DETACH, ATTACH };
  static constexpr uint32_t TOUCH_MS = 1000;   // a touch that long before counts as during
  static constexpr uint32_t DETACHED_MS = 500;  // long enough for a hub to see it gone
  static constexpr int TRIES = 3;
  static constexpr uint32_t WAITS[TRIES] = {2000, 5000, 15000};  // before each try: the computer's own first

  // `up`: the computer has it configured and isn't asleep; what is to be done or said now
  Act step(bool up, bool touched, uint32_t nowMs) {
    if (touched) touchedAt = nowMs, everTouched = true;
    if (detached) {
      if (nowMs - sinceMs < DETACHED_MS) return NOTHING;
      detached = false, sinceMs = nowMs;
      return ATTACH;
    }
    if (up == wasUp) {
      if (up || !byTouch || tried >= TRIES || nowMs - sinceMs < WAITS[tried]) return NOTHING;
      ++tried, detached = true, sinceMs = nowMs;
      return DETACH;
    }
    wasUp = up;
    if (up) {
      byTouch = false;
      if (!seen) return seen = true, NOTHING;  // (the first time is no return)
      awayMs = nowMs - lostMs;
      return BACK;
    }
    ++losses, tried = 0, lostMs = sinceMs = nowMs;
    byTouch = everTouched && nowMs - touchedAt <= TOUCH_MS;
    if (byTouch) ++touchLosses;
    return LOST;
  }

  uint32_t losses = 0, touchLosses = 0;  // since the start; those while the pins were touched
  uint32_t awayMs = 0;                   // how long the last one lasted
  int tried = 0;                         // how often it was offered anew
  bool byTouch = false;

private:
  bool wasUp = false, seen = false, detached = false, everTouched = false;
  uint32_t touchedAt = 0, lostMs = 0, sinceMs = 0;
};

}  // namespace protocell
