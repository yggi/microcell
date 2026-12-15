#pragma once
// Text that fits the room it has: the largest of a few sizes it fits at, else the smallest one cut
// short with "..". The width a text takes is the caller's (a font's measure on a screen, so many
// pixels a letter on a tile grid), so it runs on any display. Pure.
#include <cstddef>
#include <cstring>

namespace mc::ui {

// `text` cut to fit `room` as `measure(const char*)` says, ending in ".." when cut; into `out` (`n`
// bytes). Returns true when it was cut.
template <typename Measure>
bool fitText(const char* text, int room, Measure measure, char* out, size_t n) {
  if (!n) return false;
  std::strncpy(out, text ? text : "", n - 1);
  out[n - 1] = 0;
  if (std::strlen(text ? text : "") < n && measure(out) <= room) return false;
  size_t len = std::strlen(out);
  while (len > 0) {
    // drop a letter (and a space it leaves at the end) and try with the dots
    --len;
    while (len > 0 && out[len - 1] == ' ') --len;
    if (len + 3 > n) continue;
    out[len] = '.', out[len + 1] = '.', out[len + 2] = 0;
    if (measure(out) <= room) return true;
  }
  out[0] = 0;
  return true;
}

// The first of `count` sizes (largest first) at which `text` fits `room`, as `measure(text, size)`
// says; the last when none does.
template <typename Measure>
int fitSize(const char* text, int room, const int* sizes, int count, Measure measure) {
  for (int i = 0; i < count; ++i)
    if (measure(text, sizes[i]) <= room) return sizes[i];
  return count ? sizes[count - 1] : 0;
}

}  // namespace mc::ui
