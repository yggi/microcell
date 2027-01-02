// The planner, profile 1 (yggi/microcell#63): a piece's notes as cells' `plan` and `eventsBetween` lay them, for stepped
// braids on constant clocks. A line (a cell with a braid of steps) on its clock, read through the tables it reads
// (`over=`: a scale over its key, a cell of numbers), times the voices, gains and levels of the mixes that play it, on a
// card (`map=sample`), a MIDI card (`map=midi`) or a bare mix (an instrument on a card of its own).
//
// What it reads: clocks at a rate, driven by a rate cell or a meter, or tapping the meter's pulse or beat, each times
// its chain; a meter's laps= (where every line it drives ends); lines with rests, `!n`, `@n`, chords and cells spliced
// in (sliced, a hit's gain); voices played by a line or lines of voices (a kit, its voices numbered as the mix first
// meets them); levels from map=amp lines, a hit's gain and sums of a line and numbers (an accent read from a meter);
// choices of notes, cells and sequences and steps dropped by chance, drawn as cells draws them, with a `seed=` or on what
// their cell plays (drawkey.h); counts, chances and shares read from a cell at each step; and any of these lines on a
// section's clock, in the section's own time (#245); numbers that shape a braid read from a cell, one or one a lap, the
// laps of whatever length each (`euclid(3, &n)`, `0!&r`); a line's own swing (`swing=` on its clock); a level a note of a
// chord; a curve a value is read through (`map=&curve`); two voices multiplied (decision 156).
// What it doesn't read yet (a clock driven by a line, a line read as a table) it refuses, naming the form.
//
// Pure, and laid once a piece: `between(from, to)` gives the notes that start in a window.
//
// Written from yggi/cells src/engine/realize.ts (plan, eventsBetween, plainEvents), flatten.ts, clocking.ts and
// compiler/outputs.ts @ v0.38.0, for these forms; cells is MIT.
#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <deque>
#include <functional>
#include <map>
#include <numeric>
#include <memory>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "drawkey.h"
#include "instruments.h"
#include "laws.h"
#include "parser.h"
#include "swing.h"
#include "bodyspec.h"
#include "tapespec.h"
#include "warp.h"
#include "wave.h"

namespace mc::cells::plan {

// A voice's envelope, as a note carries it.
struct Adsr {
  double attack = 0, decay = 0, sustain = 0, release = 0;
};

// A parameter moved by an envelope (`pitch=0..30 * &r`, &r an envelope): from its range's first end to its second.
struct EnvParam {
  std::string key;
  double from = 0, peak = 0;
  Adsr env;
  bool hasUnit = false;  // (a knob written 0 among its factors: its peak with that knob at 1, series.ts `unit`)
  double unitPeak = 0;
};

// A parameter moved by lines under a note (series.ts paramTracks, kind points): its value at each change of a factor
// inside the note, ramping to it where a factor ramps.
struct PointParam {
  struct Point {
    double at = 0, value = 0;
    bool ramp = false;
  };
  std::string key;
  std::vector<Point> points;
  std::vector<Point> unit;  // (a knob written 0 among its factors: the track with that knob at 1, decision 123, series.ts)
};

// A note sent to a MIDI card: the card, its channel, its port and its gain.
struct Midi {
  std::string card;
  std::string mix;  // a mix (or a gate) named as the entry, `&synth map=midi &lead`; empty: written on the card
  int channel = 1, port = 1;
  double gain = 1;
};

// A note as cells' `Played` is (realize.ts), for these forms.
struct Note {
  double at = 0, dur = 0;
  std::string voice;
  double freq = 0;
  std::string ring;  // the voice it is multiplied by, sample by sample (`&a * &b`, decision 156); empty, none
  double ratio = 1;  // that one's pitch over its own
  // What plays it: its voice, or the two multiplied, `a*b` (heardVoices, live.h).
  std::string player() const { return ring.empty() ? voice : voice + "*" + ring; }
  bool hasValue = false;
  double value = 0;
  double gains[2] = {1, 1};
  double level = 1;  // its level at its onset
  bool hasEnv = false;
  Adsr env;
  std::vector<EnvParam> params;
  std::vector<PointParam> moves;  // its parameters moved by lines
  std::string instrument;  // the mix between it and its card, where there is one
  std::vector<Midi> midi;
  // the controllers its voice sends with it (`cc74=`): each's number and its share, 0 to 1, where the note starts
  struct Control {
    int controller;
    double share;
  };
  std::vector<Control> controls;
  // the instruments with sound parameters of their own it plays through, the innermost first (decision 067,
  // realize.ts stagesOf): each its moving parameters, as the note's
  struct Through {
    std::string instrument;
    std::vector<EnvParam> params;
    std::vector<PointParam> moves;
  };
  std::vector<Through> through;
  bool held = false;  // a drone
  // a note of a line stepped by the keys held (realize.ts lasting, #1234): it lasts until a load takes over, which lets
  // it go, or holds it on where the load's piece sounds it too and ties it (`ties`, #1244)
  bool lasting = false, ties = false;
  bool off = false;   // on a line switched off (`off`, or what it plays through, steps by or reads): laid, not heard
  int drum = -1;      // a kit's member sent to a MIDI card: its General MIDI drum note (midi.ts kitNotes), else -1
  // what bends it after its start (realize.ts bends): the held terms of its pitch sum moving under it, in cents from
  // its pitch where it starts
  struct Bend {
    double at = 0, cents = 0;
    bool ramp = false;  // ramping to it from the bend before (a ramped term, a vibrato)
  };
  std::vector<Bend> bends;
  // its level after its start, where a level line steps under it (realize.ts levels past the first): set where each
  // falls, or ramped to from the one before
  struct Level {
    double at = 0, level = 1;
    bool ramp = false;
  };
  std::vector<Level> levels;
  // a glide's run (`glide=`, realize.ts Played.legato): the notes it is made of, each as it would sound alone; its
  // slides are in its bends, its levels in its levels
  struct RunNote {
    double at = 0, dur = 0, freq = 0;
    std::vector<Bend> bends;
  };
  double glide = 0;
  std::vector<RunNote> run;
};

constexpr double DEFAULT_FREQ = 261.63;  // a voice of no pitch of its own (program.ts)
constexpr double DRONE_SECONDS = 600;
constexpr double HELD_STEP = 600;  // a line stepped by the keys held: its one step's seconds (clocks.ts HELD_STEP, #1234)
constexpr double TIME_SLACK = 1e-9;  // (not EPS: Arduino's xtensa headers define it)
constexpr double SECTION_HORIZON = 3600;  // a section's stretches laid over the plan's first hour where it has no end

class Planner {
 public:
  // Lays `cells` (a parsed core). False and `error()` where it holds a form this planner doesn't read.
  // What a laid window met that the planner doesn't lay yet (its notes left out), or empty.
  const std::string& unlaid() const { return unlaid_; }
  // A harmony struck anew at `at` (seconds), where a host's load holds new keys into it (Plan.struck, #1222): a figure
  // over it counts its steps from there.
  void strike(const std::string& table, double at) { struckAt_[table] = at; }
  // The chord the piece this one took over from sounded at `at` (MIDI note numbers, Plan.led): a line under `lead`
  // leads from it there (takeover.ts).
  void lead(double at, std::vector<double> notes) { led_ = Led{at, std::move(notes)}; }

  //
  // `keys` and `level`, where given, are cells of it whose braids the keys held are written into (live.h heldInto), a
  // chord or a rest and a number: `rekey` reads them again, in place, with nothing else laid.
  bool lay(const std::vector<Cell>& cells, const std::string& keys = "", const std::string& level = "") {
    keyCells_[0] = keyCells_[1] = nullptr;
    keyed_.clear();
    cells_.clear();
    all_ = &cells;
    played_.clear();
    laps_.clear();
    warps_.clear();
    struckAt_.clear();
    led_.reset();
    unlaid_.clear();
    derived_.clear();
    clocks_.clear();
    taps_.clear();
    lines_.clear();
    amounts_.clear();
    shares_.clear();
    drawKeys_.clear();
    turned_.clear();
    error_.clear();
    tracks_.clear();
    drones_.clear();
    for (const Cell& c : cells) {
      cells_[c.name] = &c;
      if (!keys.empty() && c.name == keys) keyCells_[0] = &c;
      if (!level.empty() && c.name == level) keyCells_[1] = &c;
    }
    // (a bracket of names that is steps, read as steps now that what they name is known: compiler/brackets.ts)
    for (const Cell& c : cells) {
      if (entries(c) || !std::any_of(c.braid.begin(), c.braid.end(), holdsMix)) continue;
      auto d = std::make_unique<Cell>(c);
      const Atom& a = c.braid[0];
      const bool alone = c.braid.size() == 1 && a.repeat * a.subdivide * a.elongate == 1 &&
                         !(c.hasStep && a.kind == Atom::Mix && std::all_of(a.terms.begin(), a.terms.end(), [](const Expr& e) { return e.kind == Expr::Cellref; }));
      bool any = false;
      for (Atom& x : d->braid) any = readBrackets(x, alone) || any;
      if (any) derived_.emplace("steps:" + c.name, std::move(d));
    }
    for (const auto& [key, d] : derived_)
      if (key.rfind("steps:", 0) == 0) cells_[d->name] = d.get();
    taken_.clear();
    physics_ = std::any_of(cells.begin(), cells.end(), [&](const Cell& c) { return belted(c) || turns(c); });
    // (a line with no step= that steps another, `&a step=&in`: one step that lasts, HELD_STEP, clocks.ts #1234)
    held_.clear();
    for (const Cell& c : cells)
      if (c.hasStep && c.step.kind == mc::cells::Step::Driven)
        if (const Cell* d = find(c.step.driver.name); d && !d->hasStep && !isVoice(*d) && d->perBeat == 0 && d->map != "kit")
          // (a section declared, `&verse`, has its parts' clock: none of its lines' notes lasts past a load)
          if (const Cell* parts = partsOf(d->name); !parts || !parts->hasStep) held_.insert(d->name);
    touched_ = false;
    // (a spell that reads a cell's text, spelled now that the piece is read: declare.ts deferred)
    for (const Cell& c : cells) {
      if (!c.deferred) continue;
      Spell sp = c.spell;
      auto textOf = [&](const std::string& n, std::string* out) {
        const Cell* t = find(n);
        if (!t || !t->hasText) return false;
        *out = t->text;
        return true;
      };
      if ((!sp.textCell.empty() && !textOf(sp.textCell, &sp.text)) || (!sp.namesCell.empty() && !textOf(sp.namesCell, &sp.names)))
        return fail("&" + c.name + ": spell(…) reads a cell that is no text");
      auto d = std::make_unique<Cell>(c);
      d->deferred = false;
      d->braid.clear();
      spelled(sp, &d->braid);
      cells_[c.name] = derived_.emplace("spelled:" + c.name, std::move(d)).first->second.get();
    }
    // (scale(even(k, n, &p), …): even's phase the number the cell holds where the piece is laid, resolve.ts phaseCell)
    for (const Cell& c : cells) {
      if (!c.hasEvenPhase) continue;
      double v;
      if (!constantLine(c.evenPhase.name, &v) || v != std::floor(v) || !(v >= 0 && v < c.evenK))
        return fail("&" + c.name + ": even(" + std::to_string(c.evenK) + ", " + std::to_string(c.evenN) + ", &" + c.evenPhase.name + "), a cell that holds no phase 0 to k - 1 throughout");
      auto d = std::make_unique<Cell>(*cells_[c.name]);
      d->hasEvenPhase = false;
      d->scanSteps.clear();
      std::vector<int> at;
      const int k = c.evenK, n = c.evenN, phase = static_cast<int>(v);
      for (int j = 0; j < k; j++) at.push_back((j * n + phase) / k);
      for (int j = 0; j < k; j++) d->scanSteps.push_back(j + 1 < k ? at[static_cast<size_t>(j + 1)] - at[static_cast<size_t>(j)] : n - at[static_cast<size_t>(j)] + at[0]);
      cells_[c.name] = derived_.emplace("even:" + c.name, std::move(d)).first->second.get();
    }
    // (an amount a line reads from a cell, a ratchet's `x*&r`, a step's `x?&p`, the line's `chance=&p` (decision 143), its
    // legato=&d: where the cell is one number, written in its place as the piece is built, compiler/built.ts; one that
    // moves is read as each step is laid, `laidNotes`)
    for (const Cell& c : cells) {
      const ParamCell* lg = c.paramCell("legato");
      if (c.holes.empty() && !lg) continue;
      for (const Cell::Hole& h : c.holes) {
        if (h.shapes) continue;
        double v;
        const bool built = constantOf(h.ref.name, &v, 0);
        if (built) v = std::round(v * 1e9) / 1e9;
        if (h.form == "seed=n") {
          // (a seed: the constant the cell is where the piece is built, valuesum.ts constantOf; a whole number)
          if (!built || v != std::floor(v)) return fail("&" + c.name + ": seed=&" + h.ref.name + ", a cell that is no constant whole number");
          auto d = std::make_unique<Cell>(*cells_[c.name]);
          d->seed = static_cast<long>(v);
          cells_[c.name] = derived_.emplace("seed:" + c.name, std::move(d)).first->second.get();
          continue;
        }
        const Cell* from = find(h.ref.name);
        const std::string what = "&" + c.name + ": " + h.form.substr(0, h.form.find(' ')) + " read from &" + h.ref.name;
        if (!from) return fail(what + ", which is no cell of this piece");
        if (!built) {
          if (!from->hasStep && !isMix(*from)) return fail(what + ": a cell that is one number, or one that steps");
          amounts_.insert(h.ref.name);
          continue;
        }
        if (h.placeholder == 1 ? v != std::floor(v) || v < 1 || v > 1024 : !(v >= 0 && v <= 1)) return fail(what + ", which holds no amount it takes");
        auto d = std::make_unique<Cell>(*cells_[c.name]);
        writeAmount(d->braid, h, v);
        cells_[c.name] = derived_.emplace("amount" + std::to_string(h.from) + ":" + c.name, std::move(d)).first->second.get();
      }
      if (!lg) continue;
      double v;
      if (lg->hasRange || !lg->to.empty() || lg->factors.size() != 1 || !find(lg->factors[0].name))
        return fail("&" + c.name + ": legato= moved by more than a line is not laid yet");
      if (!constantLine(lg->factors[0].name, &v)) v = 1, shares_[c.name] = lg->factors[0].name;
      auto d = std::make_unique<Cell>(*cells_[c.name]);
      for (size_t k = 0; k < d->paramCells.size(); k++)
        if (d->paramCells[k].first == "legato") { d->paramCells.erase(d->paramCells.begin() + static_cast<long>(k)); break; }
      d->hasLegato = d->legatoMoves = true, d->legato = v;
      cells_[c.name] = derived_.emplace("legato:" + c.name, std::move(d)).first->second.get();
    }
    // (a tap of another meter, `step=&clave:pulse`: a line driven by that meter, whose steps are its pulses; its beats,
    // uneven where it is, aren't laid yet)
    for (const Cell& c : cells) {
      if (!c.hasStep || c.step.kind != mc::cells::Step::Tap || !c.step.hasMeter) continue;
      const Cell* m = find(c.step.meter.name);
      if (!m || !m->hasStep) return fail("&" + c.name + ": step=&" + c.step.meter.name + ":" + c.step.name + " taps no meter of this piece");
      if (m == meter()) {
        // (the main meter named: its tap, as step=pulse or step=beat)
        auto d = std::make_unique<Cell>(*cells_[c.name]);
        d->step.hasMeter = false;
        cells_[c.name] = derived_.emplace("tap:" + c.name, std::move(d)).first->second.get();
        continue;
      }
      if (c.step.name != "pulse" || c.step.restartBars) return fail("&" + c.name + ": a tap of another meter's " + c.step.name + (c.step.restartBars ? " restarted by its bars" : "") + " is not laid yet");
      auto d = std::make_unique<Cell>(*cells_[c.name]);
      d->step.kind = mc::cells::Step::Driven;
      d->step.driver = c.step.meter;
      d->step.hasMeter = false;
      cells_[c.name] = derived_.emplace("tap:" + c.name, std::move(d)).first->second.get();
    }
    // (a table read turned, `over=&harm[>>]`: over a braid of stacks the next chord, tables.md; the reader made to read a
    // copy of the table that reads so, by a name of its own)
    for (const Cell& c : cells) {
      if (!c.hasOver || !c.over.shift) continue;
      const Cell* t = find(c.over.name);
      if (!t) return fail("&" + c.over.name + " is no cell of this piece");
      if (!stacks(*t)) return fail("over=&" + t->name + "[>>]: a table turned is read over a braid of stacks; another is not yet");
      const std::string key = t->name + "[" + std::to_string(c.over.shift) + "]";
      if (!cells_.count(key)) {
        auto turned = std::make_unique<Cell>(*t);
        turned->name = key;
        turned->chordShift = c.over.shift;
        cells_[key] = derived_.emplace(key, std::move(turned)).first->second.get();
      }
      auto r = std::make_unique<Cell>(*cells_[c.name]);
      r->over.name = key;
      r->over.shift = 0;
      cells_[c.name] = derived_.emplace("over:" + c.name, std::move(r)).first->second.get();
    }
    // (a scale's mode read from a cell, scale(&mode, &tonic), declare.ts modes: its table, `0 2 3 5 7 8 11` or a scan
    // alone, or a diatonic mode's phase, 0 the darkest to 6; one stepped or turned is refused)
    for (const Cell& c : cells) {
      if (!c.hasScanMode) continue;
      const Cell* m = find(c.scanMode.name);
      if (!m) return fail("&" + c.scanMode.name + " is no cell of this piece");
      if (c.scanMode.moved() || m->hasStep) return fail("scale(&" + m->name + ", …): a mode stepped or turned is not laid yet");
      std::vector<double> steps;
      if (m->scan && !m->hasScanMode) {
        double sum = 0;
        bool good = true;
        for (double x : m->scanSteps) good = good && x > 0, sum += x;
        if (good && sum == 12) steps = m->scanSteps;
      } else if (m->braid.size() >= 2) {
        std::vector<double> v;
        for (const Atom& a : m->braid) {
          if (a.kind != Atom::Note || a.pitched || a.repeat != 1 || a.subdivide != 1 || a.elongate != 1) { v.clear(); break; }
          v.push_back(a.value + a.alter);
        }
        bool good = !v.empty() && v[0] == 0;
        for (size_t i = 0; good && i < v.size(); i++) good = v[i] == std::floor(v[i]) && v[i] < 12 && (i == 0 || v[i] > v[i - 1]);
        if (good)
          for (size_t i = 0; i < v.size(); i++) steps.push_back((i + 1 < v.size() ? v[i + 1] : 12) - v[i]);
      } else if (m->braid.size() == 1) {
        const Atom& a = m->braid[0];
        if (a.kind == Atom::Note && !a.pitched && !a.alter && a.repeat == 1 && a.subdivide == 1 && a.value == std::floor(a.value) && a.value >= 0 && a.value <= 6)
          Parser::evenOf(7, 12, static_cast<int>(a.value), &steps);
      }
      if (steps.empty()) return fail("&" + m->name + " holds a scale's mode: a mode's table or its phase is laid; a name is not yet");
      auto e = std::make_unique<Cell>(*cells_[c.name]);
      e->hasScanMode = false;
      e->scanSteps = steps;
      cells_[c.name] = derived_.emplace("mode:" + c.name, std::move(e)).first->second.get();
    }
    // (a line whose numbers that shape it are read from cells: filled, once a lap where one moves there, compiler/laps.ts)
    for (const Cell& c : cells)
      if (c.hasDeferred && !filled(c)) return false;
    for (const Cell& c : cells)
      if (std::any_of(c.holes.begin(), c.holes.end(), [](const Cell::Hole& h) { return h.shapes; }) && !filled(c)) return false;
    // (what is built above from the keys held, a table turned or a number read from them, stays as built: laid again)
    rekeys_ = keyCells_[0] && keyCells_[1] && !touched_;
    // (what moves a clock or places a note that this planner doesn't lay yet: refused, never played wrong)
    static constexpr std::string_view UNREAD[] = {"motor", "mass", "friction", "wind", "wow", "varispeed", "belt", "damping", "slip", "pan", "swing", "legato", "bend", "glide", "velocity", "chance", "spread", "body", "restart"};
    for (const Cell& c : cells) {
      // (a helix is laid on a voice's waveform and on a line that comes round on a tap's restart; elsewhere, not yet)
      if (c.helix != 0 && !isVoice(c) && !(c.hasStep && c.step.restart && c.step.restartBars))
        return fail("&" + c.name + ": helix= here is not laid by the planner yet");
      for (const std::string_view k : UNREAD) {
        if (c.params.empty() && c.paramCells.empty()) break;
        // (a voice's own pan= as a number is read: its balance, program.ts balance)
        if (k == "pan" && isVoice(c) && ((!c.paramCell(k) && c.param(k) && c.param(k)->isNumber) || c.paramCell(k))) continue;
        // (a line's own pan=, #739: read at each note's start as its place; checked once the tracks are laid)
        if (k == "pan" && !isVoice(c) && !isMix(c) && c.hasStep && ((!c.paramCell(k) && c.param(k) && c.param(k)->isNumber) || c.paramCell(k))) continue;
        // (a selector's restart=, read where it switches: a section's plan, a band's selector)
        if (k == "restart" && c.hasOver && !c.paramCell(k)) continue;
        // (a meter's motor, its body and spring, and what taps it as its load: its time warped, physics.ts; warpOf)
        if ((k == "motor" || k == "mass" || k == "friction" || k == "wind" || k == "wow") && turns(c) && !c.paramCell(k)) continue;
        if (k == "varispeed" && (moverOf(c) == &c || c.param("write")) && !c.paramCell(k)) continue;
        if ((k == "mass" || k == "friction") && !c.paramCell(k) && c.param(k) && c.param(k)->isNumber && (loads(c) || (k == "mass" && belted(c)))) continue;
        // (a belt's spring, its damping and its grip: the cell's own clock follows its driver's through it, warpOf)
        if ((k == "belt" || k == "damping" || k == "slip") && !c.paramCell(k) && c.param(k) && c.param(k)->isNumber && belted(c)) continue;
        // (a meter's swing, and a cell of swing= alone that a meter's names: read where its taps are laid, swungTap)
        // (a line's own, decision 156: read where its steps are placed, swungTap)
        if (k == "swing" && leans(c)) {
          if (!leanable(c)) return fail("&" + c.name + ": swing= on a line driven by another's swung rate, or on a meter that bends, is not laid by the planner yet");
          continue;
        }
        if (k == "swing" && (c.perBeat > 0 || (c.blank && !c.swing.empty()))) continue;
        if (k == "legato" && cells_[c.name]->hasLegato && !cells_[c.name]->paramCell(k)) continue;
        // (a voice's glide= as a number: its runs laid as one note each, laidNotes)
        if (k == "glide" && isVoice(c) && !c.paramCell(k) && c.param(k) && c.param(k)->isNumber) continue;
        // (a resonator's body=: its notes strike it, laid as a voice's; what sounds them is the Stage's, resonator.h)
        if (k == "body" && isVoice(c) && !c.paramCell(k) && c.param(k) && !c.param(k)->isNumber) continue;
        if (c.param(k) || c.paramCell(k)) return fail("&" + c.name + ": " + std::string(k) + "= is not laid by the planner yet");
      }
      // (a voice's parameter moved by lines: an envelope, or its points under each note; what MIDI sends of a voice isn't
      // its sound, and cells' player sends none of it, midicontrols.ts being the MIDI file's; a blend of two waves, not
      // laid yet)
      if (isVoice(c))
        for (const auto& [key, pc] : c.paramCells) {
          if (sentParam(key)) continue;
          if (instruments::stands(key)) return fail("&" + c.name + ": " + key + "= moved by cells is not played yet");
          if (!pc.to.empty() && key != "s")
            return fail("&" + c.name + ": " + key + "= moved by a line is not laid by the planner yet");
          int envs = 0;
          for (const Ref& r : pc.factors)
            if (const Cell* e = find(r.name); e && e->map == "adsr" && r.slot.empty()) envs++;
          if (envs > 1 || (envs && !pc.hasRange)) return fail("&" + c.name + ": " + key + "= of two envelopes, or one with no range");
        }
      if (c.isLambda || c.map == "adsr" || c.map == "amp" || c.map == "sample" || c.map == "midi" || c.map == "ratios" || c.map == "lin" || c.map == "style" || c.map == "role" || c.map.empty()) continue;
      if (c.map == "table") {
        // (a value through a curve: read where a number moves, no line of notes of its own)
        std::vector<double> curve;
        if (!find(c.curve.name)) return fail("&" + c.curve.name + " is no cell of this piece");
        if (!curveOf(c, &curve)) return fail("&" + c.name + ": map=&" + c.curve.name + ": a curve is a table of numbers");
        continue;
      }
      return fail("&" + c.name + ": map=" + c.map + " is not laid by the planner yet");
    }
    if (!readsNotes(cells)) return false;
    // (the piece's grooves read through one kit of all their voices, in the order first written: declare.ts voiceGrooves)
    kit_.clear();
    for (const Cell& c : cells)
      if (c.hasStep && !c.hasOver && c.map.empty() && !isVoice(c) && !isMix(c)) numberVoices(*find(c.name), kit_, 0);
    // (sound tapes: a tape whose write= is a mix, its settings and heads, compiler/index.ts tapes)
    tapes_.clear();
    for (const Cell& c : cells) {
      const Value* wv = c.param("write");
      const Cell* src = wv ? find(wv->text) : nullptr;
      if (!src || !isMix(*src)) continue;
      auto num = [](const Cell& x, const char* k, double d) {
        const Value* v = x.param(k);
        return v && v->isNumber ? v->number : d;
      };
      TapeSpec tp;
      tp.name = c.name;
      tp.length = num(c, "length", 0);
      tp.erase = std::min(1.0, std::max(0.0, num(c, "erase", 1)));
      tp.tone = num(c, "tone", 7000), tp.drive = num(c, "drive", 0.15), tp.hiss = num(c, "hiss", 0);
      tp.print = num(c, "print", 0), tp.printgap = num(c, "printgap", 0.6), tp.dropout = num(c, "dropout", 0);
      for (const Cell& h : cells) {
        const Value* pv = h.param("play");
        if (!pv || pv->text != c.name) continue;
        tp.heads.push_back({h.name, num(h, "at", 0), num(h, "wander", 0), num(h, "wanderhz", 0.2)});
      }
      tapes_.push_back(tp);
    }
    bodyLevels_.clear();
    bodyCards_.clear();
    for (const Cell& c : cells)
      if (isOutputCell(c)) output(c);
    if (!ok()) return false;
    // (what records onto each tape: the voices the mix written plays, at its level there)
    for (TapeSpec& tp : tapes_) {
      const Cell* src = find(find(tp.name)->param("write")->text);
      for (const Expr& e : src->braid[0].terms) {
        std::vector<Term> got;
        expand(e, Term{}, "", 0, got);
        if (!ok()) return false;
        for (const Term& t : got)
          if (!t.voice || shaped(t) || t.sound) return fail("&" + src->name + ": a tape that writes a mix of heads, or through an instrument's filters or sends, is not played yet");
      }
      std::vector<std::pair<std::string, double>> read;
      if (!readLevels(*src, "records onto a tape", &read)) return false;
      for (const auto& [voice, gain] : read) tp.records.push_back({voice, gain});
    }
    if (!resonators(cells)) return false;
    if (!readable(nullptr)) return false;
    // (a pan= on a line that no output plays as its line, or plays as its own voice: not laid yet)
    for (const Cell& c : cells) {
      if (isVoice(c) || isMix(c) || !(c.param("pan") || c.paramCell("pan"))) continue;
      bool line = false;
      for (const Track& t : tracks_) line = line || (t.line == cells_[c.name] && t.voice != t.line);
      if (!line) return fail("&" + c.name + ": pan= here is not laid by the planner yet");
    }
    if (!bands()) return false;
    drums(cells);
    // (a wave of its own, each step of it read: one that isn't has no sound)
    for (const std::string& heard : heardVoices()) {
      const size_t star = heard.find('*');  // (two multiplied, `a*b`)
      for (const std::string& n : {heard.substr(0, star), star == std::string::npos ? heard : heard.substr(star + 1)}) {
        const Cell& v = *find(n);
        wave::Points p;
        if (!v.param("s") && !v.paramCell("s") && !isBody(v) && !wave::pointsOf(v, &p) && !waveOf(v, &p))
          return fail("&" + n + " as its own waveform: a step that is no number, or a count read from a cell, is not read yet");
      }
    }
    if (tracks_.empty()) {
      // a voice and nothing playing it: it sounds, held (a drone)
      for (const Cell& c : cells)
        if (isVoice(c) && !c.hasEnv && !isBody(c)) drones_.push_back(&c);
    }
    return ok();
  }

  // ---- a number that shapes a braid, read from a cell (compiler/built.ts, compiler/laps.ts; decisions 105, 143, 156)

  // Is a cell read at the laps of `line`: stepped there, `step=cycle(&line)`, or a sum that reads one that is.
  bool movesAtLap(const Cell& c, const std::string& line, int depth = 0) const {
    if (c.hasStep) {
      const mc::cells::Step& st = c.step;
      return st.kind == mc::cells::Step::Driven && st.cycle && st.driver.name == line && st.ratio == 1 && !st.restart;
    }
    if (depth > 8 || !isMix(c) || c.braid[0].terms.size() != 1) return false;
    std::vector<const Cell*> reads;
    return readsOf(c.braid[0].terms[0], &reads) && std::any_of(reads.begin(), reads.end(), [&](const Cell* r) { return r != &c && movesAtLap(*r, line, depth + 1); });
  }
  // The cells a sum or a product of numbers and cells reads, in its order; false where it holds anything else.
  bool readsOf(const Expr& e, std::vector<const Cell*>* out) const {
    if (e.kind == Expr::Num) return true;
    if (e.kind == Expr::Cmp) return false;
    if (e.kind != Expr::Cellref) return std::all_of(e.items.begin(), e.items.end(), [&](const Expr& x) { return readsOf(x, out); });
    const Cell* c = e.ref.moved() || !e.ref.slot.empty() || !e.ref.digit.empty() || e.hasLevel ? nullptr : find(e.ref.name);
    if (c) out->push_back(c);
    return c;
  }
  static long lcmOf(long a, size_t b) { return a / swing::gcd(a, static_cast<long>(b)) * static_cast<long>(b); }
  // The values a number takes, one a lap of `line`, unrounded (laps.ts lapValues): a cell stepped there, its entries, or a
  // sum of such cells and numbers, as many laps as they all take to come round. False, the piece refused, for anything else.
  bool lapValues(const Cell& c, const std::string& line, std::vector<double>* out, int depth = 0) {
    double v;
    if (constantOf(c.name, &v, 0) || (!c.hasStep && !isMix(c) && constantLine(c.name, &v))) return *out = {v}, true;
    const std::string what = "&" + c.name + " moves a number that shapes &" + line;
    if (!movesAtLap(c, line)) return fail(what + ": it is one number, or moves at the line's lap (step=cycle(&" + line + "))");
    out->clear();
    if (c.hasStep) {
      for (const Atom& a : c.braid) {
        if (a.kind != Atom::Note || a.pitched || a.alter || a.subdivide != 1 || a.chancy || !a.countBy.empty() || !a.by.empty()) return fail(what + " at its lap: each entry one number");
        for (int i = 0; i < std::max(1, a.repeat) * a.elongate; i++) out->push_back(a.value);
      }
      return !out->empty() || fail(what + " and holds no value");
    }
    const Expr& e = c.braid[0].terms[0];
    std::vector<const Cell*> reads;
    if (depth > 8 || !readsOf(e, &reads)) return fail(what + ": a sum of cells stepped there and numbers");
    std::vector<std::vector<double>> values(reads.size());
    long laps = 1;
    for (size_t i = 0; i < reads.size(); i++) {
      if (!lapValues(*reads[i], line, &values[i], depth + 1)) return false;
      laps = lcmOf(laps, values[i].size());
      if (laps > 4096) return fail(what + ": its laps come round after more than 4096");
    }
    for (long lap = 0; lap < laps; lap++) {
      std::vector<double> xs;
      for (const auto& vs : values) xs.push_back(vs[static_cast<size_t>(lap) % vs.size()]);
      size_t k = 0;
      out->push_back(worked(e, xs, &k).v);
    }
    return true;
  }
  // Values a lap as a number reads them (laps.ts heldValues): whole, within the place's least and most, and as few laps as
  // they come round in.
  static std::vector<int> heldValues(const std::vector<double>& values, double least, double most) {
    std::vector<int> whole;
    for (double v : values) whole.push_back(static_cast<int>(std::min(most, std::max(least, std::floor(v + .5)))));
    for (size_t p = 1; p < whole.size(); p++) {
      bool round = whole.size() % p == 0;
      for (size_t i = 0; round && i < whole.size(); i++) round = whole[i] == whole[i % p];
      if (round) {
        whole.resize(p);
        break;
      }
    }
    return whole;
  }
  // A step's numbers filled for a lap, in it and in what its brackets hold.
  static void fillStep(Atom& a, const std::map<std::pair<std::string, int>, std::vector<int>>& values, long lap) {
    bool euclid = false;
    for (const Atom::By& b : a.by) {
      const std::vector<int>& vs = values.at({b.cell, b.place});
      const int v = vs[static_cast<size_t>(lap) % vs.size()];
      switch (b.place) {
        case Atom::By::Repeat: a.repeat = v; break;
        case Atom::By::Elongate: a.elongate = v; break;
        case Atom::By::Slow: a.slow = v; break;
        case Atom::By::Over: {
          // (`4/&f`, filled `4/2`: a number's own fraction, no slowing)
          const double value = a.layers[0][0].value / v;
          a.kind = Atom::Note, a.held = false, a.value = value;
          a.layers.clear();
          break;
        }
        case Atom::By::Hits: a.euclidK = v, euclid = true; break;
        case Atom::By::Parts: a.euclidN = v, euclid = true; break;
        case Atom::By::Turned: a.euclidR = v, euclid = true; break;
        case Atom::By::Right: a.shift = v; break;
        case Atom::By::Left: a.shift = -v; break;
        case Atom::By::At: a.pick.i = v; break;
        case Atom::By::From: a.pick.from = v; break;
        case Atom::By::To: a.pick.to = v; break;
        case Atom::By::Every: a.pick.step = v; break;
        case Atom::By::Degree: a.degree = v; break;
        case Atom::By::Grid: a.transpose = v; break;
      }
    }
    a.by.clear();
    if (euclid) Parser::euclidOn(&a, std::min(a.euclidK, a.euclidN), a.euclidN, a.euclidR);
    for (auto& layer : a.layers)
      for (Atom& x : layer) fillStep(x, values, lap);
  }
  // (each number of a braid read from a cell: its values, and how many laps they take together)
  bool valuesOf(const std::vector<Atom>& braid, const std::string& line, std::map<std::pair<std::string, int>, std::vector<int>>* values, long* laps) {
    for (const Atom& a : braid) {
      for (const Atom::By& b : a.by) {
        if (values->count({b.cell, b.place})) continue;
        const Cell* r = find(b.cell);
        if (!r) return fail("&" + b.cell + " is no cell of this piece");
        std::vector<double> got;
        if (!lapValues(*r, line, &got)) return false;
        const bool counts = b.place == Atom::By::Repeat || b.place == Atom::By::Elongate || b.place == Atom::By::Slow || b.place == Atom::By::Over;
        const double least = counts || b.place == Atom::By::Parts ? 1 : b.place == Atom::By::Hits || b.place == Atom::By::Right || b.place == Atom::By::Left ? 0 : -1e9;
        const std::vector<int> held = heldValues(got, least, counts ? 4096 : 1e9);
        if (b.place == Atom::By::Every && std::count(held.begin(), held.end(), 0)) return fail("&" + line + ": a slice's step read from &" + b.cell + ": a whole number but 0");
        *laps = lcmOf(*laps, held.size());
        (*values)[{b.cell, b.place}] = held;
      }
      for (const auto& layer : a.layers)
        if (!valuesOf(layer, line, values, laps)) return false;
    }
    return true;
  }
  static bool splices(const Atom& a) {
    return a.kind == Atom::Cellref || a.kind == Atom::Mix ||
           std::any_of(a.layers.begin(), a.layers.end(), [](const std::vector<Atom>& l) { return std::any_of(l.begin(), l.end(), splices); });
  }
  // A line filled, its laps as one (laps.ts joined): the alternation of them, `<[lap 0] [lap 1] …>@n`, where every lap is n
  // steps, so the line comes round each lap; where their lengths differ, or a step splices a cell, one after another.
  bool filled(const Cell& c) {
    const Cell& now = *cells_[c.name];
    std::map<std::pair<std::string, int>, std::vector<int>> values;
    long laps = 1;
    std::vector<std::vector<Atom>> braids;
    if (c.hasDeferred) {
      const Cell::Deferred& d = c.deferredCall;
      std::vector<std::vector<int>> args;
      for (size_t i = 0; i < d.args.size(); i++) {
        const int a = d.args[i];
        if (a >= 0) {
          args.push_back({a});
          continue;
        }
        const Ref& ref = d.reads[static_cast<size_t>(-1 - a)].ref;
        const Cell* r = find(ref.name);
        if (!r) return fail("&" + ref.name + " is no cell of this piece");
        std::vector<double> got;
        if (!lapValues(*r, c.name, &got)) return false;
        args.push_back(heldValues(got, i == 0 ? 0 : i == 1 ? 1 : -1e9, 1e9));
        laps = lcmOf(laps, args.back().size());
      }
      if (laps > 4096) return fail("&" + c.name + ": its laps come round after more than 4096");
      const auto arg = [&](size_t i, long lap) { return args[i][static_cast<size_t>(lap) % args[i].size()]; };
      for (long lap = 0; lap < laps; lap++) {
        const int n = arg(1, lap);
        if (n < 1 || n > 4096) return fail("&" + c.name + ": " + d.call + ", filled: a whole n from 1");
        braids.emplace_back();
        Parser::euclid(arg(0, lap), n, args.size() > 2 ? arg(2, lap) : 0, &braids.back());
      }
    } else {
      if (!valuesOf(now.braid, c.name, &values, &laps)) return false;
      if (laps > 4096) return fail("&" + c.name + ": its laps come round after more than 4096");
      for (long lap = 0; lap < laps; lap++) {
        braids.push_back(now.braid);
        for (Atom& a : braids.back()) fillStep(a, values, lap);
        if (laps == 1) break;
        // (a slice that takes nothing this lap, `&x[:&r]` at 0, is left out: built.ts withoutEmpty)
        std::vector<Atom> kept;
        for (const Atom& a : braids.back()) {
          const Cell* of = a.kind == Atom::Cellref && a.pick.kind == Pick::Slice ? find(a.ref.name) : nullptr;
          if (!of || !pickIndices(static_cast<int>(of->braid.size()), a.pick).empty()) kept.push_back(a);
        }
        if (!kept.empty()) braids.back() = std::move(kept);
      }
    }
    auto e = std::make_unique<Cell>(now);
    e->hasDeferred = false;
    e->braid.clear();
    const auto lengthOf = [](const std::vector<Atom>& b) {
      int n = 0;
      for (const Atom& a : b) n += std::max(1, a.repeat) * a.elongate;
      return n;
    };
    bool apart = false;
    for (const auto& b : braids) apart = apart || lengthOf(b) != lengthOf(braids[0]) || std::any_of(b.begin(), b.end(), splices);
    if (braids.size() == 1) e->braid = braids[0];
    else if (apart)
      for (const auto& b : braids) {
        e->braid.insert(e->braid.end(), b.begin(), b.end());
        e->joined.push_back(static_cast<int>(b.size()));
      }
    else {
      Atom alt;
      alt.kind = Atom::Seq;
      alt.alt = true;
      alt.elongate = lengthOf(braids[0]);
      alt.layers.emplace_back();
      for (auto& b : braids) {
        Atom lap;
        lap.kind = Atom::Seq;
        lap.layers.push_back(b);
        alt.layers[0].push_back(lap);
      }
      e->braid.push_back(alt);
    }
    cells_[c.name] = derived_.emplace("filled:" + c.name, std::move(e)).first->second.get();
    return true;
  }

