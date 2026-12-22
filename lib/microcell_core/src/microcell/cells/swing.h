#pragma once
// A meter's swing (cells #18, decisions 040, 071, 081's bar-line rule): where a written place in a bar is played, ported
// from cells' meter.ts (swingAt, swungKnots, swungPlace), lap.ts (retime) and realize.ts (divisionOf), so a tap of a
// swung meter places its steps, and the parts of its steps, where cells' clocking.ts does.
//
// Plain C++17, no allocation past setup.

#include <algorithm>
#include <cmath>
#include <string>
#include <vector>

namespace mc::cells::swing {

// A level that leans: its divisions' length in pulses, and the share of each pair at which its second starts.
struct Level {
  double len = 0;
  double share = .5;
};

// A bar as the swing reads it: its pulses, its beats (each its pulses) and the levels that lean (those at .5 left out).
struct Meter {
  double pulses = 0;
  std::vector<double> beats;
  std::vector<Level> levels;
  bool swings() const { return !levels.empty(); }
};

// A note value as written (`16n`, `8t`, `4n.`): its length in whole notes, or 0 (meter.ts noteValue).
inline double noteValue(const std::string& v) {
  size_t k = 0;
  long n = 0;
  while (k < v.size() && v[k] >= '0' && v[k] <= '9') n = n * 10 + (v[k++] - '0');
  if (k == 0 || n < 1) return 0;
  const std::string rest = v.substr(k);
  if (rest == "n") return 1.0 / n;
  if (rest == "n.") return 3.0 / (2.0 * n);
  if (rest == "t") return 2.0 / (3.0 * n);
  return 0;
}

// Where a node's children start, as shares of it: a pair's second at its level's share (held within .05 and .95), any
// other node even (decision 071: a swing leans pairs alone).
inline void knotsOf(int parts, const Level* lean, std::vector<double>& out) {
  out.clear();
  if (lean && parts == 2) {
    out = {0, std::min(.95, std::max(.05, lean->share)), 1};
    return;
  }
  for (int i = 0; i <= parts; i++) out.push_back(static_cast<double>(i) / parts);
}

// A value on a node's divisions, halved and halved again (meter.ts held).
inline bool heldAt(double v) {
  double x = v;
  for (int k = 0; k <= 6; k++, x *= 2)
    if (std::fabs(x - std::round(x)) < 1e-9) return true;
  return false;
}

// Where x within a beat of n pulses is played, through the beat's tree (meter.ts swungIn); `grid` the division it is a
// point of (a tap's step, a part of a step), or 0.
inline double swungIn(double x, double n, const std::vector<Level>& levels, double grid) {
  double finest = INFINITY;
  for (const Level& l : levels) finest = std::min(finest, l.len);
  auto whole = [](double q) { return std::fabs(q - std::round(q)) < 1e-9 && std::round(q) >= 1; };
  const bool g = grid > 0 && whole(n / grid);
  double from = 0, len = n, at = 0, span = n;
  std::vector<double> knots;
  for (int guard = 0; guard < 16; guard++) {
    const double q = len / finest;
    const long qi = std::lround(q);
    if (std::fabs(q - static_cast<double>(qi)) > 1e-9 || qi < 2) break;
    const long parts = qi == 2 || qi == 3 ? qi : qi % 3 == 0 ? 3 : qi % 2 == 0 ? 2 : qi;
    const double child = len / static_cast<double>(parts);
    const double rel = ((x - from) / len) * static_cast<double>(parts);
    if (g ? !whole(child / grid) : !heldAt(rel)) break;
    const Level* lean = nullptr;
    for (const Level& l : levels)
      if (std::fabs(l.len - child) < 1e-9) {
        lean = &l;
        break;
      }
    knotsOf(static_cast<int>(parts), lean, knots);
    const long k = std::min(parts - 1, std::max(0L, static_cast<long>(std::floor(rel + 1e-9))));
    from += static_cast<double>(k) * child;
    len = child;
    at += knots[k] * span;
    span *= knots[k + 1] - knots[k];
  }
  return at + ((x - from) / len) * span;
}

// Where a place p, in pulses from the first downbeat, is played under the swing (meter.ts swingAt): every beat and bar
// line where it is.
inline double swingAt(const Meter& m, double p, double grid = 0) {
  if (!m.swings()) return p;
  const double P = m.pulses;
  const double bar = std::floor(p / P + 1e-9);
  const double x = p - bar * P;
  double at = 0;
  size_t i = 0;
  while (i + 1 < m.beats.size() && at + m.beats[i] <= x + 1e-9) at += m.beats[i++];
  const double beat = i < m.beats.size() ? m.beats[i] : P;
  return bar * P + at + swungIn(x - at, beat, m.levels, grid);
}

// The finest level that leans, in pulses.
inline double finest(const Meter& m) {
  double f = INFINITY;
  for (const Level& l : m.levels) f = std::min(f, l.len);
  return f;
}

// A bar's knots on its finest leaning level, as written and as played, the bar's end the last (meter.ts swungKnots).
struct Knots {
  std::vector<double> written, swung;
};
inline Knots knotsOf(const Meter& m) {
  Knots k;
  const double grain = finest(m);
  if (!m.swings() || !(grain > 0)) return k;
  double at = 0;
  std::vector<double> beats = m.beats.empty() ? std::vector<double>{m.pulses} : m.beats;
  for (double beat : beats) {
    for (double x = 0; x < beat - 1e-9; x += grain) k.written.push_back(at + x);
    at += beat;
  }
  k.written.push_back(m.pulses);
  for (double w : k.written) k.swung.push_back(w >= m.pulses - 1e-9 ? m.pulses : swingAt(m, w));
  return k;
}

// A place read up through one braid and down another, both climbing by `span` a lap (lap.ts retime, over locate).
inline double retime(const std::vector<double>& from, const std::vector<double>& to, double y, double span) {
  const size_t n = from.size();
  const double lap = std::floor((y - from[0]) / span);
  const double r = y - lap * span;
  size_t k = 0;
  while (k + 1 < n && from[k + 1] <= r) k++;
  const double next = k + 1 < n ? from[k + 1] : from[0] + span;
  const double width = next - from[k];
  const double f = width > 0 ? (r - from[k]) / width : 0;
  const double near = to[k] + lap * span;
  return near + f * ((k + 1 < to.size() ? to[k + 1] : to[0] + span) - to[k]);
}

// Where a written place is played, continuous between the knots (meter.ts swungPlace).
inline double swungPlace(const Meter& m, const Knots& k, double w) {
  if (k.written.size() < 2) return w;
  const std::vector<double> from(k.written.begin(), k.written.end() - 1), to(k.swung.begin(), k.swung.end() - 1);
  return retime(from, to, w, m.pulses);
}

// A number as a fraction, its denominator at most 10,000 (realize.ts fraction).
inline void fraction(double x, long* num, long* den) {
  long h0 = 0, h1 = 1, k0 = 1, k1 = 0;
  double y = x;
  for (int i = 0; i < 32; i++) {
    const long a = static_cast<long>(std::floor(y + 1e-12));
    long t = h1;
    h1 = a * h1 + h0, h0 = t;
    t = k1;
    k1 = a * k1 + k0, k0 = t;
    if (k1 > 10000) {
      *num = h0, *den = k0;
      return;
    }
    if (std::fabs(x - static_cast<double>(h1) / static_cast<double>(k1)) < 1e-9) break;
    y = 1 / (y - static_cast<double>(a));
  }
  *num = h1, *den = k1;
}
inline long gcd(long a, long b) { return b == 0 ? a : gcd(b, a % b); }

// The division a note at step s, held `duration` steps, is a point of, in steps (realize.ts divisionOf).
inline double divisionOf(double s, double duration) {
  long a, b, c, d;
  fraction(s - std::floor(s), &a, &b);
  fraction(std::max(0.0, duration - std::floor(duration)), &c, &d);
  const long den = (b * d) / gcd(b, d);
  return static_cast<double>(gcd(gcd(a * (den / b), c * (den / d)), den)) / static_cast<double>(den);
}

// A tap of a swung meter (clocks.ts tapOf, clocking.ts swungTapMap and tapMap): its steps each `step` pulses, k a bar,
// placed through the swing; a place between them, a part of a step, through the swing as a division (`grid`, in tap
// steps) or continuously. Its places in pulses from the first downbeat.
struct Tap {
  Meter m;
  Knots knots;
  double step = 1;  // pulses a tap step
  long k = 0;       // tap steps a bar
  std::vector<double> positions;  // each tap step of a bar, played
  bool placed = false;  // the swing places its steps as its continuous map does (swungTapMap), else its steps ramp (tapMap)

