#pragma once
// The arcade: a dig under the city, and the chords are where you dig. The ground is a map of the
// harmony: seven columns of earth, one for each degree of the network (the scale), and four
// layers going down, one for each colour of chord:
//
//   topsoil  triads      clay  sevenths      rock  sus4      magma  sus2
//
// so every spot underground is a chord, and moving is choosing one. A D-pad moves the digger in
// four directions (through earth it digs, slower; through its tunnels it runs) and the action
// button acts on the spot he stands on: it plants the flag of the bar now playing there (that
// bar's chord becomes the spot's), or, with a bug ahead in the tunnel, pumps it (three pumps and
// it pops, with a chord stab). Bugs roam the tunnels and catch the digger (back to the surface);
// a rock falls when the earth under it is dug away, and lands with a crash (squashing a bug, or
// the digger). Gems change colour as they glow; digging one up picks the chords' style by its
// colour then: ruby stabs, sapphire pads, emerald plays the off-beats, topaz breaks the chord
// (low, high, middle, high, as the NES accompaniments did), amethyst runs it up like a harp. The
// four flags show the chord loop in the ground; the line under the field names them.
//
// The chords' sound is played by the dig itself, three gauges beside the button: LAMP (how deep
// the digger is: the deeper, the darker the chords, their cutoff), AIR (filled at the surface,
// breathed away underground: the chords ring long or get short of breath, their decay) and
// BUGS (how close the nearest bug is: the tension, the filter's resonance).
//
// The groove it writes: the shared chord loop (Settings::loop, a bar a flag) and the CHORDS
// track's pattern and sound. Pure.
#include <cstdint>
#include <cstdio>
#include <cstring>

#include "../band.h"
#include "look.h"

namespace cellphone {

using namespace mc::ppu;

class Arcade {
public:
  static constexpr int CW = 14, CH = 12;          // the field in 16-pixel spots (the surface row 0)
  static constexpr int FX = 8, FY = 16;           // its top left on the screen
  static constexpr int MSG_ROW = 26, BARS_ROW = 27, PAD_ROW = 28;
  static constexpr uint8_t SPRITE = 40;           // 40..63
  static constexpr int PAD_X = 4, ACT_X = 17, GAUGE_ROW = 33;  // the cross 8 x 8 cells, the button, the gauges
  enum Dir : int8_t { NONE = -1, UP = 0, RIGHT, DOWN, LEFT };
  enum Style : uint8_t { STAB = 0, PAD, OFFBEAT, BROKEN, HARP, STYLES };
  static constexpr int BUGS = 2, ROCKS = 4, GEMS = 3;
  static constexpr uint32_t SAY_MS = 1800;

  Arcade(Ppu& p, tiles::Chr& chr, Band& band) : p_(p), chr_(chr), band_(band) { newField(); }

  // The chord a spot stands for: its column's degree, its layer's colour. The surface is none.
  static bool chordAt(int cx, int cy, groove::Chord& c) {
    if (cy < 1 || cx < 0 || cx >= CW) return false;
    c.degree = uint8_t(cx / 2);
    c.kind = uint8_t(layerOf(cy));
    return true;
  }
  static int layerOf(int cy) { return cy <= 3 ? groove::TRIAD : (cy <= 6 ? groove::SEVENTH : (cy <= 9 ? groove::SUS4 : groove::SUS2)); }

  void enter() {
    tiles::inkPlayfield(chr_);  // the pad's tiles: the phone's panels borrow them
    // the flags where the loop's chords are (unless one already stands on its chord)
    const groove::Settings& s = band_.sim.settings;
    for (int b = 0; b < 4; ++b) {
      groove::Chord c;
      if (chordAt(flagX_[b], flagY_[b], c) && c.degree == s.loop.bar[b].degree && c.kind == s.loop.bar[b].kind) continue;
      const int top = s.loop.bar[b].kind == groove::TRIAD ? 1 : (s.loop.bar[b].kind == groove::SEVENTH ? 4 : (s.loop.bar[b].kind == groove::SUS4 ? 7 : 10));
      flagX_[b] = int8_t(s.loop.bar[b].degree * 2 + (b & 1));
      flagY_[b] = int8_t(top + (b >> 1));
    }
    say("DIG FOR CHORDS!", "");
  }
  void leave() { p_.hideSprites(SPRITE, 64); }

