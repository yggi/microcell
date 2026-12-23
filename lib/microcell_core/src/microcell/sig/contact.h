#pragma once
#include <algorithm>
#include <cmath>
#include <cstdint>

#include "sense.h"

namespace mc::sig {

// ============================================================================
// A bare pin that calibrates itself, felt by all three of sense.h's ways at once (in/sense_round.h reads them): one
// contact with its speed, out of what each way says. Nothing has to be learned beforehand. Three things run at three
// speeds, so that none is taken for another:
//
//   slow     where the pin rests. A base is measured once, untouched (Base: at the start, or learned and kept), and the
//            rest wanders from it over seconds, no further than DRIFT and only while nothing is touched. The ranges, one
//            a way, move with every touch, half the step to a harder one and a small one to a softer
//   medium   how near a hand is (proximity) and, touched, how firm (pressure), smoothed over some 20 ms
//   fast     the gate, looked at in every reading by itself
//
// The gate opens on a flank: a rise by a way's threshold (a tenth of its range, eight times what it wanders) out of what
// it read a moment ago. A hand that comes slowly has to come a good way further to be a touch: until then it is near.
// It closes when the way that felt the touch best falls back to the threshold, or by most of what the touch had moved it.
// The second matters most: a neighbour still held, or the hand still near, leaves a pin a little above its rest, and a
// gate that waited for the rest itself would hang. What is left then is the ground the next touch has to rise from.
//
// Velocity is the contact's highest speed around the flank, against the strikes before it: a Kalman filter joins the
// ways into 0 to 1 and a speed, the steadier the way the more it counts. A way that feels nothing has no say: a finger
// on a wire moves the touch count and leaves the resistance open, a wet sponge the other way round.
// Something clipped on is a touch that stands still, as no hand does: after STILL_S it is let go and is the new base.
//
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
  static constexpr float STILL_S = 10, SHUT_S = 30;  // two contacts shut are as still as a clip, and may stay so longer
  static constexpr float DRIFT[WAYS] = {0.25f, 0.4f, 0.7f};  // how far the rest may wander from the base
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

  // Where it rests untouched and how much it wanders there, each way
  struct Base {
    float rest[WAYS] = {}, noise[WAYS] = {};
    bool known = false;
  };

  // `ways`: which may be used, a bit each. With a base known it plays from the first reading on: what is above the base
  // then may be a hand, and is no touch until it rises further.
  void begin(const Found& f, uint8_t ways = ALL) { begin(f, ways, Base{}); }
  void begin(const Found& f, uint8_t ways, const Base& b) {
    found_ = f, allowed_ = ways;
    for (int w = 0; w < WAYS; ++w)
      if (!(found_.full[w] > 0)) found_.full[w] = sensingOf(static_cast<Way>(w)).full, found_.touches[w] = 0;
    if (!(found_.hit > 0)) found_.hit = HIT;
    recalibrate();
    if (!b.known) return;
    base_ = b, settled_ = SETTLE, fresh_ = true;
    for (int w = 0; w < WAYS; ++w) read_[w].rest = b.rest[w], read_[w].noise = std::max(QUIET[w], b.noise[w]);
  }

  const Base& base() const { return base_; }
  const Found& found() const { return found_; }
  uint8_t ways() const { return allowed_; }
  bool ready() const { return settled_ >= SETTLE; }
  bool open() const { return open_; }        // touched, its strike being measured or done
  bool touched() const { return open_ && struck_; }
  float amount() const { return amount_; }   // near and firm in one, 0 to 1: a controller's
  float proximity() const { return proximity_; }  // how near, untouched: 1 is about to touch
  float pressure() const { return touched() ? pressure_ : 0; }  // how firm, from the threshold on
  float velocity() const { return velocity_; }
  float speed() const { return v_; }         // ranges a second