  bool begin(const Meter& meter, double stepPulses) {
    m = meter;
    step = stepPulses;
    const double q = m.pulses / step;
    if (!(step > 0) || std::fabs(q - std::round(q)) > 1e-9) return false;
    k = std::lround(q);
    knots = knotsOf(m);
    positions.clear();
    for (long j = 0; j < k; j++) positions.push_back(swingAt(m, static_cast<double>(j) * step, step));
    placed = true;
    for (long j = 0; j < k; j++)
      if (std::fabs(swungPlace(m, knots, static_cast<double>(j) * step) - positions[j]) >= 1e-9) placed = false;
    return true;
  }
  // (a division the tree holds, the finest level halved or doubled: placed continuously; any other as a tap of it)
  double at(double w, double grid) const {
    const double kk = std::log2(grid / finest(m));
    return std::fabs(kk - std::round(kk)) < 1e-9 ? swungPlace(m, knots, w) : swingAt(m, w, grid);
  }
  // Tap step j (fractional), a division of `grid` tap steps (0: none): where it is played, in pulses.
  double place(double j, double grid = 0) const {
    const double n = std::floor(j);
    const double b = std::floor(n / static_cast<double>(k));
    const long i = static_cast<long>(n - b * static_cast<double>(k));
    const double pAt = positions[i];
    if (j == n) return b * m.pulses + pAt;
    const double pNext = i + 1 < k ? positions[i + 1] : m.pulses;
    if (!placed) return b * m.pulses + pAt + (j - n) * (pNext - pAt);
    const double w = static_cast<double>(i) * step + (j - n) * step;
    return b * m.pulses + (grid > 0 ? at(w, grid * step) : swungPlace(m, knots, w));
  }
};

}  // namespace mc::cells::swing
