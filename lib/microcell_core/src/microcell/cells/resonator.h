// A resonator (cells' resonator.ts, `body=`, stage R3): its exciters, one body each, tuned by its braid and coupled
// through a board they share; struck by notes, driven by sound (`excite=`), rung by a resonator it is coupled to
// (`couple=`). Run a frame at a time, so a render in chunks is the render whole.
//
// - A body of modes (BODIES): a band-pass a mode at the exciter's pitch times its ratio, its Q from how long it rings
//   (ring= times the mode's share, 60 dB down: Q = pi f T / 6.908, at least 1); its sound its amplitude times Q times
//   12, its motion its amplitude alone. A mode above 18 kHz is left out.
// - A spring: ten all-passes round a loop of 45 ms through a dark low-pass, fed back by as much as loses 60 dB over
//   ring= seconds (.92 at most); its sound at 1.2.
// - The board (board=, a box an octave below unless said, or none): each exciter's motion into it and its motion into
//   each exciter, through 2 ms, at coupling= (.08 unless said, .2 at most). What reaches the resonator from outside
//   goes into the board, or with none into every exciter at 1/sqrt(n).
// - A strike: a half-sine 0.3 ms long through a mallet's low-pass at 300 + hard^2 12000 Hz, into the exciter nearest
//   the note's pitch, struck at x (a note's .5): how strongly each mode takes it, .15 + .85 |sin(pi x (k + 1))|.
// - A delay in a loop is one render quantum (128 frames) at least, as Web Audio's: the board's 2 ms and a coupling's
//   3 ms are each read so.
//
// Hands (decision 138) are here one an exciter, as keys and pins play them, where cells' lie on the whole resonator: a
// strike softer than a note's (its burst and its mallet both), a hand damping it by any amount, from its strike's HOLD on
// (a finger is on it a moment before it leaves), and a bow or a breath, noise into that exciter alone. cells' constants:
// a mode's Q to 2 at most and a spring's feedback to .1, 20 ms on and 50 ms off; a bow at 30 ms, .6 at most. The damping
// takes from what rings and leaves the filter's level, where cells' keeps the make-up of the undamped one.
//
// Moved while it rings (decision 130, cells#1185): its fundamental (tune), how long it rings (ring), its mallet (hard).
// What rings is kept, its level following its ring as cells' does (a mode's sound is its amplitude times its Q). An
// exciter's own ring= and hard= stay its own.
//
// In `real`: doubles as cells computes it, floats in a board's build (MC_CELLS_REAL=float).
// Lifted from yggi/cells src/engine/resonator.ts @ v0.40.1.
#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <string>
#include <vector>

#include "bodyspec.h"
#include "render.h"

namespace mc::cells::render {

using mc::cells::BodySpec;

// A sound driving a body enters at a tenth: a bed under what drives it, not over it (resonator.ts DRIVE).
constexpr double DRIVE = 0.1;

// A body's modes: ratio to its fundamental, share of the ring, level (cells' program.ts BODIES). Empty for one that
// isn't a body.
inline std::vector<std::array<double, 3>> bodyModes(const std::string& type) {
  if (type == "fork") return {{1, 1, 1}, {6.27, 0.03, 0.35}};
  if (type == "bell") return {{0.5, 1, 0.5}, {1, 0.8, 1}, {1.2, 0.6, 0.7}, {1.5, 0.5, 0.45}, {2, 0.45, 0.6}, {2.5, 0.3, 0.35}, {2.67, 0.28, 0.3}, {3, 0.22, 0.25}};
  if (type == "bar") return {{1, 1, 1}, {2.756, 0.45, 0.5}, {5.404, 0.22, 0.3}, {8.933, 0.12, 0.18}};
  if (type == "plate") return {{1, 1, 0.8}, {1.58, 0.8, 0.7}, {2.24, 0.7, 0.6}, {2.92, 0.55, 0.55}, {3.15, 0.5, 0.5}, {3.88, 0.4, 0.4}, {4.47, 0.35, 0.35}, {5, 0.3, 0.3}};
  if (type == "box") return {{1, 1, 1}, {1.42, 0.7, 0.6}, {1.91, 0.5, 0.45}, {2.53, 0.35, 0.3}};
  if (type == "tine") return {{1, 1, 1}, {5.93, 0.12, 0.35}, {17.6, 0.03, 0.12}};
  std::vector<std::array<double, 3>> out;
  if (type == "pipe")
    for (double n : {1, 3, 5, 7, 9, 11, 13}) out.push_back({n, 1 / std::sqrt(n), 1 / n});
  if (type == "wire")
    for (int i = 1; i <= 12; i++) {
      const double n = i;
      out.push_back({n * std::sqrt(1 + 0.0006 * n * n), 1 / (0.6 + 0.4 * n), 1 / n});
    }
  if (type == "spring") out.push_back({1, 1, 1});
  return out;
}

class Resonator {
 public:
  // A biquad as Web Audio's computes it (cells' biquad.ts), set in doubles: a low-pass reading its Q in dB, a band-pass
  // and an all-pass reading it linearly; one channel.
  struct Filter {
    enum Type : uint8_t { Lowpass, Bandpass, Allpass } type = Bandpass;
    real b0 = 1, b1 = 0, b2 = 0, a1 = 0, a2 = 0, z1 = 0, z2 = 0;
    void set(double freq, double q, double rate) {
      const double f = std::min(std::max(freq, 1.0), rate / 2 - 1);
      const double w0 = 2 * PI_RAD * f / rate;
      const double c = std::cos(w0);
      const double alpha = type == Lowpass ? std::sin(w0) / (2 * std::pow(10.0, q / 20)) : std::sin(w0) / (2 * std::max(q, 1e-4));
      const double a0 = 1 + alpha;
      a1 = static_cast<real>((-2 * c) / a0);
      a2 = static_cast<real>((1 - alpha) / a0);
      if (type == Allpass) {
        b0 = static_cast<real>((1 - alpha) / a0), b1 = static_cast<real>((-2 * c) / a0), b2 = static_cast<real>((1 + alpha) / a0);
        return;
      }
      b0 = static_cast<real>((type == Bandpass ? alpha : (1 - c) / 2) / a0);
      b1 = static_cast<real>((type == Bandpass ? 0 : 1 - c) / a0);
      b2 = type == Bandpass ? -b0 : b0;
    }
    // A mallet's: a low-pass at `freq`, its Q 1 dB (10^(-1/20) of it below), as set() has it, but from half its angle,
    // which a float holds near 0 too
    void soften(real freq, real rate) {
      const real half = static_cast<real>(PI_RAD) * freq / rate, s = std::sin(half), c = std::cos(half);
      const real alpha = s * c * static_cast<real>(0.8912509381337456), a0 = 1 / (1 + alpha);
      a1 = -2 * (1 - 2 * s * s) * a0, a2 = (1 - alpha) * a0;
      b0 = b2 = s * s * a0, b1 = 2 * b0;
    }
    MC_CELLS_HOT_CODE real run(real x) {
      const real y = b0 * x + z1;
      z1 = b1 * x - a1 * y + z2;
      z2 = b2 * x - a2 * y;
      return y;
    }
    void fade(real keep) { z1 *= keep, z2 *= keep; }
    // `n` frames of `x` in place
    template <typename T>
    void run(T* __restrict x, size_t n) {
      const real c0 = b0, c1 = b1, c2 = b2, d1 = a1, d2 = a2;
      real s1 = z1, s2 = z2;
      for (size_t i = 0; i < n; i++) {
        const real in = x[i], y = c0 * in + s1;
        s1 = c1 * in - d1 * y + s2;
        s2 = c2 * in - d2 * y;
        x[i] = static_cast<T>(y);
      }
      z1 = s1, z2 = s2;
    }
  };

