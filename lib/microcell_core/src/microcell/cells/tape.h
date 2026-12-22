// A sound tape (cells' tape.ts, `write=&mix`): a strip that a mix is written onto and heads read back, looping where it
// has a length=. Run a frame at a time, so a render in chunks is the render whole.
//
// What is written goes onto a bus with the tape's hiss (hiss=, pink noise, each channel its own); a loop of its length
// takes the bus back round through its wear, a low-pass at tone= (no corner: -6 dB), a saturation that never adds gain
// (tanh(k x) / k, k = 1 + 4 drive=, as a 2048-point curve), and what erasing leaves (1 - erase=). Each head reads the
// bus at= seconds behind, its print-through print= as loud printgap= before it, a flying head's place swinging by
// wander= at wanderhz=; dropouts (dropout= a second) dip every head to .08. Every distance is divided by the tape's
// speed (speed()), ramped from one point to the next, read between two frames where it falls between them. Both
// channels, as a stereo bus carries them. All of the bus a head can reach is kept: four times its longest distance and
// a second, 179 s at most (a tape of 4 s holds 17 s: 6.5 MB of stereo at 48 kHz, for a board with the PSRAM for it).
//
// Left out, as here nothing hands them in: a strip laid before play (decision 117) and a hand on the reel (decision
// 138). A head's processors are left out as cells' renderer leaves them out (decision 116).
// Lifted from yggi/cells src/engine/tape.ts @ v0.40.1.
#pragma once

#include <cmath>
#include <memory>
#include <string>
#include <vector>

#include "render.h"
#include "tapespec.h"

namespace mc::cells::render {

using mc::cells::TapeSpec;

class SoundTape {
 public:
  static constexpr double TAPE_REACH = 179;  // the longest a head reaches back (s)
  static constexpr long QUANTUM = 128;       // Web Audio's render quantum: the least a delay in a loop delays (frames)
  static constexpr double NEAREST = 0.001;   // a head's least distance (s)
  static constexpr int CURVE = 2048;         // a WaveShaper curve's points

  // A delay's time over time: ramped linearly from one point to the next, held before the first and after the last.
  class Ramp {
   public:
    explicit Ramp(double v0) : v0_(v0) {}
    void push(double at, double value) {
      // (a point at or before one already given replaces those after it: windows may meet at their ends)
      while (!p_.empty() && p_.back().at >= at) p_.pop_back();
      p_.push_back({at, value});
      if (i_ > p_.size() - 1) i_ = p_.empty() ? 0 : p_.size() - 1;
    }
    double at(double t) {
      if (p_.empty() || t < p_[0].at) return v0_;
      while (i_ + 1 < p_.size() && p_[i_ + 1].at <= t) i_++;
      // (what is behind is dropped: times only grow)
      if (i_ > 64) {
        p_.erase(p_.begin(), p_.begin() + static_cast<long>(i_));
        i_ = 0;
      }
      const Pt& a = p_[i_];
      if (i_ + 1 >= p_.size()) return a.value;
      const Pt& b = p_[i_ + 1];
      return a.value + ((b.value - a.value) * (t - a.at)) / (b.at - a.at);
    }

   private:
    struct Pt {
      double at, value;
    };
    double v0_;
    std::vector<Pt> p_;
    size_t i_ = 0;
  };

  // A gain moved by setTargetAtTime: toward each target from its time, by its time constant, a frame at a time.
  class Target {
   public:
    void set(double at, double target, double tau) {
      size_t i = ev_.size();
      while (i > 0 && ev_[i - 1].at > at) i--;
      ev_.insert(ev_.begin() + static_cast<long>(i), {at, target, tau});
    }
    double step(double t, double rate) {
      while (!ev_.empty() && ev_[0].at <= t) now_ = ev_.front(), ev_.erase(ev_.begin());
      if (value_ != now_.target) {
        value_ += (now_.target - value_) * (1 - std::exp(-1 / (now_.tau * rate)));
        if (std::fabs(value_ - now_.target) < 1e-12) value_ = now_.target;
      }
      return value_;
    }

   private:
    struct Ev {
      double at, target, tau;
    };
    std::vector<Ev> ev_;
    Ev now_{0, 1, 1};
    double value_ = 1;
  };

  struct Head {
    std::string name;
    double at, wander, wanderhz;
    Ramp delay;
    bool hasPrint;
    Ramp print;
    Target gain;
    double out[2] = {0, 0};  // its read this frame, each channel
  };

  // `block`: the most frames written between two writes of the block's start (the input's length); `pink`: the pink
  // noise its hiss reads (noise(1, rate)).
  SoundTape(const TapeSpec& tp, double rate, long block, Noise pink) : tp_(tp), rate_(rate), pink_(std::move(pink)) {
    input[0].assign(static_cast<size_t>(block), 0);
    input[1].assign(static_cast<size_t>(block), 0);
    double longest = std::max(tp.length, 0.05);
    for (const auto& h : tp.heads) longest = std::max(longest, h.at);
    maxDelay_ = std::max(std::min(TAPE_REACH, longest * 4 + 1), 1.0);
    size_ = static_cast<long>(std::ceil(maxDelay_ * rate)) + 2;
    bus_[0].assign(static_cast<size_t>(size_), 0.f);
    bus_[1].assign(static_cast<size_t>(size_), 0.f);
    if (tp.length > 0) {
      const double k = 1 + 4 * std::max(0.0, tp.drive);
      curve_.resize(CURVE);
      for (int i = 0; i < CURVE; i++) curve_[static_cast<size_t>(i)] = static_cast<float>(std::tanh((static_cast<double>(i) / (CURVE - 1) * 2 - 1) * k) / k);
      // (flat: a resonant corner would lift the loop's gain above what erasing leaves)
      for (Biquad& b : loss_) b.set(tp.tone, -6, rate);
      loop_ = std::make_unique<Ramp>(tp.length);
    }
    for (const auto& h : tp.heads) {
      const double at = std::max(NEAREST, h.at);
      const bool pr = tp.print > 0 && h.at > tp.printgap;
      heads.push_back({h.name, at, h.wander, h.wanderhz, Ramp(at), pr, Ramp(h.at - tp.printgap), Target{}, {0, 0}});
    }
  }

