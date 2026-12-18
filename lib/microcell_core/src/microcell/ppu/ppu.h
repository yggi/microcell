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
//              is any array: art inked at boot into RAM (inkTiles), or baked by a tool into a
//              const table in flash. Switching a bank swaps every tile drawn from it at once.
//   palettes   a master palette of 64 colours (4 brightness rows x 16 columns); 8 background
//              and 8 sprite palettes of 4 master entries each. A sprite's colour 0 is clear.
//              Fading steps colours a row up or down the master palette, never in between.
//   layers     two background layers, back and front, each a map of cells (tile, palette,
//              flips, in front of sprites) 64 x 64 of them, wrapping (512 x 512 pixels),
//              scrolled by up to four bands of screen rows with a scroll each. The front layer
//              lets the back through where its cell is tile 0 (KEY_CELL: panels, bars, text)
//              or, also, where its pixel is colour 0 (KEY_COLOUR: scenery over scenery).
//   sprites    64 of 8 x 8 or 16 x 16 pixels, each a tile, a palette, flips, behind the layers.
//
// Things move the 8-bit way, which is also the cheap way on an SPI panel: sprites for what
// moves, palette effects for what glows, flows or blinks (cycling colours through the entries
// of one palette repaints only the cells that use it), a tile rewritten in RAM for a gauge or a
// belt, and cells replaced in a pattern for a change of screen (kit.h's wipe). A scroll or a
// fade repaints everything a band or the screen holds, so they are for rare moments.
//
// What it does not copy, so that nothing hurts for no reason (the chip keeps its integers and
// drops the console's other pains the same way): any cell takes any palette (not one a 16 x 16
// block), sprites have no limit a line and never flicker, there are 1024 tiles, the master
// palette's colours are ours, and a bank in RAM is drawn into (CHR-RAM) for whatever is not
// tiles: a scope, a waveform, a wheel's pegs.
//
// Drawing is a picture processor's too: the screen is rendered a line at a time from the
// parts, so there is no frame buffer. A write marks its cell; flush() works out which 8 x 8
// screen cells changed (a cell that differs from what was drawn, a scroll, a palette a cell
// used, a sprite that moved, a fade) and renders and pushes only those, a run of cells at a
// time, through a 3.8 KB strip. Pure: no Arduino, no heap; the sink pushes rectangles.
// ============================================================================

static constexpr int TILE = 8;
static constexpr int SCREEN_W = 240, SCREEN_H = 320;  // the handset held upright
static constexpr int COLS = SCREEN_W / TILE, ROWS = SCREEN_H / TILE;  // 30 x 40 screen cells
static constexpr int MAP = 64;                        // map cells each way
static constexpr int MAP_PX = MAP * TILE;             // 512
static constexpr int LAYERS = 2;
static constexpr int SPRITES = 64;
static constexpr int BANKS = 4, BANK_TILES = 256;
static constexpr int PALETTES = 8;
static constexpr int BANDS = 4;

// A tile: eight rows, each 16 bits, two a pixel, the leftmost pixel in bits 15-14.
static constexpr int TILE_WORDS = 8;

// A cell of a layer.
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
  uint8_t row = 0;         // first screen cell row this band covers (to the next band's)
  int16_t sx = 0, sy = 0;  // the band shows layer pixel (x + sx, y + sy) at screen (x, y)
};

enum Key : uint8_t { KEY_CELL = 0, KEY_COLOUR = 1 };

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
  // row 2: neon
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

// One pixel of a tile into a CHR-RAM tile (for drawing gauges and the like).
inline void plot(uint16_t* tile, int x, int y, uint8_t colour) {
  const int sh = 14 - 2 * (x & 7);
  tile[y & 7] = uint16_t((tile[y & 7] & ~(3u << sh)) | ((colour & 3u) << sh));
}

// ---------------------------------------------------------------------------------------------

class Ppu {
public:
  enum Layer : uint8_t { BACK = 0, FORE = 1 };

  Ppu() { reset(); }

