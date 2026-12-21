#pragma once
#include <cmath>
#include <cstdint>
#include <cstdio>

// Tap-rhythm: a rhythm recovered from taps, the next generation of tap tempo. Pure: no host, no heap, no clock of
// its own (times are the caller's milliseconds).
//
// It watches a stream of taps, each on a channel (a pad, a drum, a region of a screen), and holds the shortest
// description of them (minimum description length, MDL): a grid (a step's length and phase, the off steps' swing, a
// drift of the tempo), a loop of steps on it, and for every channel and every step of the loop how likely a hit is
// there. Every hypothesis is priced in bits, the model's and the taps' given the model, and the cheapest wins:
//   - timing: each tap's distance from its step costs bits under a normal law whose width (the timing tolerance) is
//     fitted, so a coarse grid pays in timing and a fine one in empty steps to describe; a tap far off every step
//     is a stray, described on its own (STRAY_BITS, its step, its time in the step) and left out of the rest;
//   - the pattern: each loop step of each channel is coded adaptively (Krichevsky-Trofimov), its hits against its
//     misses, so a step struck every time and a step never struck cost almost nothing after a few rounds, a step
//     struck half the time costs a bit a round (a chance step, x? in cells), and a longer loop pays for its steps;
//     each channel may repeat within the loop (a hat every step, a snare every half bar, a kick over the bar), on
//     the period that divides the loop and describes it cheapest;
//   - priors, musical: a beat near 120 bpm (log-normal, TEMPO_OCTAVES wide), four or two steps a beat before three
//     or six (BEAT_BITS), loops of 8 or 16 steps first, then 32, 4, 12, 24, 1, 2, 6, then 3, 5, 7, 10, 14, 20, 28 (LOOP_BITS: a
//     channel repeating faster says so by its period, not the loop's);
//     a swing and a drift each cost their bits;
//   - against them, the null: the taps anywhere in the window (in time's order), at RESOLUTION_MS. The bits the
//     model saves over it, less the choice among the grids tried (SEARCH_BITS), are the evidence that the taps are
//     a rhythm at all: from LOCK_BITS on, the model is locked.
// The clock is recovered on every tap: the taps unwrapped onto steps from the newest back by a phase-locked loop
// (each tap's step from the grid so far, its error nudging the grid's phase and tempo), then the grid fitted by
// least squares over the window, recent taps weighing more (HALF_LIFE_MS), with a tempo drift where it pays.
//
// The host asks the model when steps fall (timeOf, stepAt), how likely a channel's hit is at a step (chance), and
// whether the player has stopped: missed() is the first step the model was sure of that no tap came to. From there a
// host plays the loop on (or from a step it is surer of, on time: wanted()); a tap takes it back. describe() writes
// the model as cells text: a tempo, a swing, and per channel a braid of hits, chance steps and rests (a euclid()
// where one is the same).
namespace mc::rhythm {

struct Tap {
  uint32_t at;      // ms
  uint8_t channel;  // < CHANNELS
};

// Bjorklund's algorithm as cells writes euclid(k, n): bit i of the result is step i.
// Lifted from yggi/cells src/engine/parser/generators.ts (bjorklund) @ 2ff0bc5.
inline uint32_t bjorklund(int k, int n) {
  if (k <= 0 || n <= 0 || n > 32) return 0;
  if (k >= n) return n == 32 ? 0xFFFFFFFFu : (1u << n) - 1;
  uint32_t ab[32], bb[32];  // groups as bit strings, a's then b's
  int al[32], bl[32];
  int na = k, nb = n - k;
  for (int i = 0; i < na; ++i) ab[i] = 1, al[i] = 1;
  for (int i = 0; i < nb; ++i) bb[i] = 0, bl[i] = 1;
  while (nb > 1) {
    const int m = na < nb ? na : nb;
    uint32_t pa[32], rb[32];
    int pl[32], rl[32], nr = 0;
    for (int i = 0; i < m; ++i) pa[i] = ab[i] | bb[i] << al[i], pl[i] = al[i] + bl[i];
    if (na > m)
      for (int i = m; i < na; ++i) rb[nr] = ab[i], rl[nr++] = al[i];
    else
      for (int i = m; i < nb; ++i) rb[nr] = bb[i], rl[nr++] = bl[i];
    for (int i = 0; i < m; ++i) ab[i] = pa[i], al[i] = pl[i];
    for (int i = 0; i < nr; ++i) bb[i] = rb[i], bl[i] = rl[i];
    na = m, nb = nr;
  }
  uint32_t out = 0;
  int at = 0;
  for (int i = 0; i < na; ++i) out |= ab[i] << at, at += al[i];
  for (int i = 0; i < nb; ++i) out |= bb[i] << at, at += bl[i];
  return out;
}
// euclid(k, n, shift): turned right by shift, as cells and Strudel turn it
inline uint32_t euclid(int k, int n, int shift) {
  const uint32_t p = bjorklund(k, n);
  uint32_t out = 0;
  for (int j = 0; j < n; ++j) {
    const int i = ((j - shift) % n + n) % n;
    if (p >> i & 1u) out |= 1u << j;
  }
  return out;
}

template <int CHANNELS = 4, int WINDOW = 64, int MAX_LOOP = 32>
class TapRhythm {
  static_assert(MAX_LOOP <= 32 && CHANNELS <= 8, "a loop is at most 32 steps, eight channels");

