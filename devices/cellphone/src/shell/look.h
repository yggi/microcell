#pragma once
// cell-phone's look on the picture chip: an NES as the operating system of a 90s feature phone,
// in neon. Flat neon blocks with a black outline and a hard shadow on plain black; thin rules
// under the status bar and over the soft keys. (The Memphis confetti and zigzags of the concept
// art were dropped after the first run on the CYD: the shapes did not read well on the panel.)
// Every palette of a screen is a neon face (0), black (1), an accent (2), white (3). What the
// shell and the concept art share. Pure.
#include <cstdint>
#include <cstdio>
#include <cstring>

#include <microcell/ppu/kit.h>
#include <microcell/ppu/ppu.h>

#include "../face/tiles.h"

namespace cellphone::look {

using namespace mc::ppu;
namespace T = cellphone::tiles;
static constexpr Ppu::Layer B = Ppu::BACK, F = Ppu::FORE;

// A master colour by brightness row (0 dark .. 3 light) and hue.
inline constexpr uint8_t m(int row, int col) { return uint8_t((row << 4) | col); }
enum Hue { GREY = 0, BLUE, INDIGO, VIOLET, MAGENTA, ROSE, RED, ORANGE, AMBER, LIME, GREEN, TEAL, CYAN, WOOD, NONE, LCD };

// The home grid's apps in the order of their tracks (groove::Role). Options is not one of them:
// the status bar opens it.
struct App {
  const char* name;
  uint8_t face, accent;
};
static constexpr int APP_COUNT = 7, GRID = 9;
static const App APPS[APP_COUNT] = {
    {"PHONE", m(2, ORANGE), m(2, CYAN)}, {"ARCADE", m(2, MAGENTA), m(2, AMBER)}, {"LAB", m(2, LIME), m(1, VIOLET)},
    {"DANCE", m(2, CYAN), m(2, MAGENTA)}, {"JETS", m(2, AMBER), m(1, BLUE)},      {"MODEM", m(1, GREY), m(0, GREY)},
    {"OFFICE", m(3, WOOD), m(1, WOOD)},
};
static const App OPTIONS_LOOK = {"OPTIONS", m(2, VIOLET), m(0, VIOLET)};  // the bar (its keys' bevel the accent), Options and About

// A Memphis palette.
inline void memphis(Ppu& p, uint8_t pal, uint8_t face, uint8_t accent) { p.setBgPalette(pal, face, BLACK, accent, WHITE); }

// The sprites' palettes 1-5 (an app may repaint them; a screen change puts them back).
inline void spritePalettes(Ppu& p) {
  p.setSpritePalette(1, 0, BLACK, m(1, MAGENTA), m(2, AMBER));   // notes
  p.setSpritePalette(2, 0, BLACK, m(2, WOOD), WHITE);            // the pointer, the scientist
  p.setSpritePalette(3, 0, BLACK, m(1, CYAN), m(2, AMBER));      // the hero
  p.setSpritePalette(4, 0, BLACK, m(1, GREY), m(2, GREY));       // the piston
  p.setSpritePalette(5, 0, m(1, GREY), m(2, GREY), WHITE);       // steam
}

// The palettes every screen keeps: background 0 for text, bars and the backdrop; the sprites'.
inline void basePalettes(Ppu& p) {
  p.setBgPalette(0, BLACK, m(0, VIOLET), m(2, MAGENTA), WHITE);
  p.setSpritePalette(0, 0, m(1, VIOLET), m(2, CYAN), WHITE);     // touch rings, sparks
  spritePalettes(p);
  p.setSpritePalette(6, 0, WHITE, WHITE, WHITE);                 // bubbles
}

inline uint32_t hash(int x, int y) { return ((uint32_t(x) * 73856093u) ^ (uint32_t(y) * 19349663u)) * 2654435761u; }

// Plain black on the back layer at column `ox` (0 on screen, 32 off it).
inline void backdrop(Ppu& p, int ox) { p.fill(B, ox, 0, COLS, ROWS, 0); }

// The concept art's Memphis confetti on black (one cell in five a squiggle, a triangle, a dot grid).
inline void confetti(Ppu& p, int ox) {
  for (int y = 0; y < ROWS; ++y)
    for (int x = 0; x < COLS; ++x) {
      const uint32_t h = hash(x, y);
      uint16_t t = 0;
      if ((h >> 8) % 5 == 0) {
        static const uint16_t pick[6] = {0, 1, 2, 3, 6, 7};
        t = uint16_t(T::CONFETTI + pick[(h >> 16) % 6]);
      }
      p.put(B, ox + x, y, cell(t, 0, (h & 0x100000) ? HFLIP : 0));
    }
}

// Text in the white font, or the dark one (for neon faces).
inline int text(Ppu& p, Ppu::Layer l, int x, int y, const char* s, uint8_t pal, bool dark = false) {
  return mc::ppu::text(p, l, x, y, s, pal, dark ? T::DARK_FONT : T::FONT);
}
inline void textCentered(Ppu& p, Ppu::Layer l, int x, int w, int y, const char* s, uint8_t pal, bool dark = false) {
  text(p, l, x + (w - int(strlen(s))) / 2, y, s, pal, dark);
}
inline void textRight(Ppu& p, Ppu::Layer l, int right, int y, const char* s, uint8_t pal, bool dark = false) {
  text(p, l, right - int(strlen(s)), y, s, pal, dark);
}

struct StatusLine {
  const char* key;  // "C MIN"
  int bpm, bar, beat;
  int level;  // 0..4 signal bars: the master's loudness
  int load;   // 0..100: the audio task's share of its core, as the battery
};

// Row 0: signal, key, tempo, bar.beat, battery; row 1 a zigzag. Front layer at column `ox`.
inline void statusBar(Ppu& p, T::Chr& chr, int ox, const StatusLine& s) {
  p.fill(F, ox, 0, COLS, 1, cell(' ', 0));
  p.put(F, ox, 0, cell(uint16_t(T::SIGNAL + (s.level < 0 ? 0 : (s.level > 4 ? 4 : s.level))), 0));
  text(p, F, ox + 2, 0, s.key, 0);
  char b[16];
  snprintf(b, sizeof b, "%d", s.bpm);
  p.put(F, ox + 10, 0, cell(T::NOTE, 0));
  text(p, F, ox + 11, 0, b, 0);
  snprintf(b, sizeof b, "%d.%d", s.bar, s.beat);
  text(p, F, ox + 17, 0, b, 0);
  T::inkBattery(chr, s.load);
  p.touchTile(T::BATTERY), p.touchTile(T::BATTERY + 1);
  p.put(F, ox + 27, 0, cell(T::BATTERY, 0));
  p.put(F, ox + 28, 0, cell(T::BATTERY + 1, 0));
  p.fill(F, ox, 1, COLS, 1, cell(T::RULE, 0));
}

// Rows 38-39: a rule, then the soft keys (left, home in the middle, right); with the screen
// broken, FIX SCREEN in the middle instead of home.
inline void softKeys(Ppu& p, int ox, const char* left, const char* right, bool fix = false) {
  p.fill(F, ox, 38, COLS, 1, cell(T::RULE, 0));
  p.fill(F, ox, 39, COLS, 1, cell(' ', 0));
  text(p, F, ox + 1, 39, left, 0);
  if (fix) text(p, F, ox + 10, 39, "FIX SCREEN", 0);
  else p.put(F, ox + 14, 39, cell(T::HOME, 0));
  text(p, F, ox + 29 - int(strlen(right)), 39, right, 0);
}

inline void block(Ppu& p, Ppu::Layer l, int x, int y, int w, int h, uint8_t pal, bool pressed = false) {
  frame(p, l, x, y, w, h, pressed ? T::PRESSED : T::RAISED, pal);
}

// The button bar, rows 37-39: three big raised buttons (left, middle, right) in the bar's palette;
// an empty label leaves its place black. `pressed`: 0..2, or -1.
static constexpr uint8_t BAR_PAL = 7;
static constexpr int BAR_ROW = 37, BAR_X[3] = {0, 9, 21}, BAR_W[3] = {9, 12, 9};
inline int barButton(int x) { return x < BAR_X[1] * TILE ? 0 : (x < BAR_X[2] * TILE ? 1 : 2); }
// A bar label's icon (an index of T::BAR_ICON), or -1.
inline int barIcon(const char* label) {
  static const char* const LABELS[] = {"BACK", "HOME", "FIX", "POWER", "CALL", "REDIAL", "SAVE"};
  static const int ICONS[] = {0, 1, 2, 3, 4, 5, 6};
  for (int i = 0; i < 7; ++i)
    if (strcmp(label, LABELS[i]) == 0) return ICONS[i];
  return -1;
}
inline void buttonBar(Ppu& p, int ox, const char* left, const char* middle, const char* right, int pressed) {
  const char* labels[3] = {left, middle, right};
  for (int i = 0; i < 3; ++i) {
    const int x = ox + BAR_X[i];
    if (!labels[i] || !*labels[i]) {
      p.fill(F, x, BAR_ROW, BAR_W[i], 3, 0);
      continue;
    }
    frame(p, F, x, BAR_ROW, BAR_W[i], 3, pressed == i ? T::KEY_DOWN : T::KEY, BAR_PAL);
    p.fill(F, x + 1, BAR_ROW + 1, BAR_W[i] - 2, 1, cell(' ', BAR_PAL));
    // the icon, a space when there is room, the label: centred together
    const int icon = barIcon(labels[i]), len = int(strlen(labels[i])), room = BAR_W[i] - 2;
    const int gap = icon >= 0 && len + 2 <= room ? 1 : 0, w = (icon >= 0 ? 1 + gap : 0) + len;
    const int at = x + 1 + (room - w) / 2;
    if (icon >= 0) p.put(F, at, BAR_ROW + 1, cell(uint16_t(T::BAR_ICON + icon), BAR_PAL));
    text(p, F, at + (icon >= 0 ? 1 + gap : 0), BAR_ROW + 1, labels[i], BAR_PAL, true);
  }
}
inline void zigzag(Ppu& p, Ppu::Layer l, int x, int y, int w, uint8_t pal) { p.fill(l, x, y, w, 1, cell(T::ZIGZAG, pal)); }

// A touch ring in sprite `slot` around (cx, cy), `age` frames old: big, smaller, gone.
inline void touchRing(Ppu& p, uint8_t slot, int cx, int cy, int age) {
  Sprite& s = p.sprite(slot);
  s.x = int16_t(cx - 8), s.y = int16_t(cy - 8);
  s.pal = 0;
  if (age < 3) s.tile = T::SPR_RING, s.flags = S_BIG;
  else if (age < 6) s.tile = T::SPR_RING2, s.flags = S_BIG;
  else s.flags = S_HIDDEN;
}

// A big glyph of "0123456789*#", 2 x 2 cells.
inline void big(Ppu& p, Ppu::Layer l, int x, int y, char ch, uint8_t pal) {
  const char* g = strchr("0123456789*#", ch);
  if (!g || !ch) return;
  mc::ppu::block(p, l, x, y, 2, 2, T::big(int(g - "0123456789*#")), pal);
}

}  // namespace cellphone::look
