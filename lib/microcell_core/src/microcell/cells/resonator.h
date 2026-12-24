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
  // A biquad as Web Audio's computes it (cells' biquad.ts), in doubles: a low-pass reading its Q in dB, a band-pass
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

  // A mode's band-pass as a board computes it (MC_CELLS_FAST): Web Audio's band-pass, its poles turned as a complex
  // number a frame (w = p w + c u, its input u = x less x two frames ago), the same filter as the biquad's. The turn is
  // kept as 1 - its cosine, w - (cm w + i pi w): in float a biquad's a1, or the cosine itself, lands a float's step from
  // the pole, and a fork of Q 2000 at 440 Hz then drifts a quarter of a turn in 10 s (-36 dB of cells'); 1 - cos is
  // small, so its float lands a hundred times nearer (-85 dB). `c` is chosen so that w's real part is what sounds, its
  // level in it: a mode that rings costs four products and an addition a frame, one that is driven two more.
  struct Band {
    float cm = 0, pi = 0, cr = 0, ci = 0, wr = 0, wi = 0;
    float cmHeld = 0, piHeld = 0;  // the turn as a hand on it has it: `keep` of each frame's in it
    void set(double freq, double q, double rate, double level) {
      const double w0 = 2 * PI_RAD * std::min(std::max(freq, 1.0), rate / 2 - 1) / rate;
      const double a1 = -2 * std::cos(w0);
      const double alpha = std::sin(w0) / (2 * std::max(q, 1e-4)), a0 = 1 + alpha;
      const double r = std::sqrt((1 - alpha) / a0), c = (a1 / a0) / (-2 * r);
      const double th = std::acos(std::min(1.0, std::max(-1.0, c)));
      cm = static_cast<float>(1 - r * std::cos(th)), pi = static_cast<float>(r * std::sin(th));
      cr = static_cast<float>(level * alpha / a0), ci = static_cast<float>(-level * alpha / a0 * std::cos(th) / std::sin(th));
      cmHeld = cm, piHeld = pi;
    }
    // Moved while it rings, `before` its level until now: the same numbers in float, each from what is small (1 less the
    // cosine as twice the square of half the angle's sine), so that nothing near the pole is lost and a board can do it
    // for every mode of a resonator within a block
    void move(float freq, float q, float rate, float level, float before) {
      const float half = static_cast<float>(PI_RAD) * std::min(std::max(freq, 1.0f), rate / 2 - 1) / rate;
      const float s = std::sin(half), c = std::cos(half), sn = 2 * s * c, less = 2 * s * s;  // (sin w0, 1 - cos w0)
      const float inv = 1 / (2 * std::max(q, 0.5001f)), alpha = sn * inv, a0 = 1 / (1 + alpha), root = std::sqrt(1 - inv * inv);
      cm = (alpha + less) * a0, pi = sn * root * a0;
      cr = level * alpha * a0, ci = -cr * (1 - less) / (sn * root);
      const float by = level / before;
      wr *= by, wi *= by;
      cmHeld = cm, piHeld = pi;
    }
    // A hand on it takes `lost` of what rings a frame
    void hold(float lost) { cmHeld = cm + lost * (1 - cm), piHeld = (1 - lost) * pi; }
    MC_CELLS_HOT_CODE float run(float u) {
      const float r = wr - (cmHeld * wr + piHeld * wi) + cr * u, i = wi - (cmHeld * wi - piHeld * wr) + ci * u;
      wr = r, wi = i;
      return r;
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
    const double semis = 12 * std::log2(std::max(1e-6, freq) / f0_);
    size_t best = 0;
    for (size_t i = 0; i < parts_.size(); i++)
      if (std::fabs(parts_[i].shift - semis) < std::fabs(parts_[best].shift - semis)) best = i;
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
    for (Body& b : parts_) place(b);
    if (hasBoard_) place(board_);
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
    float exc[CHUNK], back[CHUNK], parts[CHUNK], own[CHUNK];
    const bool feels = hasBoard_ || links_;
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
      // (what every exciter hears alike: the board's motion, or without one what comes from outside)
      const bool shared = hasBoard_ || ext;
      if (hasBoard_)
        for (size_t i = 0; i < m; i++) back[i] = static_cast<float>(k_ * fromBoard_.read(i));
      else if (ext)
        for (size_t i = 0; i < m; i++) back[i] = static_cast<float>(spread_) * ext[i];
      for (size_t p = 0; p < parts_.size(); p++) {
        Body& b = parts_[p];
        if (b.handed && frame % HAND_BLOCK == 0) lay(b, frame);
        bool driven = shared;
        for (size_t i = 0; i < m; i++) exc[i] = shared ? back[i] : 0.0f;
        if (b.bowing > 0) {
          driven = true;
          for (size_t i = 0; i < m; i++) exc[i] += rub(b);
        }
        for (Strike& s : strikes_) {
          if (s.body != p) continue;
          driven = true;
          for (size_t i = 0; i < m; i++) own[i] = s.at + i < burst_.size() ? static_cast<float>(burst_[s.at + i]) : 0.0f;
          s.mallet.run(own, m);
          for (size_t i = 0; i < m; i++) exc[i] += static_cast<float>(s.level) * own[i];
        }
        run(b, exc, driven, out, feels ? parts : nullptr, m);
      }
      if (hasBoard_) {
        if (board_.handed && frame % HAND_BLOCK == 0) lay(board_, frame);
        for (size_t i = 0; i < m; i++) exc[i] = static_cast<float>(k_ * toBoard_.read(i)) + (ext ? ext[i] : 0.0f), own[i] = 0;
        run(board_, exc, true, out, own, m);
        for (size_t i = 0; i < m; i++) toBoard_.write(parts[i]), fromBoard_.write(own[i]);
        if (links_)
          for (size_t i = 0; i < m; i++) parts[i] += own[i];
      }
      if (links_)
        for (size_t i = 0; i < m; i++) coupled.write(parts[i]);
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
    float full = 1;                        // its sound's level now, its amplitude times its Q times 12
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
    bool ownRing = false, ownHard = false, moved = false;
    real exc = 0, own = 0;
    // the hands on it: whether any is, or still leaves; where each goes, and where it is
    bool handed = false, damped = false;
    float lean = 0, damping = 0, bowTo = 0, bowing = 0;
    long struck = -(1L << 30);
#if MC_CELLS_FAST
    int quiet = SLEEP;
    float before[2] = {};  // what excited it one frame ago, and two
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
      m.ratio = static_cast<float>(r), m.share = static_cast<float>(t), m.level = static_cast<float>(a), m.full = static_cast<float>(a * q * 12);
      b.modes.push_back(m);
    }
    return b;
  }

  void ringAt(Body& b, double seconds) {
    b.ring = seconds;
    if (!b.spring) return place(b);
    b.sp.own = static_cast<real>(std::min(0.92, std::pow(10.0, (-3 * SPRING_LOOP) / std::max(0.2, seconds))));
    b.sp.fb = b.sp.own + static_cast<real>(b.damping) * (static_cast<real>(DAMPED_FEEDBACK) - b.sp.own);
  }
  // A body's modes at the fundamental and the ring as they are now, what rings kept. A mode past 18 kHz stands there
  // unheard until it comes back.
  MC_CELLS_HOT_CODE void place(Body& b) {
    const float f = static_cast<float>(tuned_ * b.over), rate = static_cast<float>(rate_), ring = static_cast<float>(b.ring);
    for (Mode& m : b.modes) {
      const float fm = f * m.ratio, at = std::min(fm, 18000.0f);
      const float q = std::max(1.0f, static_cast<float>(PI_RAD) * fm * std::max(0.05f, ring * m.share) / 6.908f);
      const float full = fm > 18000 ? 1e-9f : m.level * q * 12;
      m.turn = static_cast<float>(PI_RAD) * at / rate, m.q = q;
#if MC_CELLS_FAST
      m.bp.move(at, q, rate, full, m.full);
      m.motion = fm > 18000 ? real(0) : static_cast<real>(1 / (q * 12));
#else
      m.bp.set(at, q, rate_);
      m.sound = full, m.motion = fm > 18000 ? real(0) : static_cast<real>(m.level);
#endif
      m.full = full;
    }
    if (b.damping > 0) b.handed = b.moved = true;  // (the hand on it is laid on the new ones)
  }

  // The strikes due by `frame`
  void start(long frame) {
    while (!waiting_.empty() && waiting_.front().frame <= frame) {
      const Waiting w = waiting_.front();
      waiting_.erase(waiting_.begin());
      Body& b = parts_[w.part];
      for (size_t k = 0; k < b.modes.size(); k++) b.modes[k].take = static_cast<real>(0.15 + 0.85 * std::fabs(std::sin(PI_RAD * w.x * static_cast<double>(k + 1))));
      Strike s;
      s.body = w.part;
      s.mallet.type = Filter::Lowpass;
      const double hard = b.hard * (SOFT + (1 - SOFT) * w.level);
      s.mallet.set(300 + hard * hard * 12000, 1, rate_);
      s.level = static_cast<real>(w.level);
      b.struck = frame, hushed_ = false;
      strikes_.push_back(s);
    }
  }
  // Those whose mallet has rung out, gone
  void sweep() {
    strikes_.erase(std::remove_if(strikes_.begin(), strikes_.end(), [&](const Strike& s) { return s.at >= burst_.size() + MALLET_TAIL; }), strikes_.end());
  }

  // The hands on a body, a frame on: its bow into what excites it, its damping a block at a time
  MC_CELLS_HOT_CODE void hands(Body& b, long frame) {
    if (frame % HAND_BLOCK == 0) lay(b, frame);
    if (b.bowing > 0) b.exc += static_cast<real>(rub(b));
  }
  MC_CELLS_HOT_CODE float rub(const Body& b) {
    noise_ ^= noise_ << 13, noise_ ^= noise_ >> 17, noise_ ^= noise_ << 5;
    return b.bowing * (static_cast<float>(static_cast<int32_t>(noise_)) * (1.0f / 2147483648.0f));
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
  // `n` frames of a body excited by `exc` (`driven`: by anything), added to `out`, its motion to `own` if that is asked for
  MC_CELLS_HOT_CODE static void run(Body& b, float* __restrict exc, bool driven, float* __restrict out, float* __restrict own, size_t n) {
    if (driven) {  // (a board's delays may have gone silent)
      float most = 0;
      for (size_t i = 0; i < n; i++) most = std::max(most, std::fabs(exc[i]));
      driven = most > 1e-9f;
    }
    if (driven) b.quiet = 0;
    else if (b.quiet >= SLEEP) return;
    if (b.spring) {
      Spring& s = b.sp;
      float loop[CHUNK];
      for (size_t i = 0; i < n; i++) loop[i] = static_cast<float>(s.loop.read(i));
      s.dark.run(loop, n);
      for (size_t i = 0; i < n; i++) exc[i] += static_cast<float>(s.fb) * loop[i];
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
      return;
    }
    // what a band-pass hears: the excitement less that of two frames ago
    if (driven || b.before[0] != 0 || b.before[1] != 0) {
      driven = true;
      float x1 = b.before[0], x2 = b.before[1];
      for (size_t i = 0; i < n; i++) {
        const float x = exc[i];
        exc[i] = x - x2, x2 = x1, x1 = x;
      }
      b.before[0] = x1, b.before[1] = x2;
    }
    // the modes that sound, two at a time: the one's sums while the other's settle
    Mode* on[MODES];
    size_t count = 0;
    for (Mode& m : b.modes)
      if (driven || std::fabs(m.bp.wr) + std::fabs(m.bp.wi) > ASLEEP / MODES) on[count++] = &m;
      else m.bp.wr = m.bp.wi = 0;
    if (!count) b.quiet = SLEEP;
    for (size_t k = 0; k < count; k += 2) {
      Mode& m = *on[k];
      Mode* const l = k + 1 < count ? on[k + 1] : nullptr;
      if (l) driven ? own ? two<true, true>(m, *l, exc, out, own, n) : two<true, false>(m, *l, exc, out, own, n)
                    : own ? two<false, true>(m, *l, exc, out, own, n) : two<false, false>(m, *l, exc, out, own, n);
      else driven ? one<true>(m, exc, out, own, n) : one<false>(m, exc, out, own, n);
    }
  }
  template <bool DRIVEN, bool OWN>
  __attribute__((always_inline)) static inline void two(Mode& m, Mode& l, const float* __restrict u, float* __restrict out, float* __restrict own, size_t n) {
    const float cm = m.bp.cmHeld, pi = m.bp.piHeld, dm = l.bp.cmHeld, qi = l.bp.piHeld;
    const float cr = m.bp.cr * static_cast<float>(m.take), ci = m.bp.ci * static_cast<float>(m.take), dr = l.bp.cr * static_cast<float>(l.take), di = l.bp.ci * static_cast<float>(l.take);
    const float share = static_cast<float>(m.motion), other = static_cast<float>(l.motion);
    float a = m.bp.wr, b = m.bp.wi, c = l.bp.wr, d = l.bp.wi;
    for (size_t i = 0; i < n; i++) {
      float a1 = a - cm * a, c1 = c - dm * c, b1 = b - cm * b, d1 = d - dm * d;
      a1 -= pi * b, c1 -= qi * d, b1 += pi * a, d1 += qi * c;
      if (DRIVEN) {
        const float x = u[i];
        a1 += cr * x, c1 += dr * x, b1 += ci * x, d1 += di * x;
      }
      a = a1, b = b1, c = c1, d = d1;
      out[i] += a + c;
      if (OWN) own[i] += share * a + other * c;
    }
    m.bp.wr = a, m.bp.wi = b, l.bp.wr = c, l.bp.wi = d;
  }
  template <bool DRIVEN>
  __attribute__((always_inline)) static inline void one(Mode& m, const float* __restrict u, float* __restrict out, float* __restrict own, size_t n) {
    const float cm = m.bp.cmHeld, pi = m.bp.piHeld, cr = m.bp.cr * static_cast<float>(m.take), ci = m.bp.ci * static_cast<float>(m.take), share = static_cast<float>(m.motion);
    float a = m.bp.wr, b = m.bp.wi;
    for (size_t i = 0; i < n; i++) {
      float a1 = a - cm * a - pi * b, b1 = b - cm * b + pi * a;
      if (DRIVEN) a1 += cr * u[i], b1 += ci * u[i];
      a = a1, b = b1;
      out[i] += a;
      if (own) own[i] += share * a;
    }
    m.bp.wr = a, m.bp.wi = b;
  }
#endif

  // A body's sound this frame, its motion left in `own`.
  MC_CELLS_HOT_CODE static real run(Body& b) {
#if MC_CELLS_FAST
    // (a spring's loop is 45 ms long: silence has gone round it twice)
    if (std::fabs(b.exc) > 1e-9f) b.quiet = 0;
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
    const float u = b.exc - b.before[1];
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
  bool hasBoard_ = false, links_ = false;
  double tuned_ = 440, ring_ = 4;  // its fundamental and its ring now
  real k_ = real(0.08), spread_ = 1;
  std::vector<real> burst_;
  Delay toBoard_, fromBoard_;
  std::vector<Waiting> waiting_;
  std::vector<Strike> strikes_;
  bool hushed_ = false;
  uint32_t noise_ = 0x6d2b79f5;  // the bow's
};

}  // namespace mc::cells::render