  // A reading of every way, as logarithms; `dt` seconds since the last. TouchEvents back.
  uint8_t update(const float z[WAYS], float dt) {
    dt = std::min(0.1f, std::max(1e-4f, dt));
    if (!ready()) return settle(z), 0;
    if (fresh_) arm(z), fresh_ = false;
    float moved[WAYS], up[WAYS];
    bool ended = false;
    for (int w = 0; w < WAYS; ++w) {
      moved[w] = z[w] - read_[w].rest;
      up[w] = allowed_ >> w & 1 ? towardsTouch(w, moved[w]) : 0;
      if (w == TOUCH && z[w] >= std::log(FULL_COUNT) && up[w] > threshold(w)) ended = true;
    }
    uint8_t ev = 0;
    if (!open_) {
      if (rises(z, up)) start(z);
      else rest(z, moved, up, dt);
    }
    if (open_) {
      follow(z, moved, up, ended, dt);
      if (over(up, dt)) {
        if (struck_) ev |= TOUCH_OFF, learn();
        shut(up);
      } else if (!struck_ && (since_ += dt) >= STRIKE_S) {
        struck_ = true, lead_ = clearest();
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
    if (open_) {
      const float least = std::min(0.5f, threshold(lead_) / found_.full[lead_]);
      amount_ = clamp01(x_), proximity_ = 1;
      pressure_ += share(dt, SMOOTH_S) * (clamp01((x_ - least) / (1 - least)) - pressure_);
    } else {
      x_ = v_ = pressure_ = 0, amount_ = near(moved);
      float p = 0;
      for (int w = 0; w < WAYS; ++w)
        if (up[w] > 4 * read_[w].noise) p = std::max(p, clamp01(up[w] / slowThreshold(w)));
      proximity_ += share(dt, SMOOTH_S) * (p - proximity_);
    }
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

  static constexpr float FLANK_S = 0.08f;      // a rise is measured against what was read about so long ago
  static constexpr float SLOWLY = 0.25f, SLOWLY_FRESH = 0.1f;  // a hand that comes slowly is a touch from there: of the range, or a logarithm while that is unknown
  static constexpr float LEFT = 0.35f;         // what may be left of a touch's height when it is over
  static constexpr float EASE_S = 0.4f;        // its height follows a hand that eases off, so that slowly it may
  static constexpr float SMOOTH_S = 0.02f;

  struct Read {
    float rest = 0, noise = 0, last = 0;  // noise: from reading to reading, so a hand coming near slowly isn't any
    float jitter = 0;                     // the same while touched, where a hand brings the mains' hum with it
    float top = 0, low = 0, high = 0;     // of this touch: the furthest it moved; since it last stirred
    float away = 0;                       // seconds it has stood off its rest, still
    float floor = 0;                      // how far up it was left by the last touch, or lower since: the next one's ground
    float ago = 0;                        // how far up it was a moment ago
    float height = 0, need = 0;           // of this touch: how far up it moved, easing; the threshold it began with
  };
  Read read_[WAYS];
  Found found_;
  Base base_;
  uint8_t allowed_ = ALL;
  int settled_ = 0, seen_ = 0, lead_ = 0;
  bool fresh_ = false;
  bool open_ = false, struck_ = false, ended_ = false;
  float x_ = 0, v_ = 0, p_[3] = {};  // the contact, its speed, and how unsure of both: xx, xv, vv
  float since_ = 0, still_ = 0, top_v_ = 0, velocity_ = 0, amount_ = 0, pressure_ = 0, proximity_ = 0;

  void recalibrate() {
    settled_ = seen_ = 0, open_ = struck_ = ended_ = false;
    x_ = v_ = amount_ = pressure_ = proximity_ = 0, still_ = 0;
    for (Read& r : read_) r = Read{};
  }
  float threshold(int w) const {
    const float range = found_.touches[w] ? std::min(LIGHT, 0.1f * found_.full[w]) : FRESH[w];
    return std::max({range, FINEST[w], 8 * std::min(read_[w].noise, loudest(w))});
  }
  // The most wandering a threshold makes room for: more, and touches are missed. An open pin's resistance is what hums on it.
  float loudest(int w) const {
    if (w == RESISTANCE && read_[w].rest > std::log(CONDUCTS)) return 0.1f;
    return found_.touches[w] ? std::min(0.02f, 0.04f * found_.full[w]) : 0.0125f;
  }
  float slowThreshold(int w) const {
    return std::max(threshold(w), found_.touches[w] ? SLOWLY * found_.full[w] : w == RESISTANCE ? FRESH[w] : SLOWLY_FRESH);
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
      if (settled_ == SETTLE) r.noise = std::max(r.noise, QUIET[w]), base_.rest[w] = r.rest, base_.noise[w] = r.noise;
    }
    base_.known = ready();
  }
  // The first reading beside a base that is known: from here a touch has to rise
  void arm(const float* z) {
    for (int w = 0; w < WAYS; ++w) {
      Read& r = read_[w];
      r.floor = r.ago = std::max(0.0f, towardsTouch(w, z[w] - r.rest)), r.last = r.low = r.high = z[w];
    }
  }
  // Free: whether a touch begins
  bool rises(const float* z, const float* up) {
    bool any = false;
    for (int w = 0; w < WAYS; ++w) {
      if (!(allowed_ >> w & 1)) continue;
      const Read& r = read_[w];
      const float ground = std::min(r.floor, std::max(0.0f, up[w]));
      if (up[w] - std::max(ground, r.ago) < threshold(w) && up[w] - ground < slowThreshold(w)) continue;
      // (the count's one reading is enough; the other two are single looks at a pin that hums, an open one a whole swing long)
      if (w == TOUCH) return true;
      any = true;
      if (seen_ + 1 >= (w == RESISTANCE && r.rest > std::log(CONDUCTS) && z[w] > r.rest - 2 ? 3 : 2)) return true;
    }
    seen_ = any ? seen_ + 1 : 0;
    return false;
  }
  // Free: each way's rest followed near its base, what is left of the last touch with it, and its wandering
  void rest(const float* z, const float* moved, const float* up, float dt) {
    for (int w = 0; w < WAYS; ++w) {
      Read& r = read_[w];
      const float before = r.rest;
      if (towardsTouch(w, moved[w]) < 0) r.rest += share(dt, 4) * moved[w];
      else if (up[w] - std::min(r.floor, up[w]) < 0.6f * threshold(w)) r.rest += share(dt, 8) * moved[w];
      r.rest = std::min(base_.rest[w] + DRIFT[w], std::max(base_.rest[w] - DRIFT[w], r.rest));
      const float now = std::max(0.0f, up[w] - std::fabs(r.rest - before));
      r.floor = std::min(r.floor, now);
      r.ago = now < r.ago ? now : r.ago + share(dt, FLANK_S) * (now - r.ago);
      // (a hand coming near is no wandering: it grows by little at a time)
      r.noise = std::max(QUIET[w], r.noise + share(dt, 0.5f) * (std::min(std::fabs(z[w] - r.last), 3 * r.noise) - r.noise));
      r.last = z[w];
      // (a thing taken off, or hung on without a touch: where it stands now for long is its base)
      if (!(allowed_ >> w & 1) || std::fabs(z[w] - r.rest) < threshold(w)) r.away = 0, r.low = r.high = z[w];
      else {
        r.low = std::min(r.low, z[w]), r.high = std::max(r.high, z[w]);
        if (r.high - r.low > stir(w)) r.low = r.high = z[w], r.away = 0;
        else if ((r.away += dt) >= (moved[w] < 0 && w != RESISTANCE ? 1 : STILL_S)) base_.rest[w] = r.rest = z[w], r.away = r.floor = r.ago = 0;
      }
    }
  }
  float stir(int w) const { return std::max(w == TOUCH ? 0.01f : 0.05f, 8 * read_[w].noise); }
  void start(const float* z) {
    open_ = true, struck_ = ended_ = false;
    since_ = still_ = top_v_ = 0;
    // (from where the reading before had it: a soft strike crosses the threshold late, and hasn't jumped there)
    float before[WAYS];
    for (int w = 0; w < WAYS; ++w) before[w] = read_[w].last - read_[w].rest;
    x_ = near(before), v_ = 0, p_[0] = AGREE * AGREE, p_[1] = 0, p_[2] = 1;
    lead_ = TOUCH;
    for (int w = 0; w < WAYS; ++w) read_[w].height = 0, read_[w].need = threshold(w);
    for (int w = 0; w < WAYS; ++w) read_[w].top = 0, read_[w].jitter = read_[w].noise, read_[w].low = read_[w].high = z[w];
  }
  // Touched: the contact expected, then corrected by every way that feels it
  void follow(const float* z, const float* moved, const float* up, bool ended, float dt) {
    ended_ = ended_ || ended;
    float far = 0;
    int feel = 0;
    for (int w = 0; w < WAYS; ++w)
      if (feels(w, up, ended)) ++feel, far = std::max(far, std::fabs(of(w, moved) - (x_ + v_ * dt)));
    const float a = (!struck_ || far > JUMP) ? FAST : SLOW, a2 = a * a, dt2 = dt * dt;
    x_ += v_ * dt;
    p_[0] += dt * (2 * p_[1] + dt * p_[2]) + a2 * dt2 * dt2 / 4;
    p_[1] += dt * p_[2] + a2 * dt2 * dt / 2;
    p_[2] += a2 * dt2;
    for (int w = 0; w < WAYS; ++w) {
      Read& r = read_[w];
      if (feels(w, up, ended)) {
        const float off = std::max(r.noise, r.jitter) / found_.full[w];
        correct(of(w, moved), off * off + AGREE * AGREE);
        if (std::fabs(moved[w]) > std::fabs(r.top)) r.top = moved[w];
      }
      r.jitter += share(dt, 0.05f) * (std::min(std::fabs(z[w] - r.last), 4 * r.jitter) - r.jitter);  // (nor is the hand's own coming and going)
      r.last = z[w];
    }
    if (!feel) correct(ended ? 1.0f : 0.0f, AGREE * AGREE);
    if (!struck_) top_v_ = std::max(top_v_, v_);
  }
  // The way that feels this touch most clearly, the count before the others
  int clearest() const {
    int best = TOUCH;
    float most = 0;
    for (int w = 0; w < WAYS; ++w) {
      const float c = read_[w].height < read_[w].need ? 0 : std::min(40.0f, read_[w].height / read_[w].noise) * (w == TOUCH ? 1.25f : 1.0f);
      if (c > most) most = c, best = w;
    }
    return best;
  }
  // Touched: whether it has ended. The strike's first readings are any way's, a touch's those of the clearest.
  bool over(const float* up, float dt) {
    if (up[TOUCH] > read_[TOUCH].need && read_[TOUCH].last >= std::log(FULL_COUNT) && struck_) lead_ = TOUCH;
    bool gone = true;
    for (int w = 0; w < WAYS; ++w) {
      Read& r = read_[w];
      const float h = w == TOUCH && read_[w].last >= std::log(FULL_COUNT) ? std::min(up[w], std::max(r.need, found_.full[w])) : up[w];
      r.height = std::max(h, r.height + share(dt, EASE_S) * (h - r.height));
      if ((struck_ ? w == lead_ : r.height >= r.need) && up[w] >= std::max(0.6f * r.need, LEFT * r.height)) gone = false;
    }
    return gone;
  }
  void shut(const float* up) {
    open_ = struck_ = false, seen_ = 0;
    for (int w = 0; w < WAYS; ++w) read_[w].floor = read_[w].ago = std::max(0.0f, up[w]), read_[w].away = 0, read_[w].noise = std::max(read_[w].noise, std::min(read_[w].jitter, loudest(w)));
  }
  bool feels(int w, const float* up, bool ended) const { return up[w] >= read_[w].need && !(w == TOUCH && ended); }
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
  // didn't has longer; one that did and doesn't any more has lost what hung there.
  bool still(const float* z, float dt) {
    still_ += dt;
    const bool conducts = ended_ || (allowed_ >> RESISTANCE & 1 && z[RESISTANCE] < std::log(CONDUCTS) && read_[RESISTANCE].rest > z[RESISTANCE] + threshold(RESISTANCE));
    for (int w = 0; w < WAYS; ++w) {
      Read& r = read_[w];
      if (!(allowed_ >> w & 1)) continue;
      r.low = std::min(r.low, z[w]), r.high = std::max(r.high, z[w]);
      if (r.high - r.low > stir(w)) {
        for (int k = 0; k < WAYS; ++k) read_[k].low = read_[k].high = z[k];
        still_ = 0;
        break;
      }
    }
    return still_ >= (conducts ? SHUT_S : STILL_S);
  }
};

}  // namespace mc::sig
