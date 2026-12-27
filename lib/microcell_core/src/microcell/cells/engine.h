#pragma once
#include <atomic>
#include <cmath>
#include <cstddef>
#include <cstdint>

#include "../engine/engine.h"
#include "instrument.h"

// The cells engine: a cells Instrument (instrument.h) in an engine slot (engine/stage.h), played by MIDI: notes with
// velocity, the sustain pedal (CC 64), pitch bend (2 semitones either way), CC 120 and 123. Pressure, a key's
// (polyphonic aftertouch) or the channel's, swells a held key by up to 6 dB: none leaves it as it was struck.
// On a resonator pressure damps instead, and a key's pressure while the key is up is a hand near it, which bows it.
// Breath (CC 2) bows every key held, and a release faster than the middle one (64, what a keyboard without release
// velocity sends) damps it as it goes, the fastest all the way.
//
// Instruments are built elsewhere, never on the audio task (waves, noises and delay lines are far more than a block's work): a loader takes
// the one playing back (retire(): it fades and is handed over), builds the next and offers it (offer()). In between
// the engine is silent and forgets what it was sent.
//
// A key's start costs a millisecond or more on an S3, about a block of 64 frames, so a chord pressed in one block would
// stall the sound. Events wait in line instead, in order: the engine keeps account of the time their work has taken
// beyond the blocks' own, and starts the next once that debt is under `credit`. A chord is then spread by a few
// milliseconds a note; `waited` says by how much at most. With no clock (a test on the computer) nothing waits.
// Several engines on one audio task, a part each, share what there is once they join() a Group: the keys held at once
// (the oldest of them all goes) and the account of work ahead.
// Pure: the device gives the clock.
namespace mc::cells {

class Engine;

// The engines of one audio task that share its keys and its time; joined before it runs
struct EngineGroup {
  static constexpr int MOST = 8;
  Engine* parts[MOST] = {};
  int count = 0;
  uint32_t ages = 0;
  float debt = 0;  // microseconds of events' work the blocks have yet to make up for
  static constexpr int FREE = 1 << 10;
  int cap = FREE, sheds = 0;  // keys at once while the audio task runs late (Engine::shed), under every engine's `most`
};

class Engine : public engine::Engine {
public:
  static constexpr int KEYS = Instrument::KEYS, QUEUE = 128;
  static constexpr float LEVEL = 2;          // a seed instrument's note peaks at .06 to .1: at 2 it is as loud as the test sine's
  static constexpr float TURN_GAP = 0.05f;   // seconds between two knobs' turns: a turn lays every sounding note again
  static constexpr float FADE = 0.01f, STOLEN_FADE = 0.03f;  // seconds
  static constexpr float SHORTEST = 0.022f;  // seconds: a note sounds 20 ms at least, and is a tail only after them
  static constexpr float BEND = 2;           // semitones
  static constexpr float SWELL = 1;          // a key at full pressure: its level and as much again

  const char* id() const override { return "cells"; }
  void begin(uint32_t r) override { rate = static_cast<float>(r); }
  Engine() { join(alone); }
  Engine(const Engine&) = delete;
  Engine& operator=(const Engine&) = delete;
  void join(EngineGroup& g) {
    if (g.count < EngineGroup::MOST) g.parts[g.count++] = this, group = &g;
  }

  // ---- from any task
  std::atomic<int> most{16};         // keys held at once, a group's all counted; past it the oldest is let go
  std::atomic<uint32_t> credit{2000};  // microseconds of work ahead of the blocks before events wait
  uint64_t (*clock)() = nullptr;     // microseconds, set before the first render

  // Load shed on the audio task, a governor's step (rt/governor.h): one key fewer at once over the whole group than sound
  // now, the oldest let go and its sound with it, until given back. False when there is nothing left to let go. The keys
  // of coupled resonators don't count and stay: they cost the same let go.
  static bool shed(EngineGroup& g) {
    const int held = heldBy(g, true);
    int notes = 0;
    for (int i = 0; i < g.count; ++i) notes += g.parts[i]->deepest();  // (a synth's, which no resonator has)
    const int now = held > notes ? held : notes;
    if (now < 2 || g.cap < 2) return false;
    g.cap = (now < g.cap ? now : g.cap) - 1, ++g.sheds;
    if (held > g.cap) letOldestGo(g, true, true);
    for (int i = 0; i < g.count; ++i)
      if (Engine* const e = g.parts[i]; e->playing) {
        if (!e->trim) e->trim = true, e->trimAt = e->frames + static_cast<uint32_t>(SHORTEST * e->rate);
        break;
      }
    return true;
  }
  static bool giveBack(EngineGroup& g) { return g.cap = --g.sheds > 0 ? g.cap + 1 : EngineGroup::FREE, true; }