  void reset() {
    memset(map_, 0, sizeof map_);
    memcpy(shownMap_, map_, sizeof map_);
    memset(touched_, 0, sizeof touched_);
    memset(bgPal_, 0, sizeof bgPal_);
    memset(sprPal_, 0, sizeof sprPal_);
    for (auto& b : bank_) b = nullptr;
    for (auto& s : oam_) s = Sprite{};
    for (auto& s : shown_) s = Sprite{};
    for (int l = 0; l < LAYERS; ++l) {
      bands_[l][0] = Band{};
      bandCount_[l] = 1;
      on_[l] = true;
      key_[l] = KEY_CELL;
    }
    fade_ = 0, drift_ = 0;
    splitRow_ = 0;
    swap_ = false;
    memset(palUse_, 0, sizeof palUse_);
    memset(shownTile_, 0, sizeof shownTile_);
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
    for (int l = 0; l < LAYERS; ++l)
      for (int r = 0; r < ROWS; ++r)
        for (int c = 0; c < COLS; ++c)
          if (shownTile_[l][r][c] == tile) dirty_[r][c] = 1;
    for (int i = 0; i < SPRITES; ++i) {
      const Sprite& s = shown_[i];
      if (s.flags & S_HIDDEN) continue;
      uint16_t t = s.tile & TILE_MASK;
      if (t == tile || ((s.flags & S_BIG) && (t + 1 == tile || t + 16 == tile || t + 17 == tile))) markSprite(s);
    }
  }

  // --- palettes: the cheap effects. A change repaints only the cells drawn with that palette.
  void setBgPalette(uint8_t p, uint8_t c0, uint8_t c1, uint8_t c2, uint8_t c3) { setPal(p & 7, c0, c1, c2, c3, false); }
  void setSpritePalette(uint8_t p, uint8_t c0, uint8_t c1, uint8_t c2, uint8_t c3) { setPal(p & 7, c0, c1, c2, c3, true); }
  void setColour(uint8_t p, uint8_t i, uint8_t m, bool sprite = false) {
    const uint8_t* q = sprite ? sprPal_[p & 7] : bgPal_[p & 7];
    uint8_t c[4] = {q[0], q[1], q[2], q[3]};
    c[i & 3] = m;
    setPal(p & 7, c[0], c[1], c[2], c[3], sprite);
  }
  // Colours 1, 2, 3 of a palette one step round (2 takes 1's, 3 takes 2's, 1 takes 3's): bubbles
  // rise, belts run, sparks crawl, where the art paints them in repeating 1-2-3 bands.
  void cycle(uint8_t p, bool sprite = false) {
    const uint8_t* q = sprite ? sprPal_[p & 7] : bgPal_[p & 7];
    setPal(p & 7, q[0], q[3], q[1], q[2], sprite);
  }
  const uint8_t* bgPalette(uint8_t p) const { return bgPal_[p & 7]; }
  // A raster split, as the old consoles changed a palette partway down the screen: background
  // palette `p` shows these colours above screen cell row `row`, and its own from there down. One
  // split at a time; row 0 ends it. (The cell-phone's home: its LCD's four colours over the cards.)
  void setBgPaletteAbove(uint8_t row, uint8_t p, uint8_t c0, uint8_t c1, uint8_t c2, uint8_t c3) {
    p &= 7;
    if (row == splitRow_ && p == splitPal_ && splitPal4_[0] == c0 && splitPal4_[1] == c1 && splitPal4_[2] == c2 && splitPal4_[3] == c3)
      return;
    const uint8_t rows = row > splitRow_ ? row : splitRow_, bits = uint8_t((1u << p) | (splitRow_ ? 1u << splitPal_ : 0));
    splitRow_ = row > ROWS ? uint8_t(ROWS) : row, splitPal_ = p;
    splitPal4_[0] = c0, splitPal4_[1] = c1, splitPal4_[2] = c2, splitPal4_[3] = c3;
    rebuildColours();
    for (int r = 0; r < rows && r < ROWS; ++r)
      for (int c = 0; c < COLS; ++c)
        if (palUse_[r][c] & bits) dirty_[r][c] = 1;
  }
  uint8_t splitRow() const { return splitRow_; }
  const uint8_t* spritePalette(uint8_t p) const { return sprPal_[p & 7]; }
  // Every colour `steps` rows of the master palette darker (< 0) or lighter (> 0); -4 is black.
  // It repaints the whole screen: for the rare moment (power on, a dropped call).
  void setFade(int8_t steps) {
    if (steps == fade_) return;
    fade_ = steps;
    rebuildColours();
    markAll();
  }
  int8_t fade() const { return fade_; }
  // Every colour of the wheel (hues 1-12; not grey, wood, black or the LCD's green) drifted round
  // it by `eighths` of a hue (96 the whole way): a colour blended between its two neighbours. It
  // repaints the whole screen, so a slow drift changes it a step at a time.
  void setHueDrift(int16_t eighths) {
    eighths = int16_t(((eighths % 96) + 96) % 96);
    if (eighths == drift_) return;
    drift_ = eighths;
    rebuildColours();
    markAll();
  }
  int16_t hueDrift() const { return drift_; }
  // Output RGB565 with its bytes swapped, as an SPI panel takes it from memory.
  void setSwapBytes(bool on) {
    swap_ = on;
    rebuildColours();
    markAll();
  }

