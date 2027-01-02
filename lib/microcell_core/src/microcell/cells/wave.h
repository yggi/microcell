// A voice of no s= is a cell looped at audio rate: one turn of its braid is one cycle of its waveform (cells' wave.ts).
// Its values hold for their step and go through map=amp: the braid's own range laid onto -1 to 1. With no braid, a voice
// holds the identity of its grid, 0 to 11: a staircase. The cycle is drawn at 256 points, then its first 64 harmonics
// are what the renderer's tables are built from (render.h waveOf), each rounded to a float as cells keeps them.
//
// Read here: no braid, or a braid of plain numbers and rests, repeated (!n) and held (@n), held or ramped (map=lin), a helix's ramp.
// Any other step (a bracket, a chord, a choice) is given as the points it is flattened to (`Points`, plan.h waveOf); without
// them it returns false, naming it. A table does too.
//
// Written from yggi/cells src/engine/wave.ts (waveform, harmonics) @ v0.38.0; cells is MIT.
#pragma once

#include <algorithm>
#include <cmath>
#include <string>
#include <vector>

#include "parser.h"

namespace mc::cells::wave {

constexpr int SAMPLES = 256;
constexpr int HARMONICS = 64;

// A braid's numbers over one turn, as flatten.ts lays them: where each starts, how long it lasts and its value, in the
// order they start. Steps that sound together (a chord, the turns of `<0 1>`) overlap; a rest is no point.
struct Points {
  std::vector<double> starts, lens, values;
  double total = 0;
  void add(double at, double len, double value) { starts.push_back(at), lens.push_back(len), values.push_back(value); }
};

// The points of a braid of plain numbers and rests, read by itself; false for any other step.
inline bool pointsOf(const Cell& c, Points* p) {
  if (c.blank) {
    for (int k = 0; k < 12; k++) p->add(k, 1, k);
    return p->total = 12, true;
  }
  for (const Atom& a : c.braid) {
    if ((a.kind != Atom::Note && a.kind != Atom::Rest) || a.subdivide != 1 || a.alter != 0 || !(a.elongate > 0) || !a.countBy.empty())
      return false;
    for (int r = 0; r < a.repeat; r++) {
      if (a.kind == Atom::Note) p->add(p->total, a.elongate, a.value);
      p->total += a.elongate;
    }
  }
  return true;
}

// One cycle of the voice's waveform, 256 points from -1 to 1 (wave.ts waveform); `given`, its braid's points where it has
// steps not read here.
inline bool cycle(const Cell& c, std::vector<float>* out, std::string* why, const Points* given = nullptr) {
  if (!c.map.empty() && c.map != "amp" && c.map != "lin") return *why = "map=" + c.map + " is not read yet", false;
  const bool ramp = c.map == "lin";
  Points p;
  if (given) p = *given;
  else if (!pointsOf(c, &p)) return *why = "a step other than a number or a rest", false;
  const double total = std::max(1.0, p.total);
  std::vector<double> vals(SAMPLES);
  std::vector<bool> present(SAMPLES, false);
  // (a ramp, map=lin: from each step's value to the next, round the cycle, its rests skipped; steps that start together
  // are one, their mean)
  std::vector<double> starts, values;
  for (size_t k = 0; ramp && k < p.starts.size();) {
    double sum = 0;
    size_t n = 0;
    const double at = p.starts[k];
    for (; k < p.starts.size() && p.starts[k] - at < 1e-9; k++, n++) sum += p.values[k];
    starts.push_back(at), values.push_back(sum / static_cast<double>(n));
  }
  for (int n = 0; n < SAMPLES; n++) {
    const double x = (static_cast<double>(n) / SAMPLES) * total;
    if (starts.size() > 1) {
      const size_t last = starts.size() - 1;
      size_t a = last;
      for (size_t k = 0; k < starts.size(); k++)
        if (starts[k] <= x + 1e-9) a = k;
      const size_t b = a == last ? 0 : a + 1;
      const bool back = starts[a] > x + 1e-9;  // (before the first point: from the last, a lap back)
      const double from = back ? starts[a] - total : starts[a];
      const double to = starts[b] <= from + 1e-9 ? starts[b] + total : starts[b];
      // (a helix, decision 113: the last point ramps to the first a span higher, the next cycle falls back at once)
      const double av = back ? values[a] - c.helix : values[a];
      const double bv = a == last && !back ? values[b] + c.helix : values[b];
      vals[n] = av + ((bv - av) * (x - from)) / std::max(1e-9, to - from);
      present[n] = true;
      continue;
    }
    double sum = 0;  // (the mean of what sounds there)
    int here = 0;
    for (size_t k = 0; k < p.starts.size(); k++)
      if (x >= p.starts[k] - 1e-9 && x < p.starts[k] + p.lens[k] - 1e-9) sum += p.values[k], here++;
    if (here) vals[n] = sum / here, present[n] = true;
  }
  double lo = INFINITY, hi = -INFINITY;
  for (int n = 0; n < SAMPLES; n++)
    if (present[n]) lo = std::min(lo, vals[n]), hi = std::max(hi, vals[n]);
  out->assign(SAMPLES, 0.f);
  for (int n = 0; n < SAMPLES; n++) (*out)[n] = !present[n] || hi == lo ? 0.f : static_cast<float>(((vals[n] - lo) / (hi - lo)) * 2 - 1);
  return true;
}

// The voice's waveform as its first 64 cosine and sine terms (wave.ts harmonics), index 0 unused.
inline bool harmonics(const Cell& c, std::vector<double>* real, std::vector<double>* imag, std::string* why, const Points* given = nullptr) {
  std::vector<float> x;
  if (!cycle(c, &x, why, given)) return false;
  const int N = static_cast<int>(x.size());
  real->assign(HARMONICS + 1, 0.0);
  imag->assign(HARMONICS + 1, 0.0);
  constexpr double PI_ = 3.14159265358979323846;
  for (int k = 1; k <= HARMONICS; k++) {
    double a = 0, b = 0;
    for (int n = 0; n < N; n++) {
      const double th = (2 * PI_ * k * n) / N;
      a += x[n] * std::cos(th);
      b += x[n] * std::sin(th);
    }
    (*real)[k] = static_cast<float>((2 * a) / N);
    (*imag)[k] = static_cast<float>((2 * b) / N);
  }
  return true;
}

}  // namespace mc::cells::wave
