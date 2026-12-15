#pragma once
#include <cstdint>
#include <cstring>

namespace mc::ppu {

// ============================================================================
// The picture chip: what the chip synth is for sound, this is for the screen. A screen is not a
// canvas but the parts of an 8-bit console's picture processor, and its look comes from their
// limits, as the chip's sound comes from four voices and a frame clock:
//
//   tiles      8 x 8 pixels, 2 bits a pixel (four colours), in four banks of 256 (CHR). A bank
//              is any array: art inked at boot into RAM (inkTiles) or a const table in flash.
//              Switching a bank swaps every tile drawn from it at once (animation for free).
//   palettes   a master palette of 64 colours (4 brightness rows x 16 columns); 8 background
//              and 8 sprite palettes of 4 master entries each. A sprite's colour 0 is clear.
//              Fading steps every colour a row up or down the master palette, never in between.
//   the map    background cells (tile, palette, flips, in front of sprites), 64 x 64 of them,
//              wrapping (512 x 512 pixels, two screens and more each way), scrolled by up to
//              four bands of screen rows, each with its own scroll (the status bar split).
//   the window a second plane of screen size over the map, unscrolled but movable as a whole;
//              cell 0 lets the map through. The status bar, the nav bar and overlays live here.
//   sprites    64 of 8 x 8 or 16 x 16 pixels, each a tile, a palette, flips, behind the map.
//
// What it does not copy, so that nothing hurts for no reason (the chip keeps its integers and
// drops the console's other pains the same way): any cell takes any palette (not one a 16 x 16
// block), sprites have no limit a line and never flicker, there are 1024 tiles, the master
// palette's colours are ours, and a bank in RAM is drawn into (CHR-RAM) for whatever is not
// tiles: a scope, a waveform, a big digit.
//
// Drawing is a picture processor's too: the screen is rendered a line at a time from the
// parts, so there is no frame buffer. The PPU remembers which 8 x 8 screen cells changed (a map
// or window write, a scroll, a palette that a cell used, a sprite that moved, a fade) and
// flush() renders and pushes only those, a row of cells at a time, through a 3.8 KB strip.
// Pure: no Arduino, no heap; the device's sink pushes the rectangles to its panel.
// ============================================================================

static constexpr int TILE = 8;
static constexpr int SCREEN_W = 240, SCREEN_H = 320;  // the handset held upright
static constexpr int COLS = SCREEN_W / TILE, ROWS = SCREEN_H / TILE;  // 30 x 40 screen cells
static constexpr int MAP = 64;                        // map cells each way
static constexpr int MAP_PX = MAP * TILE;             // 512
static constexpr int SPRITES = 64;
static constexpr int BANKS = 4, BANK_TILES = 256;
static constexpr int PALETTES = 8;
static constexpr int BANDS = 4;

// A tile: eight rows, each 16 bits, two a pixel, the leftmost pixel in bits 15-14.
static constexpr int TILE_WORDS = 8;

// A cell of the map or the window.
static constexpr uint16_t TILE_MASK = 0x03FF;
static constexpr uint16_t HFLIP = 1u << 13, VFLIP = 1u << 14, FRONT = 1u << 15;  // FRONT: over sprites marked BEHIND
inline constexpr uint16_t cell(uint16_t tile, uint8_t pal = 0, uint16_t flags = 0) {
  return uint16_t((tile & TILE_MASK) | ((pal & 7u) << 10) | flags);
}
inline constexpr uint16_t cellTile(uint16_t c) { return c & TILE_MASK; }
inline constexpr uint8_t cellPal(uint16_t c) { return (c >> 10) & 7u; }

// Sprite flags.
static constexpr uint8_t S_HFLIP = 1, S_VFLIP = 2, S_BEHIND = 4, S_BIG = 8, S_HIDDEN = 0x80;

struct Sprite {
  int16_t x = 0, y = 0;  // top left, in screen pixels (may be off screen)
  uint16_t tile = 0;     // S_BIG: this, +1, +16, +17 as a 16 x 16 block (a 16-wide sheet)
  uint8_t pal = 0;
  uint8_t flags = S_HIDDEN;
  bool operator==(const Sprite& o) const {
    return x == o.x && y == o.y && tile == o.tile && pal == o.pal && flags == o.flags;
  }
  int size() const { return (flags & S_BIG) ? 16 : 8; }
};

struct Band {
  uint8_t row = 0;       // first screen cell row this band covers (to the next band's)
  int16_t sx = 0, sy = 0;  // the map pixel shown at the band's left edge and at screen row 0's
};

// ---------------------------------------------------------------------------------------------
// The master palette: 16 columns of hue (0 grey, 1-12 the wheel from blue, 13 skin and wood,
// 14 black, 15 the phone LCD's green) in 4 rows of brightness, as RGB888 so it reads.
// ---------------------------------------------------------------------------------------------

static constexpr uint32_t MASTER_RGB[64] = {
  // row 0: deep
  0x3A3A44, 0x14207C, 0x2A1688, 0x48108A, 0x6A0E6E, 0x7A0C3A, 0x7C1410, 0x6E2C00,
  0x503E00, 0x2C4C00, 0x0C5410, 0x00503A, 0x0A4258, 0x4A2A1C, 0x000000, 0x1C2A1C,
  // row 1: strong
  0x7C7C88, 0x2E5CE8, 0x5C40F4, 0x8C34EC, 0xC02CC0, 0xD82C6C, 0xE04028, 0xD87010,
  0xB09A00, 0x64B000, 0x20B43C, 0x00B08C, 0x1C9CC0, 0x9C5C34, 0x000000, 0x4A6A3A,
  // row 2: light
  0xBCBCC8, 0x6EA2FF, 0x9A88FF, 0xC47CFF, 0xF474F0, 0xFF78A8, 0xFF8A64, 0xFFB040,
  0xF0D828, 0xA8EC38, 0x60F070, 0x3CF0C8, 0x48DCFF, 0xE0A070, 0x000000, 0x8FAE6A,
  // row 3: pale
  0xFCFCFC, 0xBCD4FF, 0xD0C8FF, 0xE4C4FF, 0xFCC4FA, 0xFFC8DC, 0xFFD0BC, 0xFFE0A8,
  0xFCF4A0, 0xDCFAA8, 0xB8FCC0, 0xA8FCEC, 0xA8F0FF, 0xFCDCC0, 0x000000, 0xC8D8A0,
};
static constexpr uint8_t BLACK = 0x0E, WHITE = 0x30;

inline constexpr uint16_t rgb565(uint32_t rgb) {
  return uint16_t(((rgb >> 8) & 0xF800) | ((rgb >> 5) & 0x07E0) | ((rgb >> 3) & 0x001F));
}

// A master entry after fading by `steps` rows (negative darker, positive lighter): past the
// deepest row a colour turns black, past the palest white, as an NES fade does.
inline constexpr uint8_t faded(uint8_t m, int steps) {
  if (steps == 0 || (m & 15) == 14) return m;
  int row = (m >> 4) + steps;
  if (row < 0) return BLACK;
  if (row > 3) return WHITE;
  return uint8_t((row << 4) | (m & 15));
}

// ---------------------------------------------------------------------------------------------
// Inking: art as text, a character a pixel ('.' or ' ' colour 0, '1' '2' '3' the others), cut
// into tiles left to right, top to bottom, `wTiles` across. `dst` takes wTiles * hTiles tiles.
// ---------------------------------------------------------------------------------------------

inline void inkTiles(uint16_t* dst, const char* const* rows, int wTiles, int hTiles) {
  for (int ty = 0; ty < hTiles; ++ty)
    for (int tx = 0; tx < wTiles; ++tx) {
      uint16_t* t = dst + (ty * wTiles + tx) * TILE_WORDS;
      for (int r = 0; r < TILE; ++r) {
        const char* line = rows[ty * TILE + r];
        uint16_t w = 0;
        for (int c = 0; c < TILE; ++c) {
          char ch = line[tx * TILE + c];
          uint16_t v = (ch >= '1' && ch <= '3') ? uint16_t(ch - '0') : 0;
          w |= uint16_t(v << (14 - 2 * c));
        }
        t[r] = w;
      }
    }
}

// One pixel of a tile into a CHR-RAM tile (for drawing scopes and the like).
inline void plot(uint16_t* tile, int x, int y, uint8_t colour) {
  const int sh = 14 - 2 * (x & 7);
  tile[y & 7] = uint16_t((tile[y & 7] & ~(3u << sh)) | ((colour & 3u) << sh));
}

// ---------------------------------------------------------------------------------------------

class Ppu {
public:
  enum Plane : uint8_t { BG, WIN };

