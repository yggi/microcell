// A key pressed into a parsed core (yggi/microcell#62, step 3): what the note it starts is, as cells' `pressedNote` lays it
// (realize.ts), and what the voice it sounds on is, as cells' renderer builds one (render.ts `voiceOf`). Profile 0: a voice
// of a built-in wave or a noise, its frequency from `loop=` (a rate or a note's name), its gain and the mix it is heard in,
// its envelope (an adsr cell, a slot of it moved by cells read at the note's start), and its moving parameters, each a
// track over the note: its range times its factors (a cell of one number, a style's slot, a ramp on a clock), or an
// envelope from the range's bottom where a factor is an adsr cell. What it doesn't read it refuses, naming it.
//
// Written from yggi/cells src/engine/realize.ts (pressedNote, voiceGain), series.ts (paramTracks, levelSeries,
// rampedSeries, valueThen) and program.ts (noteFrequency) @ v0.37.2; cells is MIT.
#pragma once

#include <algorithm>
#include <cmath>
#include <map>
#include <string>
#include <utility>
#include <vector>

#include "instruments.h"
#include "parser.h"
#include "wave.h"

namespace mc::cells {

// A note held by a key lasts this long until it is let go (realize.ts HELD, seconds).
constexpr double HELD = 600;
// A voice that gives no pitch sounds this (program.ts DEFAULT_FREQ, Hz).
constexpr double DEFAULT_FREQ = 261.63;
// C4, a key's 0 when the key is a number of semitones (realize.ts C4).
constexpr double C4 = 261.6255653005986;

struct Adsr {
  double attack = 0.005, decay = 0.1, sustain = 1, release = 0.05;  // render.ts DEFAULT_ENV
};

// A parameter over one note: points (held, or a ramp to the next), or an envelope from `from` to `peak` and down to its
// sustain's share, released after the note (series.ts ParamTrack).
struct Track {
  struct Point {
    double at, value;
    bool ramp;
  };
  enum Kind : uint8_t { Points, Env };
  Kind kind = Points;
  std::vector<Point> points;
  double from = 0, peak = 0;
  Adsr env;
  // The track with each knob written 0 read at 1 (decision 123, #1096): what a turn of that knob scales; none (empty)
  // where no factor is such a knob.
  std::vector<Track> unit;
};

// The note a key starts (realize.ts Played, what a key's note uses of it).
struct Pressed {
  std::string voice;
  double at = 0, dur = HELD;
  bool held = true;  // a key's note, held until let go; a oneshot= voice's is a hit, its attack and decay
  double freq = 0;
  double gains[2] = {1, 1};
  double level = 1;  // its velocity, squared
  bool hasEnv = false;
  Adsr env;
  // What bends it after its start, in cents from its pitch there (a pitch sum's held terms moving under it): each
  // set where it falls, or ramped to from the one before
  struct Bend {
    double at = 0, cents = 0;
    bool ramp = false;
  };
  std::vector<Bend> bends;
  // Its level after its start, where a level line steps under it (realize.ts levels past the first): each set where
  // it falls (a 4 ms glide, render.ts), or ramped to from the one before
  struct Level {
    double at = 0, level = 1;
    bool ramp = false;
  };
  std::vector<Level> levels;
  std::vector<std::pair<std::string, Track>> params;
  const Track* param(const std::string& key) const {
    for (const auto& [k, t] : params)
      if (k == key) return &t;
    return nullptr;
  }
};

// What a voice is, for the renderer: its source, its parameters as written (numbers), which it moves, its seed.
struct VoiceSpec {
  enum Source : uint8_t { Sine, Triangle, Sawtooth, Square, White, Pink, Brown };
  enum Model : uint8_t { Biquad12, Ladder, Biquad24 };  // ftype=: 12db, ladder, 24db
  // A modulator of its frequency (fm=), and that one's own, five deep at most: its wave, its ratio to the carrier's
  // note, and the index= of the cell that names it.
  struct Modulator {
    Source source = Sine;
    double ratio = 1, index = 1;
  };
  std::string name;
  Source source = Sine;
  bool blend = false;  // s=a..b * &x: from `source` to `to` by the note's share
  Source to = Sine;
  std::vector<std::pair<std::string, double>> numbers;  // its parameters written as numbers
  std::vector<std::pair<std::string, double>> moving;   // its parameters moved by cells, each its range's bottom (NaN: no range)
  long seed = 0;
  bool seeded = false;  // seed= written
  std::string place;    // a noise of no seed=: where its grains are thrown from (drawkey.h noisePlaces)
  // a voice of no s=: its braid is its waveform (wave.h), these its cosine and sine terms by harmonic
  bool braided = false;
  std::vector<double> real, imag;
  Model model = Biquad12;
  std::vector<Modulator> fm;
  // Its knobs (decision 123): a cell of one number that multiplies a ranged filter's or send's parameter, which a turn
  // moves live. Each parameter it moves: its range's bottom, its factors (the cells' names), whether a knob written 0
  // is one (then its notes carry a `unit` track).
  struct Knobbed {
    std::string key;
    double lo;
    std::vector<std::string> factors;
    bool unit;
  };
  std::vector<Knobbed> knobbed;
  std::vector<std::pair<std::string, double>> knobs;  // each knob and its number as written
  const Knobbed* knobbedOf(const std::string& key) const {
    for (const auto& k : knobbed)
      if (k.key == key) return &k;
    return nullptr;
  }
  const double* knob(const std::string& cell) const {
    for (const auto& [k, v] : knobs)
      if (k == cell) return &v;
    return nullptr;
  }
  bool noise() const { return source >= White; }
  const double* number(const std::string& key) const {
    for (const auto& [k, v] : numbers)
      if (k == key) return &v;
    return nullptr;
  }
  const double* moves(const std::string& key) const {
    for (const auto& [k, lo] : moving)
      if (k == key) return &lo;
    return nullptr;
  }
};

class Press {
 public:
  // The note `voice` starts when its key is pressed at `at` (seconds), its own pitch (a key of no number, the voice's
  // 0), and the voice. `byHand`: as a host plays an instrument by hand, the voice at its own level (cells' native vectors
  // press it so, on a card of their own); else as the core alone hears it, in the first mix that plays it. False and
  // `error()` where it can't.
  bool press(const std::vector<Cell>& cells, const std::string& voice, double at, Pressed* note, VoiceSpec* spec, bool byHand = true, double velocity = 1) {
    cells_ = &cells;
    error_.clear();
    const Cell* c = find(voice);
    if (!c || !isVoice(*c)) return fail("&" + voice + " is no voice of this piece");
    // (what it takes from the instruments it plays only through, decision 067: their filters and sends as its own)
    if (!instruments::inherited(cells, *c).empty()) {
      played_ = instruments::asPlayed(cells, *c);
      c = &played_;
    }
    if (!(velocity >= 0 && velocity <= 1)) return fail("a velocity is 0 to 1");
    *note = Pressed{};
    note->voice = voice;
    note->at = at;
    // its pitch: loop= a rate (a lap a second at its 0) or a note's name
    note->freq = DEFAULT_FREQ;
    if (c->hasStep && c->step.whole && c->step.kind == Step::Rate) note->freq = c->step.perSecond;
    else if (c->hasStep && c->step.whole && c->step.kind == Step::Env) {
      double hz;
      if (!noteFrequency(c->step.name, &hz)) return fail("loop=" + c->step.name + " is no note's name");
      note->freq = hz;
    }
    // its gain: gain= times the mix it is heard in (the first that plays it)
    double k = 1;
    if (const Value* g = c->param("gain"); g && g->isNumber) k = g->number;
    double heard = byHand ? 1 : mixWeight(voice, 0);
    if (!ok()) return false;
    // (its pan=, as program.ts balance lays it: full on the near side, the far side down to 0)
    double bl = 1, br = 1;
    if (const Value* pan = c->param("pan"); pan && pan->isNumber) {
      const double p = std::min(1.0, std::max(0.0, pan->number));
      bl = std::min(1.0, 2 * (1 - p));
      br = std::min(1.0, 2 * p);
    }
    note->gains[0] = heard * bl * k;
    note->gains[1] = heard * br * k;
    note->level = velocity * velocity;
    // its envelope
    if (c->hasEnv) {
      if (!adsrOf(c->env, at, &note->env)) return false;
      note->hasEnv = true;
    }
    // a oneshot voice's key strikes a hit: its attack and decay, not held
    if (c->oneshot) {
      note->held = false;
      note->dur = note->hasEnv ? note->env.attack + note->env.decay : Adsr{}.attack + Adsr{}.decay;
    }
    // its moving parameters (where a planner lays them, its own)
    for (const auto& [key, pc] : c->paramCells) {
      if (planned_) break;
      if (sentParam(key)) continue;
      Track t;
      if (!track(pc, at, at + note->dur, &t, false)) return false;
      if (turnable(*c, key, pc) && zeroKnob(pc)) {
        Track u;
        if (!track(pc, at, at + note->dur, &u, true)) return false;
        t.unit.push_back(std::move(u));
      }
      note->params.emplace_back(key, t);
    }
    return specOf(*c, spec);
  }