  // Knob k (0 to 1) of the instrument playing; the audio task turns them one at a time
  void turn(int k, float v) {
    if (k >= 0 && k < Instrument::KNOBS) wanted[k].store(v, std::memory_order_relaxed);
  }
  // Knob k lifted, for as long as a gesture lasts, from where it is set by `v` (0 to 1) of the way to its top; where it
  // is set stays, and knob() says that. Of a resonator's knobs alone (Instrument::glides), which can be moved this often.
  void lift(int k, float v) {
    if (k >= 0 && k < Instrument::KNOBS) lifted[k].store(v, std::memory_order_relaxed);
  }
  // Coupled resonators' pitches (Instrument::tune), `t` one that stays; the next instrument's too, until it changes
  void tune(const Instrument::Tuning* t, int root) { tones.store(t, std::memory_order_relaxed), root12.store(root, std::memory_order_relaxed); }
  float knob(int k) const { return k >= 0 && k < Instrument::KNOBS ? wanted[k].load(std::memory_order_relaxed) : 0; }

  // ---- from the loader's task
  // Asks for the instrument playing; take() has it once it has faded (null: nothing was playing)
  void retire() { wantBack.store(true, std::memory_order_release); }
  bool take(Instrument** out) {
    if (wantBack.load(std::memory_order_acquire)) return false;
    *out = returned.exchange(nullptr, std::memory_order_acq_rel);
    return true;
  }
  // The next one to play (begun), after a take(): the engine's until it is retired
  void offer(Instrument* i) {
    for (int k = 0; k < Instrument::KNOBS; ++k) wanted[k].store(i->knobWritten(k), std::memory_order_relaxed);
    offered.store(i, std::memory_order_release);
  }

  // ---- what it did, written by the audio task, cleared by takeStats()
  struct Stats {
    uint32_t presses = 0, pressMeanUs = 0, pressWorstUs = 0, releaseWorstUs = 0;
    uint32_t waitedMs = 0;  // the longest an event waited in line
    uint32_t stolen = 0, lost = 0;
  };
  Stats takeStats() {
    Stats s;
    s.presses = presses.exchange(0);
    const uint32_t us = pressUs.exchange(0);
    s.pressMeanUs = s.presses ? us / s.presses : 0;
    s.pressWorstUs = pressWorst.exchange(0), s.releaseWorstUs = releaseWorst.exchange(0);
    s.waitedMs = static_cast<uint32_t>(static_cast<float>(waited.exchange(0)) * 1000 / rate + 0.5f);
    s.stolen = stolen.exchange(0), s.lost = lost.exchange(0);
    return s;
  }
  int held() const { return heldNow.load(std::memory_order_relaxed); }
  int sounding() const { return soundingNow.load(std::memory_order_relaxed); }
  int awake() const { return awakeNow.load(std::memory_order_relaxed); }  // voices rendered: some ring on past their notes

  // ---- the audio task's
  void midi(const MidiMsg& m) override {
    if (!playing) return;
    if (m.isCc() && m.data1 == 2) {  // breath: at once, as pressure
      breath = static_cast<float>(m.data2) / 127.0f;
      for (Held& h : keys)
        if (h.on) playing->breathe(h.key, breath);
      return;
    }
    if (m.isCc() && m.data1 == 120) {  // all sound off: at once, whatever waits
      head = count = 0, breath = 0;
      letAllGo();
      playing->choke(0, FADE);
      return;
    }
    if (const uint8_t kind = m.status & 0xF0; kind == 0xA0 || kind == 0xD0) {
      // (at once, not in line: the next one makes up for one that is late, and a stream of them can't fill it; but one
      // whose key waits in line itself waits behind it, once)
      int at = -1;
      for (int i = 0; i < count && kind == 0xA0; ++i) {
        const MidiMsg& w = line[(head + i) % QUEUE].msg;
        if (w.isNoteOn() && w.data1 == m.data1) at = QUEUE;
        else if (at >= 0 && w.status == m.status && w.data1 == m.data1) at = (head + i) % QUEUE;
      }
      if (at < 0) return lean(m);
      if (at < QUEUE) line[at].msg = m;
      else if (count < QUEUE) line[(head + count++) % QUEUE] = {m, frames};
      return;
    }
    const bool on = m.isNoteOn();
    if (!on && !m.isNoteOff() && !m.isPitchBend() && !(m.isCc() && (m.data1 == 64 || m.data1 == 123))) return;
    if (count == QUEUE) {  // (a note's end lost would hang it: everything is let go instead)
      lost.fetch_add(static_cast<uint32_t>(count) + 1, std::memory_order_relaxed);
      head = count = 0;
      letAllGo();
      return;
    }
    line[(head + count++) % QUEUE] = {m, frames};
  }

