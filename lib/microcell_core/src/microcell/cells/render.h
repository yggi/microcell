// A voice of a parsed core played by keys (yggi/microcell#62, step 3): its notes as cells' renderer sounds them
// (render.ts createRenderer), so a key pressed here sounds as cells' live player sounds it. Profile 0: a built-in wave as
// band-limited tables (or a blend of two), a noise, a note's envelope and pitch shape, the voice's grit (crush=,
// distort=), its filters (lpf=, hpf=, bpf= and their Qs, fixed or moved by a note's tracks), its sends to an echo
// (delay=, delaytime=) and the reverb (room=), FM (fm=, ratio=, index=, five deep), the ladder and two-stage filters
// (ftype=), a compressor (compressor=), a key's velocity and pan=, and the mix's left channel.
//
// The numbers are `real`, double by default as cells' are (MC_CELLS_REAL=float for a board with a single-precision FPU).
// The tables are built once, the first time a wave is asked for, about 88 KB of floats each (22 KB in a board's
// 16 bits, its lower levels shorter, MC_CELLS_FAST).
//
// Lifted from yggi/cells src/engine/render.ts (Auto, waveOf, builtinTerms, blendWave, peakOf, tableFor, Echo, Reverb,
// Network, Shaper, Ladder, Compressor, distortion, crusher, gritOf, filtersOf, sendsOf, fmOf, swing, envelopeAt,
// schedule, pitchShape, the renderer's add, sound, filter and render), biquad.ts (Biquad), noise.ts (noise, grainOffset, grainKeyOf), seeded.ts (seeded) and
// realize.ts (chanceOf) @ v0.37.2; cells is MIT. microcell's devices/voxcell/src/cells_note.h was the first spike of it.
#pragma once

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <cstdio>
#include <functional>
#include <limits>
#include <map>
#include <memory>
#include <new>
#include <string>
#include <tuple>
#include <utility>
#include <vector>

#include "press.h"

#ifndef MC_CELLS_REAL
#define MC_CELLS_REAL double
#endif
// MC_CELLS_FAST=1: a board's build (a single-precision FPU, no time for double math a frame). A note's pitch and
// level, and a send's level, are read at each 32-frame block's two ends and drawn straight between them, each frame
// in float; FM keeps the exact path. Not bit-exact with cells: tools/cells_vectors measures how far (run.sh).
#ifndef MC_CELLS_FAST
#define MC_CELLS_FAST 0
#endif

// MC_CELLS_HOT_CODE: where a board puts the functions a frame runs (an S3 driving an RGB panel: IRAM_ATTR, since code
// read from flash through the cache waits behind the panel's PSRAM reads). Nothing elsewhere.
#ifndef MC_CELLS_HOT_CODE
#define MC_CELLS_HOT_CODE
#endif

#ifdef MC_CELLS_HOT_MALLOC
// A board's own place for what a frame reads (wave tables, delay lines): internal RAM where it has room
void* MC_CELLS_HOT_MALLOC(std::size_t bytes);
void MC_CELLS_HOT_FREE(void* p);
#endif

namespace mc::cells::render {

using real = MC_CELLS_REAL;

#ifdef MC_CELLS_PROFILE
// (a measurement: a press's time by its parts, on a host's clock; MC_CELLS_MARK(k) adds the time since the last mark to part k)
inline uint64_t (*profileClock)() = nullptr;
inline uint32_t profileUs[8] = {};
inline uint64_t profileAt = 0;
#define MC_CELLS_MARK(k)                                                                       \
  do {                                                                                         \
    if (::mc::cells::render::profileClock) {                                                   \
      const uint64_t t_ = ::mc::cells::render::profileClock();                                 \
      if ((k) >= 0) ::mc::cells::render::profileUs[(k)] += static_cast<uint32_t>(t_ - ::mc::cells::render::profileAt); \
      ::mc::cells::render::profileAt = t_;                                                     \
    }                                                                                          \
  } while (0)
#else
#define MC_CELLS_MARK(k) do {} while (0)
#endif

// What a frame reads, in a board's fastest memory when it says where (MC_CELLS_HOT_MALLOC, MC_CELLS_HOT_FREE: on an
// S3 driving an RGB panel from PSRAM, a read from PSRAM waits behind the panel's), else the heap's.
template <typename T>
struct Hot {
  using value_type = T;
  Hot() = default;
  template <typename U>
  Hot(const Hot<U>&) {}
  T* allocate(std::size_t n) {
#ifdef MC_CELLS_HOT_MALLOC
    void* p = MC_CELLS_HOT_MALLOC(n * sizeof(T));
#else
    void* p = std::malloc(n * sizeof(T));
#endif
    if (!p) throw std::bad_alloc();
    return static_cast<T*>(p);
  }
  void deallocate(T* p, std::size_t) {
#ifdef MC_CELLS_HOT_MALLOC
    MC_CELLS_HOT_FREE(p);
#else
    std::free(p);
#endif
  }
  template <typename U>
  bool operator==(const Hot<U>&) const { return true; }
  template <typename U>
  bool operator!=(const Hot<U>&) const { return false; }
};
template <typename T>
using HotVector = std::vector<T, Hot<T>>;

#if MC_CELLS_FAST
constexpr long BEND_CHUNK = 256;  // a bent note's frames between two steps found from its pitch line (fast build)
constexpr double FAST_TAIL = 2.8;  // a release's lengths a board plays (its time constant a third of one: e^-8.4)
#endif
constexpr int BLOCK = 32;           // frames between a filter's coefficients
constexpr double NOTE_PEAK = 0.35;  // a note's peak per unit of level
constexpr double NOISE_PEAK = 2.8;
constexpr double VOICE_GAIN = 0.4;  // a voice's own gain after its filters
constexpr double ARTICULATION = 0.9;
constexpr int TABLE = 2048;
constexpr int MOST_HARMONICS = TABLE / 2 - 1;
constexpr double NOTE_SLACK = 1e-6;
constexpr double NOISE_SECONDS = 4;
constexpr int QUANTUM = 128;  // the shortest echo, in frames
constexpr double SHARED_ECHO_TIME = 0.375, SHARED_ECHO_FEEDBACK = 0.35, OWN_ECHO_SEND = 0.3;
constexpr double PI_RAD = 3.14159265358979323846;
// The card's scale (render.ts CARD_SCALE, cells #359): what a card's postgain= of 1 hears, after everything.
constexpr double CARD_SCALE = 2.5;
// The sound card's master where a piece writes no card: its postgain= of .32 at the card's scale, Strudel's default
// gain (compiler/builtin.ts).
constexpr double BUILTIN_POSTGAIN = 0.32 * CARD_SCALE;

// ---- automation: a parameter's value over time, set, ramped or approaching a target (render.ts Auto)

class Auto {
 public:
  enum Kind : uint8_t { Set, Lin, Exp, Target };
  struct Event {
    double at, value;
    Kind kind;
    double tau = 0;
  };
  explicit Auto(double initial = 0) : initial_(initial), start_(initial) {}

  // How far past a frame a point may fall and still be on it (seconds): NOTE_SLACK frames at the render's rate.
  static double& slack() {
    static double s = NOTE_SLACK / 48000;
    return s;
  }
  // The note being laid now (a key's), if any: each cut says whose it was.
  static int& by() {
    static thread_local int b = 0;  // (an instrument may be begun on one core while another plays on the other)
    return b;
  }

  void cancel(double at) {
    cuts_.push_back({at, by()});
    size_t k = 0;
    while (k < events_.size() && events_[k].at < at) k++;
    if (k < events_.size()) {
      const Event n = events_[k];
      if ((n.kind == Lin || n.kind == Exp) && n.at >= at) {
        const double t0 = k ? events_[k - 1].at : 0;
        const double v0 = k ? events_[k - 1].value : initial_;
        const double x = n.at > t0 ? std::min(1.0, std::max(0.0, (at - t0) / (n.at - t0))) : 1;
        const double v = n.kind == Exp && v0 > 0 && n.value > 0 ? v0 * std::pow(n.value / v0, x) : v0 + (n.value - v0) * x;
        events_.resize(k);
        events_.push_back({at, v, n.kind});
      } else events_.resize(k);
    }
    if (j_ >= static_cast<long>(events_.size())) j_ = static_cast<long>(events_.size()) - 1;
  }
  void push(const Event& e) {
    size_t i = events_.size();
    while (i > 0 && events_[i - 1].at > e.at) i--;
    events_.insert(events_.begin() + static_cast<long>(i), e);
  }
  size_t cuts() const { return cutsBase_ + cuts_.size(); }

  // What lies behind let go (a host playing for hours: each turn and note adds events and cuts): the events passed
  // before `before` but the one in force, and the cuts before the `keepCuts`th (cuts() then; a key's close reads only
  // those made since it opened). Nothing it plays from `before` on changes.
  void forget(double before, size_t keepCuts) {
    long k = 0;
    while (k < j_ && events_[k].at < before) k++;
    if (k > 0) {
      events_.erase(events_.begin(), events_.begin() + k);
      j_ -= k;
    }
    const size_t c = std::min(cuts_.size(), keepCuts > cutsBase_ ? keepCuts - cutsBase_ : 0);
    if (c > 0) {
      cuts_.erase(cuts_.begin(), cuts_.begin() + static_cast<long>(c));
      cutsBase_ += c;
    }
  }

  // A key let go: what its note `me`, laid from `from` held, laid there, laid where its length `d` puts it (render.ts
  // Auto.close). `min` the shortest its envelope holds; < 0, a points track, which loses what it laid past its end.
  void close(int me, size_t since, double from, double d, double min) {
    double cut = std::numeric_limits<double>::infinity();
    for (size_t k = since > cutsBase_ ? since - cutsBase_ : 0; k < cuts_.size(); k++)
      if (cuts_[k].by != me && cuts_[k].at > from) cut = std::min(cut, cuts_[k].at);
    const double end = from + d;
    if (min < 0) {
      std::vector<Event> kept;
      for (const Event& e : events_)
        if (!(e.at > end && e.at < cut)) kept.push_back(e);
      events_ = kept;
    } else {
      const double open = from + HELD;
      long i = -1;
      for (size_t k = 0; k < events_.size(); k++)
        if (events_[k].kind == Set && std::fabs(events_[k].at - open) < 1e-6) i = static_cast<long>(k);
      if (i < 0) return;
      std::vector<Event> far{events_[i]};
      if (i + 1 < static_cast<long>(events_.size())) {
        const Event& next = events_[i + 1];
        if ((next.kind == Lin || next.kind == Exp) && next.at > open) far.push_back(next);
      }
      const double shift = open - (from + std::max(d, min));
      events_.erase(events_.begin() + i, events_.begin() + i + static_cast<long>(far.size()));
      const Event* prev = nullptr;
      Event prevE{};
      for (const Event& f : far) {
        Event e = f;
        e.at = f.at - shift;
        if (e.at < cut) push(e);
        else {
          if (prev && prevE.at < cut && f.kind != Set && e.at > prevE.at) {
            const double x = (cut - prevE.at) / (e.at - prevE.at);
            const double v = e.kind == Exp && prevE.value > 0 && e.value > 0 ? prevE.value * std::pow(e.value / prevE.value, x) : prevE.value + (e.value - prevE.value) * x;
            size_t k = 0;
            while (k < events_.size() && events_[k].at < cut) k++;
            events_.insert(events_.begin() + static_cast<long>(k), Event{cut, v, e.kind});
          }
          break;
        }
        prevE = e;
        prev = &prevE;
      }
    }
    if (j_ >= static_cast<long>(events_.size())) j_ = static_cast<long>(events_.size()) - 1;
  }

  // Each event's time in (from, to): where a track drawn straight between two reads would cut a corner.
  template <typename F>
  void eventsIn(double from, double to, F f) const {
    for (const Event& e : events_)
      if (e.at > from && e.at < to) f(e.at);
  }
  // Each glide to a target (kind Target) that starts in (from, to): its start and its time constant.
  template <typename F>
  void glidesIn(double from, double to, F f) const {
    for (const Event& e : events_)
      if (e.kind == Target && e.at > from && e.at < to) f(e.at, e.tau);
  }

  // Where its reading stands (at() moves it on), to read ahead and come back: all a copy of it would keep apart
  struct Cursor {
    long j;
    double start;
  };
  Cursor cursor() const { return {j_, start_}; }
  void seek(const Cursor& c) { j_ = c.j, start_ = c.start; }

  MC_CELLS_HOT_CODE double at(double t) {
    while (j_ + 1 < static_cast<long>(events_.size()) && events_[j_ + 1].at <= t + slack()) {
      const Event& next = events_[j_ + 1];
      const double before = j_ < 0 && next.kind != Set ? initial_ : segment(next.at);
      j_++;
      start_ = next.kind == Target ? before : next.value;
    }
    return segment(t);
  }

 private:
  MC_CELLS_HOT_CODE double segment(double t) const {
    const Event* e = j_ >= 0 && j_ < static_cast<long>(events_.size()) ? &events_[j_] : nullptr;
    const Event* n = j_ + 1 < static_cast<long>(events_.size()) ? &events_[j_ + 1] : nullptr;
    const double t0 = e ? e->at : 0;
    if (n && (n->kind == Lin || n->kind == Exp) && n->at > t0) {
      const double x = std::min(1.0, std::max(0.0, (t - t0) / (n->at - t0)));
      if (n->kind == Exp && start_ > 0 && n->value > 0) return start_ * std::pow(n->value / start_, x);
      return start_ + (n->value - start_) * x;
    }
    if (e && e->kind == Target) return e->value + (start_ - e->value) * std::exp(-(t - e->at) / std::max(1e-6, e->tau));
    return start_;
  }

