// cell-phone's concept art, drawn by the picture chip itself (mc::ppu) on the desktop: every
// screen is tiles, palettes, the map, the window and sprites, exactly as the handset will draw
// them, so what the pictures show is what the engine can do. Frames are pushed through
// Ppu::flush() into a frame buffer, as the panel will get them, and checked against a full
// render (a frame that differs is a dirty-tracking bug).
//
//   g++ -std=c++17 -O2 -I ../../lib/microcell_core/src -I src tools/render_screens.cpp -o /tmp/render_screens
//   mkdir -p /tmp/cellphone && /tmp/render_screens /tmp/cellphone
//
// writes NAME.ppm for each still, anim-NNN.ppm for the walk-through, and sheet.ppm (the CHR and
// the palettes), and prints the cells each animation frame pushed.
#include <cmath>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

#include "face/tiles.h"

using namespace mc::ppu;
namespace T = cellphone::tiles;

static T::Chr chr;

static inline uint8_t m(int row, int col) { return uint8_t((row << 4) | col); }
enum Hue { GREY = 0, BLUE, INDIGO, VIOLET, MAGENTA, ROSE, RED, ORANGE, AMBER, LIME, GREEN, TEAL, CYAN, WOOD, NONE, LCD };

// The map's rows for the bars, below every page: the status bar at rows 60-61, the soft keys
// at 62-63, shown by bands 0 and 2 whatever band 1 scrolls (the 8-bit status bar split).
static constexpr int STATUS_ROW = 60, KEYS_ROW = 62;

static void setBands(Ppu& p, int16_t pageX) {
  Band b[3] = {{0, 0, int16_t(STATUS_ROW * TILE)}, {2, pageX, 0}, {38, 0, int16_t(KEYS_ROW * TILE - 38 * TILE)}};
  p.setBands(b, 3);
}

static void begin(Ppu& p) {
  p.reset();
  for (uint8_t b = 0; b < BANKS; ++b) p.setBank(b, chr.bank[b]);
  p.setBgPalette(0, BLACK, m(0, BLUE), m(1, BLUE), WHITE);
  p.setSpritePalette(0, 0, m(0, CYAN), m(2, CYAN), WHITE);
  p.setSpritePalette(1, 0, m(0, ORANGE), m(1, ORANGE), m(2, ORANGE));
  p.setSpritePalette(2, 0, BLACK, m(2, WOOD), WHITE);  // the pointer, the scientist
  p.setSpritePalette(3, 0, BLACK, m(1, CYAN), m(2, AMBER));  // the hero
  p.fill(Ppu::BG, 0, 0, MAP, MAP, cell(T::DOTS, 0));
  setBands(p, 0);
}

static void textCentered(Ppu& p, Ppu::Plane pl, int x, int w, int y, const char* s, uint8_t pal) {
  text(p, pl, x + (w - int(strlen(s))) / 2, y, s, pal, T::FONT);
}

// The status bar: signal (the master level), key, tempo, bar.beat, battery (the CPU load).
static void statusBar(Ppu& p, const char* key, int bpm, int bar, int beat, int level, int load) {
  const int y = STATUS_ROW;
  p.fill(Ppu::BG, 0, y, 32, 1, cell(' ', 0));
  p.put(Ppu::BG, 0, y, cell(uint16_t(T::SIGNAL + level), 0));
  text(p, Ppu::BG, 2, y, key, 0, T::FONT);
  char s[16];
  snprintf(s, sizeof s, "%d", bpm);
  p.put(Ppu::BG, 10, y, cell(T::NOTE, 0));
  text(p, Ppu::BG, 11, y, s, 0, T::FONT);
  snprintf(s, sizeof s, "%d.%d", bar, beat);
  text(p, Ppu::BG, 17, y, s, 0, T::FONT);
  T::inkBattery(chr, load);
  p.touchTile(T::BATTERY), p.touchTile(T::BATTERY + 1);
  p.put(Ppu::BG, 27, y, cell(T::BATTERY, 0));
  p.put(Ppu::BG, 28, y, cell(T::BATTERY + 1, 0));
  p.fill(Ppu::BG, 0, y + 1, 32, 1, cell(T::RULE, 0));
}

static void softKeys(Ppu& p, const char* left, const char* right) {
  const int y = KEYS_ROW;
  p.fill(Ppu::BG, 0, y, 32, 1, cell(T::RULE, 0));
  p.fill(Ppu::BG, 0, y + 1, 32, 1, cell(' ', 0));
  text(p, Ppu::BG, 1, y + 1, left, 0, T::FONT);
  p.put(Ppu::BG, 14, y + 1, cell(T::HOME, 0));
  text(p, Ppu::BG, 29 - int(strlen(right)), y + 1, right, 0, T::FONT);
}