  bool silent() const override { return quiet; }
  MC_CELLS_HOT_CODE void render(float* left, float* right, size_t n) override {
    exchange();
    if (playing) work();
    quiet = !playing || (!leaving && !playing->awake());
    if (quiet) {
      for (size_t k = 0; k < n; ++k) left[k] = right[k] = 0;
      return passed(n);
    }
    for (size_t done = 0; done < n;) {
      const size_t m = n - done < Instrument::MAX_BLOCK ? n - done : Instrument::MAX_BLOCK;
      playing->render(left + done, m);
      done += m;
    }
    if (leaving) {
      const float step = 1 / (FADE * rate);
      for (size_t k = 0; k < n; ++k) {
        fade = fade > step ? fade - step : 0;
        left[k] *= LEVEL * fade;
      }
      if (fade <= 0) handOver();
    } else {
      const float gain = LEVEL * fade;
      for (size_t k = 0; k < n; ++k) left[k] *= gain;
    }
    for (size_t k = 0; k < n; ++k) right[k] = left[k];
    passed(n);
  }

private:
  // `n` frames rendered: the account, and what it says of itself
  void passed(size_t n) {
    frames += static_cast<uint32_t>(n);
    const float earned = static_cast<float>(n) * 1e6f / rate;
    if (group->parts[0] == this) group->debt = group->debt > earned ? group->debt - earned : 0;
    soundingNow.store(playing ? playing->sounding() : 0, std::memory_order_relaxed);
    awakeNow.store(playing ? playing->awake() : 0, std::memory_order_relaxed);
  }

  struct Waiting {
    MidiMsg msg;
    uint32_t at = 0;  // the frame it came at
  };
  struct Held {
    bool on = false, down = false;  // sounding held; its key still down (else the pedal's)
    uint8_t note = 0;
    uint32_t age = 0;
    Instrument::Key key;
  };

  float rate = 48000;
  Instrument* playing = nullptr;
  std::atomic<Instrument*> offered{nullptr}, returned{nullptr};
  std::atomic<bool> wantBack{false};
  bool leaving = false, quiet = true;
  float fade = 1;

  Waiting line[QUEUE];
  int head = 0, count = 0;
  Held keys[KEYS];
  bool pedal = false;
  float breath = 0;
  bool trim = false;  // keys were let go to make room: the tails past the limit are faded at trimAt, once they can be
  uint32_t trimAt = 0;
  uint32_t frames = 0, turnedAt = 0;
  EngineGroup alone, *group = &alone;
  std::atomic<float> wanted[Instrument::KNOBS] = {}, lifted[Instrument::KNOBS] = {};
  float turned[Instrument::KNOBS] = {};
  std::atomic<const Instrument::Tuning*> tones{nullptr};
  std::atomic<int> root12{0};
  const Instrument::Tuning* tuned = nullptr;  // as the one playing is
  int rooted = 0;

  std::atomic<uint32_t> presses{0}, pressUs{0}, pressWorst{0}, releaseWorst{0}, waited{0}, stolen{0}, lost{0};
  std::atomic<int> heldNow{0}, soundingNow{0}, awakeNow{0};

  static void raise(std::atomic<uint32_t>& a, uint32_t v) {
    if (v > a.load(std::memory_order_relaxed)) a.store(v, std::memory_order_relaxed);
  }