  // --- the layers ---
  void put(Layer l, int x, int y, uint16_t c) {
    x &= MAP - 1, y &= MAP - 1;
    map_[l][y][x] = c;
    touched_[l][y] |= uint64_t(1) << x;
  }
  uint16_t at(Layer l, int x, int y) const { return map_[l][y & (MAP - 1)][x & (MAP - 1)]; }
  void fill(Layer l, int x, int y, int w, int h, uint16_t c) {
    for (int j = 0; j < h; ++j)
      for (int i = 0; i < w; ++i) put(l, x + i, y + j, c);
  }
  // Whether a layer shows, and how the front one lets the back through.
  void setLayer(Layer l, bool on, Key key = KEY_CELL) {
    if (on_[l] == on && key_[l] == key) return;
    on_[l] = on, key_[l] = key;
    markAll();
  }

  // Bands: screen rows from `row` on scroll by (sx, sy) until the next band's row. Band 0
  // always starts at row 0. Bands are kept in order of row. Only rows whose scroll changes
  // are repainted.
  void setBands(Layer l, const Band* b, uint8_t n) {
    n = n < 1 ? 1 : (n > BANDS ? BANDS : n);
    for (uint8_t i = 0; i < n; ++i) {
      const int r0 = i == 0 ? 0 : b[i].row, r1 = i + 1 < n ? b[i + 1].row : ROWS;
      for (int r = r0; r < r1; ++r) {
        const Band& old = bandFor(l, r);
        if (old.sx != b[i].sx || old.sy != b[i].sy) markRect(0, r * TILE, SCREEN_W, TILE);
      }
    }
    for (uint8_t i = 0; i < n; ++i) bands_[l][i] = b[i];
    bands_[l][0].row = 0;
    bandCount_[l] = n;
  }
  void scroll(Layer l, int16_t sx, int16_t sy) {
    Band b{0, sx, sy};
    setBands(l, &b, 1);
  }
  const Band& band(Layer l, uint8_t i) const { return bands_[l][i]; }

  // --- sprites --- written freely; flush() finds which moved or changed.
  Sprite& sprite(uint8_t i) { return oam_[i % SPRITES]; }
  void hideSprites(uint8_t from = 0, uint8_t to = SPRITES) {
    for (uint8_t i = from; i < to && i < SPRITES; ++i) oam_[i].flags |= S_HIDDEN;
  }

  // --- drawing ---
  void markAll() { memset(dirty_, 1, sizeof dirty_); }
  void markRect(int x, int y, int w, int h) {
    if (x + w <= 0 || y + h <= 0 || x >= SCREEN_W || y >= SCREEN_H) return;
    const int c0 = x < 0 ? 0 : x / TILE, r0 = y < 0 ? 0 : y / TILE;
    int c1 = (x + w - 1) / TILE, r1 = (y + h - 1) / TILE;
    if (c1 >= COLS) c1 = COLS - 1;
    if (r1 >= ROWS) r1 = ROWS - 1;
    for (int r = r0; r <= r1; ++r)
      for (int c = c0; c <= c1; ++c) dirty_[r][c] = 1;
  }

