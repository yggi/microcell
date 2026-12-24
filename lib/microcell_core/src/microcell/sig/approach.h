#pragma once
#include <algorithm>
#include <cmath>
#include <cstdint>

namespace mc::sig {

// ============================================================================
// How near a hand is to a bare pin, long before it touches: the last centimetres of a hand's way spread over 0 to 1.
// Beside contact.h, which finds the touches and whose own proximity is the last stretch before one: this decides no
// touch, so it can listen far closer than a gate may. Fed the touch count's logarithm (sense.h), and what the contact
// says.
//
// A hand's effect on the count grows steeply as it comes, so the zone is a logarithm of it, between two ends:
//   far    the least that stands out of the pin's wandering, three times that
//   top    what the pin reads just before a finger lands on it (LEAD_S before the flank), learned from every touch:
//          thin wire, foil or a bowl on it move it by very different amounts
// The rest is followed by itself, with nothing near over seconds, with a hand near hardly at all; what stands perfectly
// still, as no hand does, becomes the rest (something put down beside the pin). While a pin is touched nothing is
// followed: the rest of that hand is by its neighbours, and says nothing.
// Smoothed the more the further off the hand is, where the reading is small beside its wandering. Pure.
// ============================================================================
class Approach {
public:
  static constexpr float TOP = 0.02f;                    // the top until a touch has shown it
  static constexpr float LEAST_TOP = 0.006f, MOST_TOP = 0.5f;
  static constexpr float QUIET = 0.0003f;                // the least it is taken to wander (runs/2026-12-23: .02 to .03 %)
  static constexpr float LEAD_S = 0.012f;                // a finger's last centimetre, struck
  static constexpr float STILL_S = 6;                    // that long without a stir: no hand
  static constexpr uint8_t KNOWN = 200;

  struct Found {
    float top = TOP;
    uint8_t touches = 0;
  };

  void begin() { begin(Found{}); }
  void begin(const Found& f) {
    const Found kept = f;
    *this = Approach{};
    found_ = kept;
    if (!(found_.top >= LEAST_TOP && found_.top <= MOST_TOP)) found_ = {};
  }
  const Found& found() const { return found_; }
  // The touches since the start that taught it nothing: with another pin touched as well, or with no hand seen coming
  // (too quick, or never standing out of the wandering)
  uint16_t beside() const { return beside_; }
  uint16_t unseen() const { return unseen_; }
  float rest() const { return rest_; }
  float up() const { return up_; }     // how far the reading stands above its rest, smoothed
  float far() const { return FAR * noise_; }

  // `z`: the reading's logarithm. `open`: this pin's contact is (Contact::open()), `touched`: its strike was felt;
  // `others`: another pin's is open. `reach`: how much of the zone is used, 0 its nearest end alone to 1 all of it.
  // Back: how near, 0 to 1; 0 while the pin is open or another is.
  float update(float z, bool open, bool touched, bool others, float reach, float dt) {
    dt = std::min(0.1f, std::max(1e-4f, dt));
    if (settled_ < SETTLE) {
      ++settled_;
      rest_ += (z - rest_) / static_cast<float>(settled_);
      if (settled_ > 1) noise_ += (std::min(0.01f, std::fabs(z - last_)) - noise_) / static_cast<float>(settled_);
      if (settled_ == SETTLE) noise_ = std::max(QUIET, noise_), low_ = high_ = z, fill(0);
      last_ = z;
      return 0;
    }
    if (open && !open_) amid_ = others || others_, before_ = amid_ ? 0 : lead(), taught_ = false;
    if (open && touched && !taught_) taught_ = true, learn();
    open_ = open, others_ = others;
    if (open || others) {
      last_ = z, value_ = 0, still_ = 0, low_ = high_ = z, up_ = 0, fill(0);
      return 0;
    }
    const float up = z - rest_;
    push(up, dt);
    follow(z, up, dt);
    // (far off the hand moves it by little more than it wanders: slowly there, at once close by)
    const float away = 1 - value_, tau = NEAR_TAU + (FAR_TAU - NEAR_TAU) * away * away;
    up_ += share(dt, tau) * (z - rest_ - up_);
    const float top = std::max(found_.top, 2 * far()), from = std::log(far() / top) * std::min(1.0f, std::max(0.05f, reach));
    const float x = up_ > 0 ? 1 - std::log(up_ / top) / from : 0;
    return value_ = x < 0 ? 0 : x > 1 ? 1 : x;
  }

private:
  static constexpr int SETTLE = 32, PAST = 16;
  static constexpr float FAR = 3;
  static constexpr float NEAR_TAU = 0.015f, FAR_TAU = 0.12f;
  static constexpr float FREE_S = 8, HAND_S = 120, BELOW_S = 0.3f;  // how fast the rest is followed

  Found found_;
  float rest_ = 0, noise_ = 0, last_ = 0, up_ = 0, value_ = 0;
  float low_ = 0, high_ = 0, still_ = 0, before_ = 0;
  float past_[PAST] = {}, ago_[PAST] = {};  // how far up it was, and how long ago the one before was
  int settled_ = 0, at_ = 0;
  bool open_ = false, others_ = false, taught_ = false, amid_ = false;
  uint16_t beside_ = 0, unseen_ = 0;

  static float share(float dt, float tau) { return 1 - std::exp(-dt / tau); }
  void push(float up, float dt) { at_ = (at_ + 1) % PAST, past_[at_] = up, ago_[at_] = dt; }
  void fill(float up) {
    for (int i = 0; i < PAST; ++i) past_[i] = up, ago_[i] = 1;
  }
  // How far up it was LEAD_S before now, the reading that opened the contact not yet in
  float lead() const {
    float s = 0;
    for (int i = 0; i < PAST; ++i) {
      const int k = (at_ + PAST - i) % PAST;
      if (s >= LEAD_S || ago_[k] >= 1) return past_[k];
      s += ago_[k];
    }
    return past_[(at_ + 1) % PAST];
  }
  void learn() {
    if (amid_) return void(++beside_);
    if (before_ < far()) return void(++unseen_);
    const float seen = std::min(MOST_TOP, std::max(LEAST_TOP, before_));
    const float by = std::max(0.15f, 1.0f / static_cast<float>(found_.touches + 1));
    found_.top *= std::exp(by * std::log(seen / found_.top));
    if (found_.touches < KNOWN) ++found_.touches;
  }
  void follow(float z, float up, float dt) {
    low_ = std::min(low_, z), high_ = std::max(high_, z);
    if (high_ - low_ > 4 * far()) low_ = high_ = z, still_ = 0;
    else still_ += dt;
    const bool hand = up_ > far() && still_ < STILL_S;
    if (still_ >= STILL_S && up_ > far()) rest_ += share(dt, 0.5f) * up;
    else rest_ += share(dt, hand ? HAND_S : up < -far() ? BELOW_S : FREE_S) * up;
    if (!hand) noise_ = std::max(QUIET, noise_ + share(dt, 2) * (std::min(std::fabs(z - last_), 3 * noise_) - noise_));
    last_ = z;
  }
};

}  // namespace mc::sig