  void exchange() {
    if (wantBack.load(std::memory_order_acquire)) {
      if (!playing) {  // (one offered and not begun yet goes back as it is)
        returned.store(offered.exchange(nullptr, std::memory_order_acq_rel), std::memory_order_release);
        wantBack.store(false, std::memory_order_release);
      } else {
        leaving = true;
      }
    } else if (!playing) {
      playing = offered.exchange(nullptr, std::memory_order_acq_rel);
      if (!playing) return;
      for (int k = 0; k < Instrument::KNOBS; ++k) turned[k] = playing->knobWritten(k);
      tuned = nullptr, rooted = 0, playing->wander = true;
      leaving = false, fade = 1, head = count = 0, pedal = false, breath = 0;
      for (Held& h : keys) h = Held{};
      countHeld();
    }
  }
  void handOver() {
    returned.store(playing, std::memory_order_release);
    playing = nullptr, leaving = false;
    head = count = 0;
    for (Held& h : keys) h = Held{};
    countHeld();
    wantBack.store(false, std::memory_order_release);
  }

  // Where knob k goes now
  float knobTo(int k) const {
    const float set = wanted[k].load(std::memory_order_relaxed), up = lifted[k].load(std::memory_order_relaxed);
    return up > 0 && playing->glides(k) ? set + up * (1 - set) : set;
  }
  // The events in line, while the account allows, then one knob; and every one that glides
  void work() {
    const Instrument::Tuning* const t = tones.load(std::memory_order_relaxed);
    if (const int r = root12.load(std::memory_order_relaxed); t && (t != tuned || r != rooted)) tuned = t, rooted = r, playing->tune(*t, r);
    for (int k = 0; k < playing->knobs(); ++k)
      if (playing->glides(k))
        if (const float to = knobTo(k); to != turned[k]) turned[k] = to, playing->turn(k, to);
    if (trim && static_cast<int32_t>(frames - trimAt) >= 0) chokeTails(limit()), trim = false;
    while (count && (!clock || group->debt < static_cast<float>(credit.load(std::memory_order_relaxed)))) {
      const Waiting w = line[head];
      head = (head + 1) % QUEUE, --count;
      raise(waited, frames - w.at);
      const uint64_t t0 = clock ? clock() : 0;
      const bool on = w.msg.isNoteOn();
      apply(w.msg);
      if (!clock) continue;
      const uint32_t us = static_cast<uint32_t>(clock() - t0);
      group->debt += static_cast<float>(us);
      if (on) pressUs.fetch_add(us, std::memory_order_relaxed), raise(pressWorst, us);
      else raise(releaseWorst, us);
    }
    if (static_cast<float>(frames - turnedAt) < TURN_GAP * rate || count) return;
    int far = -1;
    float most = 0.004f;  // (half a CC's step)
    for (int k = 0; k < playing->knobs(); ++k) {
      if (playing->glides(k)) continue;
      const float d = std::fabs(wanted[k].load(std::memory_order_relaxed) - turned[k]);
      if (d > most) far = k, most = d;
    }
    if (far < 0) return;
    const uint64_t t0 = clock ? clock() : 0;
    turned[far] = wanted[far].load(std::memory_order_relaxed);
    playing->turn(far, turned[far]);
    turnedAt = frames;
    if (clock) group->debt += static_cast<float>(clock() - t0);
  }

  // Pressure, a key's or the channel's; a key's that is up is a hand near it
  void lean(const MidiMsg& m) {
    const bool all = (m.status & 0xF0) == 0xD0;
    const float v = static_cast<float>(all ? m.data1 : m.data2) / 127.0f;
    bool down = false;
    for (Held& h : keys)
      if (h.on && h.down && (all || h.note == m.data1)) down = true, playing->swell(h.key, 1 + SWELL * v), playing->lean(h.key, v);
    if (!down && !all) playing->near(m.data1, v);
  }
  void apply(const MidiMsg& m) {
    if ((m.status & 0xF0) == 0xA0) return lean(m);
    if (m.isNoteOn()) return press(m.data1, static_cast<float>(m.data2) / 127.0f);
    if (m.isNoteOff()) {
      for (Held& h : keys)
        if (h.on && h.down && h.note == m.data1) {
          h.down = false;
          if (!pedal) letGo(h, m.data2 > 64 ? static_cast<float>(m.data2 - 64) / 63.0f : 0);
        }
      return countHeld();
    }
    if (m.isPitchBend()) return playing->bend(BEND * static_cast<float>((m.data2 << 7 | m.data1) - 8192) / 8192.0f);
    if (m.data1 == 123) return letAllGo();
    pedal = m.data2 >= 64;
    if (!pedal)
      for (Held& h : keys)
        if (h.on && !h.down) letGo(h);
    countHeld();
  }