 public:
  // The grid's step: 55 ms (sixteenths at 270 bpm) to 1.5 s (a beat at 40 bpm)
  static constexpr float STEP_MIN_MS = 55.0f, STEP_MAX_MS = 1500.0f;
  // The window: the last WINDOW taps, SPAN_MS at most, cut at a silence of GAP_MS (a new phrase)
  static constexpr uint32_t SPAN_MS = 16000, GAP_MS = 3000;
  static constexpr float HALF_LIFE_MS = 8000.0f;  // a tap this old counts half
  static constexpr float RESOLUTION_MS = 4.0f;    // the precision a time is described at
  static constexpr float SIGMA_MIN_MS = 6.0f;     // the timing tolerance never fits tighter than this
  static constexpr float STRAY_BITS = 4.0f;       // a tap off the grid, beside its step and its time
  static constexpr float LOCK_BITS = 10.0f;       // bits saved over the null from which the taps are a rhythm
  static constexpr int MIN_TAPS = 4;
  static constexpr float TEMPO_BPM = 120.0f, TEMPO_OCTAVES = 1.0f;
  static constexpr float SWING_BITS = 3.0f, DRIFT_BITS = 3.0f;  // beside each one's precision
  // Naming the beat once the loop is found: the tempo prior narrower, hits on the beat beyond chance its evidence
  static constexpr float METER_OCTAVES = 0.7f, BEAT_EVIDENCE_BITS = 3.0f;
  static constexpr int CANDIDATES = 12;
  // The best of many grids was taken: the choice among them costs this (about log2 of the candidates and variants)
  static constexpr float SEARCH_BITS = 5.0f;
  // A channel repeating within the loop (its period a divisor of it) says which
  static constexpr float PERIOD_BITS = 1.0f;
  // the periods a channel may repeat on within a longer loop (1: may)
  static constexpr bool PERIODS[MAX_LOOP + 1] = {0, 1, 1, 1, 1, 0, 1, 0, 1, 0, 0, 0, 1, 0, 0, 0, 1};
  static constexpr int MAX_STEPS = 320;  // steps a window spans at most (SPAN_MS / STEP_MIN_MS)
  // A step the model is this sure of is wanted: passed late() without a tap, the player stopped
  static constexpr float SURE = 0.7f;

  // Priors in bits: steps a beat (index 1..8; 0: not a beat), steps a loop (index 1..32; 0: not a loop)
  static constexpr float BEAT_BITS[9] = {0, 2.0f, 2.0f, 2.5f, 1.5f, 0, 4.0f, 0, 4.0f};
  static constexpr float LOOP_BITS[33] = {0, 4.0f, 4.0f, 5.0f, 3.0f, 6.0f, 4.0f, 6.0f, 1.0f, 0, 6.0f, 0, 3.0f, 0, 7.0f, 0, 1.0f,
                                          0, 0,    0,    7.0f, 0,    0,    0,    3.0f, 0, 0,    0, 7.0f, 0, 0,    0, 2.0f};

  struct Model {
    bool locked = false;
    float step = 0;       // ms, the tempo at the latest tap
    uint32_t anchor = 0;  // when step 0 is struck: the loop's first step (the one), at or before the latest tap
    int loop = 0;         // steps
    int beat = 0;         // steps a beat
    float swing = 0;      // ms the odd steps come late
    float drift = 0;      // the step's change a step over the window (held from the latest tap on)
    float sigma = 0;      // the timing tolerance fitted, ms
    float bits = 0, null = 0;
    int taps = 0, strays = 0;
    uint8_t used = 0;               // channels in the window, a bit each
    float hit[CHANNELS][MAX_LOOP];  // the chance of a hit at each loop step
    float gain() const { return null - bits; }
    float bpm() const { return step > 0 && beat ? 60000.0f / (step * static_cast<float>(beat)) : 0; }
    int position(int32_t n) const {
      const int j = static_cast<int>(n % loop);
      return j < 0 ? j + loop : j;
    }
    // ms from the anchor to step n
    float offset(int32_t n) const { return static_cast<float>(n) * step + ((n & 1) ? swing : 0.0f); }
  };

  // The evidence the host asks for before the taps are a rhythm (LOCK_BITS by default; tools/tap_bench in voxcell
  // prints what each costs: at 10 a steady beat locks on its 6th or 7th tap, and random taps on one channel lock
  // 1 % of the time, on three never; at 12, 0.3 %)
  float lockBits = LOCK_BITS;

  void reset() {
    count_ = 0;
    model_ = Model{};
  }

