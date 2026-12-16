#pragma once
// The office: the main percussion, paper processed by four machines on a beige desk. Each machine
// has a tray of eight sheets (its eight steps: a sheet in a slot, the machine takes it as it
// comes round) and its own pace, so the four phase against each other and the bar:
//
//   the bin       the kick      the stapler   the closed hat
//   the stamp     the tom       the shredder  the snare
//
// The steps are a wall calendar: four weeks of eight days, a week a machine, a day a step. Tap a
// day to book the machine for it or cancel (the machine is heard trying it); - and + on a week's
// line make its machine slower or faster: its ratio to an eighth (x2 a sixteenth, x1 an eighth,
// 2:3 a dotted eighth, 1:2 a quarter, 1:3 a dotted quarter, 1:4 a half). PAPER and INK are the
// knobs (the machines' pitch and length), ROOM the track's sound (the CORNER office, the OPEN
// floor, the CELLAR), PRIORITIZE reshuffles everything at random. The groove it writes: the
// OFFICE track (groove/tracks.h), played by foley.h.
//
// The desk is drawn from text art into CHR-RAM when the office opens; a machine flashes and a
// sheet flies off it when it fires. Pure.
#include <cstdint>
#include <cstdio>
#include <cstring>

#include "../band.h"
#include "../face/art.h"
#include "look.h"

namespace cellphone {

using namespace mc::ppu;

class Office {
public:
  static constexpr int MACHINES = groove::OFFICE_MACHINES, STEPS = groove::OFFICE_STEPS;
  static constexpr int DESK_ROW = 2, ROWS_TOP = 13, ROW_H = 4, KNOB_ROW = 30, BUTTON_X = 18;
  static constexpr int STEP_ID = 0, SLOWER_ID = 32, FASTER_ID = 36, PAPER_ID = 40, INK_ID = 41, ROOM_ID = 42, PRIORITY_ID = 43;
  static constexpr uint8_t SPRITE = 40;  // 40..47: the flying sheets
  static constexpr int MACHINE_X[MACHINES] = {2, 9, 16, 23};  // the machines' columns on the desk

  Office(Ppu& p, tiles::Chr& chr, Band& band) : p_(p), chr_(chr), band_(band) {}

  // The screen opens: the machines' art into CHR-RAM (the pool the lab and the title use too).
  void enter() {
    const char* const* art[MACHINES] = {art::OFFICE_BIN, art::OFFICE_STAPLER, art::OFFICE_STAMP,
                                        art::OFFICE_SHREDDER};
    for (int m = 0; m < MACHINES; ++m) inkTiles(chr_.tile(uint16_t(tiles::POOL2 + m * 16)), art[m], 4, 4);
    for (int m = 0; m < MACHINES; ++m) fired_[m] = 99, fly_[m] = 99;
    seen_ = band_.hits(groove::OFFICE);
    lastStep_ = band_.step();
  }
  void leave() { p_.hideSprites(SPRITE, uint8_t(SPRITE + MACHINES)); }

  void palettes() {
    using namespace look;
    p_.setBgPalette(1, m(3, WOOD), BLACK, m(2, WOOD), m(1, WOOD));        // the wall, the desk
    p_.setBgPalette(2, m(3, WOOD), BLACK, m(1, GREY), m(2, GREY));        // the bin: tin
    p_.setBgPalette(3, m(3, WOOD), BLACK, m(1, RED), m(2, ROSE));         // the stapler
    p_.setBgPalette(4, m(3, WOOD), BLACK, m(1, WOOD), m(2, AMBER));       // the stamp
    p_.setBgPalette(5, m(3, WOOD), BLACK, m(0, GREY), WHITE);             // the shredder
    p_.setBgPalette(6, m(2, WOOD), BLACK, m(1, ORANGE), WHITE);           // trays and knobs: tray, ink, sheet
  }

  // What is at (x, y), or -1.
  int hit(int x, int y) const {
    const int cx = x / TILE, cy = y / TILE;
    if (cy >= ROWS_TOP && cy < ROWS_TOP + MACHINES * ROW_H) {
      const int m = (cy - ROWS_TOP) / ROW_H, in = (cy - ROWS_TOP) % ROW_H;
      if (in == 0) {  // the week's line: its machine's pace
        if (cx >= 19 && cx <= 22) return SLOWER_ID + m;
        if (cx >= 26) return FASTER_ID + m;
        return -1;
      }
      if (in > 2) return -1;
      for (int i = 0; i < STEPS; ++i)
        if (cx >= slotX(i) - 1 && cx < slotX(i) + 2) return STEP_ID + m * STEPS + i;
      return -1;
    }
    if (cy >= KNOB_ROW && cy < KNOB_ROW + 6) {
      if (cx >= BUTTON_X) return cy < KNOB_ROW + 3 ? ROOM_ID : PRIORITY_ID;
      return cy < KNOB_ROW + 3 ? PAPER_ID : INK_ID;
    }
    return -1;
  }