  // One screen line from x0 to x1 (exclusive) into out[x0..x1) (RGB565).
  void renderLine(int y, int x0, int x1, uint16_t* out) {
    uint8_t opaque[SCREEN_W];  // a layer drew a colour other than 0 there (for BEHIND)
    uint8_t front[SCREEN_W];   // ... from a FRONT cell
    memset(opaque + x0, 0, size_t(x1 - x0));
    memset(front + x0, 0, size_t(x1 - x0));
    for (int l = 0; l < LAYERS; ++l) {
      if (!on_[l]) continue;
      const Band& b = bandFor(l, y / TILE);
      const int my = (y + b.sy) & (MAP_PX - 1);
      const bool keyed = l > 0;
      for (int x = x0; x < x1;) {
        const int mx = (x + b.sx) & (MAP_PX - 1);
        const uint16_t c = map_[l][my >> 3][mx >> 3];
        int run = TILE - (mx & 7);
        if (x + run > x1) run = x1 - x;
        if (!keyed || cellTile(c)) {
          drawRun(c, mx & 7, my & 7, run, out + x, opaque + x, front + x, keyed && key_[l] == KEY_COLOUR, y / TILE < splitRow_);
          usePal(y, x, x + run, uint16_t(1u << cellPal(c)));
        }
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
        if (!v || front[x] || ((s.flags & S_BEHIND) && opaque[x])) continue;
        out[x] = pal[v];
      }
      usePal(y, xs, xe, uint16_t(0x100u << (s.pal & 7)));
    }
  }

  // The whole screen into `frame` (SCREEN_W * SCREEN_H), clearing what was dirty.
  void render(uint16_t* frame) {
    sync();
    memset(palUse_, 0, sizeof palUse_);
    for (int y = 0; y < SCREEN_H; ++y) renderLine(y, 0, SCREEN_W, frame + y * SCREEN_W);
    memset(dirty_, 0, sizeof dirty_);
  }

