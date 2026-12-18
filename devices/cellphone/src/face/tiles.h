#pragma once
// cell-phone's CHR: where every tile lives in the picture chip's four banks, and the tiles made
// by code rather than drawn (frames, meters, steps, bars, big digits, scene tiles). All four
// banks are RAM (4 KB each), inked at start; bank 3's last 144 tiles are a drawing surface.
//
//   bank 0  the UI: frames, the font at its ASCII codes, meters, steps, status glyphs
//   bank 1  the apps' 24 x 24 icons on a 16-tile-wide sheet
//   bank 2  sprites (touch rings, the pointer, characters) on a 16-tile-wide sheet
//   bank 3  big digits, scene tiles, and the drawing surface (12 x 12 tiles)
#include <cstdint>
#include <cstring>

#include <microcell/ppu/kit.h>
#include <microcell/ppu/ppu.h>

#include "art.h"

namespace cellphone::tiles {

using namespace mc::ppu;

// bank 0
static constexpr uint16_t BLANK = 0;
static constexpr uint16_t RAISED = 1, PRESSED = 10, INSET = 19, CARD = 0xC0;  // nine each
static constexpr uint16_t FONT = 0x20;                                       // at their ASCII codes
static constexpr uint16_t METER = 0x80;                                      // nine: 0..8 pixels
static constexpr uint16_t DOTS = 0x90, CHECKER = 0x91, RULE = 0x92, SOLID1 = 0x93, SOLID2 = 0x94, SOLID3 = 0x95;
static constexpr uint16_t ZIGZAG = 0x96, CHECK4 = 0x97;  // Memphis strips: a zigzag in 2, a 4 px checker in 1 and 3
static constexpr uint16_t CONFETTI = 0xB8;  // eight: squiggle (two), triangle, circle, cross, dash, dot grid, stripes
static constexpr uint16_t STEP_OFF = 0x98, STEP_ON = 0x99, STEP_ACCENT = 0x9A, STEP_NOW = 0x9B;
static constexpr uint16_t MINI_STEPS = 0x9C;  // four: two half-width steps a tile (00 01 10 11)
static constexpr uint16_t SIGNAL = 0xA0;      // five: 0..4 bars
static constexpr uint16_t BATTERY = 0xA5;     // two, redrawn with the load (CHR-RAM)
static constexpr uint16_t NOTE = 0xA8, ARROW_L = 0xA9, ARROW_R = 0xAA, HOME = 0xAB, SPEAKER = 0xAC, DOT = 0xAD;
static constexpr uint16_t SLIDER = 0xB0;      // track, knob, track lit
static constexpr uint16_t DIRT = 0xD0, DIRT2 = 0xD1, GRASS = 0xD2;  // the arcade's ground: earth (two), the grass edge
// the button bar's icons, dark on the button: back, home, fix, power, call, redial, save
static constexpr uint16_t BAR_ICON = 0xD3, BAR_ICONS = 7;
// the office's trays, 2 x 2 tiles a slot (top left, top right, bottom left, bottom right): an
// empty slot, a sheet in it
static constexpr uint16_t TRAY = 0xDA, SHEET = 0xDE;
// the button bar's keys, nine each (a nine-slice): up, pushed
static constexpr uint16_t KEY = 0xE2, KEY_DOWN = 0xEB;
// the modem's front panel: a lamp off, a lamp lit (round, on the case's colour 0), a vent grille
static constexpr uint16_t LAMP_OFF = 0xF4, LAMP_ON = 0xF5, GRILLE = 0xF6;
// bank 1: icon i at its 3 x 3 block; a dark font (ink 1, shadow 2) for text on neon faces
static constexpr uint16_t ICONS = 0x100;
static constexpr uint16_t DARK_FONT = 0x1A0;  // its first glyph (a space)
static constexpr uint16_t POOL1 = 0x160, POOL1_N = 0x40;  // free for baked scenes
static constexpr uint16_t POOL2 = 0x260, POOL2_N = 0xA0;
static constexpr int GEAR_ICON = 7;  // Options
inline constexpr uint16_t icon(int i) { return uint16_t(ICONS + (i / 5) * 48 + (i % 5) * 3); }
// bank 2: sprites (16 x 16 blocks)
static constexpr uint16_t SPR = 0x200;
static constexpr uint16_t SPR_RING = SPR + 0, SPR_RING2 = SPR + 2, SPR_HAND = SPR + 4, SPR_HERO = SPR + 6, SPR_SCI = SPR + 8;  // sci: +32 its legs
static constexpr uint16_t SPR_NOTE = SPR + 10, SPR_PISTON = SPR + 12, SPR_STEAM = SPR + 14, SPR_BOLT = SPR + 32, SPR_BUBBLE = SPR + 34;
static constexpr uint16_t SPR_BLOB = SPR + 36, SPR_DROP = SPR + 38, SPR_CRACK = SPR + 42, SPR_CRACK_ARM = SPR + 44;  // the broken screen
static constexpr uint16_t SPR_BUG = SPR + 64, SPR_BUG2 = SPR + 66, SPR_PUFF = SPR + 68, SPR_ROCK = SPR + 70, SPR_GEM = SPR + 72, SPR_FLAG = SPR + 74, SPR_ORB = SPR + 76, SPR_PAPER = SPR + 78;  // the arcade
static constexpr uint16_t TITLE = POOL2;  // the start screen's big letters, inked when it shows
// bank 3
static constexpr uint16_t BIG = 0x300;  // big glyphs "0123456789*#" 2 x 2 tiles, 8 to a sheet row
inline constexpr uint16_t big(int g) { return uint16_t(BIG + (g / 8) * 32 + (g % 8) * 2); }
static constexpr uint16_t BRICK = 0x340, FLOOR = 0x341, STARS = 0x342, WINDOWS = 0x343, ROOF = 0x344, GROUND = 0x345, SKY = 0x346, PIPE = 0x347, TABLE = 0x348;
static constexpr uint16_t SPR_ARROW_UP = 0x350, SPR_ARROW_LEFT = 0x352;  // the small arrows (16 x 16, in bank 3's gap)
static constexpr uint16_t BIG_ARROW_UP = POOL1, BIG_ARROW_LEFT = POOL1 + 4;  // the dance's arrows, 32 x 32 (4 x 4 tiles of a 16-wide sheet)
static constexpr uint16_t DPAD = POOL1 + 8, DPAD_PRESSED = POOL1 + 12;  // the arcade's pad: a quarter of it, 4 x 4 tiles each (flipped for the rest)
static constexpr uint16_t SPR_PLANE = 0x354, SPR_ALIEN = 0x35A, SPR_ALIEN2 = 0x35C, SPR_SHOT = 0x35E, SPR_STAR = 0x35F;  // the jets: planes 0x354 0x356 0x358
static constexpr uint16_t SURFACE = 0x370;  // 144 tiles, 12 x 12, row-major
static constexpr int SURFACE_W = 12;

struct Chr {
  uint16_t bank[BANKS][BANK_TILES * TILE_WORDS];
  uint16_t* tile(uint16_t t) { return &bank[(t >> 8) & 3][(t & 0xFF) * TILE_WORDS]; }
};

// A 24 x 24 frame as text, cut into its nine tiles. Colours: 0 the face, 1 outside (and inner
// shade), 2 light, 3 the outline.
enum class FrameStyle { Raised, Pressed, Inset, Card, Key, KeyDown };
inline void inkFrame(uint16_t* dst, FrameStyle st) {
  char g[24][25];
  for (int y = 0; y < 24; ++y) {
    for (int x = 0; x < 24; ++x) {
      char c = '.';
      switch (st) {
        case FrameStyle::Raised:  // Memphis block: flat face, black outline, a hard shadow 3 px
          if (x >= 21 || y >= 21 || x == 0 || y == 0 || x == 20 || y == 20) c = '1';
          break;
        case FrameStyle::Pressed:  // the block pushed into its shadow
          if (x < 2 || y < 2 || x == 2 || y == 2 || x >= 22 || y >= 22) c = '1';
          break;
        case FrameStyle::Inset:
          if (x == 0 || x == 23 || y == 0 || y == 23) c = '3';
          else if (y == 1 || x == 1) c = '1';
          else if (y == 22 || x == 22) c = '2';
          break;
        case FrameStyle::Key:  // a phone's hardware key: rounded, outlined, lit on top, its bevel deep below
        case FrameStyle::KeyDown: {
          const bool down = st == FrameStyle::KeyDown;
          const bool corner = (x == 0 || x == 23) && (y == 0 || y == 23);
          if (corner) c = '.';
          else if (x == 0 || x == 23 || y == 0 || y == 23) c = '1';
          else if (!down && (y >= 20 || x >= 21)) c = '2';
          else if (!down && (y == 1 || x == 1)) c = '3';
          else if (down && (y <= 2 || x <= 1)) c = '2';
          break;
        }
        case FrameStyle::Card:  // an empty slot: a dashed outline in colour 2
          if ((x == 1 || x == 22 || y == 1 || y == 22) && ((x + y) / 3) % 2 == 0 && x >= 1 && x <= 22 && y >= 1 && y <= 22) c = '2';
          break;
      }
      g[y][x] = c;
    }
    g[y][24] = 0;
  }
  const char* rows[24];
  for (int y = 0; y < 24; ++y) rows[y] = g[y];
  // inkTiles cuts 3 x 3 tiles in the nine-slice order
  inkTiles(dst, rows, 3, 3);
}

inline void fillTile(uint16_t* t, uint8_t (*f)(int x, int y)) {
  for (int y = 0; y < TILE; ++y)
    for (int x = 0; x < TILE; ++x) plot(t, x, y, f(x, y));
}

// The battery's two tiles showing `pct` (the CPU load, in the status bar).
inline void inkBattery(Chr& c, int pct) {
  uint16_t* l = c.tile(BATTERY);
  uint16_t* r = c.tile(BATTERY + 1);
  const int fill = 1 + (pct * 12 + 50) / 100;  // pixels 1..13 of 14 inside
  for (int y = 0; y < 8; ++y)
    for (int x = 0; x < 16; ++x) {
      uint8_t v = 0;
      if (y >= 1 && y <= 6 && x <= 14) {
        if (y == 1 || y == 6 || x == 0 || x == 14) v = 2;
        else if (x - 1 < fill) v = pct > 80 ? 1 : 3;
      }
      if (x == 15 && y >= 3 && y <= 4) v = 2;
      plot(x < 8 ? l : r, x & 7, y, v);
    }
}

// A glyph of the font twice the size, 16 x 16: ink 3, a two-pixel shadow in 1.
inline void inkBig(uint16_t* tl, uint16_t* tr, uint16_t* bl, uint16_t* br, char ch) {
  const uint8_t* g = FONT8X8[ch - FONT_FIRST];
  uint16_t* q[4] = {tl, tr, bl, br};
  for (auto* t : q) memset(t, 0, TILE_WORDS * 2);
  auto on = [&](int x, int y) { return x >= 0 && y >= 0 && x < 16 && y < 16 && (g[y / 2] >> (x / 2) & 1); };
  for (int y = 0; y < 16; ++y)
    for (int x = 0; x < 16; ++x) {
      uint8_t v = on(x, y) ? 3 : (on(x - 2, y - 2) ? 1 : 0);
      plot(q[(y / 8) * 2 + x / 8], x & 7, y & 7, v);
    }
}

// The games' sprites and the arcade's pad, in tiles the phone's panels borrow too (bank 3's gap,
// the first pool): inked at start and again by the dance, the jets and the arcade when they open.
inline void inkPlayfield(Chr& c) {
  auto sprite = [&](uint16_t at, const char* const* rows, int hTiles) {
    uint16_t tmp[8 * TILE_WORDS];
    inkTiles(tmp, rows, 2, hTiles);
    for (int k = 0; k < 2 * hTiles; ++k) memcpy(c.tile(uint16_t(at + (k / 2) * 16 + k % 2)), tmp + k * TILE_WORDS, TILE_WORDS * 2);
  };
  auto doubled = [&](uint16_t at, const char* const* rows) {  // a 16 x 16 picture drawn twice the size
    static char big[32][33];
    static const char* rowsOut[32];
    for (int y = 0; y < 32; ++y) {
      for (int x = 0; x < 32; ++x) big[y][x] = rows[y / 2][x / 2];
      big[y][32] = 0, rowsOut[y] = big[y];
    }
    uint16_t tmp[16 * TILE_WORDS];
    inkTiles(tmp, rowsOut, 4, 4);
    for (int k = 0; k < 16; ++k) memcpy(c.tile(uint16_t(at + (k / 4) * 16 + k % 4)), tmp + k * TILE_WORDS, TILE_WORDS * 2);
  };
  sprite(SPR_ARROW_UP, art::SPR_ARROW_UP, 2);
  sprite(SPR_ARROW_LEFT, art::SPR_ARROW_LEFT, 2);
  doubled(BIG_ARROW_UP, art::SPR_ARROW_UP);
  doubled(BIG_ARROW_LEFT, art::SPR_ARROW_LEFT);
  // the arcade's D-pad, one cross 64 x 64 in memphis colours (0 face, 1 black, 2 accent, 3 white):
  // its top left quarter, raised and pressed (its arms lit, the arrows white)
  auto inside = [](int x, int y) {
    if (x < 0 || y < 0 || x > 63 || y > 63) return false;
    x = x > 31 ? 63 - x : x, y = y > 31 ? 63 - y : y;
    if ((y < 2 && x < 23) || (x < 2 && y < 23)) return false;  // the arms' ends rounded
    return x >= 21 || y >= 21;
  };
  for (int pressed = 0; pressed < 2; ++pressed) {
    const uint16_t at = pressed ? DPAD_PRESSED : DPAD;
    for (int y = 0; y < 32; ++y)
      for (int x = 0; x < 32; ++x) {
        uint8_t v = 1;
        if (inside(x, y)) {
          const bool edge = !inside(x - 1, y) || !inside(x + 1, y) || !inside(x, y - 1) || !inside(x, y + 1);
          const bool rim = !inside(x - 2, y) || !inside(x, y - 2) || !inside(x - 1, y - 1) || !inside(x - 1, y + 1) || !inside(x + 1, y - 1);
          const int ax = 31 - x, ay = 31 - y;  // the arrows: a triangle in each arm, pointing out
          const bool arrow = (y >= 5 && y <= 12 && ax <= y - 5) || (x >= 5 && x <= 12 && ay <= x - 5);
          const int dx = 2 * x - 63, dy = 2 * y - 63, r2 = dx * dx + dy * dy;  // the hub's dimple
          v = edge ? 1 : (arrow ? 1 : (rim ? (pressed ? 0 : 3) : (r2 >= 100 && r2 < 196 ? 1 : (pressed ? 2 : 0))));
        }
        plot(c.tile(uint16_t(at + (y / 8) * 16 + x / 8)), x & 7, y & 7, v);
      }
  }
  sprite(SPR_PLANE, art::SPR_PLANE_PROP, 2);
  sprite(SPR_PLANE + 2, art::SPR_PLANE_JET, 2);
  sprite(SPR_PLANE + 4, art::SPR_PLANE_ROCKET, 2);
  sprite(SPR_ALIEN, art::SPR_ALIEN, 2);
  sprite(SPR_ALIEN2, art::SPR_ALIEN2, 2);
  inkTiles(c.tile(SPR_SHOT), art::SPR_SHOT, 1, 1);
  inkTiles(c.tile(SPR_STAR), art::SPR_STAR, 1, 1);
}

inline void ink(Chr& c) {
  memset(&c, 0, sizeof c);
  inkFrame(c.tile(RAISED), FrameStyle::Raised);
  inkFrame(c.tile(PRESSED), FrameStyle::Pressed);
  inkFrame(c.tile(KEY), FrameStyle::Key);
  inkFrame(c.tile(KEY_DOWN), FrameStyle::KeyDown);
  inkFrame(c.tile(INSET), FrameStyle::Inset);
  inkFrame(c.tile(CARD), FrameStyle::Card);
  inkFont(c.tile(FONT), 3, 1);
  inkFont(c.tile(DARK_FONT), 1, 2);
  inkMeter(c.tile(METER));
  fillTile(c.tile(DOTS), [](int x, int y) -> uint8_t { return (x == 1 && y == 1) || (x == 5 && y == 5) ? 1 : 0; });
  fillTile(c.tile(CHECKER), [](int x, int y) -> uint8_t { return ((x + y) & 1) ? 1 : 0; });
  fillTile(c.tile(RULE), [](int, int y) -> uint8_t { return y == 3 ? 2 : (y == 4 ? 1 : 0); });
  fillTile(c.tile(ZIGZAG), [](int x, int y) -> uint8_t { const int k = x & 7; const int h = k < 4 ? k : 7 - k; return (y == 2 + h || y == 3 + h) ? 2 : 0; });
  fillTile(c.tile(CHECK4), [](int x, int y) -> uint8_t { return ((x / 4 + y / 4) & 1) ? 3 : 1; });
  {
    static const char* const confetti[8] = {
        "........................................................2.......",
        "..22............................3......................2.2......",
        ".2..2.....22..........3.....333.3......................2..2..2..",
        "2....2...2..2........33....33333333..33333......2.2....2...2..2.",
        "......2.2....2......3.3....33333.3....3333.............2....2..2",
        ".......2......2....3333.....333..3.............2.2...2.2.....2..",
        "...............2..................................2..2...2...2..",
        "................................................................",
    };
    const char* const* rows = confetti;
    inkTiles(c.tile(CONFETTI), rows, 8, 1);
  }
  fillTile(c.tile(SOLID1), [](int, int) -> uint8_t { return 1; });
  fillTile(c.tile(SOLID2), [](int, int) -> uint8_t { return 2; });
  fillTile(c.tile(SOLID3), [](int, int) -> uint8_t { return 3; });
  // steps: 6 x 6 in the middle of the cell
  auto box = [](int x, int y) { return x >= 1 && x <= 6 && y >= 1 && y <= 6; };
  auto rim = [](int x, int y) { return (x == 1 || x == 6 || y == 1 || y == 6); };
  for (int k = 0; k < 4; ++k) {
    uint16_t* t = c.tile(uint16_t(STEP_OFF + k));
    for (int y = 0; y < 8; ++y)
      for (int x = 0; x < 8; ++x) {
        uint8_t v = 0;
        if (box(x, y)) {
          if (k == 0) v = rim(x, y) ? 1 : 0;
          else if (k == 1) v = 3;
          else if (k == 2) v = (x >= 3 && x <= 4 && y >= 3 && y <= 4) ? 0 : 3;
          else v = rim(x, y) ? 3 : 2;
        }
        plot(t, x, y, v);
      }
  }
  for (int k = 0; k < 4; ++k) {  // two 3 x 4 steps in a tile
    uint16_t* t = c.tile(uint16_t(MINI_STEPS + k));
    for (int y = 0; y < 8; ++y)
      for (int x = 0; x < 8; ++x) {
        const int s = x / 4, sx = x & 3;
        const bool on = k >> (1 - s) & 1;
        plot(t, x, y, (sx < 3 && y >= 2 && y <= 5) ? (on ? 3 : 1) : 0);
      }
  }
  for (int n = 0; n <= 4; ++n) {  // signal bars
    uint16_t* t = c.tile(uint16_t(SIGNAL + n));
    for (int b = 0; b < 4; ++b)
      for (int y = 7 - (b + 1) * 2 + 1; y < 8; ++y) plot(t, b * 2, y, b < n ? 3 : 1);
  }
  inkBattery(c, 30);
  // NOTE ARROW_L ARROW_R HOME SPEAKER DOT, 8 x 8 each, side by side
  static const char* const glyphs[8] = {
      "...33........3..3..........33..........3........",
      "...3.3......33..33........3333........33........",
      "...3..3....333..333......333333.....3333...3333.",
      "...3......3333..3333......3..3......3333..333333",
      ".333......3333..3333......3..3......3333..333333",
      "3333.......333..333.......3333......3333...3333.",
      "3333........33..33....................33........",
      ".33..........3..3......................3........",
  };
  const char* const* rows = glyphs;
  inkTiles(c.tile(NOTE), rows, 6, 1);
  // the button bar's icons: BACK HOME FIX POWER CALL REDIAL SAVE
  static const char* const barIcons[8] = {
      "...........11........11....11...11........111.1.1111111.",
      "...1......1111......1..1.1.11.1.111......1...11.11...1.1",
      "..11.....111111.....1.111..11..1.11.....1...111.11...111",
      ".111111111111111...111..1..11..1.11.....1.......11111111",
      ".1111111.11..11...111...1......1..11....1......11......1",
      "..11.....11..11..111....1......1...11.111......11.1111.1",
      "...1.....11..11.111......1....1.....1111.1....1.1......1",
      ".........111111.11........1111.......11...1111..11111111",
  };
  inkTiles(c.tile(BAR_ICON), barIcons, BAR_ICONS, 1);
  for (int q = 0; q < 4; ++q) {  // a 16 x 16 slot: edged dark all round, a sheet white with lines of type
    const int ox = (q & 1) * 8, oy = (q >> 1) * 8;
    auto edge = [ox, oy](int x, int y) { return ox + x == 0 || oy + y == 0 || ox + x == 15 || oy + y == 15; };
    for (int y = 0; y < TILE; ++y)
      for (int x = 0; x < TILE; ++x) {
        const int X = ox + x, Y = oy + y;
        plot(c.tile(uint16_t(TRAY + q)), x, y, edge(x, y) ? 1 : 0);
        plot(c.tile(uint16_t(SHEET + q)), x, y, edge(x, y) ? 1 : ((Y % 4 == 3 && X > 2 && X < 13 && Y < 13) ? 2 : 3));
      }
  }
  {  // lamps: a black rim, the body dark (off) or lit with a glint of the case (on)
    fillTile(c.tile(LAMP_OFF), [](int x, int y) -> uint8_t { const int dx = 2 * x - 7, dy = 2 * y - 7, d = dx * dx + dy * dy; return d > 36 ? 0 : (d > 20 ? 1 : 2); });
    fillTile(c.tile(LAMP_ON), [](int x, int y) -> uint8_t {
      const int dx = 2 * x - 7, dy = 2 * y - 7, d = dx * dx + dy * dy;
      return d > 36 ? 0 : (d > 20 ? 1 : (x >= 2 && x <= 3 && y >= 2 && y <= 3 ? 0 : 3));
    });
  }
  fillTile(c.tile(GRILLE), [](int, int y) -> uint8_t { return y == 2 || y == 5 ? 1 : (y == 3 || y == 6 ? 2 : 0); });
  fillTile(c.tile(SLIDER), [](int, int y) -> uint8_t { return y == 3 ? 1 : (y == 4 ? 2 : 0); });
  fillTile(c.tile(SLIDER + 1), [](int x, int y) -> uint8_t { return (x >= 1 && x <= 6 && y >= 0 && y <= 7) ? ((x == 1 || y == 0) ? 3 : (x == 6 || y == 7 ? 1 : 2)) : 0; });
  fillTile(c.tile(SLIDER + 2), [](int, int y) -> uint8_t { return (y == 3 || y == 4) ? 3 : 0; });

  // icons and sprites
  const char* const* iconArt[] = {art::ICON_PHONE, art::ICON_ARCADE, art::ICON_ADVENTURE, art::ICON_DANCE, art::ICON_JETS, art::ICON_MODEM, art::ICON_OFFICE, art::ICON_GEAR};
  for (int i = 0; i < 8; ++i) {
    uint16_t tmp[9 * TILE_WORDS];
    inkTiles(tmp, iconArt[i], 3, 3);
    for (int k = 0; k < 9; ++k) memcpy(c.tile(uint16_t(icon(i) + (k / 3) * 16 + k % 3)), tmp + k * TILE_WORDS, TILE_WORDS * 2);
  }
  auto sprite = [&](uint16_t at, const char* const* rows, int hTiles) {
    uint16_t tmp[8 * TILE_WORDS];
    inkTiles(tmp, rows, 2, hTiles);
    for (int k = 0; k < 2 * hTiles; ++k) memcpy(c.tile(uint16_t(at + (k / 2) * 16 + k % 2)), tmp + k * TILE_WORDS, TILE_WORDS * 2);
  };
  sprite(SPR_RING, art::SPR_RING, 2);
  sprite(SPR_RING2, art::SPR_RING2, 2);
  sprite(SPR_HAND, art::SPR_HAND, 2);
  sprite(SPR_HERO, art::SPR_HERO, 2);
  sprite(SPR_SCI, art::SPR_SCI, 4);
  sprite(SPR_PISTON, art::SPR_PISTON, 2);
  sprite(SPR_STEAM, art::SPR_STEAM, 2);
  sprite(SPR_BOLT, art::SPR_BOLT, 2);
  sprite(SPR_BLOB, art::SPR_BLOB, 2);
  sprite(SPR_CRACK, art::SPR_CRACK, 2);
  sprite(SPR_CRACK_ARM, art::SPR_CRACK_ARM, 2);
  sprite(SPR_BUG, art::SPR_BUG, 2);
  sprite(SPR_BUG2, art::SPR_BUG2, 2);
  sprite(SPR_PUFF, art::SPR_PUFF, 2);
  sprite(SPR_ROCK, art::SPR_ROCK, 2);
  sprite(SPR_GEM, art::SPR_GEM, 2);
  sprite(SPR_ORB, art::SPR_ORB, 2);
  sprite(SPR_PAPER, art::SPR_PAPER, 2);
  sprite(SPR_FLAG, art::SPR_FLAG, 2);
  inkPlayfield(c);
  // earth: a dark face with pebbles (2) and their shadows (1); grass over the top row
  fillTile(c.tile(DIRT), [](int x, int y) -> uint8_t { return ((x == 1 && y == 1) || (x == 5 && y == 4) || (x == 2 && y == 6)) ? 2 : (((x == 1 && y == 2) || (x == 5 && y == 5) || (x == 2 && y == 7)) ? 1 : 0); });
  fillTile(c.tile(DIRT2), [](int x, int y) -> uint8_t { return ((x == 6 && y == 1) || (x == 3 && y == 3) || (x == 0 && y == 5)) ? 2 : (((x == 6 && y == 2) || (x == 3 && y == 4)) ? 1 : (x == 7 && y == 7 ? 3 : 0)); });
  fillTile(c.tile(GRASS), [](int x, int y) -> uint8_t { return y < 2 ? 3 : (y == 2 ? ((x & 1) ? 3 : 2) : (y == 3 ? 2 : 0)); });
  {
    const char* const* rows = art::SPR_DROP;
    inkTiles(c.tile(SPR_DROP), rows, 1, 1);
  }
  {
    const char* const* rows = art::SPR_BUBBLE;
    inkTiles(c.tile(SPR_BUBBLE), rows, 1, 1);
  }
  {  // a note as a 16 x 16 sprite: the 8 x 8 glyph twice the size
    uint16_t* q[4] = {c.tile(SPR_NOTE), c.tile(SPR_NOTE + 1), c.tile(SPR_NOTE + 16), c.tile(SPR_NOTE + 17)};
    const uint16_t* n = c.tile(NOTE);
    for (int y = 0; y < 16; ++y)
      for (int x = 0; x < 16; ++x) {
        uint8_t v = (n[y / 2] >> (14 - 2 * (x / 2))) & 3;
        plot(q[(y / 8) * 2 + x / 8], x & 7, y & 7, v);
      }
  }

  // big glyphs
  const char* bigs = "0123456789*#";
  for (int i = 0; i < 12; ++i) {
    const uint16_t t = big(i);
    inkBig(c.tile(t), c.tile(uint16_t(t + 1)), c.tile(uint16_t(t + 16)), c.tile(uint16_t(t + 17)), bigs[i]);
  }
  // scene tiles
  fillTile(c.tile(BRICK), [](int x, int y) -> uint8_t {
    if (y == 3 || y == 7) return 1;
    const int off = y < 4 ? 0 : 4;
    return ((x + off) & 7) == 0 ? 1 : (y == 0 || y == 4 ? 3 : 2);
  });
  fillTile(c.tile(FLOOR), [](int x, int y) -> uint8_t { return ((x / 4 + y / 4) & 1) ? 2 : 3; });
  fillTile(c.tile(STARS), [](int x, int y) -> uint8_t { return (x == 2 && y == 5) ? 3 : ((x == 6 && y == 1) ? 2 : 0); });
  fillTile(c.tile(WINDOWS), [](int x, int y) -> uint8_t { return ((x & 3) >= 1 && (x & 3) <= 2 && (y & 3) >= 1 && (y & 3) <= 2) ? ((x * 7 + y * 3) % 5 ? 2 : 1) : 1; });
  fillTile(c.tile(ROOF), [](int, int y) -> uint8_t { return y < 2 ? 0 : (y == 2 ? 3 : 1); });
  fillTile(c.tile(GROUND), [](int x, int y) -> uint8_t { return y == 0 ? 3 : (((x + y) % 4 == 0) ? 1 : 2); });
  fillTile(c.tile(SKY), [](int, int) -> uint8_t { return 0; });
  fillTile(c.tile(PIPE), [](int x, int) -> uint8_t { return x == 2 || x == 5 ? 1 : (x == 3 ? 3 : (x == 4 ? 2 : 0)); });
  fillTile(c.tile(TABLE), [](int x, int y) -> uint8_t { return y < 2 ? 3 : (y == 2 ? 1 : ((x == 1 || x == 6) ? 2 : 0)); });
}

} // namespace cellphone::tiles
