#pragma once
#include <algorithm>
#include <cmath>
#include <cstdint>

#include "sense.h"

namespace mc::sig {

// ============================================================================
// A bare pin that calibrates itself, felt by all three of sense.h's ways at once (in/sense_round.h reads them): one
// contact with its speed, out of what each way says. Nothing is learned beforehand:
//
//   rest       what each way reads at the start, then its slow drift
//   touched    as soon as one way has moved by its threshold: a tenth of its range, and eight times what it wanders
//   contact    each way that is moved so far says how much of its own range that is; a Kalman filter joins them, the
//              steadier the way the more it counts, into 0 to 1 and a speed. A way that feels nothing has no say: a
//              finger on a wire moves the touch count and leaves the resistance open, a wet sponge the other way round
//   velocity   the contact's highest speed in STRIKE_S, against the strikes before it
//   pressure   the contact, against the holds before it
//   a new rest something clipped to it is a touch that stands still, as no hand does: after STILL_S it is let go
//
// The ranges take half the step to a harder touch and a small one to a softer, so they settle near the hardest of the
// usual ones: one stray blow doesn't dull the rest, and a lighter player has the whole range in some tens of touches.
// The chip's touch count at its end (a thing that conducts, or metal so large that a charge outlasts its time) says that
// it is touched and not how much; the other two then do.
// Readings are given as their logarithm (sense.h). Pure.
// ============================================================================

class Contact {
public:
  static constexpr float FULL_COUNT = 4.1e6f;  // the touch counter's end is 2^22 - 1
  static constexpr float CONDUCTS = 0.8f * MOST_OHMS;  // under it something conducts to GND
  static constexpr float LEAST = 0.1f;         // the smallest range
  static constexpr float STRIKE_S = 0.010f;    // from the first reading over the threshold to the note
  static constexpr float STILL_S = 10;
  static constexpr int SETTLE = 16;            // readings averaged into the first rest
  static constexpr uint8_t KNOWN = 200;        // touches counted no further
  static constexpr uint8_t ALL = (1 << WAYS) - 1;

  // What it has found, to be kept over a restart: each way's range, how many touches moved that way, the hardest usual
  // strike in ranges a second; and the way that has felt them best
  struct Found {
    float full[WAYS] = {}, hit = 0;
    uint8_t touches[WAYS] = {};
    Way way = Way::Touch;
    bool falls = false;  // the resistance does, pressed
    uint8_t times() const { return touches[static_cast<int>(way)]; }
    float range() const { return full[static_cast<int>(way)]; }
  };

  // `ways`: which may be used, a bit each
  void begin(const Found& f, uint8_t ways = ALL) {
    found_ = f, allowed_ = ways;
    for (int w = 0; w < WAYS; ++w)
      if (!(found_.full[w] > 0)) found_.full[w] = sensingOf(static_cast<Way>(w)).full, found_.touches[w] = 0;
    if (!(found_.hit > 0)) found_.hit = HIT;
    recalibrate();
  }

  const Found& found() const { return found_; }
  uint8_t ways() const { return allowed_; }
  bool ready() const { return settled_ >= SETTLE; }
  bool open() const { return open_; }        // touched, its strike being measured or done
  bool touched() const { return open_ && struck_; }
  float amount() const { return amount_; }   // before the threshold too: a hand coming near
  float pressure() const { return touched() ? amount_ : 0; }
  float velocity() const { return velocity_; }
  float speed() const { return v_; }         // ranges a second