  Ppu() { reset(); }

  void reset() {
    memset(map_, 0, sizeof map_);
    memset(win_, 0, sizeof win_);
    memcpy(mapShown_, map_, sizeof map_);
    memcpy(winShown_, win_, sizeof win_);
    memset(mapTouched_, 0, sizeof mapTouched_);
    memset(winTouched_, 0, sizeof winTouched_);
    memset(bgPal_, 0, sizeof bgPal_);
    memset(sprPal_, 0, sizeof sprPal_);
    for (auto& b : bank_) b = nullptr;
    for (auto& s : oam_) s = Sprite{};
    for (auto& s : shown_) s = Sprite{};
    bands_[0] = Band{};
    bandCount_ = 1;
    winX_ = winY_ = 0;
    winOn_ = true;
    fade_ = 0;
    memset(palUse_, 0, sizeof palUse_);
    swap_ = false;
    rebuildColours();
    markAll();
  }

  // --- tiles ---
  // `tiles`: BANK_TILES * TILE_WORDS words (or fewer, if nothing draws past them); null is blank.
  void setBank(uint8_t bank, const uint16_t* tiles) {
    if (bank_[bank & 3] == tiles) return;
    bank_[bank & 3] = tiles;
    markAll();
  }
  // After drawing into a tile of a RAM bank: every screen cell showing it is redrawn.
  void touchTile(uint16_t tile) {
    tile &= TILE_MASK;
    for (int r = 0; r < ROWS; ++r)
      for (int c = 0; c < COLS; ++c)
        if (shownTile_[r][c] == tile) mark(r, c);
    for (int i = 0; i < SPRITES; ++i) {
      const Sprite& s = shown_[i];
      if (s.flags & S_HIDDEN) continue;
      uint16_t t = s.tile & TILE_MASK;
      if (t == tile || ((s.flags & S_BIG) && (t + 1 == tile || t + 16 == tile || t + 17 == tile))) markSprite(s);
    }
  }

