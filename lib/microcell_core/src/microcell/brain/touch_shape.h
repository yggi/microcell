#pragma once
// The values a finger on a touch surface sets (touch.h), as on a Kaoss Pad: across one of TOUCH_AXES,
// up another, each on the active track, the tracks the performance effects reach or all. They are laid
// over the gear's own values (touch_gear.h), which come back when they are taken off. Which tracks and
// which L6max channel are worked is settled when a finger comes down, so what is held stays where it was laid.
// The roll repeats the pattern's last 1/4, 1/8 or 1/16, none in the first quarter of the way.
// A MIDI port carries 3 bytes a ms and the clock and the notes go by it too: what is owed is sent in
// turn, each port's share at most half of that, so with eight tracks a value takes longer to reach all.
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

  TouchAxis axis(uint8_t k) const { return slots[k & 1].axis; }
  void setAxis(uint8_t k, TouchAxis a) {
    if (a == slots[k].axis) return;
    restore(k);
    slots[k].axis = a;
    slots[0].owed = slots[1].owed = 0xFF;
  }
  uint8_t reach(uint8_t k) const { return slots[k & 1].reach; }
  void setReach(uint8_t k, uint8_t v) {
    if (v == slots[k].reach) return;
    slots[k].reach = v;
    if (on || kept) settle(k);
  }

  // Which tracks and channel, from now on until the next touch.
  void settle() {
    chan = strip;
    settle(0), settle(1);
  }
  // Both values laid, 0 to 127; taken off, to spring back.
  void at(uint8_t x, uint8_t y) {
    if (!rig.track) return;
    if (!on || slots[0].value != x) slots[0].value = x, slots[0].owed = 0xFF;
    if (!on || slots[1].value != y) slots[1].value = y, slots[1].owed = 0xFF;
    on = true;
  }
  void off() { on = false; }
  // Off for now but to be laid again there (a motion's gap): what was settled stays.
  void keep(bool k) { kept = k; }
  // Everything back at once.
  void release() {
    on = kept = false;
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
    push();
  }
  // What is owed, as far as the ports have room.
  void push() {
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
  uint8_t channel() const { return on || kept ? chan : strip; }
  uint8_t channelUsed() const { return strip; }
  void setChannel(uint8_t i) { strip = i & 7; }

  // The tracks a way works, a bit each, and the channel: kept with a motion, given back with it.
  uint8_t reached(uint8_t k) const { return slots[k & 1].tracks; }
  uint8_t reachedChannel() const { return chan; }
  void giveReached(uint8_t x, uint8_t y, uint8_t onChannel) {
    slots[0].tracks = x, slots[1].tracks = y;
    chan = onChannel & 7;
    rollNow = 0xFF;
    kept = true;
  }
  // A step just recorded on `track` takes the values laid there along, where a step has a lock for them.
  template <typename Step>
  void lock(uint8_t track, Step& st) const {
    for (uint8_t k = 0; k < 2; ++k) {
      const Slot& s = slots[k];
      if (!((targets(k) >> track) & 1u)) continue;
      if (s.axis == TouchAxis::Cutoff) st.cutLock = s.value;
      if (s.axis == TouchAxis::Resonance) st.resLock = s.value;
      if (s.axis == TouchAxis::Reverb) st.fxLock = s.value;
    }
  }

  // What a screen shows: whether it is laid, where, and where each goes back to.
  bool active() const { return on; }
  uint8_t value(uint8_t slot) const { return slots[slot & 1].value; }
  uint8_t home(uint8_t slot) const {
    const TouchAxis a = slots[slot & 1].axis;
    return gear.own(a, first(slot & 1));
  }
  bool reaches(uint8_t slot) const {
    const TouchAxis a = slots[slot & 1].axis;
    if (!TouchGear::perTrack(a)) return a != TouchAxis::Off;
    const uint8_t m = on || kept ? slots[slot & 1].tracks : mask(slot & 1);
    for (uint8_t i = 0; i < 8; ++i) if (((m >> i) & 1u) && gear.reaches(a, i)) return true;
    return false;
  }

private:
  static constexpr uint8_t ROOM_MS = 3, ROOM_MAX = 60;  // in half bytes: 1.5 bytes a ms, 30 at once
  struct Slot {
    TouchAxis axis;
    uint8_t reach = 0, tracks = 0;  // which it is to work, and those settled
    uint8_t value = 0;
    uint8_t laid = 0, owed = 0;  // a bit each target: over its own value; to be sent
  };

  uint8_t mask(uint8_t k) const {
    if (!rig.track) return 0;
    const uint8_t r = slots[k].reach;
    return r == 0 ? static_cast<uint8_t>(1u << (rig.track(rig.ctx) & 7)) : r == 1 ? rig.fxTracks(rig.ctx) : 0xFF;
  }
  void settle(uint8_t k) {
    Slot& s = slots[k];
    const uint8_t now = mask(k);
    if (now != s.tracks && s.axis == TouchAxis::Roll) rollNow = 0xFF;  // said again, for the tracks there are now
    s.tracks = now;
    s.owed = 0xFF;
  }
  // The targets of an axis, a bit each: tracks, an L6max channel, or the one there is.
  uint8_t targets(uint8_t k) const {
    const TouchAxis a = slots[k].axis;
    if (!on || !isValue(a) || (k == 1 && a == slots[0].axis)) return 0;
    return TouchGear::perTrack(a) ? slots[k].tracks : TouchGear::perChannel(a) ? static_cast<uint8_t>(1u << chan) : 1;
  }
  // The target whose own value stands for them all: the active track where it is among them.
  uint8_t first(uint8_t k) const {
    const TouchAxis a = slots[k].axis;
    if (TouchGear::perChannel(a)) return on || kept ? chan : strip;
    if (!TouchGear::perTrack(a) || !rig.track) return 0;
    const uint8_t t = rig.track(rig.ctx) & 7, m = on || kept ? slots[k].tracks : mask(k);
    if (!m || ((m >> t) & 1u)) return t;
    uint8_t i = 0;
    while (!((m >> i) & 1u)) ++i;
    return i;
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
    if (s.axis == TouchAxis::Roll) roll(s.value, s.tracks);
    else gear.send(s.axis, i, s.value);
    return true;
  }
  static uint8_t port(uint8_t route) { return route == routes::SamAndExt ? static_cast<uint8_t>(routes::Sam) : route < routes::ALL ? route : 0; }
  // A roll begun again repeats from the step it begins on, so only when it changes.
  void roll(uint8_t v, uint8_t tracks) {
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

  Slot slots[2] = {{TouchAxis::Notes}, {TouchAxis::Cutoff}};
  bool on = false, kept = false;
  uint8_t chan = 0;                      // the channel worked, settled as a finger came down
  uint8_t strip = 0, channelSeen = 0;    // the L6max channel used last
  uint8_t rollNow = 0;
  uint8_t cursor = 0, gone = 0;
  uint8_t room[routes::ALL] = {};
  uint32_t lastMs = 0, gridSeen = 0;
  uint8_t stepSeen[8] = {};
};

}  // namespace brain
}  // namespace mc
