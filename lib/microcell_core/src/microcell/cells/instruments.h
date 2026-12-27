// An instrument's sound parameters (decision 067): a mix used like a voice is a module after its voices, its sound
// parameters processing what they play, in series after each voice's own. A voice that plays only through instruments
// takes, where it sets none, the linear parameters they write: filtering a sum is the sum of the filtered, so each voice
// carries the instrument's filter and sends as its own.
//
// Written from yggi/cells src/engine/compiler/instruments.ts (instrumentParams, LINEAR) @ v0.40.1; cells is MIT.
#pragma once

#include <string>
#include <utility>
#include <vector>

#include "parser.h"

namespace mc::cells::instruments {

// The parameters a voice takes from the instruments it plays only through.
inline bool linear(const std::string& k) {
  static const char* LINEAR[] = {"lpf", "lpq", "hpf", "hpq", "bpf", "bpq", "ftype", "room", "delay", "delaytime", "delayfeedback"};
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
                                 "compressorKnee", "compressorAttack", "compressorRelease"};
  for (const char* x : STANDS)
    if (k == x) return true;
  return false;
}

inline bool writes(const Cell& c, const std::string& k) {
  if (c.param(k) || c.paramCell(k)) return true;
  for (const auto& [key, st] : c.paramClocks)
    if (key == k) return true;
  return false;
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
  for (const auto& [k, st] : c.paramClocks) add(k);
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
    for (const auto& [key, st] : inst->paramClocks)
      if (key == k) out.paramClocks.emplace_back(key, st);
  }
  return out;
}

}  // namespace mc::cells::instruments
