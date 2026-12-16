#pragma once
// The dance: a dance-mat challenge on a disco floor, and the melody is what the dancer steps.
// Arrows rise up four lanes (left, down, up, right) to the targets on top, in time with the
// groove; tap a lane as its arrow meets the target. Each lane is a tone of the chord playing
// (left the lowest, right the highest), so a step caught is a note of the melody, kept in the
// MELODY track's loop at its step; a step missed takes that note out again.
//
// Skill is rewarded: the combo (steps caught in a row) makes the dancer's form, and the form the
// melody's sound (Band::setLush): from 4 in a row it shines (vibrato, longer notes), from 12 it
// doubles (unison), from 24 it echoes (a dotted-eighth echo, the pulse width moving). A miss
// starts over. The chart is gentle: half the beats to start, every beat from the first form, a
// few off-beat eighths from the second, never sixteenths; an arrow takes twelve sixteenths to
// rise, and a step counts half a sixteenth either side as PERFECT, more as GOOD. The other apps
// are the backing, and every step caught keeps the band awake. The knobs under the floor: LIGHTS
// (the melody's cutoff) and SMOKE (its decay). Arrows are big (32 x 32) and coloured by their
// beat: on the beat red, between blue. Pure.
#include <cstdint>
#include <cstdio>
#include <cstring>

#include "../band.h"
#include "look.h"

namespace cellphone {

using namespace mc::ppu;

class Dance {
public:
  static constexpr int LANES = 4, LOOK = 12, ARROWS = 6;
  static constexpr int TARGET_ROW = 6, TARGET_Y = TARGET_ROW * TILE + 16, PX_STEP = 16;  // an arrow rises 16 px a step
  static constexpr int HEAD_ROW = 2, FLOOR_ROW = 5, STAGE_END = 11, FLOOR_END = 32, KNOB_ROW = 32;
  static constexpr int LANE_ID = 0, LIGHTS_ID = 10, SMOKE_ID = 11;
  static constexpr uint8_t SPRITE = 40;  // 40..63: six arrows of four sprites
  static constexpr float PERFECT_STEPS = 0.5f, GOOD_STEPS = 1.25f, LATE_STEPS = 1.5f;
  enum Judge : uint8_t { NONE = 0, PERFECT, GOOD, MISS };

  Dance(Ppu& p, tiles::Chr& chr, Band& band) : p_(p), chr_(chr), band_(band) {}

  void enter(uint32_t ms) {
    tiles::inkPlayfield(chr_);  // the phone's panels borrow these tiles
    for (Arrow& a : arrows_) a.state = GONE;
    combo_ = 0, best_ = 0, score_ = 0, judge_ = NONE, judgeAge_ = 99;
    lastStep_ = band_.step(), stepAt_ = ms;
    spawned_ = lastStep_ + 4;  // a beat's grace before the first arrow
    band_.setLush(0);
  }
  void leave() { p_.hideSprites(SPRITE, 64); }

  void palettes() {
    using namespace look;
    p_.setBgPalette(1, BLACK, m(0, MAGENTA), m(0, CYAN), WHITE);      // the floor: cycled on the beat
    p_.setBgPalette(2, m(2, VIOLET), BLACK, m(2, AMBER), WHITE);      // the scoreboard
    p_.setBgPalette(3, BLACK, m(1, VIOLET), m(2, MAGENTA), WHITE);    // the form's pips, the rails
    p_.setBgPalette(4, BLACK, m(1, GREY), m(0, GREY), m(1, GREY));    // a target
    p_.setBgPalette(5, BLACK, WHITE, m(2, MAGENTA), WHITE);           // a target lit
    p_.setBgPalette(6, BLACK, m(0, GREY), m(2, MAGENTA), WHITE);      // judgements and knobs
    p_.setSpritePalette(1, 0, BLACK, m(1, RED), m(3, ROSE));          // on the beat
    p_.setSpritePalette(2, 0, BLACK, m(1, BLUE), m(3, CYAN));         // between
  }

  // What is at (x, y): a lane (the whole column of the stage and the floor), a knob, or -1.
  int hit(int x, int y) const {
    const int cy = y / TILE;
    if (cy >= FLOOR_ROW && cy < FLOOR_END) return LANE_ID + laneAt(x);
    if (cy >= KNOB_ROW && cy < KNOB_ROW + 4) return x < 15 * TILE ? LIGHTS_ID : SMOKE_ID;
    return -1;
  }
  static int laneCol(int l) { return 2 + l * 7; }                  // a lane's target, its left column
  static int laneX(int l) { return laneCol(l) * TILE + 16; }       // its centre
  static int laneAt(int x) {
    const int l = (x - 4) / (7 * TILE);
    return l < 0 ? 0 : (l >= LANES ? LANES - 1 : l);
  }

