#pragma once
// Notes played by fingers on a touch surface (fifth's Touch page), as a Kaossilator's: each finger holds
// a note of the scale (keys/columns.h), and how high it lies sets one sound of the active track.
//   Beat    off: a note sounds from when its finger reaches it until the finger leaves it. Else the held
//           notes repeat at that rate, on the clock's grid while it plays, from the touch while it does not.
//   Hits    how many of 16 repeats sound, spread evenly (Euclid's mask); Length how long each does.
//   Hold    a lifted finger's note stays, until the next touch with no finger down, or Hold off.
// Notes go where the keybed's go (`Keys`), so they light, record into the active track's steps and
// play its route as its keys do. The sound a finger sets is laid over the track's own value and springs
// back when the last note is let go; a note recorded takes it along as a step's lock where there is one
// (cutoff, resonance, reverb). All of it runs in the brain's task, a millisecond apart.
#include <cstdint>
#include "../keys/columns.h"
#include "../seq/euclid.h"
#include <microcell/scales.h>
#include <microcell/voice/voices.h>
#include "routes.h"
#include "touch_rows.h"
#include "tracks.h"

namespace mc {
namespace brain {

class TouchNotes {
public:
  static constexpr uint8_t FINGERS = 6, VELOCITY = 100;
  static constexpr uint32_t SEND_MS = 20;  // a sound at most this often: a DIN port carries 3 bytes a ms

  // `Keys`: a note played (vel > 0) or let go as the keybed's (a drum on channel 10); `Active`: the active track.
  using Keys = void (*)(void* ctx, uint8_t note, uint8_t vel, bool drum);
  using Active = uint8_t (*)(void* ctx);

  TouchNotes(Sequencer& s, mc::voice::Voices& v, mc::TransposeEngine& t) : seq(s), voices(v), transpose(t) {}
  void wire(Keys k, Active a, void* c) { keys = k, active = a, ctx = c; }

  float get(uint16_t n) const {
    switch (n) {
      case N_TOUCH_OCTAVE: return octave;
      case N_TOUCH_RANGE: {  // as many as fit the scale now
        const uint8_t fit = mc::keys::octavesFit(transpose.scale);
        return range < fit ? range : fit;
      }
      case N_TOUCH_SOUND: return static_cast<uint8_t>(sound);
      case N_TOUCH_BEAT: return beat;
      case N_TOUCH_HITS: return hits;
      case N_TOUCH_LENGTH: return length;
      case N_TOUCH_HOLD: return hold;
    }
    return 0;
  }
  void set(uint16_t n, uint8_t v) {
    switch (n) {
      case N_TOUCH_OCTAVE: octave = v; break;
      case N_TOUCH_RANGE: range = v; break;
      case N_TOUCH_SOUND:
        if (v == static_cast<uint8_t>(sound)) break;
        springBack();
        sound = static_cast<TouchSound>(v);
        break;
      case N_TOUCH_BEAT:
        if ((v == 0) == (beat == 0)) { beat = v; break; }
        silence();  // the held notes go on the other way
        beat = v;
        restart();
        if (!beat)
          for (auto& f : fingers) if (f.on()) start(f);
        break;
      case N_TOUCH_HITS: hits = v; break;
      case N_TOUCH_LENGTH: length = v; break;
      case N_TOUCH_HOLD:
        hold = v != 0;
        if (!hold) dropLatched();
        break;
    }
  }

  // A finger (0-5) on a note, `y` 0 at the bottom to 127 at the top: come down, or moved.
  void finger(uint8_t id, uint8_t note, uint8_t y, bool drum) {
    if (id >= FINGERS || !keys) return;
    follow();
    Finger& f = fingers[id];
    if (!f.down) {
      bool any = false;
      for (const auto& o : fingers) any = any || o.down;
      if (!any) dropLatched(false);  // a touch anew: what Hold kept goes
      else if (f.on()) letGo(f);
      if (!anyOn()) restart();
    }
    const bool fresh = !f.down, moved = fresh || f.note != note || f.drum != drum;
    level(y, fresh);
    f.y = y;
    if (moved) {
      if (!beat && f.on()) stop(f);
      f.note = note;
      f.drum = drum;
      f.down = true;
      if (!beat) start(f);
    }
  }
  void lift(uint8_t id) {
    if (id >= FINGERS || !fingers[id].down) return;
    fingers[id].down = false;
    if (!hold) letGo(fingers[id]);
    rest();
  }
  // Everything let go, held or not.
  void release() {
    silence();
    for (auto& f : fingers) f = Finger{};
    springBack();
  }

