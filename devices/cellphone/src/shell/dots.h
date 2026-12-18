#pragma once
// Dot panels: a part of the screen that is not tiles but dots, drawn into CHR-RAM tiles the 8-bit
// way (a scope, a curve). Each dot is 2 x 2 pixels, so a tile holds 4 x 4 of them, and a panel of
// W x H tiles is a little screen of 4W x 4H dots with its own font (3 x 5 dots, or the 8 x 8 font
// a dot a pixel).
//
// The phone's LCD is one, made to look like a 90s phone's: every dot's corner pixel is left as
// the gap (colour 0), so the pixel grid shows; a dot that goes out lingers a few frames before it
// is gone and a dot coming on takes two (ghosting, as slow liquid crystal does); its four colours
// are gap, off, ghost and on, and the contrast wheel only changes the palette. Its tiles are
// written only where they changed, and only their cells are pushed. Pure.
#include <cstdint>
#include <cstring>

#include <microcell/ppu/font8x8.h>
#include <microcell/ppu/ppu.h>

#include "../face/tiles.h"

namespace cellphone::dots {

using namespace mc::ppu;

// A 3 x 5 font: five rows of three dots, '1' on.
struct Small {
  char c;
  const char* rows;
};
static const Small SMALL[] = {
    {'0', "111101101101111"}, {'1', "010110010010111"}, {'2', "111001111100111"}, {'3', "111001111001111"},
    {'4', "101101111001001"}, {'5', "111100111001111"}, {'6', "111100111101111"}, {'7', "111001010010010"},
    {'8', "111101111101111"}, {'9', "111101111001111"}, {'A', "010101111101101"}, {'B', "110101110101110"},
    {'C', "011100100100011"}, {'D', "110101101101110"}, {'E', "111100110100111"}, {'F', "111100110100100"},
    {'G', "011100101101011"}, {'H', "101101111101101"}, {'I', "111010010010111"}, {'J', "001001001101010"},
    {'K', "101101110101101"}, {'L', "100100100100111"}, {'M', "101111111101101"}, {'N', "110101101101101"},
    {'O', "010101101101010"}, {'P', "110101110100100"}, {'Q', "010101101110011"}, {'R', "110101110101101"},
    {'S', "011100010001110"}, {'T', "111010010010010"}, {'U', "101101101101111"}, {'V', "101101101101010"},
    {'W', "101101111111101"}, {'X', "101101010101101"}, {'Y', "101101010010010"}, {'Z', "111001010100111"},
    {'.', "000000000000010"}, {':', "000010000010000"}, {'-', "000000111000000"}, {'>', "100010001010100"},
    {'<', "001010100010001"}, {'*', "101010111010101"}, {'#', "101111101111101"}, {'/', "001001010100100"},
    {'+', "000010111010000"}, {'!', "010010010000010"}, {'?', "110001010000010"}, {'%', "101001010100101"},
    {'\'', "010010000000000"}, {'=', "000111000111000"}, {',', "000000000010100"}, {'(', "010100100100010"},
    {')', "010001001001010"},
};
inline const char* small(char c) {
  if (c == 'm') return "000000111111101";  // a chord's minor and flat stay lower case
  if (c == 'b') return "100100110101110";
  if (c >= 'a' && c <= 'z') c = char(c - 'a' + 'A');
  for (const Small& g : SMALL)
    if (g.c == c) return g.rows;
  return nullptr;  // a space, or anything without a glyph
}

template <int W, int H>
class Panel {
public:
  static constexpr int TW = W, TH = H, DW = W * 4, DH = H * 4;

  // The tiles this panel draws into, W x H of them, row by row (any tiles of RAM banks).
  void bind(const uint16_t* tiles) { memcpy(tiles_, tiles, sizeof tiles_); }
  uint16_t tile(int tx, int ty) const { return tiles_[ty * W + tx]; }