  const std::string& error() const { return error_; }
  // A note pressed for its voice alone, its moving parameters laid by a planner (live.h): not worked out here.
  void planned(bool on) { planned_ = on; }

  // The places of a piece's noise voices of no seed= (drawkey.h noisePlaces), which a voice's spec then carries; null:
  // such a voice is refused, as an instrument pressed alone has no piece to be keyed in.
  void places(const std::map<std::string, std::string>* p) { places_ = p; }

  // A note's name in concert pitch, A4 440 (program.ts noteFrequency): C4, F#2, Bb-1.
  static bool noteFrequency(const std::string& name, double* hz) {
    static const int LETTERS[7] = {0, 2, -9, -7, -5, -4, -2};  // A B C D E F G, from A
    if (name.empty() || name[0] < 'A' || name[0] > 'G') return false;
    size_t i = 1;
    int semis = LETTERS[name[0] - 'A'];
    if (i < name.size() && (name[i] == '#' || name[i] == 'b')) semis += name[i++] == '#' ? 1 : -1;
    if (i >= name.size()) return false;
    bool negative = name[i] == '-';
    if (negative) i++;
    if (i >= name.size()) return false;
    int octave = 0;
    for (; i < name.size(); i++) {
      if (name[i] < '0' || name[i] > '9') return false;
      octave = octave * 10 + (name[i] - '0');
    }
    if (negative) octave = -octave;
    *hz = 440 * std::pow(2.0, (semis + 12 * (octave - 4)) / 12.0);
    return true;
  }