  struct Cut {
    double at;
    int by;
  };
  std::vector<Event> events_;
  std::vector<Cut> cuts_;
  size_t cutsBase_ = 0;  // the cuts forgotten
  long j_ = -1;
  double initial_, start_;
};

// ---- wavetables (render.ts waveOf): a wave's harmonics up to 2^l in `tables[l]`, all scaled so the fullest peaks at 1

// (MC_CELLS_FAST: a table's samples in 16 bits, half the memory, so a board's waves fit its fastest RAM: noise ~-96 dB
// under the wave's peak; elsewhere floats, as cells' are)
#if MC_CELLS_FAST
using TableSample = int16_t;
// (twice the room a level needs at most: a wave is scaled so its fullest level peaks at 1, and a fewer harmonics of it
// can peak higher, a square's two by 8 %, clipped in 16 bits at 1)
constexpr float TABLE_UNIT = 2.0f / 32767;
inline TableSample toTable(double v) { return static_cast<TableSample>(std::lrint(std::min(2.0, std::max(-2.0, v)) * (32767 / 2.0))); }
#else
using TableSample = float;
constexpr float TABLE_UNIT = 1;
inline TableSample toTable(double v) { return static_cast<float>(v); }
#endif
inline float fromTable(TableSample v) { return static_cast<float>(v) * TABLE_UNIT; }

struct Wave {
  std::vector<HotVector<TableSample>> tables;
  // (MC_CELLS_FAST: a wave of one level, a sine, kept in float as well: FM reads it to drive a carrier thousands of Hz
  // across, where 16 bits' error is heard at -56 dB; 8 KB)
  std::vector<float> fine;
};

inline const std::vector<double>& sines() {
  static std::vector<double> s = [] {
    std::vector<double> v(TABLE);
    for (int i = 0; i < TABLE; i++) v[i] = std::sin(2 * PI_RAD * i / TABLE);
    return v;
  }();
  return s;
}

// What the tables and noises are worked out in. (MC_CELLS_FAST: in float, which a board's FPU does: in double, a function
// call an addition there, a wave took over a second and a noise four. They end in 16 bits, or 24 for a noise.)
#if MC_CELLS_FAST
using Work = float;
#else
using Work = double;
#endif
inline const std::vector<Work>& workSines() {
#if MC_CELLS_FAST
  static const std::vector<float> s(sines().begin(), sines().end());
  return s;
#else
  return sines();
#endif
}

// From cosine and sine terms (`real`, `imag`, by harmonic): a braid's own waveform (wave.h), or a built-in's, whose
// cosine terms are all 0. `whole`: every level a whole table, on a board too (a braid's steps put much of its sound in
// its upper harmonics, which a shorter table's straight lines between its samples blur to -60 dB).
inline Wave waveOf(const std::vector<double>& real, const std::vector<double>& imag, bool whole = false) {
  const auto& S = workSines();
  const int top = std::max(1, std::min(MOST_HARMONICS, static_cast<int>(std::max(real.size(), imag.size())) - 1));
  const int levels = static_cast<int>(std::ceil(std::log2(static_cast<double>(top)))) + 1;
  std::vector<std::vector<Work>> raw;
  // (a board's wave of sines alone is its own mirror: half of it summed)
  const bool odd = MC_CELLS_FAST && real.empty();
  for (int l = 0; l < levels; l++) {
    const int most = std::min(top, 1 << l);
    // (each level the last one's sums carried on: the same additions in the same order, half the work)
    std::vector<Work> t = l ? raw.back() : std::vector<Work>(TABLE, 0);
    for (int k = l ? std::min(top, 1 << (l - 1)) + 1 : 1; k <= most; k++) {
      const Work a = static_cast<Work>(k < static_cast<int>(real.size()) ? real[k] : 0);
      const Work b = static_cast<Work>(k < static_cast<int>(imag.size()) ? imag[k] : 0);
      if (!a && !b) continue;
      if (odd) {
        for (int i = 1, p = k; i < TABLE / 2; i++, p = (p + k) & (TABLE - 1)) t[i] += b * S[p];
        continue;
      }
      for (int i = 0; i < TABLE; i++) {
        const int p = static_cast<int>((static_cast<long>(k) * i) % TABLE);
        // (cos is sin a quarter on; a + b summed first, as cells sums it)
        t[i] += a * S[(p + TABLE / 4) % TABLE] + b * S[p];
      }
    }
    if (odd)
      for (int i = 1; i < TABLE / 2; i++) t[TABLE - i] = -t[i];
    raw.push_back(std::move(t));
  }
  double peak = 0;
  for (double v : raw.back()) peak = std::max(peak, std::fabs(v));
  const double scale = peak > 0 ? 1 / peak : 0;
  Wave w;
  for (size_t l = 0; l < raw.size(); l++) {
    // (a board's: a level of 2^l harmonics in 32 samples to its highest, 256 at least, every (TABLE / size)th of the
    // full table's, so the lower levels take a fraction of the memory (a sine, one level, whole: FM reads it closely); ahead of its samples, its size's bits)
    const int size = MC_CELLS_FAST && raw.size() > 1 && !whole ? std::min(TABLE, std::max(256, 32 << l)) : TABLE;
    int bits = 0;
    while ((1 << bits) < size) bits++;
    HotVector<TableSample> f(size + 1);
    f[0] = static_cast<TableSample>(bits);
    for (int i = 0; i < size; i++) f[i + 1] = toTable(raw[l][static_cast<size_t>(i) * (TABLE / size)] * scale);
    w.tables.push_back(std::move(f));
  }
  if (MC_CELLS_FAST && raw.size() == 1) {
    w.fine.resize(TABLE);
    for (int i = 0; i < TABLE; i++) w.fine[i] = static_cast<float>(raw[0][i] * scale);
  }
  return w;
}

inline Wave waveOf(const std::vector<double>& imag) { return waveOf(std::vector<double>(), imag); }

enum class Builtin : uint8_t { Sine, Triangle, Sawtooth, Square };

// A built-in wave's sine terms, as Web Audio's oscillators define them.
inline std::vector<double> builtinTerms(Builtin type) {
  const int n = type == Builtin::Sine ? 1 : MOST_HARMONICS;
  std::vector<double> imag(n + 1, 0.0);
  for (int k = 1; k <= n; k++)
    imag[k] = type == Builtin::Sine       ? 1
              : type == Builtin::Sawtooth ? (2 / (PI_RAD * k)) * (k % 2 ? 1 : -1)
              : type == Builtin::Square   ? (2 / (PI_RAD * k)) * (1 - (k % 2 ? -1 : 1))
                                          : (8 * std::sin(PI_RAD * k / 2)) / ((PI_RAD * k) * (PI_RAD * k));
  return imag;
}

// Made once, by the one thread that begins voices (Synth::begin makes every one its notes will read); another may play
// those made meanwhile.
inline const Wave& builtinWave(Builtin type) {
  static Wave made[4];
  static std::atomic<bool> ready[4] = {};
  const int i = static_cast<int>(type);
  if (!ready[i].load(std::memory_order_acquire)) made[i] = waveOf(builtinTerms(type)), ready[i].store(true, std::memory_order_release);
  return made[i];
}

// A wave's peak over one cycle, its sine terms summed.
inline double peakOf(Builtin type) {
  static double made[4] = {};
  static std::atomic<bool> ready[4] = {};  // (two threads that work one out at once say the same)
  if (ready[static_cast<int>(type)].load(std::memory_order_acquire)) return made[static_cast<int>(type)];
  const auto& S = workSines();
  const auto terms = builtinTerms(type);
  const std::vector<Work> imag(terms.begin(), terms.end());
  double peak = 0;
  for (int i = 0; i < (MC_CELLS_FAST ? TABLE / 2 : TABLE); i++) {  // (its second half mirrors the first)
    Work v = 0;
    for (size_t k = 1; k < imag.size(); k++)
      if (imag[k] != 0) v += imag[k] * S[(static_cast<long>(k) * i) % TABLE];
    peak = std::max(peak, static_cast<double>(std::fabs(v)));
  }
  if (!peak) peak = 1;
  made[static_cast<int>(type)] = peak;
  ready[static_cast<int>(type)].store(true, std::memory_order_release);
  return peak;
}

constexpr int BLEND_STEPS = 100;

// Two built-in waves crossfaded, the second's share `w`, each at its own peak (render.ts blendWave).
inline const Wave& blendWave(Builtin a, Builtin b, double w) {
  // (a list only ever added to, at its head: a note on one core may ask while an instrument is begun on the other)
  struct Made {
    int key;
    Wave wave;
    Made* next;
  };
  static std::atomic<Made*> made{nullptr};
  const int share = static_cast<int>(std::round(std::min(1.0, std::max(0.0, w)) * BLEND_STEPS));
  const int key = (static_cast<int>(a) * 4 + static_cast<int>(b)) * (BLEND_STEPS + 1) + share;
  for (const Made* m = made.load(std::memory_order_acquire); m; m = m->next)
    if (m->key == key) return m->wave;
  const auto x = builtinTerms(a), y = builtinTerms(b);
  const double px = peakOf(a), py = peakOf(b);
  const size_t n = std::max(x.size(), y.size());
  std::vector<double> imag(n, 0.0);
  const double s = static_cast<double>(share) / BLEND_STEPS;
  for (size_t k = 0; k < n; k++) imag[k] = ((1 - s) * (k < x.size() ? x[k] : 0)) / px + (s * (k < y.size() ? y[k] : 0)) / py;
  Made* const m = new Made{key, waveOf(imag), made.load(std::memory_order_relaxed)};
  while (!made.compare_exchange_weak(m->next, m, std::memory_order_release, std::memory_order_relaxed)) {}
  return m->wave;
}

// The fullest table whose harmonics all stay under the Nyquist frequency; null where none does.
inline const TableSample* tableFor(const Wave& w, double freq, double rate) {
  const double allowed = std::floor(rate / 2 / std::fabs(freq));
  if (!(allowed >= 1)) return nullptr;
  const int l = std::min(static_cast<int>(w.tables.size()) - 1, static_cast<int>(std::floor(std::log2(allowed))));
  return w.tables[l].data() + 1;
}
// A table's size as bits (its samples 1 << bits), kept just ahead of them
inline int tableBits(const TableSample* t) { return static_cast<int>(t[-1]); }

// ---- noise (noise.ts, seeded.ts, realize.ts chanceOf)

// mulberry32: numbers in [0, 1), the same for the same seed.
struct Seeded {
  uint32_t a;
  explicit Seeded(uint32_t seed) : a(seed) {}
  double next() { return static_cast<double>(bits()) / 4294967296.0; }
  uint32_t bits() {
    a += 0x6d2b79f5u;
    uint32_t t = (a ^ (a >> 15)) * (1u | a);
    t = (t + ((t ^ (t >> 7)) * (61u | t))) ^ t;
    return t ^ (t >> 14);
  }
};

// cyrb53: a number in [0, 1) from a text (ASCII: each byte a UTF-16 code unit).
inline double chanceOf(const std::string& text) {
  uint32_t h1 = 0xdeadbeefu, h2 = 0x41c6ce57u;
  for (unsigned char ch : text) {
    h1 = (h1 ^ ch) * 2654435761u;
    h2 = (h2 ^ ch) * 1597334677u;
  }
  h1 = ((h1 ^ (h1 >> 16)) * 2246822507u) ^ ((h2 ^ (h2 >> 13)) * 3266489909u);
  h2 = ((h2 ^ (h2 >> 16)) * 2246822507u) ^ ((h1 ^ (h1 >> 13)) * 3266489909u);
  return (static_cast<double>(h2) * 2097152.0 + static_cast<double>(h1 >> 11)) / 9007199254740992.0;
}

// Every noise made so far, kept. A device short of memory may clear it, from the thread that begins voices: a Synth keeps
// the one it plays, and the next that needs one makes it again.
using Noise = std::shared_ptr<const std::vector<float>>;
inline std::map<std::pair<int, double>, Noise>& noises() {
  static std::map<std::pair<int, double>, Noise> made;
  return made;
}
// NOISE_SECONDS of a colour (0 white, 1 pink, 2 brown) at a rate, made once.
inline Noise noise(int colour, double rate) {
  auto& made = noises();
  auto it = made.find({colour, rate});
  if (it != made.end()) return it->second;
  const size_t length = static_cast<size_t>(std::floor(rate * NOISE_SECONDS));
  std::vector<float> d(length);
  Seeded random(static_cast<uint32_t>(colour + 1));
  using W = Work;
  W b0 = 0, b1 = 0, b2 = 0, b3 = 0, b4 = 0, b5 = 0, b6 = 0, last = 0;
  for (size_t i = 0; i < length; i++) {
#if MC_CELLS_FAST
    const float w = static_cast<float>(random.bits()) * (2 / 4294967296.0f) - 1;
#else
    const double w = random.next() * 2 - 1;
#endif
    if (colour == 0) d[i] = static_cast<float>(w);
    else if (colour == 1) {
      b0 = W(0.99886) * b0 + w * W(0.0555179);
      b1 = W(0.99332) * b1 + w * W(0.0750759);
      b2 = W(0.969) * b2 + w * W(0.153852);
      b3 = W(0.8665) * b3 + w * W(0.3104856);
      b4 = W(0.55) * b4 + w * W(0.5329522);
      b5 = -W(0.7616) * b5 - w * W(0.016898);
      d[i] = static_cast<float>((b0 + b1 + b2 + b3 + b4 + b5 + b6 + w * W(0.5362)) * W(0.11));
      b6 = w * W(0.115926);
    } else {
      last = (last + W(0.02) * w) / W(1.02);
      d[i] = static_cast<float>(last * W(3.5));
    }
  }
  return made.emplace(std::make_pair(colour, rate), std::make_shared<const std::vector<float>>(std::move(d))).first->second;
}

// Where in the noise a note starts (seconds): from its seed, its place and its start.
inline double grainOffset(long seed, const std::string& place, double at) {
  return chanceOf(std::to_string(seed) + "|" + place + "|" + toFixed(at, 6) + "|grain") * NOISE_SECONDS;
}

// ---- filters and grit

// Web Audio's BiquadFilterNode (biquad.ts): a low- or high-pass reads its Q in dB, a band-pass and a peak linearly; a
// shelf takes its gain alone.
class Biquad {
 public:
  enum Type : uint8_t { Lowpass, Highpass, Bandpass, Lowshelf, Peaking, Highshelf };
  explicit Biquad(Type type) : type_(type) {}
  // `gain`: a shelf's or a peak's, in dB; 0, the sound goes through.
  void set(double freq, double q, double rate, double gain = 0) {
    if (type_ >= Lowshelf) return band(freq, q, rate, gain);
    // (a cutoff that holds still keeps its coefficients: the same numbers, without a cosine, a sine and a power)
    if (freq == freq_ && q == q_ && rate == rate_) return;
    freq_ = freq, q_ = q, rate_ = rate;
#if MC_CELLS_FAST
    // (in float: a moving cutoff sets these every block, and the S3 has no double cosine)
    const float f = std::min(std::max(static_cast<float>(freq), 1.0f), static_cast<float>(rate) / 2 - 1);
    const float w0 = 2 * static_cast<float>(PI_RAD) * f / static_cast<float>(rate);
    const float c = std::cos(w0), sn = std::sin(w0);
    const float alpha = type_ == Bandpass ? sn / (2 * std::max(static_cast<float>(q), 1e-4f)) : sn / (2 * std::pow(10.0f, static_cast<float>(q) / 20));
    const float a0 = 1 + alpha;
    a1_ = static_cast<real>(-2 * c / a0);
    a2_ = static_cast<real>((1 - alpha) / a0);
    const float b0 = (type_ == Bandpass ? alpha : type_ == Lowpass ? (1 - c) / 2 : (1 + c) / 2) / a0;
    b0_ = static_cast<real>(b0);
    b1_ = static_cast<real>((type_ == Bandpass ? 0 : type_ == Lowpass ? 1 - c : -(1 + c)) / a0);
    b2_ = type_ == Bandpass ? -b0_ : b0_;
#else
    const double f = std::min(std::max(freq, 1.0), rate / 2 - 1);
    const double w0 = 2 * PI_RAD * f / rate;
    const double c = std::cos(w0);
    const double alpha = type_ == Bandpass ? std::sin(w0) / (2 * std::max(q, 1e-4)) : std::sin(w0) / (2 * std::pow(10.0, q / 20));
    const double a0 = 1 + alpha;
    a1_ = static_cast<real>(-2 * c / a0);
    a2_ = static_cast<real>((1 - alpha) / a0);
    const double b0 = (type_ == Bandpass ? alpha : type_ == Lowpass ? (1 - c) / 2 : (1 + c) / 2) / a0;
    b0_ = static_cast<real>(b0);
    b1_ = static_cast<real>((type_ == Bandpass ? 0 : type_ == Lowpass ? 1 - c : -(1 + c)) / a0);
    b2_ = type_ == Bandpass ? -b0_ : b0_;
#endif
  }
  MC_CELLS_HOT_CODE real run(real x) {
    const real y = b0_ * x + z1_;
    z1_ = b1_ * x - a1_ * y + z2_;
    z2_ = b2_ * x - a2_ * y;
    return y;
  }