static void huePalette(Ppu& p, uint8_t pal, int hue) { p.setBgPalette(pal, BLACK, m(0, hue), m(1, hue), m(2, hue)); }
static void keyPalette(Ppu& p, uint8_t pal, int hue, int faceRow = 2) {
  p.setBgPalette(pal, m(faceRow, hue), m(faceRow - 2 < 0 ? 0 : faceRow - 2, hue), m(3, hue), BLACK);
}

// A chunky button: a raised or pressed frame with its label centred on `labelRow`.
static void button(Ppu& p, int x, int y, int w, int h, const char* label, uint8_t pal, bool pressed, int labelRow = -1) {
  frame(p, Ppu::BG, x, y, w, h, pressed ? T::PRESSED : T::RAISED, pal);
  if (label) textCentered(p, Ppu::BG, x, w, y + (labelRow < 0 ? h / 2 : labelRow), label, pal);
}

static void touchRing(Ppu& p, uint8_t slot, int cx, int cy, int age) {
  Sprite& s = p.sprite(slot);
  s.x = int16_t(cx - 8), s.y = int16_t(cy - 8);
  s.pal = 0;
  if (age < 3) s.tile = T::SPR_RING, s.flags = S_BIG;
  else if (age < 6) s.tile = T::SPR_RING2, s.flags = S_BIG;
  else s.flags = S_HIDDEN;
}

// ---------------------------------------------------------------------------------------------
// The screens, each drawn into the map at column `ox` (a page), with its palettes.

static const char* const APP_NAMES[6] = {"PHONE", "ARCADE", "LAB", "DANCE", "JETS", "MODEM"};
static const char* const APP_ROLES[6] = {"BASS", "CHORDS", "DRUMS", "MELODY", "ARPS", "NOISE"};
static const int APP_HUES[6] = {ORANGE, MAGENTA, GREEN, ROSE, CYAN, GREY};

static void homePalettes(Ppu& p, bool modemMuted) {
  for (int i = 0; i < 6; ++i) huePalette(p, uint8_t(1 + i), APP_HUES[i]);
  if (modemMuted) p.setBgPalette(6, BLACK, m(0, GREY), m(0, GREY), m(1, GREY));
  p.setBgPalette(7, m(2, LCD), m(1, LCD), m(3, LCD), m(0, LCD));
}

static void home(Ppu& p, int ox, int step) {
  // the SIM on the LCD strip
  frame(p, Ppu::BG, ox + 1, 2, 28, 5, T::INSET, 7);
  text(p, Ppu::BG, ox + 3, 3, "SIM 1", 7, T::FONT);
  text(p, Ppu::BG, ox + 10, 3, "NIGHT DRIVE", 7, T::FONT);
  static const char* const chords[4] = {"Cm", "Ab", "Eb", "Bb"};
  for (int i = 0; i < 4; ++i) {
    const int x = ox + 3 + i * 6;
    text(p, Ppu::BG, x, 5, chords[i], 7, T::FONT);
    if (i == 1) p.put(Ppu::BG, x - 1, 5, cell(T::ARROW_R, 7));
  }
  // the mixer: a card an app
  static const uint16_t patterns[6] = {0x8A2A, 0x8888, 0x8892, 0x2491, 0xAAAA, 0x0F0F};
  static const int levels[6] = {58, 44, 64, 36, 30, 20};
  for (int i = 0; i < 6; ++i) {
    const int cx = ox + 1 + (i % 2) * 14, cy = 7 + (i / 2) * 10;
    const uint8_t pal = uint8_t(1 + i);
    frame(p, Ppu::BG, cx, cy, 14, 10, T::CARD, pal);
    block(p, Ppu::BG, cx + 1, cy + 1, 3, 3, T::icon(i), pal);
    text(p, Ppu::BG, cx + 5, cy + 1, APP_NAMES[i], 0, T::FONT);
    text(p, Ppu::BG, cx + 5, cy + 3, APP_ROLES[i], pal, T::FONT);
    meter(p, Ppu::BG, cx + 5, cy + 5, 8, i == 5 ? 0 : levels[i], T::METER, pal);
    const uint16_t pat = patterns[i];
    for (int k = 0; k < 8; ++k) {
      const int a = pat >> (15 - 2 * k) & 1, b = pat >> (14 - 2 * k) & 1;
      p.put(Ppu::BG, cx + 1 + k, cy + 7, cell(uint16_t(T::MINI_STEPS + a * 2 + b), pal));
    }
    if (i == 5) text(p, Ppu::BG, cx + 9, cy + 7, "MUTE", 0, T::FONT);
    else {
      // the playhead under the pattern
      const int s = step & 15;
      p.put(Ppu::BG, cx + 1 + s / 2, cy + 8, cell(T::DOT, pal, (s & 1) ? HFLIP : 0));
    }
  }
}

