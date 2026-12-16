#pragma once
// The jets: a vertical shooter, and the arpeggios are its squadron. Sixteen aliens fly in
// formation, two rows of eight: each is a step of the ARPS track. Shoot one down and its place
// becomes a star, a step on (an arp note); shoot a star and the alien comes back (the step off).
// Now and then an alien dives at the plane; if it rams it, a star goes out.
//
// The plane is the stick: it follows the finger over the sky and fires once a sixteenth while the
// finger is down. Its altitude is the note: a shot fired low writes the chord's root, higher up
// each rung of the chord's ladder above it (eight rungs, marked at the sky's right edge), so a
// line is written by flying up and down while firing, and it follows every chord. Left to right
// it is how the gaps are filled (groove::ArpMotion): PLAIN, BOUNCE (octaves), ECHO. Three planes in the hangar, each a sound
// and its own two macros under the sky (Band::planeMacros): PROP (THROTTLE revs the engine, FLAPS
// darken), JET (THROTTLE spools each note up, FLAPS whistle), ROCKET (THROTTLE burns, FLAPS
// swoop). The stars blink as their steps play. Pure.
#include <cstdint>
#include <cstdio>
#include <cstring>

#include "../band.h"
#include "look.h"

namespace cellphone {

using namespace mc::ppu;

class Jets {
public:
  static constexpr int SLOTS = 16, SHOTS = 4, STARS = 14;
  static constexpr int HEAD_ROW = 2, SKY_ROW = 4, SKY_END = 32, KNOB_ROW = 32;
  static constexpr int PLANE_MIN_Y = 140, PLANE_MAX_Y = 236, PLANE_MAX_X = 216;
  static constexpr int RUNGS = 8, RUNG_H = (PLANE_MAX_Y - PLANE_MIN_Y) / RUNGS;
  static constexpr int SKY_ID = 0, THROTTLE_ID = 1, FLAPS_ID = 2, HANGAR_ID = 3;
  static constexpr uint8_t SPRITE = 40;  // 40..55 the aliens, 56..59 shots, 60 the plane, 61 a blast

  Jets(Ppu& p, tiles::Chr& chr, Band& band) : p_(p), chr_(chr), band_(band) {}

  void enter() {
    tiles::inkPlayfield(chr_);  // the phone's panels borrow these tiles
    const groove::Track& tr = band_.sim.tracks[groove::ARPS];
    px_ = float(tr.knob[2]) * PLANE_MAX_X / 255.0f;
    py_ = float(PLANE_MAX_Y - RUNG_H * 2);
    tx_ = px_, ty_ = py_;
    for (Shot& s : shots_) s.on = false;
    diver_ = -1, diveAt_ = 0, hurt_ = 0, boom_ = 99;
    lastStep_ = band_.step();
    firing_ = false;
  }
  void leave() { p_.hideSprites(SPRITE, uint8_t(SPRITE + 22)); }

  void palettes() {
    using namespace look;
    p_.setBgPalette(1, BLACK, m(0, INDIGO), m(1, BLUE), WHITE);    // the sky and its stars
    p_.setBgPalette(2, m(2, AMBER), BLACK, m(1, ORANGE), WHITE);   // the scoreboard
    p_.setBgPalette(5, m(2, GREY), BLACK, m(1, GREY), WHITE);      // the hangar
    p_.setBgPalette(6, BLACK, m(0, GREY), m(2, AMBER), WHITE);     // the macros
    p_.setSpritePalette(1, 0, m(0, LIME), m(2, LIME), m(3, LIME));     // the aliens, front row (outlined: the sky is black)
    p_.setSpritePalette(2, 0, m(0, MAGENTA), m(2, MAGENTA), m(3, ROSE));  // the aliens, back row
    p_.setSpritePalette(3, 0, BLACK, m(2, AMBER), WHITE);          // a star playing, a shot
    p_.setSpritePalette(4, 0, m(1, GREY), m(1, CYAN), m(2, AMBER));  // the plane
    p_.setSpritePalette(5, 0, BLACK, m(0, AMBER), m(1, AMBER));    // a star resting
  }