  // Coupled resonators' keys: not let go because the sound is late
  bool spared() const { return playing && playing->coupled(); }
  // The keys held over the group; `capped`: those that the sound being late may take
  static int heldBy(const EngineGroup& g, bool capped) {
    int n = 0;
    for (int i = 0; i < g.count; ++i)
      if (!capped || !g.parts[i]->spared())
        for (const Held& h : g.parts[i]->keys) n += h.on;
    return n;
  }
  int limit() const { return bounded(std::min(most.load(std::memory_order_relaxed), group->cap)); }
  static int bounded(int n) { return n < 1 ? 1 : n > KEYS ? KEYS : n; }
  void press(uint8_t note, float velocity) {
    for (Held& h : keys)
      if (h.on && h.note == note) letGo(h);  // (struck again)
    const auto steal = [&](int over, bool late) {
      for (; over > 0; --over) {
        letOldestGo(*group, false, late);
        if (!trim) trim = true, trimAt = frames + static_cast<uint32_t>(SHORTEST * rate);
        stolen.fetch_add(1, std::memory_order_relaxed);
      }
    };
    steal(heldBy(*group, false) + 1 - bounded(most.load(std::memory_order_relaxed)), false);
    if (!spared()) steal(heldBy(*group, true) + 1 - limit(), true);
    chokeTails(limit() - 1);
    for (Held& h : keys) {
      if (h.on) continue;
      if (playing->press(note, velocity, &h.key)) {
        h.on = h.down = true, h.note = note, h.age = ++group->ages;
        if (breath > 0) playing->breathe(h.key, breath);
        presses.fetch_add(1, std::memory_order_relaxed);
      }
      break;
    }
    countHeld();
  }
  // At most `most` notes a voice over the whole group: tails past them faded, the other parts' first
  void chokeTails(int most) {
    int over = -most;
    for (int i = 0; i < group->count; ++i) over += group->parts[i]->deepest();
    for (int i = 0; i <= group->count && over > 0; ++i) {
      Engine* const e = i < group->count ? group->parts[i] : this;
      if (!e->playing || (i < group->count && e == this)) continue;
      const int notes = e->deepest(), tails = notes - e->heldNow.load(std::memory_order_relaxed);
      const int cut = tails < over ? tails : over;
      if (cut > 0) e->playing->choke(static_cast<size_t>(notes - cut), STOLEN_FADE), over -= cut;
    }
  }
  int deepest() const { return playing ? playing->deepest() : 0; }
  // The key held longest of all the parts'; `silenced`: a resonator's sound with it; `late`: none of those spared
  static void letOldestGo(EngineGroup& g, bool silenced, bool late) {
    Held* oldest = nullptr;
    Engine* its = nullptr;
    for (int i = 0; i < g.count; ++i)
      if (!late || !g.parts[i]->spared())
        for (Held& h : g.parts[i]->keys)
          if (h.on && (!oldest || static_cast<int32_t>(h.age - oldest->age) < 0)) oldest = &h, its = g.parts[i];
    if (!oldest) return;
    its->letGo(*oldest);
    if (silenced) its->playing->damp(oldest->key);
    its->countHeld();
  }
  void letGo(Held& h, float damped = 0) {
    // (a resonator's exciter that another key holds too is still that one's)
    Instrument::Key mine = h.key;
    for (const Held& o : keys)
      for (int i = 0; i < Instrument::VOICES && o.on && &o != &h; ++i)
        if (o.key.id[i] == mine.id[i]) mine.id[i] = 0;
    playing->release(mine, damped);
    h.on = h.down = false;
  }
  void letAllGo() {
    for (Held& h : keys)
      if (h.on) letGo(h);
    pedal = false;
    countHeld();
  }
  void countHeld() {
    int n = 0;
    for (const Held& h : keys) n += h.on;
    heldNow.store(n, std::memory_order_relaxed);
  }
};

}  // namespace mc::cells