static void phonePalettes(Ppu& p, bool pressed5) {
  keyPalette(p, 1, GREY);
  keyPalette(p, 2, ORANGE);
  p.setBgPalette(3, m(1, GREY), m(0, GREY), m(2, GREY), BLACK);
  p.setBgPalette(7, m(2, LCD), m(1, LCD), m(3, LCD), m(0, LCD));
  (void)pressed5;
}

static void phone(Ppu& p, int ox, int step, int pressed) {
  frame(p, Ppu::BG, ox + 1, 2, 28, 8, T::INSET, 7);
  text(p, Ppu::BG, ox + 2, 3, "DIAL  303 BASS", 7, T::FONT);
  text(p, Ppu::BG, ox + 19, 3, "REDIAL", 7, T::FONT);
  p.put(Ppu::BG, ox + 26, 3, cell(T::STEP_ON, 7));
  static const char number[] = "535*1#80";
  for (int i = 0; i < 8; ++i) {
    const char* g = strchr("0123456789*#", number[i]);
    block(p, Ppu::BG, ox + 3 + i * 3, 4, 2, 2, T::big(int(g - "0123456789*#")), 7);
  }
  static const uint8_t steps[16] = {1, 0, 2, 1, 0, 1, 0, 1, 2, 0, 1, 0, 1, 1, 0, 0};
  for (int i = 0; i < 16; ++i)
    p.put(Ppu::BG, ox + 3 + i + (i / 4), 7, cell(uint16_t(i == step ? T::STEP_NOW : (steps[i] == 2 ? T::STEP_ACCENT : steps[i] ? T::STEP_ON : T::STEP_OFF)), 7));
  static const char* const keys[12] = {"1", "2", "3", "4", "5", "6", "7", "8", "9", "*", "0", "#"};
  static const char* const letters[12] = {"", "ABC", "DEF", "GHI", "JKL", "MNO", "PQRS", "TUV", "WXYZ", "ACC", "+OCT", "SLIDE"};
  for (int k = 0; k < 12; ++k) {
    const int x = ox + 2 + (k % 3) * 9, y = 11 + (k / 3) * 6;
    const bool down = k == pressed;
    const uint8_t pal = down ? 2 : (k == 9 || k == 11 ? 3 : 1);
    frame(p, Ppu::BG, x, y, 8, 6, down ? T::PRESSED : T::RAISED, pal);
    const int g = int(strchr("0123456789*#", keys[k][0]) - "0123456789*#");
    block(p, Ppu::BG, x + 3, y + 1, 2, 2, T::big(g), pal);
    textCentered(p, Ppu::BG, x, 8, y + 4, letters[k], pal);
  }
}

static void arcadePalettes(Ppu& p) {
  keyPalette(p, 1, GREY);
  keyPalette(p, 2, ORANGE);
  p.setBgPalette(3, m(1, CYAN), m(0, CYAN), m(2, CYAN), BLACK);
  p.setBgPalette(4, m(0, INDIGO), m(0, INDIGO), m(2, INDIGO), WHITE);
  p.setBgPalette(5, m(0, INDIGO), m(0, GREY), m(2, AMBER), m(1, GREY));
  p.setBgPalette(6, m(0, INDIGO), m(0, GREEN), m(1, GREEN), m(2, GREEN));
}