 private:
  // ---- the cells

  const Cell* find(const std::string& name) const {
    for (const Cell& c : *cells_)
      if (c.name == name) return &c;
    return nullptr;
  }
  // (a cell with s=, or a cell looped at audio rate, loop=: its braid its waveform)
  static bool isVoice(const Cell& c) { return c.param("s") || c.paramCell("s") || ((c.map.empty() || (c.map == "lin" && c.hasEnv)) && c.hasStep && c.step.whole && c.step.kind == Step::Rate); }
  bool ok() const { return error_.empty(); }
  bool fail(const std::string& why) {
    if (error_.empty()) error_ = why;
    return false;
  }

  // The weight of the first mix that plays `voice` (`&keys [&a * .5, &b * .2]`), times the mixes that play that one; 1
  // where none does.
  double mixWeight(const std::string& voice, int depth) {
    if (depth > 8) return 1;
    for (const Cell& c : *cells_)
      for (const Atom& a : c.braid) {
        if (a.kind != Atom::Mix) continue;
        for (const auto& expr : a.exprs) {
          bool plays = false;
          for (const Factor& f : expr) plays = plays || (f.isRef && f.ref.name == voice);
          if (!plays) continue;
          double w = 1;
          for (const Factor& f : expr) {
            if (!f.isRef) w *= f.value;
            else if (f.ref.name != voice) {
              fail("a mix's product of two cells, &" + voice + " * &" + f.ref.name + ", is not profile 0");
              return 1;
            }
          }
          return w * mixWeight(c.name, depth + 1);
        }
      }
    return 1;
  }

  // ---- a factor of a moving parameter: a level over the note

  struct Level {
    double at, level;
    bool ramp;
  };