  // A mode's band-pass as a board computes it (MC_CELLS_FAST): Web Audio's band-pass, the same filter as the biquad's, as a
  // mass on a spring: `y` where it is (what sounds, its level in it), `v` how far it moved in the last frame,
  //   v' = v - d v - k y + g u,  y' = y + v'      (u: its input less that of two frames ago)
  // In float a biquad's a1 lands a float's step from the pole, and a fork of Q 2000 at 440 Hz then drifts a quarter of a
  // turn in 10 s (-36 dB of cells'); `k` (its turn a frame, squared) and `d` (what it loses) are small, so their floats land
  // far nearer. A mode that rings costs two products and an addition a frame, each in place; one that is driven one more.
  struct Band {
    float k = 0, d = 0, g = 0, y = 0, v = 0;
    float kHeld = 0, dHeld = 0;  // as a hand on it has them: `lost` of each frame's in them
    float lean = 0, turn = 1, under = 1;  // the last frame's move is lean y - turn (what y is a quarter turn on); 1 / turn
    void set(double freq, double q, double rate, double level) {
      const double half = PI_RAD * std::min(std::max(freq, 1.0), rate / 2 - 1) / rate, inv = 1 / (2 * std::max(q, 0.5001));
      at(std::sin(half), std::cos(half), inv, std::sqrt(1 - inv * inv), level);
    }
    // Moved while it rings, to `half` half its turn a frame and `inv` 1 / 2Q, its level `by` times what it was: the same
    // numbers in float, quick enough for a board to do it for every mode of a resonator within a block (one division, the
    // sine and cosine as series, true to a float's end up to 18 kHz at 48 kHz); what rings keeps its place in its turn
    MC_CELLS_HOT_CODE void move(float half, float inv, float level, float by) {
      const float x = half * half, i = inv * inv, was = lean, over = under;
      const float s = half * (1 - x * (1 / 6.0f - x * (1 / 120.0f - x * (1 / 5040.0f - x * (1 / 362880.0f - x * (1 / 39916800.0f))))));
      const float c = 1 - x * (0.5f - x * (1 / 24.0f - x * (1 / 720.0f - x * (1 / 40320.0f - x * (1 / 3628800.0f - x * (1 / 479001600.0f))))));
      at(s, c, inv, i < 0.01f ? 1 - i * (0.5f + i * 0.125f) : std::sqrt(1 - i), level);
      v = by * (y * lean + (v - y * was) * turn * over), y *= by;
    }
    // A hand on it takes `lost` of what rings a frame
    void hold(float lost) { dHeld = d + (1 - d) * lost * (2 - lost), kHeld = k + lost * (d - k + lost * (1 - d)); }
    void still() { y = v = 0; }
    MC_CELLS_HOT_CODE float run(float u) {
      v = v - dHeld * v - kHeld * y + g * u;
      return y += v;
    }

   private:
    // (from the sine and cosine of half its turn a frame, and 1 / 2Q: nothing near the pole is a difference)
    template <typename T>
    void at(T s, T c, T inv, T root, T level) {
      const T sn = 2 * s * c, alpha = sn * inv, wide = sn * root, less = 1 - alpha, more = 1 + alpha;
      const T one = 1 / (less * more * wide), a0 = one * less * wide, left = one * more * wide;  // (1 / more, 1 / less)
      k = kHeld = static_cast<float>(4 * s * s * a0), d = dHeld = static_cast<float>(2 * alpha * a0);
      g = static_cast<float>(level * alpha * a0);
      lean = static_cast<float>((2 * s * s - alpha) * left), turn = static_cast<float>(wide * left);
      under = static_cast<float>(one * less * less * more);
    }
  };

