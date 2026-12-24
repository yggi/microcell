#pragma once
#include <algorithm>
#include <cstdint>

#include "../midi.h"

// A few keys (pins, pads) made into an instrument to be struck: what a key plays depends on which others are held, and
// in what order they came. Three small processors, each useful by itself, put one after another:
//
//   Stack    which tone a key is: the first its own degree of a scale, each further one the nearest of its kind above
//            the key touched last. So the same three keys give another chord, inversion and spread by their order
//   Strikes  how the tones sound: a new one at the key's velocity, those held struck again softer, one after another;
//            held long they are breathed on; one lifted out of a chord is damped, a chord let go rings on
//   Field    what all the hands do together: the firmest press, the nearest hand, each 0 to 1
//
// They send MIDI as an engine takes it (cells/engine.h): notes, a release's velocity as how firmly it is damped, breath
// (CC 2), a key's pressure while it is up as a hand near it. One task's, told the time in milliseconds. Pure.
namespace mc::keys {

class Stack {
public:
  static constexpr int KEYS = 7;
  struct Scale {
    uint8_t root = 50;  // the lowest tone: D3
    uint8_t steps[KEYS] = {0, 2, 3, 5, 7, 9, 10};  // a key each, semitones: D dorian, which has no wrong chord
    uint8_t span = 22;  // no tone further above the root
  };
  Scale scale;

  // The tone key `k` is, were it touched now
  uint8_t next(int k) const {
    const int own = scale.root + scale.steps[k];
    if (!count_) return static_cast<uint8_t>(own);
    int n = own;
    const int below = tone_[count_ - 1];
    while (n <= below) n += 12;
    while (n > scale.root + scale.span) n -= 12;  // (past the top it comes in underneath)
    return static_cast<uint8_t>(n);
  }
  uint8_t press(int k) {
    lift(k);
    const uint8_t n = next(k);
    key_[count_] = static_cast<uint8_t>(k), tone_[count_++] = n;
    return n;
  }
  void lift(int k) {
    for (int i = 0; i < count_; ++i)
      if (key_[i] == k) {
        for (--count_; i < count_; ++i) key_[i] = key_[i + 1], tone_[i] = tone_[i + 1];
        return;
      }
  }
  void clear() { count_ = 0; }
  // Those held, in the order they came
  int count() const { return count_; }
  int key(int i) const { return key_[i]; }
  uint8_t tone(int i) const { return tone_[i]; }

private:
  uint8_t key_[KEYS] = {}, tone_[KEYS] = {};
  int count_ = 0;
};

class Strikes {
public:
  static constexpr uint32_t LIFT_MS = 60;      // fingers lifted within it are lifted together
  static constexpr uint32_t TAP_MS = 250;      // a key held shorter is a tap: it rings
  static constexpr uint32_t BREATH_MS = 20;    // between two values of the breath
  static constexpr float BREATH_IN_MS = 2500;  // how long a hold takes to be breathed on in full
  static constexpr float FADING = 0.85f;       // each tone struck again is so much softer than the one before
  static constexpr uint8_t BREATH = 2;

  struct Setup {
    float ghost = 0.45f;     // how hard the tones held are struck again, of the new one's velocity; 0: not
    float strumMs = 28;      // between two of them
    float breath = 0.8f;     // how much a long hold is breathed on
    float damp = 0.7f;       // how firmly one lifted out of a chord is damped
    bool operator==(const Setup& o) const { return ghost == o.ghost && strumMs == o.strumMs && breath == o.breath && damp == o.damp; }
  };
  Setup set;
  Stack stack;