  void palettes() {
    using namespace look;
    p_.setBgPalette(1, m(0, ORANGE), BLACK, m(1, ORANGE), m(2, AMBER));   // topsoil
    p_.setBgPalette(2, m(0, ROSE), BLACK, m(1, MAGENTA), m(2, ROSE));     // clay
    p_.setBgPalette(3, m(0, INDIGO), BLACK, m(1, VIOLET), m(2, VIOLET));  // rock
    p_.setBgPalette(4, m(0, RED), BLACK, m(1, RED), m(2, ORANGE));        // magma
    p_.setBgPalette(5, m(0, INDIGO), m(0, GREEN), m(1, GREEN), m(2, LIME));  // the night, the grass
    memphis(p_, 6, m(2, CYAN), m(2, MAGENTA));                            // the pad and the button
    p_.setSpritePalette(1, 0, BLACK, m(2, ORANGE), WHITE);                // bugs
    p_.setSpritePalette(2, 0, BLACK, m(2, CYAN), WHITE);                  // the digger's flags
    p_.setSpritePalette(3, 0, BLACK, m(1, CYAN), m(2, AMBER));            // the digger
    p_.setSpritePalette(4, 0, BLACK, m(1, GREY), m(2, GREY));             // rocks
    p_.setSpritePalette(5, 0, BLACK, GEM_COLOUR[0], WHITE);               // gems (cycled)
  }

  // --- input ---
  // The D-pad held one way (or let go: NONE).
  void steer(Dir d) { want_ = d; }
  // Where on the screen is the D-pad's way, or -1 outside it; the action button is 4.
  static constexpr int ACT = 4;
  static int padAt(int x, int y) {
    const int cx = x / TILE, cy = y / TILE;
    if (cy < PAD_ROW || cy > 35) return -1;
    if (cx >= ACT_X) return cx <= ACT_X + 11 && cy < PAD_ROW + 4 ? ACT : -1;
    if (cx > PAD_X + 9) return -1;
    const int dx = x - (PAD_X + 4) * TILE, dy = y - (PAD_ROW + 4) * TILE;
    if (dx * dx + dy * dy < 64) return -1;  // the hub
    return (dx < 0 ? -dx : dx) > (dy < 0 ? -dy : dy) ? (dx < 0 ? LEFT : RIGHT) : (dy < 0 ? UP : DOWN);
  }

  // The action button: pump a bug ahead, or plant the playing bar's flag here. True if the groove
  // changed.
  bool act(uint32_t ms) {
    now_ = ms;
    const int bug = bugAhead();
    if (bug >= 0) {
      Bug& b = bugs_[bug];
      b.puff = uint8_t(b.puff + 1);
      b.deflate = 40;
      band_.touchSound(Band::DOWN, uint8_t(40 + b.puff * 30));
      if (b.puff >= 4) return pop(bug, "POP! THE BUG IS GONE.");
      say("PUMP! PUMP!", "");
      return false;
    }
    const int cx = (x_ + 8) / 16, cy = (y_ + 8) / 16;
    groove::Chord c;
    if (!chordAt(cx, cy, c)) return say("NOTHING TO PLANT ON GRASS.", ""), false;
    groove::Settings& s = band_.sim.settings;
    const int bar = int((band_.step() / 16) % groove::LOOP_BARS);
    s.loop.bar[bar] = c;
    flagX_[bar] = int8_t(cx), flagY_[bar] = int8_t(cy);
    groove::Track& tr = band_.sim.tracks[groove::CHORDS];
    bool empty = true;
    for (uint8_t v : tr.pattern) empty &= v == 0;
    if (empty) setStyle(STAB);  // a voice with nothing in it yet starts stabbing
    band_.preview(groove::CHORDS, 1);
    char name[8], b[32];
    groove::chordName(s, c, name);
    snprintf(b, sizeof b, "FLAG %d PLANTED", bar + 1);
    char v[32];
    snprintf(v, sizeof v, "BAR %d IS %s NOW", bar + 1, name);
    say(b, v);
    return true;
  }