  // A delay line: what was written `frames` frames ago.
  struct Delay {
    std::vector<real> buf;
    size_t w = 0, frames = 0;
    explicit Delay(size_t n = 0) : buf(n + 1, real(0)), frames(n) {}
    // (`ahead` frames on, fewer than the delay's: what is written meanwhile isn't heard yet)
    real read(size_t ahead = 0) const {
      const long i = static_cast<long>(w) - static_cast<long>(frames) + static_cast<long>(ahead);
      if (i >= static_cast<long>(buf.size())) return buf[static_cast<size_t>(i) - buf.size()];
      return buf[static_cast<size_t>(i < 0 ? i + static_cast<long>(buf.size()) : i)];
    }
    void write(real x) {
      buf[w] = x;
      w = w + 1 == buf.size() ? 0 : w + 1;
    }
    // `n` frames on from here (at most its delay), times `by`, added to `out`
    MC_CELLS_HOT_CODE void add(float* __restrict out, float by, size_t n) const {
      size_t at = w >= frames ? w - frames : w + buf.size() - frames;
      while (n) {
        const size_t m = std::min(n, buf.size() - at);
        const real* const from = buf.data() + at;
        for (size_t i = 0; i < m; i++) out[i] += by * static_cast<float>(from[i]);
        out += m, n -= m, at = 0;
      }
    }
    MC_CELLS_HOT_CODE void write(const float* __restrict x, size_t n) {
      while (n) {
        const size_t m = std::min(n, buf.size() - w);
        real* const to = buf.data() + w;
        for (size_t i = 0; i < m; i++) to[i] = x[i];
        x += m, n -= m, w = w + m == buf.size() ? 0 : w + m;
      }
    }
  };

  // A resonator for `spec` at `rate`.
  Resonator(const BodySpec& spec, double rate) : rate_(rate) {
    perFrame_ = static_cast<float>(1 / rate), hold_ = std::lround(HOLD * rate);
    f0_ = spec.freq > 0 ? spec.freq : 440;
    const double ring = spec.ring;
    const double hard = clamp01(spec.hard);
    std::vector<BodySpec::Exciter> xs = spec.exciters;
    if (xs.empty()) xs.push_back({});
    for (const BodySpec::Exciter& x : xs) {
      const std::string t = !x.body.empty() && !bodyModes(x.body).empty() ? x.body : spec.body;
      parts_.push_back(body(t, std::pow(2.0, x.shift / 12), x.ring >= 0 ? x.ring : ring, clamp01(x.hard >= 0 ? x.hard : hard), x.shift));
      parts_.back().ownRing = x.ring >= 0, parts_.back().ownHard = x.hard >= 0;
    }
    tuned_ = f0_, ring_ = ring;
    hasBoard_ = spec.board != "none" && !bodyModes(spec.board).empty();
    if (hasBoard_) board_ = body(spec.board, 0.5, std::max(0.3, ring * 0.15), hard, 0);
    k_ = static_cast<real>(std::min(0.2, std::max(0.0, spec.coupling)));
    spread_ = static_cast<real>(hasBoard_ ? 1 : 1 / std::sqrt(static_cast<double>(parts_.size())));
    if (hasBoard_) toBoard_ = loopDelay(BOARD_DELAY), fromBoard_ = loopDelay(BOARD_DELAY);
    coupled = loopDelay(COUPLE_DELAY);
    const int n = std::max(4, static_cast<int>(std::lround(rate * 0.0003)));
    waiting_.reserve(16), strikes_.reserve(16);  // (no allocation as it plays)
    for (int i = 0; i < n; i++) burst_.push_back(static_cast<real>(std::sin(PI_RAD * (i + 0.5) / n)));
  }

  // The exciter a note of `freq` Hz plays: the nearest by pitch.
  size_t nearest(double freq) const {
    static constexpr real NEARER = MC_CELLS_FAST ? real(1e-3) : real(0);  // (a key between two, in float: the first of them)
    const real semis = 12 * std::log2(std::max(real(1e-6), static_cast<real>(freq / (f0_ * root_))));
    size_t best = 0;
    real least = real(1e9);
    for (size_t i = 0; i < parts_.size(); i++)
      if (const real far = std::fabs(static_cast<real>(parts_[i].shift) - semis); far < least - NEARER) least = far, best = i;
    return best;
  }

  // Strike exciter `part` at frame `frame`, at `x` (0 to 1). Strikes may come in any order; each waits for its frame.
  // `level`: how hard, 1 a note's.
  void strike(long frame, size_t part, double x, double level = 1) {
    if (part >= parts_.size()) return;
    size_t i = waiting_.size();
    while (i > 0 && waiting_[i - 1].frame > frame) i--;
    waiting_.insert(waiting_.begin() + static_cast<long>(i), Waiting{frame, part, clamp01(x), clamp01(level)});
  }

  size_t exciters() const { return parts_.size(); }
  // Its exciters at other pitches, `shift` semitones above its fundamental each, one for every exciter, and all of it
  // `root` semitones up; what rings goes with them
  void retune(const int8_t* shift, int root) {
    root_ = std::exp2(static_cast<float>(root) / 12);
    for (size_t i = 0; i < parts_.size(); i++) {
      if (shift) parts_[i].shift = shift[i], parts_[i].over = std::exp2(static_cast<float>(shift[i]) / 12);
      parts_[i].placed = false;
    }
    board_.placed = placed_ = false;
  }
  // A hand on exciter `part` from the next frame: damping it (0 to 1), once it was struck HOLD ago; 0 lifts it
  void damp(size_t part, float amount) {
    if (part < parts_.size()) parts_[part].lean = clamp01f(amount), parts_[part].handed = true;
  }
  // A bow drawn over it, or a breath into it: 0 to 1; 0 lifts it
  void bow(size_t part, float amount) {
    if (part < parts_.size()) parts_[part].bowTo = BOW_MAX * clamp01f(amount), parts_[part].handed = true;
  }
  // Everything damped, until the next strike
  void hush() {
    waiting_.clear(), hushed_ = true;
    for (Body& b : parts_) b.bowTo = 0, b.handed = true;
    board_.handed = hasBoard_;
  }
  // Its fundamental moved to `hz`, its ring to `seconds`, from the next frame; its mallet, from the next strike
  MC_CELLS_HOT_CODE void tune(double hz) {
    if (!(hz > 0) || hz == tuned_) return;
    tuned_ = hz;
    for (Body& b : parts_) b.placed = false;
    board_.placed = placed_ = false;
  }
  void ring(double seconds) {
    if (!(seconds > 0) || seconds == ring_) return;
    ring_ = seconds;
    for (Body& b : parts_)
      if (!b.ownRing) ringAt(b, seconds);
    if (hasBoard_) ringAt(board_, std::max(0.3, seconds * 0.15));
  }
  void hard(double h) {
    h = clamp01(h);
    const auto set = [&](Body& b) {
      if (b.ownHard || b.hard == h) return;
      b.hard = h;
      if (b.spring) b.sp.dark.set(3500 + h * 3000, -6, rate_);
    };
    for (Body& b : parts_) set(b);
    if (hasBoard_) set(board_);
  }
  bool bowed() const {
    for (const Body& b : parts_)
      if (b.bowTo > 0 || b.bowing > 1e-5f) return true;
    return false;
  }

