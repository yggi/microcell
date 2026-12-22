// Clocks that turn physically (cells' physics.ts): a meter with a motor= (Motor), and a cell on a belt= (Belt). Each
// warps its clock's time: nominal time (where the clock would be, ideal) against real seconds, worked out in fixed
// steps of 2 ms as far as asked. Each step is the same sum in the same order as cells', so a time read here is cells'
// time; only a mark of the state every CHUNK steps is kept, and a chunk worked out again from its mark when it is read
// (16 to 56 bytes a half second, against cells' 16 to 64 bytes a step). A hand on a clock (live only) isn't read here.
// Lifted from yggi/cells src/engine/physics.ts @ v0.40.1 (makeWarp, beltWarp).
#pragma once

#include <algorithm>
#include <cmath>
#include <vector>

namespace mc {
namespace cells {

// How a clock's time goes: nominal seconds covered at a real second, and back.
class Motion {
 public:
  static constexpr double DT = 0.002;
  static constexpr double HORIZON = 3600;  // an hour of physics; past that, the last speed carries on
  virtual ~Motion() = default;
  // Nominal seconds covered at real second t.
  virtual double nominal(double t) const = 0;
  // The real second at which nominal second s is reached (infinity: never, it has stopped).
  virtual double real(double s) const = 0;
  // When it comes to rest (wind= run down), in real seconds; negative if it never does.
  virtual double stopsAt() const { return -1; }
  // How fast it runs at real second t (1: on tempo).
  double speed(double t) const {
    const double h = 0.01, a = std::max(0.0, t - h);
    return std::max(0.0, (nominal(t + h) - nominal(a)) / (t + h - a));
  }
};

// The integration both share: Body says what a state is, how a step of 2 ms moves it (true: it has come to rest), and
// its time after it (`top`: never running back).
template <class Body>
class Physics : public Motion {
 public:
  static constexpr long CHUNK = 256;
  using State = typename Body::State;

  explicit Physics(Body body) : body_(std::move(body)) {
    marks_.push_back(State{});
    now_ = State{};
  }

  double nominal(double t) const override {
    if (t <= 0) return 0;
    extend(t + DT);
    const double i = t / DT;
    if (i >= static_cast<double>(n_)) return Body::past(now_, stopped_, t - static_cast<double>(n_) * DT);
    const long k = static_cast<long>(std::floor(i));
    const double a = topAt(k), b = topAt(k + 1);
    return a + (b - a) * (i - static_cast<double>(k));
  }

  double real(double s) const override {
    if (s <= 0) return 0;
    const double cap = static_cast<double>(n_) * DT + 60;
    while (!stopped_ && now_.top < s && static_cast<double>(n_) * DT < std::min(HORIZON, cap)) extend(static_cast<double>(n_) * DT + 10);
    if (now_.top < s) return Body::beyond(now_, stopped_, static_cast<double>(n_) * DT, s);
    // (the first step that reaches s: its chunk by the marks, then within it)
    long mlo = 0, mhi = static_cast<long>(marks_.size()) - 1;
    if (marks_[static_cast<size_t>(mhi)].top < s) mlo = mhi;
    else
      while (mhi - mlo > 1) {
        const long mid = (mlo + mhi) >> 1;
        if (marks_[static_cast<size_t>(mid)].top < s) mlo = mid;
        else mhi = mid;
      }
    long lo = mlo * CHUNK, hi = std::min(n_, (mlo + 1) * CHUNK);
    while (hi - lo > 1) {
      const long mid = (lo + hi) >> 1;
      if (topAt(mid) < s) lo = mid;
      else hi = mid;
    }
    const double tl = topAt(lo), span = topAt(hi) - tl;
    return (static_cast<double>(lo) + (span > 0 ? (s - tl) / span : 0)) * DT;
  }

  double stopsAt() const override {
    if (!body_.stops()) return -1;
    extend(HORIZON);
    return stopped_ ? static_cast<double>(n_) * DT : -1;
  }

 private:
  void extend(double until) const {
    while (!stopped_ && static_cast<double>(n_) * DT < std::min(until, HORIZON)) {
      stopped_ = body_.step(n_, now_);
      n_++;
      if (n_ % CHUNK == 0) marks_.push_back(now_);
    }
  }
  // The time after k steps (k at most those worked out).
  double topAt(long k) const {
    const long c = k / CHUNK;
    if (c != cached_ || k > cachedTo_) {
      State x = marks_[static_cast<size_t>(c)];
      cache_[0] = x.top;
      const long to = std::min(n_, (c + 1) * CHUNK);
      for (long j = c * CHUNK; j < to; j++) {
        body_.step(j, x);
        cache_[static_cast<size_t>(j + 1 - c * CHUNK)] = x.top;
      }
      cached_ = c, cachedTo_ = to;
    }
    return cache_[static_cast<size_t>(k - c * CHUNK)];
  }