  // A touch on `id` going down (or dragged, for the knobs). True if the groove changed.
  bool touch(int id, int x, bool first) {
    groove::Track& tr = band_.sim.tracks[groove::OFFICE];
    if (id == PAPER_ID || id == INK_ID) {
      int v = (x - 2 * TILE) * 255 / (14 * TILE);
      v = v < 0 ? 0 : (v > 255 ? 255 : v);
      uint8_t& k = tr.knob[id == PAPER_ID ? 0 : 1];
      if (k == v) return false;
      k = uint8_t(v);
      return true;
    }
    if (!first) return false;
    if (id >= STEP_ID && id < STEP_ID + MACHINES * STEPS) {
      const int m = id / STEPS, i = id % STEPS;
      tr.pattern[i] ^= uint8_t(1 << m);
      if (tr.pattern[i] >> m & 1) band_.preview(groove::OFFICE, uint8_t(m));
      return true;
    }
    if (id >= SLOWER_ID && id < SLOWER_ID + MACHINES) {
      uint8_t& pace = tr.pattern[8 + id - SLOWER_ID];
      if (pace + 1 >= groove::OFFICE_PACE_COUNT) return false;
      ++pace;
      return true;
    }
    if (id >= FASTER_ID && id < FASTER_ID + MACHINES) {
      uint8_t& pace = tr.pattern[8 + id - FASTER_ID];
      if (pace == 0) return false;
      --pace;
      return true;
    }
    if (id == ROOM_ID) {
      tr.sound = uint8_t((tr.sound + 1) % 3);
      band_.preview(groove::OFFICE, 0);
      return true;
    }
    if (id == PRIORITY_ID) {  // everything reshuffled: the bookings, the paces, the knobs, the room
      seed_ = seed_ * 1664525u + 1013904223u + band_.step();
      static const uint8_t DENSITY[MACHINES] = {3, 5, 2, 3};  // of 8: the bin, the stapler, the stamp, the shredder
      for (int i = 0; i < STEPS; ++i) tr.pattern[i] = 0;
      for (int m = 0; m < MACHINES; ++m) {
        for (int i = 0; i < STEPS; ++i)
          if (next() % 8 < DENSITY[m]) tr.pattern[i] |= uint8_t(1 << m);
        if (m == 0) tr.pattern[0] |= 1;  // the week starts with the bin
        tr.pattern[8 + m] = uint8_t(next() % 3 == 0 ? next() % groove::OFFICE_PACE_COUNT : groove::OFFICE_PACE_DEFAULT);
      }
      tr.knob[0] = uint8_t(64 + next() % 128), tr.knob[1] = uint8_t(64 + next() % 128);
      tr.sound = uint8_t(next() % 3);
      band_.preview(groove::OFFICE, 0);
      return true;
    }
    return false;
  }

