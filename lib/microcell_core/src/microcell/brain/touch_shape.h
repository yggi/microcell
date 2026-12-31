#pragma once
// Two values set by where one finger lies on a touch surface (fifth's Touch page, Shape), as on a Kaoss
// Pad: left and right one of TOUCH_AXES, up and down another, on the active track, the tracks the
// performance effects reach or all. They are laid over the gear's own values (touch_gear.h), which come
// back when the finger lifts, unless Hold keeps them until the next touch. Which tracks and which L6max
// channel a finger works is settled when it comes down, so what is held stays where it was laid.
// Motion loops what the finger drew over 1, 2 or 4 bars: a place a tick, on the clock's bars while it plays,
// at its tempo while it stands. Where the finger was off the surface the values are back, or with Hold
// stay where they were. It goes on until the next touch, which draws a new one, Motion off or a release.
// The roll repeats the pattern's last 1/4, 1/8 or 1/16, none in the first quarter of the way.
// A MIDI port carries 3 bytes a ms and the clock and the notes go by it too: what is owed is sent in
// turn, each port's share at most half of that, so with eight tracks a value takes longer to reach all.
// All of it runs in the brain's task, a millisecond apart.
#include <cstdint>
#include "touch_gear.h"
#include "touch_rows.h"
#include "tracks.h"

namespace mc {
namespace brain {

class TouchShape {
public:
  struct Rig {  // what it asks of the surface
    uint8_t (*track)(void*);       // the active track
    uint8_t (*fxTracks)(void*);    // the tracks the performance effects reach, a bit each
    uint8_t (*channel)(void*);     // the L6max channel the controller used last
    int (*under)(void*, TouchAxis, uint8_t track);  // what a performance effect holds there, -1 nothing
    void (*rollBack)(void*);       // the performance effects' own roll again, or none
    void* ctx;
  };

  TouchShape(Sequencer& s, TouchGear& g) : seq(s), gear(g) {}
  void wire(const Rig& r) { rig = r; }

  float get(uint16_t n) const {
    switch (n) {
      case N_TOUCH_MODE: return mode;
      case N_TOUCH_PAIR: return pair();
      case N_TOUCH_X: return static_cast<uint8_t>(slots[0].axis);
      case N_TOUCH_Y: return static_cast<uint8_t>(slots[1].axis);
      case N_TOUCH_REACH: return reach;
      case N_TOUCH_SHAPE_HOLD: return hold;
      case N_TOUCH_MOTION: return motion;
      case N_TOUCH_BARS: return bars;
    }
    return 0;
  }
  void set(uint16_t n, uint8_t v) {
    switch (n) {
      case N_TOUCH_MODE:
        mode = v;
        if (!mode) lift();
        break;
      case N_TOUCH_PAIR:
        if (v >= TOUCH_PAIR_COUNT || v == pair()) break;  // the last says that neither is a pair's
        axis(0, TOUCH_PAIRS[v].x);
        axis(1, TOUCH_PAIRS[v].y);
        break;
      case N_TOUCH_X: axis(0, static_cast<TouchAxis>(v)); break;
      case N_TOUCH_Y: axis(1, static_cast<TouchAxis>(v)); break;
      case N_TOUCH_REACH:
        if (v == reach) break;
        reach = v;
        if (on || drawn) settle();
        break;
      case N_TOUCH_SHAPE_HOLD:
        hold = v != 0;
        if (!hold && !down) on = false;  // a motion's next place lays it again
        break;
      case N_TOUCH_MOTION:
        if (motion == (v != 0)) break;
        motion = v != 0;
        wipe();
        if (!motion && !down && !hold) on = false;
        break;
      case N_TOUCH_BARS: {
        if (v > 2 || v == bars) break;
        const uint16_t was = ticks();
        bars = v;
        for (uint16_t i = was; i < ticks(); ++i) path[i] = path[i % was];  // a longer one: the same again
        break;
      }
    }
  }