 private:
#if MC_CELLS_FAST
  using calc = float;  // (the S3 has no double cosine)
#else
  using calc = double;
#endif
  // An equalizer's band (biquad.ts): a peak, or a shelf, the two shelves one turned over (its cosine's sign).
  void band(double freq, double q, double rate, double gain) {
    if (freq == freq_ && q == q_ && rate == rate_ && gain == gain_) return;
    freq_ = freq, q_ = q, rate_ = rate, gain_ = gain;
    const calc f = std::min(std::max(static_cast<calc>(freq), calc(1)), static_cast<calc>(rate) / 2 - 1);
    const calc w0 = 2 * static_cast<calc>(PI_RAD) * f / static_cast<calc>(rate);
    const calc cos = std::cos(w0), sin = std::sin(w0);
    const calc A = std::pow(calc(10), static_cast<calc>(gain) / 40);
    if (type_ == Peaking) {
      const calc alpha = sin / (2 * std::max(static_cast<calc>(q), calc(1e-4)));
      const calc a0 = 1 + alpha / A;
      b0_ = static_cast<real>((1 + alpha * A) / a0);
      b1_ = a1_ = static_cast<real>(-2 * cos / a0);
      b2_ = static_cast<real>((1 - alpha * A) / a0);
      a2_ = static_cast<real>((1 - alpha / A) / a0);
      return;
    }
    const calc c = type_ == Lowshelf ? cos : -cos, turn = type_ == Lowshelf ? 1 : -1;
    const calc k = static_cast<calc>(std::sqrt(2.0)) * sin * std::sqrt(A);
    const calc a0 = A + 1 + (A - 1) * c + k;
    b0_ = static_cast<real>(A * (A + 1 - (A - 1) * c + k) / a0);
    b1_ = static_cast<real>(turn * 2 * A * (A - 1 - (A + 1) * c) / a0);
    b2_ = static_cast<real>(A * (A + 1 - (A - 1) * c - k) / a0);
    a1_ = static_cast<real>(turn * -2 * (A - 1 + (A + 1) * c) / a0);
    a2_ = static_cast<real>((A + 1 + (A - 1) * c - k) / a0);
  }
  double freq_ = NAN, q_ = NAN, rate_ = NAN, gain_ = NAN;
  Type type_;
  real b0_ = 1, b1_ = 0, b2_ = 0, a1_ = 0, a2_ = 0, z1_ = 0, z2_ = 0;
};

// A wave shaper's curve, as Web Audio's WaveShaperNode reads one.
class Shaper {
 public:
  explicit Shaper(std::vector<float> curve) : c_(std::move(curve)) {}
  MC_CELLS_HOT_CODE real run(real x) const {
    const real v = (static_cast<real>(c_.size() - 1) / 2) * (x + 1);
    if (!(v > 0)) return c_.front();
    if (v >= static_cast<real>(c_.size() - 1)) return c_.back();
    const size_t k = static_cast<size_t>(std::floor(v));
    const real f = v - static_cast<real>(k);
    return (1 - f) * c_[k] + f * c_[k + 1];
  }
  // distort=: Tone's Distortion curve, k = 100 x amount, 1024 points.
  static Shaper distortion(double amount) {
    const double k = amount * 100, deg = PI_RAD / 180;
    std::vector<float> c(1024);
    for (size_t i = 0; i < c.size(); i++) {
      const double x = static_cast<double>(i) / (c.size() - 1) * 2 - 1;
      c[i] = static_cast<float>(std::fabs(x) < 0.001 ? 0 : ((3 + k) * x * 20 * deg) / (PI_RAD + k * std::fabs(x)));
    }
    return Shaper(std::move(c));
  }
  // crush=: each sample rounded to 2^(bits - 1) levels a side, 4096 points.
  static Shaper crusher(double bits) {
    const double levels = std::pow(2.0, std::round(bits) - 1);
    std::vector<float> c(4096);
    for (size_t i = 0; i < c.size(); i++) c[i] = static_cast<float>(std::round((static_cast<double>(i) / (c.size() - 1) * 2 - 1) * levels) / levels);
    return Shaper(std::move(c));
  }

 private:
  std::vector<float> c_;
};

// A ladder low-pass (render.ts Ladder, decision 074 §5): four one-pole stages through a cheap tanh, the last fed back.
class Ladder {
 public:
  explicit Ladder(double drive) : drive_(std::min(2000.0, std::max(0.1, std::exp(drive)))) {}
  void set(double freq, double q, double rate) {
    cutoff_ = std::min(1.0, freq * 2 * PI_RAD / rate);
    k_ = std::min(8.0, q * 0.13);
    makeup_ = (1 / drive_) * std::min(1.75, 1 + k_);
  }
  MC_CELLS_HOT_CODE real run(real x) {
    auto tanh = [](double v) { return (v * (27 + v * v)) / (27 + 9 * v * v); };
    double* p = p_;
    const double out = p[3] * 0.360891 + p[4] * 0.41729 + p[5] * 0.177896 + p[6] * 0.0439725;
    p[6] = p[5];
    p[5] = p[4];
    p[4] = p[3];
    p[0] += (tanh(static_cast<double>(x) * drive_ - k_ * out) - tanh(p[0])) * cutoff_;
    p[1] += (tanh(p[0]) - tanh(p[1])) * cutoff_;
    p[2] += (tanh(p[1]) - tanh(p[2])) * cutoff_;
    p[3] += (tanh(p[2]) - tanh(p[3])) * cutoff_;
    return static_cast<real>(out * makeup_);
  }

 private:
  double drive_, cutoff_ = 0, k_ = 0, makeup_ = 1;
  double p_[7] = {};
};

// A feed-forward compressor (render.ts Compressor): a decoupled peak detector, a soft knee, Web Audio's make-up gain.
class Compressor {
 public:
  struct Settings {
    double threshold, ratio = 12, knee = 30, attack = 0.003, release = 0.25;
  };
  Compressor(const Settings& s, double rate) : s_(s) {
    attack_ = s.attack > 0 ? std::exp(-1 / (s.attack * rate)) : 0;
    release_ = s.release > 0 ? std::exp(-1 / (s.release * rate)) : 0;
    makeup_ = -0.6 * curve(0) + 0;
  }
  double curve(double db) const {
    const double over = db - s_.threshold;
    if (2 * over < -s_.knee) return 0;
    if (s_.knee > 0 && 2 * std::fabs(over) <= s_.knee) return ((1 / s_.ratio - 1) * (over + s_.knee / 2) * (over + s_.knee / 2)) / (2 * s_.knee);
    return s_.threshold + over / s_.ratio - db;
  }
  double next(double peak) {
    held_ = std::max(peak, release_ * held_ + (1 - release_) * peak);
    level_ = attack_ * level_ + (1 - attack_) * held_;
    const double g = curve(level_ > 1e-9 ? 20 * std::log10(level_) : -180) + makeup_;
    return g == 0 ? 1 : std::pow(10.0, g / 20);
  }

 private:
  Settings s_;
  double attack_, release_, makeup_, held_ = 0, level_ = 0;
};

// ---- returns: an echo, the reverb (one channel: the left's)

class Return {
 public:
  virtual ~Return() = default;
  real input[BLOCK] = {}, inputR[BLOCK] = {};  // (the right only where it was made stereo)
  // frames [from, to) of the block at `blockStart` into `out` (and the right into `outR`, where it is stereo), its
  // input cleared
  virtual void run(long from, long to, long blockStart, real* out, real* outR) = 0;
};

// A feedback delay heard wet: y[n] = z[n - D], z[n] = x[n] + feedback y[n], read between two frames.
class Echo : public Return {
 public:
  Echo(double time, double feedback, double rate, bool stereo = false) : feedback_(static_cast<real>(feedback)) {
    const double d = std::max(static_cast<double>(QUANTUM), time * rate);
    whole_ = static_cast<long>(std::floor(d));
    frac_ = static_cast<real>(d - static_cast<double>(whole_));
    line_.assign(static_cast<size_t>(whole_ + 2), 0);
    if (stereo) lineR_.assign(static_cast<size_t>(whole_ + 2), 0);
  }
  MC_CELLS_HOT_CODE void run(long from, long to, long blockStart, real* out, real* outR) override {
    const long size = whole_ + 2;
    const bool right = outR && !lineR_.empty();
    for (long f = from; f < to; f++) {
      const long i = f - blockStart;
      // (n - whole, a lap on: the line is whole + 2 long; wrapped by a comparison, as a board divides slowly)
      long a = n_ + 2, b = n_ + 1;
      if (a >= size) a -= size;
      if (b >= size) b -= size;
      const real y = line_[a] * (1 - frac_) + line_[b] * frac_;
      line_[n_] = input[i] + feedback_ * y;
      out[i] = y;
      input[i] = 0;
      if (right) {
        const real yr = lineR_[a] * (1 - frac_) + lineR_[b] * frac_;
        lineR_[n_] = inputR[i] + feedback_ * yr;
        outR[i] = yr;
        inputR[i] = 0;
      }
      if (++n_ == size) n_ = 0;
    }
  }

