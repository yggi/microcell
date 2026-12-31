#pragma once
#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

#include "bytecode.h"
#include "parser.h"
#include "press.h"
#include "render.h"
#include "resonator.h"

// Any cells instrument, ready to be played by keys: what a device that takes instruments at run time holds of one
// (voice.h plays one a device knows, its layers named by the device). It works out from the bytecode how keys reach it:
//   - a kit (a voice with note=): each member on its drum note, one without on the next free from 36 up, as cells'
//     midi.ts kitNotes gives them;
//   - a mix of voices (&keys [&a * .5, &b * .2]): every voice of it a key, each at its share and its own interval;
//   - a resonator (body=): a key strikes its exciter nearest in pitch, a kit's its first; velocity is how hard. A key held
//     is a hand on it: pressure damps, and a hand near it, not yet touching, bows it (near()). It rings on when let go,
//     or is damped as it goes (release()). Its ring, mallet, fundamental, low-pass, echo and room may be moved by knobs, and
//     so may its share of a mix; two may be coupled (couple=), each ringing the other;
//   - else its first voice, or the one named. A key is a MIDI note at its pitch.
// Each voice is a render::Synth with a clock of its own, which stops while the voice is silent, so what nobody plays
// costs nothing.
//
// begin() builds what the voices need, wave tables and noises among them: tens of milliseconds on an S3 the first time a
// wave is used. One thread begins instruments; another may play others meanwhile (the tables are the library's, shared:
// one made is never changed, but by warm() and cool(), which are told what others play). Everything after it is one
// thread's. Pure.
namespace mc::cells {

class Instrument {
public:
  static constexpr int KNOBS = 8, VOICES = 16, KEYS = 32;
  static constexpr size_t MAX_BLOCK = 128;
  static constexpr double FORGET_GAP = 3;         // seconds of a voice's history kept between two clearings
  static constexpr double SILENCE = 1.0;          // seconds below AUDIBLE, no note sounding, before a voice's clock stops
  static constexpr double DRY_SILENCE = 0.02;     // ... of a voice with no echo and no room, which nothing brings back
  static constexpr float LEAN = 0.2f;             // a key's pressure from here on damps a resonator
  static constexpr float EDGE = 0.35f;            // a hand nearer than this bows it, 1 about to touch
  static constexpr double BODY_LEVEL = 0.015;     // a resonator's hardest strike peaks about where a voice's note does (at gain=1)
  static constexpr float BOW = 0.12f;             // of the bow's most: the nearest hand rings it as a strike does
  static constexpr float AUDIBLE = 1.0f / 65536;  // under half a step of 16 bits
  static constexpr float GLIDE = 0.015f;          // seconds: how a resonator follows a knob, whose steps would be heard