  // --- a frame: the game moves, then the screen is drawn at column `ox` ---
  bool draw(int ox, uint32_t frames, uint32_t ms) {
    using namespace look;
    now_ = ms;
    bool changed = false;
    if (ox == 0) changed = update(frames);
    // the field: night and grass, the four layers of earth, the tunnels dug
    for (int cy = 0; cy < CH; ++cy)
      for (int cx = 0; cx < CW; ++cx) {
        const int x = ox + 1 + cx * 2, y = 2 + cy * 2;
        if (cy == 0) {
          p_.fill(B, x, y, 2, 1, cell(tiles::STARS, 5));
          p_.fill(B, x, y + 1, 2, 1, cell(tiles::GRASS, 5));
          continue;
        }
        if (dug(cx, cy)) {
          p_.fill(B, x, y, 2, 2, cell(0, 0));
          continue;
        }
        const uint8_t pal = uint8_t(1 + layerOf(cy));
        for (int k = 0; k < 4; ++k)
          p_.put(B, x + (k & 1), y + (k >> 1), cell(((cx + cy + k) % 3) ? tiles::DIRT : tiles::DIRT2, pal, (k & 1) ? HFLIP : 0));
      }
    p_.fill(B, ox, 2, 1, 24, cell(0, 0)), p_.fill(B, ox + 29, 2, 1, 24, cell(0, 0));
    p_.fill(F, ox, 2, COLS, 24, 0);
    for (int d = 0; d < 7; ++d) p_.put(F, ox + 2 + d * 4 + 1, 2, cell(uint16_t('1' + d), 0));  // the network's degrees, over their columns
    if (ox == 0) sprites(frames);
    else leave();
    // the line of what happened, the loop's four flags
    p_.fill(F, ox, MSG_ROW, COLS, 2, cell(' ', 0));
    const char* line = now_ - saidAt_ < SAY_MS || !value_[0] ? said_ : value_;
    textCentered(p_, F, ox, COLS, MSG_ROW, line, 0);
    const groove::Settings& s = band_.sim.settings;
    const int playing = int((band_.step() / 16) % groove::LOOP_BARS);
    for (int b = 0; b < 4; ++b) {
      char name[8], t[12];
      groove::chordName(s, s.loop.bar[b], name);
      snprintf(t, sizeof t, "%.6s", name);
      const int x = ox + 1 + b * 7;
      if (b == playing) p_.fill(F, x, BARS_ROW, 7, 1, cell(' ', 6));
      textCentered(p_, F, x, 7, BARS_ROW, t, b == playing ? 6 : 0, b == playing);
    }
    // the D-pad (one cross: a quarter of it flipped four ways, the arm held lit) and the button
    p_.fill(F, ox, PAD_ROW, COLS, 8, 0);
    for (int ty = 0; ty < 8; ++ty)
      for (int tx = 0; tx < 8; ++tx) {
        const int qx = tx < 4 ? tx : 7 - tx, qy = ty < 4 ? ty : 7 - ty;
        const bool vArm = tx >= 2 && tx <= 5 && (ty <= 2 || ty >= 5) && !((tx == 2 || tx == 5) && (ty == 2 || ty == 5));
        const bool hArm = ty >= 2 && ty <= 5 && (tx <= 2 || tx >= 5) && !((tx == 2 || tx == 5) && (ty == 2 || ty == 5));
        const int arm = vArm ? (ty < 4 ? UP : DOWN) : (hArm ? (tx < 4 ? LEFT : RIGHT) : NONE);
        const uint16_t base = arm != NONE && arm == held_ ? tiles::DPAD_PRESSED : tiles::DPAD;
        p_.put(F, ox + PAD_X + tx, PAD_ROW + ty, cell(uint16_t(base + qy * 16 + qx), 6, uint16_t((tx >= 4 ? HFLIP : 0) | (ty >= 4 ? VFLIP : 0))));
      }
    block(p_, F, ox + ACT_X, PAD_ROW, 12, 4, 6, actDown_);
    p_.fill(F, ox + ACT_X + 1, PAD_ROW + 1, 10, 2, cell(' ', 6));
    const char* label = bugAhead() >= 0 ? "PUMP" : "FLAG";
    textCentered(p_, F, ox + ACT_X + 1, 10, PAD_ROW + 1, label, 6, true);
    textCentered(p_, F, ox + ACT_X + 1, 10, PAD_ROW + 2, bugAhead() >= 0 ? "THE BUG" : "BAR HERE", 6, true);
    // the gauges the dig plays the chords' sound with
    static const char* const GAUGES[3] = {"LAMP", "AIR", "BUGS"};
    const uint8_t gv[3] = {lamp_, air_, danger_};
    for (int k = 0; k < 3; ++k) {
      const int y = GAUGE_ROW + k, lit = (gv[k] * 7 + 127) / 255;
      text(p_, F, ox + ACT_X, y, GAUGES[k], 0);
      for (int i = 0; i < 7; ++i) p_.put(F, ox + ACT_X + 5 + i, y, cell(uint16_t(tiles::SLIDER + (i < lit ? 2 : 0)), 0));
    }
    return changed;
  }
  void pressAct(bool down) { actDown_ = down; }
  void heldPad(int d) { held_ = d; }

