#pragma once
// The notes under the fingers on a touch surface (touch.h), as a Kaossilator's: each finger holds a note
// or a chord.
//   Beat    off: they sound from when the finger reaches them until it leaves them. Else the held
//           notes repeat at that rate, on the clock's grid while it plays, from the touch while it does not.
//   Hits    how many of 16 repeats sound, spread evenly (Euclid's mask); Length how long each does.
// A note two fingers hold sounds once, and a chord that changes keeps the notes it shares. They go where
// the keybed's go (`Keys`), so they light, record into the active track's steps and play its route as its
// keys do; a note recorded takes the values laid on the track along as its step's locks. All of it runs in
// the brain's task, a millisecond apart.
#include <cstdint>
#include "../keys/chords.h"
#include "../seq/euclid.h"
#include "touch_rows.h"
#include "touch_shape.h"
#include "tracks.h"

namespace mc {
namespace brain {

class TouchNotes {
public:
  static constexpr uint8_t FINGERS = 7, VELOCITY = 100;  // six, and a motion's

  // `Keys`: a note played (vel > 0) or let go as the keybed's (a drum on channel 10); `Active`: the active track.
  using Keys = void (*)(void* ctx, uint8_t note, uint8_t vel, bool drum);
  using Active = uint8_t (*)(void* ctx);

  TouchNotes(Sequencer& s, const TouchShape& v) : seq(s), values(v) {}
  void wire(Keys k, Active a, void* c) { keys = k, active = a, ctx = c; }

  uint8_t beat() const { return rate; }
  uint8_t hits() const { return hitsOf16; }
  uint8_t length() const { return gatePct; }
  void setHits(uint8_t v) { hitsOf16 = v; }
  void setLength(uint8_t v) { gatePct = v; }
  void setBeat(uint8_t v) {
    if ((v == 0) == (rate == 0)) { rate = v; return; }
    silence();  // the held notes go on the other way
    rate = v;
    restart();
    if (!rate)
      for (uint8_t i = 0; i < FINGERS; ++i) sound(fingers[i], Finger{}, i);
  }

  // A finger on these notes from now on: come down, or moved.
  void finger(uint8_t id, const uint8_t* notes, uint8_t count, bool drum) {
    if (id >= FINGERS || !keys || !count) return;
    follow();
    Finger next;
    next.count = count > mc::keys::CHORD_NOTES ? mc::keys::CHORD_NOTES : count;
    for (uint8_t i = 0; i < next.count; ++i) next.notes[i] = notes[i];
    next.drum = drum;
    Finger& f = fingers[id];
    if (f == next) return;
    if (!anyOn()) restart();
    const Finger was = f;
    f = next;
    if (rate) return;
    for (uint8_t i = 0; i < was.count; ++i)
      if (!held(was.notes[i], was.drum)) keys(ctx, was.notes[i], 0, was.drum);
    sound(f, was, id);
  }
  void letGo(uint8_t id) {
    if (id >= FINGERS || !fingers[id].count) return;
    const Finger was = fingers[id];
    fingers[id] = Finger{};
    for (uint8_t i = 0; i < was.count; ++i) {
      if (held(was.notes[i], was.drum)) continue;
      if (!rate) keys(ctx, was.notes[i], 0, was.drum);
      else for (auto& s : sounding) if (s.note == was.notes[i] && s.drum == was.drum) end(s);
    }
  }
  void release() {
    silence();
    for (auto& f : fingers) f = Finger{};
  }

  void task(uint32_t nowMs) {
    const uint32_t passed = nowMs - lastMs;
    lastMs = nowMs;
    if (!anyOn()) return;
    follow();
    if (!anyOn()) return;
    const bool playing = seq.isPlaying();
    if (playing != wasPlaying) {
      wasPlaying = playing;
      silenceBeat();
      restart();
    }
    if (playing) {
      const uint32_t t = seq.tickCount();
      if (t < next || t - next > 24) next = t;  // begun again, or held up
      for (; next < t; ++next) tick(next);
    } else {
      part += passed * seq.bpm() * 24u;
      if (part > 24u * 60000u) part = 60000u;  // held up
      for (; part >= 60000u; part -= 60000u) tick(next++);
    }
  }

private:
  struct Finger {
    uint8_t notes[mc::keys::CHORD_NOTES] = {}, count = 0;
    bool drum = false;
    bool has(int16_t note, bool d) const {
      for (uint8_t i = 0; i < count; ++i) if (notes[i] == note && drum == d) return true;
      return false;
    }
    bool operator==(const Finger& o) const {
      if (count != o.count || drum != o.drum) return false;
      for (uint8_t i = 0; i < count; ++i) if (notes[i] != o.notes[i]) return false;
      return true;
    }
  };
  struct Sounding {
    int16_t note = -1;
    bool drum = false;
    uint32_t off = 0;
  };

