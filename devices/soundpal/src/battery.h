#pragma once
// A single LiPo cell read through a divider of two equal resistors (so the pin sees half): its
// voltage smoothed over seconds, a charge estimate from a resting-voltage curve, and a low flag
// with hysteresis. Below `absentMv` there is no cell (USB power alone). Pure.
#include <cstdint>

namespace soundpal {

class Battery {
public:
  float divider = 2.0f;      // cell voltage / pin voltage
  float tauS = 2.0f;         // smoothing time constant
  float lowMv = 3450.0f;     // low below this ...
  float clearMv = 3600.0f;   // ... until back above this
  float absentMv = 2800.0f;

  void update(float pinMv, float dtS) {
    const float v = pinMv * divider;
    if (!primed || dtS <= 0) { mv = v; primed = true; }
    else { mv += (v - mv) * (dtS / (tauS + dtS)); }
    if (!present()) low = false;
    else if (mv < lowMv) low = true;
    else if (mv > clearMv) low = false;
  }

  float millivolts() const { return mv; }
  bool present() const { return primed && mv >= absentMv; }
  bool isLow() const { return low; }

  // 0..100, from a typical LiPo's resting curve (under the light's load it reads a little low).
  int percent() const {
    static const float V[] = {3300, 3500, 3600, 3650, 3700, 3750, 3800, 3900, 4000, 4100, 4200};
    static const float P[] = {0, 5, 12, 20, 30, 40, 50, 65, 80, 90, 100};
    if (mv <= V[0]) return 0;
    for (int i = 1; i < 11; ++i) {
      if (mv <= V[i]) return static_cast<int>(P[i - 1] + (P[i] - P[i - 1]) * (mv - V[i - 1]) / (V[i] - V[i - 1]) + 0.5f);
    }
    return 100;
  }

private:
  float mv = 0;
  bool primed = false, low = false;
};

}  // namespace soundpal
