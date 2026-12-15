#pragma once
// A painted scene, the way 8-bit art was made: pixels in four colours, a palette for each 8 x 8
// cell, then cut into tiles with the repeats folded together and laid on a layer as cells. The
// concept art paints the lab with it; the firmware will get scenes baked by a tool into flash
// the same way (tiles + cells), not painted at run time. Desktop only (std::vector, std::map).
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <map>
#include <vector>

#include <microcell/ppu/ppu.h>

namespace cellphone::scene {

using namespace mc::ppu;

struct Canvas {
  int w, h;  // pixels, multiples of 8
  std::vector<uint8_t> px, pal;
  Canvas(int w_, int h_) : w(w_), h(h_), px(size_t(w_ * h_), 0), pal(size_t(w_ / 8 * (h_ / 8)), 0) {}

  void set(int x, int y, uint8_t c) {
    if (x >= 0 && y >= 0 && x < w && y < h) px[size_t(y * w + x)] = c & 3;
  }
  uint8_t get(int x, int y) const { return (x >= 0 && y >= 0 && x < w && y < h) ? px[size_t(y * w + x)] : 0; }
  // the palette of the cells x0..x0+cw, y0..y0+ch (in cells)
  void palette(int cx, int cy, int cw, int ch, uint8_t p) {
    for (int j = cy; j < cy + ch; ++j)
      for (int i = cx; i < cx + cw; ++i)
        if (i >= 0 && j >= 0 && i < w / 8 && j < h / 8) pal[size_t(j * (w / 8) + i)] = p;
  }
  void rect(int x, int y, int rw, int rh, uint8_t c) {
    for (int j = y; j < y + rh; ++j)
      for (int i = x; i < x + rw; ++i) set(i, j, c);
  }
  void outline(int x, int y, int rw, int rh, uint8_t c) {
    for (int i = x; i < x + rw; ++i) set(i, y, c), set(i, y + rh - 1, c);
    for (int j = y; j < y + rh; ++j) set(x, j, c), set(x + rw - 1, j, c);
  }
  // two colours in a checker (a dither)
  void dither(int x, int y, int rw, int rh, uint8_t a, uint8_t b) {
    for (int j = y; j < y + rh; ++j)
      for (int i = x; i < x + rw; ++i) set(i, j, ((i + j) & 1) ? b : a);
  }
  void disc(int cx, int cy, int r, uint8_t c) {
    for (int j = -r; j <= r; ++j)
      for (int i = -r; i <= r; ++i)
        if (i * i + j * j <= r * r + r / 2) set(cx + i, cy + j, c);
  }
  void ring(int cx, int cy, int r0, int r1, uint8_t c) {
    for (int j = -r1; j <= r1; ++j)
      for (int i = -r1; i <= r1; ++i) {
        const int d = i * i + j * j;
        if (d <= r1 * r1 + r1 / 2 && d >= r0 * r0 - r0 / 2) set(cx + i, cy + j, c);
      }
  }
  void line(int x0, int y0, int x1, int y1, uint8_t c) {
    int dx = std::abs(x1 - x0), dy = -std::abs(y1 - y0), sx = x0 < x1 ? 1 : -1, sy = y0 < y1 ? 1 : -1, e = dx + dy;
    for (;;) {
      set(x0, y0, c);
      if (x0 == x1 && y0 == y1) break;
      const int e2 = 2 * e;
      if (e2 >= dy) e += dy, x0 += sx;
      if (e2 <= dx) e += dx, y0 += sy;
    }
  }
};

// Where baked tiles may go: runs of free tiles in CHR.
struct Pool {
  std::vector<uint16_t> free;  // tile numbers
  void add(uint16_t first, int n) {
    for (int i = 0; i < n; ++i) free.push_back(uint16_t(first + i));
  }
};

// Cut `c` into tiles, fold repeats (also flipped ones), write them into `chr` (tile -> words)
// from the pool, and lay the cells on layer `l` at (cx, cy). Returns the tiles it used.
template <class Chr>
inline int bake(const Canvas& c, Chr& chr, Pool& pool, Ppu& p, Ppu::Layer l, int cx, int cy) {
  std::map<std::vector<uint16_t>, uint16_t> seen;
  size_t next = 0;
  const int cw = c.w / 8, ch = c.h / 8;
  for (int ty = 0; ty < ch; ++ty)
    for (int tx = 0; tx < cw; ++tx) {
      std::vector<uint16_t> words(8), hf(8), vf(8);
      for (int y = 0; y < 8; ++y) {
        uint16_t w = 0, wh = 0;
        for (int x = 0; x < 8; ++x) {
          const uint8_t v = c.get(tx * 8 + x, ty * 8 + y);
          w |= uint16_t(v << (14 - 2 * x));
          wh |= uint16_t(v << (2 * x));
        }
        words[size_t(y)] = w, hf[size_t(y)] = wh;
      }
      for (int y = 0; y < 8; ++y) vf[size_t(y)] = words[size_t(7 - y)];
      const uint8_t pal = c.pal[size_t(ty * cw + tx)];
      uint16_t flags = 0, tile;
      auto it = seen.find(words);
      if (it == seen.end() && (it = seen.find(hf)) != seen.end()) flags = HFLIP;
      if (it == seen.end() && (it = seen.find(vf)) != seen.end()) flags = VFLIP;
      if (it != seen.end()) tile = it->second;
      else {
        if (next >= pool.free.size()) {
          fprintf(stderr, "scene: out of tiles at cell %d,%d\n", tx, ty);
          return int(next);
        }
        tile = pool.free[next++];
        uint16_t* t = chr.tile(tile);
        for (int y = 0; y < 8; ++y) t[y] = words[size_t(y)];
        seen[words] = tile;
      }
      p.put(l, cx + tx, cy + ty, cell(tile, pal, flags));
    }
  return int(next);
}

} // namespace cellphone::scene