  // False, with why() saying so, where it can't be played.
  bool begin(const uint8_t* code, size_t size, double rate, const char* head = nullptr) {
    clear(), rate_ = rate;
    Parser parser;
    std::vector<std::string> names;
    std::vector<int> notes;
    bool mixed = false;
    if (!read(code, size, head, parser, names, notes, mixed)) return false;
    const std::vector<Cell>& cells = parser.cells;
    for (size_t i = 0; i < names.size(); ++i) {
      auto v = std::make_unique<Voice>();
      Press press;
      const Cell& cell = *std::find_if(cells.begin(), cells.end(), [&](const Cell& c) { return c.name == names[i]; });
      if (isBody(cell)) {
        BodySpec b;
        if (!readBody(cells, cell, freqOf(cell), &b, &why_) || !bind(cells, b, *v)) return fail(std::string(why_));
        v->body = std::make_unique<render::Resonator>(b, rate);
        v->gain = static_cast<float>(BODY_LEVEL * (cell.param("gain") && cell.param("gain")->isNumber ? cell.param("gain")->number : 1));
        if (mixed && !shareOf(cells, names[i], *v)) return fail(std::string(why_));
        if (const double* q = b.written("lpq")) v->lpq = *q;
        if (b.written("lpf") || b.moved("lpf")) v->low = std::make_unique<render::Biquad>(render::Biquad::Lowpass);
        if (b.written("delay") || b.moved("delay") || b.written("delaytime")) {
          const double *time = b.written("delaytime"), *back = b.written("delayfeedback");
          v->echo = std::make_unique<render::Echo>(time ? *time : render::SHARED_ECHO_TIME, back ? *back : render::SHARED_ECHO_FEEDBACK, rate);
          if (time && !b.written("delay") && !b.moved("delay")) v->delay = static_cast<float>(render::OWN_ECHO_SEND);
        }
        if ((b.written("room") || b.moved("room")) && !room_) room_ = std::make_unique<render::Reverb>(rate);
        for (const auto& [k, x] : b.sound) v->set(k, x);
        v->key = notes[i];
        voices_.push_back(std::move(v));
        continue;
      }
      if (!press.press(cells, names[i], 0, &v->note, &v->spec, !mixed)) return fail(press.error());
      if (!v->synth.begin(v->spec, rate)) return fail("the renderer refused &" + names[i]);
      if (v->spec.blend) {  // (a blend's table is made by the first note that needs it: now, and the voice begun afresh)
        v->synth.press(v->note);
        v->synth.begin(v->spec, rate);
      }
      v->dry = true;
      for (const char* k : {"delay", "delaytime", "room"}) v->dry = v->dry && !v->spec.number(k) && !v->spec.moves(k);
      v->key = notes[i];
      v->interval = v->note.freq / (voices_.empty() ? v->note.freq : voices_[0]->note.freq);
      for (const auto& k : v->synth.knobs()) {
        bool known = false;
        for (const Knob& has : knobs_) known = known || has.name == k.first;
        if (!known && knobs_.size() < KNOBS) knobs_.push_back({k.first, static_cast<float>(k.second)});
      }
      voices_.push_back(std::move(v));
    }
    if (!couple(cells, names)) return fail(std::string(why_));
    order(cells);
    follow(true);
    why_.clear();
    return true;
  }
  const std::string& why() const { return why_; }
  // Whether begin() would play it, as far as reading it says: nothing is built (why() where not)
  bool check(const uint8_t* code, size_t size, const char* head = nullptr) {
    clear();
    Parser parser;
    std::vector<std::string> names;
    std::vector<int> notes;
    bool mixed = false;
    if (!read(code, size, head, parser, names, notes, mixed)) return false;
    for (const std::string& n : names) {
      const Cell& cell = *std::find_if(parser.cells.begin(), parser.cells.end(), [&](const Cell& c) { return c.name == n; });
      if (isBody(cell)) {
        BodySpec b;
        Voice v;
        if (!readBody(parser.cells, cell, freqOf(cell), &b, &why_) || !bind(parser.cells, b, v) || (mixed && !shareOf(parser.cells, n, v))) return fail(std::string(why_));
        continue;
      }
      Press press;
      Pressed note;
      VoiceSpec spec;
      if (!press.press(parser.cells, n, 0, &note, &spec, !mixed)) return fail(press.error());
    }
    why_.clear();
    return true;
  }

  bool kit() const { return kit_; }
  // Whether its resonators ring each other: all of them work then whatever is held, so letting a key go saves nothing
  bool coupled() const { return !links_.empty(); }
  // Other pitches for coupled resonators, where one of them has as many exciters as the tuning has tones: that one's tones
  // are those, and all of them `root` semitones up. Hands near them are lifted, whose tones are others now
  struct Tuning {
    static constexpr int TONES = 14;
    int8_t tone[TONES];  // semitones above the lowest, rising
  };
  void tune(const Tuning& t, int root) {
    const auto fits = [](const Voice& v) { return v.linked && v.body && v.body->exciters() == Tuning::TONES; };
    if (std::none_of(voices_.begin(), voices_.end(), [&](const auto& v) { return fits(*v); })) return;
    for (auto& v : voices_) {
      if (!v->linked) continue;
      for (size_t i = 0; i < v->body->exciters(); ++i) v->body->bow(i, 0);
      v->body->retune(fits(*v) ? t.tone : nullptr, root);
    }
  }
  bool wander = false;  // whether coupled resonators are struck in a new place each time (cells: always in the middle)
  int voices() const { return static_cast<int>(voices_.size()); }
  // The k-th note a kit answers to; -1 past its last, or where every note plays
  int kitNote(int k) const { return kit_ && k >= 0 && k < voices() ? voices_[static_cast<size_t>(k)]->key : -1; }