  void task(uint32_t nowMs) {
    const uint32_t passed = nowMs - lastMs;
    lastMs = nowMs;
    if (!anyOn()) return;
    follow();
    if (!anyOn()) return;
    if (owed && nowMs - sentMs >= SEND_MS) send(nowMs);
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

  // What a screen shows of the notes Hold keeps: a finger's note and height, false when it is down or gone.
  bool latched(uint8_t id, uint8_t& note, uint8_t& y) const {
    const Finger& f = fingers[id];
    note = static_cast<uint8_t>(f.note);
    y = f.y;
    return f.on() && !f.down;
  }

private:
  struct Finger {
    int16_t note = -1;
    bool drum = false, down = false;
    uint8_t y = 0;
    bool on() const { return note >= 0; }
  };
  struct Sounding {
    int16_t note = -1;
    bool drum = false;
    uint32_t off = 0;
  };

  bool anyOn() const {
    for (const auto& f : fingers) if (f.on()) return true;
    return false;
  }
  bool held(int16_t note, bool drum, const Finger* but = nullptr) const {
    for (const auto& f : fingers) if (&f != but && f.note == note && f.drum == drum) return true;
    return false;
  }
  void start(const Finger& f) {
    if (held(f.note, f.drum, &f)) return;  // another finger sounds it already
    keys(ctx, static_cast<uint8_t>(f.note), VELOCITY, f.drum);
    recordLock();
  }
  void stop(const Finger& f) {
    if (!held(f.note, f.drum, &f)) keys(ctx, static_cast<uint8_t>(f.note), 0, f.drum);
  }
  void letGo(Finger& f) {
    if (!beat) stop(f);
    else if (!held(f.note, f.drum, &f))
      for (auto& s : sounding) if (s.note == f.note && s.drum == f.drum) end(s);
    f = Finger{};
  }
  void dropLatched(bool back = true) {
    for (auto& f : fingers) if (f.on() && !f.down) letGo(f);
    if (back) rest();
  }
  void rest() {
    if (!anyOn()) release();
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
    if (!beat)
      for (auto& f : fingers) {
        if (!f.on()) continue;
        bool before = false;  // by an earlier finger
        for (auto* o = fingers; o != &f; ++o) before = before || (o->note == f.note && o->drum == f.drum);
        if (!before) keys(ctx, static_cast<uint8_t>(f.note), 0, f.drum);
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
    // a step's lock taken off puts the track's own value back: the finger's again
    if (laid && t % 6u == 0 && seq.isPlaying()) owed = true;
    if (!beat) return;
    for (auto& s : sounding) if (s.note >= 0 && t >= s.off) end(s);
    // the grid, swung as the sequencer swings its steps
    const uint32_t step = Sequencer::DIV_TICKS[beat - 1];
    const uint8_t own = seq.track(track).swing, all = seq.globalSwing(), swing = own > all ? own : all;
    const uint32_t late = (static_cast<uint32_t>(swing - 50) * step) / 50u, in = t % (2 * step);
    if (in != 0 && in != step + late) return;
    const uint32_t n = (t / (2 * step)) * 2 + (in ? 1 : 0);
    if (!((mc::seq::euclidMask(16, hits, 0) >> (n % 16)) & 1u)) return;
    silenceBeat();
    const uint32_t gate = step * length / 100;
    uint8_t at = 0;
    for (const auto& f : fingers) {
      if (!f.on()) continue;
      bool twice = false;
      for (uint8_t i = 0; i < at; ++i) twice = twice || (sounding[i].note == f.note && sounding[i].drum == f.drum);
      if (twice) continue;
      sounding[at++] = {f.note, f.drum, length >= 100 ? UINT32_MAX : t + (gate ? gate : 1)};
      keys(ctx, static_cast<uint8_t>(f.note), VELOCITY, f.drum);
    }
    recordLock();
  }

  // ---- the sound a finger's height sets, over the track's own
  void level(uint8_t y, bool atOnce) {
    if (sound == TouchSound::Off) return;
    if (laid && y == value && !atOnce) return;
    value = y;
    laid = owed = true;
    if (atOnce) send(lastMs);  // before its note
  }
  void send(uint32_t nowMs) {
    owed = false;
    sentMs = nowMs;
    if (laid) out(value);
  }
  void springBack() {
    if (!laid) return;
    laid = owed = false;
    const Track& t = seq.track(track);
    switch (sound) {
      case TouchSound::Cutoff: out(t.cutoff); break;
      case TouchSound::Resonance: out(t.resonance); break;
      case TouchSound::Reverb: out(t.reverb); break;
      case TouchSound::Chorus: out(t.chorus); break;
      case TouchSound::Vibrato: out(t.vibDepth); break;
      case TouchSound::Expression: out(t.expr); break;
      case TouchSound::Volume: out(t.volume); break;
      case TouchSound::Macro1: out(t.macro1); break;
      case TouchSound::Macro2: out(t.macro2); break;
      default: break;
    }
  }
  void out(uint8_t v) {
    using mc::voice::Tone;
    const Track& t = seq.track(track);
    switch (sound) {
      case TouchSound::Cutoff: voices.tone(t.bus, t.midiCh, Tone::Cutoff, v); break;
      case TouchSound::Resonance: voices.tone(t.bus, t.midiCh, Tone::Resonance, v); break;
      case TouchSound::Reverb: voices.cc(t.bus, t.midiCh, 91, v); break;
      case TouchSound::Chorus: voices.cc(t.bus, t.midiCh, 93, v); break;
      case TouchSound::Vibrato: voices.tone(t.bus, t.midiCh, Tone::VibDepth, v); break;
      case TouchSound::Expression: voices.cc(t.bus, t.midiCh, 11, v); break;
      case TouchSound::Volume: if (!seq.isTrackEffectivelyMuted(track)) voices.cc(t.bus, t.midiCh, 7, v); break;
      // CC 80 and 81 are an external track's macros; the SAM2695 reads them as its effects' types
      case TouchSound::Macro1: if (isExtRoute(t.bus)) voices.cc(t.bus, t.midiCh, 80, v); break;
      case TouchSound::Macro2: if (isExtRoute(t.bus)) voices.cc(t.bus, t.midiCh, 81, v); break;
      default: break;
    }
  }
  // A note just recorded takes the finger's sound along, where a step has a lock for it.
  void recordLock() {
    if (!laid || !seq.isRecording() || !seq.isPlaying()) return;
    seq.withLock([&]() {
      auto& st = seq.track(track).steps[seq.track(track).curStep & 0x1F];
      if (sound == TouchSound::Cutoff) st.cutLock = value;
      if (sound == TouchSound::Resonance) st.resLock = value;
      if (sound == TouchSound::Reverb) st.fxLock = value;
    });
  }

  Sequencer& seq;
  mc::voice::Voices& voices;
  mc::TransposeEngine& transpose;
  Keys keys = nullptr;
  Active active = nullptr;
  void* ctx = nullptr;

  uint8_t octave = 3, range = 2, beat = 0, hits = 16, length = 50;
  TouchSound sound = TouchSound::Cutoff;
  bool hold = false;

  Finger fingers[FINGERS];
  Sounding sounding[FINGERS];
  uint8_t track = 0;
  bool wasPlaying = false;
  uint32_t next = 0;   // the tick to come
  uint32_t part = 0;   // of a tick gone by while the clock stands, in 1/60000
  uint32_t lastMs = 0;
  uint8_t value = 0;
  bool laid = false, owed = false;  // over the track's own value; not sent yet
  uint32_t sentMs = 0;
};

}  // namespace brain
}  // namespace mc