  // A tap: the window takes it and the model is fitted again
  void tap(uint32_t at, uint8_t channel) {
    if (channel >= CHANNELS) channel = CHANNELS - 1;
    if (count_ == WINDOW) {
      for (int i = 1; i < WINDOW; ++i) taps_[i - 1] = taps_[i];
      --count_;
    }
    // (in time order: a tap a moment before the latest, as two fingers landing together come, slots in before it)
    int i = count_++;
    for (; i > 0 && static_cast<int32_t>(taps_[i - 1].at - at) > 0; --i) taps_[i] = taps_[i - 1];
    taps_[i] = {at, channel};
    fit();
  }

  const Model& model() const { return model_; }
  bool locked() const { return model_.locked; }
  uint32_t last() const { return count_ ? taps_[count_ - 1].at : 0; }

  // When step n (from the anchor) is struck
  uint32_t timeOf(int32_t n) const { return model_.anchor + static_cast<uint32_t>(static_cast<int32_t>(std::lround(model_.offset(n)))); }
  // The first step struck at or after t
  int32_t stepAt(uint32_t t) const {
    const float d = static_cast<float>(static_cast<int32_t>(t - model_.anchor));
    int32_t n = static_cast<int32_t>(std::floor(d / model_.step)) - 1;
    while (static_cast<int32_t>(timeOf(n) - t) < 0) ++n;
    return n;
  }
  // The chance of a hit of `channel` at step n
  float chance(int channel, int32_t n) const {
    if (!model_.locked || channel < 0 || channel >= CHANNELS || !(model_.used >> channel & 1u)) return 0;
    return model_.hit[channel][model_.position(n)];
  }
  // How sure the model is of a hit at step n, any channel
  float wanted(int32_t n) const {
    float most = 0;
    for (int c = 0; c < CHANNELS; ++c) most = std::fmax(most, chance(c, n));
    return most;
  }
  // How late a wanted step may be before it is missed: three sigmas, 30 ms to 0.45 of a step
  float late() const { return std::fmin(std::fmax(3.0f * model_.sigma, 30.0f), 0.45f * model_.step); }
  // The player stopped: the first step after the latest tap that the model wanted, passed late() ago without a tap;
  // INT32_MIN while none
  int32_t missed(uint32_t now) const {
    if (!model_.locked || !count_) return INT32_MIN;
    const uint32_t lateMs = static_cast<uint32_t>(late());
    for (int32_t n = stepAt(last() + lateMs + 1); static_cast<int32_t>(now - timeOf(n) - lateMs) >= 0; ++n)
      if (wanted(n) >= SURE) return n;
    return INT32_MIN;
  }
  // The player stopped playing one channel: the first step after its latest tap that the model wanted of it, passed
  // late() ago without a tap on it; INT32_MIN while none (or the channel has no tap in the window)
  int32_t missed(uint32_t now, int channel) const {
    if (!model_.locked || channel < 0 || channel >= CHANNELS) return INT32_MIN;
    int i = count_ - 1;
    while (i >= 0 && taps_[i].channel != channel) --i;
    if (i < 0) return INT32_MIN;
    const uint32_t lateMs = static_cast<uint32_t>(late());
    for (int32_t n = stepAt(taps_[i].at + lateMs + 1); static_cast<int32_t>(now - timeOf(n) - lateMs) >= 0; ++n)
      if (chance(channel, n) >= SURE) return n;
    return INT32_MIN;
  }
  // A tap taken back (the latest at `at` on `channel`: it turned out to be something else), the model fitted again
  void untap(uint32_t at, uint8_t channel) {
    for (int i = count_ - 1; i >= 0; --i)
      if (taps_[i].at == at && taps_[i].channel == channel) {
        for (int j = i + 1; j < count_; ++j) taps_[j - 1] = taps_[j];
        --count_;
        if (count_) fit();
        else model_ = Model{};
        return;
      }
  }