  // --- palettes ---
  void setBgPalette(uint8_t p, uint8_t c0, uint8_t c1, uint8_t c2, uint8_t c3) { setPal(p & 7, c0, c1, c2, c3, false); }
  void setSpritePalette(uint8_t p, uint8_t c0, uint8_t c1, uint8_t c2, uint8_t c3) { setPal(p & 7, c0, c1, c2, c3, true); }
  void setBgColour(uint8_t p, uint8_t i, uint8_t m) {
    const uint8_t* q = bgPal_[p & 7];
    uint8_t c[4] = {q[0], q[1], q[2], q[3]};
    c[i & 3] = m;
    setPal(p & 7, c[0], c[1], c[2], c[3], false);
  }
  const uint8_t* bgPalette(uint8_t p) const { return bgPal_[p & 7]; }
  // Every colour `steps` rows of the master palette darker (< 0) or lighter (> 0); -4 is black.
  void setFade(int8_t steps) {
    if (steps == fade_) return;
    fade_ = steps;
    rebuildColours();
    markAll();
  }
  int8_t fade() const { return fade_; }
  // Output RGB565 with its bytes swapped, as an SPI panel takes it from memory.
  void setSwapBytes(bool on) {
    swap_ = on;
    rebuildColours();
    markAll();
  }