  // The keys held written anew into the cells `lay` was told of: what was read from them forgotten, all else kept. Call
  // it only where `rekeys()`; false where the piece so held is refused, as `lay` would.
  bool rekeys() const { return rekeys_; }
  bool rekey() {
    struckAt_.clear();
    led_.reset();
    error_.clear();
    const std::set<const Cell*> was = std::move(keyed_);
    keyed_.clear();
    for (const Cell* c : was) lines_.erase(c), clocks_.erase(c), taps_.erase(c);
    laps_.clear();  // (a stream's laps read what the keys may have moved)
    return readable(&was);
  }

  const std::string& error() const { return error_; }

  // A table of voices a line reads (`&kit &lo &mid &hi`): each entry a voice by name; empty where it is anything else.
  std::vector<const Cell*> voiceTable(const Cell& t) const {
    std::vector<const Cell*> out;
    if (t.hasStep || t.hasOver) return out;
    for (const Atom& a : t.braid) {
      const Cell* v = a.kind == Atom::Cellref && !a.moved() && a.repeat == 1 && a.elongate == 1 ? find(a.ref.name) : nullptr;
      if (!v || !isVoice(*v)) return {};
      out.push_back(v);
    }
    return out;
  }
  // The voice a step of a line over a table of voices picks: its entry, round the table.
  const Cell* voiceOf(const Cell& line, double value, bool pitched) const {
    const Cell* t = find(line.over.name);
    if (!t) return nullptr;
    const std::vector<const Cell*> vs = voiceTable(*t);
    if (vs.empty() || pitched) return nullptr;
    const int n = static_cast<int>(vs.size()), d = static_cast<int>(std::floor(value));
    return vs[static_cast<size_t>(((d % n) + n) % n)];
  }

  // The voices a renderer plays (render.ts heardVoices), in the order the piece first plays them. A voice sent only to
  // a MIDI card is one too: cells sounds it on the card at its MIDI gain (realize.ts heardGains).
  std::vector<std::string> heardVoices() const {
    std::vector<std::string> out;
    auto add = [&](const std::string& n) {
      if (std::find(out.begin(), out.end(), n) == out.end()) out.push_back(n);
    };
    for (const Cell* d : drones_) add(d->name);
    for (const Track& t : tracks_) {
      if (t.off) continue;
      if (t.voice) add(t.ring ? t.voice->name + "*" + t.ring->name : t.voice->name);
      if (!t.voice && t.line && t.line->hasOver)
        if (const Cell* tb = find(t.line->over.name))
          for (const Cell* v : voiceTable(*tb)) add(v->name);
      std::vector<std::pair<int, std::string>> kit;
      for (const auto& [name, k] : t.kit) kit.emplace_back(k, name);
      std::sort(kit.begin(), kit.end());
      for (const auto& [k, name] : kit) add(name);
    }
    return out;
  }

  // The points of a voice's own waveform, of a cell of `cells` with no piece laid (Press::drawnAs).
  static bool waveOf(const std::vector<Cell>& cells, const Cell& c, wave::Points* out) {
    if (!isVoice(c) || c.param("s") || c.blank) return false;
    const auto p = std::make_unique<Planner>();  // (too large for a board's stack)
    for (const Cell& x : cells) p->cells_[x.name] = &x;
    return p->waveOf(c, out);
  }
  // The sound tapes of the piece (write= a mix): their settings, heads, what records onto them and their returns.
  const std::vector<TapeSpec>& tapes() const { return tapes_; }
  // The resonators of the piece (body=): their bodies, exciters, levels to the card and what drives them.
  const std::vector<BodySpec>& bodies() const { return bodies_; }

  // Each moving tape's speed from `from` to `to` (schedule.ts tapeSpeeds): `out(tape, at, speed)` at every multiple of
  // 0.05 s from the one at or before `from` to the one at or after `to`. A tape that runs steadily, on real time with
  // no dropouts or wandering heads, gives none.
  template <typename Out>
  void tapeSpeeds(double from, double to, Out&& out) const {
    for (size_t i = 0; i < tapes_.size(); i++) {
      const TapeSpec& tp = tapes_[i];
      const Cell* tape = find(tp.name);
      if (!tape) continue;
      bool wanders = false;
      for (const auto& h : tp.heads) wanders = wanders || h.wander > 0;
      TapeMotion m;
      if (!motionOf(*tape, &m)) continue;
      if (!m.moving && !tp.dropout && !wanders) continue;
      for (long k = static_cast<long>(std::floor(from / 0.05 + 1e-6)); k <= static_cast<long>(std::ceil(to / 0.05 - 1e-6)); k++) {
        const double x = static_cast<double>(k) * 0.05;
        out(i, x, m.speed(x));
      }
    }
  }

  // How long the piece's line of notes takes to come round, in seconds: the longest of those on a steady clock of their
  // own; 0 where none is (a line of one step,
  // a figure over a chord, as long as the chord).
  double lapSeconds() const {
    double most = 0;
    auto look = [&](const Cell* c) {
      if (!c || !c->hasStep || !c->figure.empty()) return;
      const Clock* k = plainClockOf(*c);
      const Line* l = lineOf(*c, true);
      if (k && l && l->steps.size() > 1 && k->size() == 1 && (*k)[0].rate > 0) most = std::max(most, l->length / (*k)[0].rate);
    };
    for (const Track& t : tracks_) {
      look(t.line);
      for (const Mod& m : t.mods) look(m.first);
    }
    return most;
  }

  // The notes that start in [from, to), in no particular order.
  std::vector<Note> between(double from, double to) const { return laid(from, to, false); }

  // The lasting notes that sound across `at`: those of the lines stepped by the keys held. No other line is laid, so
  // its cost doesn't grow with how long the piece has played (a held step reaches back HELD_STEP seconds).
  std::vector<Note> lastingAt(double at) const {
    std::vector<Note> out;
    if (!(at > 0)) return out;
    for (Note& n : laid(std::max(0.0, at - HELD_STEP), at, true))
      if (n.lasting && !n.off && n.at + n.dur > at + 1e-9) out.push_back(std::move(n));
    return out;
  }

 private:
  // The notes that start in a window, of every line, or of the lines stepped by the keys held alone.
  std::vector<Note> laid(double from, double to, bool lastingOnly) const {
    std::vector<Note> out;
    if (!lastingOnly) for (const Cell* d : drones_) {
      if (from > 0) continue;
      Note n;
      n.at = 0;
      n.dur = DRONE_SECONDS;
      n.voice = d->name;
      n.freq = baseFreq(*d);
      n.held = true;
      // (at its own gain=, as a voice a line plays is)
      if (const Value* g = d->param("gain"); g && g->isNumber) n.gains[0] = n.gains[1] = g->number;
      out.push_back(n);
    }
    for (const Track& t : tracks_) {
      if (lastingOnly && !(t.line && heldClock(*t.line))) continue;
      const size_t was = out.size();
      notes(t, from, to, out);
      if (!t.selects.empty()) {
        // (switched by a band: only the notes that start where its selectors all pick it, each cut where they stop)
        size_t keep = was;
        for (size_t k = was; k < out.size(); k++) {
          double until = INFINITY;
          bool on = true;
          for (const Track::Select& sel : t.selects) {
            double end;
            if (!picked(sel, out[k].at, &end)) on = false;
            else until = std::min(until, end);
          }
          if (!on) continue;
          if (out[k].at + out[k].dur > until) out[k].dur = until - out[k].at;
          out[keep++] = out[k];
        }
        out.resize(keep);
      }
      if (t.off)
        for (size_t k = was; k < out.size(); k++) out[k].off = true;
    }
    return out;
  }

  // A choice of sequences a step is in, `[0 2|4]` (subseq.ts Chosen): it sounds where option `is` of `of` is drawn, once a
  // lap of the choice's own frame, which begins `lap` laps from the step's own, at step `at`; `id` where it stands in its
  // braid, `1/0.2` the third step of the first option of the second's.
  struct Chosen {
    std::string id;
    int of = 1, is = 0;
    long lap = 0;
    double at = 0;
  };
  // A chance read from cells where the step begins (flatten.ts MovingChance, decision 143): the first of them that sounds
  // then, a step's own `x?&p` before its line's `chance=&q`, else the line's number.
  struct MovingChance {
    const std::string* from[2] = {nullptr, nullptr};
    double otherwise = .5;
  };
  // A ratchet whose count a cell gives, `x*&r` (subseq.ts Ratchet, cells decisions 143 and 155): what it holds is placed
  // once, its frame the whole step, and copied as often as the cell reads where the frame begins.
  struct Ratchet {
    const std::string* cell = nullptr;
    double offset = 0, share = 1;  // where the step sits in its frame, as shares of it
    int of = 1, is = 0;            // the laps of what it holds that the step sounds on: n of them go by in a lap of the frame
    std::vector<std::array<long, 3>> laps;  // its frame's lap from the lap around it: each (lap * [0] + [1]) / [2], the outermost first
    std::vector<Chosen> picks;  // the choices it is in there, each `at` a share of a lap of what it holds
    long inner(long lap) const {
      for (const auto& [mul, add, div] : laps) lap = static_cast<long>(std::floor(static_cast<double>(lap * mul + add) / static_cast<double>(div)));
      return lap;
    }
  };
  static bool onLap(long lap, int of, int is) { return of <= 1 || ((lap % of) + of) % of == is; }
  // A number written where a step reads it from a cell, in a braid and in what its brackets hold.
  static void writeAmount(std::vector<Atom>& atoms, const Cell::Hole& h, double v) {
    for (Atom& a : atoms) {
      if (h.placeholder == 1) {
        if (a.countBy == h.ref.name) a.subdivide = static_cast<int>(v), a.countBy.clear();
      } else if (h.form == "chance=p") {
        if (a.bareBy == h.ref.name) a.bare = v, a.bareBy.clear();
      } else if (a.chanceBy == h.ref.name) a.chance = v, a.chanceBy.clear();
      for (auto& layer : a.layers) writeAmount(layer, h, v);
    }
  }
  // Whether a step sounds on `lap` with each of its ratchets counted once: what a line read as a held value holds.
  static bool soundsOnce(const std::vector<Ratchet>& ratchets, long lap) {
    for (const Ratchet& r : ratchets)
      if (!onLap(lap = r.inner(lap), r.of, r.is)) return false;
    return true;
  }

  // A step of a line, flattened: where it starts and how long it lasts, in the line's steps; what it plays.
  struct Step {
    double at = 0, len = 1;
    bool rest = false;
    double value = 0;
    int alter = 0;
    bool pitched = false;
    const Cell* voice = nullptr;  // a voice struck by name (a line of voices)
    double level = 1;             // a hit's own gain
    int tone = 0, tones = 1;      // a note of a chord, `[0,4,7]`: which, as written, and of how many (flatten.ts tone)
    double transpose = 0;         // grid steps after its tables, the ^$n of each reference it was spliced through
    double chance = -1;           // x?p: what drops it on a lap (realize.ts drawnIn), those written; -1, never
    std::vector<MovingChance> moving;       // (beside it, those read from cells: `chance` then the written ones' alone, 0 if none)
    std::vector<Chosen> chosen;             // the `[a b|c]` it is in
    std::vector<Ratchet> ratchets;          // the `x*&r` it is in, the outermost first
    std::vector<std::pair<double, int>> options;  // [a|b|c]: one drawn a lap, value and accidental
    int of = 1, is = 0;           // <a b>, x/n: it sounds on the laps whose number mod `of` is `is` (subseq.ts Laps)
    const Expr* sum = nullptr;    // a value sum (decision 079, `[&u + &e * -.45]`): its value read where it is read
    const Cell* table = nullptr;  // the table it reads (flatten.ts: its cell's over=, else its splicer's); null, its line's
  };
  // A line flattened: its steps over one lap, and how many steps a lap lasts.
  struct Line {
    std::vector<Step> steps;
    double length = 0;
    bool drawn = false;  // a step of it is left to chance or a choice: read by what draws it, a track's line, a series, an amount
    bool lapped = false;  // a step of it sounds on some laps alone (<a b>, x/n): read the same way
  };
  // How far from where it stands a step's copies may lie, in steps: no further than the frames it is struck in are long,
  // one inside another (`x*&r` in a bracket struck `*&q`, or slowed over laps).
  static double spreadOf(const Step& x) {
    double s = 0;
    for (const Ratchet& r : x.ratchets) s += x.len / r.share;
    return s;
  }
  static bool draws(const Step& x) {
    return x.chance >= 0 || !x.options.empty() || !x.chosen.empty() || std::any_of(x.ratchets.begin(), x.ratchets.end(), [](const Ratchet& r) { return !r.picks.empty(); });
  }
  // What a mix's term is, multiplied out: the line it plays, the voice (where the line names none), its gain and the
  // cells its level is read from.
  struct Term {
    const Cell* line = nullptr;
    const Cell* voice = nullptr;
    const Cell* ring = nullptr;  // the voice it is multiplied by (`&a * &b`, decision 156)
    double gain = 1;
    std::vector<const Cell*> levels;
    std::string instrument;
    // a pitch sum's (`(&tune + &bass + 12) * &lead`): its lines besides `line`, each with its sign, then its numbers
    std::vector<std::pair<const Cell*, int>> pitches;
    double offset = 0;
    bool ampLed = false;  // its line a volume (map=amp) that steps, its notes at the voice's own pitch
    bool led = false;  // its line chosen from its pitch terms (`lead`), the rest held under it: once, in a mix's own mix
    const Cell* gate = nullptr;  // the gate it plays through, where a band's selector switches it (band.ts)
    const Cell* lock = nullptr;  // the mix whose snap= moves its pitch onto that mix's table (#1246)
    const Cell* env = nullptr;  // an envelope in its product (map=adsr), shaping its notes in place of its voice's
    std::vector<const Cell*> path;  // the mixes it is found in, the outermost first
    const Cell* head = nullptr;  // a tape's read head it plays off (its line the tape's write=)
    bool sound = false;          // (that head's tape one of sound: what it reads returns to the card, tapes())
  };
  // A held term of a pitch sum under the line that starts the notes: its sign.
  using Mod = std::pair<const Cell*, int>;
  // One line on one voice (or a line of voices), as the outputs that play it hear it: on a card, and on MIDI cards.
  struct Track {
    const Cell* line = nullptr;
    const Cell* voice = nullptr;
    const Cell* ring = nullptr;  // (Term::ring)
    std::vector<const Cell*> levels;
    std::vector<Mod> mods;  // the held terms of its pitch sum, read under its notes
    double offset = 0;      // the numbers of its pitch sum, in semitones
    bool heard = false;
    double gain = 1;
    bool sided = false;  // on a card of two steps: its first heard on the left alone, its second on the right
    double sides[2] = {0, 0};  // (there: its gain on each side)
    std::string instrument;
    std::vector<Midi> midi;
    std::map<std::string, int> kit;  // a line of voices: each voice's number in the piece's grooves
    bool ampLed = false;  // (Term::ampLed)
    const Cell* lock = nullptr;  // (Term::lock)
    bool off = false;  // something it plays through switched off (realize.ts outputOn): its notes laid, not heard
    const Cell* gate = nullptr;  // (Term::gate)
    const Cell* env = nullptr;  // (Term::env)
    std::vector<const Cell*> path;  // (Term::path)
    const Cell* head = nullptr;  // (Term::head: its notes played off a tape, tapeNotes)
    // a stream (decision 085, #792): its line a fill of a built-in plugin-fragment with a lap, its notes what the law's
    // code writes lap by lap, read by the language (realize.ts streamOf, lawLap)
    const laws::Law* law = nullptr;
    // a band's selectors that switch its gate (band.ts banded): each the entry that picks it, of how many
    struct Select {
      const Cell* cell = nullptr;
      int entry = 0, entries = 1;
    };
    std::vector<Select> selects;
  };

  // Each line's clock and steps read, or the piece refused; of the cells in `only` alone, where given.
  bool readable(const std::set<const Cell*>* only) {
    // (what a line reads as each of its steps begins, a count, a chance or a share: where it can't be read, never taken as
    // the number a rest there stands for)
    std::set<std::string> amounts = amounts_;
    for (const auto& [line, by] : shares_) amounts.insert(by);
    for (const std::string& n : amounts) {
      const Cell* c = find(n);
      double v;
      if (c && (!only || only->count(c)) && !amountAt(n, 0, &v)) return fail("&" + n + ", read by another line at each of its steps: its clock or a step it holds is not read yet");
    }
    for (const Track& t : tracks_) {
      if (!only || only->count(t.line)) {
        Clock ck;
        Line l;
        if (!clock(*t.line, &ck)) return fail("&" + t.line->name + "'s clock (step=) is not read yet");
        // (a line on a swung or bent meter is placed through it as a tap or a line driven from one, an uneven meter's
        // beats as its pulses; read otherwise, as a loop= or a cycle(…), not yet)
        if (onMovingMeter(*t.line) && !swungTap(*t.line))
          return fail("&" + t.line->name + ": a line on a swung or bent meter read this way is not read yet");
        if (!flatten(*t.line, l, 1, 0, true)) return fail("&" + t.line->name + ": a step it holds is not read yet");
        for (const Step& x : l.steps)
          if (x.sum) return fail("&" + t.line->name + ": a line of value sums played as notes is not read yet");
        if (l.drawn && !drawSeed(*t.line)) return fail("&" + t.line->name + ": steps left to chance, drawn on what a cell of no seed= plays, a form its key is not read from yet");
      }
      for (const Cell* lc : t.levels) {
        double v;
        if (only && !only->count(lc)) continue;
        if (!levelAt(*lc, 0, &v)) return fail("&" + lc->name + " as a level is not read yet");
      }
    }
    return true;
  }

  bool ok() const { return error_.empty(); }
  bool fail(const std::string& why) {
    if (error_.empty()) error_ = why;
    return false;
  }

  const Cell* find(const std::string& n) const {
    auto it = cells_.find(n);
    if (it == cells_.end()) {
      auto d = derived_.find(n);  // (a cell laid within a range, spliced in one that is: laidWithin)
      return d == derived_.end() ? nullptr : d->second.get();
    }
    touch(*it->second);
    return it->second;
  }

  // What is read from the keys held: a cell looked up, or a line, clock or tap kept, notes it in `touched_`, and what
  // is worked out meanwhile is kept as theirs (`keyed_`), for `rekey` to forget.
  void touch(const Cell& c) const {
    if (touched_) return;
    if (&c == keyCells_[0] || &c == keyCells_[1] || (!keyed_.empty() && keyed_.count(&c))) touched_ = true;
  }
  struct Reading {
    const Planner& p;
    const Cell& c;
    const bool before = p.touched_;
    Reading(const Planner& planner, const Cell& cell) : p(planner), c(cell) { p.touched_ = false, p.touch(c), p.reads_++; }
    ~Reading() {
      p.reads_--;
      if (p.touched_) p.keyed_.insert(&c);
      p.touched_ = p.touched_ || before;
    }
  };

  // A cell a mix reads, turned or picked there (`&e[<<]`, `&e[0:4]`): a line of its own, the cell spliced in so turned,
  // on the cell's clock and table (realize.ts series; read as values, `climbs` false, its wrapped units climb no lap).
  const Cell* find(const Ref& r, bool climbs = true) const {
    const Cell* base = find(r.name);
    if (base && !r.digit.empty()) return r.moved() ? nullptr : digitOf(*base, r.digit);
    if (!base || !r.moved()) return base;
    if (isVoice(*base) || isMix(*base) || base->blank) return nullptr;
    const Pick& p = r.pick;
    const std::string key = r.name + "[" + std::to_string(r.shift) + ":" + std::to_string(p.kind) + ":" + std::to_string(p.abs) + ":" +
                            (p.hasFrom ? std::to_string(p.from) : "") + ":" + (p.hasTo ? std::to_string(p.to) : "") + ":" +
                            std::to_string(p.step) + ":" + std::to_string(p.i) + (climbs ? "]" : "]v");
    auto it = derived_.find(key);
    if (it != derived_.end()) return it->second.get();
    auto c = std::make_unique<Cell>(*base);
    c->name = key;
    c->mirror = false;
    Atom a;
    a.kind = Atom::Cellref;
    a.ref.name = base->name;
    a.shift = r.shift;
    a.pick = p;
    a.climbs = climbs;
    c->braid.assign(1, a);
    turned_[key] = base->name;
    return derived_.emplace(key, std::move(c)).first->second.get();
  }
  // A digit by name (digits.ts, decision 111): the cell that counts it, held, so it starts no notes. A meter's `.beat`
  // (which beat of the bar, a step each beat) and `.pulse` (which pulse of its beat), a stepped line's `.step` (which
  // entry, on its own clock); the others (.hit, .bar, .lap) not yet: null.
  const Cell* digitOf(const Cell& base, const std::string& digit) const {
    const std::string key = base.name + "." + digit;
    auto it = derived_.find(key);
    if (it != derived_.end()) return it->second.get();
    auto c = std::make_unique<Cell>();
    c->name = key;
    c->hold = true;
    c->blank = false;
    c->hasStep = true;
    auto note = [](double v, int elongate = 1, int subdivide = 1) {
      Atom a;
      a.kind = Atom::Note;
      a.value = v;
      a.elongate = elongate;
      a.subdivide = subdivide;
      return a;
    };
    if (digit == "beat" || digit == "pulse") {
      if (base.perBeat <= 0) return nullptr;
      const std::vector<int> widths = beatsOf(base);
      c->step.kind = mc::cells::Step::Tap;
      c->step.name = digit;
      for (size_t b = 0; b < widths.size(); b++)
        if (digit == "beat") c->braid.push_back(note(static_cast<double>(b)));
        else
          for (int k = 0; k < widths[b]; k++) c->braid.push_back(note(k));
    } else if (digit == "hit") {
      // (which hit of its lap, held until the next: digits.ts countedTokens; a generator moving at its lap counts each)
      if (!base.hasStep || base.blank) return nullptr;
      c->step = base.step;
      std::function<bool(const std::vector<Atom>&, std::vector<Atom>*)> count = [&](const std::vector<Atom>& in, std::vector<Atom>* out) {
        int hits = 0;
        for (const Atom& a : in) {
          if (a.kind != Atom::Note && a.kind != Atom::Rest) return false;
          for (int r = 0; r < std::max(1, a.repeat); r++) {
            Atom n = note(a.kind == Atom::Note ? hits++ : std::max(0, hits - 1), a.elongate, a.subdivide);
            out->push_back(n);
          }
        }
        return true;
      };
      const std::vector<Atom>& b = base.braid;
      if (b.size() == 1 && b[0].kind == Atom::Seq && b[0].alt && b[0].layers.size() == 1) {
        Atom alt = b[0];
        for (Atom& lap : alt.layers[0]) {
          if (lap.kind != Atom::Seq || lap.alt || lap.layers.size() != 1) return nullptr;
          std::vector<Atom> got;
          if (!count(lap.layers[0], &got)) return nullptr;
          lap.layers[0] = got;
        }
        c->braid.push_back(alt);
      } else if (!base.joined.empty()) {
        // (laps of differing length, one after another: each its own count)
        size_t from = 0;
        for (int n : base.joined) {
          if (!count(std::vector<Atom>(b.begin() + static_cast<long>(from), b.begin() + static_cast<long>(from) + n), &c->braid)) return nullptr;
          from += static_cast<size_t>(n);
        }
      } else if (!count(b, &c->braid)) return nullptr;
    } else if (digit == "step") {
      if (!base.hasStep || base.blank) return nullptr;
      c->step = base.step;
      size_t lap = 0, in = 0, start = 0;
      for (const Atom& a : base.braid) {
        if (lap < base.joined.size() && in++ == static_cast<size_t>(base.joined[lap])) lap++, in = 1, start = c->braid.size();
        for (int k = 0; k < std::max(1, a.repeat); k++) c->braid.push_back(note(static_cast<double>(c->braid.size() - start), a.elongate, a.subdivide));
      }
    } else return nullptr;
    return derived_.emplace(key, std::move(c)).first->second.get();
  }

  // A meter's beats, each its pulses (meter.ts signatureOfLevels): from each mark but . and , to the next.
  static std::vector<int> beatsOf(const Cell& m) {
    std::vector<int> starts;
    for (size_t i = 0; i < m.braid.size(); i++)
      if (i == 0 || m.braid[i].value <= 2) starts.push_back(static_cast<int>(i));
    std::vector<int> out;
    for (size_t i = 0; i < starts.size(); i++) out.push_back((i + 1 < starts.size() ? starts[i + 1] : static_cast<int>(m.braid.size())) - starts[i]);
    return out;
  }
  static bool uneven(const Cell& m) {
    const std::vector<int> w = beatsOf(m);
    for (int x : w)
      if (x != w[0]) return true;
    return false;
  }
  // A line on an uneven meter's beats (`step=beat` in 3+2+2): its steps laid on the meter's pulses, each beat as long
  // as its pulses (meter.ts tapPositions), so its clock is the pulse's.
  bool beatTapped(const Cell& c) const {
    const Cell* m = meter();
    return c.hasStep && c.step.kind == mc::cells::Step::Tap && c.step.name == "beat" && m && uneven(*m);
  }
  bool onBeats(Line& l) const {
    const std::vector<int> w = beatsOf(*meter());
    const int nb = static_cast<int>(w.size());
    int P = 0;
    std::vector<int> cum;
    for (int x : w) cum.push_back(P), P += x;
    if (!(l.length > 0) || std::fabs(l.length - std::round(l.length)) > 1e-9) return false;
    const long L = std::lround(l.length);
    long laps = 1;
    while ((L * laps) % nb) laps++;
    auto pos = [&](double x) {
      const double j = std::floor(x + 1e-9);
      const long k = static_cast<long>(j);
      const long bar = k / nb, in = k % nb;
      return bar * P + cum[in] + (x - j) * w[in];
    };
    Line out = l;
    out.steps.clear();
    for (long lap = 0; lap < laps; lap++)
      for (Step x : l.steps) {
        const double a = lap * l.length + x.at, b = a + x.len;
        x.at = pos(a);
        x.len = pos(b) - x.at;
        out.steps.push_back(x);
      }
    out.length = static_cast<double>(L * laps / nb * P);
    l = out;
    return true;
  }

  // A cell that is one number and nothing else (valuesum.ts numberCellOf): no clock, table, map, move or sound, its braid
  // one plain number.
  static bool numberCell(const Cell& c) {
    if (c.blank || c.hasStep || c.hasOver || !c.map.empty() || c.hasEnv || c.hasPitch || c.hasTonic || c.hasShift || c.hasStride) return false;
    if (!c.params.empty() || !c.paramCells.empty() || c.braid.size() != 1 || c.hold || c.helix != 0) return false;
    const Atom& a = c.braid[0];
    return a.kind == Atom::Note && !a.pitched && a.alter == 0 && a.repeat == 1 && a.elongate == 1 && a.subdivide == 1 && !a.chancy && !a.hasLevel;
  }
  static bool isVoice(const Cell& c) {
    // (a ramp with an envelope, `ramp 0 1 loop=C4 env=&e`, a waveform of its own: sorts.ts 'wave')
    if (c.map == "lin" && (!c.blank || c.helix != 0) && !c.param("s") && ((c.hasEnv && !c.hold) || isWave(c))) return true;
    if (!c.map.empty()) return false;
    if (c.blank) return c.param("s") || (c.hasStep && c.step.whole) || c.drumNote >= 0 || c.hasEnv;
    // (a braid of no s=: its own waveform, wave.h; a voice where it has an envelope, or turns at an audio rate)
    return !c.param("s") && ((c.hasEnv && !c.hold) || isWave(c));
  }
  // A braid turning 20 times a second or more with no sound of its own (sorts.ts 'wave', CV_LAPS): a waveform, ramped
  // or not; what a bracket, a choice or `hold` in it does to one turn is drawn into it (waveOf).
  static bool isWave(const Cell& c) {
    if (!c.hasStep || c.step.kind != mc::cells::Step::Rate || !(c.map.empty() || c.map == "lin")) return false;
    if (c.blank) return c.map == "lin" && c.helix != 0 && !c.param("s") && c.step.whole && c.step.perSecond >= 20;
    for (const Atom& a : c.braid)
      if (a.kind == Atom::Mix || (a.kind == Atom::Cellref && !c.step.whole)) return false;  // (a mix is an instrument; how many steps a cell spliced in has isn't counted here)
    double k = 0;
    for (const Atom& a : c.braid) k += a.repeat * a.elongate;  // (its steps as they play: `0!16` is sixteen, cells #1044)
    k = std::max(1.0, k);
    return (c.step.whole ? c.step.perSecond : c.step.perSecond / k) >= 20;
  }
  // A wave beside a sound, or in a pitch sum, is a pitch or a level that moves (sorts.ts 'wave'); one with an envelope is a
  // sound wherever it is.
  static bool bendable(const Cell& c) { return isWave(c) && !c.hasEnv; }
  // The points of a cell's own waveform over one turn (wave.ts waveform, over flatten.ts): each number its braid lays, those
  // of every turn of `<a b>` and every option of `[a b|c]` at once, `[a|b]` its first, a chance as if it sounds. False for a
  // voice of another sound, or where a step isn't a number.
  bool waveOf(const Cell& c, wave::Points* out) const {
    if (c.param("s") || c.paramCell("s") || c.blank) return false;
    *out = wave::Points{};
    Line l;
    std::vector<const Atom*> atoms;
    for (const Atom& a : c.braid) atoms.push_back(&a);
    if (c.scan || c.hasShift || !flattenAtoms(atoms, l, 1, 0, 0, 0, tableOf(c, nullptr))) return false;
    ordered(l);
    for (const Step& x : l.steps) {
      // (a count read from a cell, `x*&r`: one that is a number is written in when the piece is laid, and not where only the
      // cells are at hand)
      if (x.voice || x.sum || !x.ratchets.empty()) return false;
      if (!x.rest) out->add(x.at, x.len, x.value + x.alter);
    }
    out->total = l.length;
    return true;
  }
  // A mix: its braid one mix and no clock of its own (a loop= on it is a pitch its layers' own loop= stand over: an
  // instrument of layers, `&pad [&a * .5, &b * .5] loop=C5`).
  bool isMix(const Cell& c) const {
    return !c.blank && c.braid.size() == 1 && c.braid[0].kind == Atom::Mix && (!c.hasStep || (c.step.whole && c.step.kind == mc::cells::Step::Rate));
  }
  // A card or a MIDI card (its braid a mix, or mixes and cells, one a channel), or a bare mix no other mix plays.
  bool isOutputCell(const Cell& c) const {
    if (c.blank || c.hasStep) return false;
    if (c.map == "sample" || c.map == "midi") {
      for (const Atom& a : c.braid)
        if (a.kind != Atom::Mix && a.kind != Atom::Cellref && a.kind != Atom::Rest) return false;
      return true;
    }
    return isMix(c) && isOutput(c) && voiced(c, 0);
  }
  // Does a mix sound: a voice, a gate or a sounding mix in it (a value sum, `[&f * .35 + .65]`, is a level, no output)?
  bool voiced(const Cell& c, int depth) const {
    if (depth > 8) return false;
    if (isVoice(c) || (c.param("play") && !c.blank)) return true;
    if (!isMix(c)) return false;
    std::function<bool(const Expr&)> in = [&](const Expr& e) {
      if (e.kind == Expr::Cellref) {
        const Cell* x = find(e.ref.name);
        return x && voiced(*x, depth + 1);
      }
      for (const Expr& y : e.items)
        if (in(y)) return true;
      return false;
    };
    for (const Expr& e : c.braid[0].terms)
      if (in(e)) return true;
    return false;
  }
  // ---- a bracket of names, read as steps where it is steps (compiler/brackets.ts, cells decision 155)

  static bool holdsMix(const Atom& a) {
    if (a.kind == Atom::Mix) return true;
    for (const auto& layer : a.layers)
      if (std::any_of(layer.begin(), layer.end(), holdsMix)) return true;
    return false;
  }
  // A line whose brackets are its entries or what it plays: a card's channels, a role's gates, a gate's voices.
  static bool entries(const Cell& c) { return c.map == "sample" || c.map == "midi" || c.map == "role" || c.param("play"); }
  // A name in a bracket, as it is or so many times over (`[&a*2]`): the step it is.
  static bool namedStep(const Expr& e, Atom* out) {
    const Expr* r = &e;
    if (e.kind == Expr::Prod) {
      if (e.items.size() != 2 || e.items[1].kind != Expr::Num) return false;
      const double n = e.items[1].value;
      if (!(n >= 1 && n <= 1024) || n != std::floor(n)) return false;
      r = &e.items[0], out->subdivide = static_cast<int>(n);
    }
    if (r->kind != Expr::Cellref || !r->ref.slot.empty()) return false;
    out->kind = Atom::Cellref, out->ref = r->ref, out->pick = r->ref.pick, out->shift = r->ref.shift;
    out->ref.pick = Pick{}, out->ref.shift = 0;
    out->hasLevel = r->hasLevel, out->level = r->level;
    return true;
  }
  // What sounds: a voice, a card, a gate, a read head, a mix; never a step but a voice, which strikes.
  bool soundsInBracket(const std::string& name, int depth) const {
    const Cell* c = find(name);
    if (!c || depth > 8 || isVoice(*c) || c->readHead || entries(*c)) return true;
    if (c->braid.size() != 1 || c->braid[0].kind != Atom::Mix) return false;
    Atom a = c->braid[0];
    return !(a.terms.size() == 1 && valueSum(a.terms[0], 0)) && !bracketSteps(a, true, depth + 1);
  }
  // `a` as a bracket of steps, or false where it is a mix or a chord of voices; alone on its line, `[&a*2]` is a value
  // times 2, and lines on clocks of their own are the stack a gate plays (#287).
  bool bracketSteps(Atom& a, bool alone, int depth = 0) const {
    std::vector<std::vector<Atom>> layers;
    bool over = false, voices = true;
    for (const Expr& e : a.terms) {
      Atom s;
      if (!namedStep(e, &s)) return false;
      const Cell* c = s.ref.digit.empty() ? find(s.ref.name) : find(s.ref);
      const bool voice = c && isVoice(*c);
      over = over || s.subdivide > 1, voices = voices && voice;
      if (!voice && s.ref.digit.empty() && soundsInBracket(s.ref.name, depth)) return false;
      if (alone && (voice || (c && c->hasStep))) return false;
      layers.push_back({s});
    }
    if (layers.empty() || (alone && over) || (!over && voices)) return false;
    a.kind = Atom::Seq, a.layers = std::move(layers);
    a.terms.clear(), a.exprs.clear();
    return true;
  }
  bool readBrackets(Atom& a, bool alone) const {
    if (a.kind == Atom::Mix) return bracketSteps(a, alone);
    bool any = false;
    for (auto& layer : a.layers)
      for (Atom& x : layer) any = readBrackets(x, false) || any;
    return any;
  }

  // An output: a card, a MIDI card, or a bare mix no other cell plays or reads.
  bool isOutput(const Cell& c) const {
    if (c.map == "sample" || c.map == "midi") return true;
    if (!c.map.empty()) return false;
    for (const auto& [name, o] : cells_) {
      // (a mix a tape records, a resonator is driven by or a compressor listens to is heard there alone, bindings.ts reads)
      for (const char* k : {"write", "excite", "compressorkey"})
        if (const Value* v = o->param(k); v && !v->isNumber && v->text == c.name) return false;
      if (isMix(*o))
        for (const Expr& e : o->braid[0].terms)
          if (mentions(e, c.name)) return false;
      // (a card's step that is the mix plays it: no output of its own)
      if (o->map == "sample" || o->map == "midi")
        for (const Atom& a : o->braid) {
          if (a.kind == Atom::Cellref && a.ref.name == c.name) return false;
          // (or a step of terms that names it, `[&i, &k * .5] [&i, &l * .5]`)
          if (a.kind == Atom::Mix)
            for (const Expr& e : a.terms)
              if (mentions(e, c.name)) return false;
        }
    }
    return true;
  }
  static bool mentions(const Expr& e, const std::string& n) {
    if (e.kind == Expr::Cellref) return e.ref.name == n;
    for (const Expr& x : e.items)
      if (mentions(x, n)) return true;
    return false;
  }

  // Does a term go through a mix that shapes its sound: an instrument's filters, grit, compressor or sends.
  static bool shaped(const Term& t) {
    return std::any_of(t.path.begin(), t.path.end(), [](const Cell* m) { return shaped(*m); });
  }
  static bool shaped(const Cell& mix) {
    for (const char* k : {"lpf", "hpf", "bpf", "ftype", "low", "mid", "high", "crush", "distort", "compressor", "room", "delay", "pan"})
      if (mix.param(k) || mix.paramCell(k)) return true;
    return false;
  }

  // A line that starts notes (outputs.ts articulates): it steps, and neither holds nor turns at an audio rate; a ramp that
  // loops moves under them.
  static bool startsNotes(const Cell& c) { return c.hasStep && !c.hold && (!c.step.whole || (c.map != "lin" && !c.blank && !isWave(c))); }
  // A volume that starts them where nothing pitched does.
  static bool gates(const Cell& c) { return c.hasStep && !c.hold && (c.map == "amp" || (c.map == "lin" && !c.step.whole)); }
  // A volume that steps starts the notes where nothing pitched does (outputs.ts): each of its steps a note at the voice's
  // own pitch, its value the note's level. A line that holds, or that never steps, starts none: alone on a
  // voice, or in a sum of such lines, it is the pitch the notes are at. Of several volumes that step the finest starts
  // them, the others levels under it. False where that is a form not read.
  bool ledByVolume(Term& t) {
    if (!t.voice || (t.line && (startsNotes(*t.line) || heldClock(*t.line) || t.gate || t.head || !t.pitches.empty()))) return true;
    const Cell* by = nullptr;
    double finest = 0;
    for (const Cell* lc : t.levels) {
      if (!gates(*lc)) continue;
      double r = 0;
      if (Clock ck; clock(*lc, &ck))
        for (const Seg& g : ck) r = std::max(r, g.rate);
      if (by && !(r > finest)) continue;
      by = lc, finest = r;
    }
    if (!by) return true;
    if (t.line) t.pitches.push_back({t.line, 1});
    t.line = by;
    t.ampLed = true;
    t.levels.erase(std::find(t.levels.begin(), t.levels.end(), by));
    return holdable(t.pitches);
  }