  // The model as cells text: a tempo, and a line per channel used, its braid over the loop from its first step
  // (names[c] the channel's line, "&c0" … when null). Returns the length written (snprintf's: may exceed `size`).
  int describe(char* out, int size, const char* const* names = nullptr) const {
    int w = 0;
#define MC_RHYTHM_PUT(...)                                                                                     \
  do {                                                                                                         \
    const int n_ = std::snprintf(out + (w < size ? w : size), static_cast<size_t>(w < size ? size - w : 0), __VA_ARGS__); \
    if (n_ > 0) w += n_;                                                                                       \
  } while (0)
    if (size > 0) out[0] = 0;
    if (!model_.locked) return 0;
    const Model& m = model_;
    const char* value = m.beat == 1 ? "4n" : m.beat == 2 ? "8n" : m.beat == 3 ? "8t" : m.beat == 4 ? "16n" : m.beat == 6 ? "16t" : "32n";
    MC_RHYTHM_PUT("&tempo step=%dbpm\n", static_cast<int>(std::lround(m.bpm())));
    if (m.swing > 0 && (m.beat == 2 || m.beat == 4)) {  // the second of each pair this far through it
      const float r = (m.step + m.swing) / (2.0f * m.step);
      MC_RHYTHM_PUT("&bar swing=%s:.%02d from bar &tempo\n", value, static_cast<int>(std::lround(r * 100.0f)));
    } else {
      MC_RHYTHM_PUT("&bar from bar &tempo\n");
    }
    for (int c = 0; c < CHANNELS; ++c) {
      if (!(m.used >> c & 1u)) continue;
      if (names && names[c]) MC_RHYTHM_PUT("%s step=%s", names[c], value);
      else MC_RHYTHM_PUT("&c%d step=%s", c, value);
      // all sure or never: a euclid() if one is the same
      bool plain = true;
      uint32_t bits = 0;
      int k = 0;
      for (int j = 0; j < m.loop; ++j) {
        const float q = m.hit[c][j];
        if (q > 0.25f && q < 0.75f) plain = false;
        if (q >= 0.5f) bits |= 1u << j, ++k;
      }
      int shift = -1;
      if (plain && k >= 2 && k < m.loop && m.loop >= 5)
        for (int r = 0; r < m.loop && shift < 0; ++r)
          if (euclid(k, m.loop, r) == bits) shift = r;
      if (shift == 0) MC_RHYTHM_PUT(" euclid(%d, %d)\n", k, m.loop);
      else if (shift > 0) MC_RHYTHM_PUT(" euclid(%d, %d, %d)\n", k, m.loop, shift);
      else {
        for (int j = 0; j < m.loop; ++j) {
          const float q = m.hit[c][j];
          if (q >= 0.75f) MC_RHYTHM_PUT(" 0");
          else if (q > 0.25f) MC_RHYTHM_PUT(" 0?%s", dropped(1.0f - q));
          else MC_RHYTHM_PUT(" ~");
        }
        MC_RHYTHM_PUT("\n");
      }
    }
#undef MC_RHYTHM_PUT
    return w;
  }

 private:
  static constexpr float LN2 = 0.6931472f;
  // x?p: dropped with chance p, as cells writes it (x? alone is a half)
  static const char* dropped(float p) {
    static const char* const P[] = {".1", ".2", ".3", ".4", "", ".6", ".7", ".8", ".9"};
    int i = static_cast<int>(std::lround(p * 10.0f)) - 1;
    i = i < 0 ? 0 : i > 8 ? 8 : i;
    return P[i];
  }
  // Krichevsky-Trofimov: the bits of a binary sequence of a hits and b misses, coded adaptively (counts may be weighted)
  static float kt(float a, float b) {
    if (a + b <= 0) return 0;
    static constexpr float LOG_PI = 1.1447299f;
    return (lgam(a + b + 1.0f) + LOG_PI - lgam(a + 0.5f) - lgam(b + 0.5f)) / LN2;
  }
  // ln Γ(x) for x > 0: raised past 6 by its recurrence, then Stirling's series (within 1e-6; libm's is slow on an MCU)
  static float lgam(float x) {
    float p = 1.0f;
    while (x < 6.0f) p *= x, x += 1.0f;
    const float r = 1.0f / x, r2 = r * r;
    return (x - 0.5f) * std::log(x) - x + 0.9189385f + r * (1.0f / 12.0f - r2 * (1.0f / 360.0f - r2 / 1260.0f)) - std::log(p);
  }
  static float tempoBits(float beatMs) {
    const float o = std::log2(60000.0f / beatMs / TEMPO_BPM) / TEMPO_OCTAVES;
    return 0.5f * o * o / LN2;
  }
  // The beat on a grid of `step`: the steps a beat the priors like best, from 40 to 240 bpm (even when swung); 0: none
  static int beatOf(float step, bool swung, float* bits) {
    int best = 0;
    *bits = 1e30f;
    for (int b = 1; b <= 8; ++b) {
      if (BEAT_BITS[b] <= 0 || (swung && (b & 1))) continue;
      const float beatMs = step * static_cast<float>(b);
      if (beatMs < 250.0f || beatMs > 1500.0f) continue;
      const float c = BEAT_BITS[b] + tempoBits(beatMs);
      if (c < *bits) *bits = c, best = b;
    }
    return best;
  }

  // One grid fitted to the window: its steps for every tap, its timing's cost
  struct Grid {
    float step = 0, phase = 0, swing = 0, drift = 0, sigma = 0;  // phase: where step 0 falls, ms from the latest tap
    float bits = 0;  // the timing, the strays, the parameters
    int32_t k[WINDOW];
    bool stray[WINDOW];
    int strays = 0;
    int32_t lo = 0, hi = 0;
    // where step k falls, ms from the latest tap
    float at(int32_t k) const {
      const float f = static_cast<float>(k);
      return phase + step * f + drift * f * f + ((k & 1) ? swing : 0.0f);
    }
  };

  void window() {
    // newest first back to a gap or the span
    n_ = 0;
    int from = count_ - 1;
    while (from > 0) {
      const uint32_t gap = taps_[from].at - taps_[from - 1].at;
      if (gap > GAP_MS || taps_[count_ - 1].at - taps_[from - 1].at > SPAN_MS) break;
      --from;
    }
    const uint32_t newest = taps_[count_ - 1].at;
    used_ = 0;
    for (int i = from; i < count_; ++i) {
      x_[n_] = -static_cast<float>(newest - taps_[i].at);
      w_[n_] = std::exp2(x_[n_] / HALF_LIFE_MS);
      c_[n_] = taps_[i].channel;
      used_ |= static_cast<uint8_t>(1u << c_[n_]);
      ++n_;
    }
    sumW_ = 0;
    for (int i = 0; i < n_; ++i) sumW_ += w_[i];
  }

