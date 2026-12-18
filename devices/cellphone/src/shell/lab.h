#pragma once
// The lab: a mad scientist's cellar, point and click, and the drums are what his machine does.
// Its four parts are the four drum voices, each driven by a peg wheel in the boiler's window (a
// Euclidean rhythm: pegs spread round 16 steps, the wheel turned some notches):
//
//   the steam hammer  KICK   slams down          the vent          SNARE  blows steam
//   the Tesla coils   HAT    spark across        the glowing tanks ZAP    flare
//
// Pick a verb, then a part (or its wheel), and the scientist walks over and does it: LOOK says
// what it is (and its wheel: pegs and turn, the music only as a value), PUSH adds a peg, PULL
// takes one, TURN turns the wheel a notch, USE fires the part once (the flywheel starts and
// stops the machine: the track's mute), KICK anything is percussive maintenance (every wheel
// knocked round at random, the room shakes). The two Tesla coils are sliders: dragged up or down,
// the left one's charge is the kit's pitch, the right one's its decay. The pockets hold three
// cartridges, the machine's moods (a kit tuned its own way and the cellar painted its own way):
// tapping one loads it. The wheels are the drum track's knobs (groove::wheel), so the machine
// is saved on the SIM with the groove.
//
// The cellar is painted on the desktop and baked into flash (face/lab_scene.h, 132 tiles copied
// into CHR-RAM when the lab opens); the wheels are drawn into the drawing surface when they turn;
// everything that moves is a sprite or a palette. Pure.
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>

#include "../band.h"
#include "../face/lab_scene.h"
#include "look.h"

namespace cellphone {

using namespace mc::ppu;

class Lab {
public:
  // Hit ids (0..31): the parts, then the verbs, then the pockets.
  enum Spot : uint8_t { HAMMER = 0, VENT, COILS, TANKS, WHEEL0, WHEEL1, WHEEL2, WHEEL3, FLYWHEEL, FLOOR, SPOTS };
  enum Verb : uint8_t { LOOK = 0, PUSH, PULL, TURN, USE, KICK, VERBS };
  static constexpr int COIL_ID = 10, VERB_ID = 16, ITEM_ID = 24;  // COIL_ID + 0 left, + 1 right
  static constexpr int COIL_TOP = 56, COIL_SPAN = 120;              // a coil's slider, screen y
  static constexpr int MSG_ROW = 28, PANEL_ROW = 29;
  static constexpr uint8_t SPRITE = 40;  // 40..63: the scientist, the pointer, the machine
  static constexpr uint32_t SAY_MS = 1800;

  Lab(Ppu& p, tiles::Chr& chr, Band& band) : p_(p), chr_(chr), band_(band) {}

  // The screen opens: the cellar's tiles into CHR-RAM, the machine as the SIM has it.
  void enter() {
    for (int i = 0; i < lab_scene::TILES; ++i) memcpy(chr_.tile(uint16_t(tiles::POOL2 + i)), lab_scene::TILE_WORDS + i * 8, 16);
    groove::Track& tr = band_.sim.tracks[groove::DRUMS];
    bool unset = true;
    for (uint8_t k : tr.knob) unset &= k == groove::WHEELS_UNSET;
    if (unset) {  // a groove from before the machine: its wheels as a new phone has them
      memcpy(tr.knob, groove::DRUM_WHEELS, groove::KNOBS);
      groove::wheelsPattern(tr.knob, tr.pattern);
    }
    drawnStep_ = -1;
    sciX_ = sciTo_ = 200;
    say("WHAT A NIGHT FOR SCIENCE!", "");
  }
  void leave() { p_.hideSprites(SPRITE, 64); }