  // --- the map and the window ---
  void put(Plane p, int x, int y, uint16_t c) {
    if (p == BG) {
      x &= MAP - 1, y &= MAP - 1;
      map_[y][x] = c;
      mapTouched_[y] |= uint64_t(1) << x;
    } else {
      if (x < 0 || y < 0 || x >= COLS || y >= ROWS) return;
      win_[y][x] = c;
      winTouched_[y] |= uint32_t(1) << x;
    }
  }
  uint16_t at(Plane p, int x, int y) const {
    if (p == BG) return map_[y & (MAP - 1)][x & (MAP - 1)];
    return (x < 0 || y < 0 || x >= COLS || y >= ROWS) ? 0 : win_[y][x];
  }
  void fill(Plane p, int x, int y, int w, int h, uint16_t c) {
    for (int j = 0; j < h; ++j)
      for (int i = 0; i < w; ++i) put(p, x + i, y + j, c);
  }

  // Bands: screen rows from `row` on scroll by (sx, sy) until the next band's row. Band 0
  // always starts at row 0. Bands are kept in order of row.
  void setBands(const Band* b, uint8_t n) {
    n = n < 1 ? 1 : (n > BANDS ? BANDS : n);
    bool same = n == bandCount_;
    for (uint8_t i = 0; same && i < n; ++i)
      same = b[i].row == bands_[i].row && b[i].sx == bands_[i].sx && b[i].sy == bands_[i].sy;
    if (same) return;
    for (uint8_t i = 0; i < n; ++i) {
      // only the bands whose scroll or extent changed are redrawn
      bool changed = i >= bandCount_ || b[i].row != bands_[i].row || b[i].sx != bands_[i].sx || b[i].sy != bands_[i].sy;
      int r1 = i + 1 < n ? b[i + 1].row : ROWS;
      if (i + 1 < bandCount_ && i + 1 < n && bands_[i + 1].row != b[i + 1].row) changed = true;
      if (changed) markRect(0, b[i].row * TILE, SCREEN_W, (r1 - b[i].row) * TILE);
    }
    for (uint8_t i = 0; i < n; ++i) bands_[i] = b[i];
    bands_[0].row = 0;
    bandCount_ = n;
  }
  void scroll(int16_t sx, int16_t sy) {
    Band b{0, sx, sy};
    setBands(&b, 1);
  }
  const Band& band(uint8_t i) const { return bands_[i]; }
  uint8_t bandCount() const { return bandCount_; }

  void setWindow(int16_t x, int16_t y, bool on = true) {
    if (x == winX_ && y == winY_ && on == winOn_) return;
    markRect(winX_, winY_, SCREEN_W, SCREEN_H);
    winX_ = x, winY_ = y, winOn_ = on;
    markRect(winX_, winY_, SCREEN_W, SCREEN_H);
  }

  // --- sprites --- written freely; flush() finds which moved or changed.
  Sprite& sprite(uint8_t i) { return oam_[i % SPRITES]; }
  void hideSprites(uint8_t from = 0, uint8_t to = SPRITES) {
    for (uint8_t i = from; i < to && i < SPRITES; ++i) oam_[i].flags |= S_HIDDEN;
  }

  // --- drawing ---
  void markAll() { memset(dirty_, 1, sizeof dirty_); }
  void markRect(int x, int y, int w, int h) {
    int c0 = x < 0 ? 0 : x / TILE, r0 = y < 0 ? 0 : y / TILE;
    int c1 = (x + w - 1) / TILE, r1 = (y + h - 1) / TILE;
    if (x + w <= 0 || y + h <= 0) return;
    if (c1 >= COLS) c1 = COLS - 1;
    if (r1 >= ROWS) r1 = ROWS - 1;
    for (int r = r0; r <= r1; ++r)
      for (int c = c0; c <= c1; ++c) dirty_[r][c] = 1;
  }
  bool dirty() const {
    for (int r = 0; r < ROWS; ++r)
      for (int c = 0; c < COLS; ++c)
        if (dirty_[r][c]) return true;
    return false;
  }