  // The finger, 0 to 127 from the left and from the bottom: come down, or moved.
  void at(uint8_t x, uint8_t y) {
    if (!rig.track) return;
    const bool fresh = !down;
    down = on = true;
    if (fresh) settle(), wipe();
    if (fresh || slots[0].value != x) slots[0].value = x, slots[0].owed = 0xFF;
    if (fresh || slots[1].value != y) slots[1].value = y, slots[1].owed = 0xFF;
    if (motion) path[place(clock)] = {x, y}, drawn = true;
  }
  void lift() {
    if (!down) return;
    down = false;
    if (!hold) on = false;
  }
  // Everything back at once, held or not.
  void release() {
    down = on = false;
    wipe();
    restore(0);
    restore(1);
  }

  void task(uint32_t nowMs) {
    const uint32_t passed = nowMs - lastMs;
    lastMs = nowMs;
    if (rig.channel) {
      const uint8_t c = rig.channel(rig.ctx);
      if (c != channelSeen) channelSeen = strip = c;
    }
    for (auto& r : room) r = passed > ROOM_MAX ? ROOM_MAX : r + passed * ROOM_MS > ROOM_MAX ? ROOM_MAX : static_cast<uint8_t>(r + passed * ROOM_MS);
    turnClock(passed);
    if (!on && !slots[0].laid && !slots[1].laid) return;
    // a step's lock, and the track's own value after it, go over the finger's: said again once a step has
    // played (on the grid of 1/16, or where its swing puts it)
    const uint32_t t = seq.tickCount(), sixteenth = (t + 5) / 6u;
    const bool grid = sixteenth != gridSeen;
    gridSeen = sixteenth;
    for (uint8_t i = 0; i < 8; ++i) {
      const uint8_t step = seq.track(i).curStep;
      const bool played = grid || step != stepSeen[i];
      stepSeen[i] = step;
      if (!played || !seq.isPlaying()) continue;
      for (auto& s : slots) if (((s.laid >> i) & 1u) && locked(s.axis, i)) s.owed |= static_cast<uint8_t>(1u << i);
    }
    for (uint8_t k = 0; k < 16; ++k) {
      const uint8_t c = (cursor + k) & 15;
      if (!turn(c & 1, c >> 1)) {
        cursor = c;  // its port is full: it goes first next time
        return;
      }
    }
  }

  // Whether it lays a value over that track's now, and a count of the times it has let one go.
  bool covers(TouchAxis a, uint8_t track) const {
    for (const auto& s : slots) if (s.axis == a && ((s.laid >> track) & 1u)) return true;
    return false;
  }
  uint8_t letGo() const { return gone; }

  // The L6max channel its sends work: the one used last, on the controller or by its controls.
  uint8_t channel() const { return on || drawn ? chan : strip; }
  uint8_t channelUsed() const { return strip; }
  void setChannel(uint8_t i) { strip = i & 7; }

  // The motion as a set keeps it: a place a tick, OFF where no finger was; what it reaches.
  struct Point {
    uint8_t x = OFF, y = OFF;
  };
  static constexpr uint8_t OFF = 0xFF;
  static constexpr uint16_t BAR = 96, TICKS_MAX = 4 * BAR;
  bool looping() const { return drawn && !down; }
  uint16_t ticks() const { return static_cast<uint16_t>(BAR << bars); }
  const Point& point(uint16_t i) const { return path[i % TICKS_MAX]; }
  uint8_t reached() const { return tracks; }
  uint8_t reachedChannel() const { return chan; }
  // One given back, `n` places from its start (the length and the pair are controls, set before it).
  void give(const Point* p, uint16_t n, uint8_t onTracks, uint8_t onChannel) {
    release();
    motion = true;
    tracks = onTracks;
    chan = onChannel & 7;
    rollNow = 0xFF;
    for (uint16_t i = 0; i < n && i < ticks(); ++i) path[i] = p[i], drawn = drawn || p[i].x != OFF;
  }