  // The lab's palettes: 1 the wall, 2 iron, 3 copper, 4 the liquids, 5 belt and flywheel, 6 the
  // wheels (7 is the bar's: the verbs and the pockets). Each cartridge paints the cellar its own
  // way, as it tunes the machine its own way (sounds.h): HOT a boiler room glowing red, ION the
  // night of the Tesla coils, GOO a toxic green.
  void palettes() {
    using namespace look;
    switch (band_.sim.tracks[groove::DRUMS].sound % 3) {
      case 0:
        p_.setBgPalette(1, m(0, RED), BLACK, m(0, ORANGE), m(1, RED));
        p_.setBgPalette(3, m(0, ORANGE), BLACK, m(1, AMBER), m(2, AMBER));
        p_.setBgPalette(4, m(0, RED), m(2, ORANGE), m(2, AMBER), m(2, LIME));
        break;
      case 1:
        p_.setBgPalette(1, m(0, INDIGO), BLACK, m(0, VIOLET), m(1, INDIGO));
        p_.setBgPalette(3, m(0, ORANGE), BLACK, m(1, ORANGE), m(2, AMBER));
        p_.setBgPalette(4, m(0, BLUE), m(2, MAGENTA), m(2, GREEN), m(2, CYAN));
        break;
      default:
        p_.setBgPalette(1, m(0, TEAL), BLACK, m(0, GREEN), m(1, TEAL));
        p_.setBgPalette(3, m(0, LIME), BLACK, m(1, LIME), m(2, GREEN));
        p_.setBgPalette(4, m(0, GREEN), m(2, LIME), m(2, MAGENTA), m(2, GREEN));
        break;
    }
    p_.setBgPalette(2, m(0, GREY), BLACK, m(1, GREY), m(2, GREY));
    p_.setBgPalette(5, BLACK, m(0, GREY), m(1, GREY), m(2, AMBER));
    p_.setBgPalette(6, m(0, GREY), BLACK, m(1, GREY), m(2, AMBER));
  }

  // What is at (x, y) on the screen, or -1.
  int hit(int x, int y) const {
    const int cy = y / TILE;
    if (cy == MSG_ROW) return -1;
    if (cy >= PANEL_ROW && cy < PANEL_ROW + 7) {
      const int cx = x / TILE;
      if (cx >= 1 && cx < 16) {  // verbs: three a row, two rows
        const int col = (cx - 2) / 5, row = (cy - PANEL_ROW - 1) / 3;
        if (col >= 0 && col < 3 && row >= 0 && row < 2) return VERB_ID + row * 3 + col;
        return -1;
      }
      if (cx >= 16 && cx < 29) return ITEM_ID + (cx - 16) * 3 / 13;
      return -1;
    }
    // the cellar (screen row 2 = scene y 0)
    const int sx = x, sy = y - 16;
    if (sy < 0 || sy >= 208) return -1;
    if (sx >= 72 && sx < 168 && sy >= 56 && sy < 152) return WHEEL0 + (sx - 72) / 48 + 2 * ((sy - 56) / 48);
    if (sx >= 180 && sx < 214 && sy >= 108 && sy < 168) return FLYWHEEL;
    if (sx >= 84 && sx < 118 && sy >= 20 && sy < 48) return HAMMER;
    if (sx >= 136 && sx < 160 && sy >= 0 && sy < 44) return VENT;
    if ((sx < 38 || sx >= 202) && sy < 168) return COIL_ID + (sx >= 202);
    if (sx >= 38 && sx < 68 && sy >= 100 && sy < 168) return TANKS;
    if (sy >= 168) return FLOOR;
    return -1;
  }