  // Its knobs in the order they are written, each with the number written for it (0 to 1 by cells' habit)
  int knobs() const { return static_cast<int>(knobs_.size()); }
  const char* knobName(int k) const { return k >= 0 && k < knobs() ? knobs_[static_cast<size_t>(k)].name.c_str() : ""; }
  float knobWritten(int k) const { return k >= 0 && k < knobs() ? knobs_[static_cast<size_t>(k)].written : 0; }
  // Knob k at `value` from the next frame, on every voice that has it
  void turn(int k, float value) {
    if (k < 0 || k >= knobs()) return;
    knobs_[static_cast<size_t>(k)].to = value, moving_ = true;
    for (auto& v : voices_)
      if (!v->body) v->synth.knob(knobs_[static_cast<size_t>(k)].name, value, v->seconds(rate_));
  }
  // Whether knob k moves resonators alone: they glide after it, so it may be turned as often as one likes, where a
  // voice's notes are laid again at every turn
  bool glides(int k) const {
    if (k < 0 || k >= knobs()) return false;
    for (const auto& v : voices_)
      if (!v->body && v->spec.knob(knobs_[static_cast<size_t>(k)].name)) return false;
    return true;
  }

  // A key: the voices it started, for release()
  struct Key {
    int id[VOICES] = {};  // (a resonator's: its exciter, from 1)
  };
  // `note` pressed at `velocity` (0 to 1); false where nothing answers to it
  bool press(int note, float velocity, Key* key) {
    *key = Key{};
    bool any = false;
    for (size_t i = 0; i < voices_.size(); ++i) {
      Voice& v = *voices_[i];
      if (kit_ && v.key != note) continue;
      if (v.body) {
        const size_t part = kit_ ? 0 : v.body->nearest(hz(note));
        v.body->bow(part, 0), v.body->damp(part, 0);
        v.body->strike(static_cast<long>(v.frames), part, wander && v.linked ? place() : 0.5, static_cast<double>(velocity) * velocity);
        key->id[i] = static_cast<int>(part) + 1;
        wake(v), any = true;
        continue;
      }
      // (pressed in place: a copy is its name and its tracks, dozens of allocations)
      v.note.at = v.seconds(rate_);
      v.note.level = static_cast<double>(velocity) * velocity;
      if (!kit_) v.note.freq = 440.0 * std::pow(2.0, (note - 69) / 12.0) * v.interval;
      key->id[i] = v.synth.press(v.note);
      v.awake = true, v.quiet = 0;
      any = any || key->id[i];
    }
    return any;
  }
  // `damped`: how firmly a finger stays on the resonator it struck, 0 (it rings on) to 1, until that is struck again
  void release(const Key& key, float damped = 0) {
    for (size_t i = 0; i < voices_.size(); ++i)
      if (key.id[i] && voices_[i]->body) voices_[i]->body->bow(static_cast<size_t>(key.id[i] - 1), 0), voices_[i]->body->damp(static_cast<size_t>(key.id[i] - 1), damped);
      else if (key.id[i]) voices_[i]->synth.release(key.id[i], voices_[i]->seconds(rate_));
  }
  // A key held at `pressure`, 0 to 1: a hand on the resonator it struck
  void lean(const Key& key, float pressure) {
    for (size_t i = 0; i < voices_.size(); ++i)
      if (key.id[i] && voices_[i]->body) voices_[i]->body->damp(static_cast<size_t>(key.id[i] - 1), (pressure - LEAN) / (1 - LEAN));
  }
  // A key held bowed, or blown, at `breath`, 0 to 1
  void breathe(const Key& key, float breath) {
    for (size_t i = 0; i < voices_.size(); ++i)
      if (key.id[i] && voices_[i]->body) {
        voices_[i]->body->bow(static_cast<size_t>(key.id[i] - 1), BOW * breath * breath);
        if (breath > 0) wake(*voices_[i]);
      }
  }
  // What a key struck damped for good: the resonator's exciter, until it is struck again
  void damp(const Key& key) {
    for (size_t i = 0; i < voices_.size(); ++i)
      if (key.id[i] && voices_[i]->body) voices_[i]->body->damp(static_cast<size_t>(key.id[i] - 1), 1);
  }
  // A hand by the key of `note`, not on it, 0 to 1 (about to touch): it bows a resonator, or blows it
  void near(int note, float proximity) {
    const float p = proximity <= EDGE ? 0 : (proximity - EDGE) / (1 - EDGE);
    for (auto& v : voices_) {
      if (!v->body || (kit_ && v->key != note)) continue;
      const size_t part = kit_ ? 0 : v->body->nearest(hz(note));
      v->body->bow(part, BOW * p * p);
      if (p > 0) v->body->damp(part, 0), wake(*v);
    }
  }
  // A key held pressed further: its notes at `gain` times their level (a board's build alone, MC_CELLS_FAST)
  void swell(const Key& key, float gain) {
    for (size_t i = 0; i < voices_.size(); ++i)
      if (key.id[i] && !voices_[i]->body) voices_[i]->synth.swell(key.id[i], gain);
  }
  // Every note bent by `semitones`; at most `most` notes a voice, the oldest tails beyond faded over `fade` seconds
  // (a board's build alone, MC_CELLS_FAST)
  void bend(float semitones) {
    for (auto& v : voices_) v->synth.bend(semitones);
  }
  void choke(size_t most, double fade) {
    for (auto& v : voices_)
      if (!v->body) v->synth.choke(most, fade);
      else if (!most) v->body->hush();
  }
  // Notes sounding, a layered key's once a voice
  int sounding() const {
    int n = 0;
    for (const auto& v : voices_) n += static_cast<int>(v->synth.sounding());
    return n;
  }
  int awake() const {
    int n = 0;
    for (const auto& v : voices_) n += v->awake;
    return n + roomAwake_;
  }