  // What a screen shows: whether it is laid and by a finger, where, and where each goes back to.
  bool active() const { return on; }
  bool touched() const { return down; }
  uint8_t value(uint8_t slot) const { return slots[slot & 1].value; }
  uint8_t home(uint8_t slot) const {
    const TouchAxis a = slots[slot & 1].axis;
    return gear.own(a, first(a));
  }
  bool reaches(uint8_t slot) const {
    const TouchAxis a = slots[slot & 1].axis;
    if (!TouchGear::perTrack(a)) return a != TouchAxis::Off;
    const uint8_t m = on || drawn ? tracks : mask();
    for (uint8_t i = 0; i < 8; ++i) if (((m >> i) & 1u) && gear.reaches(a, i)) return true;
    return false;
  }

private:
  static constexpr uint8_t ROOM_MS = 3, ROOM_MAX = 60;  // in half bytes: 1.5 bytes a ms, 30 at once
  struct Slot {
    TouchAxis axis;
    uint8_t value = 0;
    uint8_t laid = 0, owed = 0;  // a bit each target: over its own value; to be sent
  };

  void wipe() {
    if (drawn) for (auto& p : path) p = Point{};
    drawn = false;
  }
  uint16_t place(uint32_t t) const { return static_cast<uint16_t>(t % ticks()); }
  // The ticks gone by: the clock's while it plays, else its own at the tempo. Each draws or plays a place.
  void turnClock(uint32_t passed) {
    const bool playing = seq.isPlaying();
    uint32_t to = clock;
    if (playing) {
      to = seq.tickCount();
      if (!wasPlaying || to < clock || to - clock > 24) clock = to ? to - 1 : to;  // begun again, or held up
      part = 0;
    } else {
      part += passed * seq.bpm() * 24u;
      if (part > 24u * 60000u) part = 60000u;  // held up
      for (; part >= 60000u; part -= 60000u) ++to;
    }
    wasPlaying = playing;
    for (; clock < to;) {
      ++clock;
      if (!drawn) continue;
      Point& p = path[place(clock)];
      if (down) p = {slots[0].value, slots[1].value};
      else play(p);
    }
  }
  void play(const Point& p) {
    if (p.x == OFF) {
      if (!hold) on = false;
      return;
    }
    if (!on || slots[0].value != p.x) slots[0].value = p.x, slots[0].owed = 0xFF;
    if (!on || slots[1].value != p.y) slots[1].value = p.y, slots[1].owed = 0xFF;
    on = true;
  }