  // A reading of every way, as logarithms; `dt` seconds since the last. TouchEvents back.
  uint8_t update(const float z[WAYS], float dt) {
    dt = std::min(0.1f, std::max(1e-4f, dt));
    if (!ready()) return settle(z), 0;
    float most = 0;
    bool ended = false;
    float moved[WAYS], over[WAYS];
    for (int w = 0; w < WAYS; ++w) {
      Read& r = read_[w];
      moved[w] = z[w] - r.rest;
      const float d = towardsTouch(w, moved[w]);
      over[w] = allowed_ >> w & 1 ? d / threshold(w) : 0;
      if (w == TOUCH && z[w] >= std::log(FULL_COUNT) && over[w] > 0) ended = true;
      most = std::max(most, over[w]);
    }
    uint8_t ev = 0;
    if (!open_) {
      // (the count's one reading is enough; the other two are single looks at a pin that hums, and are looked at twice)
      const bool sure = over[TOUCH] >= 1 || (most >= 1 && ++seen_ >= 2);
      if (most < 1) seen_ = 0;
      if (sure) start(z);
      else rest(z, moved, over, dt);
    }
    if (open_) {
      follow(z, moved, over, ended, dt);
      if (most < 0.6f) {
        if (struck_) ev |= TOUCH_OFF, learn();
        open_ = struck_ = false, seen_ = 0;
      } else if (!struck_ && (since_ += dt) >= STRIKE_S) {
        struck_ = true;
        velocity_ = std::max(0.01f, clamp01(top_v_ / found_.hit));
        ev |= TOUCH_ON;
      }
      if (open_ && still(z, dt)) {
        if (struck_) ev = (ev & TOUCH_ON) ? 0 : TOUCH_OFF;
        for (uint8_t& n : found_.touches) n = 0;  // (another thing hangs on it now: its ranges are found anew)
        recalibrate();
        return ev;
      }
    }
    if (!open_) x_ = v_ = 0, amount_ = near(moved);
    else amount_ = clamp01(x_);
    return ev;
  }

private:
  enum { TOUCH = static_cast<int>(Way::Touch), CHARGE = static_cast<int>(Way::Charge), RESISTANCE = static_cast<int>(Way::Resistance) };
  // The lowest thresholds, by way, and the first touch's, whose size nobody knows
  static constexpr float FINEST[WAYS] = {0.03f, 0.08f, 0.2f}, FRESH[WAYS] = {0.05f, 0.1f, 0.2f};
  // The least it is taken to wander: a count, a cycle of the processor's clock in a fill, the converter's step
  static constexpr float QUIET[WAYS] = {0.0005f, 0.006f, 0.01f};
  static constexpr float HIT = 100;            // the first strike's speed to be loud: a range in 10 ms
  static constexpr float AGREE = 0.03f;        // how far two ways, both right, differ over a touch
  static constexpr float JUMP = 0.12f;         // a step this far off what was expected is a strike, not a hold
  static constexpr float FAST = 8000, SLOW = 300;  // ranges a second, a second: how hard the contact may turn

  struct Read {
    float rest = 0, noise = 0, last = 0;  // noise: from reading to reading, so a hand coming near slowly isn't any
    float jitter = 0;                     // the same while touched, where a hand brings the mains' hum with it
    float top = 0, low = 0, high = 0;     // of this touch: the furthest it moved; since it last stirred
  };
  Read read_[WAYS];
  Found found_;
  uint8_t allowed_ = ALL;
  int settled_ = 0, seen_ = 0;
  bool open_ = false, struck_ = false, ended_ = false;
  float x_ = 0, v_ = 0, p_[3] = {};  // the contact, its speed, and how unsure of both: xx, xv, vv
  float since_ = 0, still_ = 0, top_v_ = 0, velocity_ = 0, amount_ = 0;

  void recalibrate() {
    settled_ = seen_ = 0, open_ = struck_ = ended_ = false;
    x_ = v_ = amount_ = 0;
    for (Read& r : read_) r = Read{};
  }
  float threshold(int w) const {
    const float range = found_.touches[w] ? std::min(LIGHT, 0.1f * found_.full[w]) : FRESH[w];
    return std::max({range, FINEST[w], 8 * read_[w].noise});
  }
  // How far a reading has moved the way a touch moves it. A resistance goes either way, a pressure sensor's down and a
  // light sensor's up where it is shaded, until the first touch has said which.
  float towardsTouch(int w, float moved) const {
    if (w != RESISTANCE) return moved;
    return !found_.touches[w] ? std::fabs(moved) : found_.falls ? -moved : moved;
  }
  static float share(float dt, float tau) { return 1 - std::exp(-dt / tau); }

