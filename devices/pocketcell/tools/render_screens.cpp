// cell-phone's concept art, drawn by the picture chip itself (mc::ppu) on the desktop: every
// screen is tiles, palettes, two layers and sprites, exactly as the handset will draw them, so
// what the pictures show is what the engine can do. The look: an NES as the operating system of
// a 90s feature phone, dressed by the Memphis group (flat neon blocks, black outlines, hard
// shadows, zigzags, confetti). Frames are pushed through Ppu::flush() into a frame buffer, as
// the panel will get them, and checked against a full render (a difference is a bug).
//
//   g++ -std=c++17 -O2 -I ../../lib/microcell_core/src -I src tools/render_screens.cpp -o /tmp/render_screens
//   mkdir -p /tmp/cellphone && /tmp/render_screens /tmp/cellphone
//
// writes NAME.ppm for each still, walk-NNN.ppm and lab-NNN.ppm for the two animations, and
// sheet.ppm (the CHR and the master palette), and prints the cells each frame pushed.
#include <cmath>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

#include "face/tiles.h"
#include "scene.h"

using namespace mc::ppu;
namespace T = cellphone::tiles;
namespace S = cellphone::scene;

static T::Chr chr;
static constexpr Ppu::Layer B = Ppu::BACK, F = Ppu::FORE;

static inline uint8_t m(int row, int col) { return uint8_t((row << 4) | col); }
enum Hue { GREY = 0, BLUE, INDIGO, VIOLET, MAGENTA, ROSE, RED, ORANGE, AMBER, LIME, GREEN, TEAL, CYAN, WOOD, NONE, LCD };

// ---------------------------------------------------------------------------------------------
// The shell's parts: the backdrop, the bars, blocks and text.

static void basePalettes(Ppu& p) {
  p.setBgPalette(0, BLACK, m(0, VIOLET), m(2, MAGENTA), WHITE);  // text, bars, backdrop confetti
  p.setSpritePalette(0, 0, m(1, VIOLET), m(2, CYAN), WHITE);     // touch rings, sparks
  p.setSpritePalette(1, 0, BLACK, m(1, MAGENTA), m(2, AMBER));   // notes
  p.setSpritePalette(2, 0, BLACK, m(2, WOOD), WHITE);            // the pointer, the scientist
  p.setSpritePalette(3, 0, BLACK, m(1, CYAN), m(2, AMBER));      // the hero
  p.setSpritePalette(4, 0, BLACK, m(1, GREY), m(2, GREY));       // the piston
  p.setSpritePalette(5, 0, m(1, GREY), m(2, GREY), WHITE);       // steam
  p.setSpritePalette(6, 0, WHITE, WHITE, WHITE);                 // bubbles
}

static void begin(Ppu& p) {
  p.reset();
  for (uint8_t b = 0; b < BANKS; ++b) p.setBank(b, chr.bank[b]);
  basePalettes(p);
}

static uint32_t hash(int x, int y) { return ((uint32_t(x) * 73856093u) ^ (uint32_t(y) * 19349663u)) * 2654435761u; }

