// A voice of no s= is a cell looped at audio rate: one turn of its braid is one cycle of its waveform (cells' wave.ts).
// Its values hold for their step and go through map=amp: the braid's own range laid onto -1 to 1. With no braid, a voice
// holds the identity of its grid, 0 to 11: a staircase. The cycle is drawn at 256 points, then its first 64 harmonics
// are what the renderer's tables are built from (render.h waveOf), each rounded to a float as cells keeps them.
//
// Read here: no braid, or a braid of plain numbers and rests, repeated (!n) and held (@n), held or ramped (map=lin), a helix's ramp. A table or any other step
// returns false, naming it.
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

// One cycle of the voice's waveform, 256 points from -1 to 1 (wave.ts waveform).
inline bool cycle(const Cell& c, std::vector<float>* out, std::string* why) {
  if (!c.map.empty() && c.map != "amp" && c.map != "lin") return *why = "map=" + c.map + " is not read yet", false;
  const bool ramp = c.map == "lin";
  // its steps: each as long as its @, each repeat its own step, its value or a rest
  std::vector<double> values, starts, lens;
  std::vector<bool> rest;
  double total = 0;
  if (c.blank)
    for (int k = 0; k < 12; k++) values.push_back(k), rest.push_back(false), starts.push_back(k), lens.push_back(1), total += 1;
  else
    for (const Atom& a : c.braid) {
      if ((a.kind != Atom::Note && a.kind != Atom::Rest) || a.subdivide != 1 || a.alter != 0 || !(a.elongate > 0)) return *why = "a step other than a number or a rest", false;
      for (int r = 0; r < a.repeat; r++) {
        values.push_back(a.kind == Atom::Note ? a.value : 0);
        rest.push_back(a.kind == Atom::Rest);
        starts.push_back(total);
        lens.push_back(a.elongate);
        total += a.elongate;
      }
    }
  total = std::max(1.0, total);
  std::vector<double> vals(SAMPLES);
  std::vector<bool> present(SAMPLES, false);
  // (a ramp, map=lin: from each step's value to the next, round the cycle, its rests skipped)
  std::vector<size_t> points;
  for (size_t k = 0; k < values.size(); k++)
    if (!rest[k]) points.push_back(k);
  for (int n = 0; n < SAMPLES; n++) {
    const double p = (static_cast<double>(n) / SAMPLES) * total;
    if (ramp && points.size() > 1) {
      size_t i = points.size() - 1;
      for (size_t k = 0; k < points.size(); k++)
        if (starts[points[k]] <= p + 1e-9) i = k;
      const size_t a = points[i], b = points[(i + 1) % points.size()];
      const bool back = starts[a] > p + 1e-9;  // (before the first point: from the last, a lap back)
      const double from = back ? starts[a] - total : starts[a];
      const double to = starts[b] <= from + 1e-9 ? starts[b] + total : starts[b];
      // (a helix, decision 113: the last point ramps to the first a span higher, the next cycle falls back at once)
      const double av = back ? values[a] - c.helix : values[a];
      const double bv = i == points.size() - 1 && !back ? values[b] + c.helix : values[b];
      vals[n] = av + ((bv - av) * (p - from)) / std::max(1e-9, to - from);
      present[n] = true;
      continue;
    }
    for (size_t k = 0; k < values.size(); k++)
      if (!rest[k] && p >= starts[k] - 1e-9 && p < starts[k] + lens[k] - 1e-9) {
        vals[n] = values[k];  // (one step sounds at a time: its mean is itself)
        present[n] = true;
        break;
      }
  }
  double lo = INFINITY, hi = -INFINITY;
  for (int n = 0; n < SAMPLES; n++)
    if (present[n]) lo = std::min(lo, vals[n]), hi = std::max(hi, vals[n]);
  out->assign(SAMPLES, 0.f);
  for (int n = 0; n < SAMPLES; n++) (*out)[n] = !present[n] || hi == lo ? 0.f : static_cast<float>(((vals[n] - lo) / (hi - lo)) * 2 - 1);
  return true;
}

// The voice's waveform as its first 64 cosine and sine terms (wave.ts harmonics), index 0 unused.
inline bool harmonics(const Cell& c, std::vector<double>* real, std::vector<double>* imag, std::string* why) {
  std::vector<float> x;
  if (!cycle(c, &x, why)) return false;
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