  // Tapped: a verb chosen, a cartridge loaded, or the verb done to a part. True if the groove
  // changed.
  bool tap(int id, uint32_t ms) {
    now_ = ms;
    if (id >= VERB_ID && id < VERB_ID + VERBS) {
      verb_ = uint8_t(id - VERB_ID);
      say(VERB_NAMES[verb_], "");
      return false;
    }
    groove::Track& tr = band_.sim.tracks[groove::DRUMS];
    if (id >= ITEM_ID && id < ITEM_ID + 3) {
      tr.sound = uint8_t(id - ITEM_ID);
      char b[32];
      snprintf(b, sizeof b, "IN GOES THE %s CARTRIDGE", ITEMS[tr.sound]);
      say(b, MOODS[tr.sound]);
      palettes();  // the cellar changes with it
      band_.preview(groove::DRUMS, groove::KICK | groove::HAT);
      return true;
    }
    if (id < 0 || id >= SPOTS) return false;
    const Spot s = Spot(id);
    walkTo(s);
    if (s == FLOOR) return false;
    const int v = s >= WHEEL0 && s <= WHEEL3 ? s - WHEEL0 : (s <= TANKS ? int(s) : -1);  // the voice, or -1
    char b[40], val[40];
    if (v >= 0) wheelText(v, val);
    else snprintf(val, sizeof val, "THE MACHINE IS %s", tr.mute ? "OFF" : "RUNNING");
    switch (verb_) {
      case LOOK:
        if (s >= WHEEL0 && s <= WHEEL3) snprintf(b, sizeof b, "THE %s'S PEG WHEEL", PART_NAMES[v]);
        else snprintf(b, sizeof b, "%s", LOOKS[s]);
        say(b, val);
        return false;
      case PUSH:
      case PULL: {
        if (v < 0) return say("IT WON'T BUDGE.", val), false;
        uint8_t& w = tr.knob[v];
        const int pegs = groove::wheelPegs(w) + (verb_ == PUSH ? 1 : -1);
        if (pegs < 0 || pegs > 15) return say(verb_ == PUSH ? "IT'S FULL OF PEGS." : "NO PEGS LEFT.", val), false;
        w = groove::wheel(pegs, groove::wheelTurn(w));
        changed();
        wheelText(v, val);
        snprintf(b, sizeof b, "%s %s", verb_ == PUSH ? "A PEG IN:" : "A PEG OUT:", PART_NAMES[v]);
        say(b, val);
        return true;
      }
      case TURN: {
        if (v < 0) {
          say("WHEEEE!", val);
          band_.preview(groove::DRUMS, groove::ZAP);
          return false;
        }
        uint8_t& w = tr.knob[v];
        w = groove::wheel(groove::wheelPegs(w), (groove::wheelTurn(w) + 1) % 16);
        changed();
        wheelText(v, val);
        snprintf(b, sizeof b, "THE %s WHEEL CLICKS ROUND", PART_NAMES[v]);
        say(b, val);
        return true;
      }
      case USE:
        if (v >= 0 && (band_.broken() >> v & 1)) {  // a broken part mended
          band_.setBroken(uint8_t(band_.broken() & ~(1 << v)));
          snprintf(b, sizeof b, "THE %s IS MENDED", PART_NAMES[v]);
          say(b, "BACK ON ITS WHEEL");
          return false;
        }
        if (s == FLYWHEEL) {
          tr.mute ^= 1;
          say(tr.mute ? "THE MACHINE WINDS DOWN." : "IT'S ALIVE! IT'S ALIVE!", tr.mute ? "THE MACHINE IS OFF" : "THE MACHINE IS RUNNING");
          return true;
        }
        band_.preview(groove::DRUMS, uint8_t(1 << v));
        fired_[v] = 0;
        say(USES[v], val);
        return false;
      case KICK: {  // percussive maintenance: what is kicked comes out different
        shake_ = 10;
        band_.touchSound(Band::CRACK, 200);
        if (s >= WHEEL0 && s <= WHEEL3) {  // a wheel: its pegs fall where they fall
          tr.knob[v] = groove::wheel(int(rand_() % 13) + (v == 2 ? 3 : 1), int(rand_() % 16));
          changed();
          wheelText(v, val);
          snprintf(b, sizeof b, "THE %s WHEEL SPINS LOOSE!", PART_NAMES[v]);
          say(b, val);
          return true;
        }
        if (v >= 0) {  // a part: it sounds different now
          groove::setDrumVariant(tr.pattern, v, int(rand_() % uint32_t(groove::DRUM_VARIANTS[v])));
          band_.preview(groove::DRUMS, uint8_t(1 << v));
          fired_[v] = 0;
          snprintf(b, sizeof b, "CLANG! THE %s SOUNDS ODD", PART_NAMES[v]);
          say(b, "KICK IT AGAIN, OR LEAVE IT");
          return true;
        }
        for (int k = 0; k < groove::KNOBS; ++k) tr.knob[k] = groove::wheel(groove::wheelPegs(tr.knob[k]), int(rand_() % 16));
        changed();
        say("PERCUSSIVE MAINTENANCE!", "EVERY WHEEL KNOCKED ROUND");
        return true;
      }
      default: return false;
    }
  }