  int hit(int x, int y) const {
    const int cy = y / TILE, cx = x / TILE;
    if (cy >= SKY_ROW && cy < SKY_END) return SKY_ID;
    if (cy >= KNOB_ROW && cy < KNOB_ROW + 4) return cx >= 19 ? HANGAR_ID : (cy < KNOB_ROW + 2 ? THROTTLE_ID : FLAPS_ID);
    return -1;
  }

  // A touch on `id` at (x, y): going down (`first`) or dragged. True if the groove changed.
  bool touch(int id, int x, int y, bool first) {
    groove::Track& tr = band_.sim.tracks[groove::ARPS];
    if (id == SKY_ID) {  // the stick: the plane flies there and fires
      tx_ = float(x - 8), ty_ = float(y - 16);  // just over the finger
      firing_ = true;
      if (first) fire();
      return false;
    }
    if (id == THROTTLE_ID || id == FLAPS_ID) {
      int v = (x - 2 * TILE) * 255 / (15 * TILE);
      v = v < 0 ? 0 : (v > 255 ? 255 : v);
      uint8_t& k = tr.knob[id == THROTTLE_ID ? 0 : 1];
      if (k == v) return false;
      k = uint8_t(v);
      return true;
    }
    if (id == HANGAR_ID && first) {
      tr.sound = uint8_t((tr.sound + 1) % 3);
      return true;
    }
    return false;
  }
  void lift() { firing_ = false; }

  // Once a frame: the plane, the shots, the dive. True if the groove changed.
  bool frame(uint32_t ms) {
    groove::Track& tr = band_.sim.tracks[groove::ARPS];
    bool changed = false;
    // the plane eases toward the finger, kept low in the sky
    tx_ = tx_ < 0 ? 0 : (tx_ > PLANE_MAX_X ? PLANE_MAX_X : tx_);
    ty_ = ty_ < PLANE_MIN_Y ? PLANE_MIN_Y : (ty_ > PLANE_MAX_Y ? PLANE_MAX_Y : ty_);
    px_ += (tx_ - px_) * 0.35f, py_ += (ty_ - py_) * 0.35f;
    const uint8_t shape = uint8_t(px_ * 255.0f / PLANE_MAX_X + 0.5f);
    if (tr.knob[2] != shape) tr.knob[2] = shape, changed = true;
    // a shot a sixteenth while the finger is down
    const uint32_t s = band_.step();
    if (s != lastStep_) {
      lastStep_ = s;
      if (firing_) fire();
    }
    for (Shot& sh : shots_) {
      if (!sh.on) continue;
      sh.y -= 9;
      if (sh.y < SKY_ROW * TILE) {
        sh.on = false;
        continue;
      }
      for (int i = 0; i < SLOTS; ++i) {
        int sx, sy;
        slotAt(i, sx, sy);
        if (sh.x + 4 >= sx && sh.x + 4 < sx + 16 && sh.y >= sy && sh.y < sy + 16) {
          sh.on = false;
          uint8_t& v = tr.pattern[i];
          v = v ? 0 : uint8_t(1 + sh.rung);  // an alien down: a star, the shot's note; a star shot: the alien back
          if (v) band_.preview(groove::ARPS, 1), score_ += 100;
          if (i == diver_) diver_ = -1;
          boom_ = 0, boomX_ = sx, boomY_ = sy;
          changed = true;
          break;
        }
      }
    }
    // now and then an alien dives at the plane
    if (diver_ < 0 && ms - diveAt_ > 5000) {
      const int start = int(look::hash(int(ms / 100), 5) % SLOTS);
      for (int k = 0; k < SLOTS; ++k) {
        const int i = (start + k) % SLOTS;
        if (!tr.pattern[i]) {
          diver_ = i, diveT_ = 0, diveAt_ = ms;
          break;
        }
      }
      if (diver_ < 0) diveAt_ = ms;
    }
    if (diver_ >= 0) {
      ++diveT_;
      int dx, dy;
      slotAt(diver_, dx, dy);
      if (hurt_ == 0 && dx + 8 > int(px_) && dx + 8 < int(px_) + 16 && dy + 8 > int(py_) && dy + 8 < int(py_) + 16) {
        hurt_ = 45, boom_ = 0, boomX_ = int(px_), boomY_ = int(py_);  // rammed: a star goes out
        for (int k = 0; k < SLOTS; ++k) {
          uint8_t& v = tr.pattern[(diver_ + k * 5) % SLOTS];
          if (v) {
            v = 0, changed = true;
            break;
          }
        }
        diver_ = -1, diveAt_ = ms;
      } else if (dy > SKY_END * TILE) {
        diver_ = -1, diveAt_ = ms;
      }
    }
    if (hurt_) --hurt_;
    return changed;
  }