  // for the tests and the walk
  int diggerX() const { return x_; }
  int diggerY() const { return y_; }
  int pops() const { return pops_; }
  bool dugAt(int cx, int cy) const { return dug(cx, cy); }
  int bugX(int i) const { return bugs_[i].x; }
  int bugY(int i) const { return bugs_[i].y; }
  void placeBug(int i, int cx, int cy) { bugs_[i] = Bug(), bugs_[i].x = int16_t(cx * 16), bugs_[i].y = int16_t(cy * 16), bugs_[i].alive = true; }
  void digAt(int cx, int cy) { dig(cx, cy); }
  int rockY(int i) const { return rocks_[i].y; }
  int found() const { return found_; }
  uint8_t lamp() const { return lamp_; }
  uint8_t air() const { return air_; }
  uint8_t danger() const { return danger_; }
  void putGem(int i, int cx, int cy) { gems_[i].cx = int8_t(cx), gems_[i].cy = int8_t(cy); }

private:
  struct Bug {
    int16_t x = 0, y = 0;
    int8_t dir = LEFT;
    uint8_t puff = 0, deflate = 0;
    bool alive = false;
    uint16_t away = 0;  // frames until it comes back
  };
  struct Rock {
    int16_t x = 0, y = 0;
    uint8_t state = 0, timer = 0;  // 0 resting, 1 wobbling, 2 falling, 3 landed, 4 gone
  };
  struct Gem {
    int8_t cx = 0, cy = 0;
  };
  static constexpr uint8_t GEM_COLOUR[STYLES] = {look::m(2, look::RED), look::m(2, look::BLUE), look::m(2, look::GREEN), look::m(2, look::AMBER),
                                                 look::m(2, look::VIOLET)};  // ruby, sapphire, emerald, topaz, amethyst
  static constexpr const char* GEM_NAMES[STYLES] = {"RUBY", "SAPPHIRE", "EMERALD", "TOPAZ", "AMETHYST"};
  static constexpr const char* STYLE_NAMES[STYLES] = {"THE CHORDS STAB", "THE CHORDS PAD", "THE OFF-BEATS", "THE CHORD BREAKS", "THE HARP RUNS"};