  // What changed since the last flush, pushed as runs of cells: sink(x, y, w, h, pixels) with
  // `pixels` w * h RGB565 row by row. Returns the number of cells pushed.
  template <class Sink>
  int flush(Sink&& sink) {
    sync();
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
  uint16_t map_[LAYERS][MAP][MAP];
  // What the screen was last drawn from: a write marks its cell touched, and flush() redraws
  // only the touched cells that differ, so a screen drawn over itself (a frame, then text on
  // it) costs nothing where it ends up the same.
  uint16_t shownMap_[LAYERS][MAP][MAP];
  uint64_t touched_[LAYERS][MAP];
  const uint16_t* bank_[BANKS];
  uint8_t bgPal_[PALETTES][4], sprPal_[PALETTES][4];
  uint16_t bgColour_[PALETTES][4], sprColour_[PALETTES][4];
  uint8_t splitRow_ = 0, splitPal_ = 0, splitPal4_[4] = {};
  uint16_t splitColour_[4] = {};
  Sprite oam_[SPRITES], shown_[SPRITES];
  Band bands_[LAYERS][BANDS];
  uint8_t bandCount_[LAYERS];
  bool on_[LAYERS];
  Key key_[LAYERS];
  int8_t fade_;
  int16_t drift_ = 0;
  bool swap_;
  uint8_t dirty_[ROWS][COLS];
  uint16_t palUse_[ROWS][COLS];             // bits 0-7 background palettes, 8-15 sprite palettes drawn there
  uint16_t shownTile_[LAYERS][ROWS][COLS];  // each layer's tile at the cell's top left (touchTile)

  uint8_t pixel(uint16_t tile, int x, int y) const {
    const uint16_t* b = bank_[(tile >> 8) & 3];
    if (!b) return 0;
    return (b[(tile & 0xFF) * TILE_WORDS + y] >> (14 - 2 * x)) & 3;
  }

  void drawRun(uint16_t c, int fx, int fy, int run, uint16_t* out, uint8_t* opaque, uint8_t* front, bool clear0, bool above = false) {
    const uint16_t t = cellTile(c);
    const uint16_t* pal = above && cellPal(c) == splitPal_ ? splitColour_ : bgColour_[cellPal(c)];
    const int ty = (c & VFLIP) ? 7 - fy : fy;
    const uint16_t* b = bank_[(t >> 8) & 3];
    const uint16_t row = b ? b[(t & 0xFF) * TILE_WORDS + ty] : 0;
    const bool f = c & FRONT;
    for (int i = 0; i < run; ++i) {
      const int tx = (c & HFLIP) ? 7 - (fx + i) : fx + i;
      const uint8_t v = (row >> (14 - 2 * tx)) & 3;
      if (clear0 && !v) continue;
      out[i] = pal[v];
      opaque[i] = v != 0, front[i] = f && v;
    }
  }

  const Band& bandFor(int l, int row) const {
    uint8_t i = 0;
    while (i + 1 < bandCount_[l] && bands_[l][i + 1].row <= row) ++i;
    return bands_[l][i];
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
    for (int i = 0; i < 4; ++i) splitColour_[i] = out565(faded(splitPal4_[i] & 63, fade_));
  }
  uint32_t driftedRgb(uint8_t m) const {
    const int hue = m & 15, row = m & 48;
    if (!drift_ || hue < 1 || hue > 12) return MASTER_RGB[m & 63];
    const int at = (hue - 1) * 8 + drift_, a = (at / 8) % 12, f = at % 8;
    const uint32_t c0 = MASTER_RGB[row | (1 + a)], c1 = MASTER_RGB[row | (1 + (a + 1) % 12)];
    uint32_t out = 0;
    for (int sh = 0; sh < 24; sh += 8) {
      const int v0 = (c0 >> sh) & 255, v1 = (c1 >> sh) & 255;
      out |= uint32_t(v0 + (v1 - v0) * f / 8) << sh;
    }
    return out;
  }
  uint16_t out565(uint8_t m) const {
    uint16_t v = rgb565(driftedRgb(m));
    return swap_ ? uint16_t((v >> 8) | (v << 8)) : v;
  }

  void usePal(int y, int x0, int x1, uint16_t bit) {
    for (int c = x0 / TILE; c <= (x1 - 1) / TILE; ++c) palUse_[y / TILE][c] |= bit;
  }

  void markMapCell(int l, int mx, int my) {
    for (uint8_t i = 0; i < bandCount_[l]; ++i) {
      const Band& b = bands_[l][i];
      const int r0 = b.row * TILE, r1 = (i + 1 < bandCount_[l] ? bands_[l][i + 1].row : ROWS) * TILE;
      int x = (mx * TILE - b.sx) & (MAP_PX - 1), y = (my * TILE - b.sy) & (MAP_PX - 1);
      if (x > MAP_PX - TILE) x -= MAP_PX;  // partly in from the left or the top
      if (y > MAP_PX - TILE) y -= MAP_PX;
      if (x >= SCREEN_W || y + TILE <= r0 || y >= r1) continue;
      const int y0 = y < r0 ? r0 : y, y1 = y + TILE > r1 ? r1 : y + TILE;
      markRect(x, y0, TILE, y1 - y0);
    }
  }

  void markSprite(const Sprite& s) { markRect(s.x, s.y, s.size(), s.size()); }

  void sync() {
    for (int l = 0; l < LAYERS; ++l)
      for (int y = 0; y < MAP; ++y) {
        const uint64_t t = touched_[l][y];
        if (!t) continue;
        for (int x = 0; x < MAP; ++x)
          if ((t >> x & 1) && map_[l][y][x] != shownMap_[l][y][x]) shownMap_[l][y][x] = map_[l][y][x], markMapCell(l, x, y);
        touched_[l][y] = 0;
      }
    for (int i = 0; i < SPRITES; ++i) {
      const Sprite &a = shown_[i], &b = oam_[i];
      const bool ah = a.flags & S_HIDDEN, bh = b.flags & S_HIDDEN;
      if ((ah && bh) || a == b) continue;
      if (!ah) markSprite(a);
      if (!bh) markSprite(b);
      shown_[i] = b;
    }
    // what each dirty cell will show, for touchTile (the tile at the cell's top left)
    for (int r = 0; r < ROWS; ++r)
      for (int c = 0; c < COLS; ++c) {
        if (!dirty_[r][c]) continue;
        for (int l = 0; l < LAYERS; ++l) {
          const Band& b = bandFor(l, r);
          shownTile_[l][r][c] = cellTile(map_[l][((r * TILE + b.sy) & (MAP_PX - 1)) >> 3][((c * TILE + b.sx) & (MAP_PX - 1)) >> 3]);
        }
      }
  }
};

} // namespace mc::ppu