  void draw(int ox, uint32_t frames) {
    using namespace look;
    const groove::Track& tr = band_.sim.tracks[groove::ARPS];
    // the sky: a few stars drifting down (only their cells change)
    for (int i = 0; i < STARS; ++i) {
      const int x = int(look::hash(i, 3) % COLS), speed = 3 + i % 4;
      const int y0 = SKY_ROW + int((look::hash(i, 9) % (SKY_END - SKY_ROW) + frames / uint32_t(speed)) % (SKY_END - SKY_ROW));
      const int yPrev = SKY_ROW + int((look::hash(i, 9) % (SKY_END - SKY_ROW) + (frames - 1) / uint32_t(speed)) % (SKY_END - SKY_ROW));
      if (yPrev != y0) p_.put(B, ox + x, yPrev, cell(0, 1));
      p_.put(B, ox + x, y0, cell(T::STARS, 1));
    }
    if (frames < 2 || ox != 0) {
      p_.fill(B, ox, SKY_ROW, COLS, SKY_END - SKY_ROW, cell(0, 1));
    }
    p_.fill(F, ox, SKY_ROW, COLS, SKY_END - SKY_ROW, 0);
    // the scoreboard: the plane, the score, the arp the stick makes
    block(p_, F, ox + 1, HEAD_ROW, 28, 2, 2);
    char b[32];
    static const char* const MOTIONS[3] = {"PLAIN", "BOUNCE", "ECHO"};
    const groove::Settings& st = band_.sim.settings;
    uint8_t ns[4];
    const int n = groove::chordNotes(st, st.loop.bar[(band_.step() / 16) % groove::LOOP_BARS], 4, ns);
    snprintf(b, sizeof b, "%05u NOTE %-2s %s", unsigned(score_ % 100000), groove::KEY_NAMES[groove::arpNote(ns, n, rung()) % 12],
             MOTIONS[groove::arpMotion(tr)]);
    p_.fill(F, ox + 2, HEAD_ROW, 26, 1, cell(' ', 2));
    text(p_, F, ox + 2, HEAD_ROW, b, 2, true);
    // the ladder: a mark a rung, the plane's lit
    for (int r = 0; r < RUNGS; ++r) {
      const int row = (PLANE_MAX_Y - r * RUNG_H + 8) / TILE;
      p_.put(F, ox + 29, row, cell(uint16_t(r == rung() ? '<' : '-'), r == rung() ? 2 : 6));
    }
    // the macros and the hangar
    p_.fill(F, ox, KNOB_ROW, 19, 4, cell(' ', 6));
    knob(ox, KNOB_ROW, "THROTTLE", tr.knob[0]);
    knob(ox, KNOB_ROW + 2, "FLAPS", tr.knob[1]);
    static const char* const PLANES[3] = {"PROP", "JET", "ROCKET"};
    block(p_, F, ox + 20, KNOB_ROW, 9, 4, 5);
    p_.fill(F, ox + 21, KNOB_ROW + 1, 7, 2, cell(' ', 5));
    textCentered(p_, F, ox + 21, 7, KNOB_ROW + 1, "HANGAR", 5, true);
    textCentered(p_, F, ox + 21, 7, KNOB_ROW + 2, PLANES[tr.sound % 3], 5, true);
    // the squadron
    const bool show = ox == 0;
    const uint32_t step = band_.step();
    for (int i = 0; i < SLOTS; ++i) {
      Sprite& s = p_.sprite(uint8_t(SPRITE + i));
      if (!show) {
        s.flags = S_HIDDEN;
        continue;
      }
      int x, y;
      slotAt(i, x, y);
      if (tr.pattern[i]) {  // a star: bright as its step plays
        s.x = int16_t(x + 4), s.y = int16_t(y + 4), s.tile = T::SPR_STAR, s.flags = 0;
        s.pal = step % 16 == uint32_t(i) ? 3 : 5;
      } else {
        s.x = int16_t(x), s.y = int16_t(y), s.tile = (frames / 8 + uint32_t(i)) % 2 ? T::SPR_ALIEN2 : T::SPR_ALIEN, s.flags = S_BIG;
        s.pal = i < 8 ? 2 : 1;
      }
    }
    for (int k = 0; k < SHOTS; ++k) {
      Sprite& s = p_.sprite(uint8_t(SPRITE + SLOTS + k));
      const Shot& sh = shots_[k];
      s.flags = show && sh.on ? 0 : S_HIDDEN;
      s.x = int16_t(sh.x), s.y = int16_t(sh.y), s.tile = T::SPR_SHOT, s.pal = 3;
    }
    Sprite& plane = p_.sprite(uint8_t(SPRITE + SLOTS + SHOTS));
    plane.x = int16_t(px_), plane.y = int16_t(py_), plane.tile = uint16_t(T::SPR_PLANE + (tr.sound % 3) * 2), plane.pal = 4;
    plane.flags = show && !(hurt_ && (hurt_ / 3) % 2) ? S_BIG : S_HIDDEN;
    Sprite& blast = p_.sprite(uint8_t(SPRITE + SLOTS + SHOTS + 1));
    blast.x = int16_t(boomX_), blast.y = int16_t(boomY_), blast.tile = T::SPR_PUFF, blast.pal = 3;
    blast.flags = show && boom_ < 10 ? S_BIG : S_HIDDEN;
    if (boom_ < 99) ++boom_;
  }