  // A factor's levels over [from, to), or an adsr cell's envelope (`env`).
  bool levels(const Ref& r, double from, double to, std::vector<Level>* out, const Cell** adsr) {
    *adsr = nullptr;
    out->clear();
    const Cell* c = find(r.name);
    if (!c) return fail("&" + r.name + " is no cell of this piece");
    // (a cell of style=&x: its slots are that style's, held, styles.ts)
    if (c->hasStyleRange) return fail("&" + r.name + ": a range of styles is laid by the planner, not pressed");
    if (c->hasStyle)
      if (const Cell* s = find(c->style.name); s && s->map == "style") c = s;
    if (c->map == "adsr" && r.slot.empty()) {
      *adsr = c;
      return true;
    }
    if (c->map == "style") {
      static const char* AXES[4] = {"sync", "harm", "bite", "mood"};
      for (int i = 0; i < 4; i++)
        if (r.slot == AXES[i]) {
          if (static_cast<int>(c->braid.size()) <= i) return fail("&" + r.name + " has no " + r.slot);
          out->push_back({from, std::max(0.0, c->braid[i].value), false});
          return true;
        }
      return fail("&" + r.name + "[" + r.slot + "] is no axis of a style");
    }
    if (!r.slot.empty()) return fail("&" + r.name + "[" + r.slot + "]: a slot of a cell that isn't a style");
    if (!c->map.empty() && c->map != "lin") return fail("&" + r.name + " map=" + c->map + " as a factor is not profile 0");
    std::vector<double> values;
    for (const Atom& a : c->braid) {
      if (a.kind != Atom::Note) return fail("&" + r.name + ": a factor of rests or mixes is not profile 0");
      values.push_back(a.value);
    }
    if (values.empty()) {
      out->push_back({from, 0, false});
      return true;
    }
    if (!c->hasStep) {
      out->push_back({from, std::max(0.0, values[0]), false});
      return true;
    }
    if (c->step.kind != Step::Rate || !(c->step.perSecond > 0)) return fail("&" + r.name + ": a clock other than a rate is not profile 0");
    if (c->map != "lin") return fail("&" + r.name + ": a stepped factor on a clock is not profile 0 yet");
    ramped(values, c->step.whole ? c->step.perSecond * values.size() : c->step.perSecond, c->edge, from, to, out);
    return true;
  }

  // series.ts rampedSeries for a ramp of `v` on a steady clock of `rate` steps a second: its value where the note starts,
  // each step's start inside it, and its value just before the note's end.
  static void ramped(const std::vector<double>& v, double rate, bool edge, double from, double to, std::vector<Level>* out) {
    const double TINY = 1e-9;
    const size_t n = v.size();
    const double period = static_cast<double>(n);
    auto val = [&](size_t i) { return std::max(0.0, v[i]); };
    auto valueAt = [&](double c) {
      const double lap = std::floor(c / period);
      const double local = c - lap * period;
      size_t i = static_cast<size_t>(std::min(period - 1, std::floor(local + TINY)));
      const double va = val(i);
      const bool last = i == n - 1;
      if (last && edge) return va;
      const double vb = val(last ? 0 : i + 1);
      return va + (vb - va) * (local - static_cast<double>(i));
    };
    const double c0 = std::max(0.0, from) * rate, c1 = std::max(0.0, to) * rate;
    out->push_back({from, valueAt(c0), false});
    for (double lap = std::floor(c0 / period); lap * period < c1; lap++)
      for (size_t k = 0; k < n; k++) {
        const double c = lap * period + static_cast<double>(k);
        if (c > c0 + TINY && c < c1 - TINY) out->push_back({c / rate, val(k), !edge || k != 0});
      }
    out->push_back({to, valueAt(c1 - 1e-6), true});
  }

  // series.ts valueThen
  static double valueThen(const std::vector<Level>& s, double time) {
    const double TINY = 1e-9;
    size_t i = 0;
    for (size_t k = 0; k < s.size(); k++)
      if (s[k].at <= time + TINY) i = k;
    if (i + 1 >= s.size() || !s[i + 1].ramp || std::fabs(s[i].at - time) < TINY) return s[i].level;
    return s[i].level + (s[i + 1].level - s[i].level) * (time - s[i].at) / std::max(TINY, s[i + 1].at - s[i].at);
  }

