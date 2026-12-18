#pragma once
// Colours by name, from the picture chip's master palette (microcell/ppu/ppu.h): sixteen hues in
// four brightnesses, cell-phone's colours, so fifth's face and cell-phone's screens are one family.
// A face names a tint as "#rrggbb" or as a hue ("amber"), a brightness after a dot when not the
// neon one ("amber.deep", "violet.pale"), or as a point on the colour wheel (microcell/color/
// wheel.h): "@angle", "@angle/saturation" or "@angle/saturation/lightness", the last two in percent
// ("@210/42/66", a page's wash of light blue; saturation 100 and the ring's lightness, 72, when not said; lightness is OKLCH's). Pure.
#include <cstdint>
#include <cstdlib>
#include <cstring>

#include "../color/wheel.h"
#include "../ppu/ppu.h"

namespace mc::ui::hue {

enum Row : uint8_t { DEEP = 0, STRONG = 1, NEON = 2, PALE = 3 };

// The master palette's columns by name (14 is black, not a hue).
static constexpr const char* NAMES[16] = {"grey", "blue", "indigo", "violet", "magenta", "rose", "red", "orange",
                                          "amber", "lime", "green", "teal", "cyan", "wood", "", "lcd"};
static constexpr const char* ROWS[4] = {"deep", "strong", "neon", "pale"};

// A hue's colour as 0xRRGGBB.
inline constexpr uint32_t rgb(uint8_t column, Row row = NEON) { return mc::ppu::MASTER_RGB[(row << 4 | (column & 15)) & 63]; }

// A hue's column by name, -1 for none.
inline int column(const char* name, size_t len) {
  for (int i = 0; i < 16; ++i)
    if (NAMES[i][0] && std::strlen(NAMES[i]) == len && std::strncmp(NAMES[i], name, len) == 0) return i;
  return -1;
}

// "#rrggbb", "name" or "name.row" as 0xRRGGBB; `fallback` when it is none of them.
inline uint32_t parse(const char* s, uint32_t fallback) {
  if (!s || !*s) return fallback;
  if (s[0] == '@') {
    // a point on the wheel: its angle, then its saturation and lightness in percent
    float v[3] = {0, 100, mc::color::RING_LIGHT * 100};
    const char* p = s + 1;
    for (int i = 0; i < 3; ++i) {
      char* end = nullptr;
      v[i] = std::strtof(p, &end);
      if (end == p) return fallback;
      p = end;
      if (!*p) break;
      if (*p != '/' || i == 2) return fallback;
      ++p;
    }
    return mc::color::tone(v[0], v[1] / 100.0f, v[2] / 100.0f);
  }
  if (s[0] == '#') {
    if (std::strlen(s) != 7) return fallback;
    char* end = nullptr;
    const unsigned long v = std::strtoul(s + 1, &end, 16);
    return end && *end == 0 ? static_cast<uint32_t>(v) : fallback;
  }
  const char* dot = std::strchr(s, '.');
  const int col = column(s, dot ? static_cast<size_t>(dot - s) : std::strlen(s));
  if (col < 0) return fallback;
  Row row = NEON;
  if (dot) {
    int r = -1;
    for (int i = 0; i < 4; ++i)
      if (std::strcmp(dot + 1, ROWS[i]) == 0) r = i;
    if (r < 0) return fallback;
    row = static_cast<Row>(r);
  }
  return rgb(static_cast<uint8_t>(col), row);
}

// `a` mixed towards `b` by `k` of 255.
inline constexpr uint32_t mix(uint32_t a, uint32_t b, uint8_t k) {
  return ((((a >> 16) & 255) * (255 - k) + ((b >> 16) & 255) * k) / 255) << 16 |
         ((((a >> 8) & 255) * (255 - k) + ((b >> 8) & 255) * k) / 255) << 8 | (((a & 255) * (255 - k) + (b & 255) * k) / 255);
}

}  // namespace mc::ui::hue