  // Key `k` struck at `velocity` (1 to 127)
  template <typename Send>
  void press(int k, uint8_t velocity, uint32_t nowMs, Send&& send) {
    near(k, 0, send);
    settle(k, send);
    if (!stack.count()) sinceMs_ = nowMs;
    const uint8_t tone = stack.press(k);
    // (one still to be damped, or a second key come to the same tone: that is this strike's now)
    for (int j = 0; j < Stack::KEYS; ++j)
      if (j != k && going_[j] && tone_[j] == tone) settle(j, send);
    tone_[k] = tone, atMs_[k] = nowMs, on_[k] = true;
    send(MidiMsg::noteOn(1, tone, velocity));
    // the others again, the last touched first
    waiting_ = 0, nextMs_ = nowMs;
    float v = set.ghost * static_cast<float>(velocity);
    for (int i = stack.count() - 2; i >= 0 && v >= 1; --i, v *= FADING) line_[waiting_++] = {static_cast<uint8_t>(stack.key(i)), static_cast<uint8_t>(v)};
    at_ = 0, nextMs_ += gap();
  }
  template <typename Send>
  void lift(int k, uint32_t nowMs, Send&& send) {
    if (!on_[k]) return;
    stack.lift(k);
    on_[k] = false, going_[k] = true, tap_[k] = nowMs - atMs_[k] < TAP_MS, atMs_[k] = nowMs;
    if (!stack.count()) {  // (the last: all that were lifted with it ring on)
      waiting_ = at_ = 0;
      for (int j = 0; j < Stack::KEYS; ++j) settle(j, send);
      blow(0, send);
    }
  }
  // A hand by key `k`, not on it, 0 to 127: it bows the tone that key would strike
  template <typename Send>
  void near(int k, uint8_t v, Send&& send) {
    const int tone = v ? stack.next(k) : -1;
    if (by_[k] >= 0 && by_[k] != tone) send(MidiMsg{0, 0xA0, static_cast<uint8_t>(by_[k]), 0});
    if (v) send(MidiMsg{0, 0xA0, static_cast<uint8_t>(tone), v});
    by_[k] = tone;
  }
  // Every millisecond or so; `press`: the firmest key's (Field)
  template <typename Send>
  void run(uint32_t nowMs, float press, Send&& send) {
    while (at_ < waiting_ && static_cast<int32_t>(nowMs - nextMs_) >= 0) {
      const Again a = line_[at_++];
      nextMs_ += gap();
      if (!on_[a.key]) continue;
      send(MidiMsg::noteOff(1, tone_[a.key]));
      send(MidiMsg::noteOn(1, tone_[a.key], a.velocity));
    }
    for (int k = 0; k < Stack::KEYS; ++k)
      if (going_[k] && nowMs - atMs_[k] >= LIFT_MS) going_[k] = false, send(MidiMsg::noteOff(1, tone_[k], tap_[k] ? 0 : static_cast<uint8_t>(64 + 63 * set.damp + 0.5f)));
    if (nowMs - breathMs_ < BREATH_MS) return;
    breathMs_ = nowMs;
    const float held = stack.count() ? std::min(1.0f, static_cast<float>(nowMs - sinceMs_) / BREATH_IN_MS) : 0;
    blow(static_cast<uint8_t>(127 * set.breath * held * (0.6f + 0.4f * press) + 0.5f), send);
  }
  // Everything ends, its tones ringing on
  template <typename Send>
  void letGo(Send&& send) {
    waiting_ = at_ = 0;
    stack.clear();
    for (int k = 0; k < Stack::KEYS; ++k) {
      near(k, 0, send);
      if (on_[k]) on_[k] = false, going_[k] = true;
      settle(k, send);
    }
    blow(0, send);
  }
  bool struck(int k) const { return on_[k]; }
  bool holds(int k) const { return on_[k] || by_[k] >= 0; }
  bool idle() const {
    if (breathNow_) return false;
    for (int k = 0; k < Stack::KEYS; ++k)
      if (holds(k) || going_[k]) return false;
    return true;
  }

private:
  struct Again {
    uint8_t key, velocity;
  };
  uint8_t tone_[Stack::KEYS] = {};
  int16_t by_[Stack::KEYS] = {-1, -1, -1, -1, -1, -1, -1};
  bool on_[Stack::KEYS] = {}, going_[Stack::KEYS] = {}, tap_[Stack::KEYS] = {};
  uint32_t atMs_[Stack::KEYS] = {};  // struck, or lifted
  Again line_[Stack::KEYS] = {};
  int waiting_ = 0, at_ = 0;
  uint32_t nextMs_ = 0, sinceMs_ = 0, breathMs_ = 0;
  uint8_t breathNow_ = 0;

  uint32_t gap() const { return static_cast<uint32_t>(std::max(0.0f, set.strumMs) + 0.5f); }
  // One lifted a moment ago ends undamped
  template <typename Send>
  void settle(int k, Send&& send) {
    if (going_[k]) going_[k] = false, send(MidiMsg::noteOff(1, tone_[k]));
  }
  template <typename Send>
  void blow(uint8_t v, Send&& send) {
    if (v != breathNow_) breathNow_ = v, send(MidiMsg::cc(1, BREATH, v));
  }
};

class Field {
public:
  static constexpr float FIRM = 0.25f;  // a press lighter than this only holds
  // Key `k`: how firm its press is while touched, how near a hand is while not, each 0 to 1
  void touch(int k, float pressure) { press_[k] = pressure, near_[k] = 0; }
  void hover(int k, float proximity) { near_[k] = proximity, press_[k] = 0; }
  void clear() { *this = Field{}; }
  float press() const { return std::max(0.0f, (*std::max_element(press_, press_ + Stack::KEYS) - FIRM) / (1 - FIRM)); }
  float near() const { return *std::max_element(near_, near_ + Stack::KEYS); }

private:
  float press_[Stack::KEYS] = {}, near_[Stack::KEYS] = {};
};

}  // namespace mc::keys