  // series.ts paramTracks: a moving parameter over [from, to).
  // `ones`: each knob written 0 read as 1, for a track's `unit`.
  bool track(const ParamCell& pc, double from, double to, Track* t, bool ones) {
    std::vector<std::vector<Level>> series;
    const Cell* env = nullptr;
    for (const Ref& r : pc.factors) {
      std::vector<Level> s;
      const Cell* adsr;
      if (!levels(r, from, to, &s, &adsr)) return false;
      if (adsr) {
        if (env) return fail("two envelopes in one parameter's product");
        env = adsr;
      } else if (!(ones && r.slot.empty() && knobZero(r.name))) series.push_back(std::move(s));
    }
    auto scaled = [&](double x) { return pc.hasRange ? pc.lo + (pc.hi - pc.lo) * x : x; };
    auto product = [&](double time) {
      double p = 1;
      for (const auto& s : series) p *= valueThen(s, time);
      return p;
    };
    if (env) {
      if (!pc.hasRange) return fail("an envelope moving a parameter with no range");
      t->kind = Track::Env;
      t->from = pc.lo;
      t->peak = scaled(product(from));
      return adsrOf(Ref{env->name, "", 0, {}, ""}, from, &t->env);
    }
    std::vector<double> times;
    for (const auto& s : series)
      for (const Level& l : s) times.push_back(l.at);
    std::sort(times.begin(), times.end());
    times.erase(std::unique(times.begin(), times.end()), times.end());
    if (times.empty()) times.push_back(from);
    t->kind = Track::Points;
    for (double time : times) {
      bool ramp = false;
      for (const auto& s : series)
        for (const Level& l : s) ramp = ramp || (l.ramp && std::fabs(l.at - time) < 1e-9);
      t->points.push_back({time, scaled(product(time)), ramp});
    }
    return true;
  }

  // ---- knobs (decision 123)

  // series.ts knobNumber: a cell of one number, no voice, no clock (a template's parameter); NaN where it isn't one.
  double knobNumber(const std::string& name) const {
    const Cell* c = find(name);
    if (!c || isVoice(*c) || c->hasStep || c->braid.size() != 1 || c->braid[0].kind != Atom::Note) return NAN;
    return std::isfinite(c->braid[0].value) ? c->braid[0].value : NAN;
  }
  bool knobZero(const std::string& name) const { return knobNumber(name) == 0; }
  // A parameter a renderer turns a knob on (realize.ts KNOBBED): a filter's or a send's, with a range.
  static bool turnable(const Cell&, const std::string& key, const ParamCell& pc) {
    static const char* KEYS[] = {"lpf", "lpq", "hpf", "hpq", "bpf", "bpq", "delay", "room"};
    if (!pc.hasRange) return false;
    for (const char* k : KEYS)
      if (key == k) return true;
    return false;
  }
  bool zeroKnob(const ParamCell& pc) const {
    for (const Ref& r : pc.factors)
      if (r.slot.empty() && knobZero(r.name)) return true;
    return false;
  }

  // An adsr cell's slots at `at`: each as written, or a moving one read there (series.ts paramAt).
  bool adsrOf(const Ref& r, double at, Adsr* e) {
    const Cell* c = find(r.name);
    if (!c) return fail("&" + r.name + " is no cell of this piece");
    if (c->map != "adsr") return fail("env=&" + r.name + " is no map=adsr cell");
    double slots[4] = {0, 0, 1, 0.05};
    static const char* NAMES[4] = {"attack", "decay", "sustain", "release"};
    for (size_t i = 0; i < 4 && i < c->braid.size(); i++) slots[i] = c->braid[i].value;
    for (int i = 0; i < 4; i++)
      if (const ParamCell* pc = c->paramCell(NAMES[i])) {
        Track t;
        if (!track(*pc, at, at + 1, &t, false)) return false;
        if (t.kind != Track::Points) return fail("an envelope's slot moved by an envelope");
        slots[i] = t.points[0].value;
      }
    *e = Adsr{slots[0], slots[1], slots[2], slots[3]};
    return true;
  }

  // ---- the voice