  const std::string& name() const { return tp_.name; }

  // Its speed at these points (seconds of the render): every distance divided by it, ramped to there; dropouts where
  // they fall.
  void speed(double at, double speed) {
    auto hash = [&](double k) {
      const double x = std::sin(k * 127.1 + static_cast<double>(tp_.name.size()) * 311.7) * 43758.5453;
      return x - std::floor(x);
    };
    if (!std::isfinite(at) || !std::isfinite(speed)) return;
    const double s = std::max(0.02, speed);
    if (loop_) loop_->push(at, clamp(tp_.length / s));
    for (Head& h : heads) {
      if (h.wander > 0) h.delay.push(at, clamp((h.at + h.wander * std::sin(2 * M_PI * h.wanderhz * at)) / s));
      else h.delay.push(at, clamp(h.at / s));
      if (h.hasPrint) h.print.push(at, clamp((h.at - tp_.printgap) / s));
    }
    if (tp_.dropout > 0 && hash(std::floor(at * 20)) < tp_.dropout / 20)
      for (Head& h : heads) {
        h.gain.set(at, 0.08, 0.005);
        h.gain.set(at + 0.03 + hash(std::floor(at * 20) + 7) * 0.05, 1, 0.01);
      }
  }

  // Each head's read at `frame` (heads[].out): what was written at least a frame before.
  void read(long frame) {
    const double t = static_cast<double>(frame) / rate_;
    for (Head& h : heads) {
      const double g = h.gain.step(t, rate_);
      const double d = h.delay.at(t);
      const double p = h.hasPrint ? h.print.at(t) : 0;
      for (int ch = 0; ch < 2; ch++) h.out[ch] = g * (at(ch, d, 1) + (h.hasPrint ? tp_.print * at(ch, p, 1) : 0));
    }
  }

  // Write `frame`, `i` its place in the block: what is recorded (`input`), the hiss, and the loop come round.
  void write(long frame, long i) {
    const double t = static_cast<double>(frame) / rate_;
    const bool hiss = tp_.hiss > 0 && pink_ && !pink_->empty();
    const long n = hiss ? static_cast<long>(pink_->size()) : 1;
    for (int ch = 0; ch < 2; ch++) {
      double x = input[ch][static_cast<size_t>(i)] + (hiss ? tp_.hiss * (*pink_)[static_cast<size_t>((frame + (ch ? n >> 1 : 0)) % n)] : 0);
      input[ch][static_cast<size_t>(i)] = 0;
      // (round the loop: a delay in a cycle, a render quantum at least)
      if (loop_) x += (1 - tp_.erase) * shape(static_cast<double>(loss_[ch].run(static_cast<real>(at(ch, loop_->at(t), QUANTUM)))));
      bus_[ch][static_cast<size_t>(w_)] = static_cast<float>(x);
    }
    w_ = (w_ + 1) % size_;
  }

  std::vector<double> input[2];  // what is written to it this block, each channel
  std::vector<Head> heads;

 private:
  double clamp(double v) const { return std::min(maxDelay_ - 0.01, std::max(NEAREST, v)); }
  // The bus `seconds` ago on channel `ch`, read between two frames where it falls between them.
  double at(int ch, double seconds, double least) const {
    const double exact = seconds * rate_;
    // (a distance a whole number of frames but for rounding reads that frame)
    const double d = std::max(least, std::fabs(exact - std::round(exact)) < 1e-6 ? std::round(exact) : exact);
    const long whole = static_cast<long>(std::floor(d));
    const double frac = d - static_cast<double>(whole);
    const std::vector<float>& z = bus_[ch];
    const long a = (((w_ - whole) % size_) + size_) % size_;
    const long b = (a - 1 + size_) % size_;
    return static_cast<double>(z[static_cast<size_t>(a)]) * (1 - frac) + static_cast<double>(z[static_cast<size_t>(b)]) * frac;
  }
  // A WaveShaper's curve read as Web Audio reads it: between its points, its ends beyond them.
  double shape(double x) const {
    const double v = (static_cast<double>(CURVE - 1) / 2) * (x + 1);
    if (v <= 0) return curve_.front();
    if (v >= CURVE - 1) return curve_.back();
    const long k = static_cast<long>(std::floor(v));
    const double f = v - static_cast<double>(k);
    return (1 - f) * curve_[static_cast<size_t>(k)] + f * curve_[static_cast<size_t>(k + 1)];
  }

  TapeSpec tp_;
  double rate_;
  Noise pink_;
  std::vector<float> bus_[2];
  long size_ = 0, w_ = 0;
  double maxDelay_ = 1;
  std::vector<float> curve_;
  Biquad loss_[2] = {Biquad(Biquad::Lowpass), Biquad(Biquad::Lowpass)};
  std::unique_ptr<Ramp> loop_;
};

}  // namespace mc::cells::render
