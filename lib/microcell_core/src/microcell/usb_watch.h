#pragma once
#include <atomic>
#include <cstdint>

// The USB connection watched from the device's side, a diagnostic: when the computer let go of it, for how long, how
// often since the start, and whether the player's hands were on bare contacts then (a static discharge can make a
// computer drop a port while the device plays on). It only watches: getting the device back is the computer's.
// Pure. mc::UsbDeviceMidi steps it at every poll and logs what it says, so every device that has one is watched
// (MC_USB_WATCH=0 leaves it out). One task steps it, any may read it.
namespace mc {

class UsbWatch {
public:
  enum Said : uint8_t { NOTHING, LOST, BACK };
  static constexpr uint32_t TOUCH_MS = 1000;  // hands off for less than this still count as on

  // `up`: the computer has the device configured and isn't asleep. What there is to say now.
  Said step(bool up, uint32_t nowMs) {
    if (up == wasUp) return NOTHING;
    wasUp = up;
    if (up) {
      if (!seen) return seen = true, NOTHING;  // (the first time is no return)
      awayMs = nowMs - lostMs;
      ++returns;
      return BACK;
    }
    lostMs = nowMs;
    byTouch = everTouched && nowMs - touchedMs <= TOUCH_MS;
    if (byTouch) ++touchLosses;
    ++losses;
    return LOST;
  }

  // A device with bare contacts says when they are touched
  void touched(uint32_t nowMs) { touchedMs = nowMs, everTouched = true; }

  std::atomic<uint32_t> losses{0}, touchLosses{0}, returns{0};  // since the start; `touchLosses` with hands on
  std::atomic<uint32_t> awayMs{0};                              // how long the last loss that ended lasted
  std::atomic<bool> byTouch{false};                             // the last loss was one of those

private:
  bool wasUp = false, seen = false;
  uint32_t lostMs = 0;
  std::atomic<bool> everTouched{false};
  std::atomic<uint32_t> touchedMs{0};
};

}  // namespace mc