 private:
  real feedback_;
  long whole_ = 0, n_ = 0;
  real frac_ = 0;
  HotVector<real> line_, lineR_;
};

// A feedback delay network of eight lines mixed by a Hadamard matrix, scaled to the convolver's wet energy.
class Network {
 public:
  Network(const double* ms, double tau, double rate, double wet) {
    for (int k = 0; k < 8; k++) {
      const long l = std::max(1L, std::lround(ms[k] / 1000 * rate));
      lines_[k].assign(static_cast<size_t>(l), 0);
      line_[k] = lines_[k].data(), size_[k] = lines_[k].size();
      gains_[k] = static_cast<real>(std::exp(-static_cast<double>(l) / (tau * rate)));
    }
    // (its energy the same for every network of these lines: worked out once)
    static std::map<std::tuple<double, double, double>, double> known;
    double& energy = known[std::make_tuple(ms[0], tau, rate)];
    if (MC_CELLS_FAST && !(energy > 0)) energy = given(ms[0], rate);
    if (!(energy > 0)) energy = ring(tau, rate);
    scale_ = static_cast<real>(std::sqrt(wet / energy));
  }
  // The energy of its answer to one click, all of it played: 7.5 seconds of sound, over a second's work on an S3
  double ring(double tau, double rate) {
    double energy = 0;
    const real scale = scale_;
    scale_ = 1;
    const long frames = static_cast<long>(std::ceil(30 * tau * rate));
    for (long f = 0; f < frames; f++) {
      const double y = static_cast<double>(step(f == 0 ? 1 : 0));
      energy += y * y;
    }
    for (auto& l : lines_) std::fill(l.begin(), l.end(), 0);
    for (auto& a : at_) a = 0;
    scale_ = scale;
    return energy;
  }
  // The same as numbers, for the reverb's lines (known by their first) at the rates boards play at; 0: not known.
  // test/test_cells_voice holds them to ring().
  static double given(double line, double rate) {
    struct Known {
      double line, rate, energy;
    };
    static constexpr Known KNOWN[] = {
        {29.7, 24000, 16.2609176},
        {29.7, 44100, 16.3073297},
        {29.7, 48000, 16.3446306},
        {31.3, 24000, 16.6472084},
        {31.3, 44100, 16.6652411},
        {31.3, 48000, 16.685962},
    };
    for (const Known& k : KNOWN)
      if (k.line == line && k.rate == rate) return k.energy;
    return 0;
  }
  // (its lines are read through pointers into its own vectors: never copied)
  Network(const Network&) = delete;
  Network& operator=(const Network&) = delete;
  // A frame through the network: the matrix written out (its three stages of pairs, in render.ts's order), each line
  // read once through a pointer of its own.
  MC_CELLS_HOT_CODE real step(real x) {
    static constexpr real HALF_ROOT_HALF = static_cast<real>(1 / 1.4142135623730951 / 2);
    real out[8];
#pragma GCC unroll 8
    for (int k = 0; k < 8; k++) out[k] = line_[k][at_[k]] * gains_[k];
    real o0 = out[0], o1 = out[1], o2 = out[2], o3 = out[3], o4 = out[4], o5 = out[5], o6 = out[6], o7 = out[7], a, b;
#define MC_CELLS_PAIR(i, j) a = o##i, b = o##j, o##i = a + b, o##j = a - b
    MC_CELLS_PAIR(0, 1), MC_CELLS_PAIR(2, 3), MC_CELLS_PAIR(4, 5), MC_CELLS_PAIR(6, 7);
    MC_CELLS_PAIR(0, 2), MC_CELLS_PAIR(1, 3), MC_CELLS_PAIR(4, 6), MC_CELLS_PAIR(5, 7);
    MC_CELLS_PAIR(0, 4), MC_CELLS_PAIR(1, 5), MC_CELLS_PAIR(2, 6), MC_CELLS_PAIR(3, 7);
#undef MC_CELLS_PAIR
    const real o[8] = {o0, o1, o2, o3, o4, o5, o6, o7};
    real y = 0;
#pragma GCC unroll 4
    for (int k = 0; k < 8; k += 2) y += out[k], y -= out[k + 1];
#pragma GCC unroll 8
    for (int k = 0; k < 8; k++) {
      size_t at = at_[k];
      line_[k][at] = x + o[k] * HALF_ROOT_HALF;
      at_[k] = ++at == size_[k] ? 0 : at;
    }
    return y * scale_;
  }
  // `n` frames of `x` through it into `out`: step()'s, its lines read and written straight on up to where the first of
  // them comes round
  MC_CELLS_HOT_CODE void run(const real* __restrict x, real* __restrict out, size_t n) {
    static constexpr real HALF_ROOT_HALF = static_cast<real>(1 / 1.4142135623730951 / 2);
    while (n) {
      size_t m = n;
      for (int k = 0; k < 8; k++) m = std::min(m, size_[k] - at_[k]);
      // (each line's place a register of its own)
      real *p0 = line_[0] + at_[0], *p1 = line_[1] + at_[1], *p2 = line_[2] + at_[2], *p3 = line_[3] + at_[3];
      real *p4 = line_[4] + at_[4], *p5 = line_[5] + at_[5], *p6 = line_[6] + at_[6], *p7 = line_[7] + at_[7];
      const real* const g = gains_;
      for (size_t i = 0; i < m; i++) {
        real o0 = *p0 * g[0], o1 = *p1 * g[1], o2 = *p2 * g[2], o3 = *p3 * g[3], o4 = *p4 * g[4], o5 = *p5 * g[5], o6 = *p6 * g[6], o7 = *p7 * g[7], a;
#define MC_CELLS_PAIR(i, j) a = o##i, o##i = a + o##j, o##j = a - o##j
        MC_CELLS_PAIR(0, 1), MC_CELLS_PAIR(2, 3), MC_CELLS_PAIR(4, 5), MC_CELLS_PAIR(6, 7);
        real y = o1 + o3;  // (what is heard: each pair's difference)
        y += o5, y += o7;
        out[i] = y * scale_;
        MC_CELLS_PAIR(0, 2), MC_CELLS_PAIR(1, 3), MC_CELLS_PAIR(4, 6), MC_CELLS_PAIR(5, 7);
        MC_CELLS_PAIR(0, 4), MC_CELLS_PAIR(1, 5), MC_CELLS_PAIR(2, 6), MC_CELLS_PAIR(3, 7);
#undef MC_CELLS_PAIR
        const real in = x[i];
        *p0++ = in + o0 * HALF_ROOT_HALF, *p1++ = in + o1 * HALF_ROOT_HALF, *p2++ = in + o2 * HALF_ROOT_HALF, *p3++ = in + o3 * HALF_ROOT_HALF;
        *p4++ = in + o4 * HALF_ROOT_HALF, *p5++ = in + o5 * HALF_ROOT_HALF, *p6++ = in + o6 * HALF_ROOT_HALF, *p7++ = in + o7 * HALF_ROOT_HALF;
      }
      for (int k = 0; k < 8; k++) at_[k] = at_[k] + m == size_[k] ? 0 : at_[k] + m;
      x += m, out += m, n -= m;
    }
  }

 private:
  HotVector<real> lines_[8];
  real* line_[8] = {};
  size_t size_[8] = {};
  size_t at_[8] = {};
  real gains_[8] = {};
  real scale_ = 1;
};

// Tone's Reverb as Cell studio plays it: decay 2.8 s, pre-delay 10 ms, wet; a network on each side, the right one of
// lines of its own (made only where the voice is stereo).
class Reverb : public Return {
 public:
  explicit Reverb(double rate, bool stereo = false) : net_(LINES, TAU, rate, wet(rate)) {
    pre_.assign(static_cast<size_t>(std::max(1L, std::lround(0.01 * rate))), 0);
    if (stereo) {
      netR_ = std::make_unique<Network>(LINES_R, TAU, rate, wet(rate));
      preR_.assign(pre_.size(), 0);
    }
  }
  MC_CELLS_HOT_CODE void run(long from, long to, long blockStart, real* out, real* outR) override {
    const bool right = outR && netR_;
#if MC_CELLS_FAST
    if (!right) {  // (a block at a time: half of a frame's work is finding its place in eight lines)
      real x[BLOCK];
      const long i = from - blockStart, n = to - from;
      for (long j = 0; j < n; j++) {
        x[j] = pre_[n_], pre_[n_] = input[i + j], input[i + j] = 0;
        if (++n_ == pre_.size()) n_ = 0;
      }
      return net_.run(x, out + i, static_cast<size_t>(n));
    }
#endif
    for (long f = from; f < to; f++) {
      const long i = f - blockStart;
      const real x = pre_[n_];
      pre_[n_] = input[i];
      input[i] = 0;
      out[i] = net_.step(x);
      if (right) {
        const real xr = preR_[n_];
        preR_[n_] = inputR[i];
        inputR[i] = 0;
        outR[i] = netR_->step(xr);
      }
      if (++n_ == pre_.size()) n_ = 0;
    }
  }

 private:
  static double wet(double rate) { return 2.81 * rate * std::pow(10.0, -5.8) * std::pow(44100 / rate, 2); }
  static inline const double TAU = std::log(2.8 + 1) / std::log(200.0);
  static constexpr double LINES[8] = {29.7, 37.1, 41.1, 43.7, 53.3, 59.3, 61.7, 71.9};
  static constexpr double LINES_R[8] = {31.3, 35.9, 39.7, 47.1, 51.7, 57.1, 67.3, 73.3};
  Network net_;
  std::unique_ptr<Network> netR_;
  HotVector<real> pre_, preR_;
  size_t n_ = 0;
};

// ---- a voice played by keys

class Synth {
 public:
  // The voice its notes sound on, at `rate` frames a second. False where it can't (a parameter it doesn't read).
  // `stereo`: both channels rendered (render(out, outR, frames)); else the left alone, at half the work.
  bool begin(const VoiceSpec& spec, double rate = 48000, double master = BUILTIN_POSTGAIN, bool stereo = false) {
    spec_ = spec;
    master_ = master;
    stereo_ = stereo;
    rate_ = rate;
    if (Auto::slack() != NOTE_SLACK / rate) Auto::slack() = NOTE_SLACK / rate;  // (not written while another plays at the same rate)
    notes_.clear();
    returns_.clear();
    sends_.clear();
    grit_.clear();
    filters_.clear();
    bands_.clear();
    ring_.reset();
    turned_.clear();
    laid_.clear();
    position_ = 0;
    started_ = false;
    if (spec.noise()) noise_ = noise(spec.source - VoiceSpec::White, rate);
    else if (spec.braided) {
      own_ = waveOf(spec.real, spec.imag, true);
      wave_ = &own_;
    } else wave_ = &builtinWave(builtin(spec.source));
    for (const auto& m : spec.fm) builtinWave(builtin(m.source));  // (made now, not by its first note)
    // its grit: fewer bits, then distortion
    if (const double* c = spec.number("crush"); c && *c >= 1 && *c < 16) grit_.push_back(Shaper::crusher(*c));
    if (const double* d = spec.number("distort"); d && *d > 0) grit_.push_back(Shaper::distortion(*d));
    // its filters, each a cutoff and a Q from where it is written or starts moving
    struct F {
      const char *key, *q;
      Biquad::Type type;
      double from;
    };
    static const F FILTERS[3] = {{"lpf", "lpq", Biquad::Lowpass, 2000}, {"hpf", "hpq", Biquad::Highpass, 200}, {"bpf", "bpq", Biquad::Bandpass, 1000}};
    // (its compressor: compressor= its threshold turns it on)
    compressor_.reset();
    if (const double* th = spec.number("compressor")) {
      auto n = [&](const char* k, double d, double lo, double hi) {
        const double* v = spec.number(k);
        return std::min(hi, std::max(lo, v ? *v : d));
      };
      Compressor::Settings cs{*th, n("compressorRatio", 12, 1, 20), n("compressorKnee", 30, 0, 40), n("compressorAttack", 0.003, 0, 1), n("compressorRelease", 0.25, 0, 1)};
      compressor_ = std::make_unique<Compressor>(cs, rate);
    }
    const double* drive = spec.number("drive");
    for (const F& f : FILTERS) {
      if (!spec.number(f.key) && !spec.moves(f.key)) continue;
      Filter fl{f.key, f.q, Auto(start(f.key, f.from)), Auto(start(f.q, 1)), {}, {}, nullptr, nullptr, 0, 1, start(f.key, f.from)};
      // (how far it follows the note, lpkey=, and the note a mix's is played at, over the voice's own place in it)
      const std::string at(f.key, 2);
      if (const double* k = spec.number(at + "key")) fl.follows = *k;
      if (const double* k = spec.number(at + "keyed")) fl.keyed = *k;
      if (spec.model == VoiceSpec::Ladder && f.type == Biquad::Lowpass) {
        fl.ladderL = std::make_unique<Ladder>(drive ? *drive : 0.69);
        fl.ladderR = std::make_unique<Ladder>(drive ? *drive : 0.69);
      } else {
        const int stages = spec.model == VoiceSpec::Biquad24 ? 2 : 1;
        for (int k = 0; k < stages; k++) fl.left.emplace_back(f.type), fl.right.emplace_back(f.type);
      }
      filters_.push_back(std::move(fl));
    }
    // its equalizer (decision 156): a band where its gain is given
    struct B {
      const char *key, *hz, *q;
      Biquad::Type type;
      double at;
    };
    static const B BANDS[3] = {{"low", "lowf", nullptr, Biquad::Lowshelf, 200}, {"mid", "midf", "midq", Biquad::Peaking, 1000}, {"high", "highf", nullptr, Biquad::Highshelf, 4000}};
    for (const B& b : BANDS)
      if (spec.number(b.key) || spec.moves(b.key))
        bands_.push_back({b.key, b.hz, b.q, Auto(start(b.key, 0)), Auto(start(b.hz, b.at)), Auto(b.q ? start(b.q, 0.8) : 1), Biquad(b.type), Biquad(b.type)});
    // its sends: to its own echo (delaytime=) or the shared one (delay=), and to the reverb (room=)
    const double* time = spec.number("delaytime");
    if (time || spec.number("delay") || spec.moves("delay")) {
      const double* fb = spec.number("delayfeedback");
      const double feedback = fb ? *fb : SHARED_ECHO_FEEDBACK;
      returns_.push_back(time ? std::make_unique<Echo>(*time, feedback, rate, stereo) : std::make_unique<Echo>(SHARED_ECHO_TIME, SHARED_ECHO_FEEDBACK, rate, stereo));
      sends_.push_back({"delay", returns_.back().get(), Auto(start("delay", time ? OWN_ECHO_SEND : 0))});
    }
    if (spec.number("room") || spec.moves("room")) {
      returns_.push_back(std::make_unique<Reverb>(rate, stereo));
      sends_.push_back({"room", returns_.back().get(), Auto(start("room", 0))});
    }
    return true;
  }

  // Every note of it multiplied by another voice, sample by sample (`&a * &b`, decision 156); once begun, before a note.
  void multiply(const VoiceSpec& by) {
    ring_ = std::make_unique<Ring>();
    ring_->spec = by;
    ring_->ratio = by.freq / spec_.freq;
    if (by.noise()) ring_->noise = noise(by.source - VoiceSpec::White, rate_);
    else if (by.braided) ring_->own = waveOf(by.real, by.imag, true), ring_->wave = &ring_->own;
    else ring_->wave = &builtinWave(builtin(by.source));
    for (const auto& m : by.fm) builtinWave(builtin(m.source));
  }

