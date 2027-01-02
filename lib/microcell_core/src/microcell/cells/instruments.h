// An instrument's sound parameters (decision 067): a mix used like a voice is a module after its voices, its sound
// parameters processing what they play, in series after each voice's own. A voice that plays only through instruments
// takes, where it sets none, the linear parameters they write: filtering a sum is the sum of the filtered, so each voice
// carries the instrument's filter and sends as its own.
//
// Written from yggi/cells src/engine/compiler/instruments.ts (instrumentParams, LINEAR) @ v0.40.1; cells is MIT.
#pragma once

#include <cmath>
#include <string>
#include <utility>
#include <vector>

#include "parser.h"

namespace mc::cells::instruments {

// The parameters a voice takes from the instruments it plays only through.
inline bool linear(const std::string& k) {
  static const char* LINEAR[] = {"lpf", "lpq", "hpf", "hpq", "bpf", "bpq", "ftype", "lpkey", "hpkey", "bpkey", "low", "lowf", "mid", "midf", "midq", "high", "highf", "room", "delay", "delaytime", "delayfeedback"};
  for (const char* x : LINEAR)
    if (k == x) return true;
  return false;
}

// A voice's sound parameter (attributes.ts VOICE_PARAMS).
inline bool voiceParam(const std::string& k) {
  static const char* VOICE[] = {"s", "begin", "end", "root", "pan", "distort", "compressor", "compressorRatio", "compressorKnee", "compressorAttack",
                                "compressorRelease", "compressorkey", "crush", "fm", "ratio", "index", "body", "ring", "hard", "program", "bank"};
  if (linear(k)) return true;
  for (const char* x : VOICE)
    if (k == x) return true;
  return k.size() > 2 && k[0] == 'c' && k[1] == 'c' && k.find_first_not_of("0123456789", 2) == std::string::npos;
}

// A sound parameter cells moves from v0.42.0 (decision 151) that the renderer here reads as a number alone.
inline bool stands(const std::string& k) {
  static const char* STANDS[] = {"gain", "glide", "begin", "end", "distort", "crush", "drive", "delaytime", "delayfeedback", "compressor", "compressorRatio",
                                 "compressorKnee", "compressorAttack", "compressorRelease", "lpkey", "hpkey", "bpkey"};
  for (const char* x : STANDS)
    if (k == x) return true;
  return false;
}

inline bool writes(const Cell& c, const std::string& k) {
  return c.param(k) || c.paramCell(k);
}

// The linear keys a cell writes, as written.
inline std::vector<std::string> linearKeys(const Cell& c) {
  std::vector<std::string> out;
  auto add = [&](const std::string& k) {
    if (!linear(k)) return;
    for (const std::string& x : out)
      if (x == k) return;
    out.push_back(k);
  };
  for (const auto& [k, v] : c.params) add(k);
  for (const auto& [k, pc] : c.paramCells) add(k);
  return out;
}

inline const Cell* findIn(const std::vector<Cell>& cells, const std::string& name) {
  for (const Cell& c : cells)
    if (c.name == name) return &c;
  return nullptr;
}

// A mix used like a voice: one mix its braid, no clock of its own, no card.
inline bool isMixCell(const Cell& c) {
  return !c.blank && c.braid.size() == 1 && c.braid[0].kind == Atom::Mix && c.map.empty() && !c.hasStep;
}

// Where a voice stands in a mix, in semitones from the note the mix is played at (bindings.ts Step.base): the numbers added
// to it on the way, `[(&n + 12) * &v]`. Each place it has there.
inline void placesIn(const std::vector<Cell>& cells, const Cell& mix, const std::string& voice, double at, std::vector<double>* out, int depth = 0);
inline double addedBy(const std::vector<Cell>& cells, const Expr& e, int depth = 0) {
  double sum = 0;
  if (e.kind != Expr::Sum || depth > 8) return 0;
  for (size_t i = 0; i < e.items.size(); i++) {
    const Expr& x = e.items[i];
    const Cell* c = nullptr;
    if (x.kind == Expr::Num) sum += e.signs[i] * x.value;
    else if (x.kind == Expr::Cellref)
      for (const Cell& y : cells)
        if (y.name == x.ref.name) c = &y;
    if (!c || c->hasStep || c->braid.size() != 1) continue;
    if (c->braid[0].kind == Atom::Note && c->map.empty()) sum += e.signs[i] * c->braid[0].value;
    if (c->braid[0].kind == Atom::Mix && c->braid[0].terms.size() == 1) sum += e.signs[i] * addedBy(cells, c->braid[0].terms[0], depth + 1);
  }
  return sum;
}
inline void placesIn(const std::vector<Cell>& cells, const Cell& mix, const std::string& voice, double at, std::vector<double>* out, int depth) {
  if (depth > 12) return;
  for (const Atom& a : mix.braid) {
    if (a.kind != Atom::Mix) continue;
    for (const Expr& t : a.terms) {
      const std::vector<Expr> one{t};
      const std::vector<Expr>& factors = t.kind == Expr::Prod ? t.items : one;
      double here = at;
      for (const Expr& f : factors) here += addedBy(cells, f);
      for (const Expr& f : factors) {
        if (f.kind != Expr::Cellref) continue;
        if (f.ref.name == voice) out->push_back(here);
        else
          for (const Cell& c : cells)
            if (c.name == f.ref.name && isMixCell(c)) placesIn(cells, c, voice, here, out, depth + 1);
      }
    }
  }
}

inline void refsOf(const Expr& e, std::vector<std::string>* out) {
  if (e.kind == Expr::Cellref) out->push_back(e.ref.name);
  for (const Expr& x : e.items) refsOf(x, out);
}

// Each way a voice is reached from the piece's cards: the mixes it passes, outermost first.
inline void ways(const std::vector<Cell>& cells, const Cell& from, const std::string& voice, std::vector<const Cell*>& path,
                 std::vector<std::vector<const Cell*>>* out, int depth) {
  if (depth > 12) return;
  for (const Atom& a : from.braid) {
    std::vector<std::string> names;
    if (a.kind == Atom::Mix)
      for (const Expr& t : a.terms) refsOf(t, &names);
    else if (a.kind == Atom::Cellref)
      names.push_back(a.ref.name);
    for (const std::string& n : names) {
      if (n == voice) {
        out->push_back(path);
        continue;
      }
      const Cell* c = findIn(cells, n);
      if (!c || !isMixCell(*c)) continue;
      path.push_back(c);
      ways(cells, *c, voice, path, out, depth + 1);
      path.pop_back();
    }
  }
}

// What a voice takes from the instruments it plays through: each key and the instrument it is taken from, the innermost
// first; nothing where it is played through them and without them too (its one cell can't say both).
inline std::vector<std::pair<std::string, const Cell*>> inherited(const std::vector<Cell>& cells, const Cell& voice) {
  std::vector<std::vector<const Cell*>> all;
  for (const Cell& c : cells)
    if (c.map == "sample" || c.map == "midi") {
      std::vector<const Cell*> path;
      ways(cells, c, voice.name, path, &all, 0);
    }
  std::vector<std::vector<std::pair<std::string, const Cell*>>> takes;
  for (const auto& path : all) {
    std::vector<std::pair<std::string, const Cell*>> taken;
    for (auto it = path.rbegin(); it != path.rend(); ++it)
      for (const std::string& k : linearKeys(**it)) {
        if (writes(voice, k)) continue;
        bool had = false;
        for (const auto& [x, i] : taken) had = had || x == k;
        if (!had) taken.emplace_back(k, *it);
      }
    takes.push_back(std::move(taken));
  }
  if (takes.empty() || takes[0].empty()) return {};
  for (const auto& t : takes) {
    if (t.size() != takes[0].size()) return {};
    for (size_t k = 0; k < t.size(); k++)
      if (t[k].first != takes[0][k].first || t[k].second != takes[0][k].second) return {};
  }
  return takes[0];
}

// The voice as it plays: its cell with what it takes from its instruments written on it.
inline Cell asPlayed(const std::vector<Cell>& cells, const Cell& voice) {
  Cell out = voice;
  for (const auto& [k, inst] : inherited(cells, voice)) {
    if (const Value* v = inst->param(k)) out.params.emplace_back(k, *v);
    if (const ParamCell* pc = inst->paramCell(k)) out.paramCells.emplace_back(k, *pc);
    // (a mix's filter follows the note it is played at, not the voice's own place in it: program.ts Output.keyed)
    if (k == "lpkey" || k == "hpkey" || k == "bpkey") {
      std::vector<double> at;
      placesIn(cells, *inst, voice.name, 0, &at);
      Value v;
      v.isNumber = true;
      v.number = at.empty() ? 1 : std::pow(2.0, -at[0] / 12);
      for (double x : at)
        if (x != at[0]) v.number = NAN;  // (it has several: which one a note is at isn't told here, the planner refuses it)
      if (v.number != 1) out.params.emplace_back(k.substr(0, 2) + "keyed", v);
    }
  }
  return out;
}

}  // namespace mc::cells::instruments