  // A mix read by name (a tape's write=, a resonator's excite=): each voice in it, its level there over its level on the
  // card. A mix is a place, its level counted once for whoever reads it (cells decision 149), and a voice's sound leaves
  // it at the card's level: this is what turns the one into the other. One gain a voice, so a voice whose lines are read
  // at different shares of what the card plays, or on one side of it alone, is refused; `how`: what it does, for the error.
  bool readLevels(const Cell& mix, const char* how, std::vector<std::pair<std::string, double>>* out) {
    std::vector<std::pair<const Track*, double>> read;  // (each track's level in the mix, summed over its terms)
    std::vector<std::pair<std::string, double>> bodies;
    for (const Expr& e : mix.braid[0].terms) {
      std::vector<Term> got;
      expand(e, Term{}, "", 0, got);
      if (!ok()) return false;
      for (Term& t : got) {
        if (t.sound || !t.voice) continue;  // (a head, or a kit: the caller's to read or refuse)
        if (isBody(*t.voice)) {
          // (a resonator rings once, at the sum of its levels, whatever strikes it)
          auto b = std::find_if(bodies.begin(), bodies.end(), [&](const auto& x) { return x.first == t.voice->name; });
          if (b == bodies.end()) bodies.push_back({t.voice->name, t.gain});
          else b->second += t.gain;
          continue;
        }
        if (!ledByVolume(t)) return false;
        const Track* on = nullptr;
        for (const Track& x : tracks_)
          if (x.line == t.line && x.voice == t.voice && x.ring == t.ring && sameLevels(x.levels, t.levels) && x.mods == t.pitches && x.offset == t.offset && x.ampLed == t.ampLed && x.gate == t.gate && x.lock == t.lock && x.env == t.env && x.head == t.head) {
            if (on) return fail("&" + t.voice->name + ": a voice that " + how + " and is heard two ways is not played yet");
            on = &x;
          }
        if (!on) return fail("&" + t.voice->name + ": a voice that " + how + " and isn't heard is not played yet");
        for (const Cell* m : on->path)
          if (shaped(*m)) return fail("&" + t.voice->name + ": a voice that " + how + " dry and is heard through &" + m->name + " is not played yet");
        auto r = std::find_if(read.begin(), read.end(), [&](const auto& x) { return x.first == on; });
        if (r == read.end()) read.push_back({on, t.gain});
        else r->second += t.gain;
      }
    }
    auto uneven = [&](const std::string& voice) { return fail("&" + voice + ": a voice that " + how + " at another balance than it is heard at is not played yet"); };
    auto over = [&](const std::string& voice, double gain, const double card[2], double* share) {
      if (card[0] != card[1] || card[0] == 0) return uneven(voice);
      return *share = gain / card[0], true;
    };
    for (const auto& [name, gain] : bodies) {
      const auto card = bodyCards_.count(name) ? bodyCards_[name] : std::array<double, 2>{0, 0};
      double share = 0;
      if (!over(name, gain, card.data(), &share)) return false;
      out->push_back({name, share});
    }
    std::map<std::string, double> shares;
    for (const auto& [t, gain] : read) {
      const double both[2] = {t->gain, t->gain};
      double share = 0;
      if (!over(t->voice->name, gain, t->sided ? t->sides : both, &share)) return false;
      auto [s, first] = shares.emplace(t->voice->name, share);
      if (first) out->push_back({t->voice->name, share});
      else if (std::fabs(s->second - share) > 1e-9 * std::max(1.0, std::fabs(share))) return uneven(t->voice->name);
    }
    // (and every line the voice plays is in it: one that isn't would be read all the same)
    for (const Track& t : tracks_)
      if (t.voice && shares.count(t.voice->name) && std::none_of(read.begin(), read.end(), [&](const auto& x) { return x.first == &t; })) return uneven(t.voice->name);
    return true;
  }

  // A resonator: a voice whose body= is one of the bodies (resonator.ts isBody).
  static bool isBody(const Cell& c) { return mc::cells::isBody(c); }

  // The piece's resonators (render.ts resonatorWiring, display.ts exciters): each body cell's settings and exciters,
  // its level panned, the resonators it is coupled to, and the voices and read heads its excite= mix drives it by.
  bool resonators(const std::vector<Cell>& cells) {
    bodies_.clear();
    for (const Cell& c : cells) {
      if (!isBody(c)) continue;
      if (!isVoice(c)) return fail("&" + c.name + ": a resonator that isn't a voice is not played yet");
      BodySpec b;
      std::string why;
      if (!readBody(cells, c, baseFreq(c), &b, &why)) return fail(why);
      if (!b.moves.empty() || !b.sound.empty())
        return fail("&" + c.name + ": a resonator's " + (b.moves.empty() ? b.sound[0].first : b.moves[0].key) + "= is played by an instrument alone, not in a piece yet");
      // (its gains: its level's mean, panned by its balance, as a mono sound is: render.ts panned)
      const auto lv = bodyLevels_.count(c.name) ? bodyLevels_[c.name] : std::array<double, 2>{0, 0};
      const double pan = lv[0] + lv[1] > 0 ? std::min(1.0, std::max(-1.0, (lv[1] - lv[0]) / (lv[0] + lv[1]))) : 0;
      const double x = ((pan + 1) / 2) * (3.14159265358979323846 / 2);
      b.gains[0] = ((lv[0] + lv[1]) / 2) * std::cos(x);
      b.gains[1] = ((lv[0] + lv[1]) / 2) * std::sin(x);
      if (const Value* cv = c.param("couple")) {
        const Cell* to = find(cv->text);
        if (!to || !isBody(*to)) return fail("&" + c.name + ": couple= a cell that isn't a resonator is not played yet");
        if (to->off || c.off) continue;
        const Value* k = c.param("coupling");
        b.couples.push_back({to->name, k && k->isNumber ? std::min(0.2, std::max(0.0, k->number)) : 0.02});
      }
      if (const Value* ev = c.param("excite")) {
        const Cell* m = find(ev->text);
        if (!m || !isMix(*m)) return fail("&" + c.name + ": excite= a cell that isn't a mix is not played yet");
        for (const Expr& e : m->braid[0].terms) {
          std::vector<Term> got;
          expand(e, Term{}, "", 0, got);
          if (!ok()) return false;
          for (const Term& t : got) {
            if (t.sound && t.head) {
              const Value* pv = t.head->param("play");
              if (!pv) return fail("&" + t.head->name + ": a read head of no tape");
              b.heads.push_back({pv->text, t.head->name, t.gain});
              continue;
            }
            if (!t.voice || shaped(t) || t.sound) return fail("&" + m->name + ": a resonator excited by a mix of this kind is not played yet");
            if (isBody(*t.voice)) return fail("&" + t.voice->name + ": a resonator that drives another by a mix is not played yet");
          }
        }
        std::vector<std::pair<std::string, double>> read;
        if (!readLevels(*m, "drives a resonator", &read)) return false;
        for (const auto& [voice, gain] : read) b.drives.push_back({voice, gain});
      }
      bodies_.push_back(std::move(b));
    }
    return true;
  }

  static double baseFreq(const Cell& v) { return v.hasStep && v.step.whole && v.step.kind == mc::cells::Step::Rate ? v.step.perSecond : DEFAULT_FREQ; }

  // ---- the outputs

  void output(const Cell& o) {
    std::vector<Term> terms;
    std::vector<int> channels;
    std::vector<std::string> named;  // (each term's mix named as its entry)
    int position = 1;                // (a step's channel: its place on the card, each repeat a step, `~!6`)
    // (each of its steps a channel on a MIDI card: a mix's terms, or a cell)
    for (size_t k = 0; k < o.braid.size(); k++) {
      std::vector<Expr> written = o.braid[k].terms;
      // (a step that is a mix, `&o map=sample &m &n`: its terms the card's own there, through no instrument)
      const Cell* stepMix = o.braid[k].kind == Atom::Cellref && !o.braid[k].moved() ? find(o.braid[k].ref.name) : nullptr;
      if (stepMix && isMix(*stepMix)) written = stepMix->braid[0].terms;
      else if (o.braid[k].kind == Atom::Cellref) {
        Expr e;
        e.kind = Expr::Cellref;
        e.ref = o.braid[k].ref;
        written.push_back(e);
      }
      const Cell* entry = o.braid[k].kind == Atom::Cellref ? find(o.braid[k].ref.name) : nullptr;
      const std::string mix = entry && (isMix(*entry) || (entry->param("play") && !entry->blank)) ? entry->name : "";
      for (const Expr& w : written) {
        Term t;
        // (a step that is a scale lock: its terms through its table, as a mix inside one is)
        if (stepMix && isMix(*stepMix) && stepMix->hasSnap) {
          if (!stepMix->hasOver) return void(fail("&" + stepMix->name + ": a scale lock with no table is not read yet"));
          t.lock = stepMix;
        }
        std::vector<Term> got;
        expand(w, t, "", 0, got);
        for (Term& x : got) {
          if (o.map.empty()) x.instrument = x.instrument.empty() ? o.name : x.instrument;
          terms.push_back(x);
          channels.push_back(o.map == "midi" ? position : static_cast<int>(k) + 1);
          named.push_back(mix);
        }
      }
      position += std::max(1, o.braid[k].repeat);
    }
    if (!ok()) return;
    // (a sound card of two steps sends its first left, its second right: outs.ts)
    const bool sides = o.map == "sample" && o.braid.size() == 2;
    for (size_t k = 0; k < terms.size(); k++) {
      Term& t = terms[k];
      const int side = sides ? channels[k] : 0;
      if (t.sound) {
        // a sound tape's read head in a mix (outputs.ts returns): what it reads back to the card at these gains
        if (t.voice || t.line || !t.pitches.empty() || !t.levels.empty() || t.env || t.gate || t.lock || o.map != "sample")
          return void(fail("&" + t.head->name + ": a sound tape's read head in a product, or on a card of no sound, is not played yet"));
        const Value* pv = t.head->param("play");
        TapeSpec* tp = nullptr;
        for (TapeSpec& x : tapes_)
          if (pv && x.name == pv->text) tp = &x;
        if (!tp) return void(fail("&" + t.head->name + ": its tape is not read"));
        TapeSpec::Return r;
        r.head = t.head->name;
        r.gains[0] = side == 2 ? 0 : t.gain;
        r.gains[1] = side == 1 ? 0 : t.gain;
        tp->returns.push_back(r);
        continue;
      }
      if (t.voice && isBody(*t.voice)) {
        // a resonator: its level to the card, each output that strikes it and each mix it rings in alone (render.ts
        // resonatorWiring); its notes strike it, whatever their level
        // (through mixes that shape nothing: an instrument's filters, grit and sends on it are not played yet)
        if (shaped(t)) return void(fail("&" + t.voice->name + ": a resonator through an instrument's filters or sends is not played yet"));
        if (!t.pitches.empty() || !t.levels.empty() || t.env || t.gate || t.lock || t.offset != 0 || o.map != "sample")
          return void(fail("&" + t.voice->name + ": a resonator moved, or on a card of no sound, is not played yet"));
        if (t.line && t.line != t.voice && (t.line->param("pan") || t.line->paramCell("pan"))) return void(fail("&" + t.line->name + ": pan= on a resonator's line is not played yet"));
        if (!switchedOff(o, t)) {
          const Value* vg = t.voice->param("gain");
          const double g = t.gain * (vg && vg->isNumber ? vg->number : 1);
          double l = side == 2 ? 0 : g, r = side == 1 ? 0 : g;
          auto& card = bodyCards_[t.voice->name];
          card[0] += side == 2 ? 0 : t.gain, card[1] += side == 1 ? 0 : t.gain;
          if (const Value* pan = t.voice->param("pan"); pan && pan->isNumber) {
            const double x = std::min(1.0, std::max(0.0, pan->number));
            l *= std::min(1.0, 2 * (1 - x));
            r *= std::min(1.0, 2 * x);
          }
          auto& lv = bodyLevels_[t.voice->name];
          lv[0] += l, lv[1] += r;
        }
        if (!t.line) continue;
      }
      if (!ledByVolume(t)) return;
      if (!t.voice && t.line && t.line->hold && strikes(*t.line) && std::any_of(t.levels.begin(), t.levels.end(), [](const Cell* l) { return gates(*l); }))
        return void(fail("&" + t.line->name + ": a line of voices held under a volume that starts the notes is not read yet"));
      if (!t.line) {
        fail("&" + o.name + ": a voice played by no line is not read yet");
        return;
      }
      // (a line of voices: its voices numbered as the mix meets them, over the whole output)
      Track* tr = nullptr;
      for (Track& x : tracks_)
        if (x.line == t.line && x.voice == t.voice && x.ring == t.ring && sameLevels(x.levels, t.levels) && x.mods == t.pitches && x.offset == t.offset && x.ampLed == t.ampLed && x.gate == t.gate && x.lock == t.lock && x.env == t.env && x.path == t.path && x.head == t.head) tr = &x;
      if (!tr) {
        tracks_.push_back({});
        tr = &tracks_.back();
        tr->line = t.line;
        tr->voice = t.voice;
        tr->ring = t.ring;
        tr->levels = t.levels;
        tr->mods = t.pitches;
        tr->offset = t.offset;
        tr->ampLed = t.ampLed;
        tr->gate = t.gate;
        tr->lock = t.lock;
        tr->env = t.env;
        tr->path = t.path;
        tr->head = t.head;
        if (t.line->hasFill)
          if (const laws::Law* L = laws::byFragment(t.line->fill.fragment))
            if (const laws::Fill* f = L->fillOf(t.line->fill.name); f && f->lap > 0 && !f->mark) tr->law = L;
      }
      if (side) tr->sided = true, tr->sides[side - 1] += t.gain;
      if (switchedOff(o, t)) tr->off = true;
      if (!t.voice) tr->kit = kit_;
      if (o.map == "midi") {
        Midi m;
        m.card = o.name;
        m.mix = named[k];
        m.channel = o.midiChannel ? o.midiChannel : channels[k];
        m.port = o.midiPort ? o.midiPort : 1;
        m.gain = t.gain;  // (the gain of its product there: what its velocity reads, midi.ts velocityOf)
        tr->midi.push_back(m);
        if (!tr->heard) tr->gain = t.gain;
      } else {
        tr->heard = true;
        tr->gain = t.gain;
        tr->instrument = t.instrument;
      }
    }
  }

  // Is a term of a card switched off (realize.ts outputOn, with the piece's own `off` lines as its muted set): its
  // card, its line, its voice, its levels or instrument, a cell its line steps by or the tables it reads.
  bool switchedOff(const Cell& card, const Term& t) const {
    auto off = [&](const Cell* c) { return c && c->off; };
    if (card.off || off(t.line) || off(t.voice)) return true;
    for (const Cell* l : t.levels)
      if (off(l)) return true;
    if (!t.instrument.empty() && off(find(t.instrument))) return true;
    for (const auto& [c, sign] : t.pitches)
      if (off(c)) return true;
    // (its clock's chain of drivers, and the chain of tables it is read over)
    const Cell* c = t.line;
    for (int guard = 0; c && c->hasStep && c->step.kind == mc::cells::Step::Driven && guard < 32; guard++)
      if (off(c = find(c->step.driver.name))) return true;
    c = t.line;
    for (int guard = 0; c && c->hasOver && guard < 32; guard++)
      if (off(c = find(c->over.name))) return true;
    return false;
  }

  static bool sameLevels(const std::vector<const Cell*>& a, const std::vector<const Cell*>& b) {
    std::vector<const Cell*> x = a, y = b;
    std::sort(x.begin(), x.end());
    std::sort(y.begin(), y.end());
    return x == y;
  }

  // Each kit member sent to a MIDI card, its drum note (midi.ts cardTable, kitNotes): the members in the order the piece
  // declares them, each the note= it writes, else the next note from 36 no other member has, up to 127.
  void drums(const std::vector<Cell>& cells) {
    drums_.clear();
    std::set<std::string> members;
    for (const Track& t : tracks_) {
      if (t.voice || t.midi.empty()) continue;
      std::map<std::string, int> mine;
      numberVoices(*t.line, mine, 0);
      for (const auto& [name, k] : mine) members.insert(name);
    }
    std::set<int> taken;
    for (const Cell& c : cells)
      if (members.count(c.name) && c.drumNote >= 0) drums_[c.name] = c.drumNote, taken.insert(c.drumNote);
    int next = 36;
    for (const Cell& c : cells) {
      if (!members.count(c.name) || drums_.count(c.name)) continue;
      while (next <= 127 && taken.count(next)) next++;
      if (next > 127) break;
      drums_[c.name] = next;
      taken.insert(next);
    }
  }

  void numberVoices(const Cell& line, std::map<std::string, int>& kit, int depth) { numberAtoms(line.braid, kit, depth); }
  void numberAtoms(const std::vector<Atom>& atoms, std::map<std::string, int>& kit, int depth) {
    if (depth > 8) return;
    for (const Atom& a : atoms) {
      if (a.kind == Atom::Seq) {
        for (const auto& layer : a.layers) numberAtoms(layer, kit, depth + 1);
        continue;
      }
      if (a.kind == Atom::Mix)
        for (const Expr& e : a.terms)
          if (const Cell* v = e.kind == Expr::Cellref ? find(e.ref.name) : nullptr; v && isVoice(*v) && !kit.count(v->name)) {
            const int n = static_cast<int>(kit.size());
            kit[v->name] = n;
          }
      if (a.kind != Atom::Cellref) continue;
      const Cell* c = find(a.ref.name);
      if (!c) continue;
      if (isVoice(*c)) {
        if (!kit.count(c->name)) {
          const int n = static_cast<int>(kit.size());
          kit[c->name] = n;
        }
      } else numberVoices(*c, kit, depth + 1);
    }
  }

  // A pitch sum's terms added to a term's: its lines pitch terms, its numbers semitones, a named sum of notes its own.
  bool addUp(const Expr& e, int sign, Term& p, int depth) {
    if (p.pitches.size() > 8 || depth > 8) return fail("a pitch sum of more than eight terms is not read yet");
    for (size_t i = 0; i < e.items.size(); i++) {
      const Expr& x = e.items[i];
      const int by = sign * e.signs[i];
      if (x.kind == Expr::Num) {
        p.offset += by * x.value;
        continue;
      }
      const Cell* c = x.kind == Expr::Cellref ? find(x.ref) : nullptr;
      if (c && depth > 0 && numberCell(*c)) {
        p.offset += by * c->braid[0].value;
        continue;
      }
      if (c && !x.ref.moved() && notesSum(*c)) {
        if (!addUp(c->braid[0].terms[0], by, p, depth + 1)) return false;
        continue;
      }
      // (a braid turning at an audio rate is a line here, its steps the sum's: sorts.ts reads it by where it is)
      if (!c || (isVoice(*c) && !bendable(*c)) || isMix(*c) || !(c->map.empty() || c->map == "lin") || c->blank)
        return fail("a pitch sum of lines and numbers is read; " + (c ? "&" + c->name : std::string("this term")) + " in one is not yet");
      p.pitches.push_back({c, by});
    }
    return true;
  }

  // Is a cell a line of values (valuesum.ts isValueLine): numbers, and cells spliced that carry a value, read through no
  // table? A stack, a table or a line spliced makes it notes.
  bool valueLine(const Cell& c, int depth) const {
    if (depth > 8 || isVoice(c) || c.param("play") || c.hasOver) return false;
    if (isMix(c)) return valueSum(c.braid[0].terms[0], depth + 1);
    if (!(c.map.empty() || c.map == "amp" || c.map == "lin") || c.blank) return false;
    std::function<bool(const std::vector<Atom>&)> values = [&](const std::vector<Atom>& atoms) {
      for (const Atom& a : atoms) {
        if (a.kind == Atom::Note || a.kind == Atom::Rest || a.kind == Atom::Choice) continue;
        if (a.kind == Atom::Mix && a.terms.size() == 1 && valueSum(a.terms[0], depth + 1)) continue;
        if (a.kind == Atom::Seq) {
          for (const auto& l : a.layers)
            if (!values(l)) return false;
          continue;
        }
        const Cell* r = a.kind == Atom::Cellref && !a.moved() ? find(a.ref.name) : nullptr;
        if (!r || !carriesValue(*r, depth + 1)) return false;
      }
      return true;
    };
    return values(c.braid);
  }
  // Does a cell spliced carry a value into the line that splices it (carriesValue): a number, a level, a sum of values, or
  // a line that splices one? A plain line doesn't.
  bool carriesValue(const Cell& c, int depth) const {
    if (depth > 8) return false;
    if (numberCell(c)) return true;
    if (!valueLine(c, depth)) return false;
    if (isMix(c) || c.map == "amp" || c.map == "lin") return true;
    return std::any_of(c.braid.begin(), c.braid.end(), [](const Atom& a) { return a.kind == Atom::Cellref || a.kind == Atom::Mix; });
  }
  // Is a cell a named sum of notes (decision 153, compiler/sumlines.ts): one sum of lines and numbers, a line of notes among
  // them? A mix that names it plays its parentheses; what else reads it reads the line it is, not laid yet (`readsNotes`).
  bool notesSum(const Cell& c, int depth = 0) const {
    if (depth > 8 || !isMix(c) || c.hasStep || !c.map.empty() || c.hasOver || c.param("play") || c.braid[0].terms.size() != 1) return false;
    const Expr& e = c.braid[0].terms[0];
    if (e.kind != Expr::Sum) return false;
    bool notes = false;
    for (const Expr& x : e.items) {
      if (x.kind == Expr::Num) continue;
      const Cell* t = x.kind == Expr::Cellref && !x.hasLevel && x.ref.slot.empty() ? find(x.ref.name) : nullptr;
      if (!t || isVoice(*t) || t->param("play") || !(t->map.empty() || t->map == "lin")) return false;
      if (isMix(*t)) {
        if (!notesSum(*t, depth + 1)) return false;
        notes = true;
      } else if (!numberCell(*t)) notes = notes || !valueLine(*t, 0);
    }
    return notes;
  }

  // What reads a line reads the notes it plays (decisions 152 and 153). Refused by name, where this planner would read
  // the numbers written instead: a named sum of notes, and a line whose words place its chords (`lead`, `each`, `on=`),
  // each read by another line.
  bool readsNotes(const std::vector<Cell>& cells) {
    for (const Cell& c : cells) {
      auto sum = [&](const std::string& name, const char* how) {
        const Cell* t = find(name);
        return !t || !notesSum(*t) || fail("&" + c.name + ": " + how + "&" + name + ", a named sum of notes, is not read yet");
      };
      auto placed = [&](const std::string& name, const char* how) {
        const Cell* t = find(name);
        return !t || !(t->lead || t->each || t->hasOn) || fail("&" + c.name + ": " + how + "&" + name + ", a line whose chords are led or built on another's notes, is not read yet");
      };
      if (c.hasOver && !(sum(c.over.name, "over=") && placed(c.over.name, "over="))) return false;
      if (c.hasOn && !(sum(c.on.name, "on=") && placed(c.on.name, "on="))) return false;
      if (c.hasStep && c.step.kind == mc::cells::Step::Driven && !sum(c.step.driver.name, "step=")) return false;
      for (const auto& [k, v] : c.params)
        if (!v.isNumber && (k == "play" || k == "write") && !sum(v.text, k == "play" ? "play=" : "write=")) return false;
      for (const auto& [k, pc] : c.paramCells)
        for (const Ref& r : pc.factors)
          if (!sum(r.name, (k + "=").c_str())) return false;
      if (c.map == "sample" || c.map == "midi") continue;
      std::function<bool(const std::vector<Atom>&)> splices = [&](const std::vector<Atom>& atoms) {
        for (const Atom& a : atoms) {
          if (a.kind == Atom::Cellref && !(sum(a.ref.name, "") && placed(a.ref.name, ""))) return false;
          for (const auto& l : a.layers)
            if (!splices(l)) return false;
        }
        return true;
      };
      if (!splices(c.braid)) return false;
    }
    return true;
  }

  // Is a mix's term cells that carry a value, multiplied (`&n [&sum * &lev]`): a level.
  bool levelsProduct(const Expr& e, int depth) const {
    return depth < 8 && e.kind == Expr::Prod && std::all_of(e.items.begin(), e.items.end(), [&](const Expr& x) {
      const Cell* c = x.kind == Expr::Cellref && !x.hasLevel && !x.ref.moved() && x.ref.slot.empty() ? find(x.ref.name) : nullptr;
      return x.kind == Expr::Num || (c && carriesValue(*c, depth));
    });
  }

  // A term multiplied out into products of one line, one voice, a gain and levels; a mix inside it distributes.
  // Two voices in one product, multiplied sample by sample (decision 156, bindings.ts): the lower carries the note; at one
  // pitch, by what each is, then by its place. What it has no wave to multiply by is refused, naming it.
  bool multiplied(Term& p, const Cell& c) {
    const std::string two = "&" + p.voice->name + " * &" + c.name;
    if (p.ring) return fail("three voices in one product, " + two + " * &" + p.ring->name);
    for (const Cell* v : {p.voice, &c}) {
      if (isBody(*v)) return fail(two + ": a resonator multiplied is not played");
      for (const auto& [k, pc] : v->paramCells)
        if (v == &c ? true : k != "pitch" && k != "index") return fail(two + ": &" + v->name + "'s " + k + "= moved by cells under a product of two voices is not played yet");
    }
    p.ring = &c;
    auto key = [](const Cell& v) {
      std::string o = "{";
      for (const auto& [k, x] : v.params) o += (o.size() > 1 ? ",\"" : "\"") + k + "\":" + (x.isNumber ? drawkey::jsNumber(x.number) : drawkey::jsString(x.text));
      return o + "}";
    };
    const double a = baseFreq(*p.voice), b = baseFreq(c);
    const std::string ka = key(*p.voice), kb = key(c);
    if (b < a || (b == a && (kb < ka || (kb == ka && &c < p.voice)))) {
      for (const auto& [k, pc] : p.voice->paramCells) return fail(two + ": &" + p.voice->name + "'s " + k + "= moved by cells under a product of two voices is not played yet");
      std::swap(p.voice, p.ring);
    }
    return true;
  }

  void expand(const Expr& e, Term t, const std::string& instrument, int depth, std::vector<Term>& out) {
    if (depth > 8) return void(fail("mixes nest too deep"));
    std::vector<const Expr*> factors;
    if (e.kind == Expr::Prod)
      for (const Expr& x : e.items) factors.push_back(&x);
    else if (e.kind == Expr::Sum) return void(fail("a sum in a mix's term is not read yet"));
    else factors.push_back(&e);
    std::vector<Term> partial{t};
    const auto sounds = [&](const Expr* f) {
      const Cell* c = f->kind == Expr::Cellref ? find(f->ref.name) : nullptr;
      return c && (isVoice(*c) ? !bendable(*c) : (isMix(*c) && voiced(*c, 0)) || (c->param("play") && !c->blank));
    };
    const bool sound = (t.voice && !bendable(*t.voice)) || std::any_of(factors.begin(), factors.end(), sounds);
    for (const Expr* f : factors) {
      std::vector<Term> next;
      for (Term p : partial) {
        if (f->kind == Expr::Num) {
          p.gain *= f->value;
          next.push_back(p);
          continue;
        }
        if (f->kind == Expr::Sum) {
          // a pitch sum, `(&tune + &bass - 12)`: its lines pitch terms, its numbers semitones
          if (!addUp(*f, 1, p, 0)) return;
          next.push_back(p);
          continue;
        }
        if (f->kind != Expr::Cellref) return void(fail("a group in a mix is not read yet"));
        const Cell* c = find(f->ref);
        if (!c) return void(fail("&" + f->ref.name + (f->ref.moved() ? " turned or picked: a line's is read, " : "") + " is no cell of this piece"));
        // (a cell that is one number, `&vol .4`: that number, a gain in a product, decision 088, valuesum.ts numberCellOf)
        if (!f->ref.moved() && f->ref.slot.empty() && !f->hasLevel && numberCell(*c)) {
          p.gain *= c->braid[0].value;
          next.push_back(p);
          continue;
        }
        // (a named sum of notes, `&c [&shape + &roots]`: its parentheses, decision 153)
        if (!f->ref.moved() && f->ref.slot.empty() && !f->hasLevel && notesSum(*c)) {
          if (!addUp(c->braid[0].terms[0], 1, p, 0)) return;
          next.push_back(p);
          continue;
        }
        if (c->readHead) {
          // a tape's read head (outputs.ts tapeOf): what its write head records, its line a pitch term here, its notes
          // played off the tape (tapeNotes); a tape of sound returns to the card, not laid yet
          const Value* pv = c->param("play");
          const Cell* tape = pv ? find(pv->text) : nullptr;
          const Value* wv = tape ? tape->param("write") : nullptr;
          const Cell* src = wv ? find(wv->text) : nullptr;
          if (!src) return void(fail("&" + c->name + ": a read head of no tape that writes"));
          if (isVoice(*src)) return void(fail("&" + c->name + ": a tape that writes a voice alone is not played yet"));
          if (p.head) return void(fail("two read heads in one product, &" + p.head->name + " * &" + c->name));
          p.head = c;
          if (isMix(*src)) p.sound = true;
          else p.pitches.push_back({src, 1});
          next.push_back(p);
        } else if (c->param("play") && !c->blank) {
          // a gate (declare.ts gates): its receivers played with each note of its part, at its level
          if (!gate(*c, p, next)) return;
        } else if (isVoice(*c) && !(sound && bendable(*c))) {
          if (p.voice && !multiplied(p, *c)) return;
          if (!p.voice) p.voice = c;
          next.push_back(p);
        } else if (isMix(*c)) {
          // a gate (mix.md, `&out play=&tune level=&accent*.5 [&lead, &bell]`): its voices times its line and its
          // level, `[&tune * &accent * .5 * &lead, …]`; its performer plays as written where nothing declares a part
          // or a role it reads (perform.ts: none of the feel's, as cells gives it)
          // a mix inside: each of its terms times what is around it, its name the notes' instrument
          // (a scale lock, `&e over=&scale snap=0 [&a * &b]`: what it plays moved onto its table, series.ts lockedPitch)
          if (c->hasSnap) {
            if (p.lock || !c->hasOver) return void(fail("&" + c->name + ": a scale lock inside another, or one with no table, is not read yet"));
            if (p.offset != 0 || !p.pitches.empty()) return void(fail("&" + c->name + ": a scale lock under a pitch sum is not read yet"));
            p.lock = c;
          }
          for (const Expr& inner : c->braid[0].terms) {
            // (levels multiplied, `&n [&sum * &lev]`, are a level: they start no notes, decision 151)
            const bool levels = c->braid[0].terms.size() == 1 && levelsProduct(inner, 0);
            if (levels || inner.kind == Expr::Sum || (inner.kind == Expr::Num && c->braid[0].terms.size() == 1)) {
              // (a sum of values, levels multiplied, or a number: a level)
              p.levels.push_back(c);
              next.push_back(p);
              break;
            }
            std::vector<Term> got;
            Term in = p;
            in.path.push_back(c);
            expand(inner, in, c->name, depth + 1, got);
            // (the outermost mix a voice is found in is its instrument, outputs.ts through; a mix of lines alone, its
            // voice outside it, `[&tune * .5] * &lead`, is none)
            for (Term& g : got) {
              const bool voiced = g.voice ? g.voice != p.voice : g.line && g.line != p.line && strikes(*g.line);
              if (voiced && p.instrument.empty()) g.instrument = c->name;
            }
            next.insert(next.end(), got.begin(), got.end());
          }
        } else if (c->map == "amp" || (c->map == "lin" && !p.pitches.empty())) {
          // (a level line, or a ramp beside a line that pitches: a volume that moves, read under each note)
          p.levels.push_back(c);
          next.push_back(p);
        } else if (c->map == "adsr" && c->braid.size() == 4 && !f->ref.moved() && f->ref.slot.empty()) {
          // (an envelope in the product: its notes' shape, in place of their voice's, outputs.ts envelopes)
          if (p.env) return void(fail("One envelope per note: &" + p.env->name + " and &" + c->name + " both shape it"));
          p.env = c;
          next.push_back(p);
        } else if (!c->blank && c->map.empty()) {
          // (a line times a line: transposing twice adds, a pitch sum)
          p.pitches.push_back({c, 1});
          next.push_back(p);
        } else return void(fail("&" + c->name + " in a mix is not read yet"));
        if (!ok()) return;
      }
      partial.swap(next);
    }
    (void)instrument;
    for (Term& p : partial)
      if (!lead(p)) return;
    out.insert(out.end(), partial.begin(), partial.end());
  }

  // A gate (declare.ts gates, decision 023; mix.md), `&out play=&tune level=&accent*.5 [&lead, &bell]`: its receivers
  // (one voice, a chord of them, or a kit its part's own voices are struck from) times each line it plays (its part,
  // or each line of a stack of them, `[&kick, &snare * .5]`) and its level: the products `&tune * &accent * .5 * &lead`.
  // Moved, `play=&tune^$-12`, its part's pitches are moved after their tables.
  bool gate(const Cell& g, const Term& p, std::vector<Term>& out) {
    const Value* play = g.param("play");
    const Cell* part = find(play->text);
    if (!part) return fail("&" + g.name + " play=&" + play->text + ": no cell of this piece");
    if (p.gate) return fail("&" + g.name + ": a gate inside a gate is not read yet");
    if (g.playDegree) return fail("&" + g.name + ": play=&" + part->name + "^n, a part moved by degrees, is not read yet");
    auto level = [&](const Cell* c) { return c && (c->map == "amp" || (isMix(*c) && !c->param("play") && valueSum(c->braid[0].terms[0], 0))); };
    double gain = 1;
    std::vector<const Cell*> levels;
    if (const Value* lv = g.param("level"); lv && lv->isNumber) gain *= lv->number;
    for (const auto& [k, pc] : g.paramCells) {
      if (k != "level") continue;
      if (pc.hasRange) return fail("&" + g.name + " level= over a range is not read yet");
      for (const Ref& r : pc.factors) {
        const Cell* lc = find(r);
        if (!level(lc)) return fail("&" + g.name + " level=&" + r.name + ": a level line (map=amp) or a sum of them is read; another is not yet");
        levels.push_back(lc);
      }
    }
    // (what it plays: a stack of lines, each with its own levels, or one line)
    struct Played {
      const Cell* line = nullptr;
      double gain = 1;
      std::vector<const Cell*> levels;
    };
    std::vector<Played> lines;
    if (isMix(*part) && !part->param("play")) {
      for (const Expr& e : part->braid[0].terms) {
        Played pl;
        std::vector<const Expr*> fs;
        if (e.kind == Expr::Prod)
          for (const Expr& x : e.items) fs.push_back(&x);
        else fs.push_back(&e);
        for (const Expr* f : fs) {
          const Cell* c = f->kind == Expr::Cellref ? find(f->ref) : nullptr;
          if (f->kind == Expr::Num) pl.gain *= f->value;
          else if (level(c)) pl.levels.push_back(c);
          else if (c && !pl.line && !isVoice(*c) && !isMix(*c) && c->map.empty()) pl.line = c;
          else return fail("&" + g.name + " plays &" + part->name + ": a stack's members are lines and their levels");
        }
        if (!pl.line) return fail("&" + g.name + " plays &" + part->name + ": a stack's members are lines and their levels");
        lines.push_back(pl);
      }
    } else lines.push_back({part, 1, {}});
    // (its receivers: a chord of voices, one voice, or a kit; several bare voices, a kit the notes pick from, not yet)
    std::vector<const Cell*> receivers;
    if (g.braid.size() == 1 && g.braid[0].kind == Atom::Mix) {
      for (const Expr& e : g.braid[0].terms) {
        const Cell* v = e.kind == Expr::Cellref ? find(e.ref) : nullptr;
        if (!v || !isVoice(*v)) return fail("&" + g.name + ": a gate's receivers are voices");
        receivers.push_back(v);
      }
    } else if (g.braid.size() == 1 && g.braid[0].kind == Atom::Cellref && !g.braid[0].moved()) {
      const Cell* v = find(g.braid[0].ref.name);
      if (!v) return fail("&" + g.braid[0].ref.name + " is no cell of this piece");
      receivers.push_back(v);
    } else return fail("&" + g.name + ": a gate on several bare voices (a kit its notes pick from) is not read yet");
    for (const Played& pl : lines)
      for (const Cell* rv : receivers) {
        Term q = p;
        q.gate = &g;
        q.gain *= gain * pl.gain;
        q.levels.insert(q.levels.end(), levels.begin(), levels.end());
        q.levels.insert(q.levels.end(), pl.levels.begin(), pl.levels.end());
        q.pitches.push_back({pl.line, 1});
        q.offset += g.playTranspose;
        if (isVoice(*rv)) {
          if (q.voice || q.ring) return fail("two voices in one product, &" + q.voice->name + " * &" + rv->name);
          q.voice = rv;
        } else {
          // (a kit: the line's own voices struck from it, or the line read over it, its sound already, declare.ts)
          const std::vector<const Cell*> kit = voiceTable(*rv);
          if (kit.empty()) return fail("&" + g.name + ": a gate's receivers are voices or a kit");
          const bool over = pl.line->hasOver && pl.line->over.name == rv->name;
          if (!over) {
            Line l;
            if (!flatten(*pl.line, l, 1, 0)) return fail("&" + pl.line->name + ": a step it holds is not read yet");
            for (const Step& x : l.steps)
              if (!x.rest && (!x.voice || std::find(kit.begin(), kit.end(), x.voice) == kit.end()))
                return fail("&" + pl.line->name + " on the kit &" + rv->name + ": a line of its voices is read; another is not yet");
          }
        }
        if (p.instrument.empty()) q.instrument = g.name;
        out.push_back(q);
      }
    return true;
  }

  // ---- bands (decision 061, band.ts): a table read by a selector whose entries are performers, gates or roles of them;
  // a gate there sounds where the selector's step picks its entry, on its own clock (restart=free, a performer's default)

  bool bands() {
    auto performer = [&](const Cell* c) { return c && ((c->param("play") && !c->blank) || c->map == "role"); };
    for (const auto& [name, b] : cells_) {
      if (!b->map.empty() || b->blank || b->hasStep) continue;
      bool all = true;
      for (const Atom& a : b->braid) all = all && a.kind == Atom::Cellref && !a.moved() && a.repeat == 1 && a.elongate == 1 && performer(find(a.ref.name));
      if (!all) continue;
      std::vector<const Cell*> selectors;
      for (const auto& [n, c] : cells_)
        if (c->hasOver && c->over.name == name && c->hasStep) selectors.push_back(c);
      if (selectors.empty()) continue;
      const int entries = static_cast<int>(b->braid.size());
      for (Track& t : tracks_) {
        if (!t.gate) continue;
        int entry = -1;
        for (int k = 0; k < entries; k++) {
          const Cell* e = find(b->braid[k].ref.name);
          bool in = e == t.gate;
          if (e->map == "role")
            for (const Atom& a : e->braid) in = in || (a.kind == Atom::Cellref && a.ref.name == t.gate->name);
          if (in) entry = k;
        }
        if (entry < 0) continue;
        for (const Cell* sel : selectors) {
          if (sel->param("restart") || t.gate->param("restart")) return fail("&" + sel->name + ": restart= on a band is not read yet");
          const Clock* ck = clockOf(*sel);
          const Line* l = lineOf(*sel);
          if (!ck || ck->size() != 1 || (*ck)[0].t0 != 0 || (*ck)[0].s0 != 0 || (*ck)[0].t1 != INFINITY || !l || !(l->length > 0))
            return fail("&" + sel->name + ": a band's selector on a clock that isn't steady is not read yet");
          t.selects.push_back({sel, entry, entries});
        }
      }
    }
    return true;
  }

  // Does a selector pick its entry at time `at` (realize.ts windowsOf, joined: a step that names it again keeps it on),
  // and till when.
  bool picked(const Track::Select& sel, double at, double* until) const {
    const Seg g = (*clockOf(*sel.cell))[0];
    const Line& l = *lineOf(*sel.cell);
    auto picks = [&](double s, double* end) {
      const double lap = std::floor((s + TIME_SLACK) / l.length), local = s - lap * l.length;
      bool got = false;
      for (const Step& x : l.steps) {
        if (x.rest || local < x.at - TIME_SLACK || local >= x.at + x.len - TIME_SLACK) continue;
        const int v = static_cast<int>(std::lround(x.value + x.alter));
        if (((v % sel.entries) + sel.entries) % sel.entries != sel.entry) continue;
        got = true;
        *end = std::max(*end, lap * l.length + x.at + x.len);
      }
      return got;
    };
    double end = -INFINITY;
    if (!picks(at * g.rate, &end)) return false;
    for (int guard = 0; guard < 4096; guard++) {
      double next = -INFINITY;
      if (!picks(end, &next)) break;
      end = next;
    }
    *until = end / g.rate;
    return true;
  }