  // A key's note (render.ts press, add): its gate held until `release`. Returns the key's number, for `release(key, at)`
  // (0: nothing sounds).
  int press(const Pressed& e) {
    const int me = ++keys_;
    MC_CELLS_MARK(-1);
    Auto::by() = me;
    closers_.clear();
    opens_.clear();
    const double size = std::max(std::fabs(e.gains[0]), std::fabs(e.gains[1]));
    if (!(size > 0)) return 0;
    const double level = e.gains[0] + e.gains[1] < 0 ? -size : size;
    // (its place from its gains, as the last press with the same gains placed it: a key's gains rarely move, and an
    // atan2, a cosine and a sine in double are a fifth of a press on a board without a double FPU)
    if (e.gains[0] != placedFor_[0] || e.gains[1] != placedFor_[1]) {
      const double x = ((4 / PI_RAD) * std::atan2(std::fabs(e.gains[1]), std::fabs(e.gains[0])) - 1 + 1) / 2 * (PI_RAD / 2);
      placedFor_[0] = e.gains[0], placedFor_[1] = e.gains[1];
      placed_[0] = std::cos(x), placed_[1] = std::sin(x);
    }
    const Adsr env = e.hasEnv ? e.env : Adsr{};
    const double dur = std::max(0.02, e.held ? e.dur : e.dur * ARTICULATION);
    Note n;
    n.key = me;
    n.at = e.at;
    n.start = std::max(0L, static_cast<long>(std::ceil(e.at * rate_ - NOTE_SLACK)));
    n.gateEnd = e.at + dur;
    n.end = n.gateEnd + env.release * 4 + 0.05;
    n.env = env;
    n.peak = NOTE_PEAK * level * (noise_ ? NOISE_PEAK : 1);
    n.left = placed_[0];
    n.right = placed_[1];
    MC_CELLS_MARK(3);  // its place: atan2, cos, sin
    n.freq = e.freq;
    if (const Track* p = e.param("pitch")) {
      n.semis = std::make_unique<Auto>(0);
      opened(e.held, e.at, *n.semis, *p, [&] { pitchShape(*n.semis, *p, e.at, dur); });
    }
    if (!e.bends.empty()) {
      // (cents from where it starts, render.ts cents: each bend set where it falls, or ramped to)
      n.cents = std::make_unique<Auto>(0);
      n.cents->push({e.at, 0, Auto::Set});
      for (const Pressed::Bend& b : e.bends) n.cents->push({b.at, b.cents, b.ramp ? Auto::Lin : Auto::Set});
    }
    if (e.level != 1 || !e.levels.empty()) {
      n.level = std::make_unique<Auto>(1);
      n.level->push({e.at, e.level, Auto::Set});
      // (each later one ramped to, or glided to over 4 ms: render.ts lvl)
      for (const Pressed::Level& l : e.levels) {
        Auto::Event x{l.at, l.level, l.ramp ? Auto::Lin : Auto::Target};
        if (!l.ramp) x.tau = 0.004;
        n.level->push(x);
      }
    }
    // (as render.ts does, the index is laid over the note's whole sound, release rings included: its hold is then
    // not where a key's let-go looks for it, so a held key's index holds through the release)
    if (!noise_ && !spec_.fm.empty()) n.fm = fmOf(spec_.fm, 0, e.freq, e.param("index"), e.held, e.at, n.end - e.at);
    if (spec_.blend)
      if (const Track* s = e.param("s"); s && s->kind == Track::Points && !s->points.empty())
        n.wave = &blendWave(builtin(spec_.source), builtin(spec_.to), s->points[0].value);
    MC_CELLS_MARK(0);  // the note: its pitch, level, index, wave
    const int by = e.held ? me : 0;
    for (auto& f : filters_) {
      const double moved = f.follows ? std::pow(e.freq / spec_.freq * f.keyed, f.follows) : 1;
      if (const Track* t = e.param(f.key)) opened(e.held, e.at, f.cutoff, *t, [&] { scheduled(f.cutoff, f.key, true, *t, e.at, dur, by, moved); });
      else if (f.follows) f.cutoff.cancel(e.at), f.cutoff.push({e.at, std::max(1.0, f.written * moved), Auto::Set});
      if (const Track* t = e.param(f.q)) opened(e.held, e.at, f.q_, *t, [&] { scheduled(f.q_, f.q, false, *t, e.at, dur, by); });
    }
    for (auto& b : bands_)
      for (const auto& [key, a] : {std::pair<const char*, Auto*>{b.key, &b.gain}, {b.hz, &b.freq}, {b.q, &b.q_}})
        if (const Track* t = key ? e.param(key) : nullptr) {
          Auto& on = *a;
          const char* k = key;
          opened(e.held, e.at, on, *t, [&] { scheduled(on, k, isFreq(k), *t, e.at, dur, by); });
        }
    MC_CELLS_MARK(1);  // its filters' tracks
    for (auto& sd : sends_)
      if (const Track* t = e.param(sd.key)) opened(e.held, e.at, sd.level, *t, [&] { scheduled(sd.level, sd.key, false, *t, e.at, dur, by); });
    if (noise_) n.grain = grainOf(spec_, e.at);
    if (ring_) {
      n.ring = std::make_unique<Ringing>();
      n.ring->freq = e.freq * ring_->ratio;
      if (ring_->noise) n.ring->grain = grainOf(ring_->spec, e.at), n.peak *= NOISE_PEAK;
      else n.ring->fm = fmOf(ring_->spec.fm, 0, n.ring->freq, nullptr, e.held, e.at, n.end - e.at);
    }
    MC_CELLS_MARK(2);  // its sends, its noise
    Auto::by() = 0;
    size_t i = notes_.size();
    while (i > 0 && notes_[i - 1].at > n.at) i--;
#if MC_CELLS_FAST
    fastCorners(n);
#endif
    MC_CELLS_MARK(4);  // its corners
    notes_.insert(notes_.begin() + static_cast<long>(i), std::move(n));
    if (e.held) {
      held_ = {e.at, me, env.release};
      holding_ = true;
    }
    MC_CELLS_MARK(5);  // into the notes
    started_ = true;
    return me;
  }

  // The key let go at `at` (render.ts release): its gate closes there, it rings out its release, its tracks are laid
  // with the length it was held.
  void release(double at) {
    if (!holding_) return;
    holding_ = false;
    const double d = std::max(0.0, std::max(at, static_cast<double>(position_) / rate_) - held_.at);
    for (auto& c : closers_) c(d);
    closers_.clear();
    opens_.clear();
    opens_.clear();
    for (auto& n : notes_)
      if (n.at == held_.at) {
        n.gateEnd = held_.at + std::max(0.02, d);
        n.end = n.gateEnd + n.env.release * 4 + 0.05;
      }
#if MC_CELLS_FAST
    for (auto& n : notes_) fastCorners(n);  // (its tracks closed: their corners where they now are)
#endif
  }

  // One of several keys held at once let go at `at` (cells' player holds up to KEYS a voice): the last key pressed as
  // `release(at)` lets it go; an earlier one's gate closes there and it rings out its release, its tracks as laid.
  void release(int key, double at) {
    if (holding_ && held_.id == key) return release(at);
    const double now = std::max(at, static_cast<double>(position_) / rate_);
    for (auto& n : notes_)
      if (n.key == key && n.gateEnd > now) {
        n.gateEnd = std::max(n.at + 0.02, now);
        n.end = n.gateEnd + n.env.release * 4 + 0.05;
#if MC_CELLS_FAST
        fastCorners(n);
#endif
      }
  }

  // The voice's knobs (decision 123), each its cell and the number written for it.
  const std::vector<std::pair<std::string, double>>& knobs() const { return spec_.knobs; }

  // A knob turned (render.ts knob): `cell` holds `value` from `at` seconds on (now, if that has passed) in place of the
  // number written: the note ringing then, if its track is points, laid again from there, and each note laid after it.
  // An envelope's peak takes it from the next note. False where `cell` isn't one of `knobs()`.
  bool knob(const std::string& cell, double value, double at) {
    if (!spec_.knob(cell) || !std::isfinite(value) || !std::isfinite(at)) return false;
    const double when = std::max(at, static_cast<double>(position_) / rate_);
    auto& turns = turned_[cell];
    turns.erase(std::remove_if(turns.begin(), turns.end(), [&](const Turn& x) { return x.at == when; }), turns.end());
    turns.push_back({when, value});
    std::stable_sort(turns.begin(), turns.end(), [](const Turn& a, const Turn& b) { return a.at < b.at; });
    // (this turn and each made before it for a later time, in order: turns hold by when, not by when made)
    const std::vector<Turn> now = turns;
    for (const Turn& x : now)
      if (x.at >= when) relay(cell, x.at);
    return true;
  }

  // What a host playing for hours lets go now and then (each note and turn adds to a voice's history): what lies more
  // than `keep` seconds behind of the knobs' turns, the notes laid on knobbed parameters and the tracks' events, but
  // what is in force there. Nothing it plays changes; cells' renderer, playing a window, never needs it.
  void forget(double keep = 2) {
    const double before = static_cast<double>(position_) / rate_ - keep;
    for (auto& [cell, turns] : turned_) {
      size_t k = 0;
      while (k + 1 < turns.size() && turns[k + 1].at < before) k++;
      turns.erase(turns.begin(), turns.begin() + static_cast<long>(k));
    }
    for (auto& [key, list] : laid_) {
      size_t k = 0;
      while (k + 1 < list.size() && list[k + 1]->at < before) k++;
      list.erase(list.begin(), list.begin() + static_cast<long>(k));
    }
    auto tidy = [&](Auto& a) {
      size_t keepCuts = a.cuts();
      for (const auto& o : opens_)
        if (o.first == &a) keepCuts = std::min(keepCuts, o.second);
      a.forget(before, keepCuts);
    };
    for (auto& f : filters_) tidy(f.cutoff), tidy(f.q_);
    for (auto& sd : sends_) tidy(sd.level);
    for (auto& n : notes_) {
      if (n.semis) tidy(*n.semis);
      if (n.cents) tidy(*n.cents);
      if (n.level) tidy(*n.level);
    }
  }

  // Every note's pitch bent by `semitones` from the next block (a host's pitch wheel; its tables stay the notes' own).
  // MC_CELLS_FAST alone; elsewhere nothing.
  void bend(double semitones) {
#if MC_CELLS_FAST
    bendRatio_ = static_cast<float>(std::exp2(semitones / 12));
#else
    (void)semitones;
#endif
  }

  // Key `key`'s notes at `gain` times their level from the next block, glided to over some 10 ms: a host's pressure on
  // a key held. MC_CELLS_FAST alone; elsewhere nothing (cells has no word for it).
  void swell(int key, float gain) {
#if MC_CELLS_FAST
    for (auto& n : notes_)
      if (n.key == key) n.swellTo = gain;
#else
    (void)key, (void)gain;
#endif
  }

  // The notes sounding now (held, or ringing out)
  size_t sounding() const { return notes_.size(); }

  // At most `most` notes sounding: the oldest of those let go beyond it faded out over `fade` seconds (a host that
  // moves many notes at once, as a key's change does, would otherwise play every tail on top of every new note).
  // MC_CELLS_FAST alone; elsewhere nothing (cells' renderer plays every tail).
  void choke(size_t most, double fade = 0.03) {
#if MC_CELLS_FAST
    if (notes_.size() <= most) return;
    const long f = position_, frames = std::max(1L, static_cast<long>(fade * rate_));
    const double now = static_cast<double>(f) / rate_;
    std::vector<Note*> gone;
    for (auto& n : notes_)
      if (n.gateEnd <= now && n.start < f && n.lastFrame > f + frames) gone.push_back(&n);
    std::sort(gone.begin(), gone.end(), [](const Note* a, const Note* b) { return a->gateEnd < b->gateEnd; });
    size_t over = notes_.size() - most;
    for (Note* n : gone) {
      if (!over) break;
      --over;
      n->chokeAt = f, n->chokeFrames = frames;
      applyChoke(*n);
    }
#else
    (void)most, (void)fade;
#endif
  }

  // The next `frames` frames of the mix's left channel, written to `out`.
  MC_CELLS_HOT_CODE void render(float* out, long frames) { render(out, nullptr, frames); }
  // The next `frames` frames, the left channel to `out` and the right to `outR` (begun stereo; else `outR` is left
  // as it is).
  MC_CELLS_HOT_CODE void render(float* out, float* outR, long frames) { render(out, outR, frames, nullptr, nullptr); }
  // The same, and what it records onto a tape (render.ts voiceBlock's records, both channels at the level each leaves
  // the voice, before the card's master and its sends) added into `recL` and `recR`, `frames` long; null records none.
  MC_CELLS_HOT_CODE void render(float* out, float* outR, long frames, double* recL, double* recR) {
    if (!stereo_) outR = nullptr;
    recL_ = recL, recR_ = recR;
    const long end = position_ + frames;
    for (long f = 0; f < frames; f++) out[f] = 0;
    if (outR)
      for (long f = 0; f < frames; f++) outR[f] = 0;
    real wet[BLOCK], wetR[BLOCK];
    for (long from = position_; from < end;) {
      const long blockStart = (from / BLOCK) * BLOCK;
      const long to = std::min(end, blockStart + BLOCK);
      if (started_) voiceBlock(out, outR, from, to, blockStart);
      for (auto& r : returns_) {
        r->run(from, to, blockStart, wet, outR ? wetR : nullptr);
        for (long f = from; f < to; f++) out[f - position_] += static_cast<float>(wet[f - blockStart]);
        if (outR)
          for (long f = from; f < to; f++) outR[f - position_] += static_cast<float>(wetR[f - blockStart]);
      }
      from = to;
    }
    position_ = end;
  }
  bool stereo() const { return stereo_; }

 private:
  struct Mod;
  struct Ringing;
  // A track drawn straight from `frame` on, `slope` a frame (MC_CELLS_FAST).
  struct Line {
    long frame;
    float value, slope;
  };
  struct Note {
    int key = 0;  // the key that pressed it
    long start = 0;
    double at = 0, end = 0, gateEnd = 0, peak = 0, left = 1, right = 1, freq = 0;
    Adsr env;
    const Wave* wave = nullptr;
    std::unique_ptr<Auto> semis, cents, level;  // (cents: its bends)
    std::unique_ptr<Mod> fm;
    std::unique_ptr<Ringing> ring;
    double phase = 0;
    long grain = 0;
    // (MC_CELLS_FAST: its table, for the pitch `tableHz`; its corners and last frame; its step as 32 bits of a lap)
    const TableSample* table = nullptr;
    double tableHz = -1;
    std::vector<long> corners;
    long lastFrame = 0;
    float inc = 0;
    uint32_t inc32 = 0, phase32 = 0;
    uint32_t incLow = 0, phaseLow = 0;  // (the step's and the phase's next 32 bits, carried once a span: a held note keeps its pitch for minutes)
    float envOff = 0, envGate = 0, envSlack = 0, envAttack = 0, envTau = 1, envRelTau = 1, envPeak = 0, envSustain = 0, envAtGate = 0;
    float envRise = 0, envFall = -1, envRelFall = -1;  // (its slopes as factors: a board divides in software)
    long chokeAt = -1, chokeFrames = 0;                // (choke: faded out from this frame over these)
    bool envDecays = false;
    std::vector<Line> semisLines, levelLines;
    size_t semisAt = 0, levelAt = 0;
    float swell = 1, swellStep = 0, swellTo = 1;  // (swell: its gain at a block's first frame, a frame's step, and where it goes)
  };
  // A filter of the voice: its cutoff and Q, and its stages for each channel (two biquads under 24db, a ladder for a
  // ladder low-pass); the right channel's only where a compressor reads both.
  struct Filter {
    const char *key, *q;
    Auto cutoff, q_;
    std::vector<Biquad> left, right;
    std::unique_ptr<Ladder> ladderL, ladderR;
    double follows = 0, keyed = 1, written = 0;  // (lpkey=: how far it follows the note, from the cutoff written)
  };
  // A band of its equalizer: its gain, where it turns and its Q (a peak's).
  struct Band {
    const char *key, *hz, *q;
    Auto gain, freq, q_;
    Biquad left, right;
  };
  // What a note is multiplied by, sample by sample (render.ts Multiplied, decision 156): another voice at its own pitch,
  // started with the note at phase 0.
  struct Ringing {
    double freq = 0, phase = 0;
    long grain = 0;
    std::unique_ptr<Mod> fm;
  };
  // The voice every note here is multiplied by: what it is, its wave or its noise, and its pitch over this one's.
  struct Ring {
    VoiceSpec spec;
    Wave own;
    const Wave* wave = nullptr;
    Noise noise;
    double ratio = 1;
  };
  struct Mod {
    const Wave* wave;
    double freq, index;
    std::unique_ptr<Auto> moving;
    std::unique_ptr<Mod> inner;
    double phase = 0;
  };
  struct Send {
    const char* key;
    Return* to;
    Auto level;
  };
  struct Held {
    double at;
    int id;
    double release;
  };
  struct Turn {
    double at, value;
  };
  // A note's track laid on a knobbed parameter: by the key that laid it (0: none held).
  struct Laid {
    Track track;
    double at, dur;
    int by;
    double moved = 1;  // how far its note moves it (lpkey=)
  };