  // Candidate steps: every gap of the window over 1..12, voted into a log histogram, its peaks
  int candidates(float* out) const {
    static constexpr int BINS = 240;
    static constexpr float LO = 5.78f, WIDTH = 0.02f;  // log2(55), 1.4 % a bin
    float hist[BINS] = {};
    for (int i = 0; i < n_; ++i)
      for (int j = i + 1; j < n_ && j <= i + 8; ++j) {
        const float d = x_[j] - x_[i];
        if (d < STEP_MIN_MS * 0.9f || d > 2000.0f) continue;
        for (int k = 1; k <= 12; ++k) {
          const float c = d / static_cast<float>(k);
          if (c < STEP_MIN_MS || c > STEP_MAX_MS) continue;
          const float b = (std::log2(c) - LO) / WIDTH;
          const int bi = static_cast<int>(b);
          if (bi < 0 || bi >= BINS - 1) continue;
          const float f = b - static_cast<float>(bi), v = w_[j] / static_cast<float>(k);
          hist[bi] += v * (1 - f), hist[bi + 1] += v * f;
        }
      }
    // the peaks, smoothed over a bin either side, strongest first
    float peak[CANDIDATES] = {};
    int n = 0;
    for (int b = 1; b < BINS - 1; ++b) {
      const float s = hist[b - 1] * 0.5f + hist[b] + hist[b + 1] * 0.5f;
      const float l = (b > 1 ? hist[b - 2] * 0.5f : 0) + hist[b - 1] + hist[b] * 0.5f;
      const float r = hist[b] * 0.5f + hist[b + 1] + (b < BINS - 2 ? hist[b + 2] * 0.5f : 0);
      if (s <= 0 || s < l || s < r) continue;
      if (n == CANDIDATES && peak[n - 1] >= s) continue;
      const float m = (hist[b - 1] * static_cast<float>(b - 1) + hist[b] * static_cast<float>(b) + hist[b + 1] * static_cast<float>(b + 1)) /
                      (hist[b - 1] + hist[b] + hist[b + 1]);
      int at = n < CANDIDATES ? n++ : CANDIDATES - 1;
      while (at > 0 && peak[at - 1] < s) peak[at] = peak[at - 1], out[at] = out[at - 1], --at;
      peak[at] = s, out[at] = std::exp2(LO + WIDTH * m);
    }
    return n;
  }

  // Weighted least squares by Gaussian elimination: s c = r, n unknowns; false when singular
  static bool solve(float (&s)[3][3], float (&r)[3], int n, float (&c)[3]) {
    for (int col = 0; col < n; ++col) {
      int p = col;
      for (int i = col + 1; i < n; ++i)
        if (std::fabs(s[i][col]) > std::fabs(s[p][col])) p = i;
      if (std::fabs(s[p][col]) < 1e-9f) return false;
      if (p != col) {
        for (int j = 0; j < n; ++j) {
          const float t = s[col][j];
          s[col][j] = s[p][j], s[p][j] = t;
        }
        const float t = r[col];
        r[col] = r[p], r[p] = t;
      }
      for (int i = col + 1; i < n; ++i) {
        const float f = s[i][col] / s[col][col];
        for (int j = col; j < n; ++j) s[i][j] -= f * s[col][j];
        r[i] -= f * r[col];
      }
    }
    for (int i = n - 1; i >= 0; --i) {
      float v = r[i];
      for (int j = i + 1; j < n; ++j) v -= s[i][j] * c[j];
      c[i] = v / s[i][i];
    }
    return true;
  }