  // Does a line strike voices by name (a line of voices, `&beat &bd ~ &sd`)?
  bool strikes(const Cell& line) {
    Line l;
    // (its steps drawn by chance or not, `&hh?`: whether it strikes a voice)
    if (!flatten(line, l, 1, 0, true)) return false;
    for (const Step& x : l.steps)
      if (x.voice) return true;
    return false;
  }

  // Of a product's pitch terms, the one that starts its notes (outputs.ts): a line that steps (step=, not loop=, not
  // hold or ramp), of several the finest; the others held under it. Moves it to `line`, the rest stay its pitches.
  bool lead(Term& p) {
    if (p.led || p.pitches.empty()) return true;
    p.led = true;
    if (p.pitches.size() == 1 && p.offset == 0 && p.pitches[0].second > 0) {
      // (a line alone: it plays, as before any sum)
      p.line = p.pitches[0].first;
      p.pitches.clear();
      return true;
    }
    int best = -1;
    double bestRate = -1, secondRate = -1;
    for (size_t k = 0; k < p.pitches.size(); k++) {
      const Cell& c = *p.pitches[k].first;
      if (!startsNotes(c)) continue;
      Clock ck;
      if (!clock(c, &ck) || ck.empty()) return fail("&" + c.name + "'s clock (step=) is not read yet");
      // (its steps a second where it plays: a line on a section's clock rests till the section, outputs.ts stepsPerSecond)
      double r = 0;
      for (const Seg& g : ck) r = std::max(r, g.rate);
      if (r > bestRate) secondRate = bestRate, bestRate = r, best = static_cast<int>(k);
      else if (r > secondRate) secondRate = r;
    }
    // (nothing pitched that starts them: a volume may, ledByVolume)
    if (best < 0 && std::any_of(p.levels.begin(), p.levels.end(), [](const Cell* l) { return gates(*l); })) return true;
    if (best < 0) return fail("a pitch sum with nothing that starts notes (a drone bent by it) is not read yet");
    if (secondRate >= 0 && bestRate - secondRate <= 1e-9 * bestRate)
      return fail("two terms of a pitch sum start notes at the same rate");
    if (p.pitches[best].second < 0) return fail("&" + p.pitches[best].first->name + " subtracted, starting the notes, is not read yet");
    p.line = p.pitches[best].first;
    p.pitches.erase(p.pitches.begin() + best);
    if (!holdable(p.pitches)) return false;
    Line led;
    if (flatten(*p.line, led, 1, 0))
      for (const Step& x : led.steps)
        if (x.voice) return fail("&" + p.line->name + ": a line of voices in a pitch sum is not read yet");
    return true;
  }
  // Can each of these lines be held under notes another starts; the piece refused where one can't.
  bool holdable(const std::vector<Mod>& pitches) {
    for (const Mod& m : pitches) {
      // (held under another it plays as it does alone, decision 152: led from chord to chord, not laid here)
      if (m.first->lead || m.first->each) return fail("&" + m.first->name + ": a line whose chords are led or built on another's notes, held in a pitch sum, is not read yet");
      Line l;
      if (!flatten(*m.first, l, 1, 0, true) || (l.drawn && !drawSeed(*m.first))) return fail("&" + m.first->name + ": a step it holds is not read yet");
      for (const Step& x : l.steps)
        if (x.voice || x.sum) return fail("&" + m.first->name + ": a line of voices or of sums in a pitch sum is not read yet");
      if (m.first->hasStep) {
        Clock ck;
        if (!clock(*m.first, &ck)) return fail("&" + m.first->name + "'s clock (step=) is not read yet");
        if (const SwungTap* t = swungTap(*m.first); swingMoves(*m.first) && !t->lean) return fail("&" + m.first->name + ": a held term whose steps a swing moves is not read yet");
      }
    }
    return true;
  }

  // ---- lines and clocks

  // A stretch of a clock: from t0 to t1 (seconds) it counts steps from s0 at `rate` a second. A clock at a rate is one
  // stretch from 0; a section's clock one a time its section plays, counting from 0 there (decision 016: its lines start
  // with it); laps= cuts them where its laps end.
  struct Seg {
    double t0 = 0, t1 = INFINITY, s0 = 0, rate = 1;
    // (a steady clock as cells counts it, its root's steps a second times its rate to the root, each rounded in that
    // order, clocks.ts: rate == base * rel; base 0 where it isn't counted so)
    double base = 0, rel = 1;
    double unit = 1;  // (a tap's: the meter's steps one of its own lasts, the root's steps then the meter's)
    // (a section's: what it steps is read past the stretch's end too, `heldAt`: where it stands still, or runs on)
    enum Off : uint8_t { Rests, Stands, Runs } off = Rests;
    // (when it is switched off, or its laps end: what it lays ends by then. A stretch of a bend's ends before its section does)
    double until = INFINITY;
  };
  using Clock = std::vector<Seg>;
  struct Count;  // (a line's clock as its series read it, and a series' points: below)
  struct Pt;
  static constexpr double STILL = 1e-6;  // how long before its end a section's line stands while it is off (sectiontime.ts)

  static Clock times(Clock c, double ratio) {
    for (Seg& g : c) g.s0 *= ratio, g.rate *= ratio, g.base = 0;
    return c;
  }

  // A cell's line and clock as laid once a piece; null where they aren't read.
  const Line* lineOf(const Cell& c, bool drawnOk = false) const {
    const auto& [good, l] = laidLine(c);
    return good && (drawnOk || (!l.drawn && !l.lapped)) ? &l : nullptr;
  }
  // (a clock a motor turns, warpOf, is read where its notes are laid alone: laidNotes; elsewhere not yet)
  const Clock* plainClockOf(const Cell& c) const {
    if (warpOf(c)) return nullptr;
    const auto& [good, k] = laidClock(c, 0);
    return good ? &k : nullptr;
  }

  // ---- physical clocks (physics.ts, clocking.ts: a meter with a motor= turns, its time warped)

  bool motorized(const Cell& c) const {
    const Value* m = c.param("motor");
    return m && m->isNumber;
  }
  // A clock of its own that a motor turns: a meter's, or a rate's (a cell driven by another runs on its root's clock,
  // compiler/clocks.ts timeOf, so a motor there turns nothing).
  bool turns(const Cell& c) const {
    return motorized(c) && c.hasStep && !c.step.whole && (c.step.kind == mc::cells::Step::Rate || (c.perBeat > 0 && c.step.kind != mc::cells::Step::Tap));
  }
  // A cell that taps a meter with a motor, or is driven by it, directly: its mass= and friction= are the motor's load.
  const Cell* driverOf(const Cell& c) const {
    if (!c.hasStep) return nullptr;
    if (c.step.kind == mc::cells::Step::Tap) return meter();
    if (c.step.kind == mc::cells::Step::Driven) return find(c.step.driver.name);
    return nullptr;
  }
  // The cell whose physics a cell's clock turns by: a meter with a motor it taps or is driven through, or a belt.
  const Cell* moverOf(const Cell& c, int depth = 0) const {
    if (!physics_ || depth > 8 || !c.hasStep) return nullptr;
    if (belted(c) || turns(c)) return &c;
    if (c.perBeat > 0 && c.step.kind != mc::cells::Step::Tap && c.step.kind != mc::cells::Step::Driven) return nullptr;
    const Cell* d = driverOf(c);
    return d && d != &c ? moverOf(*d, depth + 1) : nullptr;
  }
  // varispeed= on the cell whose physics turns a line's clock (clocking.ts varispeedOf): how fully its notes' pitch
  // follows its speed, as tape does (0: not at all).
  double varispeedOf(const Cell& line) const {
    const Cell* m = moverOf(line);
    const Value* v = m ? m->param("varispeed") : nullptr;
    return v && v->isNumber ? v->number : 0;
  }
  bool belted(const Cell& c) const {
    const Value* b = c.param("belt");
    return b && b->isNumber && c.hasStep && !c.step.whole && (c.step.kind == mc::cells::Step::Tap || c.step.kind == mc::cells::Step::Driven);
  }
  bool loads(const Cell& c) const {
    const Cell* d = driverOf(c);
    return d && d != &c && turns(*d);
  }
  // The physics a cell's clock turns by (physics.ts warpOf, clocking.ts base), worked out once a piece: a meter's motor
  // (and what taps it, or is driven by it, through it), a belt's spring; null where it turns ideally.
  const Motion* warpOf(const Cell& line) const {
    const Cell* mover = moverOf(line);
    if (!mover) return nullptr;
    const Cell& c = *mover;
    auto num = [](const Cell& x, const char* k, double d) {
      const Value* v = x.param(k);
      return v && v->isNumber ? v->number : d;
    };
    const bool motor = !belted(c);
    auto it = warps_.find(c.name);
    if (it != warps_.end()) return it->second.get();
    Motion* w;
    if (motor) {
      // (the load: what this clock drives brings its mass and its drag)
      double mass = std::max(1e-6, num(c, "mass", 1)), friction = std::max(0.0, num(c, "friction", 0));
      for (const auto& [name, d] : cells_)
        if (d != &c && driverOf(*d) == &c) mass += num(*d, "mass", 0), friction += num(*d, "friction", 0);
      w = makeMotor(num(c, "motor", 1), mass, friction, num(c, "wind", INFINITY), num(c, "wow", 0));
    } else {
      // (a belt follows where its driver's clock would put it, that clock's own physics and all)
      const Cell* d = driverOf(c);
      const Motion* under = d && d != &c ? warpOf(*d) : nullptr;
      w = makeBelt(num(c, "belt", 200), num(c, "mass", 1), num(c, "damping", NAN), num(c, "slip", INFINITY), under);
    }
    return warps_.emplace(c.name, std::unique_ptr<Motion>(w)).first->second.get();
  }

  // A cell's clock where nothing of it is placed by a swing: a line read for a level or a held term on a swung meter
  // whose steps the swing moves isn't read yet (laidNotes places a note line's steps through it).
  const Clock* clockOf(const Cell& c) const { return swingMoves(c) ? nullptr : plainClockOf(c); }
  bool swingMoves(const Cell& c) const {
    const SwungTap* t = swungTap(c);
    if (!t) return false;
    if (t->lean) return t->lean != .5;
    if (t->bent) return true;
    for (long j = 0; j < t->tap.k; j++)
      if (std::fabs(t->tap.positions[j] - static_cast<double>(j) * t->tap.step) > 1e-12) return true;
    Line l;
    if (!flatten(c, l, 1, 0, true)) return true;
    // (a part of a tap step moves under it: each step and length a whole number of tap steps, none does)
    for (const Step& x : l.steps)
      for (double v : {x.at, x.len}) {
        const double q = v / t->rate;
        if (std::fabs(q - std::round(q)) > 1e-9) return true;
      }
    return false;
  }

  // A cell's clock, worked out once a piece.
  bool clock(const Cell& c, Clock* out, int depth = 0) const {
    const auto& [good, ck] = laidClock(c, depth);
    *out = ck;
    return good;
  }
  const std::pair<bool, Clock>& laidClock(const Cell& c, int depth) const {
    touch(c);
    auto it = clocks_.find(&c);
    if (it == clocks_.end()) {
      const Reading reading(*this, c);
      Clock ck;
      const bool good = computeClock(c, &ck, depth);
      it = clocks_.emplace(&c, std::make_pair(good, ck)).first;
    }
    return it->second;
  }

  // A cell that holds one value throughout (valuesum.ts constantOf, or a line of one value, rests none): that value.
  // A cell's value where the piece is built (valuesum.ts constantOf, decision 105): the one number it is, or a sum of
  // numbers and such cells, `[&o * 8 + 1]`.
  bool constantOf(const std::string& name, double* v, int depth) const {
    const Cell* c = find(name);
    if (!c || depth > 8 || c->hasStep) return false;
    if (numberCell(*c)) return *v = c->braid[0].value, true;
    if (!isMix(*c) || c->braid[0].terms.size() != 1) return false;
    return constantExpr(c->braid[0].terms[0], v, depth + 1);
  }
  bool constantExpr(const Expr& e, double* v, int depth) const {
    if (e.kind == Expr::Num) return *v = e.value, true;
    if (e.kind == Expr::Cellref) return !e.ref.moved() && e.ref.slot.empty() && !e.hasLevel && constantOf(e.ref.name, v, depth);
    if (e.kind != Expr::Prod && e.kind != Expr::Sum) return false;
    double total = e.kind == Expr::Prod ? 1 : 0;
    for (size_t i = 0; i < e.items.size(); i++) {
      double x;
      if (!constantExpr(e.items[i], &x, depth)) return false;
      if (e.kind == Expr::Prod) total *= x;
      else total += (i < e.signs.size() ? e.signs[i] : 1) * x;
    }
    return *v = total, true;
  }
  bool constantLine(const std::string& name, double* v) const {
    const Cell* c = find(name);
    if (!c || c->blank) return false;
    Line l;
    if (!flatten(*c, l, 1, 0) || l.steps.empty()) return false;
    // (sounding all through its lap: what a euclid leaves out, `.8(3,8)`, is a rest though none is written)
    double upto = 0;
    for (const Step& x : l.steps) {
      if (x.rest || x.voice || x.sum || x.value + x.alter != l.steps[0].value + l.steps[0].alter || x.at > upto + TIME_SLACK) return false;
      upto = std::max(upto, x.at + x.len);
    }
    if (upto < l.length - TIME_SLACK) return false;
    *v = l.steps[0].value + l.steps[0].alter;
    return true;
  }

  // ---- swing (meter.ts, clocking.ts: cells #18, decisions 040, 071)

  // The meter's swing as its bar reads it: its pulses, beats and the levels that lean (signatureOfLevels' note value of a
  // pulse); its swing= written there, or a cell's that it names (`swing=&lean`, `&lean swing=8n:.6`). False where it
  // leans nothing.
  bool meterSwing(const Cell& m, swing::Meter* out) const {
    const Cell* from = &m;
    if (const ParamCell* pc = m.paramCell("swing")) {
      if (pc->factors.size() != 1 || pc->hasRange || !pc->to.empty()) return false;
      from = find(pc->factors[0].name);
      if (!from) return false;
    }
    if (from->swing.empty()) return false;
    const std::vector<int> beats = beatsOf(m);
    const double per = static_cast<double>(m.braid.size()) / std::max<size_t>(1, beats.size());
    const double lg = std::log2(per);
    const double unit = std::fabs(lg - std::round(lg)) < 1e-12 ? 4 * per : 8;
    out->pulses = static_cast<double>(m.braid.size());
    out->beats.assign(beats.begin(), beats.end());
    out->levels.clear();
    for (const Cell::SwingLevel& l : from->swing)
      if (l.share != .5) out->levels.push_back({swing::noteValue(l.level) * unit, l.share});
    return out->swings();
  }

  // A line on a tap of a swung meter (clocks.ts tapOf: a chain of k on a tap is k steps between each two of its own, each
  // placed through the swing), or driven from one (its rate times its chain): the tap and its line steps a tap step.
  struct SwungTap {
    swing::Tap tap;
    double rate = 1;  // line steps a tap step (a bent meter's: line steps a meter step)
    // (a bent meter, decision 080: its steps' starts over the bars its table spans, meter.ts bentSteps; k of them a span)
    bool bent = false;
    double lean = 0;  // (a line's own swing, decision 156: its pairs leaned on its written time, `rate` line steps a step of it)
    std::vector<double> positions;
    double lap = 0;
    double chain = 1, perTap = 1, perSecond = 0;  // (the line's chain to its tap, the meter's steps a tap step, its steps a second)
  };
  // A line with a swing= of its own (clocks.ts leaned, decision 156): each pair of its steps keeps its length, the second
  // starting that share of the way through, on its driver's time before any swing.
  static bool leans(const Cell& c) {
    const Value* v = c.param("swing");
    return c.hasStep && c.perBeat <= 0 && !c.paramCell("swing") && v && v->isNumber && !isVoice(c);
  }
  // (its driver's written time is its unswung clock's: not where a rate swings its own steps, or a meter bends)
  bool leanable(const Cell& c) const {
    const Cell* at = &c;
    for (int depth = 0; depth < 8 && at && at->hasStep; depth++) {
      if (at != &c && at->step.kind == mc::cells::Step::Rate && leans(*at)) return false;
      if (at->hasBend) return false;
      if (at->step.kind == mc::cells::Step::Tap) return !meter() || !meter()->hasBend;
      if (at->step.kind != mc::cells::Step::Driven) break;
      at = find(at->step.driver.name);
    }
    return true;
  }
  // clocking.ts leaning: where a step is played, in steps, and back.
  static double leanTo(double share, double s) {
    const double sw = std::min(.95, std::max(.05, share)), pair = std::floor(s / 2), f = s / 2 - pair;
    return 2 * pair + 2 * (f < .5 ? (f / .5) * sw : sw + ((f - .5) / .5) * (1 - sw));
  }
  static double leanFrom(double share, double x) {
    const double sw = std::min(.95, std::max(.05, share)), pair = std::floor(x / 2), f = x / 2 - pair;
    return 2 * (pair + (f < sw ? (f / sw) * .5 : .5 + ((f - sw) / (1 - sw)) * .5));
  }
  const SwungTap* swungTap(const Cell& c) const {
    touch(c);
    auto it = taps_.find(&c);
    if (it != taps_.end()) return it->second ? &*it->second : nullptr;
    const Reading reading(*this, c);
    std::optional<SwungTap> got;
    double rate = 1;
    const Cell* at = &c;
    bool cycled = false;
    for (int depth = 0; depth < 8 && at && at->hasStep; depth++) {
      const mc::cells::Step& st = at->step;
      if (leans(*at)) {
        SwungTap t;
        t.lean = at->param("swing")->number;
        t.rate = rate;
        got = t;
        break;
      }
      if (st.cycle) {
        // (stepped as another comes round: on that one's own swing, if it has one; through a meter's, not read yet)
        const Cell* d = st.kind == mc::cells::Step::Driven ? find(st.driver.name) : nullptr;
        const double lap = !d ? 0 : d->blank ? 1 : flatLength(*d);
        if (!(lap > 0)) break;
        rate *= st.ratio / lap, cycled = true, at = d;
        continue;
      }
      if (cycled && st.kind != mc::cells::Step::Driven) break;
      // (driven by a meter that bends, the main one or one of its own, `step=&clave:pulse`: through that meter's bend,
      // at its own rate, clocking.ts plainMap)
      if (at != &c && at->hasBend && at->perBeat > 0) {
        SwungTap t;
        const Clock* mk = plainClockOf(*at);
        if (bentOf(*at, &t.positions, &t.lap) && mk && mk->size() == 1 && (*mk)[0].t0 == 0 && (*mk)[0].s0 == 0) {
          t.bent = true;
          t.chain = rate;
          t.perTap = 1;
          t.rate = rate;
          t.perSecond = (*mk)[0].rate;
          got = t;
        }
        break;
      }
      // (a loop= of a line, its lap a step of its driver: clocks.ts timeOf, the driver's rate times its own steps)
      if (st.kind == mc::cells::Step::Driven) {
        rate *= st.ratio * (st.whole ? flatLength(*at) : 1);
        at = find(st.driver.name);
        continue;
      }
      const Cell* m = meter();
      swing::Meter sm;
      if (st.kind == mc::cells::Step::Tap && !st.whole && m && m->hasBend) {
        SwungTap t;
        const Clock* mk = plainClockOf(*m);
        if (bentOf(*m, &t.positions, &t.lap) && mk && mk->size() == 1 && (*mk)[0].t0 == 0 && (*mk)[0].s0 == 0) {
          t.bent = true;
          t.chain = rate * st.ratio;
          // (an uneven meter's beats laid on its pulses, onBeats: tapped as its pulse)
          t.perTap = st.name == "beat" && !beatTapped(c) ? m->perBeat : perPulse(*m);
          t.rate = t.chain / t.perTap;
          t.perSecond = (*mk)[0].rate;
          got = t;
        }
      } else if (st.kind == mc::cells::Step::Tap && !st.whole && m && meterSwing(*m, &sm)) {
        const double base = st.name == "beat" && !beatTapped(c) ? m->perBeat : perPulse(*m);
        const double r = st.ratio;
        const double split = std::fabs(r - std::round(r)) < 1e-12 && r > 1 ? std::round(r) : 1;
        SwungTap t;
        if (t.tap.begin(sm, base / split)) {
          t.rate = rate * r / split;
          got = t;
        }
      }
      break;
    }
    it = taps_.emplace(&c, got).first;
    return it->second ? &*it->second : nullptr;
  }
  // A bent meter's steps over the bars its table spans, at its depth (resolve.ts bentOf, meter.ts bentSteps): its level's
  // nodes take the table's lengths in turn, each node's steps even within it. False where it doesn't bend.
  bool bentOf(const Cell& m, std::vector<double>* positions, double* lap) const {
    const std::vector<int> beats = beatsOf(m);
    const double steps = static_cast<double>(m.braid.size());
    const double perBeat = steps / std::max<size_t>(1, beats.size()), lg = std::log2(perBeat);
    const double unit = std::fabs(lg - std::round(lg)) < 1e-12 ? 4 * perBeat : 8;
    const double per = swing::noteValue(m.bendLevel) * unit;
    if (!(per >= 1) || std::fabs(per - std::round(per)) > 1e-9 || std::fmod(steps, std::round(per)) != 0) return false;
    const Cell* t = find(m.bendTable.name);
    if (!t || t->blank) return false;
    std::vector<double> table;
    for (const Atom& a : t->braid) {
      if (a.kind != Atom::Note || !(a.value + a.alter > 0) || a.elongate != 1 || a.subdivide != 1) return false;
      for (int r = 0; r < std::max(1, a.repeat); r++) table.push_back(a.value + a.alter);
    }
    if (table.empty()) return false;
    const long P = std::lround(per), nodes = static_cast<long>(steps) / P;
    const long bars = static_cast<long>(table.size()) / swing::gcd(nodes, static_cast<long>(table.size()));
    positions->clear();
    double at = 0;
    const double depth = m.bendDepth;
    for (long i = 0; i < nodes * bars; i++) {
      const double x = table[static_cast<size_t>(i) % table.size()];
      const double len = depth == 1 ? x : std::pow(x, depth);
      for (long k = 0; k < P; k++) positions->push_back(at + (static_cast<double>(k) * len) / static_cast<double>(P));
      at += len;
    }
    *lap = at;
    return true;
  }

  // Does a line's clock come from a meter that swings or bends, through any chain?
  bool onMovingMeter(const Cell& c) const {
    const Cell* at = &c;
    for (int depth = 0; depth < 8 && at && at->hasStep; depth++) {
      if (at->step.kind == mc::cells::Step::Driven) {
        at = find(at->step.driver.name);
        continue;
      }
      const Cell* m = meter();
      swing::Meter sm;
      return at->step.kind == mc::cells::Step::Tap && m && (m->hasBend || meterSwing(*m, &sm));
    }
    return false;
  }

  // A line step's time on a bent meter, as cells works it out (clocking.ts tapMap over plainMap): the tap's step, the
  // meter's step it falls on, its place in the table's span, ramped, over the span's seconds.
  static double bentTime(const SwungTap& t, double s) {
    const double j = s / t.chain, x = j * t.perTap;
    const double k = static_cast<double>(t.positions.size());
    const double n = std::floor(x), b = std::floor(n / k);
    const size_t i = static_cast<size_t>(n - b * k);
    const double near = t.positions[i] + b * t.lap, f = x - n;
    const double far = i + 1 < t.positions.size() ? t.positions[i + 1] + b * t.lap : t.positions[0] + (b + 1) * t.lap;
    const double v = f == 0 ? near : near + (far - near) * f;
    return (v / t.lap) * (k / t.perSecond) - (t.positions[0] / t.lap) * (k / t.perSecond);
  }

  // bentTime's inverse: the line step a bent meter plays at `t` (clocking.ts plainMap's stepAt, lap.ts locate).
  static double bentStepAt(const SwungTap& t, double time) {
    const double k = static_cast<double>(t.positions.size()), span = k / t.perSecond;
    const double y = (time + (t.positions[0] / t.lap) * span) / span * t.lap;
    const double lap = std::floor((y - t.positions[0]) / t.lap), r = y - lap * t.lap;
    size_t i = 0;
    while (i + 1 < t.positions.size() && t.positions[i + 1] <= r) i++;
    const double next = i + 1 < t.positions.size() ? t.positions[i + 1] : t.positions[0] + t.lap, width = next - t.positions[i];
    const double x = lap * k + static_cast<double>(i) + (width > 0 ? (r - t.positions[i]) / width : 0);
    return x / t.perTap * t.chain;
  }

  // A line step written at `s` where the swing plays it, in line steps; `grid` the division it is a point of, in line
  // steps (0: none).
  static double swungStep(const SwungTap& t, double s, double grid) {
    const double j = s / t.rate;
    if (t.lean) return leanTo(t.lean, j) * t.rate;
    if (t.bent) {
      // (a meter step where its bend puts it, a helix by the span, ramped between: clocking.ts plainMap, lap.ts value)
      const double k = static_cast<double>(t.positions.size());
      const double n = std::floor(j), b = std::floor(n / k);
      const size_t i = static_cast<size_t>(n - b * k);
      const double a = t.positions[i] + b * t.lap, next = (i + 1 < t.positions.size() ? t.positions[i + 1] : t.lap) + b * t.lap;
      return (a + (j - n) * (next - a)) / t.lap * k * t.rate;
    }
    return t.tap.place(j, grid / t.rate) / t.tap.step * t.rate;
  }

  // A pitch `x` (semitones) moved onto a scale lock's table as it stands at `at` (series.ts snapTo, #1246): the
  // nearest degree, a tie going down (snap=0), the one at or below it (1), at or above it (2), or as it is (3).
  bool snapTo(const Cell& lock, double x, double at, double* out, std::string* why) const {
    *out = x;
    const int snap = static_cast<int>(std::round(lock.snap));
    if (!(snap == 0 || snap == 1 || snap == 2) || !std::isfinite(x)) return true;
    const Cell* table = find(lock.over.name);
    if (!table) return *why = "&" + lock.over.name + " is no cell of this piece", false;
    bool good = true;
    auto pitch = [&](double d) {
      double v = NAN;
      if (!through(*table, d, at, &v, why)) good = false;
      return v;
    };
    double d = 0, lo = pitch(0);
    if (!good) return false;
    if (!std::isfinite(lo)) return true;
    while (lo > x + TIME_SLACK) {
      const double q = pitch(d - 1);
      if (!good) return false;
      if (!(q < lo)) break;
      d--, lo = q;
    }
    for (;;) {
      const double q = pitch(d + 1);
      if (!good) return false;
      if (!(q > lo) || q > x + TIME_SLACK) break;
      d++, lo = q;
    }
    if (std::fabs(x - lo) <= TIME_SLACK || lo > x) return *out = lo, true;
    const double hi = pitch(d + 1);
    if (!good) return false;
    if (!(hi > lo)) return *out = lo, true;
    *out = snap == 1 ? lo : snap == 2 ? hi : x - lo <= hi - x + TIME_SLACK ? lo : hi;
    return true;
  }

  // A line whose clock is the keys held (clocks.ts held): stepless and stepping another, or driven by one.
  bool heldClock(const Cell& c, int depth = 0) const {
    if (depth > 8) return false;
    if (!c.hasStep) return held_.count(c.name) > 0;
    if (c.step.kind != mc::cells::Step::Driven || c.step.cycle) return false;
    const Cell* d = find(c.step.driver.name);
    return d && heldClock(*d, depth + 1);
  }

  // A cell's clock (clocking.ts, for constant clocks and sections). False where it is driven by what isn't read yet.
  bool computeClock(const Cell& c, Clock* out, int depth) const {
    out->clear();
    if (depth > 8) return false;
    if (!c.hasStep) {
      // (the keys held: a step each HELD_STEP; a cell of no clock read by a clocked one: its steps at one a second)
      if (held_.count(c.name)) out->push_back({0, INFINITY, 0, 1 / HELD_STEP, 1 / HELD_STEP, 1});
      else out->push_back({});
      return true;
    }
    const mc::cells::Step& s = c.step;
    if (s.kind == mc::cells::Step::Rate) out->push_back({0, INFINITY, 0, s.perSecond, s.perSecond, 1});
    else if (s.kind == mc::cells::Step::Driven) {
      const Cell* d = find(s.driver.name);
      // (a section may have a line of its own, `&verse`, and stays a section: cells' time.md)
      if (d && d->blank && !d->hasStep && !isVoice(*d) && partsOf(d->name)) d = nullptr;
      Clock under;
      if (!d) {
        if (!section(s.driver.name, &under, depth + 1)) return false;
      } else {
        if (!clock(*d, &under, depth + 1)) return false;
        if (s.cycle) {
          // (a step each time it comes round: its steps over its lap's)
          const double lap = d->blank ? 1 : flatLength(*d);
          if (!(lap > 0)) return false;
          under = times(under, 1 / lap);
        } else if (!d->blank && d->perBeat == 0 && !held_.count(d->name) && !d->hasStep) return false;  // (driven by a line: its clock's steps, clocks.ts timeOf)
      }
      *out = times(under, s.ratio);
      // (its rate to the root as clocks.ts works it out: the driver's, times its chain and its laps, over the driver's lap)
      Clock root;
      if (d && clock(*d, &root, depth + 1) && root.size() == 1 && root[0].base > 0 && out->size() == 1 && root[0].t0 == 0 && root[0].s0 == 0) {
        const double lap = s.cycle ? (d->blank ? 1 : flatLength(*d)) : 1;
        (*out)[0].base = root[0].base, (*out)[0].unit = root[0].unit;
        (*out)[0].rel = (root[0].rel * s.ratio * (s.whole ? flatLength(c) : 1)) / lap;
      }
    } else if (s.kind == mc::cells::Step::Tap) {
      const Cell* m = meter();
      Clock under;
      if (!m || !clock(*m, &under, depth + 1)) return false;
      if (beatTapped(c)) {
        // (an uneven meter's beats: the line laid on its pulses, onBeats)
        if (s.ratio != 1 || s.restart || s.whole) return false;
        *out = under;
      } else {
        const double unit = s.name == "beat" ? m->perBeat : perPulse(*m);
        *out = times(under, 1 / unit * s.ratio);
        // (counted from the meter's steps, clocking.ts tapMap, so that two taps come to one place at the very same time)
        if (out->size() == 1 && under[0].t0 == 0 && under[0].s0 == 0 && !s.whole) (*out)[0].base = under[0].rate, (*out)[0].rel = s.ratio, (*out)[0].unit = unit;
      }
    } else return false;
    // (loop=: laps, a k-step braid moving at k steps a lap, time.md)
    if (s.whole) {
      const Seg kept = out->size() == 1 ? (*out)[0] : Seg{};
      *out = times(*out, flatLength(c));
      if (s.kind == mc::cells::Step::Driven && kept.base > 0) (*out)[0].base = kept.base, (*out)[0].rel = kept.rel, (*out)[0].unit = kept.unit;
    }
    // (a meter steps at its beats, its clock its pulses: perBeat of them a beat, meter.ts; 1 where each pulse is one)
    // (a meter that taps another, `step=pulse*4`, steps at that tap, its entries so many a pulse of it: clocks.ts tapOf)
    if (c.perBeat > 0 && c.perBeat != 1 && s.kind != mc::cells::Step::Tap) *out = times(*out, c.perBeat);
    if (c.laps) cut(out, c.laps * flatLength(c));
    for (const Seg& g : *out)
      if (!(g.rate > 0)) return false;
    return true;
  }

  // Ends a clock where it has counted `steps`.
  static void cut(Clock* c, double steps) {
    Clock kept;
    for (Seg g : *c) {
      if (g.s0 >= steps) break;
      const double end = g.t0 + (steps - g.s0) / g.rate;
      if (end < g.t1) g.t1 = end;
      g.until = std::min(g.until, end);
      kept.push_back(g);
    }
    *c = kept;
  }

  // The cell of parts that names a section, its place there and the plan reading those parts (null: none does); null where
  // there is none.
  const Cell* partsOf(const std::string& name, int* index = nullptr, const Cell** plan = nullptr) const {
    const Cell* parts = nullptr;
    for (const auto& [n, c] : cells_)
      for (size_t k = 0; k < c->braid.size(); k++)
        if (c->braid[k].kind == Atom::Cellref && c->braid[k].ref.name == name && !c->hasOver) {
          parts = c;
          if (index) *index = static_cast<int>(k);
        }
    if (!parts) return nullptr;
    const Cell* reads = nullptr;
    for (const auto& [n, c] : cells_)
      if (c->hasOver && c->over.name == parts->name) reads = c;
    if (plan) *plan = reads;
    return reads || parts->hasStep ? parts : nullptr;
  }

  // A section's clock (decision 016): the cell of parts that names it (`&parts step=2n &song &end`) counts it at its own
  // rate while the plan reading those parts (`&plan over=&parts 0@8 1@2`) is on it, from 0 each time it starts.
  bool section(const std::string& name, Clock* out, int depth) const {
    int index = -1;
    const Cell* planCell = nullptr;
    const Cell* parts = partsOf(name, &index, &planCell);
    if (!parts) return false;
    // (parts that no plan switches, or one of no clock: every section on all the time, on the parts' own clock)
    if (!planCell || !planCell->hasStep) return clock(*parts, out, depth + 1);
    // (sections on a meter that bends: each stretch through the bend, a segment each step of the meter, where it is
    // even (clocking.ts plainMap); on one that swings, not laid yet)
    const bool moving = onMovingMeter(*parts) || onMovingMeter(*planCell);
    const SwungTap* bend = moving ? swungTap(*planCell) : nullptr;
    const SwungTap* partsBend = moving ? swungTap(*parts) : nullptr;
    if (moving && (!bend || !bend->bent || !partsBend || !partsBend->bent)) return false;
    Clock pc, gc;
    if (!clock(*parts, &pc, depth + 1) || pc.size() != 1 || !clock(*planCell, &gc, depth + 1)) return false;
    if (bend && (gc.size() != 1 || gc[0].t0 != 0 || gc[0].s0 != 0)) return false;
    Line l;
    if (!flatten(*planCell, l, 1, 0) || l.length <= 0) return false;
    // (what switching it on does to its time, decision 032: from its top (restart, a section's default), from where it
    // stopped (resume), or on the clock it never stopped on (free))
    const Value* policy = planCell->param("restart");
    const std::string how = policy ? policy->text : "restart";
    if (how != "restart" && how != "resume" && how != "free") return false;
    double held = 0;
    out->clear();
    for (const Seg& g : gc) {
      // (a plan with no end is laid over its first hour: SECTION_HORIZON)
      const double sEnd = g.s0 + (std::min(g.t1, SECTION_HORIZON) - g.t0) * g.rate;
      for (long k = static_cast<long>(std::floor(g.s0 / l.length)); k * l.length < sEnd; k++)
        for (const Step& st : l.steps) {
          // (the entry it picks, round the parts as often as it takes: sectiontime.ts windowsOf)
          if (st.rest || modOf(static_cast<int>(std::floor(st.value + st.alter + .5)), static_cast<int>(parts->braid.size())) != index) continue;
          const double a = k * l.length + st.at, b = a + st.len;
          if (b <= g.s0 || a >= sEnd) continue;
          if (bend) {
            // (the section's steps a step of the plan, both on the meter: its stretch cut at each meter step, where
            // the bend is even; its clock counting as the plain one would)
            const double r = pc[0].rate / g.rate, k0 = std::max(a, g.s0), k1 = std::min(b, g.s0 + (g.t1 - g.t0) * g.rate);
            const double grain = bend->chain / bend->perTap;
            double from = how == "free" ? k0 * r : how == "resume" ? held : 0;
            if (how == "resume") held += (k1 - k0) * r;
            for (double x = k0; x < k1 - 1e-12;) {
              const double y = std::min(k1, (std::floor(x / grain + 1e-9) + 1) * grain);
              const double t0 = bentTime(*bend, x), t1 = bentTime(*bend, y);
              if (t1 > t0) {
                out->push_back({t0, t1, from, (y - x) * r / (t1 - t0)});
                out->back().until = bentTime(*bend, k1);
              }
              from += (y - x) * r;
              x = y;
            }
            continue;
          }
          const double t0 = g.t0 + (std::max(a, g.s0) - g.s0) / g.rate, t1 = std::min(g.t1, g.t0 + (b - g.s0) / g.rate);
          const Seg::Off off = how == "free" ? Seg::Runs : Seg::Stands;
          const double s0 = how == "free" ? t0 * pc[0].rate : how == "resume" ? held : 0;
          if (how == "resume") held += (t1 - t0) * pc[0].rate;
          // (resume and free: named again by the next step, it stays on)
          if (how != "restart" && !out->empty() && std::fabs(out->back().t1 - t0) < 1e-9) {
            out->back().t1 = out->back().until = t1;
            continue;
          }
          out->push_back({t0, t1, s0, pc[0].rate});
          out->back().until = t1;
          out->back().off = off;
        }
    }
    return true;
  }

  // A meter's steps a pulse (meter.ts stepsPerPulse): more than one where its signature divides the pulse,
  // `meter("2/2", 2)` two quarters a half; its pulse tap comes that much slower than its steps.
  static double perPulse(const Cell& m) {
    return m.hasSignature && m.sigPulses > 0 && !m.braid.empty() ? static_cast<double>(m.braid.size()) / m.sigPulses : 1;
  }

  // The piece's main meter, its root (decision 095): the meter with a tempo of its own, not one that taps another.
  const Cell* meter() const {
    const Cell* any = nullptr;
    for (const auto& [n, c] : cells_) {
      if (c->perBeat <= 0) continue;
      if (!any) any = c;
      if (!c->hasStep || c->step.kind != mc::cells::Step::Tap) return c;
    }
    return any;
  }

  double flatLength(const Cell& c) const {
    Line l;
    flatten(c, l, 1, 0);
    return l.length;
  }

  // A cell's own line, worked out once a piece, and whether it is read.
  const std::pair<bool, Line>& laidLine(const Cell& c) const {
    touch(c);
    auto it = lines_.find(&c);
    if (it == lines_.end()) {
      const Reading reading(*this, c);
      Line got;
      std::vector<const Atom*> atoms;
      for (const Atom& a : c.braid) atoms.push_back(&a);
      // (a braid that is played or steps, turned by its own shift=: not read yet)
      bool good = !(c.hasShift && !c.blank) && flattenAtoms(atoms, got, 1, 0, 0, 0, tableOf(c, nullptr));
      ordered(got);
      if (c.scan && c.hasStep && c.braid.empty() && !c.hasEvenPhase) {
        // (a scan that steps, a meter of its intervals, `&day scan(1!24) loop=1d`: its entries where its positions are,
        // each as long as its interval, its lap their sum, resolve.ts meterOfScan)
        got = Line{};
        for (double x : c.scanSteps) {
          Step st;
          st.at = got.length, st.len = x;
          got.steps.push_back(st);
          got.length += x;
        }
        good = got.length > 0;
      }
      for (const Step& x : got.steps) got.drawn = got.drawn || draws(x), got.lapped = got.lapped || x.of > 1 || std::any_of(x.ratchets.begin(), x.ratchets.end(), [](const Ratchet& r) { return r.of > 1; });
      good = good && restarted(c, got);
      if (good && beatTapped(c)) good = !got.drawn && !got.lapped && onBeats(got);
      it = lines_.emplace(&c, std::make_pair(good, std::move(got))).first;
    }
    return it->second;
  }