static void arcade(Ppu& p, int ox, int chordDown) {
  // the little game on top: night city, the hero on the street
  for (int y = 2; y < 14; ++y)
    for (int x = 0; x < 30; ++x) p.put(Ppu::BG, ox + x, y, cell(((x * 7 + y * 13) % 5 == 0) ? T::STARS : T::SKY, 4));
  static const int heights[30] = {3, 3, 5, 5, 5, 2, 2, 4, 4, 6, 6, 6, 3, 3, 2, 2, 5, 5, 4, 4, 4, 7, 7, 3, 3, 5, 5, 2, 4, 4};
  for (int x = 0; x < 30; ++x) {
    const int top = 13 - heights[x];
    p.put(Ppu::BG, ox + x, top, cell(T::ROOF, 5));
    for (int y = top + 1; y < 13; ++y) p.put(Ppu::BG, ox + x, y, cell(T::WINDOWS, 5));
  }
  for (int x = 0; x < 30; ++x) p.put(Ppu::BG, ox + x, 13, cell(T::GROUND, 6));
  textCentered(p, Ppu::BG, ox, 30, 3, "BAR 2  Ab MAJOR", 4);
  // the style switch
  p.fill(Ppu::BG, ox, 14, 30, 2, cell(' ', 0));
  text(p, Ppu::BG, ox + 3, 15, "STAB", 0, T::FONT);
  text(p, Ppu::BG, ox + 12, 15, " PAD ", 2, T::FONT);
  text(p, Ppu::BG, ox + 22, 15, "STRUM", 0, T::FONT);
  // the grid: bars on top, chords below
  static const char* const labels[16] = {"BAR1", "BAR2", "BAR3", "BAR4", "Cm", "Ddim", "Eb", "Fm", "Gm", "Ab", "Bb", "Cm7", "Fm7", "Gsus", "AbM7", "Bb6"};
  for (int k = 0; k < 16; ++k) {
    const int x = ox + 1 + (k % 4) * 7, y = 17 + (k / 4) * 5;
    const bool bar = k < 4;
    const bool down = bar ? k == 1 : k == chordDown;
    button(p, x, y, 7, 5, labels[k], bar ? 3 : (down ? 2 : 1), down, 2);
  }
}

static void ringsSurface(int playhead) {
  // the Euclidean machine's four rings, drawn into bank 3's surface (CHR-RAM): the escape hatch
  const int W = T::SURFACE_W * TILE;
  std::vector<uint8_t> px(W * W, 0);
  static const uint16_t ring[4] = {0x8888, 0x0808, 0xB6B6, 0x2104};
  static const int radius[4] = {42, 32, 22, 13};
  static const int dot[4] = {4, 4, 3, 3};
  for (int r = 0; r < 4; ++r)
    for (int s = 0; s < 16; ++s) {
      const double a = (s / 16.0) * 2 * M_PI - M_PI / 2;
      const int cx = int(std::lround(W / 2.0 + radius[r] * std::cos(a))), cy = int(std::lround(W / 2.0 + radius[r] * std::sin(a)));
      const bool hit = ring[r] >> (15 - s) & 1;
      const uint8_t v = s == playhead ? 2 : (hit ? 3 : 1);
      const int d = hit || s == playhead ? dot[r] : dot[r] - 2;
      for (int y = -d / 2; y < d - d / 2; ++y)
        for (int x = -d / 2; x < d - d / 2; ++x) {
          const int X = cx + x, Y = cy + y;
          if (X >= 0 && Y >= 0 && X < W && Y < W) px[Y * W + X] = v;
        }
    }
  // the hand of the clock
  for (int t = 0; t < 8; ++t) {
    const double a = (playhead / 16.0) * 2 * M_PI - M_PI / 2;
    const int X = int(W / 2 + t * std::cos(a)), Y = int(W / 2 + t * std::sin(a));
    px[Y * W + X] = 2;
  }
  for (int ty = 0; ty < T::SURFACE_W; ++ty)
    for (int tx = 0; tx < T::SURFACE_W; ++tx) {
      uint16_t* t = chr.tile(uint16_t(T::SURFACE + ty * T::SURFACE_W + tx));
      for (int y = 0; y < TILE; ++y)
        for (int x = 0; x < TILE; ++x) plot(t, x, y, px[(ty * TILE + y) * W + tx * TILE + x]);
    }
}

static void adventurePalettes(Ppu& p) {
  p.setBgPalette(1, BLACK, m(0, GREY), m(0, WOOD), m(1, WOOD));
  p.setBgPalette(2, BLACK, m(0, GREY), m(0, GREY), m(1, GREY));
  p.setBgPalette(3, BLACK, BLACK, m(2, GREY), m(1, GREY));
  p.setBgPalette(4, BLACK, m(0, VIOLET), m(2, AMBER), m(2, GREEN));
  huePalette(p, 5, GREEN);
  keyPalette(p, 6, AMBER);
  keyPalette(p, 7, GREY);
}