  // The grid of step ~`step` that fits the window best, swung or straight, drifting or steady; false: none near
  bool fitGrid(float step, bool swung, bool drifting, Grid& g) const {
    // unwrapped from the newest back by a phase-locked loop: each tap's step from the grid so far, its error
    // pulling the grid's tempo (more the further back) and phase
    {
      float phase = 0, t = step;
      g.k[n_ - 1] = 0;
      for (int i = n_ - 2; i >= 0; --i) {
        const int32_t k = static_cast<int32_t>(std::lround((x_[i] - phase) / t));
        g.k[i] = k;
        if (k >= 0) continue;
        const float e = x_[i] - phase - t * static_cast<float>(k);
        if (std::fabs(e) > 0.3f * t) continue;  // a stray, likely: no pull
        t += 0.5f * e / static_cast<float>(k);
        phase += 0.1f * e;
      }
    }
    for (int i = 0; i < n_; ++i) g.stray[i] = false;
    g.phase = 0, g.step = step, g.swing = 0, g.drift = 0;
    float sigma = std::fmax(SIGMA_MIN_MS, 0.1f * step);
    const int params = drifting ? 3 : 2;
    for (int pass = 0; pass < 4; ++pass) {
      // least squares of (x - swing) on k, k² over the taps on the grid (k / 32: the sums stay in a float's range)
      float s[3][3] = {}, r[3] = {}, c[3] = {};
      for (int i = 0; i < n_; ++i) {
        if (g.stray[i]) continue;
        const float u = static_cast<float>(g.k[i]) / 32.0f, v[3] = {1.0f, u, u * u};
        const float y = x_[i] - ((g.k[i] & 1) ? g.swing : 0.0f);
        for (int a = 0; a < params; ++a) {
          for (int b = 0; b < params; ++b) s[a][b] += w_[i] * v[a] * v[b];
          r[a] += w_[i] * v[a] * y;
        }
      }
      if (solve(s, r, params, c)) g.phase = c[0], g.step = c[1] / 32.0f, g.drift = drifting ? c[2] / 1024.0f : 0.0f;
      if (!(g.step > step * 0.9f && g.step < step * 1.1f)) return false;
      if (swung) {  // the odd steps' mean residual against the even steps'
        float res[2] = {}, wr[2] = {};
        for (int i = 0; i < n_; ++i) {
          if (g.stray[i]) continue;
          const int p = g.k[i] & 1;
          const float f = static_cast<float>(g.k[i]);
          res[p] += w_[i] * (x_[i] - g.phase - g.step * f - g.drift * f * f), wr[p] += w_[i];
        }
        if (wr[0] <= 0 || wr[1] <= 0) return false;
        g.swing = res[1] / wr[1] - res[0] / wr[0];
        g.swing = std::fmax(-0.45f * g.step, std::fmin(0.45f * g.step, g.swing));
      }
      // each tap to its nearest step; the timing tolerance; the taps it can't explain cheaper than a stray's cost
      float e2 = 0, we = 0;
      for (int i = 0; i < n_; ++i) {
        int32_t k = g.k[i];
        float best = std::fabs(x_[i] - g.at(k));
        for (int32_t d = -1; d <= 1; d += 2) {
          const float e = std::fabs(x_[i] - g.at(g.k[i] + d));
          if (e < best) best = e, k = g.k[i] + d;
        }
        g.k[i] = k;
        if (!g.stray[i]) e2 += w_[i] * best * best, we += w_[i];
      }
      if (we > 0) sigma = std::fmax(SIGMA_MIN_MS, std::sqrt(e2 / we));
      const float strayAt = strayCost(g.step);
      for (int i = 0; i < n_; ++i) {
        const float e = x_[i] - g.at(g.k[i]);
        g.stray[i] = normalBits(e, sigma) > strayAt;
        // of a channel's two taps in one step, the further off is a stray (taps in time order: a few either side)
        for (int j = i > 6 ? i - 6 : 0; j < n_ && j <= i + 6 && !g.stray[i]; ++j)
          if (j != i && g.k[j] == g.k[i] && c_[j] == c_[i]) {
            const float ej = std::fabs(x_[j] - g.at(g.k[j]));
            if (ej < std::fabs(e) || (ej == std::fabs(e) && j < i)) g.stray[i] = true;
          }
      }
    }
    if (drifting && std::fabs(2.0f * g.drift * static_cast<float>(g.k[0])) > 0.25f * g.step) return false;
    g.sigma = sigma;
    // the bits: each tap on the grid by its error, each stray on its own, the parameters at their precision
    float bits = 0;
    g.strays = 0;
    g.lo = 0, g.hi = 0;
    bool any = false;
    for (int i = 0; i < n_; ++i) {
      if (g.stray[i]) {
        ++g.strays;
        continue;
      }
      bits += w_[i] * normalBits(x_[i] - g.at(g.k[i]), sigma);
      if (!any || g.k[i] < g.lo) g.lo = g.k[i];
      if (!any || g.k[i] > g.hi) g.hi = g.k[i];
      any = true;
    }
    if (!any || g.hi - g.lo + 1 > MAX_STEPS) return false;
    const float strayAt = strayCost(g.step) + std::log2(static_cast<float>(g.hi - g.lo + 1));
    for (int i = 0; i < n_; ++i)
      if (g.stray[i]) bits += w_[i] * strayAt;
    const float precision = 0.5f * std::log2(1.0f + sumW_);
    bits += static_cast<float>(params) * precision + (swung ? precision + SWING_BITS : 0.0f) + (drifting ? DRIFT_BITS : 0.0f);
    g.bits = bits;
    return true;
  }
  static float normalBits(float e, float sigma) { return e * e / (2.0f * sigma * sigma * LN2) + std::log2(sigma * 2.5066283f / RESOLUTION_MS); }
  float strayCost(float step) const { return STRAY_BITS + std::log2(step / RESOLUTION_MS) + channelBits_; }