  // A line's steps over a lap (flatten.ts): each token its repeats, each as long as its @; a cell spliced in plays its
  // steps in this one's, each one step; a mix of voices strikes them together.
  bool flatten(const Cell& c, Line& l, double level, int depth, bool drawnOk = false) const {
    if (depth > 8) return false;
    if (level == 1 && depth == 0) {
      const auto& [good, laid] = laidLine(c);
      l = laid;
      return good && (drawnOk || (!l.drawn && !l.lapped));
    }
    std::vector<const Atom*> atoms;
    for (const Atom& a : c.braid) atoms.push_back(&a);
    const bool good = flattenAtoms(atoms, l, level, depth, 0, 0, tableOf(c, nullptr));
    ordered(l);
    return good;
  }

  // A clock's restart (`%n`, a tap's `%nm`; decision 113) laid into its line: the line from its top every n of the clock's
  // steps, its last lap cut there, so a step count reads it as cells' restarted clock does. A ramp's restart off its lap
  // and an uneven tap's (its steps not a whole number in the bars) are refused.
  bool restarted(const Cell& c, Line& l) const {
    // (a helix, decision 113: each lap of its braid span higher, counted from where its clock last came round; one
    // that never comes round, not laid yet)
    if (c.helix != 0 && !isVoice(c) && (!c.hasStep || !c.step.restart)) return false;
    if (!c.hasStep || !c.step.restart) return true;
    const mc::cells::Step& s = c.step;
    // (a count's restart, `%12`, begins a turning table's turns again, which aren't read yet; a line comes round on a tap's)
    if (s.whole || !(l.length > 0) || !s.restartBars) return false;
    double k = s.restart;
    {
      const Cell* m = meter();
      if (!m || s.kind != mc::cells::Step::Tap) return false;
      k *= static_cast<double>(m->braid.size()) * (s.name == "beat" ? 1 / m->perBeat : 1 / perPulse(*m)) * s.ratio;
      if (std::fabs(k - std::round(k)) > 1e-9) return false;
      k = std::round(k);
    }
    const double laps = k / l.length;
    // (one left to chance or to a lap counts its laps from the restart, realize.ts laidRound: laid out though it comes round)
    if ((l.drawn || l.lapped) && std::fabs(laps - 1) < 1e-9) return true;
    if (std::fabs(laps - std::round(laps)) < 1e-9 && c.helix == 0 && !l.drawn && !l.lapped) return true;
    if (c.map == "lin") return false;
    Line out;
    out.drawn = l.drawn, out.lapped = l.lapped;
    double lap = 0;
    for (double at = 0; at < k - TIME_SLACK; at += l.length, lap++)
      for (Step x : l.steps) {
        x.at += at;
        if (!x.rest) x.value += c.helix * lap;
        for (auto& o : x.options) o.first += c.helix * lap;  // (what a choice draws from climbs with it)
        if (x.at >= k - TIME_SLACK) continue;
        x.len = std::min(x.len, k - x.at);
        out.steps.push_back(x);
      }
    out.length = k;
    l = out;
    return true;
  }

  // The table a cell's numbers are read through: its own over=, else the one of the line it is spliced into.
  const Cell* tableOf(const Cell& c, const Cell* ctx) const { return c.hasOver ? find(c.over.name) : ctx; }

  // The units a pick takes from n, Python's way (program.ts pickIndices); empty where it takes none.
  static std::vector<int> pickIndices(int n, const Pick& p) {
    std::vector<int> out;
    if (p.kind == Pick::None) {
      for (int i = 0; i < n; i++) out.push_back(i);
    } else if (p.kind == Pick::At) {
      const int i = p.i < 0 ? n + p.i : p.i;
      if (i >= 0 && i < n) out.push_back(i);
    } else {
      auto norm = [&](int x) { return x < 0 ? n + x : x; };
      if (p.step > 0) {
        const int from = p.hasFrom ? std::max(0, std::min(n, norm(p.from))) : 0;
        const int to = p.hasTo ? std::max(0, std::min(n, norm(p.to))) : n;
        for (int i = from; i < to; i += p.step) out.push_back(i);
      } else {
        const int from = p.hasFrom ? std::max(-1, std::min(n - 1, norm(p.from))) : n - 1;
        const int to = p.hasTo ? std::max(-1, std::min(n - 1, norm(p.to))) : -1;
        for (int i = from; i > to; i += p.step) out.push_back(i);
      }
    }
    return out;
  }

  // ---- subsequences (subseq.ts): where each leaf of a step plays, in the line's steps, and on which laps

  struct Hit {
    Step step;  // (what plays: its at and len the hit's)
    double at = 0, dur = 0;
    int of = 1, is = 0;
    double level = 1;
    // a step between laps put round its ratchets: on the outermost, and only where a lap is read inside (roundRatchets)
    void round(long mul, long add, long div) {
      if (std::any_of(step.ratchets.begin(), step.ratchets.end(), [](const Ratchet& r) { return r.of > 1 || !r.picks.empty(); }))
        step.ratchets[0].laps.insert(step.ratchets[0].laps.begin(), {mul, add, div});
    }
  };
  // The chances of the steps a step is in, `x?p`, the outermost first: those written, and those read from cells.
  struct Odds {
    std::vector<double> written;
    std::vector<MovingChance> moving;
    void add(const Planner& p, const Atom& a) {
      if (!a.chancy) return;
      if (a.chanceBy.empty() && (a.bareBy.empty() || !std::isnan(a.chance))) return written.push_back(std::isnan(a.chance) ? a.bare : a.chance);
      MovingChance m;
      int n = 0;
      if (!a.chanceBy.empty()) m.from[n++] = p.named(a.chanceBy);
      if (!a.bareBy.empty()) m.from[n] = p.named(a.bareBy);
      // (the line's number, a half where its chance= is a cell too)
      m.otherwise = a.bareBy.empty() ? a.bare : .5;
      moving.push_back(m);
    }
    // Beside a step's own: it sounds if none drops it (flatten.ts, cells decision 155), worked out in cells' order, the key
    // of what it plays holding the number to 9 digits.
    void on(Step* s) const {
      if (written.empty() && moving.empty()) return;
      double keep = 1;
      for (double c : written) keep *= 1 - c;
      const double chance = written.size() == 1 ? written[0] : 1 - keep;
      s->chance = s->chance < 0 ? chance : 1 - (1 - s->chance) * (1 - chance);
      s->moving.insert(s->moving.begin(), moving.begin(), moving.end());
    }
  };
  // A cell's name kept as long as the piece is (the steps of a braid read turned are its copies').
  const std::string* named(const std::string& n) const {
    auto it = cells_.find(n);
    return it == cells_.end() ? &n : &it->first;
  }
  static int gcdOf(int a, int b) { return b == 0 ? a : gcdOf(b, a % b); }
  static int modOf(int a, int m) { return ((a % m) + m) % m; }
  // a⁻¹ mod m (a and m coprime)
  static int inverseOf(int a, int m) {
    long r0 = modOf(a, m), r1 = m, t0 = 1, t1 = 0;
    while (r1 != 0) {
      const long q = r0 / r1;
      long x = r0 - q * r1;
      r0 = r1, r1 = x;
      x = t0 - q * t1;
      t0 = t1, t1 = x;
    }
    return modOf(static_cast<int>(t0), m);
  }
  // A layer's length in its steps' holds and repeats.
  static int weightOf(const std::vector<Atom>& layer) {
    int w = 0;
    for (const Atom& t : layer) w += t.elongate * t.repeat;
    return w;
  }
  // How long a step lasts before its hold: a leaf `unit` (a splice its steps), a subsequence one, one held bare as its step.
  double footOf(const Atom& a) const {
    if (a.kind != Atom::Seq) {
      if (a.kind != Atom::Cellref) return 1;
      const Cell* c = find(a.ref.name);
      if (!c || isVoice(*c)) return 1;
      Atom one = a;
      one.repeat = one.elongate = one.subdivide = 1;
      one.chancy = false;
      one.chanceBy.clear(), one.countBy.clear();
      Line part;
      std::vector<const Atom*> v{&one};
      if (!flattenAtoms(v, part, 1, 1)) return 1;
      return part.length > 0 ? part.length : 1;
    }
    if (!a.held) return 1;
    return footOf(a.layers[0][0]) * a.layers[0][0].elongate;
  }
  // x/n: what a frame holds stretched over n laps, each lap playing its part.
  static void slowed(std::vector<Hit>& hs, int n, double from, double dur) {
    for (Hit& h : hs) {
      const double t = n * (h.is + (h.at - from) / dur);
      const double lap = std::floor(t + 1e-9);
      h.round(1, static_cast<long>(n) * h.is - static_cast<long>(lap), n);
      h.of *= n;
      h.at = from + std::max(0.0, t - lap) * dur;
      h.dur *= n;
      for (Chosen& p : h.step.chosen) {
        const double f = n * (h.is + p.lap + (p.at - from) / dur) - lap, k = std::floor(f + 1e-9);
        p.lap = static_cast<long>(k), p.at = from + std::max(0.0, f - k) * dur;
      }
      h.is = modOf(static_cast<int>(lap), h.of);
    }
  }
  // x(k,n,r): a hit 1/n of the frame long where each of the k falls, playing what the step holds as it begins.
  static std::vector<Hit> struck(const std::vector<Hit>& hs, const Atom& e, double from, double dur) {
    std::vector<Hit> out;
    for (int i : e.hits) {
      const double p = static_cast<double>(i) / e.euclidN;
      for (const Hit& h : hs) {
        const double o = (h.at - from) / dur, d = h.dur / dur;
        for (int m = 0; m < o + d; m++)
          if (o <= m + p + 1e-9 && m + p < o + d - 1e-9) {
            Hit x = h;
            x.round(1, -m, 1);
            x.at = from + p * dur, x.dur = dur / e.euclidN, x.is = modOf(h.is + m, h.of);
            for (Chosen& q : x.step.chosen) q.lap -= m;
            out.push_back(x);
          }
      }
    }
    return out;
  }
  // What a step holds in one frame: a leaf's steps (a splice's own, squeezed in), a subsequence's layers. `id`: where it
  // stands in the braid, what its choices are drawn on.
  bool holds(const Atom& a, double from, double dur, const std::string& id, const Odds& odds, double lv, std::vector<Hit>* out, double level, int depth,
             int degree, int up, const Cell* table, int mul) const {
    if (a.kind != Atom::Seq) {
      Atom one = a;
      one.repeat = one.elongate = one.subdivide = 1;
      one.chancy = false;
      one.chanceBy.clear(), one.countBy.clear();
      one.hasLevel = false, one.level = 1;
      Line part;
      std::vector<const Atom*> v{&one};
      if (!flattenAtoms(v, part, level, depth + 1, degree, up, table, mul) || !(part.length > 0)) return false;
      const double k = dur / part.length;
      for (const Step& st : part.steps) {
        Hit h;
        h.step = st;
        h.at = from + st.at * k, h.dur = st.len * k;
        h.of = st.of, h.is = st.is;
        h.step.of = 1, h.step.is = 0;
        for (Chosen& c : h.step.chosen) c.at = from + c.at * k;
        odds.on(&h.step);
        h.level = lv;
        out->push_back(h);
      }
      return true;
    }
    std::vector<Hit> hs;
    for (size_t i = 0; i < a.layers.size(); i++) {
      const auto& layer = a.layers[i];
      const int all = weightOf(layer);
      if (all <= 0) return false;
      std::vector<Hit> seq;
      int b = 0;
      for (size_t j = 0; j < layer.size(); j++) {
        const Atom& t = layer[j];
        const std::string in = id + "/" + std::to_string(i) + "." + std::to_string(j);
        if (!place(t, from + b * dur / all, t.elongate * dur / all, in, odds, lv, &seq, level, depth, degree, up, table, mul)) return false;
        b += t.elongate * t.repeat;
      }
      // <a b c>: [a b c]/3, a step a lap; [a b|c]: one layer, drawn each lap of its frame
      if (a.alt) slowed(seq, all, from, dur);
      if (a.choose)
        for (Hit& h : seq) h.step.chosen.push_back({id, static_cast<int>(a.layers.size()), static_cast<int>(i), 0, from});
      hs.insert(hs.end(), seq.begin(), seq.end());
    }
    if (a.euclidN) hs = struck(hs, a, from, dur);
    if (a.slow > 1) slowed(hs, a.slow, from, dur);
    out->insert(out->end(), hs.begin(), hs.end());
    return true;
  }
  // A step from `at`, each copy `foot` long (!n), ratcheted (*n: n laps of what it holds in one, lap L playing nL … nL + n − 1).
  bool place(const Atom& u, double at, double foot, const std::string& id, const Odds& outer, double lv, std::vector<Hit>* out, double level, int depth,
             int degree, int up, const Cell* table, int mul) const {
    Odds odds = outer;
    odds.add(*this, u);
    const bool counted = !u.countBy.empty();
    if (u.hasLevel) lv *= u.level;
    const int n = u.subdivide;
    const double dur = foot / n;
    for (int r = 0; r < u.repeat; r++)
      for (int j = 0; j < n; j++) {
        const double from = at + r * foot + j * dur;
        std::vector<Hit> hs;
        if (!holds(u, from, dur, id, odds, lv, &hs, level, depth, degree, up, table, mul)) return false;
        for (Hit& h : hs) {
          // (`x*&r`: placed once, where it sits in the frame kept with it, and the laps and choices of what it holds its
          // copies')
          if (counted) {
            Ratchet q;
            q.picks = std::move(h.step.chosen);
            h.step.chosen.clear();
            for (Chosen& p : q.picks) p.at = (p.at - from) / dur;
            q.cell = named(u.countBy), q.offset = (h.at - from) / dur, q.share = h.dur / dur, q.of = h.of, q.is = h.is;
            h.step.ratchets.insert(h.step.ratchets.begin(), q);
            h.of = 1, h.is = 0;
          }
          if (n > 1) h.round(n, j, 1);
          if (n == 1 || (h.of == 1 && h.step.chosen.empty())) {
            out->push_back(h);
            continue;
          }
          // (its lap nL + j is one it sounds on: nL + j ≡ is, mod of)
          const int g = gcdOf(n, h.of);
          if (modOf(h.is - j, g) != 0) continue;
          const int of = h.of / g;
          h.is = of == 1 ? 0 : modOf(((h.is - j) / g) * inverseOf(n / g, of), of);
          h.of = of;
          // (a choice's frame k laps of what it holds away is k copies away)
          for (Chosen& p : h.step.chosen) {
            const long m = j + p.lap, on = static_cast<long>(std::floor(static_cast<double>(m) / n));
            p.at += static_cast<double>(m - on * n - j) * dur, p.lap = on;
          }
          out->push_back(h);
        }
      }
    return true;
  }
  // A line's steps by where they start, once all are laid: till then in the order written, which a splice passes on and what
  // starts together keeps (flatten.ts sorts only the whole).
  static void ordered(Line& l) {
    std::stable_sort(l.steps.begin(), l.steps.end(), [](const Step& x, const Step& y) { return x.at < y.at - 1e-12; });
  }
  // A step of a line placed as subseq.ts places it: its hits laid as the line's steps, the line a foot × repeats longer.
  bool placedAtom(const Atom& a, size_t top, Line& l, double level, int depth, int degree, int up, const Cell* table, int mul) const {
    if (depth > 8) return false;
    std::vector<Hit> hs;
    const double foot = footOf(a) * a.elongate;
    if (!place(a, l.length, foot, std::to_string(top), Odds{}, 1, &hs, level, depth, degree, up, table, mul)) return false;
    for (const Hit& h : hs) {
      Step s = h.step;
      s.at = h.at, s.len = h.dur;
      s.of = h.of, s.is = h.is;
      s.level *= h.level;
      l.steps.push_back(s);
    }
    l.length += foot * a.repeat;
    return true;
  }

  // A step moved a lap up as its line turns past its end: every number in it, those its brackets hold and those it draws
  // from (helix.ts rotated, over mapLeaves); a cell spliced in it stays. False for a note by name.
  static bool climbed(Atom& a, int climb) {
    if (a.kind == Atom::Note && a.pitched) return false;
    for (bool named : a.pitchedNotes)
      if (named) return false;
    if (a.kind == Atom::Note) a.value += climb;
    for (double& n : a.notes) n += climb;
    for (auto& layer : a.layers)
      for (Atom& x : layer)
        if (!climbed(x, climb)) return false;
    return true;
  }

  // (degree and up: what the references it is spliced through move it by, flatten.ts's values and transpose; a note
  // by name moved by degrees, or a voice moved at all, is refused)
  bool flattenAtoms(const std::vector<const Atom*>& atoms, Line& l, double level, int depth, int degree = 0, int up = 0,
                    const Cell* table = nullptr, int mul = 1) const {
    for (size_t top = 0; top < atoms.size(); top++) {
      const Atom* a = atoms[top];
      // (a subsequence, an alternation, a slowed or struck step, a ratchet: placed as subseq.ts places them)
      if (a->kind == Atom::Seq || a->subdivide != 1 || !a->countBy.empty()) {
        if (!placedAtom(*a, top, l, level, depth, degree, up, table, mul)) return false;
        continue;
      }
      // (x?p: each step it lays dropped by chance on a lap, a cell's thrown for each of its notes)
      Odds odds;
      odds.add(*this, *a);
      auto chanced = [&](size_t from) {
        for (size_t k = from; k < l.steps.size(); k++) odds.on(&l.steps[k]);
      };
      for (int r = 0; r < a->repeat; r++) {
        const size_t before = l.steps.size();
        if (a->kind == Atom::Cellref) {
          // (a digit spliced, `&e.hit`: the cell that counts it, its steps the line's)
          const Cell* c = a->ref.digit.empty() ? find(a->ref.name) : find(a->ref);
          if (!c) return false;
          const double lv = level * (a->hasLevel ? a->level : 1);
          if (isVoice(*c)) {
            if (degree || up || mul != 1 || a->degree || a->transpose || a->mul != 1) return false;
            Step s;
            s.at = l.length;
            s.len = a->elongate;
            s.voice = c;
            s.level = lv;
            l.steps.push_back(s);
            chanced(before);
            l.length += a->elongate;
            continue;
          }
          // spliced: its own steps, picked from it or turned (flatten.ts unitsFor; a turn's units that wrap climb a lap of
          // the table they are read through, helix.ts rotated), stretched by its @
          const Cell* inTable = tableOf(*c, table);
          std::vector<const Atom*> inner;
          std::deque<Atom> turned;
          const int n = static_cast<int>(c->braid.size());
          if (a->shift && n) {
            const int lap = !a->climbs ? 0 : inTable ? periodOf(*inTable) : 12;
            const int laps = static_cast<int>(std::floor(static_cast<double>(a->shift) / n)), rr = a->shift - laps * n;
            for (int i = 0; i < n; i++) {
              const Atom& u = c->braid[(i + rr) % n];
              const int climb = lap * (laps + (i + rr >= n ? 1 : 0));
              if (!climb) { inner.push_back(&u); continue; }
              turned.push_back(u);
              Atom& t = turned.back();
              if (!climbed(t, climb)) return false;
              inner.push_back(&t);
            }
          } else {
            const std::vector<int> picked = pickIndices(n, a->pick);
            if (picked.empty()) return false;
            for (int i : picked) inner.push_back(&c->braid[i]);
          }
          // (laid in a frame of its own first, as cells' walk of it is: a place worked out from 0 and then moved here can
          // round another way than one worked out here, and a draw is keyed on it)
          Line part;
          if (!flattenAtoms(inner, part, lv, depth + 1, degree + mul * a->degree, up + a->transpose, inTable, mul * a->mul)) return false;
          const double k = a->elongate;
          for (Step& st : part.steps) {
            st.at = l.length + st.at * k;
            st.len *= k;
            for (Chosen& x : st.chosen) x.at = l.length + x.at * k;
            l.steps.push_back(std::move(st));
          }
          l.length += part.length * k;
          chanced(before);
          continue;
        }
        if (a->kind == Atom::Note || a->kind == Atom::Rest) {
          Step s;
          s.at = l.length;
          s.len = a->elongate;
          s.rest = a->kind == Atom::Rest;
          s.value = s.rest ? a->value : mul * a->value + degree;
          s.alter = mul * a->alter;
          s.pitched = a->pitched;
          s.level = level;
          s.transpose = up;
          s.table = table;
          if (s.pitched && (degree || mul != 1) && !s.rest) return false;
          l.steps.push_back(s);
        } else if (a->kind == Atom::Chord) {
          for (size_t k = 0; k < a->notes.size(); k++) {
            Step s;
            s.at = l.length;
            s.len = a->elongate;
            s.value = mul * a->notes[k] + degree;
            s.alter = mul * a->alters[k];
            s.pitched = a->pitchedNotes[k];
            s.level = level;
            s.transpose = up;
            s.table = table;
            s.tone = static_cast<int>(k), s.tones = static_cast<int>(a->notes.size());
            if (s.pitched && (degree || mul != 1)) return false;
            l.steps.push_back(s);
          }
        } else if (a->kind == Atom::Choice) {
          // [a|b|c]: one drawn a lap (its first standing in for it until drawn)
          Step s;
          s.at = l.length;
          s.len = a->elongate;
          s.level = level;
          s.transpose = up;
          s.table = table;
          for (size_t k = 0; k < a->notes.size(); k++) s.options.emplace_back(mul * a->notes[k] + degree, mul * a->alters[k]);
          s.value = s.options[0].first, s.alter = s.options[0].second;
          l.steps.push_back(s);
        } else if (a->kind == Atom::Mix && a->terms.size() == 1 && valueSum(a->terms[0], 0)) {
          // [&u + -.3]: a value sum, its value read where the step is read (decision 079)
          if (degree || up || mul != 1) return false;
          Step s;
          s.at = l.length;
          s.len = a->elongate;
          s.level = level;
          s.sum = &a->terms[0];
          l.steps.push_back(s);
        } else if (a->kind == Atom::Mix) {
          // [&bd, &sd]: voices struck together, each at its own gain (`&hh:0:.3`)
          if (degree || up || mul != 1) return false;
          for (size_t k = 0; k < a->terms.size(); k++) {
            const Expr& e = a->terms[k];
            const Cell* v = e.kind == Expr::Cellref ? find(e.ref.name) : nullptr;
            if (!v || !isVoice(*v)) return false;
            Step s;
            s.tone = static_cast<int>(k), s.tones = static_cast<int>(a->terms.size());
            s.at = l.length;
            s.len = a->elongate;
            s.voice = v;
            s.level = level * (e.hasLevel ? e.level : 1);
            l.steps.push_back(s);
          }
        } else return false;
        chanced(before);
        l.length += a->elongate;
      }
    }
    return true;
  }

  // Where a clock is at time t, in its steps; false where it isn't running then.
  static bool stepAt(const Clock& c, double t, double* s) {
    for (const Seg& g : c)
      if (t >= g.t0 - TIME_SLACK && t < g.t1 - TIME_SLACK) return *s = g.s0 + (t - g.t0) * g.rate, true;
    return false;
  }

  // Where a clock is read at time t for what its line holds (a level, a chord, a turn, an amount), false where nothing is:
  // a section's while it is off too, where it stopped, at its top before it first comes on, or where it runs on
  // (`restart=free`): sectiontime.ts sectionTime, cells#1321.
  static bool heldAt(const Clock& c, double t, double* s) {
    if (stepAt(c, t, s)) return true;
    const Seg* last = nullptr;
    for (const Seg& g : c)
      if (g.t0 <= t + TIME_SLACK) last = &g;
    if (!last && !c.empty() && c[0].off == Seg::Runs) last = &c[0];
    if (!last) return !c.empty() && c[0].off == Seg::Stands && (*s = c[0].s0, true);
    if (last->off == Seg::Rests) return false;
    const double at = last->off == Seg::Runs ? t : std::max(last->t0, last->t1 - STILL);
    return *s = last->s0 + (at - last->t0) * last->rate, true;
  }

  // The step of a line sounding at time t: a chord's first, null in a rest or while its clock stands.
  bool stepsAt(const Cell& c, double t, const Step** out) const {
    *out = nullptr;
    // (on a bent meter, the step its bend plays then: bentStepAt)
    const SwungTap* bent = swungTap(c);
    // (on a swung meter whose swing moves its steps: each step where the swing plays it, read on the plain clock,
    // clocking.ts swungTapMap's stepAt)
    const SwungTap* swung = bent && !bent->bent && swingMoves(c) ? bent : nullptr;
    if (bent && !bent->bent) bent = nullptr;
    const Clock* ck = bent ? nullptr : swung ? plainClockOf(c) : clockOf(c);
    const Line* lp = lineOf(c, true);
    if ((!bent && !ck) || !lp || lp->length <= 0 || lp->drawn) return false;
    const Line& l = *lp;
    double s;
    if (bent) s = bentStepAt(*bent, std::max(0.0, t));
    else if (!heldAt(*ck, t, &s)) return true;
    if (swung && ck->size() != 1) return false;
    // (a step of one lap in so many, `<a b>`: the lap's own)
    long lap = static_cast<long>(std::floor(s / l.length + TIME_SLACK));
    if (swung) {
      // (the lap the swung position falls in: a step late in its lap may sound in the next's time)
      const double first = swungStep(*swung, static_cast<double>(lap) * l.length, 0);
      if (s < first - TIME_SLACK) lap--;
    }
    const double local = s - static_cast<double>(lap) * l.length;
    for (const Step& x : l.steps) {
      if (x.rest || !onLap(lap, x.of, x.is) || !soundsOnce(x.ratchets, lap)) continue;
      double a = x.at, z = x.at + x.len, here = local;
      if (swung) {
        const double written = static_cast<double>(lap) * l.length + x.at, grid = swing::divisionOf(written, x.len);
        a = swungStep(*swung, written, grid) - static_cast<double>(lap) * l.length;
        z = swungStep(*swung, written + x.len, grid) - static_cast<double>(lap) * l.length;
      }
      if (a <= here + TIME_SLACK && here < z - TIME_SLACK) return *out = &x, true;
    }
    return true;
  }

  // ---- pitch: a step's value through the tables its line reads, in semitones over its voice's own pitch

  bool semitones(const Cell& line, const Step& s, double at, double* semis, std::string* why) const {
    // (a step reads its own cell's table, else its splicer's: flatten.ts)
    if (!s.table && line.hasOver && !find(line.over.name)) return *why = "&" + line.over.name + " is no cell of this piece", false;
    const Cell* t = s.table ? s.table : line.hasOver ? find(line.over.name) : nullptr;
    if (s.pitched || !t) return *semis = s.value + s.alter + s.transpose, true;
    // (a reader of a harmony that rests where it rests, gaps; a figure, the entry of the chord in force it reads now)
    if (line.gaps || !line.figure.empty()) {
      std::vector<Step> chord;
      double struck = 0;
      if (!chordInForce(*t, turnsAt(*t, at), &chord, &struck, why)) return false;
      if (line.gaps && !restsNow(*t, turnsAt(*t, at))) {
      } else if (line.gaps) return *why = "", false;
      if (!line.figure.empty()) {
        double index;
        if (!figureIndex(line, chord, struck, at, &index, why)) return false;
        double v;
        if (!through(*t, index, at, &v, why)) return false;
        *semis = v + s.transpose;
        return true;
      }
    }
    if (t->map == "ratios") return ratioSemitones(*t, s.value + s.alter + s.transpose, semis, why);
    // (on=&in: its degrees counted from the table's degree nearest the lowest note &in holds, series.ts degreeOn)
    double from = 0;
    if (line.hasOn) {
      if (line.each) return *why = "&" + line.name + ": each, a chord on every note held, is not read yet", false;
      if (!degreeOn(line, *t, at, &from, why)) return false;
    }
    double v;
    if (!through(*t, s.value + from, at, &v, why)) return false;
    *semis = v + s.alter + s.transpose;
    return true;
  }

  // The table's degree nearest the lowest note `line`'s on= holds in force at `at` (series.ts degreeOn, heldOn): false,
  // with no reason, where it holds none (no note).
  bool degreeOn(const Cell& line, const Cell& table, double at, double* degree, std::string* why) const {
    const Cell* on = find(line.on.name);
    if (!on) return *why = "&" + line.on.name + " is no cell of this piece", false;
    // (where the line rests, none is held: a rest, unlatched)
    const Step* now = nullptr;
    if (on->hasStep && stepsAt(*on, at, &now) && (!now || now->rest)) return *why = "", false;
    std::vector<Step> chord;
    double struck;
    if (!chordInForce(*on, at, &chord, &struck, why)) return false;
    double lowest = INFINITY;
    for (const Step& x : chord) {
      double p;
      if (!semitones(*on, x, at, &p, why)) return false;
      lowest = std::min(lowest, p);
    }
    if (!std::isfinite(lowest)) return *why = "", false;
    static constexpr int ON_REACH = 70;
    double best = 0, gap = INFINITY;
    for (int d = -ON_REACH; d <= ON_REACH; d++) {
      double p;
      if (!through(table, d, at, &p, why)) return false;
      const double g = std::fabs(p - lowest);
      if (g < gap - TIME_SLACK) best = d, gap = g;
    }
    *degree = best;
    return true;
  }

  // A position on a grid of ratios (helix.ts semitones): its tone's ratio in its period, times the period a lap
  // (between tones, log-interpolated), in semitones over the grid's first tone.
  static bool ratioSemitones(const Cell& g, double position, double* semis, std::string* why) {
    std::vector<double> r;
    for (const Atom& a : g.braid) {
      if (a.kind != Atom::Note || a.repeat != 1 || a.elongate != 1 || a.alter || a.value <= 0) return *why = "&" + g.name + ": a grid of ratios is numbers above 0", false;
      r.push_back(a.value);
    }
    if (r.size() < 2) return *why = "&" + g.name + ": a grid of ratios is its tones, then its period", false;
    const int n = static_cast<int>(r.size()) - 1;
    const double period = r[n] / r[0];
    const double lap = std::floor(position / n), in = position - lap * n;
    const int i = static_cast<int>(std::floor(in));
    const double f = in - i;
    const double ratio = std::pow(r[i] / r[0], 1 - f) * std::pow(r[i + 1] / r[0], f);
    *semis = 12 * std::log2(std::pow(period, lap) * ratio);
    return true;
  }

  // The chord in force in a braid of stacks at `at` (helix.ts struck): the step sounding, or where it rests the last
  // struck before it (a lap back at most), its notes as written and when it was struck. Empty where none is.
  bool chordInForce(const Cell& t, double at, std::vector<Step>* out, double* struck, std::string* why) const {
    out->clear();
    *struck = 0;
    // (on a bent meter, the step its bend plays then: bentStepAt)
    const SwungTap* bent = swungTap(t);
    if (bent && !bent->bent) bent = nullptr;
    const Clock* ck = bent ? plainClockOf(t) : clockOf(t);
    const Line* lp = lineOf(t);
    if (!ck || !lp || lp->length <= 0) return *why = "&" + t.name + " as a table: its clock is not read yet", false;
    const Line& l = *lp;
    const auto since = struckAt_.find(t.name);
    // (a stepless harmony of one step, the keys held: in force throughout, struck where it was loaded, #1222)
    if (!t.hasStep && !held_.count(t.name) && l.steps.size() >= 1) {
      bool one = true;
      for (const Step& x : l.steps) one = one && std::fabs(x.at - l.steps[0].at) < TIME_SLACK;
      if (one) {
        for (const Step& x : l.steps)
          if (!x.rest) out->push_back(x);
        *struck = since == struckAt_.end() ? 0 : since->second;
        return turnChord(t, 1, 0, out);
      }
    }
    double s;
    if (bent) s = bentStepAt(*bent, std::max(0.0, at));
    else if (!heldAt(*ck, at, &s)) return true;
    const double lap = std::floor(s / l.length + TIME_SLACK), local = s - lap * l.length;
    // (the steps' starts in this lap and the one before, latest first: the first that holds notes is in force)
    double best = -INFINITY;
    for (int back = 0; back < 2; back++)
      for (const Step& x : l.steps) {
        const double a = (lap - back) * l.length + x.at;
        if (x.rest || a > lap * l.length + local + TIME_SLACK) continue;
        best = std::max(best, a);
      }
    if (best == -INFINITY) return true;
    const double lapOf = std::floor(best / l.length + TIME_SLACK);
    double in = best - lapOf * l.length;
    // (turned, `over=&harm[>>n]`: the chord struck n after it, past the lap's last the first a lap up)
    int laps = 0;
    if (t.chordShift) {
      // (turned by its units, the braid's entries as written, `[0,2,4,6]!2` one: helix.ts rotated, struckTurn)
      std::vector<double> starts;
      double w = 0;
      for (const Atom& a : t.braid) {
        if ((a.kind != Atom::Chord && a.kind != Atom::Note) || a.subdivide != 1)
          return *why = "&" + t.name + " turned: a braid of stacks, each a chord", false;
        starts.push_back(w);
        w += a.repeat * a.elongate;
      }
      if (std::fabs(w - l.length) >= TIME_SLACK) return *why = "&" + t.name + " turned: its steps as its entries", false;
      const int n = static_cast<int>(starts.size());
      int i = n - 1;
      while (i > 0 && starts[i] > in + TIME_SLACK) i--;
      const int to = i + t.chordShift, j = ((to % n) + n) % n;
      laps = (to - j) / n;
      in = starts[j];
    }
    for (const Step& x : l.steps)
      if (!x.rest && std::fabs(x.at - in) < TIME_SLACK) out->push_back(x);
    if (laps) turnChord(t, 0, laps, out);
    // (when it was struck, where its clock is one stretch: what a figure counts from; NaN elsewhere)
    *struck = NAN;
    if (bent) *struck = bentTime(*bent, std::max(0.0, best));
    else if (ck->size() == 1) *struck = (*ck)[0].t0 + (std::max(0.0, best) - (*ck)[0].s0) / (*ck)[0].rate;
    // (a harmony struck anew at a load: none of its steps before then counts, series.ts figureIndex, #1222)
    if (since != struckAt_.end() && !std::isnan(*struck)) *struck = std::max(*struck, since->second);
    return true;
  }
  // A chord read turned, its notes so many laps up (a one-chord harmony: each turn a lap): of its table below, else octaves.
  bool turnChord(const Cell& t, int perTurn, int laps, std::vector<Step>* chord) const {
    laps += perTurn * t.chordShift;
    if (!laps) return true;
    const Cell* below = t.hasOver ? find(t.over.name) : nullptr;
    const double lap = below ? periodOf(*below) : 12;
    for (Step& x : *chord) x.value += laps * lap;
    return true;
  }
  // Does a braid of stacks rest at `at` (helix.ts restsAt)?
  bool restsNow(const Cell& t, double at) const {
    const Step* st;
    return stepsAt(t, at, &st) && !st;
  }

  // Which entry of the chord in force a figure's step reads (series.ts figureIndex, decision 120): the steps counted since
  // the chord was struck, on the figure's own clock, up low to high over n laps of the chord's tones, down high to low,
  // updown there and back without its ends twice, played as written, pick one drawn from its seed= at each step; past
  // the chord's last tone a lap up.
  bool figureIndex(const Cell& line, const std::vector<Step>& chord, double struck, double at, double* index, std::string* why) const {
    const int k = static_cast<int>(chord.size());
    if (k == 0) return *why = "", false;
    if (std::isnan(struck)) return *why = "&" + line.name + ": a figure over a harmony on a clock of several stretches is not read yet", false;
    const Clock* ck = clockOf(line);
    if (!ck) return *why = "&" + line.name + "'s clock (step=) is not read yet", false;
    double sNow, sThen;
    if (!stepAt(*ck, at, &sNow)) return *why = "", false;
    if (!stepAt(*ck, struck, &sThen)) sThen = 0;
    const long step = static_cast<long>(std::floor(sNow + 1e-9));
    const long first = std::max(0L, static_cast<long>(std::ceil(sThen - 1e-9)));
    const long count = std::max(0L, step - first);
    const long total = static_cast<long>(line.figureLaps) * k;
    long a;
    if (line.figure == "up" || line.figure == "played") a = count % total;
    else if (line.figure == "down") a = total - 1 - (count % total);
    else if (line.figure == "updown") {
      const long len = std::max(1L, 2 * total - 2), r = count % len;
      a = r < total ? r : len - r;
    } else {
      a = static_cast<long>(std::floor(figureDraw(line.seed, step) * total));
    }
    const long lap = a / k, i = a - lap * k;
    std::vector<int> order(k);
    for (int j = 0; j < k; j++) order[j] = j;
    if (line.figure != "played")
      std::stable_sort(order.begin(), order.end(), [&](int x, int y) { return chord[x].value + chord[x].alter < chord[y].value + chord[y].alter; });
    *index = static_cast<double>(order[i] + lap * k);
    return true;
  }
  // series.ts draw: a draw in [0, 1) keyed on a seed and a step.
  static double figureDraw(long seed, long step) {
    uint32_t h = static_cast<uint32_t>(static_cast<int32_t>(seed)) * 0x9e3779b1u ^ static_cast<uint32_t>(static_cast<int32_t>(step)) * 0x85ebca6bu;
    h = (h ^ (h >> 16)) * 0x7feb352du;
    h = (h ^ (h >> 15)) * 0x846ca68bu;
    return static_cast<double>(h ^ (h >> 16)) / 4294967296.0;
  }

  // How many degrees a table has a time round: a scale's or a cell of numbers' units, a line's own table's.
  // A braid every step of which is a chord, or a rest between chords (helix.ts isStacks): read through, the chord in force.
  static bool stacks(const Cell& t) {
    bool chord = false;
    for (const Atom& a : t.braid) {
      if (a.kind == Atom::Chord) chord = true;
      else if (a.kind != Atom::Rest) return false;
    }
    return chord;
  }

  int periodOf(const Cell& t) const {
    if (t.scan) return static_cast<int>(t.scanSteps.size());
    if (!t.hasStep && !t.blank) return static_cast<int>(t.braid.size());
    return 12;
  }

  // A turning table's turn at `at` (clocking.ts shiftsAt): its steps so far times its stride (decision 113), round after
  // its own length `own` (a bare grid's 12), or with a count's restart, `%n`, its turns begun again every n steps, climbing till then. 0
  // where it has no clock of its own. A tap's restart is refused.
  bool turnOf(const Cell& t, double at, int own, double* turn, std::string* why) const {
    *turn = 0;
    if (!t.hasStep) return true;
    const mc::cells::Step& st = t.step;
    // (a clock of its own, `step=.5`, places time and turns nothing: clocking.ts turned)
    if (st.kind == mc::cells::Step::Rate) return true;
    // (what loops oscillates, it doesn't turn: a voice's, a wave's or a ramp's loop=, resolve.ts loops; one under `hold` turns,
    // as without the word, cells#1334)
    if (st.whole && (t.map == "lin" || t.map == "sample" || isVoice(t) || isWave(t) || t.param("body"))) return true;
    if (st.restart && st.restartBars) return *why = "&" + t.name + ": a turning grid restarted on a tap is not read yet", false;
    const Clock* ck = clockOf(t);
    if (!ck) return *why = "&" + t.name + ": a turning grid's clock is not read yet", false;
    double s;
    if (!heldAt(*ck, at, &s)) return true;
    double step = std::floor(s + 1e-9);
    if (st.restart) step -= std::floor(step / st.restart) * st.restart;
    const double turns = step * t.stride;
    *turn = st.restart ? turns : turns - std::floor(turns / own) * own;
    return true;
  }

  // When a table's turn is read: now, or at its start where it steps on a clock of its own, which turns nothing (turnOf).
  static double turnsAt(const Cell& t, double at) { return t.hasStep && t.step.kind == mc::cells::Step::Rate ? 0 : at; }