static void adventure(Ppu& p, int ox, int playhead) {
  for (int y = 2; y < 21; ++y)
    for (int x = 0; x < 30; ++x) p.put(Ppu::BG, ox + x, y, cell(T::BRICK, 1));
  for (int y = 21; y < 27; ++y)
    for (int x = 0; x < 30; ++x) p.put(Ppu::BG, ox + x, y, cell(T::FLOOR, 2));
  for (int y = 2; y < 4; ++y) p.put(Ppu::BG, ox + 7, y, cell(T::PIPE, 2)), p.put(Ppu::BG, ox + 9, y, cell(T::PIPE, 2));
  frame(p, Ppu::BG, ox + 1, 4, 14, 14, T::RAISED, 3);
  ringsSurface(playhead);
  for (int y = 0; y < 12; ++y)
    for (int x = 0; x < 12; ++x) p.put(Ppu::BG, ox + 2 + x, 5 + y, cell(uint16_t(T::SURFACE + y * 12 + x), 4));
  text(p, Ppu::BG, ox + 2, 19, "KICK SNR HAT ZAP", 0, T::FONT);
  // the bench with its flask
  block(p, Ppu::BG, ox + 21, 15, 3, 3, T::icon(2), 5);
  for (int x = 18; x < 28; ++x) p.put(Ppu::BG, ox + x, 18, cell(T::TABLE, 1));
  // the words
  frame(p, Ppu::BG, ox + 1, 27, 28, 5, T::CARD, 0);
  text(p, Ppu::BG, ox + 3, 28, "KICK RING: 4 IN 16.", 0, T::FONT);
  text(p, Ppu::BG, ox + 3, 30, "THE SNARE RING IS LOOSE.", 0, T::FONT);
  static const char* const verbs[4] = {"LOOK", "PUSH", "PULL", "USE"};
  for (int i = 0; i < 4; ++i) button(p, ox + 1 + i * 7, 32, 7, 5, verbs[i], i == 1 ? 6 : 7, i == 1, 2);
}

static void settingsPalettes(Ppu& p) {
  p.setBgPalette(1, m(0, BLUE), BLACK, m(2, CYAN), WHITE);
  p.setBgPalette(2, BLACK, m(0, GREY), m(1, CYAN), m(2, CYAN));
  p.setBgPalette(3, BLACK, m(0, CYAN), m(1, CYAN), m(2, CYAN));
  huePalette(p, 4, GREEN);
  p.setBgPalette(5, m(0, BLUE), BLACK, m(1, CYAN), m(2, CYAN));
}

static void settings(Ppu& p, int ox) {
  p.fill(Ppu::BG, ox, 2, 30, 36, cell(' ', 0));
  text(p, Ppu::BG, ox + 1, 2, "SETTINGS", 0, T::FONT);
  text(p, Ppu::BG, ox + 21, 2, "SIM 1", 3, T::FONT);
  p.fill(Ppu::BG, ox, 3, 30, 1, cell(T::RULE, 0));
  struct Item { const char* label; const char* value; int kind; int v; };  // kind 0 text, 1 slider, 2 meter, 3 sims
  static const Item items[10] = {
      {"TEMPO", "< 120 >", 1, 11}, {"SWING", "54%", 1, 9}, {"KEY", "C", 0, 0}, {"SCALE", "MINOR", 0, 0},
      {"CHORDS", "NIGHT DRIVE", 0, 0}, {"VOLUME", "1/16", 2, 40}, {"CALLS", "RARELY", 0, 0},
      {"SIM", "", 3, 0}, {"NIGHT MODE", "AUTO", 0, 0}, {"ABOUT + TEST", ">", 0, 0},
  };
  for (int i = 0; i < 10; ++i) {
    const int y = 5 + i * 3;
    const bool sel = i == 0;
    if (sel) p.fill(Ppu::BG, ox, y - 1, 30, 3, cell(' ', 1));
    text(p, Ppu::BG, ox + 3, y, items[i].label, sel ? 1 : 0, T::FONT);
    const char* v = items[i].value;
    text(p, Ppu::BG, ox + 28 - int(strlen(v)), y, v, sel ? 1 : 3, T::FONT);
    if (items[i].kind == 1) {
      for (int k = 0; k < 24; ++k) {
        const bool knob = k == items[i].v;
        p.put(Ppu::BG, ox + 4 + k, y + 1, cell(uint16_t(knob ? T::SLIDER + 1 : (k < items[i].v ? T::SLIDER + 2 : T::SLIDER)), sel ? 5 : 2));
      }
    } else if (items[i].kind == 2) {
      meter(p, Ppu::BG, ox + 4, y + 1, 24, items[i].v * 192 / 100, T::METER, 4);
    } else if (items[i].kind == 3) {
      for (int s = 0; s < 4; ++s) {
        char n[2] = {char('1' + s), 0};
        text(p, Ppu::BG, ox + 18 + s * 3, y, n, s == 0 ? 1 : 3, T::FONT);
      }
      p.put(Ppu::BG, ox + 28, y, cell(T::DOT, 3));
    }
  }
}