  // Where the grid's taps fall: each step's channels struck (strays left out), and each step's weight
  void strike(const Grid& g) {
    const int span = g.hi - g.lo + 1;
    for (int s = 0; s < span; ++s) struck_[s] = 0, stepWeight_[s] = std::exp2(g.at(g.lo + s) / HALF_LIFE_MS);
    for (int i = 0; i < n_; ++i)
      if (!g.stray[i]) struck_[g.k[i] - g.lo] |= static_cast<uint8_t>(1u << c_[i]);
    for (int d = 0; d <= MAX_LOOP; ++d) foldedAt_[d] = false;
  }
  // Each channel's bits folded on a period of `d` steps (kept in folded_), and its chances into hit
  void fold(const Grid& g, int d, float (*hit)[MAX_LOOP] = nullptr) {
    if (foldedAt_[d] && !hit) return;
    foldedAt_[d] = true;
    float a[CHANNELS][MAX_LOOP] = {}, b[CHANNELS][MAX_LOOP] = {};
    const int span = g.hi - g.lo + 1;
    for (int s = 0; s < span; ++s) {
      const int32_t k = g.lo + s;
      const float w = stepWeight_[s];
      int j = static_cast<int>(k % d);
      j = j < 0 ? j + d : j;
      for (int c = 0; c < CHANNELS; ++c) {
        if (struck_[s] >> c & 1u) a[c][j] += w;
        else b[c][j] += w;
      }
    }
    for (int c = 0; c < CHANNELS; ++c) {
      if (!(used_ >> c & 1u)) continue;
      float bits = 0;
      for (int j = 0; j < d; ++j) {
        bits += kt(a[c][j], b[c][j]);
        if (hit) hit[c][j] = (a[c][j] + 0.5f) / (a[c][j] + b[c][j] + 1.0f);
      }
      folded_[c][d] = bits;
    }
  }
  // The bits of the pattern on a loop of `loop` steps: each channel on the period that divides the loop and
  // describes it cheapest (a hat on every step needs one step, a kick a bar), that period into period[c]
  float patternBits(const Grid& g, int loop, int* period) {
    float bits = 0;
    for (int c = 0; c < CHANNELS; ++c) {
      if (!(used_ >> c & 1u)) continue;
      float least = 1e30f;
      for (int d = 1; d <= loop; ++d) {
        if (loop % d || (d < loop && !PERIODS[d])) continue;
        fold(g, d);
        const float b = folded_[c][d] + (d < loop ? PERIOD_BITS : 0.0f);
        if (b < least) least = b, period[c] = d;
      }
      bits += least;
    }
    return bits;
  }