  Body body_;
  mutable std::vector<State> marks_;  // the state after each CHUNK steps, from 0
  mutable State now_;                 // the state after the steps worked out
  mutable long n_ = 0;                // steps worked out
  mutable bool stopped_ = false;
  mutable long cached_ = -1, cachedTo_ = 0;
  mutable double cache_[CHUNK + 1] = {};
};

// A meter with a motor (physics.ts makeWarp): its motor pulls towards the tempo with a torque that falls to nothing at
// full speed; a spring that winds down (wind= seconds) holds its pull, then gives out, 1 - (t/wind)^4, and the clock
// coasts to a stop; wow= swings the motor's target by that share 0.55 times a second.
//     M dv/dt = motor (target - v) spring(t) - F v,       v(0) = 0
struct Motor {
  double motor, mass, friction, wind, wow;
  struct State {
    double top = 0, v = 0;  // nominal time, speed
  };
  bool stops() const { return std::isfinite(wind); }
  bool step(long i, State& x) const {
    const double t = static_cast<double>(i) * Motion::DT;
    const double spring = std::isfinite(wind) ? std::max(0.0, 1 - std::pow(t / wind, 4)) : 1;
    const double target = 1 + wow * std::sin(2 * M_PI * 0.55 * t);
    x.v += ((motor * (target - x.v) * spring - friction * x.v) / mass) * Motion::DT;
    if (!std::isfinite(x.v)) x.v = 0;
    if (x.v < 0) x.v = 0;
    x.top = x.top + x.v * Motion::DT;
    // (run down: no torque left and hardly moving, 2% of its speed)
    return spring == 0 && x.v < 0.02;
  }
  // (past what's worked out: stopped there, or the last speed carrying on; a time never reached)
  static double past(const State& x, bool stopped, double dt) { return stopped ? x.top : x.top + dt * x.v; }
  static double beyond(const State& x, bool stopped, double t, double s) {
    if (stopped || x.v <= 1e-9) return INFINITY;
    return t + (s - x.top) / x.v;
  }
};
using MotorWarp = Physics<Motor>;

inline MotorWarp* makeMotor(double motor, double mass, double friction, double wind, double wow) {
  return new MotorWarp(Motor{std::max(1e-6, motor), mass, friction, wind, wow});
}

// A belt (physics.ts beltWarp): the cell is a body (mass=) pulled towards where its driver would put it (x, in the
// driver's nominal seconds) by a spring (belt=, its stiffness) with damping (damping=). Past its grip (slip=) the belt
// slips: the pull can't grow, and the cell falls behind for good. Its time never runs backwards: where it would, it holds.
struct Belt {
  double k, m, c, slip;
  const Motion* driver;  // (null: its driver turns ideally)
  struct State {
    double top = 0, y = 0, v = 0, off = 0, px = 0, still = 0;
  };
  bool stops() const { return false; }
  double x(double t) const { return driver ? driver->nominal(t) : t; }
  bool step(long i, State& s) const {
    const double t = static_cast<double>(i) * Motion::DT;
    const double xt = x(t + Motion::DT);
    const double xv = (xt - s.px) / Motion::DT;
    double stretch = xt - s.off - s.y;
    if (k * std::fabs(stretch) > slip) {
      // (slipping: the belt gives, what it can't pull is lost)
      const double keep = ((stretch > 0 ? 1 : stretch < 0 ? -1 : 0) * slip) / k;
      s.off += stretch - keep;
      stretch = keep;
    }
    s.v += ((k * stretch + c * (xv - s.v)) / m) * Motion::DT;
    if (!std::isfinite(s.v)) s.v = 0;
    s.y += s.v * Motion::DT;
    s.top = std::max(s.top, s.y);
    s.px = xt;
    // (at rest: its driver stopped, the cell still, the belt relaxed; it moves no more)
    s.still = std::fabs(xv) < 1e-6 && std::fabs(s.v) < 1e-4 && std::fabs(stretch) < 1e-4 ? s.still + Motion::DT : 0;
    return s.still > 0.5;
  }
  static double past(const State& x, bool, double) { return x.top; }
  static double beyond(const State&, bool, double, double) { return INFINITY; }
};
using BeltWarp = Physics<Belt>;

inline BeltWarp* makeBelt(double belt, double mass, double damping, double slip, const Motion* driver) {
  const double k = std::max(1e-3, belt), m = std::max(1e-3, mass);
  return new BeltWarp(Belt{k, m, std::isnan(damping) ? 0.6 * std::sqrt(k * m) : damping, slip, driver});
}

}  // namespace cells
}  // namespace mc