  // One frame: `ext` what drives it from outside (a mix, a resonator coupled to it); its sound, mono.
  MC_CELLS_HOT_CODE double step(long frame, double ext) {
    if (!placed_) settle();
    start(frame);
    const real outside = static_cast<real>(ext) * spread_;
    if (hasBoard_) {
      board_.exc = outside + k_ * toBoard_.read();
      const real back = k_ * fromBoard_.read();
      for (Body& p : parts_) p.exc = back;
    } else
      for (Body& p : parts_) p.exc = outside;
    for (Body& p : parts_)
      if (p.handed) hands(p, frame);
    if (hasBoard_ && board_.handed) hands(board_, frame);
    bool blown = false;
    for (const Body& p : parts_) blown = blown || p.bowing > 0;
    if (blown) {
      const float air = breath();
#if MC_CELLS_FAST
      const float gust = air - airBefore_[1];  // (as render() has it: each its share of the air's own difference)
      airBefore_[1] = airBefore_[0], airBefore_[0] = air;
      for (Body& p : parts_)
        if (p.spring) p.exc += p.bowing * air;
        else p.gust = p.bowing * gust;
    } else {
      airBefore_[0] = airBefore_[1] = 0;
      for (Body& p : parts_) p.gust = 0;
#else
      for (Body& p : parts_) p.exc += static_cast<real>(p.bowing * air);
#endif
    }
    if (!strikes_.empty()) {
      for (Strike& s : strikes_) parts_[s.body].exc += s.level * s.mallet.run(s.at < burst_.size() ? burst_[s.at] : real(0));
      for (Strike& s : strikes_) s.at++;
      sweep();
    }
    real out = 0, parts = 0;
    for (Body& p : parts_) {
      out += run(p);
      parts += p.own;
    }
    real motion = parts;
    if (hasBoard_) {
      out += run(board_);
      motion += board_.own;
      toBoard_.write(parts);
      fromBoard_.write(board_.own);
    }
    coupled.write(motion);
    return out;
  }