  // A touch on `id` (down, or dragged for the knobs), at `ms`. True if the groove changed.
  bool touch(int id, int x, bool first, uint32_t ms) {
    groove::Track& tr = band_.sim.tracks[groove::MELODY];
    if (id == LIGHTS_ID || id == SMOKE_ID) {
      const int from = id == LIGHTS_ID ? 2 * TILE : 17 * TILE;
      int v = (x - from) * 255 / (11 * TILE);
      v = v < 0 ? 0 : (v > 255 ? 255 : v);
      uint8_t& k = tr.knob[id == LIGHTS_ID ? 0 : 3];
      if (k == v) return false;
      k = uint8_t(v);
      return true;
    }
    if (!first || id < LANE_ID || id >= LANE_ID + LANES) return false;
    const int lane = id - LANE_ID;
    lit_[lane] = 0;
    const float pos = position(ms);
    int best = -1;
    float bestD = 0;
    for (int i = 0; i < ARROWS; ++i) {
      const Arrow& a = arrows_[i];
      if (a.state != COMING || a.lane != lane) continue;
      const float d = pos - float(a.step), ad = d < 0 ? -d : d;
      if (ad > LATE_STEPS) continue;
      if (best < 0 || ad < bestD) best = i, bestD = ad;
    }
    if (best < 0) return false;  // stepping off the beat: nothing lost, nothing won
    Arrow& a = arrows_[best];
    a.state = CAUGHT, a.age = 0;
    const bool perfect = bestD <= PERFECT_STEPS;
    judge_ = perfect ? PERFECT : GOOD, judgeAge_ = 0;
    ++combo_;
    best_ = combo_ > best_ ? combo_ : best_;
    score_ += uint32_t((perfect ? 100 : 50) * (1 + band_.lush()));
    band_.setLush(formOf(combo_));
    const uint8_t v = uint8_t(lane + 1);
    tr.pattern[a.step % 16] = v;
    if (pos >= float(a.step)) band_.preview(groove::MELODY, v);  // late: its step has begun
    caught_ = true;
    return true;
  }
  // True once after a step was caught (the shell keeps the band awake).
  bool caught() {
    const bool c = caught_;
    caught_ = false;
    return c;
  }

  // Once a frame: the clock read, arrows born and missed. True if the groove changed.
  bool frame(uint32_t ms) {
    const uint32_t s = band_.step();
    if (s != lastStep_) lastStep_ = s, stepAt_ = ms;
    bool changed = false;
    while (spawned_ < s + LOOK) {
      ++spawned_;
      const int lane = chart(spawned_);
      if (lane < 0) continue;
      for (Arrow& a : arrows_)
        if (a.state == GONE) {
          a.state = COMING, a.step = spawned_, a.lane = uint8_t(lane), a.age = 0;
          break;
        }
    }
    const float pos = position(ms);
    for (Arrow& a : arrows_) {
      if (a.state == COMING && pos - float(a.step) > LATE_STEPS) {  // gone past: missed
        a.state = MISSED, a.age = 0;
        judge_ = MISS, judgeAge_ = 0, combo_ = 0;
        band_.setLush(0);
        uint8_t& v = band_.sim.tracks[groove::MELODY].pattern[a.step % 16];
        if (v) v = 0, changed = true;
      }
      if ((a.state == CAUGHT || a.state == MISSED) && ++a.age > 8) a.state = GONE;
    }
    return changed;
  }

