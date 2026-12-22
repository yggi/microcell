// The plugin-fragments cells holds itself (decision 085): a fragment some of whose cells are fills, `fill()`, that its
// code fills lap by lap. A host runs their code; this one runs the built-ins cells ships, in C++, answering each fill
// with the braid its text would parse to.
//
// Lifted from yggi/cells src/engine/fiveto12.ts and src/engine/fills.ts (anchorSteps, unitOf) @ v0.40.1; cells is MIT.
#pragma once

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <string>
#include <vector>

#include "parser.h"

namespace mc::cells::laws {

// A fill of a plugin-fragment: its lap in steps (0, filled once), or a section's label (not a cell).
struct Fill {
  const char* name;
  long lap;
  bool mark;
};

// A built-in plugin-fragment: its fills, where lap 0 sits on the clock it reads (`anchor=` as written), its cycle and
// a step's seconds; `fill` its code.
struct Law {
  const char* fragment;
  double origin;
  long cycle;
  double stepSeconds;
  std::vector<Fill> fills;
  bool (*fill)(const std::string& name, long lap, std::vector<Atom>* out);

  const Fill* fillOf(const std::string& name) const {
    for (const Fill& f : fills)
      if (name == f.name) return &f;
    return nullptr;
  }
  // Its shortest lap: what its notes are laid in, one lap of each timed fill at a time (fills.ts unitOf).
  long unit() const {
    long u = 0;
    for (const Fill& f : fills)
      if (f.lap > 0 && !f.mark && (u == 0 || f.lap < u)) u = f.lap;
    return u;
  }
  // How many of its steps lap 0 sits from the start of the clock that reads it (fills.ts anchorSteps).
  long anchorSteps(bool has, double anchor) const {
    if (!has) return 0;
    auto sec = [](double h) { return std::floor(h) * 3600 + std::round(std::fmod(h, 1.0) * 100) * 60; };
    return static_cast<long>(std::round(std::fmod(std::fmod(sec(anchor) - sec(origin), 86400) + 86400, 86400) / stepSeconds));
  }
};

namespace fiveto12 {

// The "5 to 12" cycle: a day of music anchored to the clock at 11:55, every moment a function of the step of the day.
constexpr long BAR = 12, BARS_PER_KEY = 70, KEY = BAR * BARS_PER_KEY, BLOCK = KEY * 12, DAY = BLOCK * 12;
constexpr int STEPS[7] = {2, 2, 1, 2, 2, 2, 1};
constexpr int DAY_MODES[12] = {0, 4, 1, 5, 2, 6, 2, 5, 1, 4, 0, 3};
inline const char* const MODE_NAMES[7] = {"ionian", "dorian", "phrygian", "lydian", "mixolydian", "aeolian", "locrian"};

inline long mod(long a, long n) { return ((a % n) + n) % n; }

inline std::vector<int> modeSemis(int mode) {
  std::vector<int> s{0};
  for (int i = 0; i < 6; i++) s.push_back(s[static_cast<size_t>(i)] + STEPS[(i + mode) % 7]);
  return s;
}
inline int tonicOf(long block, long key) { return static_cast<int>(mod((block < 6 ? 7 : 5) * key, 12)); }

struct Place {
  long block, key, bar;
  int mode, tonic;
};
inline Place place(long step) {
  const long d = mod(step, DAY);
  Place p;
  p.block = d / BLOCK, p.key = (d % BLOCK) / KEY, p.bar = (d % KEY) / BAR;
  p.mode = DAY_MODES[p.block], p.tonic = tonicOf(p.block, p.key);
  return p;
}

inline std::vector<int> rowOf(long block, long key) {
  static const int base[7] = {0, 4, 1, 5, 2, 6, 3};
  const int mode = DAY_MODES[block];
  std::vector<int> r;
  for (int i = 0; i < 7; i++) r.push_back(static_cast<int>(mod(base[(i + key) % 7] + mode, 7)));
  return r;
}

struct Onset {
  int at, dur, degree, density, dynamic, space;
};

// A bar of the first half, by the law (bar 0 … 34 of a key).
inline std::vector<Onset> stated(const std::vector<int>& row, int mode, long bar) {
  const long phrase = bar / 7;
  const int r = static_cast<int>(bar % 7);
  std::vector<int> R;
  for (int i = 0; i < 7; i++) R.push_back(row[static_cast<size_t>((i + r) % 7)]);
  std::vector<int> bell = modeSemis(mode);
  if (phrase == 1) {
    std::vector<int> b;
    for (int j = 0; j < 7; j++) b.push_back(static_cast<int>(mod(bell[static_cast<size_t>((j + r) % 7)] - bell[static_cast<size_t>(r)], 12)));
    std::sort(b.begin(), b.end());
    bell = b;
  }
  std::vector<Onset> out;
  for (int j = 0; j < 7; j++) {
    int degree = R[static_cast<size_t>(j)];
    int density = R[static_cast<size_t>((j + 2) % 7)] + 1;
    int dynamic = R[static_cast<size_t>((j + 4) % 7)];
    int space = R[static_cast<size_t>((j + 6) % 7)];
    if (phrase == 0) degree = static_cast<int>(mod(degree + r + 1, 7));
    if (phrase == 2) density = 8 - density;
    if (phrase == 3) dynamic = R[static_cast<size_t>((6 - j + 4) % 7)];
    if (phrase == 4) space = static_cast<int>(mod(space * 5, 7));
    const int at = bell[static_cast<size_t>(j)];
    const int next = j < 6 ? bell[static_cast<size_t>(j + 1)] : static_cast<int>(BAR);
    out.push_back({at, next - at, degree, density, dynamic, space});
  }
  return out;
}

// A bar of a key (0 … 69): the first half as stated; the second, the first's retrograde-inversion.
inline std::vector<Onset> barOf(long block, long key, long bar) {
  const std::vector<int> row = rowOf(block, key);
  const int mode = DAY_MODES[block];
  if (bar < 35) return stated(row, mode, bar);
  std::vector<Onset> src = stated(row, mode, 69 - bar);
  for (Onset& o : src) o.at = static_cast<int>(BAR) - (o.at + o.dur), o.degree = static_cast<int>(mod(-o.degree, 7));
  std::stable_sort(src.begin(), src.end(), [](const Onset& a, const Onset& b) { return a.at < b.at; });
  return src;
}

// A step of the braid: a token held `@dur` where its onset lasts more than a step.
inline Atom held(Atom a, int dur) {
  a.elongate = dur > 1 ? dur : 1;
  return a;
}
inline Atom number(double v) {
  Atom a;
  a.kind = Atom::Note;
  a.value = v;
  return a;
}

// The law's fills as braids (fiveto12.ts fill): `notes`, `level` and `space` a bar each, `mode` and `tonic` a key.
inline bool fill(const std::string& name, long lap, std::vector<Atom>* out) {
  out->clear();
  if (name == "notes" || name == "level" || name == "space") {
    const Place p = place(lap * BAR);
    for (const Onset& o : barOf(p.block, p.key, p.bar)) {
      if (name == "notes") {
        if (o.density > 1) {
          Atom c;
          c.kind = Atom::Chord;
          for (int v = 0; v < o.density; v++) c.notes.push_back(o.degree + 2 * v), c.alters.push_back(0), c.pitchedNotes.push_back(false);
          out->push_back(held(c, o.dur));
        } else out->push_back(held(number(o.degree), o.dur));
      } else if (name == "level") {
        // (+(0.18 + dynamic × 0.11).toFixed(2), read back as the number it writes)
        out->push_back(held(number(std::strtod(toFixed(0.18 + o.dynamic * 0.11, 2).c_str(), nullptr)), o.dur));
      } else {
        // (the seven places as pan= shares written exactly: 0, 1/6 … 1)
        static const double PLACES[7][2] = {{0, 1}, {1, 6}, {1, 3}, {1, 2}, {2, 3}, {5, 6}, {1, 1}};
        out->push_back(held(number(PLACES[o.space][0] / PLACES[o.space][1]), o.dur));
      }
    }
    return true;
  }
  if (name == "mode") {
    static const int PHASE[7] = {5, 3, 1, 6, 4, 2, 0};  // (each mode's name as a braid reads it, modes.ts MODE_WORDS)
    Atom a = number(PHASE[place(lap * KEY).mode]);
    a.mode = true;
    out->push_back(a);
    return true;
  }
  if (name == "tonic") {
    Atom a = number(place(lap * KEY).tonic);
    a.pitched = true;
    out->push_back(a);
    return true;
  }
  return false;  // (`block`, a section's label: no braid)
}

}  // namespace fiveto12

inline const Law* byFragment(const std::string& fragment) {
  static const Law FIVETO12{"five_to_twelve",
                            11.55,
                            fiveto12::DAY,
                            60.0 / 84,
                            {{"mode", fiveto12::KEY, false},
                             {"tonic", fiveto12::KEY, false},
                             {"notes", fiveto12::BAR, false},
                             {"level", fiveto12::BAR, false},
                             {"space", fiveto12::BAR, false},
                             {"block", fiveto12::BLOCK, true}},
                            fiveto12::fill};
  return fragment == FIVETO12.fragment ? &FIVETO12 : nullptr;
}

}  // namespace mc::cells::laws