  // One screen line from x0 to x1 (exclusive) into `out` (RGB565).
  void renderLine(int y, int x0, int x1, uint16_t* out) {
    const Band& b = bandFor(y / TILE);
    uint8_t opaque[SCREEN_W];  // the map or window drew a colour other than 0 there (for BEHIND)
    uint8_t front[SCREEN_W];   // ... from a FRONT cell
    // the map
    const int my = (y + b.sy) & (MAP_PX - 1);
    for (int x = x0; x < x1;) {
      const int mx = (x + b.sx) & (MAP_PX - 1);
      const uint16_t c = map_[my >> 3][mx >> 3];
      int run = TILE - (mx & 7);
      if (x + run > x1) run = x1 - x;
      drawCellRun(c, mx & 7, my & 7, run, out + x, opaque + x, front + x);
      usePal(y, x, x + run, uint16_t(1u << cellPal(c)));
      x += run;
    }
    // the window
    const int wy = y - winY_;
    if (winOn_ && wy >= 0 && wy < SCREEN_H) {
      int xs = x0 > winX_ ? x0 : winX_, xe = x1 < winX_ + SCREEN_W ? x1 : winX_ + SCREEN_W;
      for (int x = xs; x < xe;) {
        const int wx = x - winX_;
        const uint16_t c = win_[wy >> 3][wx >> 3];
        int run = TILE - (wx & 7);
        if (x + run > xe) run = xe - x;
        if (c) drawCellRun(c, wx & 7, wy & 7, run, out + x, opaque + x, front + x), usePal(y, x, x + run, uint16_t(1u << cellPal(c)));
        x += run;
      }
    }
    // sprites, the lowest index in front: drawn from the back
    for (int i = SPRITES - 1; i >= 0; --i) {
      const Sprite& s = shown_[i];
      if (s.flags & S_HIDDEN) continue;
      const int size = s.size();
      int sy = y - s.y;
      if (sy < 0 || sy >= size) continue;
      if (s.flags & S_VFLIP) sy = size - 1 - sy;
      const int xs = s.x > x0 ? s.x : x0, xe = s.x + size < x1 ? s.x + size : x1;
      if (xs >= xe) continue;
      const uint16_t* pal = sprColour_[s.pal & 7];
      for (int x = xs; x < xe; ++x) {
        int sx = x - s.x;
        if (s.flags & S_HFLIP) sx = size - 1 - sx;
        uint16_t t = s.tile & TILE_MASK;
        if (size == 16) t = uint16_t(t + (sx >> 3) + ((sy >> 3) << 4));
        const uint8_t v = pixel(t, sx & 7, sy & 7);
        if (!v) continue;
        if (front[x]) continue;
        if ((s.flags & S_BEHIND) && opaque[x]) continue;
        out[x] = pal[v];
      }
      usePal(y, xs, xe, uint16_t(0x100u << (s.pal & 7)));
    }
  }

  // The whole screen into `frame` (SCREEN_W * SCREEN_H), clearing what was dirty.
  void render(uint16_t* frame) {
    syncSprites();
    memset(palUse_, 0, sizeof palUse_);
    for (int y = 0; y < SCREEN_H; ++y) renderLine(y, 0, SCREEN_W, frame + y * SCREEN_W);
    memset(dirty_, 0, sizeof dirty_);
  }