  // A part held down: it breaks (and fires when it likes, not when its wheel says) until USE
  // mends it. True if something broke.
  bool hold(int id, uint32_t ms) {
    now_ = ms;
    if (id < 0 || id >= SPOTS) return false;
    const Spot s = Spot(id);
    const int v = s >= WHEEL0 && s <= WHEEL3 ? s - WHEEL0 : (s <= TANKS ? int(s) : -1);
    if (v < 0) return false;
    band_.setBroken(uint8_t(band_.broken() | 1 << v));
    shake_ = 16;
    band_.touchSound(Band::CRACK, 60);
    char b[40];
    snprintf(b, sizeof b, "KRRRK! THE %s BREAKS", PART_NAMES[v]);
    say(b, "USE IT TO MEND IT");
    return true;
  }

  // The screen at column `ox`: the cellar, its wheels and what moves, the sentence line, the verbs
  // and the pockets.
  void draw(int ox, uint32_t frames, uint32_t ms) {
    using namespace look;
    now_ = ms;
    const groove::Track& tr = band_.sim.tracks[groove::DRUMS];
    const bool running = !tr.mute && !band_.closed(groove::DRUMS);
    // the cellar, its window onto the wheels
    for (int y = 0; y < lab_scene::H; ++y)
      for (int x = 0; x < lab_scene::W; ++x) {
        p_.put(B, ox + x, lab_scene::ROW + y, lab_scene::CELLS[y * lab_scene::W + x]);  // baked at POOL2
      }
    for (int y = 0; y < 12; ++y)
      for (int x = 0; x < 12; ++x) p_.put(B, ox + 9 + x, 9 + y, cell(uint16_t(tiles::SURFACE + y * 12 + x), 6));
    p_.fill(F, ox, 2, COLS, 26, 0);
    // the beat: which parts fired on this step
    const int step = int(band_.step() % 16);
    if (step != lastStep_) {
      lastStep_ = step;
      for (int v = 0; v < 4; ++v) {
        if (running && (tr.pattern[step] >> v & 1)) fired_[v] = 0;
        else if (fired_[v] < 99) ++fired_[v];
      }
    }
    drawWheels(running ? step : stillStep_, ox == 0);
    if (running) stillStep_ = step;
    if (ox != 0) leave();  // wiping in: the sprites come with the room
    else {
      if (running && frames % 3 == 0) p_.cycle(5);  // the belt runs, the flywheel turns
      machine(frames, running);
    }
    // the sentence line: what was just said, then what it is
    p_.fill(F, ox, MSG_ROW, COLS, 1, cell(' ', 0));
    const char* line = now_ - saidAt_ < SAY_MS || !value_[0] ? said_ : value_;
    textCentered(p_, F, ox, COLS, MSG_ROW, line, 0);
    // the verbs
    block(p_, F, ox + 1, PANEL_ROW, 15, 7, BAR_PAL);
    p_.fill(F, ox + 2, PANEL_ROW + 1, 13, 5, cell(' ', BAR_PAL));
    for (int i = 0; i < VERBS; ++i) {
      const int x = ox + 2 + (i % 3) * 5, y = PANEL_ROW + 2 + (i / 3) * 3;
      if (i == verb_) p_.fill(F, x - 1, y, 5, 1, cell(' ', 0));
      text(p_, F, x, y, VERB_NAMES[i], i == verb_ ? 0 : BAR_PAL, i != verb_);
    }
    // the pockets: three cartridges
    block(p_, F, ox + 16, PANEL_ROW, 13, 7, BAR_PAL);
    p_.fill(F, ox + 17, PANEL_ROW + 1, 11, 5, cell(' ', BAR_PAL));
    for (int i = 0; i < 3; ++i) {
      const int x = ox + 17 + i * 4;
      const bool in = tr.sound % 3 == i;
      mc::ppu::block(p_, F, x, PANEL_ROW + 1, 3, 3, tiles::icon(ITEM_ICON[i]), in ? 0 : BAR_PAL);
      textCentered(p_, F, x, 3, PANEL_ROW + 5, ITEMS[i], in ? 0 : BAR_PAL, !in);
    }
  }