  void draw(int ox, uint32_t frames, uint32_t ms) {
    using namespace look;
    const groove::Track& tr = band_.sim.tracks[groove::MELODY];
    const uint32_t s = band_.step();
    const float pos = position(ms);
    // the floor's colours move on every beat (a palette effect: the tiles never change)
    static const uint8_t HUES[6] = {MAGENTA, CYAN, VIOLET, BLUE, ROSE, TEAL};
    const int beat = int(s / 4);
    const bool onBeat = pos - float(s - s % 4) < 0.5f;
    p_.setColour(1, 1, m(onBeat ? 1 : 0, HUES[beat % 6]));
    p_.setColour(1, 2, m(0, HUES[(beat + 3) % 6]));
    p_.setColour(4, 1, onBeat ? m(2, GREY) : m(1, GREY));  // the targets pulse with the beat
    for (int y = FLOOR_ROW; y < FLOOR_END; ++y)
      for (int x = 0; x < COLS; ++x) {
        const bool rail = x == 0 || x == 8 || x == 15 || x == 22 || x == 29;
        uint16_t c;
        if (y < STAGE_END) c = cell(0, 1);  // the stage: black, the targets on it
        else if (rail) c = cell(T::SOLID3, 3);
        else c = cell(((x + 1) / 4 + (y - STAGE_END) / 4) % 2 ? T::SOLID1 : T::SOLID2, 1);  // the dance floor, big squares
        p_.put(B, ox + x, y, c);
      }
    p_.fill(F, ox, FLOOR_ROW, COLS, FLOOR_END - FLOOR_ROW, 0);
    for (int l = 0; l < LANES; ++l) {  // the targets: big outlined arrows on the stage
      const uint8_t pal = lit_[l] < 5 ? 5 : 4;
      for (int j = 0; j < 4; ++j)
        for (int i = 0; i < 4; ++i) p_.put(F, ox + laneCol(l) + i, TARGET_ROW + j, targetCell(l, i, j, pal));
      if (lit_[l] < 99) ++lit_[l];
    }
    // the scoreboard
    block(p_, F, ox + 1, HEAD_ROW, 28, 3, 2);
    char b[32];
    snprintf(b, sizeof b, "%06u", unsigned(score_ % 1000000));
    text(p_, F, ox + 2, HEAD_ROW + 1, b, 2, true);
    static const char* const FORMS[Band::LUSH_MAX + 1] = {"PLAIN", "SHINE", "DOUBLE", "ECHO"};
    textCentered(p_, F, ox + 9, 12, HEAD_ROW + 1, FORMS[band_.lush()], 2, true);
    for (int i = 0; i < Band::LUSH_MAX; ++i) p_.put(F, ox + 23 + i * 2, HEAD_ROW + 1, cell(i < band_.lush() ? T::SOLID3 : T::SOLID1, 3));
    // the judgement and the combo, big, in the middle of the floor
    if (judgeAge_ < 30) {
      static const char* const SAY[4] = {"", "PERFECT!", "GOOD", "MISS"};
      textCentered(p_, F, ox, COLS, 20, SAY[judge_], 6);
      if (combo_ >= 2) {
        snprintf(b, sizeof b, "%u", unsigned(combo_ % 1000));
        const int n = int(strlen(b));
        for (int i = 0; i < n; ++i) big(p_, F, ox + 15 - n + i * 2, 22, b[i], 6);
        text(p_, F, ox + 15 + n, 23, "COMBO", 6);
      }
      ++judgeAge_;
    }
    // the knobs
    p_.fill(F, ox, KNOB_ROW, COLS, 4, cell(' ', 6));
    knob(ox + 1, "LIGHTS", tr.knob[0]);
    knob(ox + 16, "SMOKE", tr.knob[3]);
    // the arrows rising
    const bool show = ox == 0;
    for (int i = 0; i < ARROWS; ++i) {
      const Arrow& a = arrows_[i];
      const int y = TARGET_Y + int((float(a.step) - pos) * PX_STEP);
      const bool on = show && (a.state == COMING || (a.state == CAUGHT && a.age < 5)) && y < KNOB_ROW * TILE - 16;
      arrow(i, a.lane, laneX(a.lane), a.state == CAUGHT ? TARGET_Y - a.age * 4 : y, a.step % 4 == 0 ? 1 : 2, on);
    }
    (void)frames;
  }

  uint16_t combo() const { return combo_; }
  uint16_t best() const { return best_; }
  uint32_t score() const { return score_; }
  // The next arrow coming in `lane` (its step), or -1 (for the tests).
  int64_t nextIn(int lane) const {
    int64_t n = -1;
    for (const Arrow& a : arrows_)
      if (a.state == COMING && a.lane == lane && (n < 0 || a.step < n)) n = a.step;
    return n;
  }
  // The current position in steps (the step playing and how far into it), at `ms`.
  float position(uint32_t ms) const {
    const float stepMs = 15000.0f / float(band_.sim.settings.bpm ? band_.sim.settings.bpm : 100);
    float f = float(ms - stepAt_) / stepMs;
    f = f > 0.99f ? 0.99f : f;
    return float(lastStep_) + f;
  }