  void fit() {
    window();
    Model& m = model_;
    const Model before = m;
    m.taps = n_;
    m.used = used_;
    int channels = 0;
    for (int c = 0; c < CHANNELS; ++c) channels += used_ >> c & 1u;
    channelBits_ = std::log2(static_cast<float>(channels));
    // the null: the taps anywhere in the window, in any order but time's (so less the log of their orderings),
    // at RESOLUTION_MS, each on one of the channels used
    m.null = sumW_ * (std::log2(std::fmax(-x_[0], RESOLUTION_MS) / RESOLUTION_MS) + channelBits_) - std::lgamma(sumW_ + 1.0f) / LN2;
    if (n_ < 3) {
      m.locked = false;
      return;
    }
    float steps[CANDIDATES + 1];
    int n = candidates(steps);
    if (before.locked && before.step > 0) steps[n++] = before.step;
    float bestBits = 1e30f;
    int bestLoop = 0, bestBeat = 0;
    for (int ci = 0; ci < n; ++ci)
      for (int variant = 0; variant < 4; ++variant) {
        const bool swung = variant & 1, drifting = variant & 2;
        if (swung && steps[ci] > 400.0f) continue;
        if (drifting && n_ < 12) continue;
        if (!fitGrid(steps[ci], swung, drifting, grid_)) continue;
        const Grid& g = grid_;
        if (swung && std::fabs(g.swing) < 0.06f * g.step) continue;  // as good as straight
        float beatBits;
        const int beat = beatOf(g.step, swung, &beatBits);
        if (!beat) continue;
        if (g.bits + beatBits + 1.0f >= bestBits) continue;  // (no loop can make it the best)
        const int span = g.hi - g.lo + 1;
        strike(g);
        // every loop the window holds once at least
        for (int loop = 1; loop <= MAX_LOOP && loop <= span; ++loop) {
          if (LOOP_BITS[loop] <= 0 || (swung && (loop & 1))) continue;
          float bits = g.bits + beatBits + LOOP_BITS[loop];
          if (bits >= bestBits) continue;
          int period[CHANNELS] = {};
          bits += patternBits(g, loop, period);
          if (bits < bestBits) {
            bestBits = bits, best_ = g, bestLoop = loop, bestBeat = beat;
            for (int c = 0; c < CHANNELS; ++c) bestPeriod_[c] = period[c];
          }
        }
      }
    if (bestBits >= 1e29f) {
      m.locked = false;
      return;
    }
    m.bits = bestBits + SEARCH_BITS;
    m.locked = n_ >= MIN_TAPS && m.null - m.bits >= lockBits;
    if (!m.locked) return;
    const Grid& g = best_;
    const int L = bestLoop;
    float hit[CHANNELS][MAX_LOOP] = {};
    strike(g);
    for (int c = 0; c < CHANNELS; ++c) {  // each channel's chances over its period, repeated over the loop
      if (!(used_ >> c & 1u)) continue;
      float h[CHANNELS][MAX_LOOP];
      const int d = bestPeriod_[c] ? bestPeriod_[c] : L;
      fold(g, d, h);
      for (int j = 0; j < L; ++j) hit[c][j] = h[c][j % d];
    }
    // the one: the loop step most channels strike surely (the lower channels a little more), the step the phrase
    // began on a tie, the one before kept where the grid and loop are the same; a straight step when swung
    const auto pos = [L](int32_t k) {
      const int j = static_cast<int>(k % L);
      return j < 0 ? j + L : j;
    };
    int keep = -1;
    if (before.locked && before.loop == L && std::fabs(g.step - before.step) < 0.05f * before.step) {
      const float at = static_cast<float>(static_cast<int32_t>(before.anchor - last())) - g.phase;
      keep = pos(static_cast<int32_t>(std::lround(at / g.step)));
    }
    int first = -1;
    for (int i = 0; i < n_ && first < 0; ++i)
      if (!g.stray[i]) first = pos(g.k[i]);
    const int parity = g.swing < 0 ? 1 : 0;  // the late steps are the odd ones from the one
    int one = 0;
    float top = -1;
    for (int r = 0; r < L; ++r) {
      if (g.swing != 0 && (r & 1) != parity) continue;
      float s = 0;
      for (int c = 0; c < CHANNELS; ++c)
        if (used_ >> c & 1u) s += hit[c][r] * (1.0f + 0.25f * static_cast<float>(CHANNELS - c) / CHANNELS);
      s += (r == first ? 0.3f : 0.0f) + (r == keep ? 1.0f : 0.0f);
      if (s > top) top = s, one = r;
    }
    int32_t ka = 0;  // the latest one at or before the latest tap
    while (pos(ka) != one) --ka;
    m.step = g.step;  // the tempo at the latest tap (the drift's slope there is the step itself: k = 0)
    m.swing = std::fabs(g.swing);
    m.drift = g.drift;
    m.sigma = g.sigma;
    m.strays = g.strays;
    m.loop = L, m.beat = bestBeat;
    // the beat, named again from the pattern: of the steps a beat that divide the loop, the one whose beats the
    // hits fall on more than chance would put them there (a channel striking every step says nothing of the beat:
    // each channel weighs as it is sparse), beside a narrower tempo prior. (Only the tempo's name: no bits change.)
    {
      float weight[CHANNELS] = {}, total = 0;
      for (int c = 0; c < CHANNELS; ++c) {
        if (!(used_ >> c & 1u)) continue;
        int hits = 0;
        for (int j = 0; j < L; ++j) hits += hit[c][j] >= 0.5f;
        weight[c] = 1.0f - static_cast<float>(hits) / static_cast<float>(L);
        total += weight[c] * static_cast<float>(hits);
      }
      float bestScore = 1e30f;
      for (int b = 1; b <= 8; ++b) {
        if (BEAT_BITS[b] <= 0 || L % b || (g.swing != 0 && (b & 1))) continue;
        const float beatMs = g.step * static_cast<float>(b);
        if (beatMs < 250.0f || beatMs > 1500.0f) continue;
        float on = 0;
        for (int c = 0; c < CHANNELS; ++c)
          for (int j = 0; j < L; j += b) on += hit[c][(j + one) % L] >= 0.5f ? weight[c] : 0.0f;
        const float o = std::log2(60000.0f / beatMs / TEMPO_BPM) / METER_OCTAVES;
        const float salience = total > 0 ? on / total - 1.0f / static_cast<float>(b) : 0.0f;
        const float score = BEAT_BITS[b] + 0.5f * o * o / LN2 - BEAT_EVIDENCE_BITS * salience;
        if (score < bestScore) bestScore = score, m.beat = b;
      }
    }
    // (the anchor where a steady grid through the latest tap's tempo puts it: the drift is history)
    const float f = static_cast<float>(ka);
    m.anchor = last() + static_cast<uint32_t>(static_cast<int32_t>(std::lround(g.phase + g.step * f + ((ka & 1) ? g.swing : 0.0f))));
    for (int c = 0; c < CHANNELS; ++c)
      for (int j = 0; j < MAX_LOOP; ++j) m.hit[c][j] = j < L ? hit[c][(j + one) % L] : 0;
  }

  Tap taps_[WINDOW];
  int count_ = 0;
  // the window: times from the newest (<= 0), weights, channels
  float x_[WINDOW], w_[WINDOW], sumW_ = 0;
  uint8_t c_[WINDOW];
  int n_ = 0;
  uint8_t used_ = 0;
  float channelBits_ = 0;
  Model model_;
  // a fit's working space
  Grid grid_, best_;
  uint8_t struck_[MAX_STEPS];
  float stepWeight_[MAX_STEPS];
  float folded_[CHANNELS][MAX_LOOP + 1];
  bool foldedAt_[MAX_LOOP + 1] = {};
  int bestPeriod_[CHANNELS] = {};
};

}  // namespace mc::rhythm