  // A coil dragged to height y (screen): its charge, the kit's pitch or decay. True if it changed.
  bool slide(int id, int y, uint32_t ms) {
    now_ = ms;
    const int c = id - COIL_ID;
    if (c < 0 || c > 1) return false;
    int v = (COIL_TOP + COIL_SPAN - y) * 255 / COIL_SPAN;
    v = v < 0 ? 0 : (v > 255 ? 255 : v);
    uint8_t& s = band_.sim.tracks[groove::DRUMS].slide[c];
    char b[32], val[32];
    snprintf(b, sizeof b, "%s COIL: %d KV", c ? "RIGHT" : "LEFT", 10 + v * 90 / 255);
    if (c == 0) snprintf(val, sizeof val, "THE KIT'S PITCH %+d", (v - 128) * 12 / 128);
    else snprintf(val, sizeof val, "THE KIT'S DECAY %+d%%", (v - 128) * 100 / 128);
    say(b, val);
    if (s == v) return false;
    s = uint8_t(v);
    zapped_ = 4;
    return true;
  }

  // The screen's shake after a kick: the back layer's scroll, while it lasts (then 0).
  int shake() {
    if (!shake_) return 0;
    --shake_;
    return (shake_ % 2 ? 2 : -2) * (shake_ > 4 ? 2 : 1);
  }
  uint8_t verb() const { return verb_; }
  int scientistX() const { return sciX_; }

private:
  static constexpr const char* VERB_NAMES[VERBS] = {"LOOK", "PUSH", "PULL", "TURN", "USE", "KICK"};
  static constexpr const char* PART_NAMES[4] = {"HAMMER", "VENT", "COIL", "TANK"};
  static constexpr const char* VOICE_NAMES[4] = {"KICK", "SNARE", "HAT", "ZAP"};
  static constexpr const char* LOOKS[SPOTS] = {"A STEAM HAMMER. IT THUMPS.", "A VENT. IT HISSES.",       "TESLA COILS. THEY SIZZLE.",
                                               "TANKS OF GLOWING GOO.",      "",                         "",
                                               "",                           "",                         "THE FLYWHEEL. IT STARTS IT.",
                                               ""};
  static constexpr const char* USES[4] = {"THUMP!", "PSSSHHT!", "BZZZT!", "ZAP!"};
  static constexpr const char* ITEMS[3] = {"HOT", "ION", "GOO"};
  static constexpr const char* MOODS[3] = {"THE BOILER ROARS", "THE COILS CRACKLE", "SOMETHING BUBBLES"};
  static constexpr int ITEM_ICON[3] = {1, 5, 4};  // the arcade's, the modem's, the jet's
  // where the scientist stands to work each part (screen x of his left edge)
  static constexpr int16_t STAND[SPOTS] = {88, 136, 20, 44, 72, 136, 72, 136, 196, -1};

  void say(const char* said, const char* value) {
    snprintf(said_, sizeof said_, "%.28s", said);
    snprintf(value_, sizeof value_, "%.28s", value);
    saidAt_ = now_;
  }
  void wheelText(int v, char* b) const {
    const uint8_t w = band_.sim.tracks[groove::DRUMS].knob[v];
    snprintf(b, 40, "%s: %d PEGS, TURNED %d", VOICE_NAMES[v], groove::wheelPegs(w), groove::wheelTurn(w));
  }
  void changed() {
    groove::Track& tr = band_.sim.tracks[groove::DRUMS];
    groove::wheelsPattern(tr.knob, tr.pattern);
    drawnStep_ = -1;
  }
  void walkTo(Spot s) {
    sciTo_ = STAND[s] >= 0 ? STAND[s] : tapX_;
    hop_ = 6;
  }
  uint32_t rand_() { return seed_ = seed_ * 1664525u + 1013904223u, seed_ >> 8; }