  // `n` frames (at most MAX_BLOCK), mono, written to `out`
  MC_CELLS_HOT_CODE void render(float* __restrict out, size_t n) {
    for (size_t i = 0; i < n; ++i) out[i] = 0;
    if (moving_) follow(false, n);
    // (each hears the other as it was before either moves on: a coupling's delay is longer than a block)
    for (const Link& l : links_) {
      Voice &a = *voices_[l.a], &b = *voices_[l.b];
      if (!a.awake) continue;
      if (l.firstB) std::fill(b.ext, b.ext + n, 0.0f);
      if (l.firstA) std::fill(a.ext, a.ext + n, 0.0f);
      a.body->coupled.add(b.ext, l.k, n), b.body->coupled.add(a.ext, l.k, n);
    }
    for (auto& p : voices_) {
      Voice& v = *p;
      if (!v.awake) continue;
      if (v.body) sound(v, n);
      else v.synth.render(scratch_, static_cast<long>(n));
      v.frames += n;
      float peak = 0;
      for (size_t i = 0; i < n; ++i) {
        const float x = scratch_[i];
        out[i] += x;
        const float a = x < 0 ? -x : x;
        if (a > peak) peak = a;
      }
      if (v.body && room_ && v.room > 0 && peak >= AUDIBLE) roomAwake_ = true, roomQuiet_ = 0;
      v.quiet = peak < AUDIBLE && !(v.body ? v.body->bowed() : v.synth.sounding()) ? v.quiet + static_cast<uint32_t>(n) : 0;
      if (v.quiet > (v.dry ? DRY_SILENCE : SILENCE) * rate_ && !(v.linked && othersRing(v))) v.awake = false;
      if (!v.body && v.frames - v.forgot > FORGET_GAP * rate_) v.synth.forget(), v.forgot = v.frames;
    }
    if (roomAwake_) {
      float peak = 0;
      for (size_t at = 0; at < n; at += PART) {
        const size_t m = std::min(PART, n - at);
        render::real wet[PART];
        for (size_t i = 0; i < m; ++i) room_->input[i] = toRoom_[at + i], toRoom_[at + i] = 0;
        room_->run(0, static_cast<long>(m), 0, wet, nullptr);
        for (size_t i = 0; i < m; ++i) {
          const float x = static_cast<float>(wet[i]);
          out[at + i] += x, peak = std::max(peak, std::fabs(x));
        }
      }
      roomQuiet_ = peak < AUDIBLE ? roomQuiet_ + static_cast<uint32_t>(n) : 0;
      if (roomQuiet_ > SILENCE * rate_) roomAwake_ = false;
    }
  }