  static Builtin builtin(VoiceSpec::Source s) {
    return s == VoiceSpec::Sine ? Builtin::Sine : s == VoiceSpec::Triangle ? Builtin::Triangle : s == VoiceSpec::Sawtooth ? Builtin::Sawtooth : Builtin::Square;
  }
  long grainOf(const VoiceSpec& s, double at) const {
    const std::string place = s.seeded ? "noise#" + std::to_string(s.seed) : !s.place.empty() ? s.place : s.name;
    return static_cast<long>(std::floor(grainOffset(s.seeded ? 0 : s.seed, place, at) * rate_));
  }
  double start(const char* key, double d) const {
    if (const double* v = spec_.number(key)) return *v;
    if (const double* lo = spec_.moves(key); lo && !std::isnan(*lo)) return *lo;
    return d;
  }

  // render.ts opened: a key's track laid, and closed again with the length it was held.
  template <typename Lay>
  void opened(bool held, double at, Auto& auto_, const Track& track, Lay lay) {
    if (!held) return lay();
    const size_t since = auto_.cuts();
    lay();
    const double min = track.kind == Track::Env ? track.env.attack + track.env.decay + 0.003 : -1;
    Auto* a = &auto_;
    const int me = keys_;
    closers_.push_back([a, me, since, min, at](double d) { a->close(me, since, at, d, min); });
    opens_.push_back({a, since});
  }

  // ---- knobs (render.ts ratioOf, scaledBy, scheduled, relayFrom, relay)

  // What a parameter's knobs multiply its track by at `t`: each one's value then over the number it was laid with.
  double ratioOf(const VoiceSpec::Knobbed& kb, double t) const {
    double r = 1;
    for (const std::string& f : kb.factors) {
      const double* w = spec_.knob(f);
      if (!w) continue;
      double value = *w;
      if (auto it = turned_.find(f); it != turned_.end())
        for (auto x = it->second.rbegin(); x != it->second.rend(); ++x)
          if (x->at <= t + 1e-9) {
            value = x->value;
            break;
          }
      const double laid = kb.unit ? (*w == 0 ? 1 : *w) : *w;
      if (value != laid) r = r * value / laid;
    }
    return r;
  }
  static Track scaledBy(const Track& given, const VoiceSpec::Knobbed& kb, double r) {
    if (kb.unit && given.unit.empty()) return given;
    Track t = kb.unit ? given.unit[0] : given;
    t.unit.clear();
    if (r == 1) return t;
    if (t.kind == Track::Points)
      for (auto& x : t.points) x.value = kb.lo + (x.value - kb.lo) * r;
    else t.peak = kb.lo + (t.peak - kb.lo) * r;
    return t;
  }
  static Track followedBy(Track t, double by) {
    if (by == 1) return t;
    for (auto& x : t.points) x.value *= by;
    t.from *= by, t.peak *= by;
    return t;
  }
  Auto* autoOf(const std::string& key) {
    for (auto& f : filters_) {
      if (key == f.key) return &f.cutoff;
      if (key == f.q) return &f.q_;
    }
    for (auto& b : bands_) {
      if (key == b.key) return &b.gain;
      if (key == b.hz) return &b.freq;
      if (b.q && key == b.q) return &b.q_;
    }
    for (auto& sd : sends_)
      if (key == sd.key) return &sd.level;
    return nullptr;
  }
  // What is heard on a log scale (render.ts IN_HZ): a ramp of it exponential, and never under 1 Hz.
  static bool isFreq(const std::string& key) { return key == "lpf" || key == "hpf" || key == "bpf" || key == "lowf" || key == "midf" || key == "highf"; }
  // A note's track laid on a parameter, the knobs turned on it applied, and kept for a turn while it rings.
  // `moved`: how far its note moves it (`lpkey=`).
  void scheduled(Auto& a, const std::string& key, bool freq, const Track& track, double at, double dur, int by, double moved = 1) {
    const VoiceSpec::Knobbed* kb = spec_.knobbedOf(key);
    if (!kb) return moved == 1 ? schedule(a, freq, track, at, dur) : schedule(a, freq, followedBy(track, moved), at, dur);
    auto& list = laid_[key];
    const double now = static_cast<double>(position_) / rate_;
    list.erase(std::remove_if(list.begin(), list.end(), [&](const std::shared_ptr<Laid>& x) { return !(x->at + x->dur >= now - 1 || x->at >= at); }), list.end());
    auto laid = std::make_shared<Laid>(Laid{track, at, dur, by, moved});
    list.push_back(laid);
    // (a key held: its length is its own once it is let go, for a turn after)
    if (by) closers_.push_back([laid](double d) { laid->dur = d; });
    // (in order of when: a note laid after the last one, as nearly every note is, is in order already, and a sort
    // that finds so still takes a buffer from the heap)
    if (list.size() > 1 && list[list.size() - 2]->at > list.back()->at)
      std::stable_sort(list.begin(), list.end(), [](const auto& x, const auto& y) { return x->at < y->at; });
    schedule(a, freq, followedBy(scaledBy(track, *kb, ratioOf(*kb, at)), moved), at, dur);
    // (a turn made before this note was laid that falls inside it reaches it there, as it would have reached it ringing)
    std::vector<double> inside;  // (empty, no allocation, unless a turn falls after it)
    for (const std::string& f : kb->factors)
      if (auto it = turned_.find(f); it != turned_.end())
        for (const Turn& x : it->second)
          if (x.at > at) inside.push_back(x.at);
    if (inside.empty()) return;
    std::sort(inside.begin(), inside.end());
    inside.erase(std::unique(inside.begin(), inside.end()), inside.end());
    for (double t : inside) relayFrom(a, freq, *kb, *laid, t);
  }
  // The rest of a note's points track laid again from a turn at `when`, at the knobs then.
  void relayFrom(Auto& a, bool freq, const VoiceSpec::Knobbed& kb, const Laid& note, double when) {
    if (note.track.kind != Track::Points) return;
    auto cut = [when](const Track& t) {
      if (t.kind != Track::Points) return t;
      Track c = t;
      c.points.clear();
      c.unit.clear();
      c.points.push_back({when, valueAt(t.points, when), false});
      for (const auto& x : t.points)
        if (x.at > when) c.points.push_back(x);
      return c;
    };
    Track track = cut(note.track);
    if (!note.track.unit.empty()) track.unit.push_back(cut(note.track.unit[0]));
    schedule(a, freq, followedBy(scaledBy(track, kb, ratioOf(kb, when)), note.moved), when, std::max(0.0, note.at + note.dur - when));
  }
  // A points track's value at a time: held, or along a ramp to the next point.
  static double valueAt(const std::vector<Track::Point>& points, double t) {
    size_t i = 0;
    while (i + 1 < points.size() && points[i + 1].at <= t) i++;
    const auto& a = points[i];
    if (i + 1 >= points.size() || !points[i + 1].ramp || t <= a.at) return a.value;
    const auto& b = points[i + 1];
    return a.value + (b.value - a.value) * (t - a.at) / std::max(1e-9, b.at - a.at);
  }
  // A knob's parameters laid again from a turn at `when`: the note in force there, if its track is points, and each after.
  void relay(const std::string& cell, double when) {
    for (const auto& kb : spec_.knobbed) {
      if (std::find(kb.factors.begin(), kb.factors.end(), cell) == kb.factors.end()) continue;
      Auto* a = autoOf(kb.key);
      auto it = laid_.find(kb.key);
      if (!a || it == laid_.end() || it->second.empty()) continue;
      const bool freq = isFreq(kb.key);
      std::shared_ptr<Laid> inForce;
      for (auto x = it->second.rbegin(); x != it->second.rend(); ++x)
        if ((*x)->at <= when) {
          inForce = *x;
          break;
        }
      // (each laid again as the note it is: a key's cuts are its own)
      if (inForce) {
        Auto::by() = inForce->by;
        relayFrom(*a, freq, kb, *inForce, when);
      }
      for (const auto& x : it->second)
        if (x->at > when) {
          Auto::by() = x->by;
          schedule(*a, freq, followedBy(scaledBy(x->track, kb, ratioOf(kb, x->at)), x->moved), x->at, x->dur);
        }
      Auto::by() = 0;
    }
  }

  // render.ts schedule: a track laid on a parameter for one note, exponential for a frequency.
  static void schedule(Auto& a, bool freq, const Track& t, double time, double dur) {
    auto v = [freq](double x) { return freq ? std::max(1.0, x) : x; };
    const Auto::Kind ramp = freq ? Auto::Exp : Auto::Lin;
    a.cancel(time);
    if (t.kind == Track::Points) {
      for (size_t i = 0; i < t.points.size(); i++) {
        const auto& x = t.points[i];
        if (!std::isfinite(x.at) || !std::isfinite(x.value)) continue;
        a.push({std::max(time, x.at), v(x.value), i > 0 && x.ramp ? ramp : Auto::Set});
      }
      return;
    }
    const auto& e = t.env;
    const double hold = t.from + (t.peak - t.from) * e.sustain;
    const double held = time + std::max(dur, e.attack + e.decay + 0.003);
    a.push({time, v(t.from), Auto::Set});
    a.push({time + std::max(0.001, e.attack), v(t.peak), ramp});
    a.push({time + std::max(0.002, e.attack + e.decay), v(hold), ramp});
    a.push({held, v(hold), Auto::Set});
    a.push({held + std::max(0.005, e.release), v(t.from), ramp});
  }

  // render.ts pitchShape: semitones over one note; with no attack it starts at its peak.
  static void pitchShape(Auto& a, const Track& t, double time, double dur) {
    if (t.kind == Track::Points) {
      for (size_t i = 0; i < t.points.size(); i++) {
        const auto& x = t.points[i];
        if (std::isfinite(x.at) && std::isfinite(x.value)) a.push({std::max(time, x.at), x.value, i > 0 && x.ramp ? Auto::Lin : Auto::Set});
      }
      return;
    }
    const auto& e = t.env;
    const double hold = t.from + (t.peak - t.from) * e.sustain;
    if (e.attack > 0) {
      a.push({time, t.from, Auto::Set});
      a.push({time + e.attack, t.peak, Auto::Lin});
    } else a.push({time, t.peak, Auto::Set});
    a.push({time + std::max(0.002, e.attack + e.decay), hold, Auto::Lin});
    const double end = time + std::max(dur, e.attack + e.decay + 0.003);
    a.push({end, hold, Auto::Set});
    if (hold != t.from) a.push({end + std::max(0.005, e.release), t.from, Auto::Lin});
  }

  // render.ts fmOf: the modulator `depth` deep, at `carrier` Hz times its ratio; the first one's index moved by the note.
  std::unique_ptr<Mod> fmOf(const std::vector<VoiceSpec::Modulator>& fm, size_t depth, double carrier, const Track* index, bool held, double at, double dur) {
    if (depth >= fm.size()) return nullptr;
    const auto& m = fm[depth];
    auto mod = std::make_unique<Mod>();
    mod->wave = &builtinWave(builtin(m.source));
    mod->freq = carrier * m.ratio;
    mod->index = m.index;
    if (index) {
      mod->moving = std::make_unique<Auto>(m.index);
      Auto* a = mod->moving.get();
      opened(held, at, *a, *index, [&] { schedule(*a, false, *index, at, dur); });
    }
    mod->inner = fmOf(fm, depth + 1, mod->freq, nullptr, held, at, dur);
    return mod;
  }

  // render.ts swing: how far a modulator swings its carrier now (Hz), its phase moved on a frame.
  static double swing(Mod& m, double t, double rate) {
    const double hz = m.freq + (m.inner ? swing(*m.inner, t, rate) : 0);
    const TableSample* table = tableFor(*m.wave, std::fabs(hz), rate);
    double y = 0;
    if (table) {
      const long N = 1L << tableBits(table);
      const double p = m.phase * static_cast<double>(N);
      const double i = std::floor(p);
      const double frac = p - i;
      const long k = static_cast<long>(i);
      const long k0 = ((k % N) + N) % N, k1 = (((k + 1) % N) + N) % N;
      const double s0 = m.wave->fine.empty() ? fromTable(table[k0]) : m.wave->fine[k0];
      const double s1 = m.wave->fine.empty() ? fromTable(table[k1]) : m.wave->fine[k1];
      y = s0 + (s1 - s0) * frac;
    }
    m.phase += hz / rate;
    m.phase -= std::floor(m.phase);
    return y * m.freq * (m.moving ? m.moving->at(t) : m.index);
  }