  bool dug(int cx, int cy) const { return cx >= 0 && cy >= 0 && cx < CW && cy < CH && (cy == 0 || (dug_[cy] >> cx & 1)); }
  void dig(int cx, int cy) {
    if (cx >= 0 && cy > 0 && cx < CW && cy < CH) dug_[cy] = uint16_t(dug_[cy] | (1u << cx));
  }
  bool rockAt(int cx, int cy, int except = -1) const {
    for (int i = 0; i < ROCKS; ++i)
      if (i != except && rocks_[i].state < 3 && (rocks_[i].x + 8) / 16 == cx && (rocks_[i].y + 15) / 16 == cy) return true;
    return false;
  }
  bool open(int cx, int cy) const { return cx >= 0 && cy >= 0 && cx < CW && cy < CH && !rockAt(cx, cy); }
  static int isqrt(int v) {
    int r = 0;
    while ((r + 1) * (r + 1) <= v) ++r;
    return r;
  }
  uint32_t rand_() { return seed_ = seed_ * 1664525u + 1013904223u, seed_ >> 8; }

  void say(const char* said, const char* value) {
    snprintf(said_, sizeof said_, "%.28s", said);
    snprintf(value_, sizeof value_, "%.28s", value);
    saidAt_ = now_;
  }

  void newField() {
    memset(dug_, 0, sizeof dug_);
    x_ = 7 * 16, y_ = 0, dir_ = DOWN;
    // two caves with a bug in each, four rocks, three gems
    static const int8_t CAVES[BUGS][2] = {{2, 5}, {9, 9}};
    for (int i = 0; i < BUGS; ++i) {
      for (int k = 0; k < 3; ++k) dig(CAVES[i][0] + k, CAVES[i][1]);
      placeBug(i, CAVES[i][0] + 1, CAVES[i][1]);
    }
    static const int8_t ROCK_AT[ROCKS][2] = {{4, 2}, {11, 3}, {6, 6}, {1, 8}};
    for (int i = 0; i < ROCKS; ++i) rocks_[i] = Rock(), rocks_[i].x = int16_t(ROCK_AT[i][0] * 16), rocks_[i].y = int16_t(ROCK_AT[i][1] * 16);
    for (int i = 0; i < GEMS; ++i) placeGem(i);
    for (int b = 0; b < 4; ++b) flagX_[b] = -1;
  }
  void placeGem(int i) {
    for (int tries = 0; tries < 40; ++tries) {
      const int cx = int(rand_() % CW), cy = 2 + int(rand_() % (CH - 2));
      if (dug(cx, cy) || rockAt(cx, cy)) continue;
      gems_[i].cx = int8_t(cx), gems_[i].cy = int8_t(cy);
      return;
    }
    gems_[i].cx = -1;
  }

  void setStyle(int st) {
    static const uint8_t P[STYLES][16] = {
        {1, 0, 0, 1, 0, 0, 1, 0, 0, 0, 1, 0, 0, 1, 0, 0},  // stabs
        {1, 2, 2, 2, 2, 2, 2, 2, 2, 2, 2, 2, 2, 2, 2, 2},  // a pad: struck on the one, let ring
        {0, 0, 1, 0, 0, 0, 1, 0, 0, 0, 1, 0, 0, 0, 1, 0},  // the off-beats
        {3, 5, 4, 5, 3, 5, 4, 5, 3, 5, 4, 5, 3, 5, 4, 5},  // broken: low, high, middle, high
        {3, 4, 5, 6, 7, 0, 6, 0, 3, 4, 5, 6, 7, 6, 5, 4},  // a harp run up and down
    };
    static const uint8_t SOUND[STYLES] = {2, 0, 1, 2, 1};  // power fifths, strings, the C64 arp
    groove::Track& tr = band_.sim.tracks[groove::CHORDS];
    memcpy(tr.pattern, P[st], 16);
    tr.sound = SOUND[st];
  }

