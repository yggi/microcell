// A resonator as the planner reads it from a piece (cells' compiler, its exciters in display.ts, its wiring in render.ts
// resonatorWiring): its body, its fundamental and its exciters, its level to the card, and what drives it.
#pragma once

#include <string>
#include <vector>

#include "parser.h"

namespace mc::cells {

struct BodySpec {
  std::string name;
  std::string body;           // body=: one of the bodies (resonator.h BODIES)
  std::string board = "box";  // board=: a body, or "none"
  double freq = 440;          // its fundamental (Hz)
  double ring = 4, hard = 0.5, coupling = 0.08;
  // its exciters (its braid): each a shift in semitones from its fundamental, with what a cell it names brings
  struct Exciter {
    double shift = 0;
    std::string body;  // (its own body=, or empty)
    double ring = -1, hard = -1;  // (its own, or -1)
  };
  std::vector<Exciter> exciters;
  // its gains to the card, left and right: its level there panned as a mono sound is (render.ts panned)
  double gains[2] = {0, 0};
  // the resonators it is coupled to (couple=, from the line that says so), each at its coupling
  struct Couple {
    std::string to;
    double k = 0.02;
  };
  std::vector<Couple> couples;
  // the voices whose sound drives it (excite=), each at its gain in the mix that drives it
  struct Drive {
    std::string voice;
    double gain = 1;
  };
  std::vector<Drive> drives;
  // the read heads that drive it (excite= a mix of heads), each at its gain there
  struct Head {
    std::string tape, head;
    double gain = 1;
  };
  std::vector<Head> heads;
};

// A resonator: a voice whose body= is one of the bodies (resonator.ts isBody).
inline bool isBody(const Cell& c) {
  const Value* b = c.param("body");
  if (!b || b->isNumber) return false;
  for (const char* x : {"fork", "bell", "bar", "plate", "box", "tine", "pipe", "wire", "spring"})
    if (b->text == x) return true;
  return false;
}

// What resonator `c` of a piece says of itself: its settings, its exciters (its braid's values as shifts; a cell it names
// brings its own settings), the twelve semitones where it names none. False, with `why`, for what isn't played yet.
inline bool readBody(const std::vector<Cell>& cells, const Cell& c, double freq, BodySpec* out, std::string* why) {
  const auto fail = [&](const std::string& w) { return *why = w, false; };
  const auto num = [](const Cell& x, const char* k, double d) {
    const Value* v = x.param(k);
    return v && v->isNumber ? v->number : d;
  };
  for (const char* k : {"lpf", "hpf", "bpf", "ftype", "crush", "distort", "compressor", "room", "delay", "fm", "s", "env"})
    if (c.param(k) || c.paramCell(k)) return fail("&" + c.name + ": a resonator's " + k + "= is not played yet");
  for (const char* k : {"ring", "hard", "coupling", "board", "body", "pan", "gain"})
    if (c.paramCell(k)) return fail("&" + c.name + ": a resonator's " + k + "= moved is not played yet");
  BodySpec& b = *out;
  b = BodySpec{};
  b.name = c.name;
  b.body = c.param("body")->text;
  if (const Value* bd = c.param("board"); bd && !bd->isNumber) b.board = bd->text;
  b.freq = freq;
  b.ring = num(c, "ring", 4), b.hard = num(c, "hard", 0.5), b.coupling = num(c, "coupling", 0.08);
  for (const Atom& a : c.braid) {
    if (a.kind == Atom::Note) b.exciters.push_back({a.value + a.alter, "", -1, -1});
    else if (a.kind == Atom::Chord)
      for (size_t j = 0; j < a.notes.size(); j++) b.exciters.push_back({a.notes[j] + (j < a.alters.size() ? a.alters[j] : 0), "", -1, -1});
    else if (a.kind == Atom::Cellref && !a.moved()) {
      const Cell* r = nullptr;
      for (const Cell& x : cells)
        if (x.name == a.ref.name) r = &x;
      if (!r) return fail("&" + a.ref.name + " is no cell of this piece");
      const Value* rb = r->param("body");
      for (const Atom& u : r->braid)
        if (u.kind == Atom::Note) b.exciters.push_back({u.value + u.alter, rb && !rb->isNumber ? rb->text : "", num(*r, "ring", -1), num(*r, "hard", -1)});
    } else if (a.kind != Atom::Rest)
      return fail("&" + c.name + ": a resonator's braid of this kind is not played yet");
  }
  if (b.exciters.empty())
    for (int i = 0; i < 12; i++) b.exciters.push_back({static_cast<double>(i), "", -1, -1});
  return true;
}

}  // namespace mc::cells
