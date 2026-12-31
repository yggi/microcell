#pragma once
// A touch surface: fingers on a field whose two ways each set something, chosen apart (TOUCH_AXES).
// The notes of the scale and the chords over them are ways like the values are: with either, up to six
// fingers play (touch_notes.h) and the one that moved last sets the other way's value; with neither, one
// finger sets both values (touch_shape.h). A value goes out ahead of the note it belongs to.
//   Hold    what the fingers leave stays, notes and values, until the next touch. Another way chosen
//           lets the values go; the notes play on, so what is held can be shaped by the next preset.
//   Motion  the path of the finger that moved last, a place per tick over one, two or four bars, round
//           and round once it lifts: notes too, on the track they were played on, so another track chosen
//           ends it. Presets and axes changed under it, it goes on through them.
//   Presets twelve setups (TOUCH_PRESET_FIELDS), recalled by the control touch.preset. Each starts as one
//           of TOUCH_DEFAULTS and can be written over; the device keeps them (touch_presets.h).
// All of it runs in the brain's task, a millisecond apart.
#include <cstdint>
#include <cstring>
#include "../scales.h"
#include "touch_notes.h"
#include "touch_rows.h"
#include "touch_shape.h"
#include "tracks.h"

namespace mc {
namespace brain {

class Touch {
public:
  static constexpr uint8_t FINGERS = 6, OFF = 0xFF;
  static constexpr uint16_t BAR = 96, TICKS_MAX = 4 * BAR;
  struct Point {
    uint8_t x = OFF, y = OFF;
  };
  using Active = uint8_t (*)(void*);  // the active track
  using Drums = bool (*)(void*);      // whether it plays drums

  Touch(Sequencer& s, mc::TransposeEngine& k, TouchNotes& n, TouchShape& v) : seq(s), keys(k), notes(n), values(v) {}
  void wire(Active a, Drums d, void* c) { active = a, drums = d, ctx = c; }