static void callOverlay(Ppu& p, int ring) {
  // the window, rows 4..36: everything under it is hidden, so its palettes are the window's
  p.setBgPalette(4, m(0, BLUE), BLACK, m(2, CYAN), WHITE);
  keyPalette(p, 1, GREEN);
  keyPalette(p, 2, RED);
  keyPalette(p, 3, AMBER);
  keyPalette(p, 5, BLUE);
  frame(p, Ppu::WIN, 1, 4, 28, 33, T::CARD, 4);
  for (int y = 5; y < 36; ++y)
    for (int x = 2; x < 28; ++x) p.put(Ppu::WIN, x, y, cell(' ', 4));
  textCentered(p, Ppu::WIN, 1, 28, 6, (ring / 4) % 2 ? "INCOMING CALL" : "", 4);
  if (!((ring / 4) % 2)) p.fill(Ppu::WIN, 2, 6, 26, 1, cell(' ', 4));
  textCentered(p, Ppu::WIN, 1, 28, 14, "DR. VOLT", 4);
  textCentered(p, Ppu::WIN, 1, 28, 15, "555-0199", 4);
  static const char* const labels[4] = {"ANSWER", "DROP", "SPEAKER", "MAILBOX"};
  static const char* const what[4] = {"FILL", "BREAK", "BUILD-UP", "STUTTER"};
  static const uint8_t pals[4] = {1, 2, 3, 5};
  for (int i = 0; i < 4; ++i) {
    const int x = 2 + (i % 2) * 13, y = 18 + (i / 2) * 7;
    frame(p, Ppu::WIN, x, y, 13, 7, T::RAISED, pals[i]);
    textCentered(p, Ppu::WIN, x, 13, y + 2, labels[i], pals[i]);
    textCentered(p, Ppu::WIN, x, 13, y + 4, what[i], pals[i]);
  }
  textCentered(p, Ppu::WIN, 1, 28, 34, "PICK UP ON THE ONE", 4);
}

// ---------------------------------------------------------------------------------------------

static uint16_t frameBuf[SCREEN_W * SCREEN_H], fullBuf[SCREEN_W * SCREEN_H];
static std::string outDir;
static int animFrame = 0;

static void writePpm(const std::string& path, const uint16_t* px, int w, int h) {
  FILE* f = fopen(path.c_str(), "wb");
  fprintf(f, "P6\n%d %d\n255\n", w, h);
  for (int i = 0; i < w * h; ++i) {
    const uint16_t v = px[i];
    const uint8_t rgb[3] = {uint8_t((v >> 11) << 3 | (v >> 13)), uint8_t(((v >> 5) & 63) << 2 | ((v >> 9) & 3)), uint8_t((v & 31) << 3 | ((v >> 2) & 7))};
    fwrite(rgb, 1, 3, f);
  }
  fclose(f);
}

// Push what changed into the frame buffer, as the panel gets it, and check it against a render
// of the whole screen.
static int push(Ppu& p) {
  const int cells = p.flush([](int x, int y, int w, int h, const uint16_t* px) {
    for (int j = 0; j < h; ++j) memcpy(frameBuf + (y + j) * SCREEN_W + x, px + j * w, size_t(w) * 2);
  });
  for (int y = 0; y < SCREEN_H; ++y) p.renderLine(y, 0, SCREEN_W, fullBuf + y * SCREEN_W);
  int bad = 0;
  for (int i = 0; i < SCREEN_W * SCREEN_H; ++i) bad += frameBuf[i] != fullBuf[i];
  if (bad) {
    fprintf(stderr, "frame %d: %d pixels differ from a full render\n", animFrame, bad);
    int minx = 999, miny = 999, maxx = -1, maxy = -1;
    for (int i = 0; i < SCREEN_W * SCREEN_H; ++i)
      if (frameBuf[i] != fullBuf[i]) {
        const int x = i % SCREEN_W, y = i / SCREEN_W;
        minx = x < minx ? x : minx, maxx = x > maxx ? x : maxx, miny = y < miny ? y : miny, maxy = y > maxy ? y : maxy;
      }
    fprintf(stderr, "  in x %d..%d y %d..%d\n", minx, maxx, miny, maxy);
  }
  return cells;
}

static void still(Ppu& p, const char* name) {
  push(p);
  writePpm(outDir + "/" + name + ".ppm", frameBuf, SCREEN_W, SCREEN_H);
  printf("%s\n", name);
}

static void anim(Ppu& p, const char* what) {
  const int cells = push(p);
  char n[32];
  snprintf(n, sizeof n, "/anim-%03d.ppm", animFrame);
  writePpm(outDir + n, frameBuf, SCREEN_W, SCREEN_H);
  printf("frame %3d  %4d cells (%3d%%)  %s\n", animFrame, cells, cells * 100 / (COLS * ROWS), what);
  ++animFrame;
}