  // What changed since the last flush, pushed as runs of cells: sink(x, y, w, h, pixels) with
  // `pixels` w * h RGB565 row by row. Returns the number of cells pushed.
  template <class Sink>
  int flush(Sink&& sink) {
    syncSprites();
    static uint16_t strip[SCREEN_W * TILE];
    int pushed = 0;
    for (int r = 0; r < ROWS; ++r)
      for (int c = 0; c < COLS;) {
        if (!dirty_[r][c]) { ++c; continue; }
        int e = c;
        while (e < COLS && dirty_[r][e]) dirty_[r][e++] = 0;
        const int x = c * TILE, w = (e - c) * TILE;
        for (int k = c; k < e; ++k) palUse_[r][k] = 0;
        for (int j = 0; j < TILE; ++j) renderLine(r * TILE + j, x, x + w, strip + j * w - x);  // renderLine writes at out[x]
        sink(x, r * TILE, w, TILE, strip);
        pushed += e - c;
        c = e;
      }
    return pushed;
  }

private:
  uint16_t map_[MAP][MAP];
  uint16_t win_[ROWS][COLS];
  // What the screen was last drawn from: a write marks its cell touched, and flush() redraws
  // only the touched cells that differ, so a screen drawn over itself (a frame, then text on
  // it) costs nothing where it ends up the same.
  uint16_t mapShown_[MAP][MAP];
  uint16_t winShown_[ROWS][COLS];
  uint64_t mapTouched_[MAP];
  uint32_t winTouched_[ROWS];
  const uint16_t* bank_[BANKS];
  uint8_t bgPal_[PALETTES][4], sprPal_[PALETTES][4];
  uint16_t bgColour_[PALETTES][4], sprColour_[PALETTES][4];
  Sprite oam_[SPRITES], shown_[SPRITES];
  Band bands_[BANDS];
  uint8_t bandCount_;
  int16_t winX_, winY_;
  bool winOn_;
  int8_t fade_;
  bool swap_;
  uint8_t dirty_[ROWS][COLS];
  uint16_t palUse_[ROWS][COLS];    // bits 0-7 background palettes, 8-15 sprite palettes drawn there
  uint16_t shownTile_[ROWS][COLS];  // the map's or window's tile last drawn there (touchTile)

  uint8_t pixel(uint16_t tile, int x, int y) const {
    const uint16_t* b = bank_[(tile >> 8) & 3];
    if (!b) return 0;
    return (b[(tile & 0xFF) * TILE_WORDS + y] >> (14 - 2 * x)) & 3;
  }

  void drawCellRun(uint16_t c, int fx, int fy, int run, uint16_t* out, uint8_t* opaque, uint8_t* front) {
    const uint16_t t = cellTile(c);
    const uint16_t* pal = bgColour_[cellPal(c)];
    const int ty = (c & VFLIP) ? 7 - fy : fy;
    const uint16_t* b = bank_[(t >> 8) & 3];
    const uint16_t row = b ? b[(t & 0xFF) * TILE_WORDS + ty] : 0;
    const bool f = c & FRONT;
    for (int i = 0; i < run; ++i) {
      const int tx = (c & HFLIP) ? 7 - (fx + i) : fx + i;
      const uint8_t v = (row >> (14 - 2 * tx)) & 3;
      out[i] = pal[v];
      opaque[i] = v != 0, front[i] = f && v;
    }
  }

  const Band& bandFor(int row) const {
    uint8_t i = 0;
    while (i + 1 < bandCount_ && bands_[i + 1].row <= row) ++i;
    return bands_[i];
  }

  void setPal(uint8_t p, uint8_t c0, uint8_t c1, uint8_t c2, uint8_t c3, bool spr) {
    uint8_t* q = spr ? sprPal_[p] : bgPal_[p];
    if (q[0] == c0 && q[1] == c1 && q[2] == c2 && q[3] == c3) return;
    q[0] = c0, q[1] = c1, q[2] = c2, q[3] = c3;
    rebuildColours();
    const uint16_t bit = uint16_t(spr ? (0x100u << p) : (1u << p));
    for (int r = 0; r < ROWS; ++r)
      for (int c = 0; c < COLS; ++c)
        if (palUse_[r][c] & bit) dirty_[r][c] = 1;
  }