  // The tables its notes from MIDI `lo` to `hi` read moved to fast memory (render::Synth::warm), once it has begun, but
  // for the built-in waves in `played`, which another reads now (their waves()); bytes moved (a board's build alone)
  size_t warm(int lo, int hi, bool (*isFast)(const void*), uint32_t played = 0) {
    size_t moved = 0;
#if MC_CELLS_FAST
    for (auto& v : voices_) {
      if (v->body || (!v->spec.braided && waveBit(v->spec.source) & played)) continue;
      const double a = kit_ ? v->note.freq : hz(lo) * v->interval, b = kit_ ? v->note.freq : hz(hi) * v->interval;
      moved += v->synth.warm(a, b, isFast);
    }
#else
    (void)lo, (void)hi, (void)isFast, (void)played;
#endif
    return moved;
  }
  // The built-in waves its voices sound, a bit each (1 << render::Builtin): what a device cools when it lets it go
  uint32_t waves() const {
    uint32_t w = 0;
    for (const auto& v : voices_) {
      if (v->body) continue;
      if (!v->spec.braided) w |= waveBit(v->spec.source);
      if (v->spec.blend) w |= waveBit(v->spec.to);
      for (const auto& m : v->spec.fm) w |= waveBit(m.source);
    }
    return w;
  }

  // The most notes one of its voices sounds
  int deepest() const {
    size_t n = 0;
    for (const auto& v : voices_) n = v->synth.sounding() > n ? v->synth.sounding() : n;
    return static_cast<int>(n);
  }

private:
  static uint32_t waveBit(VoiceSpec::Source s) { return s >= VoiceSpec::White ? 0u : 1u << static_cast<int>(s); }  // (in Builtin's order)
  struct Voice {
    render::Synth synth;
    Pressed note;
    VoiceSpec spec;
    std::unique_ptr<render::Resonator> body;  // a resonator, in the synth's place
    float gain = 0, level = 0;  // (a resonator's: as built, and with its share of the mix)
    // a resonator's: what moves it, each a value its knobs give; its share of a mix, by numbers and by knobs; its low-pass,
    // its echo, and what it sends to that and to the room; what the one coupled to it lends it this block
    struct Moved {
      std::string key;
      BodySpec::Move by;
      std::vector<int> knobs;
    };
    std::vector<Moved> moved;
    std::vector<int> shares;
    float share = 1, lpf = 20000, lpq = 1, delay = 0, room = 0;
    std::unique_ptr<render::Biquad> low;
    std::unique_ptr<render::Echo> echo;
    bool linked = false;
    float ext[MAX_BLOCK] = {};
    void set(const std::string& k, double x) {
      if (k == "lpf") lpf = static_cast<float>(x);
      else if (k == "lpq") lpq = static_cast<float>(x);
      else if (k == "delay") delay = static_cast<float>(x);
      else if (k == "room") room = static_cast<float>(x);
      else if (!body) return;
      else if (k == "loop") body->tune(x);
      else if (k == "ring") body->ring(x);
      else if (k == "hard") body->hard(x);
    }
    int key = -1;  // a kit member's note
    double interval = 1;
    uint64_t frames = 0, forgot = 0;
    uint32_t quiet = 0;
    bool awake = false;
    bool dry = false;  // a synth with no echo and no room: silent once its notes are
    double seconds(double rate) const { return static_cast<double>(frames) / rate; }
  };
  struct Knob {
    std::string name;
    float written;
    float to = written, now = written;  // where a resonator's is turned to, and is on its way there
  };
  struct Link {
    size_t a, b;
    float k;
    bool firstA, firstB;  // of the links that drive it: what it was lent the block before is overwritten
  };