  static uint8_t formOf(uint16_t combo) { return combo >= 24 ? 3 : (combo >= 12 ? 2 : (combo >= 4 ? 1 : 0)); }

private:
  enum State : uint8_t { GONE = 0, COMING, CAUGHT, MISSED };
  struct Arrow {
    uint32_t step = 0;
    uint8_t lane = 0, state = GONE, age = 0;
  };

  // The chart at step `s`: a lane, or -1. Steps on the beat only to start with (the first and
  // third of a bar, some seconds and fourths), every beat from the first form, a few off-beat
  // eighths from the second; never sixteenths. The lanes walk, mostly by one, sometimes leaping.
  int chart(uint32_t s) {
    const uint32_t h = look::hash(int(s), 77);
    const uint8_t form = band_.lush();
    bool on = false;
    if (s % 8 == 0) on = true;
    else if (s % 4 == 0) on = form >= 1 || (h & 3) == 0;
    else if (s % 2 == 0) on = form >= 2 && (h & 3) == 0;
    if (!on) return -1;
    const int move = int((h >> 4) % 5);  // 0 1 2: down, stay, up; 3 4: a leap
    int l = lastLane_ + (move < 3 ? move - 1 : (move == 3 ? 2 : -2));
    l = l < 0 ? -l : (l >= LANES ? 2 * (LANES - 1) - l : l);
    lastLane_ = l < 0 ? 0 : (l >= LANES ? LANES - 1 : l);
    return lastLane_;
  }

  // Lane l's arrow, 32 x 32: its quarter (qx, qy) of the picture, with the flips that turn it.
  static void quarter(int lane, int qx, int qy, uint16_t& tile, uint8_t& flags) {
    const bool left = lane == 0 || lane == 3, hflip = lane == 3, vflip = lane == 1;
    const int sx = hflip ? 1 - qx : qx, sy = vflip ? 1 - qy : qy;
    tile = uint16_t((left ? tiles::BIG_ARROW_LEFT : tiles::BIG_ARROW_UP) + sy * 32 + sx * 2);
    flags = uint8_t(S_BIG | (hflip ? S_HFLIP : 0) | (vflip ? S_VFLIP : 0));
  }
  static uint16_t targetCell(int lane, int i, int j, uint8_t pal) {
    const bool left = lane == 0 || lane == 3, hflip = lane == 3, vflip = lane == 1;
    const int sx = hflip ? 3 - i : i, sy = vflip ? 3 - j : j;
    return cell(uint16_t((left ? tiles::BIG_ARROW_LEFT : tiles::BIG_ARROW_UP) + sy * 16 + sx), pal, uint16_t((hflip ? HFLIP : 0) | (vflip ? VFLIP : 0)));
  }

  void arrow(int slot, int lane, int cx, int cy, uint8_t pal, bool on) {
    for (int q = 0; q < 4; ++q) {
      Sprite& s = p_.sprite(uint8_t(SPRITE + slot * 4 + q));
      if (!on) {
        s.flags = S_HIDDEN;
        continue;
      }
      uint16_t tile;
      uint8_t flags;
      quarter(lane, q & 1, q >> 1, tile, flags);
      s.x = int16_t(cx - 16 + (q & 1) * 16), s.y = int16_t(cy - 16 + (q >> 1) * 16), s.tile = tile, s.flags = flags, s.pal = pal;
    }
  }

  void knob(int x, const char* name, uint8_t v) {
    using namespace look;
    text(p_, F, x, KNOB_ROW + 1, name, 6);
    p_.fill(F, x + 1, KNOB_ROW + 2, 11, 1, cell(T::RULE, 6));
    p_.put(F, x + 1 + v * 10 / 255, KNOB_ROW + 2, cell(T::SOLID3, 6));
  }

  Ppu& p_;
  tiles::Chr& chr_;
  Band& band_;
  Arrow arrows_[ARROWS];
  uint32_t lastStep_ = 0, stepAt_ = 0, spawned_ = 0, score_ = 0;
  uint16_t combo_ = 0, best_ = 0;
  uint8_t judge_ = NONE, judgeAge_ = 99, lit_[LANES] = {99, 99, 99, 99};
  int lastLane_ = 1;
  bool caught_ = false;
};

}  // namespace cellphone