  // A degree read through a table: a scale's intervals over its key, or a cell of numbers over the 12.
  bool through(const Cell& t, double degree, double at, double* semis, std::string* why) const {
    if (t.map == "ratios") return *why = "&" + t.name + ": a grid of ratios under another table is not read yet", false;
    std::vector<double> units;
    double period = 12;
    bool altered = false;
    const Cell* below = t.hasOver ? find(t.over.name) : nullptr;
    if (t.hasOver && !below) return *why = "&" + t.over.name + " is no cell of this piece", false;
    // (a table of numbers over a table that isn't a key climbs a lap of that table's entries: helix.ts period)
    const bool onTable = below && !below->blank;
    if (t.scan) {
      double sum = 0;
      for (double x : t.scanSteps) units.push_back(sum), sum += x;
      period = sum;
    } else if (!t.blank && !stacks(t)) {
      for (const Atom& a : t.braid) {
        if (a.kind != Atom::Note || a.repeat != 1 || a.elongate != 1) return *why = "&" + t.name + " as a table: only numbers are read yet", false;
        units.push_back(a.value + a.alter);
        altered = altered || a.alter != 0;
      }
      if (onTable) period = periodOf(*below);
    } else if (!t.blank) {
      if (t.hasShift || (t.hasStride && t.stride != 1) || (t.hasStep && t.step.restart && !t.step.restartBars)) return *why = "&" + t.name + ": a braid of chords turned (shift=, stride=, %n) is not read yet", false;
      // a line read as a table: the step (a chord's notes) it plays then, over its own table, an octave of that table
      // a time round (realize.ts, a table that moves)
      // (the chord in force, decision 120: the last struck at or before now, a rest holding it)
      std::vector<Step> st;
      double struck;
      // (one on a clock of its own doesn't turn, turnOf: its first)
      if (!chordInForce(t, turnsAt(t, at), &st, &struck, why)) return false;
      if (st.empty()) return *why = "", false;  // (nothing to read: no note)
      if (degree != std::floor(degree)) return *why = "&" + t.name + ": a table read at a whole degree", false;
      const int n = static_cast<int>(st.size()), d = static_cast<int>(degree);
      const int idx = ((d % n) + n) % n, oct = (d - idx) / n;
      const Step& u = st[idx];
      if (!t.hasOver) return *semis = u.value + u.alter + 12 * oct, true;
      double v;
      if (!through(*below, u.value + oct * periodOf(*below), at, &v, why)) return false;
      return *semis = v + u.alter, true;
    } else if (!t.hasOver && t.map.empty()) {
      // a bare grid (helix.ts lookup, a root): the degree itself, its shift and its turns added
      double turn;
      if (!turnOf(t, at, 12, &turn, why)) return false;
      return *semis = degree + t.shift + turn, true;
    } else return *why = "&" + t.name + " as a table is not read yet", false;
    if (units.empty() || degree != std::floor(degree)) return *why = "&" + t.name + ": a table read at a whole degree", false;
    // (its own shift=, `0 2 4 5 7 9 11 shift=1`: entry d + shift, those that wrap a lap up; helix.ts rotated)
    if (t.hasShift && t.shift != std::floor(t.shift)) return *why = "&" + t.name + ": shift= a whole number", false;
    const int n = static_cast<int>(units.size());
    // (a table of numbers that steps turns as it steps: its stride a step, round after its own n)
    double turn = 0;
    if (t.hasStep && !t.scan && !turnOf(t, at, n, &turn, why)) return false;
    const int d = static_cast<int>(degree) + (t.hasShift ? static_cast<int>(t.shift) : 0) + static_cast<int>(turn);
    const int idx = ((d % n) + n) % n, oct = (d - idx) / n;
    double v = units[idx] + oct * period;
    // a table below that isn't a key: read through it in turn
    if (onTable) {
      if (altered) return *why = "&" + t.name + ": an accidental over another table is not read yet", false;
      return through(*below, v, at, semis, why);
    }
    // its own table, below it: a key's shift
    if (t.hasOver) {
      const Cell* k = below;
      if (k->map == "ratios") return *why = "&" + k->name + ": a grid of ratios under another table is not read yet", false;
      double shift = k->shift;
      if (k->blank && k->hasStep) {
        double keyTurn;
        if (!turnOf(*k, at, 12, &keyTurn, why)) return false;
        shift += keyTurn;
      }
      if (k->hasTonic) {
        const Cell* tc = find(k->tonic.name);
        if (!tc || tc->braid.size() != 1 || tc->braid[0].kind != Atom::Note) return *why = "the tonic &" + k->tonic.name + ": a note", false;
        shift = tc->braid[0].value;
      }
      v += shift;
    }
    *semis = v;
    return true;
  }

  // A level cell's value at time t: an amp line's step, or a sum of a line's value and numbers.
  bool levelAt(const Cell& c, double t, double* v, int depth = 0) const {
    if (depth > 8) return false;
    // (as its series reads it there, held at 0 below)
    std::vector<Pt> pts;
    if (factorSeries(c, "", t, c.map == "lin" || isMix(c) ? t + 1 : t, &pts) && !pts.empty()) return *v = pts[0].v, true;
    if (c.map.empty() && !isMix(c)) return valueAt(c, t, v, depth);
    if (c.map == "amp") return valueAt(c, t, v, depth);
    if (isMix(c)) {
      const Expr& e = c.braid[0].terms[0];
      return exprAt(e, t, v, depth);
    }
    return false;
  }

  static bool holdsThen(double a, const std::string& op, double b) { return op == ">=" ? a >= b : op == ">" ? a > b : op == "<=" ? a <= b : a < b; }

  bool exprAt(const Expr& e, double t, double* v, int depth) const {
    if (e.kind == Expr::Num) return *v = e.value, true;
    if (e.kind == Expr::Cellref) {
      const Cell* c = find(e.ref, false);
      if (!c) return false;
      const bool got = c->map == "amp" || isMix(*c) ? levelAt(*c, t, v, depth + 1) : valueAt(*c, t, v, depth + 1);
      if (got && e.hasLevel) *v *= e.level;
      return got;
    }
    if (e.kind == Expr::Cmp) {
      // (a comparison: 1 where it holds then, 0 where it doesn't, valuesum.ts holdsGate)
      double a, b;
      if (!exprAt(e.items[0], t, &a, depth + 1) || !exprAt(e.items[1], t, &b, depth + 1)) return false;
      return *v = holdsThen(a, e.op, b) ? 1 : 0, true;
    }
    double acc = e.kind == Expr::Prod ? 1 : 0;
    for (size_t i = 0; i < e.items.size(); i++) {
      double x;
      if (!exprAt(e.items[i], t, &x, depth + 1)) return false;
      if (e.kind == Expr::Prod) acc *= x;
      else acc += e.signs[i] * x;
    }
    *v = acc;
    return true;
  }

  // A line's value at time t: the step sounding then (0 in a rest; a value sum's, read then).
  // (what a note reads, every other note of its chord reads there too: kept while the notes of a window are laid, but not
  // while a line is being read, which is to see each cell it reads: Reading)
  bool valueAt(const Cell& c, double t, double* v, int depth = 0) const {
    if (!laying_ || reads_) return valueRead(c, t, v, depth);
    for (const KeptValue& k : values_)
      if (k.cell == &c && k.t == t) return *v = k.v, true;
    if (!valueRead(c, t, v, depth)) return false;
    values_[valueNext_++ % KEPT] = {&c, t, *v};
    return true;
  }
  bool valueRead(const Cell& c, double t, double* v, int depth) const {
    const Step* st;
    if (!stepsAt(c, t, &st)) return false;
    if (st && st->sum) return exprAt(*st->sum, t, v, depth + 1);
    *v = !st ? 0 : st->value + st->alter;
    // (a level over a table of levels, `map=amp over=&accents`: the entry its number picks, held at the table's edges,
    // not turned: series.ts throughTable)
    if (c.map == "amp" && c.hasOver && st) {
      const Cell* table = find(c.over.name);
      Line l;
      if (!table || table->hasOver || table->hasStep || !flatten(*table, l, 1, 0)) return false;
      std::vector<double> entries;
      for (const Step& x : l.steps) {
        if (x.rest || x.voice || x.sum) return false;
        entries.push_back(x.value + x.alter);
      }
      if (entries.empty()) return false;
      const long n = static_cast<long>(entries.size()), i = static_cast<long>(std::floor(*v + .5));
      *v = entries[static_cast<size_t>(std::min(n - 1, std::max(0L, i)))];
    }
    return true;
  }

  // A mix's term that is a value (decision 079): numbers and cells of numbers, summed and multiplied, no voice in it.
  bool valueSum(const Expr& e, int depth) const {
    if (depth > 8) return false;
    if (e.kind == Expr::Num) return true;
    if (e.kind == Expr::Cellref) {
      const Cell* c = find(e.ref.name);
      return c && !notesSum(*c) && !isVoice(*c) && !c->param("play") && (c->map.empty() || c->map == "amp") && (!isMix(*c) || valueSum(c->braid[0].terms[0], depth + 1));
    }
    if (e.kind == Expr::Cmp) return depth > 0 && valueSum(e.items[0], depth + 1) && valueSum(e.items[1], depth + 1);  // (1 or 0: exprAt)
    if (e.kind != Expr::Sum && e.kind != Expr::Prod) return false;
    if (e.kind == Expr::Prod && depth == 0) {
      bool num = false;
      for (const Expr& x : e.items) num = num || x.kind == Expr::Num || x.kind == Expr::Sum;
      if (!num) return false;  // (a product of cells alone is a line times a voice, read by the mix)
    }
    for (const Expr& x : e.items)
      if (!valueSum(x, depth + 1)) return false;
    return e.kind == Expr::Sum || depth > 0;
  }

  // ---- a pitch sum's held terms (series.ts modulation): each in semitones, held from its last step (a rest, and a step
  // left out on its lap, holds the one before; nothing yet, 0), a term of no clock its first step

  // A held term's steps, in cells' order: by where they start, then what they hold.
  static std::vector<const Step*> inOrder(const std::vector<Step>& steps) {
    std::vector<const Step*> out;
    for (const Step& x : steps)
      if (!x.rest) out.push_back(&x);
    std::stable_sort(out.begin(), out.end(), [](const Step* a, const Step* b) { return a->at != b->at ? a->at < b->at : a->value < b->value; });
    return out;
  }
  // The entries of the chord a step belongs to: those at its step that play on its laps (series.ts chordOf).
  static bool sameChord(const Step& a, const Step& b) {
    if (std::fabs(a.at - b.at) >= TIME_SLACK || (a.of > 1 && b.of > 1 && (a.of != b.of || a.is != b.is)) || a.ratchets.size() != b.ratchets.size()) return false;
    for (size_t i = 0; i < a.ratchets.size(); i++) {
      const Ratchet &x = a.ratchets[i], &y = b.ratchets[i];
      if (x.cell != y.cell || x.offset != y.offset || x.share != y.share || x.of != y.of || x.is != y.is || x.picks.size() != y.picks.size()) return false;
    }
    return true;
  }
  // The step in force at step `c` of a line, as drawn on its lap: the last that starts at or before it, this lap or the one
  // before (series.ts inForce).
  const Step* inForce(const Cell& c, const std::vector<const Step*>& steps, const Count& n, double at, Step* room) const {
    const double lap0 = std::floor((at + TIME_SLACK) / n.period);
    for (double lap : {lap0, lap0 - 1}) {
      const Step* last = nullptr;
      for (const Step* x : steps)
        if (lap * n.period + x->at <= at + TIME_SLACK)
          if (const Step* d = drawn(c, *x, static_cast<long>(lap), [&] { return n.at(lap * n.period + x->at); }, room)) {
            last = d == room ? &(held_step_ = *room) : d;
          }
      if (last) return last;
    }
    return nullptr;
  }
  // How many entries a held term's chord has at `t` (series.ts chordSizeAt): 1 where it holds a note, or nothing.
  int chordSizeAt(const Mod& m, double t) const {
    const Cell& c = *m.first;
    if (c.map == "lin") return 1;
    const Line* lp = lineOf(c, true);
    if (!lp) return 1;
    std::vector<const Step*> steps = inOrder(lp->steps);
    if (steps.empty()) return 1;
    if (!c.hasStep) return static_cast<int>(std::count_if(steps.begin(), steps.end(), [&](const Step* x) { return sameChord(*x, *steps[0]); }));
    std::vector<Pt> got;
    const bool read = overTime(c, *lp, t, t, &got, [&](const Count& counted, double from, double, std::vector<Pt>* out) {
      Opened opened;
      const bool open = this->opened(c, lp->steps, counted, from, from, &opened);
      const Count& n = open ? opened.n : counted;
      if (open) steps = inOrder(opened.steps);
      Step room;
      const double at = n.stepAt(from);
      const Step* e = inForce(c, steps, n, at, &room);
      int k = 0;
      // (its entries counted on this lap where it plays on this one too, though it is the lap before's held into it)
      long on = static_cast<long>(std::floor((at + TIME_SLACK) / n.period));
      if (e && !drawn(c, *e, on, [&] { return n.at(static_cast<double>(on) * n.period + e->at); }, &room)) on--;
      if (e)
        for (const Step* x : steps) k += std::fabs(x->at - e->at) < TIME_SLACK && Planner::onLap(on, x->of, x->is) && soundsOnce(x->ratchets, on);
      out->push_back({from, static_cast<double>(std::max(1, k)), false});
      return true;
    });
    return read && !got.empty() ? static_cast<int>(got[0].v) : 1;
  }
  // A held term over [from, to) (series.ts modulation): its pitch at `from`, then each change, its entry `pick` of a chord
  // (wrapping where it has fewer, #978), -1 its note; a ramped one's as `rampOver` reads it. False where it can't be read.
  bool heldSeries(const Mod& m, double from, double to, int pick, std::vector<Pt>* out) const {
    out->clear();
    const Cell& c = *m.first;
    const Line* lp = lineOf(c, true);
    if (!lp) return unlaid("&" + c.name + ": a step it holds is not read yet");
    // (its steps in order, its entry `pick` of each chord alone)
    const auto heldSteps = [&](const std::vector<Step>& of) {
      std::vector<const Step*> steps = inOrder(of);
      if (pick < 0) return steps;
      std::vector<const Step*> kept;
      for (const Step* e : steps) {
        std::vector<const Step*> chord;
        for (const Step* x : steps)
          if (sameChord(*x, *e)) chord.push_back(x);
        if (chord[static_cast<size_t>(pick) % chord.size()] == e) kept.push_back(e);
      }
      return kept;
    };
    const std::vector<const Step*> written = heldSteps(lp->steps);
    if (written.empty()) return out->push_back({from, 0, false}), true;
    std::string why;
    bool good = true;
    const auto pitch = [&](const Step& x, double at) {
      double v;
      if (semitones(c, x, at, &v, &why)) return m.second * v;
      good = good && why.empty();
      return static_cast<double>(NAN);
    };
    if (!c.hasStep) out->push_back({from, pitch(*written[0], from), false});
    else {
      const bool read = overTime(c, *lp, from, to, out, [&](const Count& counted, double a, double b, std::vector<Pt>* pts) {
        if (c.map == "lin") return rampOver(c, *lp, counted, a, b, pitch, pts);
        Opened opened;
        const bool open = this->opened(c, lp->steps, counted, a, b, &opened);
        const Count& n = open ? opened.n : counted;
        const std::vector<const Step*> steps = open ? heldSteps(opened.steps) : written;
        Step room;
        const double c0 = n.stepAt(a), c1 = n.stepAt(b);
        const Step* last = inForce(c, steps, n, c0, &room);
        pts->push_back({a, last ? pitch(*last, a) : 0, false});
        for (double lap = std::floor(c0 / n.period); lap * n.period < c1; lap++)
          for (const Step* x : steps) {
            const double k = lap * n.period + x->at;
            if (k <= c0 + TIME_SLACK || k >= c1 - TIME_SLACK) continue;
            const double at = n.at(k);
            const Step* d = drawn(c, *x, static_cast<long>(lap), [&] { return at; }, &room);
            if (!d) continue;
            const double v = pitch(*d, at);
            if (std::isfinite(v)) pts->push_back({at, v, false});
          }
        return true;
      });
      if (!read) return unlaid("&" + c.name + ": a held term on this clock is not read yet");
    }
    return good || unlaid(why);
  }

  // ---- notes

  // A track's notes in [from, to): as its line lays them, then, under `lead`, each chord led from the one before.
  void notes(const Track& t, double from, double to, std::vector<Note>& out) const {
    const size_t first = out.size();
    if (t.head) return tapeNotes(t, from, to, out);
    if (t.law) return streamNotes(t, from, to, out);
    laidNotes(t, from, to, out);
    if (!t.line || !t.line->lead || out.size() == first) return;
    // (lead, #1243: each chord's tones at the octaves nearest the chord before; the chord before a lasting line's one
    // step is the one the piece it took over from sounded there, Plan.led; a line that steps leads from its own, not
    // read yet)
    if (!heldClock(*t.line)) return void(unlaid("&" + t.line->name + ": lead on a line that steps is not read yet"));
    if (!led_) return;
    auto semi = [](double f) { return 69 + 12 * std::log2(f / 440); };
    for (size_t a = first; a < out.size();) {
      size_t b = a;
      while (b < out.size() && std::fabs(out[b].at - out[a].at) < TIME_SLACK) b++;
      if (out[a].at <= led_->at + TIME_SLACK && led_->at < out[a].at + out[a].dur - TIME_SLACK) {
        std::vector<double> as;
        for (size_t k = a; k < b; k++) as.push_back(semi(out[k].freq));
        const double lo = *std::min_element(as.begin(), as.end()) - 12, hi = *std::max_element(as.begin(), as.end()) + 12;
        const std::vector<double> to = leadTones(as, led_->notes, lo, hi);
        for (size_t k = a; k < b; k++)
          if (std::fabs(to[k - a] - as[k - a]) > TIME_SLACK) out[k].freq *= std::pow(2.0, (to[k - a] - as[k - a]) / 12);
      }
      a = b;
    }
  }

  // Voice leading (lead.ts leadTones, #1243): each of `tones` moved by whole octaves within lo..hi so the voices move
  // least from `before` (Kuhn and Munkres): past as many tones as voices, a tone goes nearest any voice; ties lower.
  static std::vector<double> leadTones(const std::vector<double>& tones, const std::vector<double>& before, double lo, double hi) {
    if (before.empty() || tones.empty()) return tones;
    std::vector<std::vector<double>> places;
    for (double m : tones) {
      std::vector<double> o;
      for (double k = std::ceil((lo - m) / 12 - 1e-9); m + 12 * k <= hi + 1e-9; k++) o.push_back(m + 12 * k);
      if (o.empty()) o.push_back(m);
      places.push_back(o);
    }
    auto dist = [&](double p) {
      double d = INFINITY;
      for (double x : before) d = std::min(d, std::fabs(p - x));
      return d;
    };
    auto nearest = [&](size_t i, double x) {
      double best = places[i][0];
      for (double p : places[i])
        if (std::fabs(p - x) < std::fabs(best - x) - 1e-9) best = p;
      return best;
    };
    auto nearestAny = [&](size_t i) {
      double best = places[i][0];
      for (double p : places[i])
        if (dist(p) < dist(best) - 1e-9) best = p;
      return best;
    };
    const size_t n = std::max(tones.size(), before.size());
    auto cost = [&](size_t i, size_t j) { return i >= tones.size() ? 0.0 : j >= before.size() ? dist(nearestAny(i)) : std::fabs(nearest(i, before[j]) - before[j]); };
    // (the least-cost assignment, rows to columns, with potentials: lead.ts assign)
    std::vector<double> u(n + 1, 0), v(n + 1, 0);
    std::vector<size_t> p(n + 1, 0), way(n + 1, 0);
    for (size_t i = 1; i <= n; i++) {
      p[0] = i;
      size_t j0 = 0;
      std::vector<double> minv(n + 1, INFINITY);
      std::vector<bool> used(n + 1, false);
      do {
        used[j0] = true;
        const size_t i0 = p[j0];
        double delta = INFINITY;
        size_t j1 = 0;
        for (size_t j = 1; j <= n; j++) {
          if (used[j]) continue;
          const double cur = cost(i0 - 1, j - 1) - u[i0] - v[j];
          if (cur < minv[j] - 1e-12) minv[j] = cur, way[j] = j0;
          if (minv[j] < delta - 1e-12) delta = minv[j], j1 = j;
        }
        for (size_t j = 0; j <= n; j++) {
          if (used[j]) u[p[j]] += delta, v[j] -= delta;
          else minv[j] -= delta;
        }
        j0 = j1;
      } while (p[j0] != 0);
      do {
        const size_t j1 = way[j0];
        p[j0] = p[j1];
        j0 = j1;
      } while (j0);
    }
    std::vector<size_t> to(n, 0);
    for (size_t j = 1; j <= n; j++)
      if (p[j]) to[p[j] - 1] = j - 1;
    std::vector<double> out;
    for (size_t i = 0; i < tones.size(); i++) out.push_back(to[i] >= before.size() ? nearestAny(i) : nearest(i, before[to[i]]));
    return out;
  }

  // ---- streams (decision 085, #792: realize.ts streamOf, lawLap, lawNotes)

  // A note of a lap: its step in the lap, length in steps, pitch as a ratio to the voice's, level and channel gains.
  struct LapNote {
    double step, dur, ratio, level, gains[2];
  };
  static constexpr double LAP_VOICE = 261.6255653005986;  // (the lap's voice, `s=sine loop=C4`)
  static constexpr size_t LAPS_KEPT = 96;

  // The cells a stream's lap reads: its line, its levels that are fills of the same fragment, and what they read.
  std::vector<std::string> streamCells(const Track& t) const {
    std::vector<std::string> names, queue{t.line->name};
    for (const Cell* lc : t.levels)
      if (lc->hasFill && lc->fill.fragment == t.line->fill.fragment) queue.push_back(lc->name);
    auto reads = [&](const Cell& c, std::vector<std::string>* out) {
      auto add = [&](const std::string& n) {
        if (!n.empty() && n != c.name && cells_.count(n)) out->push_back(n);
      };
      if (c.hasOver) add(c.over.name);
      if (c.hasOn) add(c.on.name);
      if (c.hasTonic) add(c.tonic.name);
      if (c.hasScanMode) add(c.scanMode.name);
      if (c.hasEvenPhase) add(c.evenPhase.name);
      if (c.hasPitch) add(c.pitch.name);
      if (c.hasEnv) add(c.env.name);
      if (c.hasStep && !c.hasFill && c.step.kind == mc::cells::Step::Driven) add(c.step.driver.name);
      for (const auto& [k, pc] : c.paramCells)
        for (const Ref& r : pc.factors) add(r.name);
      for (const Atom& a : c.braid)
        if (a.kind == Atom::Cellref) add(a.ref.name);
    };
    while (!queue.empty()) {
      const std::string n = queue.front();
      queue.erase(queue.begin());
      if (std::find(names.begin(), names.end(), n) != names.end()) continue;
      names.push_back(n);
      for (const Cell& c : *all_)
        if (c.name == n) reads(c, &queue);
    }
    return names;
  }

  // One unit lap of a stream: its cells with each fill's answer for this lap in place of its first, laid on a voice of
  // their own, so its notes go through its tables and its places through its line's pan=. False, the note unlaid,
  // where the lap can't be laid.
  bool lawLap(const Track& t, long lap, const std::vector<LapNote>** out) const {
    const laws::Law& L = *t.law;
    const long unit = L.unit(), laps = L.cycle / unit, k = ((lap % laps) + laps) % laps;
    auto key = std::make_pair(&t, k);
    if (auto it = laps_.find(key); it != laps_.end()) return *out = &it->second, true;
    std::vector<Cell> lapCells;
    std::vector<std::string> levels;
    for (const Cell* lc : t.levels)
      if (lc->hasFill && lc->fill.fragment == t.line->fill.fragment) levels.push_back(lc->name);
    for (const std::string& n : streamCells(t)) {
      for (const Cell& c : *all_) {
        if (c.name != n) continue;
        Cell x = c;
        if (x.hasFill) {
          const laws::Fill* f = L.fillOf(x.fill.fragment == L.fragment ? x.fill.name : "");
          if (!f || f->mark) return unlaid("&" + x.name + ": fill(" + x.fill.fragment + ", " + x.fill.name + ") is no fill of its law");
          std::vector<Atom> braid;
          // (a fill of no lap, filled once; one with a lap, its lap where this unit lap falls)
          if (!L.fill(x.fill.name, f->lap > 0 ? (k * unit) / f->lap : 0, &braid)) return unlaid("&" + x.name + ": its law left it unfilled");
          x.braid = std::move(braid);
          x.blank = x.braid.empty();
          x.hasFill = false;
          // (a line that steps, steps once a step of the law's own, its code's time: step=1)
          if (x.hasStep) {
            x.step = mc::cells::Step{};
            x.step.kind = mc::cells::Step::Rate;
            x.step.perSecond = 1;
          }
        }
        lapCells.push_back(std::move(x));
      }
    }
    Cell voice;
    voice.name = "lapVoice";
    voice.params.emplace_back("s", Value{false, 0, "sine"});
    voice.hasStep = true;
    voice.step.whole = true;
    voice.step.kind = mc::cells::Step::Rate;
    voice.step.perSecond = LAP_VOICE;
    voice.blank = true;
    lapCells.push_back(voice);
    Cell card;
    card.name = "lapOut";
    card.map = "sample";
    card.blank = false;
    Atom mix;
    mix.kind = Atom::Mix;
    Expr prod;
    prod.kind = Expr::Prod;
    for (const std::string& n : [&] {
           std::vector<std::string> v{t.line->name};
           v.insert(v.end(), levels.begin(), levels.end());
           v.push_back("lapVoice");
           return v;
         }()) {
      Expr r;
      r.kind = Expr::Cellref;
      r.ref.name = n;
      prod.items.push_back(r);
    }
    mix.terms.push_back(prod);
    card.braid.push_back(mix);
    lapCells.push_back(card);
    Planner sub;
    if (!sub.lay(lapCells)) return unlaid(L.fragment + std::string(", lap ") + std::to_string(k) + ": " + sub.error());
    std::vector<Note> notes = sub.between(0, static_cast<double>(unit));
    if (!sub.unlaid().empty()) return unlaid(L.fragment + std::string(", lap ") + std::to_string(k) + ": " + sub.unlaid());
    std::vector<LapNote> got;
    for (const Note& n : notes) {
      if (n.off) continue;
      if (!n.bends.empty() || !n.levels.empty() || !n.moves.empty() || !n.params.empty()) return unlaid(L.fragment + std::string(": a lap's note that moves is not laid yet"));
      got.push_back({n.at, n.dur, n.freq / LAP_VOICE, n.level, {n.gains[0], n.gains[1]}});
    }
    std::sort(got.begin(), got.end(), [](const LapNote& a, const LapNote& b) { return a.step < b.step || (a.step == b.step && a.ratio < b.ratio); });
    if (laps_.size() >= LAPS_KEPT) laps_.erase(laps_.begin());
    return *out = &laps_.emplace(key, std::move(got)).first->second, true;
  }

  // A stream's notes starting in [from, to): each unit lap it reaches, its steps placed from where its clock's anchor=
  // stands against the law's own origin (realize.ts eventsBetween's laws).
  void streamNotes(const Track& t, double from, double to, std::vector<Note>& out) const {
    const laws::Law& L = *t.law;
    const long unit = L.unit();
    const Cell* clockCell = t.line->fill.clock.empty() ? nullptr : find(t.line->fill.clock);
    const Value* anchor = clockCell ? clockCell->param("anchor") : nullptr;
    const long off = L.anchorSteps(anchor && anchor->isNumber, anchor && anchor->isNumber ? anchor->number : 0);
    const double sps = L.stepSeconds;
    const double s0 = std::ceil(from / sps - 1e-9) + off, s1 = std::ceil(to / sps - 1e-9) + off;
    if (!t.voice) return void(unlaid("&" + t.line->name + ": a stream with no voice of its own is not laid yet"));
    if (!t.mods.empty() || t.offset != 0 || t.lock || t.gate ||
        std::any_of(t.path.begin(), t.path.end(), [](const Cell* m) { return !m->params.empty() || !m->paramCells.empty(); }))
      return void(unlaid("&" + t.line->name + ": a stream played this way is not laid yet"));
    if (t.ring) return void(unlaid("&" + t.line->name + ": a stream on two voices multiplied is not laid yet"));
    const double base = baseFreq(*t.voice);
    const Value* vg = t.voice->param("gain");
    const double k = vg && vg->isNumber ? vg->number : 1;
    for (long lap = static_cast<long>(std::floor(s0 / unit)); lap * unit < s1; lap++) {
      const std::vector<LapNote>* notes;
      if (!lawLap(t, lap, &notes)) return;
      for (const LapNote& n : *notes) {
        const double step = static_cast<double>(lap * unit) + n.step;
        if (step < s0 || step >= s1) continue;
        Note x;
        x.at = (step - static_cast<double>(off)) * sps;
        x.dur = n.dur * sps;
        x.voice = t.voice->name;
        x.freq = base * n.ratio;
        // (on a card of two steps, each side its own: outs.ts)
        x.gains[0] = (t.sided ? t.sides[0] : t.gain) * n.gains[0] * k;
        x.gains[1] = (t.sided ? t.sides[1] : t.gain) * n.gains[1] * k;
        x.level = n.level;
        x.midi = t.midi;
        out.push_back(x);
      }
    }
  }

  // How a tape moves (clocking.ts tapeMotion): how far it has moved at x, in tape-seconds, when it has moved u, and how
  // fast it runs at x; with its clock (a meter, a belt: physics and all), or real time where it has none.
  struct TapeMotion {
    const Motion* w = nullptr;
    double per = 1;
    bool moving = false;
    double pos(double x) const {
      x = std::max(0.0, x);
      return moving ? ((w ? w->nominal(x) : x) * per) / per : x;
    }
    double real(double u) const {
      if (u <= 0) return 0.0;
      if (!moving) return u;
      const double ideal = (u * per) / per;
      return w ? w->real(ideal) : ideal;
    }
    double speed(double x) const {
      const double a = std::max(0.0, x - 0.01);
      return std::max(1e-3, (pos(x + 0.01) - pos(a)) / (x + 0.01 - a));
    }
  };
  bool motionOf(const Cell& tape, TapeMotion* m) const {
    m->w = warpOf(tape);
    m->moving = tape.hasStep;
    if (!tape.hasStep) return true;
    const auto& [good, k] = laidClock(tape, 0);
    if (!good || k.size() != 1 || k[0].t0 != 0 || k[0].s0 != 0 || (tape.step.kind == mc::cells::Step::Driven && tape.step.ratio != 1)) return false;
    m->per = k[0].rate;
    return true;
  }

  // A tape (realize.ts, taped): what its write head records passes a read head at= tape-seconds on, when the tape has
  // moved that far, and on a loop of length= again every length, (1 - erase=) as loud each pass under the write head.
  // The tape moves with its clock (physics and all, tapeMotion); varispeed= on it bends what it plays by its speed then
  // against its speed when it was written, two octaves at most either way.
  void tapeNotes(const Track& t, double from, double to, std::vector<Note>& out) const {
    const Value* pv = t.head->param("play");
    const Cell* tape = pv ? find(pv->text) : nullptr;
    if (!tape) return;
    auto num = [](const Cell& x, const char* k, double d) {
      const Value* v = x.param(k);
      return v && v->isNumber ? v->number : d;
    };
    const double at0 = num(*t.head, "at", 0), length = num(*tape, "length", 0), erase = std::min(1.0, std::max(0.0, num(*tape, "erase", 1)));
    const double vari = num(*tape, "varispeed", 0);
    TapeMotion m;
    if (!motionOf(*tape, &m)) return void(unlaid("&" + tape->name + ": a tape on a clock of sections, or of a rate to its driver's, is not laid yet"));
    const bool moving = m.moving;
    auto pos = [&](double x) { return m.pos(x); };
    auto real = [&](double u) { return m.real(u); };
    auto speed = [&](double x) { return m.speed(x); };
    const double keep = 1 - erase;
    const int passes = length > 0 ? static_cast<int>(std::min(40.0, keep > 0 ? std::ceil(std::log(0.02) / std::log(keep)) : 1)) : 1;
    Track source = t;
    source.head = nullptr;
    for (int k = 0; k < passes; k++) {
      const double shift = at0 + k * length, g = std::pow(keep, k);
      const double s0 = real(pos(from) - shift), s1 = real(pos(to) - shift);
      if (!(s1 > 0) || !std::isfinite(s1)) continue;
      auto through = [&](double x) { return real(pos(x) + shift); };
      std::vector<Note> got;
      notes(source, std::max(0.0, s0), s1, got);
      for (Note& e : got) {
        const double at = through(e.at);
        if (!(at >= from && at < to) || !std::isfinite(at)) continue;
        const double end = through(e.at + e.dur);
        // (a tape at a standstill records nothing)
        if (moving && speed(e.at) < 0.05) continue;
        const double ratio = vari ? std::min(4.0, std::max(0.25, std::pow(speed(at) / speed(e.at), vari))) : 1;
        Note n = e;
        n.at = at;
        n.dur = std::max(0.01, (std::isfinite(end) ? end : at + e.dur) - at);
        n.freq = e.freq * ratio;
        for (Note::Bend& b : n.bends) b.at = through(b.at);
        for (Note::Level& l : n.levels) l.at = through(l.at);
        for (PointParam& m : n.moves)
          for (PointParam::Point& x : m.points) x.at = through(x.at);
        for (Note::Through& th : n.through)
          for (PointParam& m : th.moves)
            for (PointParam::Point& x : m.points) x.at = through(x.at);
        n.gains[0] *= g, n.gains[1] *= g;
        out.push_back(std::move(n));
      }
    }
  }

  // A step's copies under the ratchets read from cells it is in, from the `r`th (realize.ts ratcheted): the count read where
  // the frame begins, a whole one from 1 (a rest there: 1; a half rounds up, and one a float's width under it is a half, cells#1348), the frame struck that often, what it holds going through as
  // many of its own laps, from `lap` of the frame's. Worked out in cells' order, what a copy draws being keyed on where it is.
  struct Copy {
    double s, at, len;  // (its step of the line, and in its lap)
    std::vector<Chosen> chosen;
  };
  template <class Begins>
  void ratcheted(const std::vector<Ratchet>& rs, size_t r, const Copy& c, long lap, double per, const Begins& begins, std::vector<Copy>* out) const {
    if (r == rs.size()) return out->push_back(c);
    const Ratchet& q = rs[r];
    const double frame = c.len / q.share, start = c.s - q.offset * frame;
    int n = 1;
    if (double v; sounding(*q.cell, begins(start, frame), &v)) n = static_cast<int>(std::min(1024.0, std::max(1.0, std::floor(v + 1e-9 + .5))));
    const long first = n * q.inner(lap);
    for (int j = 0; j < n; j++) {
      if (!onLap(first + j, q.of, q.is)) continue;
      const double moved = start + (j + q.offset) * frame / n - c.s;
      Copy x{c.s + moved, c.at + moved, c.len / n, c.chosen};
      // (a choice inside is drawn where the lap of what it holds begins: laps of the line from this one, and the step there)
      for (Chosen p : q.picks) {
        const long m = j + p.lap, by = static_cast<long>(std::floor(static_cast<double>(m) / n));
        const double from = c.at - q.offset * frame + ((static_cast<double>(m - by * n) + p.at) * frame) / n;
        const long on = static_cast<long>(std::floor((from + TIME_SLACK) / per));
        p.lap = by + on, p.at = from - static_cast<double>(on) * per;
        x.chosen.push_back(std::move(p));
      }
      ratcheted(rs, r + 1, x, first + j, per, begins, out);
    }
  }

  // A step of a cell drawn on its lap (realize.ts drawnIn): null where its lap, a choice or its chance leaves it out, else
  // itself, or where it is a choice of notes the one drawn, in `room`. Keyed on what the cell plays (drawSeed), the lap and
  // where the step is; `begins`, the second it begins at, where its chance is read from cells.
  template <class Begins>
  const Step* drawn(const Cell& c, const Step& s, long lap, const Begins& begins, Step* room) const {
    if (!onLap(lap, s.of, s.is) || !soundsOnce(s.ratchets, lap)) return nullptr;
    return thrown(c, s, lap, s.at, s.chosen, begins, room);
  }
  template <class Begins>
  const Step* thrown(const Cell& c, const Step& s, long lap, double at, const std::vector<Chosen>& chosen, const Begins& begins, Step* room) const {
    if (s.chance < 0 && s.options.empty() && chosen.empty()) return &s;
    const std::string* seed = drawSeed(c);
    if (!seed) return nullptr;  // (refused as the piece is laid, or its reader: readable)
    for (const Chosen& x : chosen)
      if (std::floor(drawkey::chanceOf(*seed + "|" + std::to_string(lap + x.lap) + "|" + toFixed(x.at, 6) + "|" + x.id + "|picks") * x.of) != x.is) return nullptr;
    if (s.chance < 0 && s.options.empty()) return &s;
    const std::string key = *seed + "|" + std::to_string(lap) + "|" + toFixed(at, 6);
    double chance = s.chance;
    if (!s.moving.empty()) {
      // (x?&p, chance=&p: each a chance of its own beside those written)
      const double then = begins();
      const auto read = [&](const MovingChance& m) {
        double v;
        for (const std::string* from : m.from)
          if (from && sounding(*from, then, &v) && std::isfinite(v)) return std::min(1.0, std::max(0.0, v));
        return m.otherwise;
      };
      double keep = s.chance > 0 ? 1 - s.chance : 1;
      for (const MovingChance& m : s.moving) chance = read(m), keep *= 1 - chance;
      if (s.chance > 0 || s.moving.size() > 1) chance = 1 - keep;
    }
    if (chance >= 0 && drawkey::chanceOf(key + "|sounds") >= 1 - chance) return nullptr;
    if (s.options.empty()) return &s;
    const auto& o = s.options[static_cast<size_t>(std::floor(drawkey::chanceOf(key + "|picks") * s.options.size()))];
    *room = s;
    room->value = o.first, room->alter = o.second;
    return room;
  }