  std::vector<std::unique_ptr<Voice>> voices_;
  std::vector<Knob> knobs_;
  std::string why_;
  double rate_ = 48000;
  bool kit_ = false;
  float scratch_[MAX_BLOCK] = {};
  std::vector<Link> links_;
  std::unique_ptr<render::Reverb> room_;  // the resonators'
  static constexpr size_t PART = static_cast<size_t>(render::BLOCK);  // the frames an echo or the room takes at once
  float toRoom_[MAX_BLOCK] = {};
  bool roomAwake_ = false, moving_ = false;
  uint32_t roomQuiet_ = 0;
  float place_ = 0.5f;

  // Where coupled resonators are struck: never twice in one place, so each strike brings out other modes
  double place() {
    place_ += 0.618034f;
    if (place_ >= 1) place_ -= 1;
    return 0.15 + 0.7 * static_cast<double>(place_);
  }

  void clear() { voices_.clear(), knobs_.clear(), links_.clear(), room_.reset(), roomAwake_ = moving_ = false; }
  // A voice sounds again; one coupled wakes with those it is coupled to, or its motion would be read stale
  void wake(Voice& v) {
    v.awake = true, v.quiet = 0;
    if (v.linked)
      for (auto& o : voices_)
        if (o->linked) o->awake = true;
  }
  bool othersRing(const Voice& v) const {
    for (const auto& o : voices_)
      if (o->linked && o.get() != &v && o->quiet <= SILENCE * rate_) return true;
    return false;
  }
  // A knob: a cell of one number and no clock, no voice (decision 123); its place in knobs_, -1 where it is none
  int knobOf(const std::vector<Cell>& cells, const std::string& name) {
    for (size_t k = 0; k < knobs_.size(); ++k)
      if (knobs_[k].name == name) return static_cast<int>(k);
    for (const Cell& c : cells)
      if (c.name == name && !hasSource(c) && !c.hasStep && c.braid.size() == 1 && c.braid[0].kind == Atom::Note && knobs_.size() < KNOBS) {
        const float at = static_cast<float>(c.braid[0].value);
        knobs_.push_back({name, at});
        return static_cast<int>(knobs_.size()) - 1;
      }
    return -1;
  }
  bool bind(const std::vector<Cell>& cells, const BodySpec& b, Voice& v) {
    for (const BodySpec::Move& m : b.moves) {
      v.moved.push_back({m.key, m, {}});
      for (const std::string& name : m.knobs) {
        const int k = knobOf(cells, name);
        if (k < 0) return why_ = "&" + b.name + " " + m.key + "= moved by &" + name + ": only a knob, a cell of one number, moves a resonator yet (" + std::to_string(KNOBS) + " at most)", false;
        v.moved.back().knobs.push_back(k);
      }
    }
    return true;
  }
  // What a resonator is multiplied by in the mix it is played in, `[&chamber * .5, &hull * &shell]`
  bool shareOf(const std::vector<Cell>& cells, const std::string& name, Voice& v) {
    for (const Cell& c : cells)
      for (const Atom& a : c.braid) {
        if (a.kind != Atom::Mix) continue;
        for (const auto& expr : a.exprs) {
          if (std::none_of(expr.begin(), expr.end(), [&](const Factor& f) { return f.isRef && f.ref.name == name; })) continue;
          for (const Factor& f : expr) {
            if (!f.isRef) v.share *= static_cast<float>(f.value);
            else if (f.ref.name != name) {
              const int k = knobOf(cells, f.ref.name);
              if (k < 0) return why_ = "&" + name + " * &" + f.ref.name + ": only a knob sets a resonator's share of a mix yet", false;
              v.shares.push_back(k);
            }
          }
          return true;
        }
      }
    return true;
  }
  bool couple(const std::vector<Cell>& cells, const std::vector<std::string>& names) {
    std::vector<bool> lent(names.size(), false);
    for (size_t i = 0; i < names.size(); ++i) {
      const Cell& c = *std::find_if(cells.begin(), cells.end(), [&](const Cell& x) { return x.name == names[i]; });
      const Value* to = isBody(c) ? c.param("couple") : nullptr;
      if (!to) continue;
      const size_t o = static_cast<size_t>(std::find(names.begin(), names.end(), to->text) - names.begin());
      if (o == names.size() || o == i || !voices_[o]->body) return why_ = "&" + c.name + ": couple=&" + to->text + " is no resonator of the instrument", false;
      const Value* k = c.param("coupling");
      links_.push_back({i, o, static_cast<float>(k && k->isNumber ? std::min(0.2, std::max(0.0, k->number)) : 0.02), !lent[i], !lent[o]});
      lent[i] = lent[o] = true;
      for (size_t v : {i, o}) voices_[v]->linked = true, voices_[v]->body->link();
    }
    return true;
  }
  // The knobs in the order their cells are written, where a resonator has any
  void order(const std::vector<Cell>& cells) {
    if (std::none_of(voices_.begin(), voices_.end(), [](const auto& v) { return !v->moved.empty() || !v->shares.empty(); })) return;
    std::vector<Knob> now;
    std::vector<int> to(knobs_.size(), 0);
    for (const Cell& c : cells)
      for (size_t k = 0; k < knobs_.size(); ++k)
        if (knobs_[k].name == c.name) to[k] = static_cast<int>(now.size()), now.push_back(knobs_[k]);
    knobs_ = std::move(now);
    for (auto& v : voices_) {
      for (auto& m : v->moved)
        for (int& k : m.knobs) k = to[static_cast<size_t>(k)];
      for (int& k : v->shares) k = to[static_cast<size_t>(k)];
    }
  }
  // The resonators where their knobs are now, `n` frames on; `all`: as written, at once
  void follow(bool all, size_t n = 0) {
    uint32_t moved = 0;
    moving_ = false;
    const float share = 1 - std::exp(-static_cast<float>(n) / (GLIDE * static_cast<float>(rate_)));
    for (size_t k = 0; k < knobs_.size(); ++k) {
      Knob& b = knobs_[k];
      if (!all && b.now == b.to) continue;
      b.now = all || std::fabs(b.to - b.now) < 1e-4f ? b.to : b.now + share * (b.to - b.now);
      moved |= 1u << k, moving_ = moving_ || b.now != b.to;
    }
    const auto product = [&](const std::vector<int>& of, bool& any) {
      double x = 1;
      any = all;
      for (int k : of) x *= knobs_[static_cast<size_t>(k)].now, any = any || (moved >> k & 1);
      return x;
    };
    for (auto& v : voices_) {
      if (!v->body) continue;
      bool any;
      for (const auto& m : v->moved)
        if (const double x = product(m.knobs, any); any) v->set(m.key, m.by.at(x));
      v->level = v->gain * v->share * static_cast<float>(product(v->shares, any));
    }
  }
  // A resonator's `n` frames into scratch_: its low-pass, its level, then its echo, and what it sends to the room
  MC_CELLS_HOT_CODE void sound(Voice& v, size_t n) {
    v.body->render(scratch_, n, static_cast<long>(v.frames), v.linked ? v.ext : nullptr);
    if (v.low) {
      v.low->set(v.lpf, v.lpq, rate_);
      for (size_t i = 0; i < n; ++i) scratch_[i] = static_cast<float>(v.low->run(scratch_[i]));
    }
    for (size_t i = 0; i < n; ++i) scratch_[i] *= v.level;
    if (room_ && v.room > 0)
      for (size_t i = 0; i < n; ++i) toRoom_[i] += v.room * scratch_[i];
    if (!v.echo) return;
    for (size_t at = 0; at < n; at += PART) {
      const size_t m = std::min(PART, n - at);
      render::real wet[PART];
      for (size_t i = 0; i < m; ++i) v.echo->input[i] = v.delay * scratch_[at + i];
      v.echo->run(0, static_cast<long>(m), 0, wet, nullptr);
      for (size_t i = 0; i < m; ++i) scratch_[at + i] += static_cast<float>(wet[i]);
    }
  }