  // The first bug in the tunnel straight ahead, within three spots, or -1.
  int bugAhead() const {
    static const int DX[4] = {0, 1, 0, -1}, DY[4] = {-1, 0, 1, 0};
    const int cx = (x_ + 8) / 16, cy = (y_ + 8) / 16;
    for (int k = 0; k <= 3; ++k) {
      const int tx = cx + DX[dir_] * k, ty = cy + DY[dir_] * k;
      if (k > 0 && !dug(tx, ty)) return -1;
      for (int i = 0; i < BUGS; ++i)
        if (bugs_[i].alive && (bugs_[i].x + 8) / 16 == tx && (bugs_[i].y + 8) / 16 == ty) return i;
    }
    return -1;
  }

  bool pop(int i, const char* msg) {
    Bug& b = bugs_[i];
    b.alive = false, b.away = 150, b.puff = 0;
    ++pops_;
    band_.preview(groove::CHORDS, 1);  // a stab for the pop
    char v[32];
    snprintf(v, sizeof v, "BUGS POPPED: %d", pops_);
    say(msg, v);
    return false;
  }

  void caught() {
    x_ = 7 * 16, y_ = 0, dir_ = DOWN;
    band_.touchSound(Band::CRACK, 220);
    say("OUCH! A BUG GOT YOU.", "BACK TO THE SURFACE");
  }