  void rebuildColours() {
    for (int p = 0; p < PALETTES; ++p)
      for (int i = 0; i < 4; ++i) {
        bgColour_[p][i] = out565(faded(bgPal_[p][i] & 63, fade_));
        sprColour_[p][i] = out565(faded(sprPal_[p][i] & 63, fade_));
      }
  }
  uint16_t out565(uint8_t m) const {
    uint16_t v = rgb565(MASTER_RGB[m & 63]);
    return swap_ ? uint16_t((v >> 8) | (v << 8)) : v;
  }

  void mark(int r, int c) { dirty_[r][c] = 1; }
  void usePal(int y, int x0, int x1, uint16_t bit) {
    for (int c = x0 / TILE; c <= (x1 - 1) / TILE; ++c) palUse_[y / TILE][c] |= bit;
  }

  void markMapCell(int mx, int my) {
    for (uint8_t i = 0; i < bandCount_; ++i) {
      const Band& b = bands_[i];
      const int r0 = b.row * TILE, r1 = (i + 1 < bandCount_ ? bands_[i + 1].row : ROWS) * TILE;
      int x = (mx * TILE - b.sx) & (MAP_PX - 1), y = (my * TILE - b.sy) & (MAP_PX - 1);
      if (x > MAP_PX - TILE) x -= MAP_PX;  // partly in from the left or the top
      if (y > MAP_PX - TILE) y -= MAP_PX;
      if (x >= SCREEN_W || y + TILE <= r0 || y >= r1) continue;
      const int y0 = y < r0 ? r0 : y, y1 = y + TILE > r1 ? r1 : y + TILE;
      markRect(x, y0, TILE, y1 - y0);
    }
  }

  void markSprite(const Sprite& s) { markRect(s.x, s.y, s.size(), s.size()); }

  void syncSprites() {
    for (int y = 0; y < MAP; ++y) {
      if (!mapTouched_[y]) continue;
      for (int x = 0; x < MAP; ++x)
        if ((mapTouched_[y] >> x & 1) && map_[y][x] != mapShown_[y][x]) mapShown_[y][x] = map_[y][x], markMapCell(x, y);
      mapTouched_[y] = 0;
    }
    for (int y = 0; y < ROWS; ++y) {
      if (!winTouched_[y]) continue;
      for (int x = 0; x < COLS; ++x)
        if ((winTouched_[y] >> x & 1) && win_[y][x] != winShown_[y][x])
          winShown_[y][x] = win_[y][x], markRect(x * TILE + winX_, y * TILE + winY_, TILE, TILE);
      winTouched_[y] = 0;
    }
    for (int i = 0; i < SPRITES; ++i) {
      const Sprite &a = shown_[i], &b = oam_[i];
      const bool ah = a.flags & S_HIDDEN, bh = b.flags & S_HIDDEN;
      if (ah && bh) continue;
      if (a == b) continue;
      if (!ah) markSprite(a);
      if (!bh) markSprite(b);
      shown_[i] = b;
    }
    // what each dirty cell will show, for touchTile
    for (int r = 0; r < ROWS; ++r)
      for (int c = 0; c < COLS; ++c) {
        if (!dirty_[r][c]) continue;
        const Band& b = bandFor(r);
        const uint16_t w = (winOn_ && c * TILE - winX_ >= 0 && r * TILE - winY_ >= 0 && c * TILE - winX_ < SCREEN_W && r * TILE - winY_ < SCREEN_H)
                               ? win_[(r * TILE - winY_) / TILE][(c * TILE - winX_) / TILE] : 0;
        const uint16_t m = map_[((r * TILE + b.sy) & (MAP_PX - 1)) >> 3][((c * TILE + b.sx) & (MAP_PX - 1)) >> 3];
        shownTile_[r][c] = cellTile(w ? w : m);
      }
  }
};

} // namespace mc::ppu