  void draw(int ox, uint32_t frames) {
    using namespace look;
    const groove::Track& tr = band_.sim.tracks[groove::OFFICE];
    const uint32_t step = band_.step();
    // which machines fired since the last frame (the step moved on and its sheet was there)
    if (step != lastStep_) {
      for (uint32_t s = lastStep_ + 1; s <= step && s - lastStep_ <= 4; ++s)
        for (int m = 0; m < MACHINES; ++m) {
          const int i = groove::officeStep(tr.pattern, m, s);
          if (i >= 0 && (tr.pattern[i] >> m & 1) && !band_.closed(groove::OFFICE) && !tr.mute) fired_[m] = 0, fly_[m] = 0;
        }
      lastStep_ = step;
    }
    // the wall and the desk, the machines on it
    p_.fill(B, ox, DESK_ROW, COLS, 9, cell(0, 1));
    for (int x = 0; x < COLS; x += 2) p_.put(B, ox + x, DESK_ROW + 1, cell(T::RULE, 1));  // a picture rail
    p_.fill(B, ox, DESK_ROW + 7, COLS, 1, cell(T::SOLID3, 1));
    p_.fill(B, ox, DESK_ROW + 8, COLS, 2, cell(T::SOLID2, 1));
    p_.fill(B, ox, DESK_ROW + 10, COLS, 25, cell(0, 1));  // beige under it all
    p_.fill(F, ox, DESK_ROW, COLS, 35, 0);
    for (int m = 0; m < MACHINES; ++m)
      for (int k = 0; k < 16; ++k)
        p_.put(F, ox + MACHINE_X[m] + k % 4, DESK_ROW + 3 + k / 4 - (fired_[m] < 2 ? 1 : 0), cell(uint16_t(T::POOL2 + m * 16 + k), uint8_t(2 + m)));
    for (int m = 0; m < MACHINES; ++m) {  // the one firing lights up
      const uint8_t pal = uint8_t(2 + m);
      p_.setColour(pal, 3, fired_[m] < 3 ? WHITE : BASE_LIGHT[m]);
      if (fired_[m] < 99) ++fired_[m];
    }
    // the calendar: a week a machine, a line with its name and pace, then its eight days
    static const char* const NAMES[MACHINES] = {"BIN", "STAPLER", "STAMP", "SHREDDER"};
    p_.fill(F, ox, ROWS_TOP - 1, COLS, 1, cell(T::SOLID2, 6));  // the calendar's red binding
    textCentered(p_, F, ox, COLS, ROWS_TOP - 1, "PAPERWORK", 6);
    for (int m = 0; m < MACHINES; ++m) {
      const int y = ROWS_TOP + m * ROW_H;
      char b[16];
      snprintf(b, sizeof b, "WK%d %s", m + 1, NAMES[m]);
      p_.fill(F, ox, y, COLS, 1, cell(' ', 1));
      text(p_, F, ox + 1, y, b, 1, true);
      const int at = groove::officeStep(tr.pattern, m, step - step % uint32_t(groove::officePace(tr.pattern, m)));
      for (int i = 0; i < STEPS; ++i) {
        const bool on = tr.pattern[i] >> m & 1, now = i == at;
        const int x = ox + slotX(i);
        for (int q = 0; q < 4; ++q) p_.put(F, x + (q & 1), y + 1 + (q >> 1), cell(uint16_t((on ? T::SHEET : T::TRAY) + q), 6));  // a day booked, or free
        p_.put(F, x - 1, y + 1, now ? cell(T::ARROW_R, 6) : cell(0, 0));  // today, for this machine
        p_.put(F, x - 1, y + 2, cell(0, 0));
      }
      p_.fill(F, ox, y + 3, COLS, 1, 0);
      static const char* const PACE[groove::OFFICE_PACE_COUNT] = {"x2", "x1", "2:3", "1:2", "1:3", "1:4"};
      const uint8_t pi = tr.pattern[8 + m] < groove::OFFICE_PACE_COUNT ? tr.pattern[8 + m] : groove::OFFICE_PACE_DEFAULT;
      text(p_, F, ox + 20, y, "[-]", 1, true);
      textCentered(p_, F, ox + 23, 3, y, PACE[pi], 1, true);
      text(p_, F, ox + 26, y, "[+]", 1, true);
    }
    // the knobs and the room
    knob(ox, KNOB_ROW, "PAPER", tr.knob[0]);
    knob(ox, KNOB_ROW + 3, "INK", tr.knob[1]);
    static const char* const ROOMS[3] = {"CORNER", "OPEN PLAN", "CELLAR"};  // the room
    button(ox, KNOB_ROW, ROOMS[tr.sound % 3]);
    button(ox, KNOB_ROW + 3, "PRIORITIZE");
    // sheets flying off the machines that fired
    for (int m = 0; m < MACHINES; ++m) {
      Sprite& s = p_.sprite(uint8_t(SPRITE + m));
      if (ox != 0 || fly_[m] > 14) {
        s.flags = S_HIDDEN;
        continue;
      }
      const int f = fly_[m]++;
      s.x = int16_t((MACHINE_X[m] + 1) * TILE + (m % 2 ? f * 2 : -f * 2)), s.y = int16_t((DESK_ROW + 3) * TILE - f * 3 + f * f / 6);
      s.tile = T::SPR_PAPER, s.pal = 3, s.flags = uint8_t(S_BIG | ((frames / 3) % 2 ? S_HFLIP : 0));
    }
  }

private:
  static constexpr uint8_t BASE_LIGHT[MACHINES] = {look::m(2, look::GREY), look::m(2, look::ROSE), look::m(2, look::AMBER), look::WHITE};
  static int slotX(int i) { return 2 + i * 3 + 1; }  // a day: two cells, the marker before it

  uint32_t next() { return seed_ = seed_ * 1103515245u + 12345u, seed_ >> 16; }

  void button(int ox, int y, const char* label) {
    using namespace look;
    block(p_, F, ox + BUTTON_X, y, COLS - BUTTON_X, 3, 6);
    p_.fill(F, ox + BUTTON_X + 1, y + 1, COLS - BUTTON_X - 2, 1, cell(' ', 6));
    textCentered(p_, F, ox + BUTTON_X + 1, COLS - BUTTON_X - 2, y + 1, label, 6, true);
  }

  void knob(int ox, int y, const char* name, uint8_t v) {
    using namespace look;
    text(p_, F, ox + 1, y, name, 1, true);
    p_.fill(F, ox + 2, y + 1, 14, 1, cell(T::RULE, 6));
    p_.put(F, ox + 2 + v * 13 / 255, y + 1, cell(T::SOLID3, 6));
  }

  Ppu& p_;
  tiles::Chr& chr_;
  Band& band_;
  uint32_t lastStep_ = 0, seed_ = 0x0FF1CE;
  uint8_t seen_ = 0, fired_[MACHINES] = {99, 99, 99, 99}, fly_[MACHINES] = {99, 99, 99, 99};
};

}  // namespace cellphone