  bool specOf(const Cell& c, VoiceSpec* spec) {
    *spec = VoiceSpec{};
    spec->name = c.name;
    spec->seed = c.hasSeed ? c.seed : 0;
    spec->seeded = c.hasSeed;
    const Value* s = c.param("s");
    if (!s && !c.paramCell("s")) {
      std::string why;
      if (!wave::harmonics(c, &spec->real, &spec->imag, &why)) return fail("&" + c.name + " as its own waveform: " + why);
      spec->braided = true;
    } else if (!s || s->isNumber || !sourceOf(s->text, &spec->source)) return fail("&" + c.name + " s=" + (s ? s->text : std::string()) + " is not profile 0");
    if (spec->noise() && !spec->seeded && places_)
      if (auto p = places_->find(c.name); p != places_->end()) spec->place = p->second;
    if (spec->noise() && !spec->seeded && spec->place.empty())
      return fail("&" + c.name + " s=" + s->text + " with no seed=: where its noise starts comes from the cell's identity (noise.ts noisePlaces), not read yet: write seed=");
    if (const ParamCell* blend = c.paramCell("s")) {
      if (!sourceOf(blend->to, &spec->to) || spec->to >= VoiceSpec::White || spec->noise()) return fail("&" + c.name + ": a blend of noises");
      spec->blend = true;
    }
    for (const auto& [k, v] : c.params) {
      if (v.isNumber) spec->numbers.emplace_back(k, v.number);
      else if (k == "ftype") {
        if (v.text == "12db") spec->model = VoiceSpec::Biquad12;
        else if (v.text == "ladder") spec->model = VoiceSpec::Ladder;
        else if (v.text == "24db") spec->model = VoiceSpec::Biquad24;
        else return fail("&" + c.name + " ftype=" + v.text + " is no filter model (12db, ladder, 24db)");
      } else if (k != "s" && k != "range" && k != "fm") return fail("&" + c.name + " " + k + "=" + v.text + ": a word the renderer doesn't read");
    }
    if (const Value* n = c.param("ftype"); n && n->isNumber) {
      const double m = n->number;
      if (m != 0 && m != 1 && m != 2) return fail("&" + c.name + " ftype=" + std::to_string(m) + " is no filter model");
      spec->model = static_cast<VoiceSpec::Model>(static_cast<int>(m));
    }
    // its modulators (render.ts fmOf): each a voice, five deep at most
    const Cell* carrier = &c;
    for (int depth = 0; depth <= 5; depth++) {
      const Value* name = carrier->param("fm");
      if (!name || name->isNumber) break;
      const Cell* m = find(name->text);
      if (!m || !isVoice(*m)) break;
      VoiceSpec::Modulator mod;
      const Value* ms = m->param("s");
      if (ms && !ms->isNumber && !sourceOf(ms->text, &mod.source)) return fail("&" + m->name + " s=" + ms->text + " as a modulator");
      if (mod.source >= VoiceSpec::White) mod.source = VoiceSpec::Sine;  // (a noise modulates as an oscillator given no wave: a sine)
      if (const Value* r = m->param("ratio"); r && r->isNumber) mod.ratio = r->number;
      if (const Value* i = carrier->param("index"); i && i->isNumber) mod.index = i->number;
      spec->fm.push_back(mod);
      carrier = m;
    }
    for (const auto& [k, clock] : c.paramClocks) {
      // a time driven by a cell on a steady clock: a step of it times its chain, to 6 decimals (clocks.ts:
      // delaytime=&time*4/3 is 1 / (its steps a second * 4/3)); a clock driven by a steady one in turn, as a meter
      // on a tempo, at its rate times its own chain
      double perStep = 0;
      if (clock.kind == Step::Tap) {
        // (one of the main meter's taps as a length, clocks.ts paramClocks: a note value its own length at the meter's
        // tempo, a pulse, a beat or the bar the mean of its steps over the bar)
        const double bar = barSeconds();
        if (!(bar > 0)) return fail("&" + c.name + " " + k + "=" + clock.name + ": a meter on a steady tempo to read it from");
        const Cell* m = mainMeter();
        const double entries = static_cast<double>(m->braid.size());
        const double pulses = m->hasSignature ? m->sigPulses : entries;
        const double lg = std::log2(m->perBeat);
        const double unit = m->hasSignature ? m->sigUnit : std::fabs(lg - std::round(lg)) < 1e-12 ? 4 * m->perBeat : 8;
        const double w = Parser::noteWhole(clock.name);
        const double beats = m->perBeat > 0 ? entries / m->perBeat : 1;
        const double step = w > 0 ? (w * unit * bar) / pulses : clock.name == "pulse" ? bar / pulses : clock.name == "beat" ? bar / beats : bar;
        spec->numbers.emplace_back(k, std::strtod(toFixed(step / clock.ratio, 6).c_str(), nullptr));
        continue;
      }
      const Cell* d = find(clock.driver.name);
      for (double times = 1; d && d->hasStep;) {
        if (d->step.kind == Step::Rate) {
          perStep = times * (d->step.whole ? d->step.perSecond * std::max<size_t>(1, d->braid.size()) : d->step.perSecond);
          break;
        }
        if (d->step.kind == Step::Tap && !d->step.restart && (d->step.name == "pulse" || d->step.name == "beat")) {
          // (a tap: its meter's steps, a beat its steps a beat, times its chain)
          const Cell* m = nullptr;
          for (const Cell& x : *cells_)
            if (x.perBeat > 0 && x.hasStep) m = &x;
          if (!m) break;
          times *= d->step.ratio * (d->step.name == "beat" ? 1 / m->perBeat : 1);
          d = m;
          continue;
        }
        if (d->step.kind != Step::Driven || d->step.cycle || d->step.restart || d->step.whole) break;
        times *= d->step.ratio;
        d = find(d->step.driver.name);
      }
      if (!(perStep > 0)) return fail("&" + c.name + " " + k + "=&" + clock.driver.name + ": a clock that isn't a steady rate");
      spec->numbers.emplace_back(k, std::strtod(toFixed(1 / (perStep * clock.ratio), 6).c_str(), nullptr));
    }
    for (const auto& [k, pc] : c.paramCells) {
      if (sentParam(k)) continue;
      if (instruments::stands(k)) return fail("&" + c.name + " " + k + "= moved by cells is not played yet");
      if (k != "s") spec->moving.emplace_back(k, pc.hasRange ? pc.lo : NAN);
      if (!turnable(c, k, pc)) continue;
      VoiceSpec::Knobbed kb{k, pc.lo, {}, zeroKnob(pc)};
      bool any = false;
      for (const Ref& r : pc.factors) {
        kb.factors.push_back(r.name);
        const double w = r.slot.empty() ? knobNumber(r.name) : NAN;
        if (std::isnan(w)) continue;
        any = true;
        if (!spec->knob(r.name)) spec->knobs.emplace_back(r.name, w);
      }
      if (any) spec->knobbed.push_back(std::move(kb));
    }
    for (const char* k : {"body"})
      if (c.param(k)) return fail(std::string("&") + c.name + " " + k + "= is not profile 0 yet");
    return true;
  }