  // One frame of the game; true if the groove changed (a gem).
  bool update(uint32_t f) {
    bool changed = false;
    // the digger: turns only on the grid; digs through earth at half speed
    if (want_ != NONE) {
      static const int DX[4] = {0, 1, 0, -1}, DY[4] = {-1, 0, 1, 0};
      int d = want_;
      const bool alignedX = x_ % 16 == 0, alignedY = y_ % 16 == 0;
      if ((d == UP || d == DOWN) && !alignedX) d = dir_ == LEFT || dir_ == RIGHT ? int(dir_) : (x_ % 16 < 8 ? LEFT : RIGHT);
      if ((d == LEFT || d == RIGHT) && !alignedY) d = dir_ == UP || dir_ == DOWN ? int(dir_) : (y_ % 16 < 8 ? UP : DOWN);
      dir_ = int8_t(d);
      const int tx = (DX[d] > 0 ? x_ + 16 : (DX[d] < 0 ? x_ - 1 : x_)) / 16, ty = (DY[d] > 0 ? y_ + 16 : (DY[d] < 0 ? y_ - 1 : y_)) / 16;
      const bool inside = tx >= 0 && ty >= 0 && tx < CW && ty < CH && (x_ % 16 || y_ % 16 || open(tx, ty));
      if (inside) {
        const bool earth = !dug(tx, ty);
        if (x_ % 16 == 0 && y_ % 16 == 0) digging_ = earth;  // a spot of earth is dug all the way through
        const int speed = !digging_ && x_ % 2 == 0 && y_ % 2 == 0 ? 2 : 1;  // tunnels run, earth is dug
        x_ += DX[d] * speed, y_ += DY[d] * speed;
        x_ = x_ < 0 ? 0 : (x_ > (CW - 1) * 16 ? (CW - 1) * 16 : x_);
        y_ = y_ < 0 ? 0 : (y_ > (CH - 1) * 16 ? (CH - 1) * 16 : y_);
        if (earth) {
          dig(tx, ty);
          if (tx != lastDugX_ || ty != lastDugY_) {
            lastDugX_ = tx, lastDugY_ = ty;
            band_.touchSound(Band::UP, uint8_t(255 - ty * 18));  // deeper, lower
          }
        }
      }
    }
    const int cx = (x_ + 8) / 16, cy = (y_ + 8) / 16;
    dig(cx, cy);
    // gems: dug up, they pick the style by the colour they glow now
    const int glow = int(f / 45 % STYLES);
    for (int i = 0; i < GEMS; ++i)
      if (gems_[i].cx == cx && gems_[i].cy == cy) {
        setStyle(glow);
        ++found_;
        char b[32];
        snprintf(b, sizeof b, "A %s!", GEM_NAMES[glow]);
        say(b, STYLE_NAMES[glow]);
        band_.preview(groove::CHORDS, 1);
        placeGem(i);
        changed = true;
      }
    // bugs: along the tunnels, turning at random where they can; a puffed one waits
    for (int i = 0; i < BUGS; ++i) {
      Bug& b = bugs_[i];
      if (!b.alive) {
        if (b.away && --b.away == 0) {  // back, in a cave of its own away from the digger
          const int ccx = cx < CW / 2 ? CW - 3 : 2, ccy = 4 + int(rand_() % 6);
          for (int k = -1; k <= 1; ++k) dig(ccx + k, ccy);
          placeBug(i, ccx, ccy);
        }
        continue;
      }
      if (b.puff) {
        if (b.deflate && --b.deflate == 0) b.puff = uint8_t(b.puff - 1), b.deflate = b.puff ? 40 : 0;
        continue;
      }
      if (f % 2) {
        static const int DX[4] = {0, 1, 0, -1}, DY[4] = {-1, 0, 1, 0};
        if (b.x % 16 == 0 && b.y % 16 == 0) {
          const int bx = b.x / 16, by = b.y / 16;
          int choices[4], n = 0;
          for (int d = 0; d < 4; ++d)
            if (d != (b.dir + 2) % 4 && by + DY[d] > 0 && dug(bx + DX[d], by + DY[d]) && !rockAt(bx + DX[d], by + DY[d])) choices[n++] = d;
          if (n) b.dir = int8_t(choices[rand_() % uint32_t(n)]);
          else b.dir = int8_t((b.dir + 2) % 4);  // a dead end: back
          if (!dug(bx + DX[b.dir], by + DY[b.dir]) || by + DY[b.dir] <= 0) continue;
        }
        b.x = int16_t(b.x + DX[b.dir]), b.y = int16_t(b.y + DY[b.dir]);
      }
      const int dx = b.x - x_, dy = b.y - y_;
      if (dx * dx + dy * dy < 12 * 12) caught();
    }
    // rocks: earth dug away under one, it wobbles, falls, lands with a crash
    for (int i = 0; i < ROCKS; ++i) {
      Rock& r = rocks_[i];
      const int rx = (r.x + 8) / 16, below = r.y / 16 + 1;
      switch (r.state) {
        case 0:
          if (below < CH && dug(rx, below) && !(cx == rx && cy == below)) r.state = 1, r.timer = 30;
          break;
        case 1:
          if (--r.timer == 0) r.state = 2;
          break;
        case 2: {
          r.y = int16_t(r.y + 3);
          const int under = (r.y + 16) / 16;
          for (int k = 0; k < BUGS; ++k)
            if (bugs_[k].alive && (bugs_[k].x + 8) / 16 == rx && (bugs_[k].y + 8) / 16 == (r.y + 15) / 16) pop(k, "CRUNCH! A ROCK GOT IT.");
          if ((x_ + 8) / 16 == rx && (y_ + 8) / 16 == (r.y + 15) / 16) caught();
          if (under >= CH || !dug(rx, under)) {
            r.y = int16_t((under - 1) * 16), r.state = 3, r.timer = 20;
            band_.touchSound(Band::CRACK, 30);
          }
          break;
        }
        case 3:
          if (--r.timer == 0) r.state = 4;
          break;
        default: break;
      }
    }
    // the gauges: the dig plays the chords' sound (only the sound: nothing to keep)
    lamp_ = uint8_t(230 - (y_ * 176) / ((CH - 1) * 16));
    if (y_ == 0) air_ = uint8_t(air_ > 247 ? 255 : air_ + 8);
    else if (f % 2 == 0 && air_) --air_;
    int near = 1 << 30;
    for (int i = 0; i < BUGS; ++i)
      if (bugs_[i].alive) {
        const int dx = bugs_[i].x - x_, dy = bugs_[i].y - y_, d2 = dx * dx + dy * dy;
        near = d2 < near ? d2 : near;
      }
    const int want = near >= 96 * 96 ? 0 : 255 - int(255 * isqrt(near) / 96);
    danger_ = uint8_t(danger_ + (want - danger_) / 4);
    groove::Track& ct = band_.sim.tracks[groove::CHORDS];
    ct.knob[0] = lamp_, ct.knob[1] = uint8_t(96 + danger_ * 159 / 255), ct.knob[3] = uint8_t(40 + air_ * 215 / 255);
    // a step heard where the digger stands now, named on the line when nothing else is said
    if (now_ - saidAt_ >= SAY_MS) {
      groove::Chord c;
      char name[8];
      if (chordAt(cx, cy, c)) groove::chordName(band_.sim.settings, c, name), snprintf(value_, sizeof value_, "UNDER YOU: %s", name);
      else snprintf(value_, sizeof value_, "DIG DOWN FOR CHORDS");
    }
    return changed;
  }