// Memphis confetti on black: one cell in five carries a squiggle, a triangle, a dot grid...
static void backdrop(Ppu& p, int ox) {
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

static int text(Ppu& p, Ppu::Layer l, int x, int y, const char* s, uint8_t pal, bool dark = false) {
  return mc::ppu::text(p, l, x, y, s, pal, dark ? T::DARK_FONT : T::FONT);
}
static void textCentered(Ppu& p, Ppu::Layer l, int x, int w, int y, const char* s, uint8_t pal, bool dark = false) {
  text(p, l, x + (w - int(strlen(s))) / 2, y, s, pal, dark);
}

static void statusBar(Ppu& p, int ox, const char* key, int bpm, int bar, int beat, int level, int load) {
  p.fill(F, ox, 0, COLS, 1, cell(' ', 0));
  p.put(F, ox, 0, cell(uint16_t(T::SIGNAL + level), 0));
  text(p, F, ox + 2, 0, key, 0);
  char s[16];
  snprintf(s, sizeof s, "%d", bpm);
  p.put(F, ox + 10, 0, cell(T::NOTE, 0));
  text(p, F, ox + 11, 0, s, 0);
  snprintf(s, sizeof s, "%d.%d", bar, beat);
  text(p, F, ox + 17, 0, s, 0);
  T::inkBattery(chr, load);
  p.touchTile(T::BATTERY), p.touchTile(T::BATTERY + 1);
  p.put(F, ox + 27, 0, cell(T::BATTERY, 0));
  p.put(F, ox + 28, 0, cell(T::BATTERY + 1, 0));
  p.fill(F, ox, 1, COLS, 1, cell(T::ZIGZAG, 0));
}

static void softKeys(Ppu& p, int ox, const char* left, const char* right) {
  p.fill(F, ox, 38, COLS, 1, cell(T::ZIGZAG, 0, VFLIP));
  p.fill(F, ox, 39, COLS, 1, cell(' ', 0));
  text(p, F, ox + 1, 39, left, 0);
  p.put(F, ox + 14, 39, cell(T::HOME, 0));
  text(p, F, ox + 29 - int(strlen(right)), 39, right, 0);
}

static void block(Ppu& p, Ppu::Layer l, int x, int y, int w, int h, uint8_t pal, bool pressed = false) {
  frame(p, l, x, y, w, h, pressed ? T::PRESSED : T::RAISED, pal);
}
static void zigzag(Ppu& p, Ppu::Layer l, int x, int y, int w, uint8_t pal) { p.fill(l, x, y, w, 1, cell(T::ZIGZAG, pal)); }

// A Memphis palette: a neon face, black, an accent that clashes on purpose, white.
static void memphis(Ppu& p, uint8_t pal, uint8_t face, uint8_t accent) { p.setBgPalette(pal, face, BLACK, accent, WHITE); }

static void touchRing(Ppu& p, uint8_t slot, int cx, int cy, int age) {
  Sprite& s = p.sprite(slot);
  s.x = int16_t(cx - 8), s.y = int16_t(cy - 8);
  s.pal = 0;
  if (age < 3) s.tile = T::SPR_RING, s.flags = S_BIG;
  else if (age < 6) s.tile = T::SPR_RING2, s.flags = S_BIG;
  else s.flags = S_HIDDEN;
}

static void big(Ppu& p, Ppu::Layer l, int x, int y, char ch, uint8_t pal) {
  const int g = int(strchr("0123456789*#", ch) - "0123456789*#");
  mc::ppu::block(p, l, x, y, 2, 2, T::big(g), pal);
}

// ---------------------------------------------------------------------------------------------
// Home: the mixer, a 3 x 3 grid of apps.

struct App { const char* name; uint8_t face, accent; };
static const App APPS[9] = {
    {"PHONE", m(2, ORANGE), m(2, CYAN)}, {"ARCADE", m(2, MAGENTA), m(2, AMBER)}, {"LAB", m(2, LIME), m(1, VIOLET)},
    {"DANCE", m(2, CYAN), m(2, MAGENTA)}, {"JETS", m(2, AMBER), m(1, BLUE)},      {"MODEM", m(1, GREY), m(0, GREY)},
    {"OPTIONS", m(2, VIOLET), m(2, AMBER)}, {"", 0, 0}, {"", 0, 0},
};

static void homePalettes(Ppu& p) {
  for (int i = 0; i < 7; ++i) memphis(p, uint8_t(1 + i), APPS[i].face, APPS[i].accent);
}

static void homeCard(Ppu& p, int ox, int i, int level, bool pressed) {
  const int cx = ox + 1 + (i % 3) * 10, cy = 7 + (i / 3) * 10;
  if (i >= 7) {  // a slot for an app to come
    frame(p, F, cx, cy, 9, 10, T::CARD, 0);
    textCentered(p, F, cx, 9, cy + 4, "+", 0);
    return;
  }
  const uint8_t pal = uint8_t(1 + i);
  block(p, F, cx, cy, 9, 10, pal, pressed);
  zigzag(p, F, cx + 1, cy + 1, 7, pal);
  mc::ppu::block(p, F, cx + 3, cy + 2, 3, 3, T::icon(i), pal);
  textCentered(p, F, cx, 9, cy + 6, APPS[i].name, pal, true);
  if (i == 5) textCentered(p, F, cx, 9, cy + 8, "MUTE", pal, true);
  else if (i < 6) meter(p, F, cx + 1, cy + 8, 7, level, T::METER, pal);
}

static void home(Ppu& p, int ox, int frameNo, int pressed = -1) {
  backdrop(p, ox);
  // the SIM and its chord loop, on a black block
  block(p, F, ox + 1, 2, 28, 5, 0);
  text(p, F, ox + 2, 3, "SIM 1", 0);
  text(p, F, ox + 9, 3, "NIGHT DRIVE", 0);
  static const char* const chords[4] = {"Cm", "Ab", "Eb", "Bb"};
  const int now = (frameNo / 8) % 4;
  for (int i = 0; i < 4; ++i) {
    const int x = ox + 3 + i * 6;
    p.put(F, x - 1, 4, cell(i == now ? T::ARROW_R : ' ', 0));
    text(p, F, x, 4, chords[i], 0);
  }
  static const int levels[6] = {50, 40, 56, 30, 26, 0};
  for (int i = 0; i < 9; ++i) {
    const int wobble = int(6 * std::sin(frameNo * 0.9 + i * 1.7));
    homeCard(p, ox, i, levels[i < 6 ? i : 0] + (i < 5 ? wobble : 0), i == pressed);
  }
}

// ---------------------------------------------------------------------------------------------
// Phone: the bass, a keypad that dials patterns.

static void phonePalettes(Ppu& p) {
  memphis(p, 1, m(1, TEAL), m(2, AMBER));
  memphis(p, 2, m(1, MAGENTA), m(2, CYAN));
  memphis(p, 3, m(1, ORANGE), m(2, VIOLET));
  memphis(p, 4, m(0, VIOLET), m(2, MAGENTA));
  memphis(p, 5, m(2, MAGENTA), m(2, AMBER));  // a key held down
  p.setBgPalette(7, m(2, LCD), m(1, LCD), m(3, LCD), m(0, LCD));
}

static void phone(Ppu& p, int ox, int step, int pressed) {
  backdrop(p, ox);
  frame(p, F, ox + 1, 2, 28, 8, T::INSET, 7);
  text(p, F, ox + 2, 3, "DIAL  303 BASS", 7);
  text(p, F, ox + 21, 3, "REDIAL", 7);
  static const char number[] = "535*1#80";
  for (int i = 0; i < 8; ++i) big(p, F, ox + 3 + i * 3, 4, number[i], 7);
  static const uint8_t steps[16] = {1, 0, 2, 1, 0, 1, 0, 1, 2, 0, 1, 0, 1, 1, 0, 0};
  for (int i = 0; i < 16; ++i)
    p.put(F, ox + 3 + i + (i / 4), 7, cell(uint16_t(i == step ? T::STEP_NOW : (steps[i] == 2 ? T::STEP_ACCENT : steps[i] ? T::STEP_ON : T::STEP_OFF)), 7));
  text(p, F, ox + 23, 7, "C MIN", 7);
  static const char* const keys = "123456789*0#";
  static const char* const letters[12] = {"", "ABC", "DEF", "GHI", "JKL", "MNO", "PQRS", "TUV", "WXYZ", "ACC", "+OCT", "SLIDE"};
  for (int k = 0; k < 12; ++k) {
    const int x = ox + 2 + (k % 3) * 9, y = 11 + (k / 3) * 6;
    const bool down = k == pressed;
    const uint8_t pal = down ? 5 : (k >= 9 ? 4 : uint8_t(1 + k % 3));
    block(p, F, x, y, 8, 6, pal, down);
    big(p, F, x + 3, y + 1, keys[k], pal);
    textCentered(p, F, x, 7, y + 4, letters[k], pal);
  }
}

// ---------------------------------------------------------------------------------------------
// Arcade: chords and pads under a little game.

static void arcadePalettes(Ppu& p) {
  memphis(p, 1, m(1, TEAL), m(2, AMBER));     // bars
  memphis(p, 2, m(1, VIOLET), m(2, MAGENTA)); // chords
  memphis(p, 3, m(2, MAGENTA), m(2, AMBER));  // the chord sounding
  p.setBgPalette(4, m(0, INDIGO), m(0, VIOLET), m(1, VIOLET), WHITE);         // sky, stars
  p.setBgPalette(5, m(0, INDIGO), BLACK, m(2, AMBER), m(0, GREY));            // buildings, lit windows
  p.setBgPalette(6, m(0, INDIGO), m(2, MAGENTA), m(2, CYAN), m(3, MAGENTA));  // the neon sign (cycled)
  p.setBgPalette(7, BLACK, m(0, VIOLET), m(2, CYAN), WHITE);                  // the street
}

static S::Pool scenePool() {
  S::Pool pool;
  pool.add(0x340, 0x30);
  pool.add(T::POOL2, T::POOL2_N);
  pool.add(T::POOL1, T::POOL1_N);
  pool.add(0xD0, 0x30);
  return pool;
}

static void arcade(Ppu& p, int ox, int chordDown) {
  backdrop(p, ox);
  // the little game on the back layer: night city with a neon sign, the street
  S::Canvas c(240, 96);
  c.palette(0, 0, 30, 12, 4);
  for (int i = 0; i < 40; ++i) c.set(int(hash(i, 7) % 240), int(hash(i, 9) % 56), (i % 3) ? 2 : 3);
  static const int heights[15] = {40, 56, 32, 64, 48, 40, 72, 52, 36, 60, 44, 68, 40, 56, 36};
  for (int b = 0; b < 15; ++b) {
    const int x = b * 16, top = 88 - heights[b];
    c.palette(b * 2, top / 8, 2, 11 - top / 8, 5);
    c.rect(x, top, 16, 88 - top, 1);
    for (int wy = top + 4; wy < 84; wy += 6)
      for (int wx = x + 2; wx < x + 14; wx += 4)
        if (hash(wx, wy) % 3) c.rect(wx, wy, 2, 3, (hash(wy, wx) % 4) ? 2 : 3);
  }
  // the sign: ARCADE in tube letters, its colours cycling
  c.palette(8, 3, 14, 3, 6);
  c.rect(64, 24, 112, 24, 0);
  static const char* const sign[5] = {
      ".1...11....11..1...11...111", "1.1..1.1..1...1.1..1.1..1..", "111..11...1...111..1.1..11.", "1.1..1.1..1...1.1..1.1..1..", "1.1..1.1...11.1.1..11...111"};
  for (int y = 0; y < 5; ++y)
    for (int x = 0; x < 27; ++x)
      if (sign[y][x] == '1') c.rect(66 + x * 4, 26 + y * 4, 3, 3, uint8_t(1 + (x / 3) % 3));
  c.palette(0, 11, 30, 1, 7);
  c.rect(0, 88, 240, 8, 0);
  for (int x = 0; x < 240; x += 16) c.rect(x, 91, 8, 2, 2);
  S::Pool pool = scenePool();
  printf("arcade scene: %d tiles\n", S::bake(c, chr, pool, p, B, ox, 2));
  // the style switch, the grid
  block(p, F, ox + 1, 14, 28, 3, 0);
  text(p, F, ox + 3, 15, "STAB", 0);
  text(p, F, ox + 12, 15, " PAD ", 3, true);
  text(p, F, ox + 22, 15, "STRUM", 0);
  static const char* const labels[16] = {"BAR1", "BAR2", "BAR3", "BAR4", "Cm", "Ddim", "Eb", "Fm", "Gm", "Ab", "Bb", "Cm7", "Fm7", "Gsus", "AbM7", "Bb6"};
  for (int k = 0; k < 16; ++k) {
    const int x = ox + 1 + (k % 4) * 7, y = 17 + (k / 4) * 5;
    const bool bar = k < 4;
    const bool down = bar ? k == 1 : k == chordDown;
    const uint8_t pal = bar ? 1 : (down ? 3 : 2);
    block(p, F, x, y, 7, 5, pal, down);
    textCentered(p, F, x, 6, y + 2, labels[k], pal, bar || down);
  }
}

// ---------------------------------------------------------------------------------------------
// The lab: the mad machine. Its four drum wheels are the Euclidean rings; the drums are what
// the machine does: the kick is the piston slamming, the snare a burst of steam, the hat a
// spark between the coils, the zap the tanks flaring. Painted (scene.h), baked into tiles.

static void labPalettes(Ppu& p) {
  p.setBgPalette(1, m(0, INDIGO), BLACK, m(0, VIOLET), m(1, INDIGO));    // the wall
  p.setBgPalette(2, m(0, GREY), BLACK, m(1, GREY), m(2, GREY));          // iron
  p.setBgPalette(3, m(0, ORANGE), BLACK, m(1, ORANGE), m(2, AMBER));     // copper
  p.setBgPalette(4, m(0, BLUE), m(2, MAGENTA), m(2, GREEN), m(2, CYAN)); // the liquids
  p.setBgPalette(5, BLACK, m(0, GREY), m(1, GREY), m(2, AMBER));         // belt and flywheel (cycled)
  p.setBgPalette(6, m(0, GREY), BLACK, m(1, GREY), m(2, AMBER));         // the drum wheels
  p.setBgPalette(7, m(0, INDIGO), BLACK, m(2, CYAN), WHITE);             // verbs and pockets
}

// The four wheels into bank 3's surface: each turns so its current step is at the top, under
// the pointer; a hit is a lit peg, a rest a hole.
static void drumWheels(int step) {
  const int W = T::SURFACE_W * TILE;  // 96
  std::vector<uint8_t> px(size_t(W * W), 0);
  auto set = [&](int x, int y, uint8_t v) { if (x >= 0 && y >= 0 && x < W && y < W) px[size_t(y * W + x)] = v; };
  static const uint16_t pattern[4] = {0x8888, 0x0808, 0xB6B6, 0x2104};  // kick, snare, hat, zap
  for (int q = 0; q < 4; ++q) {
    const int cx = (q % 2) * 48 + 24, cy = (q / 2) * 48 + 25;
    for (int y = -23; y <= 23; ++y)
      for (int x = -23; x <= 23; ++x) {
        const int d = x * x + y * y;
        if (d <= 21 * 21) set(cx + x, cy + y, d >= 19 * 19 ? 2 : (d <= 5 * 5 ? 2 : (d <= 6 * 6 ? 1 : 0)));
      }
    const double turn = -(step / 16.0) * 2 * M_PI;
    for (int s = 0; s < 16; ++s) {
      const double a = turn + (s / 16.0) * 2 * M_PI - M_PI / 2;
      const int px0 = int(std::lround(cx + 14 * std::cos(a))), py0 = int(std::lround(cy + 14 * std::sin(a)));
      const bool hit = pattern[q] >> (15 - s) & 1;
      for (int y = -2; y <= 1; ++y)
        for (int x = -2; x <= 1; ++x)
          if (!((x == -2 || x == 1) && (y == -2 || y == 1))) set(px0 + x, py0 + y, hit ? 3 : 1);
      if (s % 4 == 0)  // spokes
        for (int r = 7; r < 11; ++r) set(int(std::lround(cx + r * std::cos(a + M_PI / 16))), int(std::lround(cy + r * std::sin(a + M_PI / 16))), 2);
    }
    for (int k = 0; k < 3; ++k)  // the pointer above the wheel
      for (int x = -k; x <= k; ++x) set(cx + x, cy - 23 + k, 3);
  }
  for (int ty = 0; ty < T::SURFACE_W; ++ty)
    for (int tx = 0; tx < T::SURFACE_W; ++tx) {
      uint16_t* t = chr.tile(uint16_t(T::SURFACE + ty * T::SURFACE_W + tx));
      for (int y = 0; y < TILE; ++y)
        for (int x = 0; x < TILE; ++x) plot(t, x, y, px[size_t((ty * TILE + y) * W + tx * TILE + x)]);
    }
}

static void lab(Ppu& p, int ox) {
  S::Canvas c(240, 208);  // screen rows 2..27
  // the wall: stone blocks
  c.palette(0, 0, 30, 21, 1);
  for (int y = 0; y < 168; y += 12)
    for (int x = -(y / 12 % 2) * 12; x < 240; x += 24) {
      c.rect(x + 1, y + 1, 22, 10, 0);
      c.rect(x + 1, y + 1, 22, 1, 3);
      c.rect(x, y, 24, 1, 1), c.rect(x, y, 1, 12, 1);
      c.dither(x + 2, y + 8, 20, 3, 0, 2);
    }
  // a shelf of flasks in the liquids' colours
  c.palette(8, 1, 15, 3, 4);
  c.rect(64, 8, 120, 16, 0);
  for (int i = 0; i < 7; ++i) {
    const int x = 70 + i * 16;
    c.rect(x + 3, 8, 4, 4, 0), c.rect(x + 2, 7, 6, 1, 3);
    c.disc(x + 5, 16, 5, uint8_t(1 + i % 3));
    c.set(x + 3, 14, 3);
  }
  c.rect(64, 22, 120, 2, 0);
  // the coils: copper windings on iron bases, a sphere on top
  for (int side = 0; side < 2; ++side) {
    const int x = side ? 208 : 8;
    c.palette(side ? 26 : 1, 0, 3, 4, 2);
    c.disc(x + 12, 16, 11, 2), c.disc(x + 9, 13, 4, 3), c.ring(x + 12, 16, 11, 11, 1);
    c.palette(side ? 26 : 1, 4, 3, 13, 3);
    for (int y = 32; y < 136; y += 3) c.rect(x + 4, y, 16, 2, 2), c.rect(x + 4, y + 2, 16, 1, 1), c.rect(x + 5, y, 3, 1, 3);
    c.palette(side ? 25 : 0, 17, 5, 4, 2);
    c.rect(x - 4, 136, 32, 32, 2), c.outline(x - 4, 136, 32, 32, 1), c.rect(x - 2, 138, 28, 2, 3);
    for (int k = 0; k < 4; ++k) c.set(x + k * 8, 160, 3);
  }
  // the tanks: three tubes of liquid, bubbling
  c.palette(5, 13, 3, 8, 4);
  for (int i = 0; i < 3; ++i) {
    const int x = 42 + i * 7;
    c.rect(x, 108, 6, 58, 0);
    c.rect(x + 1, 116 + i * 6, 4, 50 - i * 6, uint8_t(1 + i));
  }
  // the boiler: an iron body with the drum wheels in front, rivets, a vent and the piston on top
  c.palette(7, 5, 16, 16, 2);
  c.rect(56, 40, 128, 128, 2), c.outline(56, 40, 128, 128, 1), c.rect(58, 42, 124, 2, 3);
  for (int x = 60; x < 182; x += 10) c.set(x, 46, 3), c.set(x, 163, 3);
  c.palette(17, 0, 2, 5, 2);
  c.rect(140, 0, 16, 40, 2), c.outline(140, 0, 16, 40, 1), c.rect(142, 0, 2, 40, 3);
  c.palette(11, 3, 3, 2, 2);
  c.rect(88, 24, 24, 16, 2), c.outline(88, 24, 24, 16, 1);
  // copper pipes from the coils into the boiler
  c.palette(3, 11, 4, 1, 3), c.palette(23, 11, 3, 1, 3);
  c.rect(28, 90, 28, 4, 2), c.rect(28, 90, 28, 1, 3), c.rect(184, 90, 24, 4, 2), c.rect(184, 90, 24, 1, 3);
  // the flywheel and its belt (colours 1-2-3 by angle and along the belt: cycling turns them)
  c.palette(23, 13, 3, 6, 5);
  for (int y = -12; y <= 12; ++y)
    for (int x = -12; x <= 12; ++x) {
      const int d = x * x + y * y;
      if (d > 144) continue;
      const double a = std::atan2(double(y), double(x)) + M_PI;
      const uint8_t sector = uint8_t(1 + int(a / (2 * M_PI) * 9) % 3);
      c.set(196 + x, 140 + y, d >= 121 ? 2 : (d <= 9 ? 3 : sector));
    }
  for (int t = 0; t < 40; ++t) c.rect(184 + t / 4, 110 + t, 3, 1, uint8_t(1 + (t / 3) % 3));
  // the floor: a Memphis checker with a pink edge
  c.palette(0, 21, 30, 5, 0);
  for (int y = 168; y < 208; ++y)
    for (int x = 0; x < 240; ++x) c.set(x, y, y < 170 ? 2 : (((x / 8 + (y - 170) / 8) & 1) ? 3 : 0));
  // the wheels' window
  c.palette(9, 7, 12, 12, 6);
  c.rect(72, 56, 96, 96, 0);
  S::Pool pool = scenePool();
  printf("lab scene: %d tiles\n", S::bake(c, chr, pool, p, B, ox, 2));
  for (int y = 0; y < 12; ++y)  // the drum wheels: the surface's own tiles
    for (int x = 0; x < 12; ++x) p.put(B, ox + 9 + x, 9 + y, cell(uint16_t(T::SURFACE + y * 12 + x), 6));
  p.fill(B, ox, 28, COLS, 10, 0);
  // the words and the pockets, as the point-and-click games had them
  p.fill(F, ox, 28, COLS, 1, cell(' ', 0));
  textCentered(p, F, ox, COLS, 28, "PULL LEVER", 0);
  block(p, F, ox + 1, 29, 15, 9, 7);
  static const char* const verbs[6] = {"LOOK", "PUSH", "PULL", "USE", "OPEN", "KICK"};
  for (int i = 0; i < 6; ++i) {
    const int x = ox + 2 + (i % 3) * 5, y = 31 + (i / 3) * 3;
    if (i == 2) p.fill(F, x - 1, y, 6, 1, cell(' ', 0));  // the verb chosen, on black
    text(p, F, x, y, verbs[i], i == 2 ? 0 : 7, false);
  }
  block(p, F, ox + 16, 29, 13, 9, 7);
  static const char* const kits[4] = {"NES", "C64", "ARC", "SCI"};
  for (int i = 0; i < 4; ++i) {
    const int x = ox + 17 + (i % 2) * 6, y = 30 + (i / 2) * 4;
    mc::ppu::block(p, F, x, y, 3, 3, T::icon(2), 7);
    text(p, F, x + 3, y + 1, kits[i], i == 0 ? 0 : 7);
  }
}

static void labSprites(Ppu& p, int f) {
  const int step = f % 16;
  // the scientist at his lever, the pointer on it
  Sprite& a = p.sprite(1);
  Sprite& b = p.sprite(2);
  a.x = b.x = 210, a.y = 162, b.y = 178, a.tile = T::SPR_SCI, b.tile = T::SPR_SCI + 32, a.pal = b.pal = 2, a.flags = b.flags = S_BIG | S_HFLIP;
  Sprite& h = p.sprite(0);
  h.x = 196, h.y = 150, h.tile = T::SPR_HAND, h.pal = 2, h.flags = S_BIG;
  // the kick: the piston slams down on every fourth step and rises after
  Sprite& pi = p.sprite(3);
  pi.x = 92, pi.y = int16_t(16 + 8 - (step % 4) * 4), pi.tile = T::SPR_PISTON, pi.pal = 4, pi.flags = S_BIG | S_BEHIND;
  // the snare (steps 4 and 12): steam from the vent, drifting up
  for (int k = 0; k < 2; ++k) {
    Sprite& s = p.sprite(uint8_t(4 + k));
    const int age = (step + 16 - 4 - k) % 8;
    if (age < 4) s.x = int16_t(140 - k * 6 + age * 2), s.y = int16_t(12 - age * 3), s.tile = T::SPR_STEAM, s.pal = 5, s.flags = S_BIG;
    else s.flags = S_HIDDEN;
  }
  // the hat (0xB6B6): sparks between the coils
  const bool spark = (0xB6B6 >> (15 - step)) & 1;
  for (int k = 0; k < 11; ++k) {
    Sprite& s = p.sprite(uint8_t(10 + k));
    if (spark) s.x = int16_t(28 + k * 17), s.y = int16_t(18 + ((k + f) % 3) * 3), s.tile = T::SPR_BOLT, s.pal = 0, s.flags = uint8_t(S_BIG | ((k + f) % 2 ? S_HFLIP : 0));
    else s.flags = S_HIDDEN;
  }
  // bubbles in the tanks
  for (int k = 0; k < 3; ++k) {
    Sprite& s = p.sprite(uint8_t(24 + k));
    s.x = int16_t(41 + k * 7), s.y = int16_t(16 + 160 - ((f * 6 + k * 17) % 40)), s.tile = T::SPR_BUBBLE, s.pal = 6, s.flags = 0;
  }
  // the zap (0x2104): the tanks flare
  const bool zap = (0x2104 >> (15 - step)) & 1;
  p.setBgPalette(4, zap ? m(3, CYAN) : m(0, BLUE), m(2, MAGENTA), m(2, GREEN), m(2, CYAN));
}

// ---------------------------------------------------------------------------------------------
// Options and the incoming call.

static void optionsPalettes(Ppu& p) {
  memphis(p, 1, m(2, MAGENTA), m(2, AMBER));                     // the row being changed
  p.setBgPalette(2, BLACK, m(0, GREY), m(2, CYAN), WHITE);       // sliders
  p.setBgPalette(3, BLACK, m(0, CYAN), m(1, CYAN), m(2, CYAN));  // values
  p.setBgPalette(4, BLACK, m(0, LIME), m(1, LIME), m(2, LIME));  // the volume
  memphis(p, 5, m(2, AMBER), m(2, MAGENTA));                     // the title block
}

static void options(Ppu& p, int ox) {
  backdrop(p, ox);
  block(p, F, ox + 1, 2, 28, 35, 0);
  block(p, F, ox + 2, 3, 14, 3, 5);
  text(p, F, ox + 4, 4, "OPTIONS", 5, true);
  text(p, F, ox + 21, 4, "SIM 1", 3);
  struct Item { const char* label; const char* value; int kind; int v; };  // kind 0 text, 1 slider, 2 meter, 3 SIMs
  static const Item items[9] = {
      {"TEMPO", "< 120 >", 1, 11}, {"SWING", "54%", 1, 9},         {"KEY", "C", 0, 0},
      {"SCALE", "MINOR", 0, 0},     {"CHORDS", "NIGHT DRIVE", 0, 0}, {"VOLUME", "1/16", 2, 40},
      {"CALLS", "RARELY", 0, 0},    {"SIM", "", 3, 0},               {"ABOUT + TEST", ">", 0, 0},
  };
  for (int i = 0; i < 9; ++i) {
    const int y = 7 + i * 3;
    const bool sel = i == 0;
    if (sel) block(p, F, ox + 2, y - 1, 26, 3, 1);
    text(p, F, ox + 3, y, items[i].label, sel ? 1 : 0, sel);
    const char* v = items[i].value;
    text(p, F, ox + 27 - int(strlen(v)), y, v, sel ? 1 : 3, sel);
    if (items[i].kind == 1 && !sel) {
      for (int k = 0; k < 22; ++k)
        p.put(F, ox + 4 + k, y + 1, cell(uint16_t(k == items[i].v ? T::SLIDER + 1 : (k < items[i].v ? T::SLIDER + 2 : T::SLIDER)), 2));
    } else if (items[i].kind == 2) {
      meter(p, F, ox + 4, y + 1, 22, items[i].v * 176 / 100, T::METER, 4);
    } else if (items[i].kind == 3) {
      for (int s = 0; s < 4; ++s) {
        char n[2] = {char('1' + s), 0};
        text(p, F, ox + 17 + s * 3, y, n, s == 0 ? 0 : 3);
      }
    }
  }
}

static void callPalettes(Ppu& p) {
  memphis(p, 1, m(2, GREEN), m(2, AMBER));
  memphis(p, 2, m(2, RED), m(2, CYAN));
  memphis(p, 3, m(2, AMBER), m(2, MAGENTA));
  memphis(p, 4, m(2, CYAN), m(2, MAGENTA));
  memphis(p, 5, m(2, MAGENTA), m(2, AMBER));  // the card
  memphis(p, 6, m(2, MAGENTA), m(2, AMBER));  // its title strip, which flashes with the ring
}

// The call card on the front layer, over the keypad (rows 10..36), drawn at (ox, 0).
static void callCard(Ppu& p, int ox, int ring) {
  block(p, F, ox + 1, 10, 28, 27, 5);
  zigzag(p, F, ox + 2, 11, 25, 5);
  p.fill(F, ox + 2, 13, 26, 1, cell(' ', 6));
  textCentered(p, F, ox, 30, 13, "INCOMING CALL", 6, true);
  (void)ring;
  textCentered(p, F, ox, 30, 19, "DR. VOLT", 5, true);
  textCentered(p, F, ox, 30, 20, "555-0199", 5, true);
  static const char* const labels[4] = {"ANSWER", "DROP", "SPEAKER", "MAILBOX"};
  static const char* const what[4] = {"FILL", "BREAK", "BUILD-UP", "STUTTER"};
  for (int i = 0; i < 4; ++i) {
    const int x = ox + 2 + (i % 2) * 13, y = 22 + (i / 2) * 6;
    block(p, F, x, y, 13, 6, uint8_t(1 + i));
    textCentered(p, F, x, 12, y + 1, labels[i], uint8_t(1 + i), true);
    textCentered(p, F, x, 12, y + 3, what[i], uint8_t(1 + i), true);
  }
  textCentered(p, F, ox, 30, 34, "PICK UP ON THE ONE", 5, true);
}

static void callSprites(Ppu& p, int r) {
  Sprite& a = p.sprite(1);
  a.x = int16_t(112 + (r % 2 ? 1 : -1)), a.y = 116, a.tile = T::SPR_SCI, a.pal = 2, a.flags = S_BIG;  // the caller's portrait
  for (int i = 0; i < 2; ++i) {
    Sprite& n = p.sprite(uint8_t(3 + i));
    n.x = int16_t((i ? 146 : 76) + ((r + i) % 2) * 2), n.y = int16_t(118 - ((r + i) % 2) * 3), n.tile = T::SPR_NOTE, n.pal = 1, n.flags = uint8_t(S_BIG | (i ? S_HFLIP : 0));
  }
}

// ---------------------------------------------------------------------------------------------

static uint16_t frameBuf[SCREEN_W * SCREEN_H], fullBuf[SCREEN_W * SCREEN_H];
static std::string outDir;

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
static int push(Ppu& p, const char* name) {
  const int cells = p.flush([](int x, int y, int w, int h, const uint16_t* px) {
    for (int j = 0; j < h; ++j) memcpy(frameBuf + (y + j) * SCREEN_W + x, px + j * w, size_t(w) * 2);
  });
  for (int y = 0; y < SCREEN_H; ++y) p.renderLine(y, 0, SCREEN_W, fullBuf + y * SCREEN_W);
  int bad = 0;
  for (int i = 0; i < SCREEN_W * SCREEN_H; ++i) bad += frameBuf[i] != fullBuf[i];
  if (bad) fprintf(stderr, "%s: %d pixels differ from a full render\n", name, bad);
  return cells;
}

static void still(Ppu& p, const char* name) {
  push(p, name);
  writePpm(outDir + "/" + name + ".ppm", frameBuf, SCREEN_W, SCREEN_H);
}

static void anim(Ppu& p, const char* seq, int& n, const char* what) {
  char name[64];
  snprintf(name, sizeof name, "%s-%03d", seq, n);
  const int cells = push(p, name);
  writePpm(outDir + "/" + name + ".ppm", frameBuf, SCREEN_W, SCREEN_H);
  printf("%s  %4d cells (%3d%%)  %s\n", name, cells, cells * 100 / (COLS * ROWS), what);
  ++n;
}

// The CHR as four 128 x 128 sheets in grey, and the master palette under them.
static void sheet() {
  const int W = 4 * 128 + 3 * 8, H = 128 + 8 + 4 * 16;
  std::vector<uint16_t> px(size_t(W * H), rgb565(0x202020));
  static const uint16_t greys[4] = {rgb565(0x000000), rgb565(0x555566), rgb565(0xAAAABB), rgb565(0xFFFFFF)};
  for (int b = 0; b < 4; ++b)
    for (int t = 0; t < 256; ++t)
      for (int y = 0; y < 8; ++y)
        for (int x = 0; x < 8; ++x) {
          const uint16_t* tile = &chr.bank[b][t * TILE_WORDS];
          const int v = tile[y] >> (14 - 2 * x) & 3;
          px[size_t(((t / 16) * 8 + y) * W + b * 136 + (t % 16) * 8 + x)] = greys[v];
        }
  for (int i = 0; i < 64; ++i)
    for (int y = 0; y < 16; ++y)
      for (int x = 0; x < 32; ++x) px[size_t((136 + (i / 16) * 16 + y) * W + (i % 16) * 33 + x)] = rgb565(MASTER_RGB[i]);
  writePpm(outDir + "/sheet.ppm", px.data(), W, H);
}

static void screen(Ppu& p, void (*palettes)(Ppu&), const char* left, const char* right) {
  begin(p);
  if (palettes) palettes(p);
  statusBar(p, 0, "C MIN", 120, 2, 3, 3, 46);
  softKeys(p, 0, left, right);
}

int main(int argc, char** argv) {
  outDir = argc > 1 ? argv[1] : ".";
  T::ink(chr);
  static Ppu p;

  // --- stills ---
  screen(p, homePalettes, "MENU", "SIMS");
  home(p, 0, 8);
  touchRing(p, 0, 120, 100, 0);
  {
    Sprite& n = p.sprite(4);
    n.x = 60, n.y = 58, n.tile = T::SPR_NOTE, n.pal = 1, n.flags = S_BIG;
  }
  still(p, "home");

  screen(p, phonePalettes, "BACK", "WHEELS");
  phone(p, 0, 5, 4);
  touchRing(p, 0, 124, 126, 1);
  still(p, "phone");

  screen(p, arcadePalettes, "BACK", "LOOP");
  arcade(p, 0, 9);
  {
    Sprite& h = p.sprite(1);
    h.x = 112, h.y = 16 + 88 - 16, h.tile = T::SPR_HERO, h.pal = 3, h.flags = S_BIG;
    for (int i = 0; i < 3; ++i) {
      Sprite& n = p.sprite(uint8_t(2 + i));
      n.x = int16_t(84 + i * 24), n.y = int16_t(76 - (i % 2) * 10), n.tile = T::SPR_NOTE, n.pal = 1, n.flags = S_BIG;
    }
  }
  touchRing(p, 0, 92, 236, 0);
  still(p, "arcade");

  screen(p, labPalettes, "BACK", "MAP");
  drumWheels(4);
  lab(p, 0);
  labSprites(p, 4);
  still(p, "lab");

  screen(p, optionsPalettes, "BACK", "");
  options(p, 0);
  {
    Sprite& hand = p.sprite(0);
    hand.x = 6, hand.y = 66, hand.tile = T::SPR_HAND, hand.pal = 2, hand.flags = S_BIG;
  }
  still(p, "options");

  screen(p, phonePalettes, "", "");
  phone(p, 0, 15, -1);
  callPalettes(p);
  callCard(p, 0, 0);
  callSprites(p, 0);
  p.setBgPalette(7, m(1, LCD), m(0, LCD), m(2, LCD), m(0, LCD));  // the LCD dims
  still(p, "call");

  sheet();

  // --- the walk-through: the groove on the home screen, a touch, a wipe to the phone, keys, a call ---
  int n = 0;
  screen(p, homePalettes, "MENU", "SIMS");
  home(p, 0, 0);
  anim(p, "walk", n, "home");
  for (int f = 1; f <= 8; ++f) {
    home(p, 0, f);
    // the apps that just played flash their faces (a palette effect)
    memphis(p, 1, f % 4 == 0 ? m(3, ORANGE) : APPS[0].face, APPS[0].accent);
    memphis(p, 3, f % 4 == 2 ? m(3, LIME) : APPS[2].face, APPS[2].accent);
    statusBar(p, 0, "C MIN", 120, 2, 1 + f / 4, 3, 40 + f);
    anim(p, "walk", n, "home: meters move, cards flash on their notes");
  }
  for (int age = 0; age < 4; ++age) {
    touchRing(p, 0, 50, 70, age * 2);
    home(p, 0, 9 + age, age < 3 ? 0 : -1);
    anim(p, "walk", n, age == 0 ? "touch: the card sinks into its shadow, a ring" : "the ring fades");
  }
  // a change of app: wipe to the bare backdrop, change the palettes while nothing uses them,
  // wipe the phone in (drawn off screen, columns 32..61 of both layers)
  backdrop(p, 32);
  p.fill(F, 32, 2, COLS, 36, 0);
  for (int y = 0; y < ROWS; ++y)
    for (int x = 0; x < COLS; ++x)
      if (y < 2 || y >= 38) p.put(F, 32 + x, y, p.at(F, x, y));
  for (int s = 1; s <= 4; ++s) {
    wipe(p, F, 32, 0, 0, 0, COLS, ROWS, Wipe::Diagonal, s, 4);
    wipe(p, B, 32, 0, 0, 0, COLS, ROWS, Wipe::Diagonal, s, 4);
    anim(p, "walk", n, "wipe out to the backdrop (only the cells it replaces)");
  }
  phonePalettes(p);
  phone(p, 32, 0, -1);
  softKeys(p, 32, "BACK", "WHEELS");
  for (int s = 1; s <= 4; ++s) {
    wipe(p, F, 32, 0, 0, 0, COLS, ROWS, Wipe::Diagonal, s, 4);
    wipe(p, B, 32, 0, 0, 0, COLS, ROWS, Wipe::Diagonal, s, 4);
    anim(p, "walk", n, "the phone wipes in, its palettes already set");
  }
  for (int s = 0; s < 8; ++s) {
    phone(p, 0, (s + 1) & 15, s >= 2 && s <= 4 ? 4 : -1);
    if (s >= 2) touchRing(p, 0, 124, 126, (s - 2) * 2);
    anim(p, "walk", n, s == 2 ? "key 5 down" : "the playhead runs");
  }
  // the call: a black card opens with an iris over the keypad; under it the palettes change,
  // then the card's face is drawn in
  for (int y = 0; y < ROWS; ++y)
    for (int x = 0; x < COLS; ++x) p.put(F, 32 + x, y, p.at(F, x, y));
  block(p, F, 33, 10, 28, 27, 0);
  for (int y = 11; y < 36; ++y)
    for (int x = 2; x < 28; ++x) p.put(F, 32 + x, y, cell(' ', 0));
  for (int s = 1; s <= 4; ++s) {
    wipe(p, F, 33, 10, 1, 10, 28, 27, Wipe::Iris, s, 4);
    anim(p, "walk", n, "the call opens: a black card, an iris wipe");
  }
  callPalettes(p);
  p.setBgPalette(7, m(1, LCD), m(0, LCD), m(2, LCD), m(0, LCD));  // the LCD dims
  for (int r = 0; r < 10; ++r) {
    callCard(p, 0, r);
    callSprites(p, r);
    memphis(p, 6, r % 2 ? m(2, AMBER) : m(2, MAGENTA), r % 2 ? m(2, MAGENTA) : m(2, AMBER));  // the ring flashes the title
    anim(p, "walk", n, "ringing: the card flashes (palette), the caller shakes (sprites)");
  }

  // --- the lab running: two bars of sixteenths ---
  n = 0;
  screen(p, labPalettes, "BACK", "MAP");
  drumWheels(0);
  lab(p, 0);
  for (int f = 0; f < 32; ++f) {
    drumWheels(f % 16);
    for (int k = 0; k < 144; ++k) p.touchTile(uint16_t(T::SURFACE + k));
    labSprites(p, f);
    p.cycle(5);  // the belt runs, the flywheel turns
    statusBar(p, 0, "C MIN", 120, 2 + f / 16, 1 + (f % 16) / 4, 3, 48);
    anim(p, "lab", n, "the machine plays");
  }
  return 0;
}