  float get(uint16_t n) const {
    if (n == N_TOUCH_RANGE) {
      const uint8_t fit = mc::keys::octavesFit(keys.scale);
      return range < fit ? range : fit;
    }
    return raw(n);
  }
  void set(uint16_t n, uint8_t v) {
    switch (n) {
      case N_TOUCH_PRESET: recall(static_cast<uint8_t>(v - 1)); break;
      case N_TOUCH_X: axis(0, static_cast<TouchAxis>(v)); break;
      case N_TOUCH_Y: axis(1, static_cast<TouchAxis>(v)); break;
      case N_TOUCH_REACH_X: values.setReach(0, v); break;
      case N_TOUCH_REACH_Y: values.setReach(1, v); break;
      case N_TOUCH_OCTAVE: octave = v; break;
      case N_TOUCH_RANGE: range = v; break;
      case N_TOUCH_CHORDS: chords = v; break;
      case N_TOUCH_BEAT: notes.setBeat(v); break;
      case N_TOUCH_HITS: notes.setHits(v); break;
      case N_TOUCH_LENGTH: notes.setLength(v); break;
      case N_TOUCH_HOLD:
        hold = v != 0;
        if (hold) break;
        dropLatched();
        if (!down) values.off();  // a motion's next place lays it again
        break;
      case N_TOUCH_MOTION:
        if (motion == (v != 0)) break;
        motion = v != 0;
        wipe();
        if (!motion && !down && !hold) values.off();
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

  // What lies where now.
  TouchMap map() const {
    return TouchMap(values.axis(0), values.axis(1), drums && drums(ctx), octave, static_cast<uint8_t>(get(N_TOUCH_RANGE)), chords, keys.rootNote, keys.scale);
  }

  // A finger (0-5), 0 to 127 from the left and from the bottom: come down, or moved.
  void finger(uint8_t id, uint8_t x, uint8_t y) {
    if (id >= FINGERS || !active) return;
    const uint8_t bit = static_cast<uint8_t>(1u << id);
    const TouchMap m = map();
    if (!m.plays() && (down & ~bit)) return;  // one finger sets both values
    if (!down) wipe(), values.settle();
    down |= bit;
    at[id] = {x, y};
    last = id;
    values.at(x, y);
    if (motion) path[place(clock)] = {x, y}, drawn = true, home = active(ctx);
    if (!m.plays()) return;
    values.push();
    if (!singing) dropLatched();  // a touch anew: what Hold kept goes
    singing |= bit;
    shown |= bit;
    sound(id, m, x, y);
  }
  void lift(uint8_t id) {
    if (id >= FINGERS || !((down >> id) & 1u)) return;
    const uint8_t bit = static_cast<uint8_t>(1u << id);
    down &= static_cast<uint8_t>(~bit);
    if (down) {
      if (last == id) {  // another finger's place is the value's again
        for (last = 0; !((down >> last) & 1u);) ++last;
        values.at(at[last].x, at[last].y);
      }
    } else if (drawn) {
      if (hold) play({at[id].x, at[id].y});  // the motion goes on from here
    } else if (!hold) {
      values.off();
    }
    if (!((singing >> id) & 1u)) return;
    singing &= static_cast<uint8_t>(~bit);
    if (hold && !drawn) return;
    shown &= static_cast<uint8_t>(~bit);
    notes.letGo(id);
    if (!down) dropLatched();
  }
  // Everything let go and back at once, held, going round or not.
  void release() {
    down = singing = shown = 0;
    wipe();
    notes.release();
    values.release();
  }

  void task(uint32_t nowMs) {
    const uint32_t passed = nowMs - lastMs;
    lastMs = nowMs;
    if (active && active(ctx) != track) {  // the notes are the track's they began on
      track = active(ctx);
      if (drawn && home != track && map().plays()) {
        wipe();
        if (!down && !hold) values.off();
      }
      shown &= singing;
    }
    turnClock(passed);
    values.task(nowMs);
    notes.task(nowMs);
  }

  // ---- presets
  const TouchPreset& preset(uint8_t i) const { return presets[i % TOUCH_PRESET_COUNT]; }
  uint8_t current() const { return chosen; }
  // Whether the settings are no longer the chosen preset's.
  bool changed() const {
    for (uint8_t i = 0; i < TOUCH_FIELD_COUNT; ++i)
      if (raw(TOUCH_PRESET_FIELDS[i]) != presets[chosen].values[i]) return true;
    return false;
  }
  // The settings as they are now, written over a preset, which is then the chosen one.
  void keep(uint8_t i, const char* name) {
    if (i >= TOUCH_PRESET_COUNT) return;
    TouchPreset& p = presets[i];
    std::strncpy(p.name, name, TOUCH_PRESET_NAME);
    p.name[TOUCH_PRESET_NAME] = 0;
    for (uint8_t k = 0; k < TOUCH_FIELD_COUNT; ++k) p.values[k] = raw(TOUCH_PRESET_FIELDS[k]);
    chosen = i;
  }
  // One given: a device's kept one, or the default back. The settings stay as they are.
  void give(uint8_t i, const TouchPreset& p) {
    if (i < TOUCH_PRESET_COUNT) presets[i] = p;
  }

  // ---- the motion, as a set keeps it: a place a tick, OFF where no finger was
  bool looping() const { return drawn && !down; }
  uint8_t motionTrack() const { return home; }
  uint16_t ticks() const { return static_cast<uint16_t>(BAR << bars); }
  const Point& point(uint16_t i) const { return path[i % TICKS_MAX]; }
  // One given back, `n` places from its start (its length and its ways are controls, set before it).
  void giveMotion(const Point* p, uint16_t n, uint8_t reachedX, uint8_t reachedY, uint8_t onChannel) {
    release();
    motion = true;
    values.giveReached(reachedX, reachedY, onChannel);
    for (uint16_t i = 0; i < n && i < ticks(); ++i) path[i] = p[i], drawn = drawn || p[i].x != OFF;
    if (active) home = track = active(ctx);
    values.keep(drawn);
  }

  // ---- what a screen shows
  bool touched() const { return down != 0; }
  // Where a finger's note is held: by the finger or, lifted, by Hold.
  bool held(uint8_t id, uint8_t& x, uint8_t& y) const {
    if (id >= FINGERS || !((shown >> id) & 1u)) return false;
    x = at[id].x, y = at[id].y;
    return true;
  }

private:
  uint8_t raw(uint16_t n) const {
    switch (n) {
      case N_TOUCH_PRESET: return static_cast<uint8_t>(chosen + 1);
      case N_TOUCH_X: return static_cast<uint8_t>(values.axis(0));
      case N_TOUCH_Y: return static_cast<uint8_t>(values.axis(1));
      case N_TOUCH_REACH_X: return values.reach(0);
      case N_TOUCH_REACH_Y: return values.reach(1);
      case N_TOUCH_OCTAVE: return octave;
      case N_TOUCH_RANGE: return range;
      case N_TOUCH_CHORDS: return chords;
      case N_TOUCH_BEAT: return notes.beat();
      case N_TOUCH_HITS: return notes.hits();
      case N_TOUCH_LENGTH: return notes.length();
      case N_TOUCH_HOLD: return hold;
      case N_TOUCH_MOTION: return motion;
      case N_TOUCH_BARS: return bars;
    }
    return 0;
  }
  void recall(uint8_t i) {
    if (i >= TOUCH_PRESET_COUNT) return;
    chosen = i;
    for (uint8_t k = 0; k < TOUCH_FIELD_COUNT; ++k) set(TOUCH_PRESET_FIELDS[k], presets[i].values[k]);
  }
  void axis(uint8_t k, TouchAxis a) {
    if (a == values.axis(k)) return;
    values.setAxis(k, a);
    if (!down && !drawn) values.off();
    // the notes the fingers have now are let go or Hold's; where they lay means something else now
    for (uint8_t i = 0; i < FINGERS; ++i) if (!hold && ((singing >> i) & 1u)) notes.letGo(i);
    singing = shown = 0;
    if (!map().plays()) notes.letGo(LOOP);
  }

  void sound(uint8_t id, const TouchMap& m, uint8_t x, uint8_t y) {
    uint8_t n[mc::keys::CHORD_NOTES];
    notes.finger(id, n, m.at(x, y, n), m.drums);
  }
  void dropLatched() {
    for (uint8_t i = 0; i < FINGERS; ++i) if (!((singing >> i) & 1u)) notes.letGo(i);
    shown &= singing;
  }

  void wipe() {
    if (drawn) for (auto& p : path) p = Point{};
    drawn = false;
    values.keep(false);
    notes.letGo(LOOP);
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
    while (clock < to) {
      ++clock;
      if (!drawn) continue;
      Point& p = path[place(clock)];
      if (down) p = at[last];
      else play(p);
    }
  }
  void play(const Point& p) {
    values.keep(true);
    if (p.x == OFF) {
      if (hold) return;
      values.off();
      notes.letGo(LOOP);
      return;
    }
    values.at(p.x, p.y);
    const TouchMap m = map();
    if (m.plays()) values.push(), sound(LOOP, m, p.x, p.y);
  }

  static constexpr uint8_t LOOP = FINGERS;  // the motion's finger among the notes'

  Sequencer& seq;
  mc::TransposeEngine& keys;
  TouchNotes& notes;
  TouchShape& values;
  Active active = nullptr;
  Drums drums = nullptr;
  void* ctx = nullptr;

  uint8_t octave = 3, range = 2, chords = 0, bars = 0;
  bool hold = false, motion = false;
  TouchPreset presets[TOUCH_PRESET_COUNT] = {TOUCH_DEFAULTS[0], TOUCH_DEFAULTS[1], TOUCH_DEFAULTS[2], TOUCH_DEFAULTS[3], TOUCH_DEFAULTS[4],  TOUCH_DEFAULTS[5],
                                             TOUCH_DEFAULTS[6], TOUCH_DEFAULTS[7], TOUCH_DEFAULTS[8], TOUCH_DEFAULTS[9], TOUCH_DEFAULTS[10], TOUCH_DEFAULTS[11]};
  uint8_t chosen = 0;

  Point at[FINGERS];
  uint8_t down = 0, singing = 0, shown = 0;  // a bit each finger: on the field; playing notes; its place shown
  uint8_t last = 0, track = 0;

  Point path[TICKS_MAX];
  bool drawn = false, wasPlaying = false;
  uint8_t home = 0;    // the track the motion was drawn on
  uint32_t clock = 0;  // the tick the motion is at
  uint32_t part = 0;   // of a tick gone by while the clock stands, in 1/60000
  uint32_t lastMs = 0;
};

}  // namespace brain
}  // namespace mc
