#pragma once
#include <cstdint>

namespace mc::sig {

// ============================================================================
// A rotary encoder: quadrature counts to detent steps, sped up when turned fast. Pure.
// ============================================================================

// Decodes A/B levels read by polling (where there is no pulse counter, as on the C3): +1 or -1
// a valid transition, 0 for none or an invalid one (a bounce that skipped a state).
struct Quadrature {
  uint8_t prev = 0;
  bool primed = false;

  int8_t update(bool a, bool b) {
    static constexpr int8_t TABLE[16] = {0, -1, 1, 0, 1, 0, 0, -1, -1, 0, 0, 1, 0, 1, -1, 0};
    uint8_t cur = static_cast<uint8_t>((a ? 2 : 0) | (b ? 1 : 0));
    if (!primed) { prev = cur; primed = true; return 0; }
    int8_t d = TABLE[(prev << 2) | cur];
    prev = cur;
    return d;
  }
};

// Counts to detents: an EC11 makes 4 counts (a full quadrature cycle) a click. Partial counts
// are kept, so a wobble at a detent never steps and a slow turn never loses one.
struct Detents {
  int8_t countsPerDetent = 4;
  bool reverse = false;
  int32_t acc = 0;

  int step(int32_t counts) {
    acc += reverse ? -counts : counts;
    int cpd = countsPerDetent > 0 ? countsPerDetent : 1;
    int steps = static_cast<int>(acc / cpd);  // toward zero: the remainder stays either way
    acc -= steps * cpd;
    return steps;
  }
};

// Faster turns move further: detents closer than `slowMs` apart are multiplied, up to
// `maxFactor` at `fastMs` apart or less. A turn back resets the speed.
struct Acceleration {
  uint16_t slowMs = 120;
  uint16_t fastMs = 20;
  uint8_t maxFactor = 8;  // 1: off
  uint32_t lastAt = 0;
  int lastDir = 0;

  int apply(int steps, uint32_t nowMs) {
    if (steps == 0) return 0;
    int dir = steps > 0 ? 1 : -1;
    uint32_t gap = static_cast<uint32_t>(nowMs - lastAt);
    bool fresh = lastDir != dir;
    lastAt = nowMs;
    lastDir = dir;
    if (fresh || maxFactor <= 1 || gap >= slowMs) return steps;
    float t = gap <= fastMs ? 1.0f : static_cast<float>(slowMs - gap) / static_cast<float>(slowMs - fastMs);
    int factor = 1 + static_cast<int>(t * (maxFactor - 1) + 0.5f);
    return steps * factor;
  }
};

}  // namespace mc::sig