 public:
  void touchedAt(int x) { tapX_ = x - 8 < 0 ? 0 : (x - 8 > 224 ? 224 : x - 8); }

 private:
  // The four peg wheels into the drawing surface (12 x 12 tiles, 96 x 96 pixels): each turns so
  // the step playing is at the top, under its pointer; a peg is lit, a hole dark.
  void drawWheels(int step, bool onScreen) {
    const groove::Track& tr = band_.sim.tracks[groove::DRUMS];
    uint32_t key = uint32_t(step);
    for (uint8_t k : tr.knob) key = key * 131u + k;
    if (int(key) == drawnStep_) return;
    drawnStep_ = int(key);
    for (int t = 0; t < 144; ++t) memset(chr_.tile(uint16_t(tiles::SURFACE + t)), 0, 16);
    auto set = [&](int x, int y, uint8_t v) {
      if (x < 0 || y < 0 || x >= 96 || y >= 96) return;
      plot(chr_.tile(uint16_t(tiles::SURFACE + (y / 8) * 12 + x / 8)), x & 7, y & 7, v);
    };
    const float turn = -(step / 16.0f) * 6.2831853f;
    for (int q = 0; q < 4; ++q) {
      const int cx = (q % 2) * 48 + 24, cy = (q / 2) * 48 + 25;
      for (int y = -21; y <= 21; ++y)
        for (int x = -21; x <= 21; ++x) {
          const int d = x * x + y * y;
          if (d <= 21 * 21) set(cx + x, cy + y, d >= 19 * 19 ? 2 : (d <= 5 * 5 ? 2 : (d <= 6 * 6 ? 1 : 0)));
        }
      const uint32_t mask = mc::seq::euclidMask(16, uint8_t(groove::wheelPegs(tr.knob[q])), uint8_t(groove::wheelTurn(tr.knob[q])));
      for (int s = 0; s < 16; ++s) {
        const float a = turn + (s / 16.0f) * 6.2831853f - 1.5707963f;
        const int px = int(std::lround(cx + 14 * std::cos(a))), py = int(std::lround(cy + 14 * std::sin(a)));
        const bool peg = mask >> s & 1;
        for (int y = -2; y <= 1; ++y)
          for (int x = -2; x <= 1; ++x)
            if (!((x == -2 || x == 1) && (y == -2 || y == 1))) set(px + x, py + y, peg ? 3 : 1);
        if (s % 4 == 0)
          for (int r = 7; r < 11; ++r) set(int(std::lround(cx + r * std::cos(a + 0.19635f))), int(std::lround(cy + r * std::sin(a + 0.19635f))), 2);
      }
      for (int k = 0; k < 3; ++k)  // the pointer above the wheel
        for (int x = -k; x <= k; ++x) set(cx + x, cy - 23 + k, 3);
    }
    if (onScreen) p_.markRect(9 * TILE, 9 * TILE, 96, 96);
  }

  Sprite& spr(int i) { return p_.sprite(uint8_t(SPRITE + i)); }