  bool anyOn() const {
    for (const auto& f : fingers) if (f.count) return true;
    return false;
  }
  bool held(int16_t note, bool drum, int but = -1) const {
    for (uint8_t i = 0; i < FINGERS; ++i) if (i != but && fingers[i].has(note, drum)) return true;
    return false;
  }
  // A finger's notes begun: those neither it nor another held before.
  void sound(const Finger& f, const Finger& was, uint8_t id) {
    bool any = false;
    for (uint8_t i = 0; i < f.count; ++i) {
      if (was.has(f.notes[i], f.drum) || held(f.notes[i], f.drum, id)) continue;
      keys(ctx, f.notes[i], VELOCITY, f.drum);
      any = true;
    }
    if (any) recordLock();
  }
  void end(Sounding& s) {
    if (s.note >= 0) keys(ctx, static_cast<uint8_t>(s.note), 0, s.drum);
    s.note = -1;
  }
  void silenceBeat() {
    for (auto& s : sounding) end(s);
  }
  void silence() {
    silenceBeat();
    if (rate) return;
    for (uint8_t k = 0; k < FINGERS; ++k)
      for (uint8_t i = 0; i < fingers[k].count; ++i) {
        const int16_t note = fingers[k].notes[i];
        bool before = false;  // by an earlier finger
        for (uint8_t o = 0; o < k; ++o) before = before || fingers[o].has(note, fingers[k].drum);
        if (!before) keys(ctx, static_cast<uint8_t>(note), 0, fingers[k].drum);
      }
  }
  // The beat's count from here: the clock's while it plays, else its own, a hit at once.
  void restart() {
    wasPlaying = seq.isPlaying();
    next = wasPlaying ? seq.tickCount() : 0;
    part = 60000u;
  }
  // The notes are the track's they began on: another chosen lets them go.
  void follow() {
    const uint8_t t = active(ctx);
    if (t == track) return;
    if (anyOn()) release();
    track = t;
  }

  void tick(uint32_t t) {
    if (!rate) return;
    for (auto& s : sounding) if (s.note >= 0 && t >= s.off) end(s);
    // the grid, swung as the sequencer swings its steps
    const uint32_t step = Sequencer::DIV_TICKS[rate - 1];
    const uint8_t own = seq.track(track).swing, all = seq.globalSwing(), swing = own > all ? own : all;
    const uint32_t late = (static_cast<uint32_t>(swing - 50) * step) / 50u, in = t % (2 * step);
    if (in != 0 && in != step + late) return;
    const uint32_t n = (t / (2 * step)) * 2 + (in ? 1 : 0);
    if (!((mc::seq::euclidMask(16, hitsOf16, 0) >> (n % 16)) & 1u)) return;
    silenceBeat();
    const uint32_t gate = step * gatePct / 100;
    uint8_t at = 0;
    for (uint8_t k = 0; k < FINGERS; ++k)
      for (uint8_t i = 0; i < fingers[k].count; ++i) {
        const int16_t note = fingers[k].notes[i];
        bool twice = false;
        for (uint8_t o = 0; o < k; ++o) twice = twice || fingers[o].has(note, fingers[k].drum);
        if (twice) continue;
        sounding[at++] = {note, fingers[k].drum, gatePct >= 100 ? UINT32_MAX : t + (gate ? gate : 1)};
        keys(ctx, static_cast<uint8_t>(note), VELOCITY, fingers[k].drum);
      }
    recordLock();
  }

  void recordLock() {
    if (!seq.isRecording() || !seq.isPlaying()) return;
    seq.withLock([&]() { values.lock(track, seq.track(track).steps[seq.track(track).curStep & 0x1F]); });
  }

  Sequencer& seq;
  const TouchShape& values;
  Keys keys = nullptr;
  Active active = nullptr;
  void* ctx = nullptr;

  uint8_t rate = 0, hitsOf16 = 16, gatePct = 50;

  Finger fingers[FINGERS];
  Sounding sounding[FINGERS * mc::keys::CHORD_NOTES];
  uint8_t track = 0;
  bool wasPlaying = false;
  uint32_t next = 0;   // the tick to come
  uint32_t part = 0;   // of a tick gone by while the clock stands, in 1/60000
  uint32_t lastMs = 0;
};

}  // namespace brain
}  // namespace mc