  // The piece's main meter: one with a tempo of its own, tapping none (decision 095).
  const Cell* mainMeter() const {
    const Cell* any = nullptr;
    for (const Cell& x : *cells_) {
      if (!(x.perBeat > 0) || !x.hasStep) continue;
      if (!any) any = &x;
      if (x.step.kind != Step::Tap) return &x;
    }
    return any;
  }
  // Its bar in seconds where its tempo is steady: its steps over its steps a second (a rate, through cells it is driven by).
  double barSeconds() const {
    const Cell* m = mainMeter();
    if (!m) return 0;
    double times = m->perBeat;
    for (const Cell* d = m; d && d->hasStep;) {
      if (d->step.kind == Step::Rate) return static_cast<double>(m->braid.size()) / (times * d->step.perSecond);
      if (d->step.kind != Step::Driven || d->step.cycle || d->step.restart || d->step.whole) return 0;
      times *= d->step.ratio;
      d = find(d->step.driver.name);
    }
    return 0;
  }

  static bool sourceOf(const std::string& s, VoiceSpec::Source* out) {
    static const std::pair<const char*, VoiceSpec::Source> SOURCES[] = {
        {"sine", VoiceSpec::Sine},       {"tri", VoiceSpec::Triangle}, {"triangle", VoiceSpec::Triangle}, {"saw", VoiceSpec::Sawtooth},
        {"sawtooth", VoiceSpec::Sawtooth}, {"square", VoiceSpec::Square}, {"pulse", VoiceSpec::Square},     {"white", VoiceSpec::White},
        {"pink", VoiceSpec::Pink},       {"brown", VoiceSpec::Brown}};
    for (const auto& [name, src] : SOURCES)
      if (s == name) {
        *out = src;
        return true;
      }
    return false;
  }

  const std::vector<Cell>* cells_ = nullptr;
  Cell played_;  // (a voice with what it takes from its instruments, instruments.h)
  const std::map<std::string, std::string>* places_ = nullptr;
  std::string error_;
  bool planned_ = false;
};

}  // namespace mc::cells