  // `n` frames from `frame` on into `out`, `ext` what drives it from outside (null: nothing; a resonator coupled to it at
  // most, whose motion is a coupling's delay old, so `n` is at most that many frames): what step() gives, a chunk at a
  // time. Everything it hears of itself comes back a render quantum later or more (the board's
  // delays, a spring's loop), so a body's chunk can be computed whole before the next one's: on an S3 a mode's frame then
  // costs its products alone, not its state read and written back each time.
  MC_CELLS_HOT_CODE void render(float* __restrict out, size_t n, long frame, const float* __restrict ext = nullptr) {
#if MC_CELLS_FAST
    float exc[CHUNK], wind[CHUNK], air[CHUNK], back[CHUNK], move[CHUNK], parts[CHUNK], own[CHUNK];
    const bool feels = hasBoard_ || links_;
    if (!placed_) settle();
    while (n) {
      start(frame);
      size_t m = std::min(n, CHUNK);
      bool handed = hasBoard_ && board_.handed;
      for (const Body& b : parts_) handed = handed || b.handed;
      if (handed) m = std::min(m, static_cast<size_t>(HAND_BLOCK - frame % HAND_BLOCK));
      if (!waiting_.empty()) m = std::min(m, static_cast<size_t>(waiting_.front().frame - frame));
      for (size_t i = 0; i < m; i++) out[i] = 0;
      if (feels)
        for (size_t i = 0; i < m; i++) parts[i] = 0;
      // (what every exciter hears alike: the board's motion, or without one what comes from outside; as their modes hear
      // it, worked out once for all of them)
      bool shared = hasBoard_ || ext;
      if (hasBoard_)
        std::fill(back, back + m, 0.0f), fromBoard_.add(back, static_cast<float>(k_), m);
      else if (ext)
        for (size_t i = 0; i < m; i++) back[i] = static_cast<float>(spread_) * ext[i];
      if (shared) {
        for (size_t i = 0; i < m; i++) move[i] = back[i];
        shared = difference(move, before_, m);
      }
      bool blown = false;
      for (Body& b : parts_) {
        if (b.handed && frame % HAND_BLOCK == 0) lay(b, frame);
        blown = blown || b.bowing > 0;
      }
      if (blown) {
        for (size_t i = 0; i < m; i++) air[i] = wind[i] = breath();
        difference(air, airBefore_, m);
      } else airBefore_[0] = airBefore_[1] = 0;
      Mode* first = nullptr;  // (of those that hear only what all do, one waits for another: two cost less than twice one)
      for (size_t p = 0; p < parts_.size(); p++) {
        Body& b = parts_[p];
        // what it alone hears: its strikes, its share of the air
        bool alone = false;
        const auto begin = [&] {
          if (!alone)
            for (size_t i = 0; i < m; i++) exc[i] = 0;
          alone = true;
        };
        for (Strike& s : strikes_) {
          if (s.body != p) continue;
          begin();
          for (size_t i = 0; i < m; i++) own[i] = s.at + i < burst_.size() ? static_cast<float>(burst_[s.at + i]) : 0.0f;
          s.mallet.run(own, m);
          if (s.at >= burst_.size() && std::fabs(s.mallet.z1) + std::fabs(s.mallet.z2) < 1e-6f) s.at = burst_.size() + MALLET_TAIL;
          for (size_t i = 0; i < m; i++) exc[i] += static_cast<float>(s.level) * own[i];
        }
        const bool bowing = b.bowing > 0;
        if (b.spring) {
          if (!alone) begin();
          if (bowing)
            for (size_t i = 0; i < m; i++) exc[i] += b.bowing * wind[i];
          if (shared)
            for (size_t i = 0; i < m; i++) exc[i] += back[i];
          loop(b, exc, true, out, feels ? parts : nullptr, m);
          continue;
        }
        if (!alone && (b.before[0] != 0 || b.before[1] != 0)) begin();
        if (alone) {
          alone = difference(exc, b.before, m);
          if (shared)
            for (size_t i = 0; i < m; i++) exc[i] += move[i];
          if (bowing)
            for (size_t i = 0; i < m; i++) exc[i] += b.bowing * air[i];
        } else if (bowing) {
          const float share = b.bowing;
          if (shared)
            for (size_t i = 0; i < m; i++) exc[i] = share * air[i] + move[i];
          else
            for (size_t i = 0; i < m; i++) exc[i] = share * air[i];
        }
        alone = alone || bowing;
        run(b, alone ? exc : move, alone || shared, alone || hasBoard_, out, feels ? parts : nullptr, m, alone ? nullptr : &first);
      }
      if (first) one<true, true>(*first, move, out, parts, m);  // (what all hear comes of a board or a link: it is felt)
      if (hasBoard_) {
        if (board_.handed && frame % HAND_BLOCK == 0) lay(board_, frame);
        for (size_t i = 0; i < m; i++) exc[i] = ext ? ext[i] : 0.0f, own[i] = 0;
        toBoard_.add(exc, static_cast<float>(k_), m);
        if (board_.spring) loop(board_, exc, true, out, own, m);
        else run(board_, exc, difference(exc, board_.before, m), true, out, own, m);
        toBoard_.write(parts, m), fromBoard_.write(own, m);
        if (links_)
          for (size_t i = 0; i < m; i++) parts[i] += own[i];
      }
      if (links_) coupled.write(parts, m);
      if (ext) ext += m;
      if (!strikes_.empty()) {
        for (Strike& s : strikes_) s.at += m;
        sweep();
      }
      out += m, n -= m, frame += static_cast<long>(m);
    }
#else
    for (size_t i = 0; i < n; i++) out[i] = static_cast<float>(step(frame + static_cast<long>(i), ext ? static_cast<double>(ext[i]) : 0));
#endif
  }

  // Another is coupled to it: render() keeps its motion for that one
  void link() { links_ = true; }

  // Its motion as a coupled resonator reads it, a coupling's delay ago.
  Delay coupled;

 private:
  static constexpr size_t QUANTUM = 128;
  static constexpr double BOARD_DELAY = 0.002, COUPLE_DELAY = 0.003;
  static constexpr size_t MALLET_TAIL = 2048;
  static constexpr double SPRING_LOOP = 0.045;
  static constexpr float BRIEF = 0.1f;  // of its body's strongest mode's answer: a mode under it is struck, not coupled
  static constexpr float DAMP_ON = 0.02f, DAMP_OFF = 0.05f, BOW_TAU = 0.03f, BOW_MAX = 0.6f;  // seconds; decision 138's
  static constexpr double DAMPED_Q = 2, DAMPED_FEEDBACK = 0.1;
  static constexpr double SOFT = 0.4;   // of the mallet's hardness is left in the softest strike
  static constexpr double HOLD = 0.2;   // seconds after its strike a hand begins to damp
  static constexpr long HAND_BLOCK = 32;
#if MC_CELLS_FAST
  static constexpr float ASLEEP = 1e-5f;  // a body quieter than this (a hard strike's is about 4), nothing exciting it, for SLEEP frames is computed no further
  static constexpr size_t CHUNK = 64;     // frames, within a QUANTUM
  static constexpr size_t MODES = 12;     // of a body at most (wire's)
  static constexpr int SLEEP = 4096;
#endif
  static float clamp01f(float x) { return x < 0 ? 0 : x > 1 ? 1 : x; }
  static double clamp01(double x) { return std::min(1.0, std::max(0.0, x)); }

  struct Mode {
#if MC_CELLS_FAST
    Band bp;
#else
    Filter bp;
#endif
    real sound = 0, motion = 0, take = 1;  // (under MC_CELLS_FAST its sound is in the filter, and `motion` a share of that)
    float turn = 0, q = 1;                 // for a damping hand: pi f / rate, and its Q
    float ratio = 1, share = 1, level = 1; // of its body's pitch, ring and sound (BODIES): what moves it
    float per = 1;                         // 1 / (ratio share)
    float full = 1;                        // its sound's level now, its amplitude times its Q times 12
    bool brief = false;                    // so short that it hardly answers a coupling (BRIEF)
    real keep = 1;                         // what is left a frame of what rings, under it (under MC_CELLS_FAST in the filter)
  };
  struct Spring {
    Filter chirp[10];
    Delay loop;
    Filter dark;
    real fb = 0, own = 0;  // (own: undamped)
  };
  struct Body {
    std::vector<Mode> modes;
    bool spring = false;
    Spring sp;
    double hard = 0.5, shift = 0, over = 1, ring = 4;  // (over: its pitch over the resonator's)
    bool ownRing = false, ownHard = false, moved = false, placed = true;
    real exc = 0, own = 0;
    // the hands on it: whether any is, or still leaves; where each goes, and where it is
    bool handed = false, damped = false;
    float lean = 0, damping = 0, bowTo = 0, bowing = 0;
    long struck = -(1L << 30);
#if MC_CELLS_FAST
    int quiet = SLEEP;
    float before[2] = {};  // what excited it (alone, beside what all hear) one frame ago, and two
    float gust = 0;        // what step() has it hear of the air, a frame
#endif
  };
  struct Strike {
    size_t body = 0;
    real level = 1;
    Filter mallet;
    size_t at = 0;
  };
  struct Waiting {
    long frame;
    size_t part;
    double x, level;
  };