  uint32_t score() const { return score_; }
  // The rung the plane's altitude is on: 0 low (the root) .. RUNGS - 1.
  int rung() const {
    const int r = (PLANE_MAX_Y - int(py_) + RUNG_H / 2) / RUNG_H;
    return r < 0 ? 0 : (r >= RUNGS ? RUNGS - 1 : r);
  }
  int planeX() const { return int(px_); }
  int planeY() const { return int(py_); }
  // Where slot i's alien (or star) is now, its top left (the formation sways; the diver dives).
  void slotAt(int i, int& x, int& y) const {
    const int sway = int(lastStep_ % 32) < 16 ? int(lastStep_ % 16) - 8 : 8 - int(lastStep_ % 16);
    x = 8 + (i % 8) * 27 + sway, y = SKY_ROW * TILE + 8 + (i / 8) * 22;
    if (i == diver_) {
      const int t = diveT_;
      y += t * 4;
      x += (int(px_) - x) * (t > 30 ? 30 : t) / 40;
    }
  }

private:
  struct Shot {
    bool on = false;
    int x = 0, y = 0, rung = 0;
  };

  void fire() {
    for (Shot& s : shots_)
      if (!s.on) {
        s.on = true, s.x = int(px_) + 4, s.y = int(py_) - 4, s.rung = rung();
        return;
      }
  }

  void knob(int ox, int y, const char* name, uint8_t v) {
    using namespace look;
    text(p_, F, ox + 1, y, name, 6);
    p_.fill(F, ox + 2, y + 1, 16, 1, cell(T::RULE, 6));
    p_.put(F, ox + 2 + v * 15 / 255, y + 1, cell(T::SOLID3, 6));
  }

  Ppu& p_;
  tiles::Chr& chr_;
  Band& band_;
  Shot shots_[SHOTS];
  float px_ = 100, py_ = 220, tx_ = 100, ty_ = 220;
  bool firing_ = false;
  int diver_ = -1, diveT_ = 0, hurt_ = 0, boom_ = 99, boomX_ = 0, boomY_ = 0;
  uint32_t lastStep_ = 0, diveAt_ = 0, score_ = 0;
};

}  // namespace cellphone