  void laidNotes(const Track& t, double from, double to, std::vector<Note>& out) const {
    const Laying laying(*this);
    // (a line on a clock a motor turns: its steps where the clock has come that far, clocking.ts base, physics.ts)
    const Motion* warp = warpOf(*t.line);
    const Clock* ckp = plainClockOf(*t.line);
    if (warp) {
      const auto& [good, k] = laidClock(*t.line, 0);
      ckp = good ? &k : nullptr;
    }
    const Line* lp = lineOf(*t.line, true);
    if (!ckp || !lp || lp->length <= 0) return;
    const Clock& ck = *ckp;
    const Line& l = *lp;
    const Value* gv = t.voice && t.kit.empty() && !t.gate ? t.voice->param("glide") : nullptr;
    const SwungTap* tap = swungTap(*t.line);
    if (tap && tap->lean) {
      // (a section's line, started again with it: its pairs leaned from there, not laid yet)
      if (ck.size() != 1 || ck[0].t0 != 0 || ck[0].s0 != 0) return void(unlaid("&" + t.line->name + ": a line with a swing of its own, started again by a section, is not laid yet"));
    }
    if (warp && ((gv && gv->isNumber && gv->number > 0) || tap || ck.size() != 1 || ck[0].t0 != 0 || ck[0].t1 != INFINITY || t.line->step.restart || t.selects.size()))
      return void(unlaid("&" + t.line->name + ": a line on a motor's clock that glides, swings, restarts or is switched is not laid yet"));
    if (gv && gv->isNumber && gv->number > 0) return glided(t, l, ck, gv->number, from, to, out);
    const auto shared = shares_.find(t.line->name);
    const Cell* shareBy = shared == shares_.end() ? nullptr : find(shared->second);
    const double shareOwn = t.line->hasLegato ? t.line->legato : 1;
    std::vector<Copy> copies;  // (of one step: its room kept from step to step)
    Step room;
    double spread = 0;
    for (const Step& x : l.steps) spread = std::max(spread, spreadOf(x));
    const double behind = spread > 0 ? 1 + std::ceil(spread / l.length) : 1;
    for (const Seg& g : ck) {
      const double lo = std::max(from, g.t0), hi = std::min(to, g.t1);
      if (hi <= lo) continue;
      // (a motor's window: the nominal seconds it covers, its steps then placed in real time)
      const double nLo = warp ? warp->nominal(lo) : lo, nHi = warp ? warp->nominal(hi) + Motion::DT : hi;
      const double sLo = g.s0 + (nLo - g.t0) * g.rate, sEnd = g.s0 + (nHi - g.t0) * g.rate;
      // (past the window by as far as a copy may come before its step; from the lap before a section comes on, and
      // none begun once it is off, as cells lays it)
      double last = sEnd + spread + (tap ? l.length : 0);
      const double first = std::max(std::floor(g.s0 / l.length) - 1, std::isfinite(g.until) ? 0.0 : -1.0);
      if (spread > 0 && g.t1 == g.until) last = std::min(last, g.s0 + (g.t1 - g.t0) * g.rate);
      for (long k = static_cast<long>(std::floor(sLo / l.length) - behind); k * l.length < last; k++)
        for (const Step& whole : l.steps) {
          if (whole.rest) continue;
          // (none that starts before the clock does here; one struck again as it is read is its copies', each where it lies)
          if (whole.ratchets.empty() ? k * l.length + whole.at < g.s0 - TIME_SLACK : k < first) continue;
          if (whole.of > 1 && ((k % whole.of) + whole.of) % whole.of != whole.is) continue;
          // (where what it is copied in begins and ends: itself, the frame it is struck in, or for one frame in another
          // as far as they reach)
          const double own = k * l.length + whole.at;
          double frame = whole.len, opens = own;
          if (whole.ratchets.size() == 1) frame = whole.len / whole.ratchets[0].share, opens = own - whole.ratchets[0].offset * frame;
          else if (whole.ratchets.size() > 1) opens = own - spreadOf(whole), frame = 2 * (own - opens);
          // (one whose count or share is read: nowhere near the window, not read)
          if ((!whole.ratchets.empty() || shareBy) && (opens > sEnd + 1 || opens + frame < sLo - 1)) continue;
          // (on a clock driven from a steady root, placed as cells places it: the step over the rate to the root, over
          // the root's steps a second)
          const bool rooted = g.base > 0 && g.t0 == 0 && g.s0 == 0;
          auto time = [&](double x) {
            const double ideal = rooted ? x / g.rel * g.unit / g.base : g.t0 + (x - g.s0) / g.rate;
            return warp ? warp->real(ideal) : ideal;
          };
          // (when a step placed there begins, `len` long: where its swing plays it)
          auto begins = [&](double x, double len) { return tap && tap->bent ? bentTime(*tap, x) : tap ? time(swungStep(*tap, x, swing::divisionOf(x, len))) : time(x); };
          // (nothing of it starts in the window: not read, nor copied)
          if (!tap && !warp && (time(opens) >= hi - TIME_SLACK || time(whole.ratchets.empty() ? own : opens + frame) < lo - TIME_SLACK)) continue;
          copies.clear();
          ratcheted(whole.ratchets, 0, {own, whole.at, whole.len, whole.chosen}, k, l.length, begins, &copies);
          for (const Copy& c : copies) {
          Step s = whole;
          s.at = c.at, s.len = c.len;
          const double written = c.s;
          // (on a swung meter, its onset and its end where the swing places them, a part of a step as a division of
          // its length: realize.ts make, clocking.ts swungTapMap)
          double at = time(written), dur = NAN;
          double share = shareOwn;
          if (shareBy)
            if (double v; sounding(shareBy->name, begins(written, s.len), &v)) share = v;
          if (shareBy && !warp && !tap) dur = s.len * share / g.rate;
          if (warp) {
            // (a step its clock never reaches, run down: none; a note whose clock stops beneath it rings 8 s at most)
            if (!std::isfinite(at)) continue;
            const double end = time(written + share * s.len);
            dur = std::isfinite(end) ? end - at : 8;
          }
          if (tap && tap->bent) {
            at = bentTime(*tap, written);
            dur = bentTime(*tap, share == 1 ? written + s.len : written + share * s.len) - at;
          } else if (tap) {
            const double grid = swing::divisionOf(written, s.len);
            at = time(swungStep(*tap, written, grid));
            dur = time(swungStep(*tap, share == 1 ? written + s.len : written + share * s.len, grid)) - at;
          }
          if (at < lo - TIME_SLACK || at >= hi - TIME_SLACK) continue;
          if (std::isfinite(g.until)) dur = std::min(std::isfinite(dur) ? dur : s.len / g.rate * shareOwn, g.until - at);
          if (const Step* d = thrown(*t.line, s, k, s.at, c.chosen, [&] { return begins(written, s.len); }, &room)) note(t, *d, at, g.rate, out, dur, tap ? time(written) : NAN);
          }
        }
    }
  }

  // What a cell sounds at time t, NaN in a rest: an amount read where a step begins (realize.ts amountAt), at 0 or above.
  // False where it can't be read.
  bool amountAt(const std::string& name, double t, double* v) const {
    const Cell* c = find(name);
    if (!c) return false;
    std::vector<Pt> pts;
    // (one that moves between its steps, or that sums others, as a note reads it from there on)
    if (factorSeries(*c, "", t, isMix(*c) || c->map == "lin" ? t + 1 : t, &pts, CAPPED | UNSET) && !pts.empty()) return *v = pts[0].v, true;
    const Step* st;
    if (!stepsAt(*c, t, &st)) return false;
    if (!st) return *v = NAN, true;
    if (!valueAt(*c, t, v)) return false;
    return *v = std::max(0.0, *v), true;
  }
  bool sounding(const std::string& name, double t, double* v) const { return amountAt(name, t, v) && !std::isnan(*v); }
  // What a cell's draws are keyed on (drawkey.ts drawSeedOf): its seed=, else what it plays; null where that holds a form its
  // key isn't read from. A cell read turned draws as the cell it is.
  const std::string* drawSeed(const Cell& line) const {
    const Cell* c = &line;
    while (const Cell* base = turnedOf(*c)) c = base;
    auto it = drawKeys_.find(c->name);
    if (it == drawKeys_.end()) {
      std::string key;
      if (c->hasSeed) key = "0|" + drawkey::base36(static_cast<uint64_t>(c->seed));
      else {
        // (a curve laid between two styles is no cell of the piece: laidWithin)
        std::map<std::string, const Cell*> with;
        if (!cells_.count(c->name)) with = cells_, with[c->name] = c;
        drawkey::Keys keys(with.empty() ? cells_ : with, [this](const Cell& x, drawkey::Keys::Of of, std::string* rows, double* length) { return keyRows(x, of, rows, length); });
        if (keys.key(c->name, &key)) key = "0|" + key;
        else key.clear();
      }
      it = drawKeys_.emplace(c->name, key).first;
    }
    return it->second.empty() ? nullptr : &it->second;
  }
  const Cell* turnedOf(const Cell& c) const {
    auto it = turned_.find(c.name);
    return it == turned_.end() ? nullptr : find(it->second);
  }
  // A cell's steps as its draw key reads them (drawkey.ts drawKeyOf): flattened, by where they start and what they hold,
  // each with its chance, its choices and its laps, a cell one is read from as that cell's own key, `of`.
  bool keyRows(const Cell& c, const drawkey::Keys::Of& of, std::string* rows, double* length) const {
    using drawkey::jsNumber;
    using drawkey::nine;
    Line l;
    std::vector<const Atom*> atoms;
    for (const Atom& a : c.braid) atoms.push_back(&a);
    const Cell* table = tableOf(c, nullptr);
    if (c.blank || c.scan || c.hasShift || !flattenAtoms(atoms, l, 1, 0, 0, 0, table)) return false;
    std::vector<std::pair<double, const Step*>> steps;
    for (const Step& x : l.steps) {
      if (x.rest) continue;
      double v = x.value;
      if (x.sum) v = 0;
      else if (x.voice) {
        auto k = kit_.find(x.voice->name);
        if (k == kit_.end()) return false;
        v = k->second;
      } else if (x.pitched) {
        // (a note by name, on the semitones its tables stand on; on a grid of other steps, not read yet)
        for (const Cell* t = x.table; t; t = t->hasOver ? find(t->over.name) : nullptr)
          if (t->map == "ratios") return false;
      }
      steps.emplace_back(v, &x);
    }
    std::stable_sort(steps.begin(), steps.end(), [](const auto& a, const auto& b) { return a.second->at != b.second->at ? a.second->at < b.second->at : a.first < b.first; });
    const auto chosen = [&](const std::vector<Chosen>& xs) {
      std::string o = "[";
      for (const Chosen& x : xs) o += (o.size() > 1 ? ",[" : "[") + jsNumber(nine(x.at)) + "," + std::to_string(x.of) + "," + std::to_string(x.is) + "," + std::to_string(x.lap) + "]";
      return o + "]";
    };
    *rows = "[";
    *length = l.length;
    for (const auto& [v, step] : steps) {
      const Step& x = *step;
      std::string o = rows->size() > 1 ? ",[" : "[";
      o += jsNumber(nine(x.at)) + "," + jsNumber(nine(x.len)) + "," + jsNumber(nine(v + x.alter + x.transpose)) + "," + (x.chance < 0 ? "null" : jsNumber(x.chance)) + ",";
      if (x.options.empty()) o += "null";
      else {
        std::string os;
        for (const auto& [a, b] : x.options) os += (os.empty() ? "" : ",") + jsNumber(a + b);
        o += "[" + os + "]";
      }
      o += x.of > 1 ? ",[" + std::to_string(x.of) + "," + std::to_string(x.is) + "]" : ",null";
      o += "," + (x.chosen.empty() ? "null" : chosen(x.chosen));
      std::string k;
      if (!x.moving.empty()) {
        std::string ms;
        for (const MovingChance& m : x.moving) {
          std::string from;
          for (const std::string* f : m.from) {
            if (!f) continue;
            if (!of(*f, &k)) return false;
            from += (from.empty() ? "" : ",") + drawkey::jsString(k);
          }
          ms += (ms.empty() ? "[[" : ",[[") + from + "]," + jsNumber(m.otherwise) + "]";
        }
        o += ",[" + ms + "]";
      }
      if (!x.ratchets.empty()) {
        std::string rs;
        for (const Ratchet& r : x.ratchets) {
          if (!of(*r.cell, &k)) return false;
          rs += (rs.empty() ? "[" : ",[") + drawkey::jsString(k) + "," + jsNumber(nine(r.offset)) + "," + jsNumber(nine(r.share));
          if (r.of > 1 || !r.picks.empty()) rs += "," + std::to_string(r.of) + "," + std::to_string(r.is) + "," + chosen(r.picks);
          if (!r.laps.empty()) {
            std::string ls;
            for (const auto& [mul, add, div] : r.laps) ls += (ls.empty() ? "[" : ",[") + std::to_string(mul) + "," + std::to_string(add) + "," + std::to_string(div) + "]";
            rs += ",[" + ls + "]";
          }
          rs += "]";
        }
        o += ",[" + rs + "]";
      }
      *rows += o + "]";
    }
    *rows += "]";
    return true;
  }

  // A step's note, or where a chord is held in its pitch sum, a note an entry of each chord held (realize.ts voicings:
  // every entry of the first crossed with every entry of the next).
  // A line on a voice that glides (realize.ts emit, glide): a run of single notes, each starting as the one before
  // ends, is one note, its envelope once, each later note a slide there over the glide's time; a run starts again every
  // RUN notes along the line, and is laid whole from the window its first note falls in. A note tied to the one before
  // lays nothing of its own.
  void glided(const Track& t, const Line& l, const Clock& ck, double glide, double from, double to, std::vector<Note>& out) const {
    static constexpr long RUN = 256;
    const SwungTap* tap = swungTap(*t.line);
    if (ck.size() != 1 || t.selects.size() || (tap && !tap->bent) || (t.line->hasLegato && t.line->legato < 1) || shares_.count(t.line->name))
      return void(unlaid("&" + t.voice->name + ": a glide on a line switched, swung or played short is not laid yet"));
    const Seg& g = ck[0];
    std::vector<const Step*> ev;
    for (const Step& x : l.steps) {
      if (x.of > 1 || draws(x) || !x.ratchets.empty()) return void(unlaid("&" + t.voice->name + ": a glide on a line of laps or draws is not laid yet"));
      if (!x.rest) ev.push_back(&x);
    }
    const long n = static_cast<long>(ev.size());
    if (!n) return;
    const bool rooted = g.base > 0 && g.t0 == 0 && g.s0 == 0;
    auto time = [&](double x) { return rooted ? x / g.rel * g.unit / g.base : g.t0 + (x - g.s0) / g.rate; };
    auto place = [&](long lap, long i, double* at, double* dur) {
      const double written = static_cast<double>(lap) * l.length + ev[static_cast<size_t>(i)]->at, len = ev[static_cast<size_t>(i)]->len;
      if (tap) {
        *at = bentTime(*tap, written);
        *dur = bentTime(*tap, written + len) - *at;
      } else *at = time(written), *dur = NAN;
    };
    auto single = [&](long i) {
      return (i == 0 || std::fabs(ev[static_cast<size_t>(i - 1)]->at - ev[static_cast<size_t>(i)]->at) > TIME_SLACK) &&
             (i == n - 1 || std::fabs(ev[static_cast<size_t>(i + 1)]->at - ev[static_cast<size_t>(i)]->at) > TIME_SLACK);
    };
    auto tied = [&](long i, long lap) {
      if (!single(i) || (((lap * n + i) % RUN) + RUN) % RUN == 0) return false;
      const long k = i > 0 ? i - 1 : n - 1, kl = i > 0 ? lap : lap - 1;
      if (kl < 0 || !single(k)) return false;
      const double end = static_cast<double>(kl) * l.length + ev[static_cast<size_t>(k)]->at + ev[static_cast<size_t>(k)]->len;
      return std::fabs(end - (static_cast<double>(lap) * l.length + ev[static_cast<size_t>(i)]->at)) < TIME_SLACK;
    };
    auto alone = [&](long lap, long i, std::vector<Note>* got) {
      double at, dur;
      place(lap, i, &at, &dur);
      note(t, *ev[static_cast<size_t>(i)], at, g.rate, *got, dur);
    };
    const double lo = std::max(from, g.t0), hi = std::min(to, g.t1);
    if (hi <= lo) return;
    const double sLo = g.s0 + (lo - g.t0) * g.rate, sEnd = g.s0 + (hi - g.t0) * g.rate;
    for (long lap = std::max(0L, static_cast<long>(std::floor(sLo / l.length)) - 1); lap * l.length < sEnd + l.length; lap++)
      for (long i = 0; i < n; i++) {
        double at, dur;
        place(lap, i, &at, &dur);
        if (static_cast<double>(lap) * l.length + ev[static_cast<size_t>(i)]->at < g.s0 - TIME_SLACK || at < lo - TIME_SLACK || at >= hi - TIME_SLACK) continue;
        if (tied(i, lap)) continue;
        std::vector<Note> got;
        alone(lap, i, &got);
        if (got.size() != 1 || !single(i)) {
          out.insert(out.end(), got.begin(), got.end());
          continue;
        }
        Note run = got[0];
        std::vector<Note::RunNote> notes{{run.at, run.dur, run.freq, run.bends}};
        long j = i, jl = lap;
        for (long guard = 0; guard < RUN; guard++) {
          if (j < n - 1) j++;
          else j = 0, jl++;
          if (!tied(j, jl)) break;
          std::vector<Note> nx;
          alone(jl, j, &nx);
          if (nx.size() != 1) break;
          const Note& next = nx[0];
          const double cents = 1200 * std::log2(next.freq / run.freq);
          const double was = run.bends.empty() ? 0 : run.bends.back().cents, slide = std::min(glide, next.dur);
          run.dur = next.at + next.dur - run.at;
          run.bends.push_back({next.at, was, false});
          run.bends.push_back({next.at + slide, cents, true});
          for (Note::Bend b : next.bends) {
            b.at = std::max(b.at, next.at + slide);
            b.cents += cents;
            run.bends.push_back(b);
          }
          run.levels.push_back({next.at, next.level, false});
          for (const Note::Level& x : next.levels)
            if (x.at >= next.at) run.levels.push_back(x);
          notes.push_back({next.at, next.dur, next.freq, next.bends});
        }
        if (notes.size() > 1) run.glide = glide, run.run = notes;
        out.push_back(run);
      }
  }

  // (`written`: where it is written, where a swing plays it elsewhere)
  void note(const Track& t, const Step& s, double at, double rate, std::vector<Note>& out, double dur = NAN, double written = NAN) const {
    written_ = std::isnan(written) ? at : written;
    std::vector<std::vector<int>> picks{{}};
    bool chords = false;
    if (!s.voice)
      for (const Mod& m : t.mods) chords = chords || chordSizeAt(m, at) > 1;
    if (chords) {
      for (const Mod& m : t.mods) {
        const int k = chordSizeAt(m, at);
        std::vector<std::vector<int>> more;
        for (const auto& pk : picks)
          for (int i = 0; i < k; i++) {
            more.push_back(pk);
            more.back().push_back(i);
          }
        picks.swap(more);
      }
    }
    for (const auto& pk : picks) noteOf(t, s, at, rate, chords ? &pk : nullptr, out, dur);
  }
  void noteOf(const Track& t, const Step& s, double at, double rate, const std::vector<int>* picks, std::vector<Note>& out, double dur = NAN) const {
    {
      {
        Note n;
        n.at = at;
        // (its line's legato=, #94: its written length's share; realize.ts shareAt)
        n.dur = s.len / rate * (t.line && t.line->hasLegato ? t.line->legato : 1);
        if (std::isfinite(dur)) n.dur = dur;  // (its end placed through a swing: laidNotes)
        // (a line stepped by the keys held: its notes last, and tie where a load's piece sounds them too)
        if (t.line && heldClock(*t.line)) n.lasting = true, n.ties = t.kit.empty() && !t.gate;
        const Cell* voice = s.voice ? s.voice : t.voice;
        // (a line over a table of voices, `&g &lo &mid &hi`: its numbers pick them, each its entry's)
        const Cell* picked = !voice && t.line && t.line->hasOver ? voiceOf(*t.line, s.value + s.alter, s.pitched) : nullptr;
        if (picked) voice = picked;
        if (!voice) return;
        // (a oneshot voice: a hit as long as its envelope's attack and decay, whatever its step: realize.ts)
        const Cell* envCell = t.env ? t.env : voice->hasEnv ? find(voice->env.name) : nullptr;
        if (voice->oneshot && envCell)
          if (const Cell* e = envCell; e && e->map == "adsr" && e->braid.size() == 4) {
            double v[4];
            if (!envAt(*e, at, v)) return;
            n.dur = v[0] + v[1];
          }
        n.voice = voice->name;
        if (t.ring) n.ring = t.ring->name, n.ratio = baseFreq(*t.ring) / baseFreq(*voice);
        n.hasValue = true;
        if ((picked || t.ampLed || s.voice) && !t.gate && varispeedOf(*t.line))
          return void(unlaid("&" + t.line->name + ": varispeed= under a hit or a picked voice is not laid yet"));
        if (picked) {
          if (voice->hasPitch) return void(unlaid("&" + voice->name + ": pitch= on a voice picked is not laid yet"));
          n.value = s.value + s.alter;
          n.freq = baseFreq(*voice);
        } else if (s.voice) {
          if (voice->hasPitch) return void(unlaid("&" + voice->name + ": pitch= on a hit is not laid yet"));
          n.value = t.kit.count(s.voice->name) ? t.kit.at(s.voice->name) : 0;
          n.freq = baseFreq(*voice);
        } else {
          double semis = 0;  // (led by a volume: at the voice's own pitch, moved by what is held in its sum)
          std::string why;
          if (!t.ampLed && !semitones(*t.line, s, at, &semis, &why)) return void(why.empty() || unlaid(why));
          n.value = s.value + s.alter;  // (realize.ts: a note's value with its alteration, 6# as 7)
          // (a pitch sum: its numbers, and its held terms where the note starts; where they move under it, bends)
          // (summed as realize.ts sums them: the line's pitch and the numbers, then the held terms from 0)
          semis += t.offset;
          if (t.lock) {
            if (!t.mods.empty() || t.offset != 0) return void(unlaid("&" + t.lock->name + ": a pitch sum through a scale lock is not read yet"));
            if (!snapTo(*t.lock, semis, at, &semis, &why)) return void(unlaid(why));
          }
          // (the voice's own pitch stream, `pitch=&vibrato`, a ramp: a term of the sum, outputs.ts; another is refused)
          std::vector<Mod> mods = t.mods;
          if (voice->hasPitch) {
            const Cell* pc = find(voice->pitch.name);
            // (or a line held under it, `pitch=&q` with `&q 0`: a held term, as a pitch sum's)
            const bool held = pc && pc->map.empty() && !pc->blank && !isVoice(*pc) && !isMix(*pc);
            if (!pc || !(pc->map == "lin" || held) || voice->pitch.moved())
              return void(unlaid("&" + voice->name + ": pitch= a ramp or a line is laid; &" + voice->pitch.name + " is not yet"));
            mods.push_back({pc, 1});
          }
          // (each over the note, and their sum at each change of any: at its start the note's pitch, later its bends)
          if (!mods.empty()) {
            std::vector<std::vector<Pt>> held(mods.size());
            for (size_t k = 0; k < mods.size(); k++)
              if (!heldSeries(mods[k], at, at + n.dur, picks && k < picks->size() ? (*picks)[k] : -1, &held[k])) return;
            const std::vector<Pt> sum = joined(held, [](const std::vector<double>& v) { return std::accumulate(v.begin(), v.end(), 0.0); }, at);
            const double start = sum[0].v;
            if (!std::isfinite(start)) return;
            for (size_t k = 1; k < sum.size(); k++) n.bends.push_back({sum[k].at, 100 * (sum[k].v - start), sum[k].ramp});
            semis += start;
          }
          // varispeed: on a physical clock that asks for it, pitch follows its speed, as tape does (realize.ts made)
          if (const double vs = t.gate ? 0 : varispeedOf(*t.line)) {
            const Motion* w = warpOf(*t.line);
            auto sp = [&](double x) { return std::max(1e-3, w->speed(x)); };
            const double s0 = sp(at);
            if (s0 < 0.05) return;  // (tape at a standstill: nothing sounds)
            semis += 12 * vs * std::log2(s0);
            if (n.bends.empty())
              for (double x = at + 0.04, k = 0; x < at + n.dur && k < 400; x += 0.04, k++) {
                const double cents = 1200 * vs * std::log2(sp(x) / s0);
                if (std::fabs(cents) > 1) n.bends.push_back({x, cents, true});
              }
          }
          n.freq = baseFreq(*voice) * std::pow(2.0, semis / 12);
        }
        double level = s.level * (t.ampLed ? std::max(0.0, s.value + s.alter) : 1);
        // (its level lines over the note: where one steps under it, its level there, the product at each time any of
        // them moves, realize.ts: each set where it falls, or ramped to)
        std::vector<std::vector<Pt>> under;
        double still = level;  // (those that don't move under it)
        for (const Cell* lc : t.levels) {
          double v;
          std::vector<Pt> moves;
          if (factorSeries(*lc, "", at, at + n.dur, &moves, LEVEL | toned(s)) && !moves.empty()) {
            v = moves[0].v;
            level *= v;
            if (moves.size() > 1) under.push_back(std::move(moves));
            else still *= v;
            continue;
          }
          if (toned(s) && chordOfLevels(*lc)) return void(unlaid("&" + lc->name + ": a chord of levels read this way is not read yet"));
          // (never held still unsaid: one whose moves aren't read here, a line a swing moves or a cell of sums among its own,
          // is looked at through the note, and refuses the piece where it moves)
          if (!levelAt(*lc, at, &v)) return void(unlaid("&" + lc->name + " as a level is not read yet"));
          for (int k = 1; k <= LOOKS; k++) {
            double x;
            if (!levelAt(*lc, at + n.dur * k / LOOKS - 1e-6, &x) || std::fabs(x - v) > 1e-9)
              return void(unlaid("&" + lc->name + ": a level that moves this way is not read yet"));
          }
          level *= v;
          still *= v;
        }
        if (!under.empty())
          for (const Pt& x : joined(under, [&](const std::vector<double>& v) { return std::accumulate(v.begin(), v.end(), still, std::multiplies<double>()); }, at))
            if (x.at > at + SERIES_EPS) n.levels.push_back({x.at, x.v, x.ramp});
        bool heard = level != 0;
        for (const Note::Level& x : n.levels) heard = heard || x.level != 0;
        if (!heard) return;
        n.level = level;
        // (times its voice's own gain=)
        const Value* vg = voice->param("gain");
        n.gains[0] = n.gains[1] = t.gain * (vg && vg->isNumber ? vg->number : 1);
        if (t.sided) n.gains[0] = t.sides[0] * (vg && vg->isNumber ? vg->number : 1), n.gains[1] = t.sides[1] * (vg && vg->isNumber ? vg->number : 1);
        // (its pan=, as its balance: full on the near side, the far side down to 0; realize.ts memberPan)
        if (const Value* pan = voice->param("pan"); pan && pan->isNumber) {
          const double p = std::min(1.0, std::max(0.0, pan->number));
          n.gains[0] *= std::min(1.0, 2 * (1 - p));
          n.gains[1] *= std::min(1.0, 2 * p);
        }
        // (its line's own pan=, #739: where it stands at the note's start, its place, realize.ts placeAt)
        if (t.line && t.line != voice)
          if (const Cell* line = t.line; line->param("pan") || line->paramCell("pan")) {
            double p;
            if (!placeOf(*line, n.at, n.dur, &p)) return void(unlaid("&" + line->name + ": pan= moved this way is not read yet"));
            p = std::min(1.0, std::max(0.0, p));
            n.gains[0] *= std::min(1.0, 2 * (1 - p));
            n.gains[1] *= std::min(1.0, 2 * p);
          }
        n.instrument = t.instrument;
        n.midi = t.midi;
        if ((s.voice || picked) && !n.midi.empty()) {
          auto d = drums_.find(voice->name);
          if (d == drums_.end()) n.midi.clear();  // (a member past 127 has no note, and isn't sent)
          else n.drum = d->second;
        }
        if (envCell)
          if (const Cell* e = envCell; e && e->map == "adsr" && e->braid.size() == 4) {
            double v[4];
            if (!envAt(*e, at, v)) return;
            n.hasEnv = true;
            n.env = {v[0], v[1], v[2], v[3]};
          }
        // (what it takes from the instruments it plays through, and those instruments' own moving parameters)
        const Cell* own = voice;
        if (!t.path.empty()) {
          if (!throughOf(t, *voice, &own, n)) return;
        }
        for (const auto& [key, pc] : own->paramCells) {
          if (key == "pan") {
            // (a moving pan=: where it stands at the note's start, read there and held, as its balance, realize.ts
            // movingPan)
            double x = 1;
            for (const Ref& r : pc.factors) {
              const Cell* f = find(r.name);
              std::vector<Pt> pts;
              if (!f || f->map == "adsr" || r.moved() || !factorSeries(*f, r.slot, n.at, n.at + std::max(n.dur, 1e-6), &pts, CAPPED | UNSET | (pc.hasRange ? SHARE : 0)) || pts.empty()) {
                unlaid("&" + voice->name + ": pan= moved by &" + r.name + " is not read yet");
                return;
              }
              x *= valueThen(pts, n.at);
            }
            // (a rest in such a line sets nothing: its note in the middle, decision 143)
            if (std::isnan(x)) continue;
            const double p = std::min(1.0, std::max(0.0, pc.hasRange ? pc.lo + (pc.hi - pc.lo) * x : x));
            n.gains[0] *= std::min(1.0, 2 * (1 - p));
            n.gains[1] *= std::min(1.0, 2 * p);
            continue;
          }
          if (isControl(key)) {
            // (a controller a line moves, `cc74=&cutoff`: its share where the note starts, sent with it; a rest there
            // sends nothing, the lock off, #1252)
            double x;
            const int got = controlAt(pc, n.at, &x);
            if (got < 0) {
              unlaid("&" + voice->name + ": " + key + "= moved this way is not read yet");
              return;
            }
            if (got > 0) n.controls.push_back({std::atoi(key.c_str() + 2), x});
            continue;
          }
          if (!sentParam(key) && !moved(key, pc, n)) {
            // (never dropped unsaid: a note whose parameter can't be read refuses the piece)
            unlaid("&" + voice->name + ": " + key + "= moved this way is not read yet");
            return;
          }
        }
        // (a controller set to a number: sent with its first note, and where another value was sent since)
        for (const auto& [key, v] : own->params)
          if (isControl(key) && v.isNumber && !own->paramCell(key)) n.controls.push_back({std::atoi(key.c_str() + 2), v.number});
        out.push_back(n);
      }
    }
  }

  static bool isControl(const std::string& k) { return sentParam(k) && k != "program" && k != "bank"; }
  // A controller's line at a time (midicontrols.ts): its factors' product there over its range; 0 where a line it reads
  // rests there (nothing sent), -1 where it can't be read
  int controlAt(const ParamCell& pc, double at, double* out) const {
    double x = 1;
    for (const Ref& r : pc.factors) {
      const Cell* f = find(r.name);
      std::vector<Pt> pts;
      if (!f || f->map == "adsr" || r.moved()) return -1;
      if (!f->braid.empty() && std::all_of(f->braid.begin(), f->braid.end(), [](const Atom& a) { return a.kind == Atom::Rest; })) return 0;
      if (!factorSeries(*f, r.slot, at, at + 1e-6, &pts, CAPPED | UNSET | (pc.hasRange ? SHARE : 0)) || pts.empty()) return -1;
      x *= valueThen(pts, at);
    }
    if (std::isnan(x)) return 0;
    *out = std::min(1.0, std::max(0.0, pc.hasRange ? pc.lo + (pc.hi - pc.lo) * x : x));
    return 1;
  }

  // A line's pan= at a note's start: a number, or the product of its factors there over its range; the middle where one
  // rests (it sets nothing, decision 143).
  bool placeOf(const Cell& line, double at, double dur, double* out) const {
    if (const Value* v = line.param("pan"); v && v->isNumber && !line.paramCell("pan")) return *out = v->number, true;
    const ParamCell* pc = line.paramCell("pan");
    if (!pc) return false;
    double x = 1;
    for (const Ref& r : pc->factors) {
      const Cell* f = find(r.name);
      std::vector<Pt> pts;
      if (!f || f->map == "adsr" || r.moved() || !factorSeries(*f, r.slot, at, at + std::max(dur, 1e-6), &pts, CAPPED | UNSET | (pc->hasRange ? SHARE : 0)) || pts.empty()) return false;
      x *= valueThen(pts, at);
    }
    *out = std::isnan(x) ? .5 : pc->hasRange ? pc->lo + (pc->hi - pc->lo) * x : x;
    return true;
  }

  // A note's instruments with sound parameters of their own (realize.ts stagesOf), the innermost first, each with its
  // moving parameters; `own` set to its voice with what it takes from them (instruments.h). False, the note unlaid,
  // where one can't be played as its voice's own: a parameter a stage of the sum alone plays (pan=, grit), a voice that
  // sets one itself, or plays it some other way too.
  bool throughOf(const Track& t, const Cell& voice, const Cell** own, Note& n) const {
    auto at = taken_.find(&voice);
    if (at == taken_.end()) at = taken_.emplace(&voice, all_ ? instruments::inherited(*all_, voice) : std::vector<std::pair<std::string, const Cell*>>{}).first;
    const auto& taken = at->second;
    for (auto it = t.path.rbegin(); it != t.path.rend(); ++it) {
      const Cell& m = **it;
      std::vector<std::string> keys;
      for (const auto& [k, v] : m.params) keys.push_back(k);
      for (const auto& [k, pc] : m.paramCells) keys.push_back(k);
      bool sound = false;
      for (const std::string& k : keys) {
        if (!instruments::voiceParam(k)) continue;
        sound = true;
        if (!instruments::linear(k)) return unlaid("&" + m.name + ": an instrument's " + k + "= is not laid yet");
        bool mine = false;
        for (const auto& [x, from] : taken) mine = mine || (x == k && from == &m);
        if (!mine) return unlaid("&" + voice.name + ": an instrument's " + k + "= its voice sets too, or plays without, is not laid yet");
      }
      if (!sound) continue;
      Note::Through x;
      x.instrument = m.name;
      for (const char* k : {"lp", "hp", "bp"})
        if (m.param(std::string(k) + "key")) {
          std::vector<double> places;
          instruments::placesIn(*all_, m, voice.name, 0, &places);
          for (double p : places)
            if (p != places[0]) return unlaid("&" + voice.name + ": in &" + m.name + " at two places, under " + k + "key=, is not laid yet");
        }
      Note tmp;
      tmp.at = n.at;
      tmp.dur = n.dur;
      for (const auto& [k, pc] : m.paramCells)
        if (!moved(k, pc, tmp)) return unlaid("&" + m.name + ": " + k + "= moved this way is not read yet");
      x.params = std::move(tmp.params);
      x.moves = std::move(tmp.moves);
      n.through.push_back(std::move(x));
    }
    if (!taken.empty()) {
      auto p = played_.find(voice.name);
      if (p == played_.end()) p = played_.emplace(voice.name, instruments::asPlayed(*all_, voice)).first;
      *own = &p->second;
    }
    return true;
  }

  // An envelope's four times and level at a note's start: as written, or moved by cells (`attack=0..4 * &r`: the range
  // across the factors' product, read where the note begins, decision 143). False, and the note unlaid, where a
  // factor can't be read.
  bool envAt(const Cell& e, double at, double v[4]) const {
    static const char* const KEYS[4] = {"attack", "decay", "sustain", "release"};
    for (int k = 0; k < 4; k++) v[k] = e.braid[static_cast<size_t>(k)].value;
    for (const auto& [key, pc] : e.paramCells) {
      int k = 0;
      while (k < 4 && key != KEYS[k]) k++;
      if (k == 4) return unlaid("&" + e.name + ": " + key + "= moved on an envelope is not read yet");
      double x = 1;
      for (const Ref& r : pc.factors) {
        const Cell* f = styled(find(r.name));
        double y;
        const Cell* w = find(r.name);
        if (w && (w->hasStyleRange || (f && f->map == "style")) && !r.moved()) {
          // (a style's axis where the note begins: as written, moved round it, or between two styles)
          std::vector<Pt> pts;
          if (!factorSeries(*w, r.slot, at, at + 1e-6, &pts) || pts.empty()) return unlaid("&" + r.name + "[" + r.slot + "]: an axis of a style not read here yet");
          y = valueThen(pts, at);
        } else if (std::vector<Pt> pts; f && !r.moved() && r.slot.empty() && factorSeries(*f, "", at, at + 1e-6, &pts, CAPPED | (pc.hasRange ? SHARE : 0)) && !pts.empty()) y = valueThen(pts, at);
        else if (!f || r.moved() || !r.slot.empty() || !levelAt(*f, at, &y)) return unlaid("&" + e.name + ": " + key + "= moved by &" + r.name + " is not read yet");
        x *= y;
      }
      v[k] = std::max(0.0, pc.hasRange ? pc.lo + (pc.hi - pc.lo) * x : x);
      if (k == 2) v[k] = std::min(1.0, v[k]);
    }
    return true;
  }
  // A cell of style= read as the style it names (styles.ts: its slots that style's values, held); else itself.
  const Cell* styled(const Cell* c) const {
    if (c && c->hasStyle)
      if (const Cell* s = find(c->style.name); s && s->map == "style") return s;
    return c;
  }
  // A style's value on an axis (style.ts AXES), as written.
  static bool axisOf(const Cell& s, const std::string& slot, double* v) {
    static const char* AXES[4] = {"sync", "harm", "bite", "mood"};
    for (int i = 0; i < 4; i++)
      if (slot == AXES[i] && static_cast<int>(s.braid.size()) > i && s.braid[i].kind == Atom::Note) return *v = s.braid[i].value, true;
    return false;
  }
  // A line that moves an axis of a style, its every number read as a share, held to 0…1, and laid from `a` to `b` (styles.ts
  // between, laid): a cell of its own on the line's clock, so its chances are drawn on what it then holds; a cell
  // spliced in it is laid so too. Null where a step is a mix, or a cell picked, turned or moved.
  const Cell* laidWithin(const Cell& k, double a, double b, int depth = 0) const {
    const std::string name = k.name + "[" + drawkey::jsNumber(a) + ".." + drawkey::jsNumber(b) + "]";
    if (auto it = derived_.find(name); it != derived_.end()) return it->second.get();
    if (k.blank || k.scan || depth > 8) return nullptr;
    auto d = std::make_unique<Cell>(k);
    d->name = name;
    for (Atom& x : d->braid)
      if (!within(x, a, b, depth)) return nullptr;
    return derived_.emplace(name, std::move(d)).first->second.get();
  }
  bool within(Atom& x, double a, double b, int depth) const {
    if (x.kind == Atom::Mix) return false;
    if (x.kind == Atom::Cellref) {
      const Cell* c = x.moved() || !x.ref.slot.empty() || !x.ref.digit.empty() ? nullptr : find(x.ref.name);
      const Cell* laid = c && !isMix(*c) ? laidWithin(*c, a, b, depth + 1) : nullptr;
      if (laid) x.ref.name = laid->name;
      return laid;
    }
    const auto laid = [&](double v) { return a + (b - a) * std::min(1.0, std::max(0.0, v)); };
    if (x.kind == Atom::Note) x.value = laid(x.value);
    for (double& n : x.notes) n = laid(n);
    for (auto& layer : x.layers)
      for (Atom& y : layer)
        if (!within(y, a, b, depth)) return false;
    return true;
  }
  bool unlaid(const std::string& why) const {
    if (unlaid_.empty()) unlaid_ = why;
    return false;
  }

  // Does a level line hold a chord, whose every note is its own note's?
  bool chordOfLevels(const Cell& c) const {
    if (isMix(c)) return true;
    const Line* l = lineOf(c, true);
    return !l || std::any_of(l->steps.begin(), l->steps.end(), [](const Step& x) { return x.tones > 1; });
  }

  // ---- a voice's parameter moved by lines under a note (series.ts paramTracks, levelSeries, rampedSeries)

  struct Pt {
    double at, v;
    bool ramp;
  };
  static constexpr double SERIES_EPS = 1e-9;  // (clocking.ts EPS)
  static constexpr int LOOKS = 16;  // how often a level whose series isn't read is looked at under a note

  // series.ts valueThen
  static double valueThen(const std::vector<Pt>& s, double time) {
    size_t i = 0;
    for (size_t k = 0; k < s.size(); k++)
      if (s[k].at <= time + SERIES_EPS) i = k;
    if (i + 1 >= s.size() || !s[i + 1].ramp || std::fabs(s[i].at - time) < SERIES_EPS) return s[i].v;
    return s[i].v + (s[i + 1].v - s[i].v) * (time - s[i].at) / std::max(SERIES_EPS, s[i + 1].at - s[i].at);
  }