  Delay loopDelay(double seconds) const { return Delay(std::max<size_t>(QUANTUM, static_cast<size_t>(std::llround(seconds * rate_)))); }

  Body body(const std::string& type, double over, double ring, double hard, double shift) const {
    Body b;
    b.hard = hard, b.shift = shift, b.over = over, b.ring = ring;
    const double f = f0_ * over;
    if (type == "spring") {
      b.spring = true;
      for (int i = 0; i < 10; i++) {
        b.sp.chirp[i].type = Filter::Allpass;
        b.sp.chirp[i].set(900 + i * 260, 0.7, rate_);
      }
      b.sp.loop = Delay(static_cast<size_t>(std::llround(SPRING_LOOP * rate_)));
      b.sp.dark.type = Filter::Lowpass;
      b.sp.dark.set(3500 + hard * 3000, -6, rate_);
      b.sp.fb = static_cast<real>(std::min(0.92, std::pow(10.0, (-3 * SPRING_LOOP) / std::max(0.2, ring))));
      b.sp.own = b.sp.fb;
      return b;
    }
    for (const auto& [r, t, a] : bodyModes(type)) {
      const double fm = f * r;
      if (fm > 18000) continue;
      const double q = std::max(1.0, (PI_RAD * fm * std::max(0.05, ring * t)) / 6.908);
      Mode m;
#if !MC_CELLS_FAST
      m.bp.type = Filter::Bandpass;
      m.bp.set(fm, q, rate_);
      m.sound = static_cast<real>(a * q * 12), m.motion = static_cast<real>(a);
#else
      m.bp.set(fm, q, rate_, a * q * 12);
      m.motion = static_cast<real>(1 / (q * 12));
#endif
      m.turn = static_cast<float>(PI_RAD * fm / rate_), m.q = static_cast<float>(q);
      m.ratio = static_cast<float>(r), m.share = static_cast<float>(t), m.level = static_cast<float>(a), m.per = static_cast<float>(1 / (r * t)), m.full = static_cast<float>(a * q * 12);
      b.modes.push_back(m);
    }
    float most = 0;  // (what a mode answers at its own pitch goes by its level and its Q)
    for (const Mode& m : b.modes) most = std::max(most, m.full);
    for (Mode& m : b.modes) m.brief = m.full < BRIEF * most;
    return b;
  }

  void ringAt(Body& b, double seconds) {
    b.ring = seconds;
    if (!b.spring) return void(b.placed = placed_ = false);
    b.sp.own = static_cast<real>(std::min(0.92, std::pow(10.0, (-3 * SPRING_LOOP) / std::max(0.2, seconds))));
    b.sp.fb = b.sp.own + static_cast<real>(b.damping) * (static_cast<real>(DAMPED_FEEDBACK) - b.sp.own);
  }
  // The bodies a knob moved since, placed: once a block, whatever moved them
  void settle() {
    placed_ = true;
    for (Body& b : parts_)
      if (!b.placed) place(b);
    if (hasBoard_ && !board_.placed) place(board_);
  }
  // A body's modes at the fundamental and the ring as they are now, what rings kept. A mode past 18 kHz stands there
  // unheard until it comes back.
  MC_CELLS_HOT_CODE void place(Body& b) {
    b.placed = true;
    if (b.spring) return;
    const float f = static_cast<float>(tuned_ * root_ * b.over), rate = static_cast<float>(rate_), ring = static_cast<float>(b.ring);
#if MC_CELLS_FAST
    // (its Q is pi f seconds / 6.908; that and its inverse are products of what its body's are)
    const float half = static_cast<float>(PI_RAD) * f / rate, q1 = static_cast<float>(PI_RAD) * f / 6.908f, inv1 = 0.5f / q1, inv2 = inv1 / ring;
    for (Mode& m : b.modes) {
      const bool within = f * m.ratio <= 18000, brief = ring * m.share < 0.05f;
      float q = q1 * m.ratio * (brief ? 0.05f : ring * m.share), inv = brief ? inv1 * 20 * m.per * m.share : inv2 * m.per;
      if (q < 1) q = 1, inv = 0.5f;
      const float full = within ? m.level * q * 12 : 1e-9f, by = within && m.motion > 0 ? q * 12 * static_cast<float>(m.motion) : full / m.full;
      m.turn = within ? half * m.ratio : static_cast<float>(PI_RAD) * 18000 / rate;
      m.bp.move(m.turn, inv, full, by);
      m.q = q, m.full = full, m.motion = within ? static_cast<real>(inv * (1 / 6.0f)) : real(0);
    }
#else
    for (Mode& m : b.modes) {
      const float fm = f * m.ratio, at = std::min(fm, 18000.0f);
      const float q = std::max(1.0f, static_cast<float>(PI_RAD) * fm * std::max(0.05f, ring * m.share) / 6.908f);
      m.turn = static_cast<float>(PI_RAD) * at / rate, m.q = q;
      m.bp.set(at, q, rate_);
      m.full = fm > 18000 ? 1e-9f : m.level * q * 12;
      m.sound = m.full, m.motion = fm > 18000 ? real(0) : static_cast<real>(m.level);
    }
#endif
    if (b.damping > 0) b.handed = b.moved = true;  // (the hand on it is laid on the new ones)
  }