  // Everything that moves: the scientist walking over, the pointer, and the machine's parts as
  // their voices fire.
  void machine(uint32_t f, bool running) {
    // the scientist: walks two pixels a frame, hops when he gets there
    if (sciX_ != sciTo_) {
      sciX_ += sciX_ < sciTo_ ? (sciTo_ - sciX_ > 2 ? 2 : sciTo_ - sciX_) : (sciX_ - sciTo_ > 2 ? -2 : sciTo_ - sciX_);
      left_ = sciTo_ < sciX_;
    } else if (hop_) {
      --hop_;
    }
    const int bob = sciX_ != sciTo_ ? int(f / 4 % 2) : (hop_ > 2 ? -3 : 0);
    Sprite& a = spr(0);
    Sprite& b = spr(1);
    a.x = b.x = int16_t(sciX_), a.y = int16_t(162 + bob), b.y = int16_t(178 + bob);
    a.tile = tiles::SPR_SCI, b.tile = uint16_t(tiles::SPR_SCI + 32), a.pal = b.pal = 2;
    a.flags = b.flags = uint8_t(S_BIG | (left_ ? 0 : S_HFLIP));
    // the kick: the hammer slams down and rises after
    Sprite& pi = spr(2);
    const int k = fired_[0] > 3 ? 3 : fired_[0];
    pi.x = 92, pi.y = int16_t(28 - k * 3), pi.tile = tiles::SPR_PISTON, pi.pal = 4, pi.flags = S_BIG | S_BEHIND;
    // the snare: steam from the vent, drifting up for a few steps
    for (int i = 0; i < 2; ++i) {
      Sprite& s = spr(3 + i);
      const int age = int(fired_[1]) * 3 + int(f % 3) - i * 2;
      if (age >= 0 && age < 10) s.x = int16_t(140 - i * 6 + age), s.y = int16_t(12 - age * 2), s.tile = tiles::SPR_STEAM, s.pal = 5, s.flags = S_BIG;
      else s.flags = S_HIDDEN;
    }
    // the hat: sparks across the coils, this step only
    for (int i = 0; i < 9; ++i) {
      Sprite& s = spr(5 + i);
      if (fired_[2] == 0 || zapped_) {
        s.x = int16_t(28 + i * 21), s.y = int16_t(18 + int((i + f) % 3) * 3), s.tile = tiles::SPR_BOLT, s.pal = 0;
        s.flags = uint8_t(S_BIG | ((i + f) % 2 ? S_HFLIP : 0));
      } else {
        s.flags = S_HIDDEN;
      }
    }
    // the coils' charges: a crackling orb on each, where its slider is
    const groove::Track& dr = band_.sim.tracks[groove::DRUMS];
    for (int c = 0; c < 2; ++c) {
      Sprite& s = spr(17 + c);
      s.x = int16_t(c ? 212 : 12), s.y = int16_t(COIL_TOP + COIL_SPAN - dr.slide[c] * COIL_SPAN / 255 - 8);
      s.tile = tiles::SPR_ORB, s.pal = 0, s.flags = uint8_t(S_BIG | ((f / 3 + uint32_t(c)) % 2 ? S_HFLIP : 0));  // it crackles
    }
    if (zapped_) --zapped_;
    // the zap: the tanks flare
    using namespace look;
    p_.setColour(4, 0, fired_[3] == 0 ? m(3, CYAN) : (fired_[3] == 1 ? m(1, BLUE) : m(0, BLUE)));
    // bubbles rising in the tanks while it runs
    for (int i = 0; i < 3; ++i) {
      Sprite& s = spr(14 + i);
      if (running) s.x = int16_t(41 + i * 7), s.y = int16_t(176 - int((f * 2 + uint32_t(i) * 17) % 48)), s.tile = tiles::SPR_BUBBLE, s.pal = 6, s.flags = 0;
      else s.flags = S_HIDDEN;
    }
  }

  Ppu& p_;
  tiles::Chr& chr_;
  Band& band_;
  uint8_t verb_ = LOOK;
  char said_[32] = {}, value_[32] = {};
  uint32_t saidAt_ = 0, now_ = 0, seed_ = 0x5EED;
  int sciX_ = 200, sciTo_ = 200, tapX_ = 100, hop_ = 0;
  bool left_ = true;
  int lastStep_ = -1, stillStep_ = 0, drawnStep_ = -1, shake_ = 0, zapped_ = 0;
  uint8_t fired_[4] = {99, 99, 99, 99};
};

}  // namespace cellphone