// The CHR as four 128 x 128 sheets in grey, and the master palette under them.
static void sheet() {
  const int W = 4 * 128 + 3 * 8, H = 128 + 8 + 4 * 16;
  std::vector<uint16_t> px(W * H, rgb565(0x202020));
  static const uint16_t greys[4] = {rgb565(0x000000), rgb565(0x555566), rgb565(0xAAAABB), rgb565(0xFFFFFF)};
  for (int b = 0; b < 4; ++b)
    for (int t = 0; t < 256; ++t)
      for (int y = 0; y < 8; ++y)
        for (int x = 0; x < 8; ++x) {
          const uint16_t* tile = &chr.bank[b][t * TILE_WORDS];
          const int v = tile[y] >> (14 - 2 * x) & 3;
          px[((t / 16) * 8 + y) * W + b * 136 + (t % 16) * 8 + x] = greys[v];
        }
  for (int i = 0; i < 64; ++i)
    for (int y = 0; y < 16; ++y)
      for (int x = 0; x < 32; ++x) px[(136 + (i / 16) * 16 + y) * W + (i % 16) * 33 + x] = rgb565(MASTER_RGB[i]);
  writePpm(outDir + "/sheet.ppm", px.data(), W, H);
}

int main(int argc, char** argv) {
  outDir = argc > 1 ? argv[1] : ".";
  T::ink(chr);
  static Ppu p;

  // --- stills ---
  begin(p);
  homePalettes(p, true);
  statusBar(p, "C MIN", 120, 2, 3, 3, 46);
  softKeys(p, "MENU", "SIMS");
  home(p, 0, 5);
  touchRing(p, 0, 40, 92, 0);
  {  // a note pops off the card of the app that just played
    Sprite& n = p.sprite(4);
    n.x = 196, n.y = 66, n.tile = T::SPR_NOTE, n.pal = 1, n.flags = S_BIG;
  }
  still(p, "home");

  begin(p);
  phonePalettes(p, true);
  statusBar(p, "C MIN", 120, 2, 3, 3, 46);
  softKeys(p, "BACK", "WHEELS");
  phone(p, 0, 5, 4);
  touchRing(p, 0, 124, 126, 1);
  still(p, "phone");

  begin(p);
  arcadePalettes(p);
  statusBar(p, "C MIN", 120, 2, 1, 4, 52);
  softKeys(p, "BACK", "LOOP");
  arcade(p, 0, 9);
  {
    Sprite& h = p.sprite(1);
    h.x = 112, h.y = 13 * 8 - 16, h.tile = T::SPR_HERO, h.pal = 3, h.flags = S_BIG;
    for (int i = 0; i < 3; ++i) {
      Sprite& n = p.sprite(uint8_t(2 + i));
      n.x = int16_t(84 + i * 24), n.y = int16_t(54 - (i % 2) * 10), n.tile = T::SPR_NOTE, n.pal = 1, n.flags = S_BIG;
    }
  }
  touchRing(p, 0, 92, 238, 0);
  still(p, "arcade");

  begin(p);
  adventurePalettes(p);
  statusBar(p, "C MIN", 120, 2, 3, 3, 49);
  softKeys(p, "BACK", "MAP");
  adventure(p, 0, 5);
  {
    Sprite& a = p.sprite(1);
    Sprite& b = p.sprite(2);
    a.x = b.x = 150, a.y = 132, b.y = 148, a.tile = T::SPR_SCI, b.tile = T::SPR_SCI + 32, a.pal = b.pal = 2, a.flags = b.flags = S_BIG;
    Sprite& hand = p.sprite(0);
    hand.x = 96, hand.y = 96, hand.tile = T::SPR_HAND, hand.pal = 2, hand.flags = S_BIG;
  }
  still(p, "adventure");

  begin(p);
  settingsPalettes(p);
  statusBar(p, "C MIN", 120, 2, 3, 3, 40);
  softKeys(p, "BACK", "");
  settings(p, 0);
  {
    Sprite& hand = p.sprite(0);
    hand.x = 4, hand.y = 44, hand.tile = T::SPR_HAND, hand.pal = 2, hand.flags = S_BIG;
  }
  still(p, "settings");

  begin(p);
  phonePalettes(p, false);
  statusBar(p, "C MIN", 120, 4, 4, 3, 46);
  softKeys(p, "", "");
  phone(p, 0, 15, -1);
  p.setBgPalette(0, BLACK, m(0, BLUE), m(0, BLUE), m(1, GREY));
  p.setBgPalette(7, m(1, LCD), m(0, LCD), m(2, LCD), m(0, LCD));
  callOverlay(p, 4);
  {
    Sprite& a = p.sprite(1);
    Sprite& b = p.sprite(2);
    a.x = b.x = 112, a.y = 66, b.y = 82, a.tile = T::SPR_SCI, b.tile = T::SPR_SCI + 32, a.pal = b.pal = 2, a.flags = b.flags = S_BIG;
    for (int i = 0; i < 2; ++i) {
      Sprite& n = p.sprite(uint8_t(3 + i));
      n.x = int16_t(i ? 144 : 80), n.y = int16_t(i ? 70 : 76), n.tile = T::SPR_NOTE, n.pal = 1, n.flags = S_BIG | (i ? S_HFLIP : 0);
    }
  }
  still(p, "call");

  sheet();

  // --- the walk-through: a touch on the home screen, the push to the phone, a key, a call ---
  begin(p);
  homePalettes(p, true);
  phonePalettes(p, false);  // the phone's palettes 1-3 and 7 would break the home cards: keep home's
  homePalettes(p, true);
  statusBar(p, "C MIN", 120, 2, 1, 3, 46);
  softKeys(p, "MENU", "SIMS");
  home(p, 0, 0);
  anim(p, "home");
  for (int i = 1; i < 6; ++i) {
    home(p, 0, i);
    statusBar(p, "C MIN", 120, 2, 1 + i / 4, 3, 46);
    anim(p, "home, the groove playing");
  }
  for (int age = 0; age < 7; ++age) {
    touchRing(p, 0, 40, 92, age);
    home(p, 0, 6 + age);
    anim(p, age == 0 ? "touch on the phone's card" : "the ring fades");
  }
  // the phone's page beside it, then the push: band 1 scrolls, the bars stay
  phone(p, 32, 13, -1);
  for (int f = 1; f <= 10; ++f) {
    const double t = f / 10.0, e = 1 - (1 - t) * (1 - t) * (1 - t);
    if (f == 5) {  // half way, the palettes turn to the phone's (the home cards are leaving)
      phonePalettes(p, false);
    }
    setBands(p, int16_t(std::lround(e * 256)));
    anim(p, "push to the phone (band 1 scrolls)");
  }
  softKeys(p, "BACK", "WHEELS");
  anim(p, "the soft keys change");
  for (int s = 0; s < 6; ++s) {
    phone(p, 32, (14 + s) & 15, s >= 1 && s <= 3 ? 4 : -1);
    if (s == 1) touchRing(p, 0, 124, 126, 0);
    else if (s > 1) touchRing(p, 0, 124, 126, (s - 1) * 2);
    anim(p, s == 1 ? "key 5 pressed" : "the playhead moves");
  }
  // the call: the window slides up over the keypad
  p.setWindow(0, SCREEN_H, true);
  callOverlay(p, 4);
  for (int f = 0; f <= 8; ++f) {
    const double t = f / 8.0, e = 1 - (1 - t) * (1 - t);
    p.setWindow(0, int16_t(std::lround((1 - e) * SCREEN_H)), true);
    if (f == 8) {
      p.setBgPalette(0, BLACK, m(0, BLUE), m(0, BLUE), m(1, GREY));
      p.setBgPalette(7, m(1, LCD), m(0, LCD), m(2, LCD), m(0, LCD));
    }
    anim(p, "the call slides in (the window moves)");
  }
  for (int r = 0; r < 8; ++r) {
    callOverlay(p, r);
    for (int i = 0; i < 2; ++i) {
      Sprite& n = p.sprite(uint8_t(3 + i));
      n.x = int16_t((i ? 144 : 80) + ((r + i) % 2) * 2), n.y = int16_t((i ? 70 : 76) - ((r + i) % 2) * 3), n.tile = T::SPR_NOTE, n.pal = 1, n.flags = S_BIG;
    }
    Sprite& a = p.sprite(1);
    Sprite& b = p.sprite(2);
    a.x = b.x = int16_t(112 + (r % 2 ? 1 : -1)), a.y = 66, b.y = 82, a.tile = T::SPR_SCI, b.tile = T::SPR_SCI + 32, a.pal = b.pal = 2, a.flags = b.flags = S_BIG;
    anim(p, "ringing");
  }
  // fade out as the call is dropped
  for (int f = -1; f >= -4; --f) {
    p.setFade(int8_t(f));
    anim(p, "fade (the master palette, a row a step)");
  }
  return 0;
}