  uint8_t pair() const {
    for (uint8_t i = 0; i < TOUCH_PAIR_COUNT; ++i)
      if (TOUCH_PAIRS[i].x == slots[0].axis && TOUCH_PAIRS[i].y == slots[1].axis) return i;
    return TOUCH_PAIR_COUNT;
  }
  uint8_t mask() const {
    if (!rig.track) return 0;
    return reach == 0 ? static_cast<uint8_t>(1u << (rig.track(rig.ctx) & 7)) : reach == 1 ? rig.fxTracks(rig.ctx) : 0xFF;
  }
  void settle() {
    const uint8_t before = tracks;
    tracks = mask();
    chan = strip;
    if (before != tracks) rollNow = 0xFF;  // said again, for the tracks there are now
    slots[0].owed = slots[1].owed = 0xFF;
  }
  // The targets of an axis, a bit each: tracks, an L6max channel, or the one there is.
  uint8_t targets(uint8_t k) const {
    const TouchAxis a = slots[k].axis;
    if (!on || a == TouchAxis::Off || (k == 1 && a == slots[0].axis)) return 0;
    return TouchGear::perTrack(a) ? tracks : TouchGear::perChannel(a) ? static_cast<uint8_t>(1u << chan) : 1;
  }
  // The target whose own value stands for them all: the active track where it is among them.
  uint8_t first(TouchAxis a) const {
    if (TouchGear::perChannel(a)) return on || drawn ? chan : strip;
    if (!TouchGear::perTrack(a) || !rig.track) return 0;
    const uint8_t t = rig.track(rig.ctx) & 7, m = on || drawn ? tracks : mask();
    if (!m || ((m >> t) & 1u)) return t;
    uint8_t i = 0;
    while (!((m >> i) & 1u)) ++i;
    return i;
  }
  void axis(uint8_t k, TouchAxis a) {
    if (a == slots[k].axis) return;
    restore(k);
    slots[k].axis = a;
    slots[0].owed = slots[1].owed = 0xFF;
  }
  void restore(uint8_t k) {
    for (uint8_t i = 0; i < 8; ++i) if ((slots[k].laid >> i) & 1u) back(k, i);
    slots[k].owed = 0;
  }
  void back(uint8_t k, uint8_t i) {
    Slot& s = slots[k];
    s.laid &= static_cast<uint8_t>(~(1u << i));
    ++gone;
    if (s.axis == TouchAxis::Roll) {
      rollNow = 0;
      seq.setRoll(0, 0);
      rig.rollBack(rig.ctx);
      return;
    }
    const int fx = TouchGear::perTrack(s.axis) ? rig.under(rig.ctx, s.axis, i) : -1;
    gear.send(s.axis, i, fx >= 0 ? static_cast<uint8_t>(fx) : gear.own(s.axis, i));
  }
  // One target's turn: sent, sent back or nothing to do; false when its port has no room yet.
  bool turn(uint8_t k, uint8_t i) {
    Slot& s = slots[k];
    const uint8_t bit = static_cast<uint8_t>(1u << i);
    const bool want = targets(k) & bit, going = !want && (s.laid & bit);
    if (!going && !(want && (s.owed & bit))) return true;
    if (gear.reaches(s.axis, i)) {
      uint8_t& r = room[port(gear.route(s.axis, i))];
      const uint8_t need = static_cast<uint8_t>(gear.bytes(s.axis, i) * 2);
      if (r < need) return false;
      r -= need;
    }
    if (going) {
      back(k, i);
      return true;
    }
    s.owed &= static_cast<uint8_t>(~bit);
    s.laid |= bit;
    if (s.axis == TouchAxis::Roll) roll(s.value);
    else gear.send(s.axis, i, s.value);
    return true;
  }
  static uint8_t port(uint8_t route) { return route == routes::SamAndExt ? static_cast<uint8_t>(routes::Sam) : route < routes::COUNT_WITH_CELLS ? route : 0; }
  // A roll begun again repeats from the step it begins on, so only when it changes.
  void roll(uint8_t v) {
    const uint8_t r = touchRoll(v);
    if (r == rollNow) return;
    rollNow = r;
    seq.setRoll(TOUCH_ROLL_STEPS[r], tracks);
  }
  bool locked(TouchAxis a, uint8_t i) const {
    if (a != TouchAxis::Cutoff && a != TouchAxis::Resonance && a != TouchAxis::Reverb) return false;
    const Track& t = seq.track(i);
    for (const auto& st : t.steps)
      if ((a == TouchAxis::Cutoff ? st.cutLock : a == TouchAxis::Resonance ? st.resLock : st.fxLock) != 0xFF) return true;
    return false;
  }

  Sequencer& seq;
  TouchGear& gear;
  Rig rig{};

  uint8_t mode = 0, reach = 0;
  bool hold = false, motion = false;
  uint8_t bars = 0;                      // 1, 2 or 4 of them
  Point path[TICKS_MAX];
  bool drawn = false;                    // a finger was on it
  bool wasPlaying = false;
  uint32_t clock = 0, part = 0;          // the tick now, and of the next while the clock stands, in 1/60000
  Slot slots[2] = {{TouchAxis::Cutoff}, {TouchAxis::Resonance}};
  bool down = false, on = false;
  uint8_t tracks = 0, chan = 0;          // what the finger works, settled as it came down
  uint8_t strip = 0, channelSeen = 0;    // the L6max channel used last
  uint8_t rollNow = 0;
  uint8_t cursor = 0, gone = 0;
  uint8_t room[routes::COUNT_WITH_CELLS] = {};
  uint32_t lastMs = 0, gridSeen = 0;
  uint8_t stepSeen[8] = {};
};

}  // namespace brain
}  // namespace mc