  void settle(const float* z) {
    ++settled_;
    for (int w = 0; w < WAYS; ++w) {
      Read& r = read_[w];
      r.rest += (z[w] - r.rest) / static_cast<float>(settled_);
      if (settled_ > 1) r.noise += (std::fabs(z[w] - r.last) - r.noise) / static_cast<float>(settled_ - 1);
      r.last = z[w];
      if (settled_ == SETTLE) r.noise = std::max(r.noise, QUIET[w]);
    }
  }
  // Free: each way's rest followed, quickly where it falls and nothing can be pressing, and its wandering
  void rest(const float* z, const float* moved, const float* over, float dt) {
    for (int w = 0; w < WAYS; ++w) {
      Read& r = read_[w];
      if (towardsTouch(w, moved[w]) < 0) r.rest += share(dt, 0.25f) * moved[w];
      else if (over[w] < 0.6f) r.rest += share(dt, 4) * moved[w];
      // (never more than keeps a plain touch over the threshold)
      r.noise = std::max(QUIET[w], r.noise + share(dt, 0.5f) * (std::min(std::fabs(z[w] - r.last), 0.1f) - r.noise));
      r.last = z[w];
    }
  }
  void start(const float* z) {
    open_ = true, struck_ = ended_ = false;
    since_ = still_ = top_v_ = 0;
    // (from where the reading before had it: a soft strike crosses the threshold late, and hasn't jumped there)
    float before[WAYS];
    for (int w = 0; w < WAYS; ++w) before[w] = read_[w].last - read_[w].rest;
    x_ = near(before), v_ = 0, p_[0] = AGREE * AGREE, p_[1] = 0, p_[2] = 1;
    for (int w = 0; w < WAYS; ++w) read_[w].top = 0, read_[w].jitter = read_[w].noise, read_[w].low = read_[w].high = z[w];
  }
  // Touched: the contact expected, then corrected by every way that feels it
  void follow(const float* z, const float* moved, const float* over, bool ended, float dt) {
    ended_ = ended_ || ended;
    float far = 0;
    int feel = 0;
    for (int w = 0; w < WAYS; ++w)
      if (feels(w, over, ended)) ++feel, far = std::max(far, std::fabs(of(w, moved) - (x_ + v_ * dt)));
    const float a = (!struck_ || far > JUMP) ? FAST : SLOW, a2 = a * a, dt2 = dt * dt;
    x_ += v_ * dt;
    p_[0] += dt * (2 * p_[1] + dt * p_[2]) + a2 * dt2 * dt2 / 4;
    p_[1] += dt * p_[2] + a2 * dt2 * dt / 2;
    p_[2] += a2 * dt2;
    for (int w = 0; w < WAYS; ++w) {
      Read& r = read_[w];
      if (feels(w, over, ended)) {
        const float off = std::max(r.noise, r.jitter) / found_.full[w];
        correct(of(w, moved), off * off + AGREE * AGREE);
        if (std::fabs(moved[w]) > std::fabs(r.top)) r.top = moved[w];
      }
      r.jitter += share(dt, 0.05f) * (std::fabs(z[w] - r.last) - r.jitter);
      r.last = z[w];
    }
    if (!feel) correct(ended ? 1.0f : 0.0f, AGREE * AGREE);
    if (!struck_) top_v_ = std::max(top_v_, v_);
  }
  static bool feels(int w, const float* over, bool ended) { return over[w] >= 1 && !(w == TOUCH && ended); }
  // (a little past the range counts: it is what widens it)
  float of(int w, const float* moved) const { return std::min(1.5f, std::fabs(moved[w]) / found_.full[w]); }
  void correct(float x, float r) {
    const float s = p_[0] + r, kx = p_[0] / s, kv = p_[1] / s, d = x - x_;
    x_ += kx * d, v_ += kv * d;
    p_[2] -= kv * p_[1], p_[1] -= kx * p_[1], p_[0] -= kx * p_[0];
  }
  // How near, untouched
  float near(const float* moved) const {
    float x = 0;
    for (int w = 0; w < RESISTANCE; ++w)
      if (allowed_ >> w & 1 && moved[w] > 4 * read_[w].noise) x = std::max(x, clamp01(moved[w] / found_.full[w]));
    return x;
  }

  // `range` moved towards the `n`th touch's height
  static float towards(float range, float height, int n) {
    return range + (n == 0 ? 1.0f : height > range ? 0.5f : std::max(0.04f, 0.5f / static_cast<float>(n))) * (height - range);
  }
  // A touch has ended: each way that felt it all has its range moved, and the clearest of them is the pin's
  void learn() {
    float best = 0, was = 1, now = 1;
    int lead = -1;
    for (int w = 0; w < WAYS; ++w) {
      const float top = std::fabs(read_[w].top);
      if (top < threshold(w) || (w == TOUCH && ended_)) continue;
      const float before = found_.full[w], clear = std::min(40.0f, top / read_[w].noise) * (w == TOUCH ? 1.25f : 1.0f);
      found_.full[w] = std::max(LEAST, towards(before, top, found_.touches[w]));
      if (found_.touches[w] < KNOWN) ++found_.touches[w];
      if (w == RESISTANCE) found_.falls = read_[w].top < 0;
      if (clear > best) best = clear, lead = w, was = before, now = found_.full[w];
    }
    if (lead < 0) return;  // (the counter's end alone: a touch, and no measure of one)
    const int n = found_.touches[lead] - 1;
    found_.way = static_cast<Way>(lead);
    // (speeds are in ranges a second, and the range has changed)
    found_.hit = std::max(5.0f, towards(found_.hit * was / now, top_v_ * was / now, n));
  }

  // A hold without a hand's unrest for STILL_S. Of two contacts shut nobody can say, so a pin that conducts now and
  // didn't stays touched; one that did and doesn't any more has lost what hung there.
  bool still(const float* z, float dt) {
    still_ += dt;
    if (ended_ || (allowed_ >> RESISTANCE & 1 && z[RESISTANCE] < std::log(CONDUCTS) && read_[RESISTANCE].rest > z[RESISTANCE] + threshold(RESISTANCE))) return still_ = 0, false;
    for (int w = 0; w < WAYS; ++w) {
      Read& r = read_[w];
      if (!(allowed_ >> w & 1)) continue;
      r.low = std::min(r.low, z[w]), r.high = std::max(r.high, z[w]);
      if (r.high - r.low > std::max(w == TOUCH ? 0.01f : 0.05f, 8 * r.noise)) {
        for (int k = 0; k < WAYS; ++k) read_[k].low = read_[k].high = z[k];
        still_ = 0;
        break;
      }
    }
    return still_ >= STILL_S;
  }
};

}  // namespace mc::sig