  // The bytecode's cells, and which of its voices a key plays, each with its drum note
  bool read(const uint8_t* code, size_t size, const char* head, Parser& parser, std::vector<std::string>& names, std::vector<int>& notes, bool& mixed) {
    kit_ = false;
    bytecode::Bytecode b;
    if (!b.read(code, size)) return fail(b.error());
    if (!parser.parse(b)) return fail(parser.error());
    const std::vector<Cell>& cells = parser.cells;
    if (!head)
      for (const Cell& c : cells) kit_ = kit_ || (hasSource(c) && c.drumNote >= 0);
    if (kit_) {
      bool taken[128] = {};
      for (const Cell& c : cells)
        if (hasSource(c)) {
          names.push_back(c.name), notes.push_back(c.drumNote);
          if (c.drumNote >= 0 && c.drumNote < 128) taken[c.drumNote] = true;
        }
      int next = 36;
      for (int& n : notes) {
        if (n >= 0) continue;
        while (next < 128 && taken[next]) ++next;
        if (next < 128) n = next, taken[next] = true;
      }
    } else {
      const Cell* first = nullptr;
      for (const Cell& c : cells)
        if (head ? c.name == head : (hasSource(c) || !mixOf(cells, c).empty())) {
          first = &c;
          break;
        }
      if (!first) return fail(head ? std::string("no &") + head + " in it" : std::string("no voice in it"));
      names = mixOf(cells, *first);
      mixed = !names.empty();
      if (!mixed) names.push_back(first->name);
      notes.assign(names.size(), -1);
    }
    if (names.size() > VOICES) return fail(std::to_string(names.size()) + " voices, and at most " + std::to_string(VOICES) + " are played");
    return true;
  }
  bool fail(const std::string& why) {
    why_ = why;
    clear();
    return false;
  }
  static double hz(double note) { return 440.0 * std::exp2(static_cast<render::real>((note - 69) / 12.0)); }
  static bool hasSource(const Cell& c) { return c.param("s") || c.paramCell("s") || isBody(c); }
  static double freqOf(const Cell& c) { return c.hasStep && c.step.whole && c.step.kind == Step::Rate ? c.step.perSecond : DEFAULT_FREQ; }
  // The voices a cell mixes; none where it is no mix of voices
  static std::vector<std::string> mixOf(const std::vector<Cell>& cells, const Cell& c) {
    std::vector<std::string> out;
    for (const Atom& a : c.braid) {
      if (a.kind != Atom::Mix) continue;
      for (const auto& expr : a.exprs)
        for (const Factor& f : expr)
          if (f.isRef)
            for (const Cell& v : cells)
              if (v.name == f.ref.name && hasSource(v)) out.push_back(v.name);
    }
    return out;
  }
};

// The built-in waves in `waves` (Instrument::waves) moved out of fast memory, where the board's allocator now puts a
// copy elsewhere (rt/place.h: `keep` at its most): the next instrument's tables find the room this one's had. Only waves
// that nothing plays; bytes moved.
inline size_t cool(uint32_t waves, bool (*isFast)(const void*)) {
  size_t moved = 0;
  for (int i = 0; i < 4; ++i) {
    if (!(waves >> i & 1)) continue;
    for (auto& t : const_cast<render::Wave&>(render::builtinWave(static_cast<render::Builtin>(i))).tables) {
      if (t.empty() || !isFast(t.data())) continue;
      auto copy = t;
      if (isFast(copy.data())) continue;
      t.swap(copy);
      moved += t.size() * sizeof(t[0]);
    }
  }
  return moved;
}

}  // namespace mc::cells