  // render.ts envelopeAt
  static double envelopeAt(const Note& n, double t) {
    auto open = [&](double w) {
      if (w < -Auto::slack()) return 0.0;
      const double u = std::max(0.0, w);
      if (u < n.env.attack) return n.peak * u / n.env.attack;
      const double s = n.peak * n.env.sustain;
      return n.env.decay > 0 ? s + (n.peak - s) * std::exp(-(u - n.env.attack) / (n.env.decay / 3)) : s;
    };
    if (t < n.gateEnd) return open(t - n.at);
    return open(n.gateEnd - n.at) * std::exp(-(t - n.gateEnd) / (std::max(n.env.release, 0.005) / 3));
  }

#if MC_CELLS_FAST
  // envelopeAt in float (the S3's FPU does floats alone: a double's exp runs far longer in software).
  // envelopeAt in float and in frames: `u` frames after the note's start (render.ts's open), and at frame `f`.
  MC_CELLS_HOT_CODE static float fastOpen(const Note& n, float u) {
    if (u < -n.envSlack) return 0.0f;
    u = std::max(0.0f, u);
    if (u < n.envAttack) return n.envRise * u;
    return n.envDecays ? n.envSustain + (n.envPeak - n.envSustain) * std::exp((u - n.envAttack) * n.envFall) : n.envSustain;
  }
  // A choked note's envelope: from what it plays at chokeAt, down 60 dB over chokeFrames, and over
  static void applyChoke(Note& n) {
    n.envAtGate = fastEnvelopeAt(n, n.chokeAt);
    n.envGate = static_cast<float>(n.chokeAt - n.start);
    n.envRelFall = -7.0f / static_cast<float>(n.chokeFrames);
    n.lastFrame = std::min(n.lastFrame, n.chokeAt + n.chokeFrames);
    if (!std::binary_search(n.corners.begin(), n.corners.end(), n.chokeAt))
      n.corners.insert(std::upper_bound(n.corners.begin(), n.corners.end(), n.chokeAt), n.chokeAt);
  }
  MC_CELLS_HOT_CODE static float fastEnvelopeAt(const Note& n, long f) {
    const float since = static_cast<float>(f - n.start);  // (frames since its first: exact in a float for 5 minutes)
    if (since < n.envGate) return fastOpen(n, since + n.envOff);
    return n.envAtGate * std::exp((since - n.envGate) * n.envRelFall);
  }
  // A line's value at frame `f`: the one of `lines` it falls in (`at`, the one it was in last, moves on).
  MC_CELLS_HOT_CODE static float lineAt(const std::vector<Line>& lines, size_t* at, long f) {
    while (*at + 1 < lines.size() && lines[*at + 1].frame <= f) ++*at;
    const Line& l = lines[*at];
    return l.value + l.slope * static_cast<float>(f - l.frame);
  }

  // A note's frames where a span drawn straight would cut a corner: its attack's peak, its gate's end, and each event
  // of its pitch's and level's tracks; and its last frame. Found when it is pressed and when it is let go (what moves
  // its tracks), so a block reads them as frames, with no double.
  void fastCorners(Note& n) const {
    auto frameOf = [&](double t) { return static_cast<long>(std::ceil(t * rate_ - 1e-9)); };
    n.corners.clear();
    auto add = [&](double t) { n.corners.push_back(frameOf(t)); };
    add(n.at + n.env.attack);
    add(n.gateEnd);
    const double inf = std::numeric_limits<double>::infinity();
    if (n.semis) n.semis->eventsIn(-inf, inf, add);
    if (n.cents) n.cents->eventsIn(-inf, inf, add);
    if (n.level) {
      n.level->eventsIn(-inf, inf, add);
      // (a glide to a level, e^-x, drawn straight between corners close where it bends most: each span short enough
      // that its chord is within ~-70 dB of the curve, h^2/8 e^-x <= 3e-4, till it has settled, 10 of its lengths)
      n.level->glidesIn(-inf, inf, [&](double at, double tau) {
        for (double x = 0; x < 10;) {
          x += std::max(0.049 * std::exp(x / 2), 1 / (tau * rate_));
          add(at + x * tau);
        }
      });
    }
    std::sort(n.corners.begin(), n.corners.end());
    // (its release cut where it has fallen ~73 dB, 2.8 of its lengths, not cells' 4: inaudible, a third less to play)
    n.lastFrame = static_cast<long>(std::ceil(std::min(n.end, n.gateEnd + n.env.release * FAST_TAIL + 0.05) * rate_));
    // (its envelope in frames from its first, in float: a span reads it with no double)
    const double r = rate_;
    // (the note's first frame past its start, in frames: what its envelope has run by then)
    n.envOff = static_cast<float>(static_cast<double>(n.start) - n.at * r);
    n.envGate = static_cast<float>(n.gateEnd * r - static_cast<double>(n.start));
    n.envSlack = static_cast<float>(Auto::slack() * r);
    n.envAttack = static_cast<float>(n.env.attack * r);
    n.envTau = static_cast<float>(n.env.decay * r / 3);
    n.envRelTau = static_cast<float>(std::max(n.env.release, 0.005) * r / 3);
    n.envPeak = static_cast<float>(n.peak);
    n.envRise = n.envAttack > 0 ? n.envPeak / n.envAttack : 0.0f;
    n.envFall = -1 / n.envTau;
    n.envRelFall = -1 / n.envRelTau;
    n.envSustain = static_cast<float>(n.peak * n.env.sustain);
    n.envDecays = n.env.decay > 0;
    n.envAtGate = fastOpen(n, n.envGate + n.envOff);
    if (n.chokeAt >= 0) applyChoke(n);
    // (its pitch and level as straight lines between its corners, read ahead on their tracks and their reading put
    // back where it stood, so it moves on as it did: not read from a copy, whose events are allocations)
    auto lines = [&](Auto* track, std::vector<Line>* out) {
      out->clear();
      if (!track) return;
      Auto& copy = *track;
      const Auto::Cursor stood = copy.cursor();
      std::vector<long> bounds{n.start};
      for (long c : n.corners)
        if (c > bounds.back() && c < n.lastFrame) bounds.push_back(c);
      bounds.push_back(std::max(n.lastFrame, bounds.back() + 1));
      for (size_t i = 0; i + 1 < bounds.size(); i++) {
        const long a = bounds[i], b = bounds[i + 1];
        const double va = copy.at(static_cast<double>(a) / r), vb = b - a > 1 ? copy.at(static_cast<double>(b - 1) / r) : va;
        out->push_back({a, static_cast<float>(va), b - a > 1 ? static_cast<float>((vb - va) / static_cast<double>(b - 1 - a)) : 0.0f});
      }
      copy.seek(stood);
    };
    lines(n.semis.get(), &n.semisLines);
    if (n.cents) {
      // (its bends in semitones on the same corners, added to its shape's: one line of pitch)
      std::vector<Line> bent;
      lines(n.cents.get(), &bent);
      if (n.semisLines.empty())
        for (Line& x : bent) x.value /= 100, x.slope /= 100;
      else
        for (size_t i = 0; i < bent.size() && i < n.semisLines.size(); i++) bent[i].value = n.semisLines[i].value + bent[i].value / 100, bent[i].slope = n.semisLines[i].slope + bent[i].slope / 100;
      n.semisLines.swap(bent);
    }
    lines(n.level.get(), &n.levelLines);
    n.semisAt = n.levelAt = 0;
    n.inc = static_cast<float>(n.freq / rate_ * 4294967296.0);
    const uint64_t inc64 = static_cast<uint64_t>(std::llround(std::ldexp(std::max(0.0, std::min(n.freq / rate_, 0.5)), 63))) << 1;
    n.inc32 = static_cast<uint32_t>(inc64 >> 32);
    n.incLow = static_cast<uint32_t>(inc64);
  }
 public:
  // Its wave's tables that notes from `loHz` to `hiHz` read (the levels fastTable picks there), each copied to a new
  // block of the board's (MC_CELLS_HOT_MALLOC) and kept there where `isFast` says the copy landed in fast memory: the
  // middle of the range first, the tables its notes read most, till the board's hot memory says no. What a host does
  // once its tables are built and before a note sounds (a note keeps the table it was pressed with); bytes moved.
  size_t warm(double loHz, double hiHz, bool (*isFast)(const void*)) {
    if (!wave_ || wave_->tables.empty() || !(loHz > 0) || !(hiHz >= loHz)) return 0;
    auto& tables = const_cast<Wave*>(wave_)->tables;
    const auto levelAt = [&](double hz) {
      const double allowed = std::floor(rate_ * 0.5 / hz);
      if (!(allowed >= 1)) return 0;
      int e;
      std::frexp(allowed, &e);
      return std::min(static_cast<int>(tables.size()) - 1, e - 1);
    };
    const int top = levelAt(loHz), bottom = levelAt(hiHz), middle = levelAt(std::sqrt(loHz * hiHz));
    size_t moved = 0;
    for (int d = 0; d <= top - bottom; ++d)
      for (int side = d ? -1 : 1; side <= 1; side += 2) {  // (the middle once, then a level either side of it)
        const int l = middle + side * d;
        if (l < bottom || l > top) continue;
        auto& t = tables[static_cast<size_t>(l)];
        if (t.empty() || isFast(t.data())) continue;
        HotVector<TableSample> copy(t.begin(), t.end());
        if (!isFast(copy.data())) continue;  // (no room: the copy let go, the table stays where it was)
        t.swap(copy);
        moved += t.size() * sizeof(TableSample);
      }
    return moved;
  }

 private:
  // tableFor in float: the table of the most harmonics under half the rate at `hz` (its octave by the exponent).
  MC_CELLS_HOT_CODE const TableSample* fastTable(const Wave& w, float hz) const {
    const float allowed = std::floor(static_cast<float>(rate_) * 0.5f / std::fabs(hz));
    if (!(allowed >= 1)) return nullptr;
    int e;
    std::frexp(allowed, &e);  // (allowed = m * 2^e, m in [0.5, 1): floor(log2(allowed)) = e - 1)
    return w.tables[std::min(static_cast<int>(w.tables.size()) - 1, e - 1)].data() + 1;
  }
  // A note's frames [a, b) of a block, split at its corners.
  MC_CELLS_HOT_CODE void fastNote(Note& n, long a, long b, long blockStart, real* dry, real* dryR) {
    if (a >= b) return;
    if (a == n.start) n.phase32 = 0, n.phaseLow = 0;
    const float next = std::fabs(n.swellTo - n.swell) < 0.002f ? n.swellTo : n.swell + SWELL * (n.swellTo - n.swell);
    n.swellStep = next == n.swell ? 0.0f : (next - n.swell) / static_cast<float>(b - a);
    swellFrom_ = a;
    long from = a;
    for (long c : n.corners) {
      if (c >= b) break;
      if (c > from) fastSpan(n, from, c, blockStart, dry, dryR), from = c;
    }
    fastSpan(n, from, b, blockStart, dry, dryR);
    n.swell = next;
  }
  static constexpr float SWELL = 0.065f;  // of the way to a key's pressure in a block of 32 frames: 10 ms at 48 kHz
  long swellFrom_ = 0;
  // Frames [a, b) of a note: its pitch and level read at its first frame and its last (never past it, where a turn
  // may lay events yet), drawn straight between, in float.
  MC_CELLS_HOT_CODE void fastSpan(Note& n, long a, long b, long blockStart, real* dry, real* dryR) {
    const float swell = n.swell + n.swellStep * static_cast<float>(a - swellFrom_);
    auto level = [&](long f) {
      return fastEnvelopeAt(n, f) * (n.levelLines.empty() ? 1.0f : lineAt(n.levelLines, &n.levelAt, f)) * (swell + n.swellStep * static_cast<float>(f - a));
    };
    const bool one = b - a <= 1;
    const float frames = one ? 1.0f : static_cast<float>(b - 1 - a);
    float amp = level(a);
    const float perFrame = one ? 1.0f : 1 / frames;
    const float dAmp = one ? 0.0f : (level(b - 1) - amp) * perFrame;
    // (the right channel only where it is read, `dryR` set: the left is what the voice plays, its pan's gain drawn
    // into the level where it is alone)
    const float left = static_cast<float>(n.left), right = static_cast<float>(n.right);
    const float gain = dryR ? 1.0f : left, toLeft = dryR ? left : 1.0f;
    amp *= gain;
    // (each frame's level from the last as amp * m + dA: drawn straight (m 1), or, where the span is one of its
    // envelope's falls and nothing else moves its level, that fall itself (a decay's 10 ms drawn straight over a
    // block is a percent off, which a crush= turns into steps cells' doesn't take)
    float m = 1.0f, dA = dAmp * gain;
    // (a level that holds over the span, as a line of its own: its factor; else straight)
    float held = swell;
    bool still = n.swellStep == 0.0f;
    if (!n.levelLines.empty()) {
      size_t at = n.levelAt;
      const float la = lineAt(n.levelLines, &at, a), lb = lineAt(n.levelLines, &at, b - 1);
      still = still && la == lb && n.levelLines[at].slope == 0.0f, held *= la;
    }
    if (!one && still) {
      const float since = static_cast<float>(a - n.start);
      if (since >= n.envGate) m = std::exp(n.envRelFall), dA = 0.0f;
      else if (n.envDecays && since + n.envOff >= n.envAttack) m = std::exp(n.envFall), dA = n.envSustain * held * gain * (1 - m);
    }
    if (noise_) {
      const size_t size = noise_->size();
      size_t k = static_cast<size_t>(n.grain + (a - n.start)) % size;
      const float* d = noise_->data();
      for (long f = a; f < b; f++) {
        const float y = d[k] * amp;
        dry[f - blockStart] += static_cast<real>(y * toLeft);
        if (dryR) dryR[f - blockStart] += static_cast<real>(y * right);
        amp = amp * m + dA;
        if (++k == size) k = 0;
      }
      return;
    }
    // (the phase as 32 bits of a lap, as a board's oscillator keeps it: a float's 24 drift a high harmonic audibly
    // within a second; its top 11 bits the table's index)
    const Wave& wave = n.wave ? *n.wave : *wave_;
    uint32_t phase = n.phase32;
    real* const l = dry - blockStart;
    real* const r = dryR ? dryR - blockStart : nullptr;
    // (the top bits of the phase index the table, as many as its size has; the rest are the step between two samples)
    int shift = 21;
    uint32_t mask = TABLE - 1, low = (1u << 21) - 1;
    float unit = 1.0f / static_cast<float>(1u << 21);
    auto use = [&](const TableSample* table) {
      if (!table) return;
      const int bits = tableBits(table);
      shift = 32 - bits, mask = (1u << bits) - 1, low = (1u << shift) - 1, unit = 1.0f / static_cast<float>(1u << shift);
    };
    auto sample = [&](const TableSample* table) {
      const uint32_t i = phase >> shift;
      const float frac = static_cast<float>(phase & low) * unit;
      const float s0 = static_cast<float>(table[i]), s1 = static_cast<float>(table[(i + 1) & mask]);
      return (s0 + (s1 - s0) * frac) * (amp * TABLE_UNIT);
    };
    if (n.semisLines.empty()) {
      // (its pitch holds: the step is the note's own, its table found once)
      if (!n.table && n.tableHz < 0) n.table = tableFor(wave, n.freq, rate_), n.tableHz = n.freq;
      const TableSample* table = n.table;
      use(table);
      const uint32_t step = bendRatio_ == 1.0f ? n.inc32 : static_cast<uint32_t>(static_cast<float>(n.inc32) * bendRatio_);
      if (!table) phase += step * static_cast<uint32_t>(b - a);
      else if (!r)
        for (long f = a; f < b; f++) l[f] += static_cast<real>(sample(table)), phase += step, amp = amp * m + dA;
      else
        for (long f = a; f < b; f++) {
          const float y = sample(table);
          l[f] += static_cast<real>(y * left), r[f] += static_cast<real>(y * right), phase += step, amp = amp * m + dA;
        }
      if (bendRatio_ == 1.0f) {
        // (what the step's lower bits add up to over the span, carried into the phase)
        const uint64_t low = n.phaseLow + static_cast<uint64_t>(n.incLow) * static_cast<uint64_t>(b - a);
        phase += static_cast<uint32_t>(low >> 32);
        n.phaseLow = static_cast<uint32_t>(low);
      }
    } else {
      // (a pitch moving by semitones: its step found every BEND_CHUNK frames from the line and drawn straight between,
      // less the bow of a curve over its chord, in 32.32 fixed point with the phase's lower bits: a float step
      // multiplied by a ratio a hair from 1 a frame drifts within a second; its table found again each chunk)
      const float sa = lineAt(n.semisLines, &n.semisAt, a), sb = one ? sa : lineAt(n.semisLines, &n.semisAt, b - 1);
      const float slope = one ? 0.0f : (sb - sa) * perFrame;
      auto semisAt = [&](long f) { return sa + slope * static_cast<float>(f - a); };
      // (the note's own step exact in 64 bits, and what the bend adds to it in float: a float step alone is 24 bits, a
      // constant error a held drone's phase gathers over seconds)
      const int64_t base = static_cast<int64_t>((static_cast<uint64_t>(n.inc32) << 32) | n.incLow);
      const float bent = bendRatio_ == 1.0f ? 0.0f : 12 * std::log2(bendRatio_);
      auto stepOf = [&](float semis) {
        const float more = std::expm1((semis + bent) * (0.69314718f / 12));
        return base + static_cast<int64_t>(std::min(static_cast<float>(base) * more, 4.6e18f));
      };
      uint64_t ph = (static_cast<uint64_t>(phase) << 32) | n.phaseLow;
      float s0 = sa;
      int64_t inc0 = stepOf(s0);
      for (long c = a; c < b;) {
        long e = std::min(b, c + BEND_CHUNK);
        // (its table the one its pitch picks at the chunk's first frame; the chunk cut where the pitch crosses into
        // another, as cells picks one a frame: a vibrato over a level's edge flips a saw's top octave of harmonics)
        auto hzAt = [&](long f) { return static_cast<float>(n.freq) * std::exp2(semisAt(f) * (1 / 12.0f)) * bendRatio_; };
        const TableSample* table = fastTable(wave, hzAt(c));
        if (e - c > 1 && fastTable(wave, hzAt(e - 1)) != table) {
          long lo = c, hi = e - 1;
          while (hi - lo > 1) {
            const long mid = lo + (hi - lo) / 2;
            (fastTable(wave, hzAt(mid)) == table ? lo : hi) = mid;
          }
          e = hi;
        }
        const float s1 = semisAt(e);
        const int64_t inc1 = stepOf(s1);
        use(table);
        // (the exponential's mean over the chunk is (e^x - 1)/x of its start, the chord's (1 + e^x)/2: x^2/12 apart)
        const float x = (s1 - s0) * (0.69314718f / 12);
        int64_t inc = inc0 - static_cast<int64_t>(static_cast<float>(inc0) * x * x * (1 / 12.0f) * (1 + x / 2));
        const int64_t d = (inc1 - inc0) / (e - c);
        for (long f = c; f < e; f++) {
          phase = static_cast<uint32_t>(ph >> 32);
          if (table) {
            const float y = sample(table);
            l[f] += static_cast<real>(y * toLeft);
            if (r) r[f] += static_cast<real>(y * right);
          }
          ph += static_cast<uint64_t>(inc), inc += d, amp = amp * m + dA;
        }
        inc0 = inc1, s0 = s1, c = e;
      }
      phase = static_cast<uint32_t>(ph >> 32);
      n.phaseLow = static_cast<uint32_t>(ph);
    }
    n.phase32 = phase;
  }
#endif

