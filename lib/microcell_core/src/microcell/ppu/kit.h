#pragma once
// The picture chip's stationery: text, frames and meters written as cells, the way an 8-bit
// game's menus are tiles laid on the map. Each helper takes where its tiles start in CHR, so a
// device lays its banks out as it likes. Pure.
#include <cstdint>

#include "font8x8.h"
#include "ppu.h"

namespace mc::ppu {

// The font as FONT_COUNT tiles: the glyph in colour `ink`, and a drop shadow one pixel right
// and down in colour `shadow` (0 for none) where the glyph is not, as chunky game text has it.
inline void inkFont(uint16_t* dst, uint8_t ink = 3, uint8_t shadow = 1) {
  for (int g = 0; g < FONT_COUNT; ++g) {
    uint16_t* t = dst + g * TILE_WORDS;
    for (int y = 0; y < TILE; ++y) t[y] = 0;
    for (int y = 0; y < TILE; ++y)
      for (int x = 0; x < TILE; ++x) {
        const bool on = FONT8X8[g][y] >> x & 1;
        const bool sh = shadow && x > 0 && y > 0 && (FONT8X8[g][y - 1] >> (x - 1) & 1);
        if (on) plot(t, x, y, ink);
        else if (sh) plot(t, x, y, shadow);
      }
  }
}

// Text in one row of cells; returns the column after it. `font`: the font's first tile.
inline int text(Ppu& p, Ppu::Plane plane, int x, int y, const char* s, uint8_t pal, uint16_t font, uint16_t flags = 0) {
  for (; *s; ++s, ++x) {
    unsigned ch = uint8_t(*s);
    if (ch < FONT_FIRST || ch >= FONT_FIRST + FONT_COUNT) ch = '?';
    p.put(plane, x, y, cell(uint16_t(font + ch - FONT_FIRST), pal, flags));
  }
  return x;
}

// A frame of nine tiles from `base` (top left, top, top right, left, middle, right, bottom
// left, bottom, bottom right), `w` x `h` cells with its middle filled.
inline void frame(Ppu& p, Ppu::Plane plane, int x, int y, int w, int h, uint16_t base, uint8_t pal) {
  for (int j = 0; j < h; ++j)
    for (int i = 0; i < w; ++i) {
      const int col = i == 0 ? 0 : (i == w - 1 ? 2 : 1), row = j == 0 ? 0 : (j == h - 1 ? 2 : 1);
      p.put(plane, x + i, y + j, cell(uint16_t(base + row * 3 + col), pal));
    }
}

// A block of tiles drawn as one picture: `w` x `h` cells from `first`, rows `stride` tiles apart
// in CHR (16 for a sprite sheet laid out 16 tiles wide).
inline void block(Ppu& p, Ppu::Plane plane, int x, int y, int w, int h, uint16_t first, uint8_t pal, int stride = 16) {
  for (int j = 0; j < h; ++j)
    for (int i = 0; i < w; ++i) p.put(plane, x + i, y + j, cell(uint16_t(first + j * stride + i), pal));
}

// Partial-fill tiles for meters: tile k (0..8) filled k pixels from the left in colour 3 over
// colour 1, with a colour-2 rim top and bottom.
inline void inkMeter(uint16_t* dst) {
  for (int k = 0; k <= 8; ++k) {
    uint16_t* t = dst + k * TILE_WORDS;
    for (int y = 0; y < TILE; ++y)
      for (int x = 0; x < TILE; ++x) plot(t, x, y, (y == 0 || y == 7) ? 0 : (y == 1 || y == 6) ? 2 : (x < k ? 3 : 1));
  }
}
// A horizontal meter `len` cells long showing `v` of `len * 8` pixels.
inline void meter(Ppu& p, Ppu::Plane plane, int x, int y, int len, int v, uint16_t meterBase, uint8_t pal) {
  for (int i = 0; i < len; ++i) {
    int k = v - i * TILE;
    k = k < 0 ? 0 : (k > 8 ? 8 : k);
    p.put(plane, x + i, y, cell(uint16_t(meterBase + k), pal));
  }
}

} // namespace mc::ppu