  static bool same(double a, double b) { return a == b || (std::isnan(a) && std::isnan(b)); }

  // How a series is read: as a range's share, a sum held to 0…1; signed, its values below 0 kept (a pitch, a term of a
  // sum), else held at 0; unset, a rest NaN, nothing set there (an attribute's, decision 143), else 0.
  // `TONE`: read for a note of a chord, the which-th (`toned`): of each chord of levels, `[1,.5,.3]`, its own, paired as
  // written, the last for the notes past it (series.ts levelFor, decision 156); else a chord of levels is its loudest.
  // `CAPPED`: read for a parameter, a line of its own turning no faster than CV_LAPS laps a second (realize.ts capped).
  // `LEVEL`: a note's level, its first value read where the note is written (`written_`), before any swing (cells#287).
  enum : int { SHARE = 1, SIGNED = 2, UNSET = 4, CAPPED = 8, LEVEL = 16, TONE = ~31 };
  static constexpr double CV_LAPS = 20;
  static int toned(const Step& s) { return s.tones > 1 ? (s.tone + 1) << 5 : 0; }
  static bool hears(const Step& level, int how) {
    const int tone = (how & TONE) >> 5;
    return !tone || level.tones < 2 || level.tone == std::min(tone - 1, level.tones - 1);
  }
  static double heldTo(double v, int how) {
    if (std::isnan(v)) return v;
    return how & SHARE ? std::min(1.0, std::max(0.0, v)) : how & SIGNED ? v : std::max(0.0, v);
  }

  // Several series over one span as one (series.ts joined): `combine` of their values at each moment any of them changes,
  // ramped where one ramps there; a step one takes while another is on its way stays a step, there up to it and from it on.
  template <typename Combine>
  static std::vector<Pt> joined(const std::vector<std::vector<Pt>>& parts, const Combine& combine, double from) {
    std::vector<Pt> out;
    if (parts.empty()) return out.push_back({from, combine(std::vector<double>()), false}), out;
    std::vector<double> times;
    for (const auto& s : parts)
      for (const Pt& x : s) times.push_back(x.at);
    std::sort(times.begin(), times.end());
    times.erase(std::unique(times.begin(), times.end()), times.end());
    std::vector<size_t> last(parts.size(), 0);
    std::vector<double> now(parts.size()), before(parts.size());
    for (double at : times) {
      bool ramp = false;
      for (size_t k = 0; k < parts.size(); k++) {
        const std::vector<Pt>& s = parts[k];
        size_t i = last[k];
        const Pt* to = nullptr;
        while (i + 1 < s.size() && s[i + 1].at <= at + SERIES_EPS) {
          i++;
          if (s[i].ramp && std::fabs(s[i].at - at) < SERIES_EPS) to = &s[i];
        }
        const bool next = i + 1 < s.size() && s[i + 1].ramp, under = next && std::fabs(s[i].at - at) >= SERIES_EPS;
        now[k] = under ? s[i].v + (s[i + 1].v - s[i].v) * (at - s[i].at) / std::max(SERIES_EPS, s[i + 1].at - s[i].at) : s[i].v;
        ramp = ramp || to || under;
        before[k] = to ? to->v : under ? now[k] : s[last[k]].v;
        last[k] = i;
      }
      const double value = combine(now);
      if (ramp && !out.empty()) {
        const double to = combine(before);
        out.push_back({at, to, true});
        if (same(to, value)) continue;
      }
      out.push_back({at, value, false});
    }
    return out;
  }

  // A sum of values, or levels multiplied, over [from, to) (series.ts levelSeries of a `sum`): each cell it reads its own
  // series, a sum among them read signed in turn, and the expression worked out at each change of any. False where one
  // isn't read.
  // (`how`: unset, NaN where none of its cells is set, series.ts levelSeries)
  bool valueSeries(const Expr& e, double from, double to, std::vector<Pt>* out, int how = 0, int depth = 0) const {
    std::vector<std::vector<Pt>> parts;
    if (depth > 8 || !valueParts(e, from, to, &parts, how & (TONE | LEVEL), depth)) return false;
    *out = joined(parts, [&](const std::vector<double>& v) {
      size_t k = 0;
      const Worked w = worked(e, v, &k);
      if (v.empty()) return w.v;
      if (w.lost || (!w.cell && (how & UNSET))) return how & UNSET ? static_cast<double>(NAN) : 0.0;
      return w.v;
    }, from);
    return true;
  }
  bool valueParts(const Expr& e, double from, double to, std::vector<std::vector<Pt>>* parts, int how, int depth) const {
    if (e.kind == Expr::Num) return true;
    if (e.kind != Expr::Cellref) return std::all_of(e.items.begin(), e.items.end(), [&](const Expr& x) { return valueParts(x, from, to, parts, how, depth); });
    if (e.ref.moved() || !e.ref.slot.empty() || e.hasLevel) return false;
    const Cell* c = find(e.ref);
    if (!c) return false;
    std::vector<Pt> pts;
    if (isMix(*c) ? c->braid[0].terms.size() != 1 || !valueSeries(c->braid[0].terms[0], from, to, &pts, how | UNSET, depth + 1) : !factorSeries(*c, "", from, to, &pts, how | SIGNED | UNSET)) return false;
    if (pts.empty()) return false;
    parts->push_back(std::move(pts));
    return true;
  }
  // An expression worked out: its value, whether a cell that is set is in it, and whether a cell that rests leaves it out
  // of the sum it is in (series.ts: a term of a cell not set adds nothing).
  struct Worked {
    double v = 0;
    bool cell = false, lost = false;
  };
  static Worked worked(const Expr& e, const std::vector<double>& v, size_t* k) {
    if (e.kind == Expr::Num) return {e.value, false, false};
    if (e.kind == Expr::Cellref) {
      const double x = v[(*k)++];
      return {x, !std::isnan(x), std::isnan(x)};
    }
    if (e.kind == Expr::Cmp) {
      const Worked a = worked(e.items[0], v, k), b = worked(e.items[1], v, k);
      return {holdsThen(a.lost ? 0 : a.v, e.op, b.lost ? 0 : b.v) ? 1.0 : 0.0, true, false};
    }
    const bool prod = e.kind == Expr::Prod;
    Worked acc{prod ? 1.0 : 0.0, false, !prod && !e.items.empty()};
    for (size_t i = 0; i < e.items.size(); i++) {
      const Worked x = worked(e.items[i], v, k);
      if (prod) acc.v *= x.v, acc.cell = acc.cell || x.cell, acc.lost = acc.lost || x.lost;
      else if (!x.lost) acc.v += (i < e.signs.size() ? e.signs[i] : 1) * x.v, acc.cell = acc.cell || x.cell, acc.lost = false;
    }
    return acc;
  }

  // What a cell of numbers and knobs alone holds (knobs.ts heldWith, decision 156): a cell of one number, or worked out from
  // such through references, sums and curves; `knob` where one is in it. False for anything else.
  bool heldWith(const Cell& c, bool isSigned, bool share, double* v, bool* knob, int depth = 0) const {
    if (depth > 16 || isVoice(c) || c.hasOver || c.hasStep || c.braid.size() != 1) return false;
    const Atom& a = c.braid[0];
    if (a.kind == Atom::Note && !a.pitched && !a.alter) *v = a.value, *knob = true;
    else if (a.kind == Atom::Cellref && a.ref.slot.empty() && !a.moved()) {
      const Cell* of = find(a.ref);
      if (!of || !heldWith(*of, true, false, v, knob, depth + 1)) return false;
    } else if (isMix(c) && a.terms.size() == 1) {
      if (!workedWith(a.terms[0], v, knob, depth)) return false;
      if (share && c.map.empty()) return *v = std::min(1.0, std::max(0.0, *v)), true;
    } else return false;
    if (c.map == "table") {
      std::vector<double> curve;
      if (!curveOf(c, &curve)) return false;
      *v = along(curve, *v);
    } else if (!c.map.empty() && c.map != "amp") return false;
    else if (!isSigned) *v = std::max(0.0, *v);
    return true;
  }
  bool workedWith(const Expr& e, double* v, bool* knob, int depth) const {
    if (e.kind == Expr::Num) return *v = e.value, true;
    if (e.kind == Expr::Cellref) {
      const Cell* c = e.ref.moved() || !e.ref.slot.empty() || e.hasLevel ? nullptr : find(e.ref);
      return c && heldWith(*c, true, false, v, knob, depth + 1);
    }
    std::vector<double> xs(e.items.size());
    for (size_t i = 0; i < xs.size(); i++)
      if (!workedWith(e.items[i], &xs[i], knob, depth)) return false;
    if (e.kind == Expr::Cmp) return *v = holdsThen(xs[0], e.op, xs[1]) ? 1 : 0, true;
    *v = e.kind == Expr::Prod ? 1 : 0;
    for (size_t i = 0; i < xs.size(); i++) {
      if (e.kind == Expr::Prod) *v *= xs[i];
      else *v += (i < e.signs.size() ? e.signs[i] : 1) * xs[i];
    }
    return true;
  }

  // A table read as a curve (`map=&curve` on a value, decision 156; knobs.ts curveOf, along): a share from 0 to 1 across its
  // entries, straight between two. False where the cell holds more than numbers.
  bool curveOf(const Cell& c, std::vector<double>* out) const {
    const Cell* t = find(c.curve.name);
    if (!t || t->blank || t->scan) return false;
    for (const Atom& a : t->braid) {
      if (a.kind != Atom::Note) return false;
      for (int k = 0; k < a.repeat; k++) out->push_back(a.value + a.alter);
    }
    return !out->empty();
  }
  static double along(const std::vector<double>& curve, double x) {
    const double at = std::min(1.0, std::max(0.0, x)) * static_cast<double>(curve.size() - 1);
    const size_t i = std::min(curve.size() - 1, static_cast<size_t>(at));
    return i + 1 == curve.size() || at == static_cast<double>(i) ? curve[i] : curve[i] + (curve[i + 1] - curve[i]) * (at - static_cast<double>(i));
  }
  // Values through a curve (series.ts throughCurve): a ramp turns where the curve does.
  static std::vector<Pt> throughCurve(const std::vector<Pt>& points, const std::vector<double>& curve, int how) {
    const auto held = [&](double x) { return std::isnan(x) ? x : how & SIGNED ? along(curve, x) : std::max(0.0, along(curve, x)); };
    const long end = static_cast<long>(curve.size()) - 1;
    std::vector<Pt> out;
    for (size_t i = 0; i < points.size(); i++) {
      const Pt& x = points[i];
      if (x.ramp && i && end > 0 && x.at > points[i - 1].at) {
        const Pt& was = points[i - 1];
        const double a = was.v * static_cast<double>(end), b = x.v * static_cast<double>(end);
        std::vector<Pt> turns;
        for (long k = static_cast<long>(std::ceil(std::max(0.0, std::min(a, b)))); k <= std::min(static_cast<double>(end), std::max(a, b)); k++)
          if (static_cast<double>(k) != a && static_cast<double>(k) != b)
            turns.push_back({was.at + ((x.at - was.at) * (static_cast<double>(k) - a)) / (b - a), held(static_cast<double>(k) / static_cast<double>(end)), true});
        if (a > b) std::reverse(turns.begin(), turns.end());
        out.insert(out.end(), turns.begin(), turns.end());
      }
      out.push_back({x.at, held(x.v), x.ramp});
    }
    return out;
  }

  // A parameter whose values below 0 are kept (attributes.ts signed): the equalizer's decibels, a threshold's, a gain.
  static bool isSigned(const std::string& k) { return k == "low" || k == "mid" || k == "high" || k == "compressor" || k == "gain"; }

  // A note's parameter `key` from its cells: an envelope (its peak the other factors where the note starts), or points
  // at each change of a factor inside the note. False where a factor isn't read yet (the note isn't laid: refused).
  bool moved(const std::string& key, const ParamCell& pc, Note& n) const {
    std::vector<std::vector<Pt>> series;
    const Cell* env = nullptr;
    for (const Ref& r : pc.factors) {
      const Cell* c = find(r.name);
      if (!c || r.moved()) return false;  // (a cell turned here, `lpf=&k[>>1]`, plays turned from v0.42.0: not read yet)
      if (c->map == "adsr" && r.slot.empty()) {
        if (c->braid.size() != 4) return false;
        env = c;
        continue;
      }
      series.emplace_back();
      if (!factorSeries(*c, r.slot, n.at, n.at + n.dur, &series.back(), CAPPED | UNSET | (pc.hasRange ? SHARE : 0) | (isSigned(key) ? SIGNED : 0))) return false;
      // (a rest sets nothing, the voice's own value there: not laid yet)
      if (std::any_of(series.back().begin(), series.back().end(), [](const Pt& x) { return !std::isfinite(x.v); })) return false;
    }
    auto scaled = [&](double x) { return pc.hasRange ? pc.lo + (pc.hi - pc.lo) * x : x; };
    // (a knob written 0 on a parameter a renderer turns: its notes carry their track with it at 1 beside, realize.ts zero)
    std::vector<bool> zero;
    bool anyZero = false;
    {
      static const char* const TURNED[] = {"lpf", "lpq", "hpf", "hpq", "bpf", "bpq", "low", "lowf", "mid", "midf", "midq", "high", "highf", "distort", "crush", "delay", "room"};
      bool turnable = false;
      for (const char* k : TURNED) turnable = turnable || key == k;
      for (const Ref& r : pc.factors) {
        const Cell* c = find(r.name);
        if (c && c->map == "adsr" && r.slot.empty()) continue;
        double at;
        bool knob = false;
        const bool z = turnable && c && heldWith(*c, isSigned(key), pc.hasRange, &at, &knob) && knob && at == 0;
        zero.push_back(z);
        anyZero = anyZero || z;
      }
    }
    auto productOf = [&](double time, bool ones) {
      double p = 1;
      for (size_t i = 0; i < series.size(); i++)
        if (!(ones && zero[i])) p *= valueThen(series[i], time);
      return p;
    };
    if (env) {
      double slots[4];
      if (!envAt(*env, n.at, slots)) return false;
      n.params.push_back({key, pc.lo, scaled(productOf(n.at, false)), {slots[0], slots[1], slots[2], slots[3]}, anyZero,
                          scaled(productOf(n.at, true))});
      return true;
    }
    PointParam m;
    m.key = key;
    auto track = [&](bool ones) {
      return joined(series, [&](const std::vector<double>& v) {
        double p = 1;
        for (size_t i = 0; i < v.size(); i++)
          if (!(ones && zero[i])) p *= v[i];
        return scaled(p);
      }, n.at);
    };
    for (const Pt& x : track(false)) {
      if (!std::isfinite(x.v)) return false;
      m.points.push_back({x.at, x.v, x.ramp});
    }
    if (anyZero)
      for (const Pt& x : track(true)) m.unit.push_back({x.at, x.v, x.ramp});
    n.moves.push_back(std::move(m));
    return true;
  }

  // A line's clock as its series read it (clocking.ts): the step it is at, counted from where its section started it, and
  // when it comes to one.
  struct Count {
    double period = 1;
    Seg g;
    // (on a bent meter, its steps where the bend places them: bentTime, and back; on a motor's, where it has turned to)
    const SwungTap* bent = nullptr;
    const SwungTap* lean = nullptr;  // (a line's own swing, its pairs leaned)
    const Motion* warp = nullptr;
    // (a loop on a rate counted as cells counts it, its laps a second times its steps a lap: the same rounding)
    double laps = 0;
    // (a clock driven from a steady root, as cells counts it: the root's steps, times the rate to it)
    bool rooted = false;
    double base = 0;  // (the step its laps count from: `opened`)
    double slowed = 1;  // (its steps a step of its clock: a line capped, CAPPED)
    double at(double k) const {
      k = (k + base) / slowed;
      if (bent) return bentTime(*bent, k);
      if (lean) k = swungStep(*lean, k, 0);
      const double ideal = laps > 0 ? k / period / laps : rooted ? k / g.rel * g.unit / g.base : g.t0 + (k - g.s0) / g.rate;
      return warp ? warp->real(ideal) : ideal;
    }
    // (where a leaned line is written then, its pairs straight)
    double writtenAt(double t) const {
      Count plain = *this;
      plain.lean = nullptr;
      return plain.stepAt(t);
    }
    double stepAt(double t) const {
      t = std::max(0.0, t);
      if (bent) return bentStepAt(*bent, t) * slowed - base;
      if (warp) t = warp->nominal(t);
      double s = laps > 0 ? t * laps * period : rooted ? t * g.base / g.unit * g.rel : g.s0 + (t - g.t0) * g.rate;
      if (lean) s = leanFrom(lean->lean, s / lean->rate) * lean->rate;
      return s * slowed - base;
    }
  };
  // A line whose ratchets cells count (`[1 .5]*&r`), laid over the laps [a, b) touches, one before and one after: each lap's
  // steps as they play there, struck as often as the cells say and drawn, in one long lap (series.ts unrolled, cells#1330).
  // False where it has none: read as it is.
  struct Opened {
    std::vector<Step> steps;
    Count n;
  };
  bool opened(const Cell& c, const std::vector<Step>& steps, const Count& n, double a, double b, Opened* out) const {
    if (std::none_of(steps.begin(), steps.end(), [](const Step& x) { return !x.ratchets.empty(); })) return false;
    const auto lapAt = [&](double t) { return static_cast<long>(std::floor((n.stepAt(t) + SERIES_EPS) / n.period)); };
    const long first = lapAt(a) - 1, laps = std::max(first + 1, lapAt(b)) - first + 2;
    std::vector<Copy> copies;
    Step room;
    out->steps.clear();
    for (long k = 0; k < laps; k++)
      for (const Step& x : steps) {
        const long lap = first + k;
        if (x.rest || !onLap(lap, x.of, x.is)) continue;
        copies.clear();
        ratcheted(x.ratchets, 0, {static_cast<double>(lap) * n.period + x.at, x.at, x.len, x.chosen}, lap, n.period, [&](double s, double) { return n.at(s); }, &copies);
        for (const Copy& y : copies) {
          const Step* d = thrown(c, x, lap, y.at, y.chosen, [&] { return n.at(y.s); }, &room);
          if (!d) continue;
          Step s = *d;
          s.at = static_cast<double>(k) * n.period + y.at, s.len = y.len;
          s.of = 1, s.is = 0, s.chance = -1;
          s.ratchets.clear(), s.chosen.clear(), s.options.clear(), s.moving.clear();
          out->steps.push_back(std::move(s));
        }
      }
    std::stable_sort(out->steps.begin(), out->steps.end(), [](const Step& x, const Step& y) { return x.at < y.at; });
    out->n = n;
    out->n.period = static_cast<double>(laps) * n.period;
    out->n.base = n.base + static_cast<double>(first) * n.period;
    return true;
  }
  // `read(count, from, to, points)` of a line over [from, to) on its clock; on a section's, in the section's time
  // (series.ts overSections, sectiontime.ts): anew in each stretch it is on for, and between them standing still, where it
  // stopped or at its top before it first comes on. False where its clock isn't read.
  template <class Read>
  bool overTime(const Cell& c, const Line& l, double from, double to, std::vector<Pt>* out, const Read& read, bool capped = false) const {
    if (!(l.length > 0)) return false;
    Count n;
    n.period = l.length;
    if (capped) {
      const auto& [good, ck] = laidClock(c, 0);
      if (good && !ck.empty() && ck[0].rate / n.period > CV_LAPS) n.slowed = CV_LAPS / (ck[0].rate / n.period);
    }
    n.bent = swungTap(c);
    if (n.bent && !n.bent->bent) n.bent = nullptr;
    if (n.bent) return read(n, from, to, out);
    const SwungTap* swung = swungTap(c);
    if (swung && swung->lean) n.lean = swung;
    else if (swingMoves(c)) return false;
    n.warp = warpOf(c);
    const auto& [good, ck] = laidClock(c, 0);
    if (!good || ck.empty() || (n.lean && ck[0].off != Seg::Rests)) return false;
    if (ck[0].off != Seg::Rests && c.laps) return false;
    if (ck[0].off == Seg::Stands) {
      for (double t = from;;) {
        size_t i = 0;
        while (i < ck.size() && ck[i].t0 <= t + TIME_SLACK) i++;
        const double next = i < ck.size() ? ck[i].t0 : INFINITY;
        n.g = ck[i ? i - 1 : 0];
        const bool on = i && t < n.g.t1 - TIME_SLACK;
        const double end = std::min(to, on ? std::min(n.g.t1, next) : next);
        if (on) {
          if (!read(n, t, end, out)) return false;
        } else {
          const double still = i ? std::max(n.g.t0, n.g.t1 - STILL) : n.g.t0;
          std::vector<Pt> there;
          if (!read(n, still, still, &there) || there.empty()) return false;
          out->push_back({t, there[0].v, false});
        }
        if (end >= to - TIME_SLACK || end <= t) return true;
        t = end;
      }
    }
    // (one whose section leaves its time running, `restart=free`: on from the start)
    if (ck[0].off == Seg::Runs) n.g = {0, INFINITY, 0, ck[0].rate};
    else if (ck.size() != 1 || ck[0].t1 != INFINITY) return false;
    else n.g = ck[0];
    if (c.step.whole && c.step.kind == mc::cells::Step::Rate) n.laps = c.step.perSecond;
    n.rooted = !(n.laps > 0) && n.g.base > 0 && n.g.t0 == 0 && n.g.s0 == 0;
    return read(n, from, to, out);
  }

  // series.ts rampedSeries over [from, to) of a ramp `c` (its line `l`): its value where it starts, each step's start inside
  // it, and its value just before the end; `value(step, at)` what a step stands for, one left out on its lap 0.
  // (the steps at each place, the last written first: an alternation's or a choice's options all there, each for the laps it
  // plays on, cells#1347)
  template <class Value>
  bool rampOver(const Cell& c, const Line& l, const Count& counted, double from, double to, const Value& value, std::vector<Pt>* out) const {
    Opened opened;
    const bool open = this->opened(c, l.steps, counted, from, to, &opened);
    const Count& n = open ? opened.n : counted;
    const std::vector<Step>& steps = open ? opened.steps : l.steps;
    std::vector<const Step*> byStep;
    for (const Step& x : steps)
      if (!x.rest) byStep.push_back(&x);
    if (byStep.empty()) return out->push_back({from, 0, false}), true;
    std::stable_sort(byStep.begin(), byStep.end(), [](const Step* a, const Step* b) { return a->at < b->at; });
    std::vector<std::vector<const Step*>> starts;
    for (const Step* x : byStep) {
      if (!starts.empty() && x->at - starts.back()[0]->at < SERIES_EPS) starts.back().insert(starts.back().begin(), x);
      else starts.push_back({x});
    }
    const double period = n.period;
    const long places = static_cast<long>(starts.size());
    const auto where = [&](long k, double lap) { return lap * period + starts[static_cast<size_t>(k)][0]->at; };
    Step room;
    const auto drawnAt = [&](const Step& x, double lap) { return drawn(c, x, static_cast<long>(lap), [&] { return n.at(lap * period + x.at); }, &room); };
    // what starts at a place on a lap: what its step stands for, 0 where nothing sounds there; false where none starts and
    // one before it still sounds (`<.4 [.1 .2]>` halfway through .4): no point of the ramp's
    const auto startAt = [&](long k, double lap, double* v) {
      const auto& es = starts[static_cast<size_t>(k)];
      for (const Step* e : es)
        if (const Step* d = drawnAt(*e, lap)) return *v = value(*d, n.at(where(k, lap))), true;
      *v = 0;
      if (!std::all_of(es.begin(), es.end(), [](const Step* e) { return e->of > 1 || !e->chosen.empty(); })) return true;
      const double at = es[0]->at;
      for (const Step* e : byStep)
        if (e->at < at - SERIES_EPS && e->at + e->len > at + SERIES_EPS && drawnAt(*e, lap)) return false;
      return true;
    };
    // (the nearest place that is a point, from the kth of a lap on or back, a lap's end to the next's start)
    struct Place {
      long k;
      double lap, at, v;
    };
    const auto point = [&](long k, double lap, int by) {
      for (long tries = 0;; tries++) {
        if (k < 0) k = places - 1, lap--;
        if (k >= places) k = 0, lap++;
        double v;
        if (startAt(k, lap, &v) || tries > 2 * places) return Place{k, lap, where(k, lap), v};
        k += by;
      }
    };
    const double c0 = n.stepAt(from), c1 = n.stepAt(to);
    // the value at step x: between the point before and the point after (laps wrap; with edge, the last holds)
    const auto valueAt = [&](double x) {
      const double lap = std::floor((x + SERIES_EPS) / period), local = x - lap * period;
      long k = 0;
      while (k < places && starts[static_cast<size_t>(k)][0]->at < local + SERIES_EPS) k++;
      const Place a = point(k - 1, lap, -1), b = point(a.k + 1, a.lap, 1);
      if (b.lap > a.lap && c.edge) return a.v;
      return a.v + ((b.v - a.v) * (x - a.at)) / std::max(SERIES_EPS, b.at - a.at);
    };
    out->push_back({from, valueAt(c0), false});
    for (double lap = std::floor(c0 / period); lap * period < c1; lap++)
      for (long k = 0; k < places; k++) {
        const double x = where(k, lap);
        double v;
        if (x > c0 + SERIES_EPS && x < c1 - SERIES_EPS && startAt(k, lap, &v)) out->push_back({n.at(x), v, !c.edge || k != 0});
      }
    out->push_back({to, valueAt(c1 - 1e-6), true});  // (just before the end, not the next pass's start)
    return true;
  }

  // A factor's levels over [from, to) (series.ts levelSeries for a parameter: a value below 0 held at 0): a style's
  // axis, a cell of one value, a ramp (rampedSeries) or a stepped line on one steady clock. `share`: a range reads it.
  bool factorSeries(const Cell& written, const std::string& slot, double from, double to, std::vector<Pt>* out, int how = 0) const {
    if (!laying_ || reads_) return seriesRead(written, slot, from, to, out, how);  // (as valueAt)
    for (const KeptSeries& k : series_)
      if (k.cell == &written && k.from == from && k.to == to && k.how == how && k.slot == slot && (!(how & LEVEL) || k.written == written_)) return *out = k.points, true;
    if (!seriesRead(written, slot, from, to, out, how)) return false;
    KeptSeries& k = series_[seriesNext_++ % KEPT];
    k.cell = &written, k.slot = slot, k.from = from, k.to = to, k.how = how, k.written = written_, k.points = *out;
    return true;
  }
  bool seriesRead(const Cell& written, const std::string& slot, double from, double to, std::vector<Pt>* out, int how) const {
    out->clear();
    if (written.map == "table") {
      std::vector<double> curve;
      Cell bare = written;
      bare.map.clear();
      std::vector<Pt> read;
      if (!slot.empty() || !curveOf(written, &curve)) return false;
      if (isMix(bare)) {
        if (!seriesRead(bare, slot, from, to, &read, how | SIGNED)) return false;
      } else if (!lineSeries(written, from, to, &read, (how & ~SHARE) | SIGNED)) return false;
      *out = throughCurve(read, curve, how);
      return true;
    }
    if (written.hasStyleRange) {
      // (between two styles where its curve is: each axis from the first's value to the second's, styles.ts range)
      const Cell* a = find(written.style.name);
      const Cell* b = find(written.styleTo.name);
      const Cell* k = find(written.styleCurve.name);
      double va, vb;
      if (!a || !b || !k || a->map != "style" || b->map != "style" || !axisOf(*a, slot, &va) || !axisOf(*b, slot, &vb)) return false;
      if (written.styleCurve.moved() || !written.styleCurve.slot.empty()) return false;
      if (va == vb) return out->push_back({from, std::max(0.0, va), false}), true;
      const Cell* laid = laidWithin(*k, va, vb);
      return laid && factorSeries(*laid, "", from, to, out, how);
    }
    if (slot.empty() && isMix(written) && written.braid[0].terms.size() == 1) {
      // (a sum of values, decision 079, or levels multiplied, 151: held at 0 below, and to 0…1 where a range reads it as
      // its share, series.ts levelSeries)
      const Expr& e = written.braid[0].terms[0];
      if (!(e.kind == Expr::Num || e.kind == Expr::Sum || levelsProduct(e, 0)) || !valueSeries(e, from, to, out, how)) return false;
      for (Pt& p : *out) p.v = heldTo(p.v, how);
      return true;
    }
    const Cell& c = *styled(&written);
    if (c.map == "style" && c.paramCell(slot)) {
      // (an axis moved round its value by cells, `bite=.55 ± .35 * &walk`: its range across the cell's levels)
      const ParamCell& pc = *c.paramCell(slot);
      const Cell* k = pc.factors.size() == 1 ? find(pc.factors[0].name) : nullptr;
      if (!k || !pc.hasRange || !pc.to.empty() || pc.factors[0].moved() || !pc.factors[0].slot.empty()) return false;
      if (const Cell* laid = laidWithin(*k, pc.lo, pc.hi)) return factorSeries(*laid, "", from, to, out, how);
      // (a sum is laid as it is, and what it comes to held then, styles.ts sumCell)
      if (!factorSeries(*k, "", from, to, out, isMix(*k) ? SIGNED | UNSET : SHARE)) return false;
      for (Pt& p : *out) p.v = std::isnan(p.v) ? pc.lo : pc.lo + (pc.hi - pc.lo) * p.v;
      for (Pt& p : *out) p.v = heldTo(p.v, how);
      return true;
    }
    if (c.map == "style") {
      double v;
      if (!axisOf(c, slot, &v)) return false;
      return out->push_back({from, std::max(0.0, v), false}), true;
    }
    if (!slot.empty() || !(c.map.empty() || c.map == "lin" || c.map == "amp")) return false;
    return lineSeries(c, from, to, out, how & ~SHARE);
  }

  // What a step of a level line stands for (series.ts throughTable): its number, or where it reads a table of levels
  // (`over=&accents`), the entry its number picks, held at the table's edges, not turned. False for a note, a voice, or a
  // table that moves or is no list.
  bool levelOf(const Cell& c, const Step& x, int how, double* v) const {
    if (x.voice || x.pitched || x.transpose || (c.hasOver && !x.table)) return false;
    *v = x.value + x.alter;
    if (const Cell* t = x.table; t && (!t->blank || t->hasOver || t->scan)) {
      if (t->blank || t->scan || t->hasStep || t->hasShift || t->map == "ratios" || t->braid.empty()) return false;
      const double last = static_cast<double>(t->braid.size()) - 1;
      const Atom& a = t->braid[static_cast<size_t>(std::min(last, std::max(0.0, std::floor(*v + .5))))];
      if (a.kind == Atom::Note && !a.pitched) *v = a.value + a.alter;
      else if (a.kind == Atom::Chord && !a.pitchedNotes[0]) *v = a.notes[0] + a.alters[0];
      else return false;
    }
    *v = heldTo(*v, how);
    return true;
  }
  // A line of levels over [from, to) (series.ts levelSeries, readingSeries): the step sounding, a chord's loudest, as drawn
  // on its lap, and each change; a step of a sum of values is that sum while it lasts (decision 097).
  bool lineSeries(const Cell& c, double from, double to, std::vector<Pt>* out, int how) const {
    const Line* lp = lineOf(c, true);
    if (!lp || (lp->drawn && !drawSeed(c))) return false;
    const Line& l = *lp;
    const Step* first = nullptr;
    bool sums = false;
    for (const Step& x : l.steps) {
      double v;
      if (x.rest) continue;
      if (!x.sum && !levelOf(c, x, how, &v)) return false;
      if (!hears(x, how)) continue;
      if (!first || x.at < first->at) first = &x;
      sums = sums || x.sum;
    }
    if (!first) return out->push_back({from, 0, false}), true;
    if (!c.hasStep && !first->sum) {
      double v;
      levelOf(c, *first, how, &v);
      return out->push_back({from, v, false}), true;
    }
    if (c.map == "lin") {
      if (sums) return false;
      if (how & TONE && std::any_of(l.steps.begin(), l.steps.end(), [](const Step& x) { return x.tones > 1; })) return false;
      const auto value = [&](const Step& x, double) {
        double v = 0;
        levelOf(c, x, how, &v);
        return v;
      };
      if (!overTime(c, l, from, to, out, [&](const Count& n, double a, double b, std::vector<Pt>* pts) { return rampOver(c, l, n, a, b, value, pts); }, how & CAPPED)) return false;
      for (Pt& p : *out) p.v = heldTo(p.v, how);
      return true;
    }
    const auto sumOf = [&](const Expr& e, double a, double b, std::vector<Pt>* pts) {
      if (!valueSeries(e, a, b, pts, how & LEVEL)) return false;
      for (Pt& p : *pts) p.v = heldTo(p.v, how);
      return true;
    };
    if (!c.hasStep) return sumOf(*first->sum, from, to, out);
    return overTime(c, l, from, to, out, [&](const Count& counted, double a, double b, std::vector<Pt>* pts) {
      Opened opened;
      const bool open = this->opened(c, lp->steps, counted, a, b, &opened);
      const Count& n = open ? opened.n : counted;
      const std::vector<Step>& steps = open ? opened.steps : lp->steps;
      std::map<const Expr*, std::vector<Pt>> read;
      if (sums)
        for (const Step& x : steps)
          if (x.sum && !read.count(x.sum) && !sumOf(*x.sum, a, b, &read[x.sum])) return false;
      const double c0 = n.stepAt(a), c1 = n.stepAt(b), none = how & SIGNED ? -INFINITY : -1;
      Step room;
      // (at step k, `t` the second it is at)
      const auto level = [&](double k, double t, bool* ramp) {
        const double lap = std::floor((k + SERIES_EPS) / n.period), local = k - lap * n.period;
        double best = none;
        for (const Step& x : steps) {
          if (x.rest || !(local >= x.at - SERIES_EPS && local < x.at + x.len - SERIES_EPS) || !hears(x, how)) continue;
          const Step* d = open ? &x : drawn(c, x, static_cast<long>(lap), [&] { return n.at(lap * n.period + x.at); }, &room);
          if (!d) continue;
          double v = 0;
          const std::vector<Pt>* of = d->sum ? &read.at(d->sum) : nullptr;
          if (of) v = valueThen(*of, t);
          else levelOf(c, *d, how, &v);
          if (v > best) best = v, *ramp = of && std::any_of(of->begin(), of->end(), [&](const Pt& p) { return p.ramp && std::fabs(p.at - t) < SERIES_EPS; });
        }
        return best == none ? how & UNSET ? static_cast<double>(NAN) : 0.0 : best;
      };
      bool ramp = false;
      pts->push_back({a, level(how & LEVEL && n.lean && a == from && !sums ? n.writtenAt(written_) : c0, a, &ramp), false});
      if (!(b > a)) return true;
      std::vector<std::pair<double, double>> edges;  // (each the second, and the step)
      for (double lap = std::floor(c0 / n.period); lap * n.period < c1; lap++)
        for (const Step& x : steps) {
          if (x.rest) continue;
          for (double s : {lap * n.period + x.at, lap * n.period + x.at + x.len})
            if (s > c0 + SERIES_EPS && s < c1 - SERIES_EPS) edges.emplace_back(n.at(s), s);
        }
      for (const auto& [e, series] : read)
        for (const Pt& p : series)
          if (p.at > a + SERIES_EPS && p.at < b - SERIES_EPS) edges.emplace_back(p.at, n.stepAt(p.at));
      std::sort(edges.begin(), edges.end());
      edges.erase(std::unique(edges.begin(), edges.end()), edges.end());
      for (const auto& [t, s] : edges) {
        ramp = false;
        const double v = level(s + SERIES_EPS * 10, t, &ramp);
        if (ramp || !same(v, pts->back().v)) pts->push_back({t, v, ramp});
      }
      return true;
    }, how & CAPPED);
  }

  std::map<std::string, const Cell*> cells_;
  const std::vector<Cell>* all_ = nullptr;
  bool physics_ = false;  // a motor or a belt turns a clock of the piece (moverOf)
  mutable std::map<const Cell*, std::vector<std::pair<std::string, const Cell*>>> taken_;  // (what each voice takes from its instruments: inherited)
  mutable std::map<std::string, Cell> played_;  // (a voice with what it takes from its instruments, throughOf)
  mutable std::map<std::pair<const Track*, long>, std::vector<LapNote>> laps_;  // (a stream's laps laid, lawLap)
  mutable std::map<std::string, std::unique_ptr<Motion>> warps_;
  std::vector<BodySpec> bodies_;                          // (the resonators, lay)
  std::map<std::string, std::array<double, 2>> bodyLevels_;  // (each resonator's level to the card, output)
  std::map<std::string, std::array<double, 2>> bodyCards_;   // (the same before its own gain= and pan=: what a mix's level is read against)
  std::vector<TapeSpec> tapes_;  // (the sound tapes, lay)  // (each motor's physics, by its meter: warpOf)  // (a stream's laps laid, lawLap)
  mutable std::map<std::string, std::unique_ptr<Cell>> derived_;  // cells a mix reads turned or picked: find(Ref)
  mutable std::map<const Cell*, std::pair<bool, Clock>> clocks_;
  mutable std::map<const Cell*, std::optional<SwungTap>> taps_;  // (swungTap)
  mutable Step held_step_;  // (a held choice's step as drawn: inForce)
  std::set<std::string> held_;
  std::map<std::string, double> struckAt_;  // (strike)
  struct Led {
    double at;
    std::vector<double> notes;
  };
  std::optional<Led> led_;  // (lead)  // the stepless lines another steps by: the keys held (clocks.ts, #1234)
  mutable std::string unlaid_;  // the first form a window met that the planner doesn't lay: unlaid()
  mutable std::map<const Cell*, std::pair<bool, Line>> lines_;
  const Cell* keyCells_[2] = {nullptr, nullptr};  // (the keys held and their level: lay, rekey)
  bool rekeys_ = false;
  mutable bool touched_ = false;
  // What the notes being laid read of the lines that move them, the last few: valueAt and factorSeries
  static constexpr size_t KEPT = 8;
  struct KeptValue {
    const Cell* cell = nullptr;
    double t = 0, v = 0;
  };
  struct KeptSeries {
    const Cell* cell = nullptr;
    std::string slot;
    double from = 0, to = 0, written = 0;
    int how = 0;
    std::vector<Pt> points;
  };
  struct Laying {
    const Planner& p;
    explicit Laying(const Planner& planner) : p(planner) {
      if (p.laying_++) return;
      for (KeptValue& k : p.values_) k.cell = nullptr;
      for (KeptSeries& k : p.series_) k.cell = nullptr;
    }
    ~Laying() { p.laying_--; }
  };
  mutable double written_ = 0;  // (when the note being laid is written, before its line's swing: LEVEL)
  mutable int laying_ = 0;
  mutable KeptValue values_[KEPT];
  mutable KeptSeries series_[KEPT];
  mutable size_t valueNext_ = 0, seriesNext_ = 0;
  mutable int reads_ = 0;  // (how many Readings are open)
  mutable std::set<const Cell*> keyed_;  // the cells whose line, clock or tap was worked out from them
  std::vector<Track> tracks_;
  std::map<std::string, int> kit_;  // the piece's voices struck by name, each its number
  std::vector<const Cell*> drones_;
  std::map<std::string, int> drums_;
  std::set<std::string> amounts_;               // the cells a step's count or chance is read from, that move (decision 143)
  std::map<std::string, std::string> shares_;   // a line's legato= read from a cell that moves: the line, the cell
  mutable std::map<std::string, std::string> drawKeys_;  // what each cell's draws are keyed on, read once; empty where it isn't read (drawSeed)
  mutable std::map<std::string, std::string> turned_;    // a cell read turned or picked, and the cell it is (find(Ref))
  std::string error_;
};

}  // namespace mc::cells::plan