  // The strikes due by `frame`
  void start(long frame) {
    while (!waiting_.empty() && waiting_.front().frame <= frame) {
      const Waiting w = waiting_.front();
      waiting_.erase(waiting_.begin());
      Body& b = parts_[w.part];
      // (in `real`: an S3 has no doubles, and a strike's would take it an eighth of a block)
      for (size_t k = 0; k < b.modes.size(); k++) b.modes[k].take = real(0.15) + real(0.85) * std::fabs(std::sin(static_cast<real>(PI_RAD) * static_cast<real>(w.x) * static_cast<real>(k + 1)));
      Strike s;
      s.body = w.part;
      s.mallet.type = Filter::Lowpass;
      const real hard = static_cast<real>(b.hard) * (real(SOFT) + real(1 - SOFT) * static_cast<real>(w.level));
      s.mallet.soften(300 + hard * hard * 12000, static_cast<real>(rate_));
      s.level = static_cast<real>(w.level);
      b.struck = frame, hushed_ = false;
      strikes_.push_back(s);
    }
  }
  // Those whose mallet has rung out, gone
  void sweep() {
    strikes_.erase(std::remove_if(strikes_.begin(), strikes_.end(), [&](const Strike& s) { return s.at >= burst_.size() + MALLET_TAIL; }), strikes_.end());
  }

  // The hands on a body, a frame on: its damping and its bow a block at a time
  MC_CELLS_HOT_CODE void hands(Body& b, long frame) {
    if (frame % HAND_BLOCK == 0) lay(b, frame);
  }
  // A frame of the air (or of the bow's rosin) over whatever is bowed: one noise for all, each hearing its share
  MC_CELLS_HOT_CODE float breath() {
    noise_ ^= noise_ << 13, noise_ ^= noise_ >> 17, noise_ ^= noise_ << 5;
    return static_cast<float>(static_cast<int32_t>(noise_)) * (1.0f / 2147483648.0f);
  }
  // Where the hands on a body are for the next HAND_BLOCK frames
  MC_CELLS_HOT_CODE void lay(Body& b, long frame) {
    const float dt = HAND_BLOCK * perFrame_, was = b.damping;
    const float to = hushed_ ? 1 : frame - b.struck >= hold_ ? b.lean : 0;
    b.damping += (to - b.damping) * dt / ((to > b.damping ? DAMP_ON : DAMP_OFF) + dt);
    if (std::fabs(to - b.damping) < 1e-3f) b.damping = to;
    b.damped = b.damping > 0;
    b.bowing += (b.bowTo - b.bowing) * dt / (BOW_TAU + dt);
    if (b.bowTo <= 0 && b.bowing < 1e-5f) b.bowing = 0;
    if (b.damping != was || b.moved) {  // (a hand that rests costs nothing)
      b.moved = false;
      if (b.spring) b.sp.fb = b.sp.own + static_cast<real>(b.damping) * (static_cast<real>(DAMPED_FEEDBACK) - b.sp.own);
      for (Mode& m : b.modes) {
        const float damped = m.q + (std::min(m.q, static_cast<float>(DAMPED_Q)) - m.q) * b.damping;
        // (what is lost a frame, 1 - e^-x: x is .6 at most, at 18 kHz)
        const float x = m.turn * (m.q - damped) / (damped * m.q), lost = x * (1 - x * (0.5f - x * (1.0f / 6 - x * (1.0f / 24))));
#if MC_CELLS_FAST
        m.bp.hold(lost);
#else
        m.keep = static_cast<real>(1 - lost);
#endif
      }
    }
    b.handed = b.damped || b.bowing > 0 || b.bowTo > 0 || b.lean > 0 || hushed_;
  }

#if MC_CELLS_FAST
  // `x` as a band-pass hears it, in place: less itself two frames ago (`before`: its last two). False where that is silence
  MC_CELLS_HOT_CODE static bool difference(float* __restrict x, float* __restrict before, size_t n) {
    float x1 = before[0], x2 = before[1], most = std::max(std::fabs(x1), std::fabs(x2));
    for (size_t i = 0; i < n; i++) {
      const float now = x[i], size = std::fabs(now);
      x[i] = now - x2, x2 = x1, x1 = now;
      if (size > most) most = size;
    }
    const bool heard = most > 1e-9f;
    before[0] = heard ? x1 : 0, before[1] = heard ? x2 : 0;
    return heard;
  }
  // `n` frames of a spring excited by `exc` (`driven`: by anything), added to `out`, its motion to `own` if that is asked for
  MC_CELLS_HOT_CODE static void loop(Body& b, float* __restrict exc, bool driven, float* __restrict out, float* __restrict own, size_t n) {
    if (driven) {  // (a board's delays may have gone silent)
      float most = 0;
      for (size_t i = 0; i < n; i++) most = std::max(most, std::fabs(exc[i]));
      driven = most > 1e-9f;
    }
    if (driven) b.quiet = 0;
    else if (b.quiet >= SLEEP) return;
    Spring& s = b.sp;
    float back[CHUNK];
    for (size_t i = 0; i < n; i++) back[i] = static_cast<float>(s.loop.read(i));
    s.dark.run(back, n);
    for (size_t i = 0; i < n; i++) exc[i] += static_cast<float>(s.fb) * back[i];
    for (Filter& ap : s.chirp) ap.run(exc, n);
    float most = 0;
    for (size_t i = 0; i < n; i++) {
      s.loop.write(exc[i]);
      const float y = 1.2f * exc[i];
      out[i] += y;
      if (own) own[i] += y;
      most = std::max(most, std::fabs(y));
    }
    b.quiet = most > ASLEEP ? 0 : b.quiet + static_cast<int>(n);
  }
  // `n` frames of a body of modes hearing `u` (`driven`: by anything; `whole`: its short modes too, not only those that
  // answer a coupling), added to `out`, its motion to `own` if that is asked for. `first`: a mode left over by the body before,
  // hearing the same, and where this one leaves its own
  MC_CELLS_HOT_CODE static void run(Body& b, const float* __restrict u, bool driven, bool whole, float* __restrict out, float* __restrict own, size_t n, Mode** first = nullptr) {
    if (driven) b.quiet = 0;
    else if (b.quiet >= SLEEP) return;
    // the modes that sound, two at a time: the one's sums while the other's settle
    Mode *heard[MODES + 1], *rest[MODES];
    size_t hearing = 0, resting = 0;
    if (driven && first && *first) heard[hearing++] = *first, *first = nullptr;
    for (Mode& m : b.modes)
      if (driven && (whole || !m.brief)) heard[hearing++] = &m;
      else if (std::fabs(m.bp.y) + std::fabs(m.bp.v) / m.bp.turn > ASLEEP / MODES) rest[resting++] = &m;
      else m.bp.still();
    if (!hearing && !resting) b.quiet = SLEEP;
    if (driven && first && hearing % 2) *first = heard[--hearing];
    if (own) all<true, true>(heard, hearing, u, out, own, n), all<false, true>(rest, resting, u, out, own, n);
    else all<true, false>(heard, hearing, u, out, own, n), all<false, false>(rest, resting, u, out, own, n);
  }
  template <bool DRIVEN, bool OWN>
  __attribute__((always_inline)) static inline void all(Mode* const* on, size_t count, const float* __restrict u, float* __restrict out, float* __restrict own, size_t n) {
    size_t i = 0;
    for (; i + 1 < count; i += 2) two<DRIVEN, OWN>(*on[i], *on[i + 1], u, out, own, n);
    if (i < count) one<DRIVEN, OWN>(*on[i], u, out, own, n);
  }
  template <bool DRIVEN, bool OWN>
  __attribute__((always_inline)) static inline void two(Mode& m, Mode& l, const float* __restrict u, float* __restrict out, float* __restrict own, size_t n) {
    const float mk = m.bp.kHeld, md = m.bp.dHeld, lk = l.bp.kHeld, ld = l.bp.dHeld;
    const float mg = m.bp.g * static_cast<float>(m.take), lg = l.bp.g * static_cast<float>(l.take);
    const float share = static_cast<float>(m.motion), other = static_cast<float>(l.motion);
    float a = m.bp.y, b = m.bp.v, c = l.bp.y, d = l.bp.v;
    for (size_t i = 0; i < n; i++) {
      b -= md * b, d -= ld * d;
      b -= mk * a, d -= lk * c;
      if (DRIVEN) b += mg * u[i], d += lg * u[i];
      a += b, c += d;
      out[i] += a + c;
      if (OWN) own[i] += share * a + other * c;
    }
    m.bp.y = a, m.bp.v = b, l.bp.y = c, l.bp.v = d;
  }
  template <bool DRIVEN, bool OWN>
  __attribute__((always_inline)) static inline void one(Mode& m, const float* __restrict u, float* __restrict out, float* __restrict own, size_t n) {
    const float k = m.bp.kHeld, d = m.bp.dHeld, g = m.bp.g * static_cast<float>(m.take), share = static_cast<float>(m.motion);
    float a = m.bp.y, b = m.bp.v;
    for (size_t i = 0; i < n; i++) {
      b -= d * b;
      b -= k * a;
      if (DRIVEN) b += g * u[i];
      a += b;
      out[i] += a;
      if (OWN) own[i] += share * a;
    }
    m.bp.y = a, m.bp.v = b;
  }
#endif