  // A wave at a phase (0 to 1), read between its table's two nearest points; 0 where no harmonic of it fits.
  static double readWave(const Wave& w, double hz, double rate, double phase) {
    const TableSample* table = tableFor(w, hz, rate);
    if (!table) return 0;
    const long N = 1L << tableBits(table);
    const double p = phase * static_cast<double>(N);
    const long i = static_cast<long>(std::floor(p));
    const double s0 = w.fine.empty() ? fromTable(table[i % N]) : w.fine[i % N];
    const double s1 = w.fine.empty() ? fromTable(table[(i + 1) % N]) : w.fine[(i + 1) % N];
    return s0 + (s1 - s0) * (p - static_cast<double>(i));
  }
  // What a note is multiplied by now (render.ts multipliedBy), its phase moved on a frame; `k`, the frames since it began.
  double multipliedBy(Note& n, long k, double t) {
    Ringing& r = *n.ring;
    if (ring_->noise) return (*ring_->noise)[static_cast<size_t>(r.grain + k) % ring_->noise->size()];
    double hz = r.freq;
    if (r.fm) hz += swing(*r.fm, t, rate_);
    if (n.cents) hz *= std::pow(2.0, n.cents->at(t) / 1200);
    const double y = readWave(*ring_->wave, hz, rate_ / 2, r.phase);
    r.phase += hz / rate_;
    r.phase -= std::floor(r.phase);
    return y;
  }

  MC_CELLS_HOT_CODE void voiceBlock(float* out, float* outR, long from, long to, long blockStart) {
    real sendLevel[2][BLOCK];
    for (size_t s = 0; s < sends_.size() && s < 2; s++) {
#if MC_CELLS_FAST
      // (read at the block's first frame and its last, never past it: a knob turned from the next frame on lays its
      // events there, which a read ahead would already have passed)
      const float a = static_cast<float>(sends_[s].level.at(static_cast<double>(from) / rate_));
      const float b = to - from > 1 ? static_cast<float>(sends_[s].level.at(static_cast<double>(to - 1) / rate_)) : a;
      const float step = to - from > 1 ? (b - a) / static_cast<float>(to - 1 - from) : 0.0f;
      for (long f = from; f < to; f++) sendLevel[s][f - blockStart] = static_cast<real>(a + step * static_cast<float>(f - from));
#else
      for (long f = from; f < to; f++) sendLevel[s][f - blockStart] = static_cast<real>(sends_[s].level.at(static_cast<double>(f) / rate_));
#endif
    }
    // its notes' sum
    real dry[BLOCK], dryR[BLOCK];
    for (long f = from; f < to; f++) dry[f - blockStart] = dryR[f - blockStart] = 0;
    const bool both = compressor_ != nullptr || outR || recL_;  // (the right channel only where it is heard, recorded, or for the compressor, which reads the louder)
    for (auto& n : notes_) {
      if (n.start >= to) break;
#if MC_CELLS_FAST
      const long last = n.lastFrame;
      if (!n.fm && !n.ring) {
        fastNote(n, std::max(from, n.start), std::min(to, last), blockStart, dry, both ? dryR : nullptr);
        continue;
      }
#else
      const long last = static_cast<long>(std::ceil(n.end * rate_));
#endif
      for (long f = std::max(from, n.start); f < std::min(to, last); f++) {
        const double t = static_cast<double>(f) / rate_;
        if (f == n.start) n.phase = 0;
        double s;
        if (noise_) s = (*noise_)[static_cast<size_t>(n.grain + (f - n.start)) % noise_->size()];
        else {
          double hz = n.freq;
          if (n.semis) hz *= std::pow(2.0, n.semis->at(t) / 12);
          if (n.fm) hz += swing(*n.fm, t, rate_);
          if (n.cents) hz *= std::pow(2.0, n.cents->at(t) / 1200);
          const Wave& w = n.wave ? *n.wave : *wave_;
          // (one multiplied plays what stays under a quarter of the rate alone, so no sum or difference folds back)
          s = readWave(w, hz, n.ring ? rate_ / 2 : rate_, n.phase);
          n.phase += hz / rate_;
          n.phase -= std::floor(n.phase);
        }
        if (n.ring) s *= multipliedBy(n, f - n.start, t);
        double amp = envelopeAt(n, t);
        if (n.level) amp *= n.level->at(t);
        const double y = s * amp;
        dry[f - blockStart] += static_cast<real>(y * n.left);
        dryR[f - blockStart] += static_cast<real>(y * n.right);
      }
    }
#if MC_CELLS_FAST
    notes_.erase(std::remove_if(notes_.begin(), notes_.end(), [&](const Note& n) { return n.lastFrame <= to; }), notes_.end());
#else
    notes_.erase(std::remove_if(notes_.begin(), notes_.end(), [&](const Note& n) { return std::ceil(n.end * rate_) <= static_cast<double>(to); }), notes_.end());
#endif
    // its grit, then its filters, their coefficients from the block's first frame
    for (const auto& g : grit_)
      for (long f = from; f < to; f++) {
        dry[f - blockStart] = g.run(dry[f - blockStart]);
        if (both) dryR[f - blockStart] = g.run(dryR[f - blockStart]);
      }
    const double t = static_cast<double>(blockStart) / rate_;
    for (auto& fl : filters_) {
      const double cut = fl.cutoff.at(t), q = fl.q_.at(t);
      if (fl.ladderL) {
        fl.ladderL->set(cut, q, rate_);
        fl.ladderR->set(cut, q, rate_);
        for (long f = from; f < to; f++) {
          dry[f - blockStart] = fl.ladderL->run(dry[f - blockStart]);
          if (both) dryR[f - blockStart] = fl.ladderR->run(dryR[f - blockStart]);
        }
        continue;
      }
      for (size_t k = 0; k < fl.left.size(); k++) {
        fl.left[k].set(cut, q, rate_);
        fl.right[k].set(cut, q, rate_);
        for (long f = from; f < to; f++) {
          dry[f - blockStart] = fl.left[k].run(dry[f - blockStart]);
          if (both) dryR[f - blockStart] = fl.right[k].run(dryR[f - blockStart]);
        }
      }
    }
    for (auto& b : bands_) {
      const double gain = b.gain.at(t), hz = b.freq.at(t), q = b.q_.at(t);
      b.left.set(hz, q, rate_, gain);
      b.right.set(hz, q, rate_, gain);
      for (long f = from; f < to; f++) {
        dry[f - blockStart] = b.left.run(dry[f - blockStart]);
        if (both) dryR[f - blockStart] = b.right.run(dryR[f - blockStart]);
      }
    }
    // its compressor after its own filters and its equalizer: one gain a frame, from the louder channel at the level it leaves the voice
    if (compressor_)
      for (long f = from; f < to; f++) {
        const long i = f - blockStart;
        const double g = compressor_->next(std::max(std::fabs(static_cast<double>(dry[i])), std::fabs(static_cast<double>(dryR[i]))) * VOICE_GAIN);
        dry[i] *= static_cast<real>(g);
        dryR[i] *= static_cast<real>(g);
      }
    // into the mix, and its sends; what it records onto a tape
    if (recL_)
      for (long f = from; f < to; f++) {
        const long i = f - blockStart;
        recL_[f - position_] += static_cast<double>(dry[i]) * VOICE_GAIN;
        recR_[f - position_] += static_cast<double>(dryR[i]) * VOICE_GAIN;
      }
    for (long f = from; f < to; f++) {
      const long i = f - blockStart;
      const real l = dry[i] * static_cast<real>(VOICE_GAIN) * static_cast<real>(master_);
      for (size_t s = 0; s < sends_.size() && s < 2; s++) sends_[s].to->input[i] += l * sendLevel[s][i];
      out[f - position_] += static_cast<float>(l);
      if (outR) {
        const real r = dryR[i] * static_cast<real>(VOICE_GAIN) * static_cast<real>(master_);
        for (size_t s = 0; s < sends_.size() && s < 2; s++) sends_[s].to->inputR[i] += r * sendLevel[s][i];
        outR[f - position_] += static_cast<float>(r);
      }
    }
  }

  VoiceSpec spec_;
  double rate_ = 48000, master_ = BUILTIN_POSTGAIN;
  bool stereo_ = false;
  const Wave* wave_ = nullptr;
  Wave own_;  // a braid's own waveform (spec.braided)
  Noise noise_;
  std::vector<Shaper> grit_;
  std::vector<Filter> filters_;
  std::vector<Band> bands_;
  std::unique_ptr<Ring> ring_;  // (the voice its notes are multiplied by, multiply())
  std::unique_ptr<Compressor> compressor_;
  std::vector<std::unique_ptr<Return>> returns_;
  std::vector<Send> sends_;
  std::vector<Note> notes_;
  std::vector<std::function<void(double)>> closers_;
  std::vector<std::pair<const Auto*, size_t>> opens_;  // (each closer's track and its cuts then)
  double placedFor_[2] = {NAN, NAN}, placed_[2] = {1, 0};  // the gains last placed, and their place (left, right)
  Held held_{};
  bool holding_ = false, started_ = false;
  double *recL_ = nullptr, *recR_ = nullptr;  // (what it records this render, render's)
  int keys_ = 0;
  long position_ = 0;
  float bendRatio_ = 1;
  std::map<std::string, std::vector<Turn>> turned_;
  std::map<std::string, std::vector<std::shared_ptr<Laid>>> laid_;
};

}  // namespace mc::cells::render
