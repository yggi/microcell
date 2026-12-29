#pragma once
// A finger against a screen's real size. A touch target is as large as what answers it, gaps and all:
// a finger that lands between two controls, or on the frame round them, means the nearest one. How
// large that must be is a length, not a count of pixels: a screen says its diagonal, and a check
// (tools/fifth_face/fingers.sh for fifth) measures each target in millimetres. Pure.
#include <cmath>

#include "face.h"

namespace mc::ui {

// The least a target may measure each way. Sixteen steps side by side across a 5" screen (110.7 mm)
// leave 6.8 mm each, so a step is what bounds it; Apple's guideline, 44 pt, is 6.9 mm on the first
// iPhones (163 points an inch).
inline constexpr float FINGER_MM = 6.5f;

// Pixels a millimetre on a screen `w` by `h` pixels, `diagonal` inches across.
inline float pxPerMm(int w, int h, float diagonal) {
  return std::sqrt(static_cast<float>(w) * w + static_cast<float>(h) * h) / (diagonal * 25.4f);
}

// How far (x, y) is from a rectangle, squared; 0 inside it.
inline int distance2(const Rect& r, int x, int y) {
  const int dx = x < r.x ? r.x - x : x >= r.x + r.w ? x - (r.x + r.w - 1) : 0;
  const int dy = y < r.y ? r.y - y : y >= r.y + r.h ? y - (r.y + r.h - 1) : 0;
  return dx * dx + dy * dy;
}

// (x, y) moved onto the rectangle, for a finger that landed beside what it meant.
inline void onto(const Rect& r, int& x, int& y) {
  x = x < r.x ? r.x : x >= r.x + r.w ? r.x + r.w - 1 : x;
  y = y < r.y ? r.y : y >= r.y + r.h ? r.y + r.h - 1 : y;
}

// Which of `n` rectangles (`at(i)`) a finger at (x, y) means: the nearest, no further than `reach`
// pixels off; -1 for none.
template <class At>
int nearest(int n, At at, int x, int y, int reach) {
  int best = -1, bestD = reach * reach + 1;
  for (int i = 0; i < n; ++i) {
    const int dd = distance2(at(i), x, y);
    if (dd < bestD) best = i, bestD = dd;
    if (!dd) break;
  }
  return best;
}

}  // namespace mc::ui