  // --- drawing, into what the next commit shows ---
  void clear() { memset(want_, 0, sizeof want_); }
  void dot(int x, int y, uint8_t c = 3) {
    if (x >= 0 && y >= 0 && x < DW && y < DH) want_[y * DW + x] = c;
  }
  void fill(int x, int y, int w, int h, uint8_t c = 3) {
    for (int j = 0; j < h; ++j)
      for (int i = 0; i < w; ++i) dot(x + i, y + j, c);
  }
  void line(int x0, int y0, int x1, int y1, uint8_t c = 3) {
    const int dx = x1 > x0 ? x1 - x0 : x0 - x1, dy = y1 > y0 ? y0 - y1 : y1 - y0;
    const int sx = x0 < x1 ? 1 : -1, sy = y0 < y1 ? 1 : -1;
    int e = dx + dy;
    for (;;) {
      dot(x0, y0, c);
      if (x0 == x1 && y0 == y1) return;
      const int e2 = 2 * e;
      if (e2 >= dy) e += dy, x0 += sx;
      if (e2 <= dx) e += dx, y0 += sy;
    }
  }
  // 3 x 5 text, four dots a character; returns where it ended.
  int text(int x, int y, const char* s, uint8_t c = 3) {
    for (; *s; ++s, x += 4) {
      const char* g = small(*s);
      if (!g) continue;
      for (int r = 0; r < 5; ++r)
        for (int k = 0; k < 3; ++k)
          if (g[r * 3 + k] == '1') dot(x + k, y + r, c);
    }
    return x;
  }
  int textRight(int right, int y, const char* s, uint8_t c = 3) { return text(right - int(strlen(s)) * 4 + 1, y, s, c); }
  // The 8 x 8 font, a dot a pixel: eight dots a character.
  int big(int x, int y, const char* s, uint8_t c = 3) {
    for (; *s; ++s, x += 8) {
      if (*s < FONT_FIRST || *s >= FONT_FIRST + FONT_COUNT) continue;
      const uint8_t* g = FONT8X8[*s - FONT_FIRST];
      for (int r = 0; r < 8; ++r)
        for (int k = 0; k < 8; ++k)
          if ((g[r] >> k) & 1) dot(x + k, y + r, c);
    }
    return x;
  }

  // --- showing it ---
  // Turns what was drawn into the tiles, writing only those that changed and marking their cells
  // at screen pixel (sx, sy). LCD (`lcd`): any colour is "on"; dots come on in two frames and go out
  // over GHOST frames; the grid's gap in each dot's corner. Otherwise a dot shows its colour (with
  // `grid`, the gap too: a colour LCD, its colour 0 the glass). Returns the tiles rewritten.
  static constexpr uint8_t GHOST = 6;
  int commit(Ppu& p, tiles::Chr& chr, int sx, int sy, bool lcd, bool grid = false) {
    for (int i = 0; i < DW * DH; ++i) {
      if (!lcd) {
        shown_[i] = want_[i];
        continue;
      }
      uint8_t v = vis_[i];
      v = want_[i] ? uint8_t(v + GHOST > 2 * GHOST ? 2 * GHOST : v + GHOST) : uint8_t(v > 2 ? v - 2 : 0);
      vis_[i] = v;
      shown_[i] = v >= 2 * GHOST - 1 ? 3 : (v ? 2 : 1);  // on, ghost, off
    }
    int changed = 0;
    for (int ty = 0; ty < H; ++ty)
      for (int tx = 0; tx < W; ++tx) {
        uint16_t words[TILE_WORDS];
        for (int r = 0; r < TILE; ++r) {
          const uint8_t* row = shown_ + (ty * 4 + r / 2) * DW + tx * 4;
          uint16_t w = 0;
          for (int px = 0; px < TILE; ++px) {
            uint8_t c = row[px / 2];
            if ((lcd || grid) && (r & 1) && (px & 1)) c = 0;  // the grid
            w = uint16_t(w | (c << (14 - 2 * px)));
          }
          words[r] = w;
        }
        uint16_t* t = chr.tile(tiles_[ty * W + tx]);
        if (memcmp(t, words, sizeof words) == 0) continue;
        memcpy(t, words, sizeof words);
        p.markRect(sx + tx * TILE, sy + ty * TILE, TILE, TILE);
        ++changed;
      }
    return changed;
  }

  // Put the panel's cells on layer `l` at cell (x, y) in palette `pal`.
  void place(Ppu& p, Ppu::Layer l, int x, int y, uint8_t pal) const {
    for (int ty = 0; ty < H; ++ty)
      for (int tx = 0; tx < W; ++tx) p.put(l, x + tx, y + ty, cell(tiles_[ty * W + tx], pal));
  }

private:
  uint16_t tiles_[W * H] = {};
  uint8_t want_[DW * DH] = {};
  uint8_t vis_[DW * DH] = {};
  uint8_t shown_[DW * DH] = {};
};

}  // namespace cellphone::dots