  Sprite& spr(int i) { return p_.sprite(uint8_t(SPRITE + i)); }

  void sprites(uint32_t f) {
    auto put = [&](int i, int x, int y, uint16_t tile, uint8_t pal, uint8_t flags) {
      Sprite& s = spr(i);
      s.x = int16_t(FX + x), s.y = int16_t(FY + y), s.tile = tile, s.pal = pal, s.flags = flags;
    };
    // the digger, facing his way
    put(0, x_, y_ - (y_ == 0 ? 2 : 0), tiles::SPR_HERO, 3, uint8_t(S_BIG | (dir_ == LEFT ? S_HFLIP : 0)));
    for (int i = 0; i < BUGS; ++i) {
      const Bug& b = bugs_[i];
      if (!b.alive) put(1 + i, 0, 0, 0, 1, S_HIDDEN);
      else put(1 + i, b.x, b.y, b.puff ? tiles::SPR_PUFF : ((f / 8) % 2 ? tiles::SPR_BUG2 : tiles::SPR_BUG), 1, uint8_t(S_BIG | (b.dir == LEFT ? S_HFLIP : 0)));
    }
    for (int i = 0; i < ROCKS; ++i) {
      const Rock& r = rocks_[i];
      const int wob = r.state == 1 ? int((f / 2) % 2) * 2 - 1 : 0;
      if (r.state >= 4 || (r.state == 3 && f % 4 < 2)) put(3 + i, 0, 0, 0, 4, S_HIDDEN);
      else put(3 + i, r.x + wob, r.y, tiles::SPR_ROCK, 4, S_BIG);
    }
    for (int i = 0; i < GEMS; ++i) {
      if (gems_[i].cx < 0) put(7 + i, 0, 0, 0, 5, S_HIDDEN);
      else put(7 + i, gems_[i].cx * 16, gems_[i].cy * 16, tiles::SPR_GEM, 5, S_BIG);
    }
    p_.setColour(5, 2, GEM_COLOUR[f / 45 % STYLES], true);  // the gems' glow, turning
    for (int b = 0; b < 4; ++b) {
      if (flagX_[b] < 0) put(10 + b, 0, 0, 0, 2, S_HIDDEN);
      else put(10 + b, flagX_[b] * 16 + (b & 1) * 3, flagY_[b] * 16 - 2, tiles::SPR_FLAG, 2, S_BIG);
    }
  }

  Ppu& p_;
  tiles::Chr& chr_;
  Band& band_;
  uint8_t lamp_ = 230, air_ = 255, danger_ = 0;
  uint16_t dug_[CH] = {};
  int x_ = 0, y_ = 0, lastDugX_ = -1, lastDugY_ = -1, pops_ = 0, found_ = 0, held_ = -1;
  int8_t dir_ = DOWN, want_ = NONE;
  bool actDown_ = false, digging_ = false;
  Bug bugs_[BUGS];
  Rock rocks_[ROCKS];
  Gem gems_[GEMS];
  int8_t flagX_[4] = {-1, -1, -1, -1}, flagY_[4] = {};
  char said_[32] = {}, value_[32] = {};
  uint32_t saidAt_ = 0, now_ = 0, seed_ = 0xD16D;
};

}  // namespace cellphone