  // A body's sound this frame, its motion left in `own`.
  MC_CELLS_HOT_CODE static real run(Body& b) {
#if MC_CELLS_FAST
    // (a spring's loop is 45 ms long: silence has gone round it twice)
    if (std::fabs(b.exc) > 1e-9f || b.bowing > 0) b.quiet = 0;
    else if (b.quiet >= SLEEP) return b.own = 0;
#endif
    if (b.spring) {
      Spring& s = b.sp;
      real x = b.exc + s.fb * s.dark.run(s.loop.read());
      for (Filter& ap : s.chirp) x = ap.run(x);
      s.loop.write(x);
      b.own = real(1.2) * x;
#if MC_CELLS_FAST
      b.quiet = std::fabs(b.own) > ASLEEP ? 0 : b.quiet + 1;
#endif
      return b.own;
    }
    real out = 0, own = 0;
#if MC_CELLS_FAST
    const float u = b.exc - b.before[1] + b.gust;
    b.before[1] = b.before[0], b.before[0] = b.exc;
    for (Mode& m : b.modes) {
      const float y = m.bp.run(m.take * u);
      out += y;
      own += m.motion * y;
    }
#else
    if (b.damped)
      for (Mode& m : b.modes) m.bp.fade(m.keep);
    for (Mode& m : b.modes) {
      const real y = m.bp.run(m.take * b.exc);
      out += m.sound * y;
      own += m.motion * y;
    }
#endif
    b.own = own;
#if MC_CELLS_FAST
    b.quiet = std::fabs(out) > ASLEEP ? 0 : b.quiet + 1;
#endif
    return out;
  }

  double rate_, f0_ = 440;
  float perFrame_ = 0;  // seconds
  long hold_ = 0;       // HOLD in frames
  std::vector<Body> parts_;
  Body board_;
  bool hasBoard_ = false, links_ = false, placed_ = true;
  double tuned_ = 440, ring_ = 4, root_ = 1;  // its fundamental and its ring now, and retune()'s
  real k_ = real(0.08), spread_ = 1;
  std::vector<real> burst_;
  Delay toBoard_, fromBoard_;
  std::vector<Waiting> waiting_;
  std::vector<Strike> strikes_;
  bool hushed_ = false;
#if MC_CELLS_FAST
  float before_[2] = {}, airBefore_[2] = {};  // what every exciter hears, and the air, one frame ago and two
#endif
  uint32_t noise_ = 0x6d2b79f5;  // the bow's
};

}  // namespace mc::cells::render
