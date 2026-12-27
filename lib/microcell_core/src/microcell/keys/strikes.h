#pragma once
#include <algorithm>
#include <cmath>
#include <cstdint>

#include "../midi.h"

// A few keys (pins, pads) made into an instrument to be struck: what a key plays depends on which others are held, and
// in what order they came. Three small processors, each useful by itself, put one after another:
//
//   Stack    which tone a key is: the first its own degree of a scale, each further one the nearest of its kind above
//            the key touched last. So the same three keys give another chord, inversion and spread by their order
//   Strikes  how the tones sound: a new one at the key's velocity, those held struck again softer, one after another;
//            held long they are breathed on, and some of them ring again by themselves; one lifted out of a chord is
//            damped, a chord let go rings on, its breath running out. No two strikes are quite alike (`vary`)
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
    uint8_t steps[KEYS] = {0, 2, 3, 5, 7, 9, 10};  // a key each, semitones: dorian, which has no wrong chord
    uint8_t span = 22;  // no tone further above the root
    bool operator==(const Scale& o) const { return root == o.root && span == o.span && std::equal(steps, steps + KEYS, o.steps); }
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
    // (a scale of five tones has two keys of a kind: each its own octave)
    for (int i = 0; i < scale.span / 12 && held(n); ++i) n = n - 12 >= scale.root ? n - 12 : n + (scale.root + scale.span - n) / 12 * 12;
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

  bool held(int tone) const { return std::find(tone_, tone_ + count_, tone) != tone_ + count_; }
};

// The scales to choose from, by name: a key each, those of five tones going on into the next octave; and the fourteen
// lowest tones of each, what a chamber of as many resonators is tuned to
struct Mode {
  static constexpr int TONES = 14;
  const char* name;
  uint8_t steps[Stack::KEYS];
  constexpr bool has(int tone) const {
    for (int k = 0; k < Stack::KEYS; ++k)
      if (steps[k] % 12 == tone % 12) return true;
    return false;
  }
  constexpr int tone(int i) const {
    int t = 0;
    for (; i > 0 || !has(t); ++t)
      if (has(t)) --i;
    return t;
  }
  // From `root` semitones above D3
  Stack::Scale scale(int root = 0) const {
    Stack::Scale s;
    s.root = static_cast<uint8_t>(50 + root), s.span = static_cast<uint8_t>(tone(TONES - 1));
    std::copy(steps, steps + Stack::KEYS, s.steps);
    return s;
  }
};
inline constexpr Mode MODES[] = {
  {"Dorian", {0, 2, 3, 5, 7, 9, 10}},
  {"Aeolian", {0, 2, 3, 5, 7, 8, 10}},
  {"Lydian", {0, 2, 4, 6, 7, 9, 11}},
  {"Mixolydian", {0, 2, 4, 5, 7, 9, 10}},
  {"Minor pentatonic", {0, 3, 5, 7, 10, 12, 15}},
  {"Major pentatonic", {0, 2, 4, 7, 9, 12, 14}},
  {"In sen", {0, 1, 5, 7, 10, 12, 13}},
};
inline constexpr int MODE_COUNT = static_cast<int>(sizeof(MODES) / sizeof(MODES[0]));

class Strikes {
public:
  static constexpr uint32_t LIFT_MS = 60;      // fingers lifted within it are lifted together
  static constexpr uint32_t TAP_MS = 250;      // a key held shorter is a tap: it rings
  static constexpr uint32_t BREATH_MS = 20;    // between two values of the breath
  static constexpr float BREATH_IN_MS = 1200;  // how long a hold takes to be breathed on in full
  static constexpr uint32_t BREATH_OUT_MS = 2500;  // and how long the breath runs out once a chord is let go
  static constexpr uint32_t DRIFT_MS = 700, DRIFT_MOST_MS = 3200;  // between two tones a held chord rings by itself
  static constexpr float FADING = 0.85f;       // each tone struck again is so much softer than the one before
  static constexpr uint8_t BREATH = 2;

  struct Setup {
    float ghost = 0.45f;     // how hard the tones held are struck again, of the new one's velocity; 0: not
    float strumMs = 28;      // between two of them
    float breath = 1;        // how much a long hold is breathed on
    float damp = 0.3f;       // how firmly one lifted out of a chord is damped
    float vary = 0.7f;       // how far strikes differ in order, time and force, and how often held tones ring by themselves; 0: never
    bool operator==(const Setup& o) const { return ghost == o.ghost && strumMs == o.strumMs && breath == o.breath && damp == o.damp && vary == o.vary; }
  };
  Setup set;
  Stack stack;

  // Key `k` struck at `velocity` (1 to 127)
  template <typename Send>
  void press(int k, uint8_t velocity, uint32_t nowMs, Send&& send) {
    near(k, 0, send);
    settle(k, send);
    if (outMs_) breatheOut(send);
    if (!stack.count()) sinceMs_ = nowMs;
    const uint8_t tone = stack.press(k);
    // (one still to be damped, or a second key come to the same tone: that is this strike's now)
    for (int j = 0; j < Stack::KEYS; ++j)
      if (j != k && going_[j] && tone_[j] == tone) settle(j, send);
    tone_[k] = tone, atMs_[k] = nowMs, on_[k] = true;
    send(MidiMsg::noteOn(1, tone, velocity));
    // the others again, the last touched first; or, varied, from the lowest up or the highest down, now and then slowly
    waiting_ = 0, nextMs_ = nowMs, driftMs_ = nowMs + pause(), struckAt_ = velocity;
    uint8_t order[Stack::KEYS];
    const int n = stack.count() - 1;
    for (int i = 0; i < n; ++i) order[i] = static_cast<uint8_t>(stack.key(n - 1 - i));
    const float way = chance();
    if (way < 0.6f * set.vary) std::sort(order, order + n, [&](uint8_t a, uint8_t b) { return way < 0.3f * set.vary ? tone_[a] < tone_[b] : tone_[a] > tone_[b]; });
    slow_ = chance() < 0.3f * set.vary ? 4 : 1;
    float v = set.ghost * static_cast<float>(velocity);
    for (int i = 0; i < n && v >= 1; ++i, v *= FADING) line_[waiting_++] = {order[i], static_cast<uint8_t>(std::clamp(v * around(0.45f), 1.0f, 127.0f))};
    at_ = 0, nextMs_ += gap();
  }
  template <typename Send>
  void lift(int k, uint32_t nowMs, Send&& send) {
    if (!on_[k]) return;
    stack.lift(k);
    on_[k] = false, going_[k] = true, tap_[k] = nowMs - atMs_[k] < TAP_MS, atMs_[k] = nowMs;
    if (!stack.count()) {  // (the last: all that were lifted with it ring on)
      waiting_ = at_ = 0;
      // (breathed on: they are held for as long as that runs out)
      if (breathNow_) return void((outMs_ = nowMs ? nowMs : 1, outFrom_ = breathNow_));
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
    drift(nowMs, send);
    for (int k = 0; k < Stack::KEYS; ++k)
      if (!outMs_ && going_[k] && nowMs - atMs_[k] >= LIFT_MS) going_[k] = false, send(MidiMsg::noteOff(1, tone_[k], tap_[k] ? 0 : static_cast<uint8_t>(64 + 63 * set.damp + 0.5f)));
    if (nowMs - breathMs_ < BREATH_MS) return;
    breathMs_ = nowMs;
    if (outMs_) {
      const uint32_t since = nowMs - outMs_;
      if (since >= BREATH_OUT_MS) return breatheOut(send);
      return blow(static_cast<uint8_t>(outFrom_ * (BREATH_OUT_MS - since) / BREATH_OUT_MS), send);
    }
    const float held = stack.count() ? std::min(1.0f, static_cast<float>(nowMs - sinceMs_) / BREATH_IN_MS) : 0;
    // (varied, it swells and sinks as it goes on)
    swell_ += (swellTo_ - swell_) * 0.02f;
    if (std::fabs(swellTo_ - swell_) < 0.05f) swellTo_ = chance();
    blow(static_cast<uint8_t>(127 * set.breath * held * (0.7f + 0.3f * press) * (1 - 0.45f * set.vary * swell_) + 0.5f), send);
  }
  // Everything ends, its tones ringing on
  template <typename Send>
  void letGo(Send&& send) {
    waiting_ = at_ = 0, outMs_ = 0;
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

  uint32_t dice_ = 0x2545f491, driftMs_ = 0;
  uint32_t outMs_ = 0;  // since when the breath runs out, 0: it doesn't
  uint8_t outFrom_ = 0, struckAt_ = 0;
  int slow_ = 1;
  float swell_ = 0, swellTo_ = 0.5f;

  float chance() {
    dice_ ^= dice_ << 13, dice_ ^= dice_ >> 17, dice_ ^= dice_ << 5;
    return static_cast<float>(dice_ >> 8) / 16777216.0f;
  }
  // 1, varied by `most` of it at most
  float around(float most) { return 1 + most * set.vary * (2 * chance() - 1); }
  uint32_t gap() { return static_cast<uint32_t>(std::max(0.0f, set.strumMs) * static_cast<float>(slow_) * around(0.6f) + 0.5f); }
  uint32_t pause() { return static_cast<uint32_t>((DRIFT_MS + (DRIFT_MOST_MS - DRIFT_MS) * chance()) / std::max(0.1f, set.vary)); }
  // A chord held rings on by itself: now and then one of its tones again, softly, or that an octave up
  template <typename Send>
  void drift(uint32_t nowMs, Send&& send) {
    if (!stack.count() || set.vary <= 0 || at_ < waiting_ || static_cast<int32_t>(nowMs - driftMs_) < 0) return;
    driftMs_ = nowMs + pause();
    const int tone = stack.tone(static_cast<int>(chance() * static_cast<float>(stack.count()))), above = tone + 12;
    const uint8_t v = static_cast<uint8_t>(std::max(1.0f, static_cast<float>(struckAt_) * (0.25f + 0.35f * chance())));
    bool free = above <= stack.scale.root + stack.scale.span && chance() < 0.5f;
    for (int k = 0; k < Stack::KEYS; ++k) free = free && !((on_[k] || going_[k]) && tone_[k] == above) && by_[k] != above;
    if (free) return send(MidiMsg::noteOn(1, static_cast<uint8_t>(above), v)), send(MidiMsg::noteOff(1, static_cast<uint8_t>(above)));
    send(MidiMsg::noteOff(1, static_cast<uint8_t>(tone))), send(MidiMsg::noteOn(1, static_cast<uint8_t>(tone), v));
  }
  // The breath is out: what it was on is let go, ringing on
  template <typename Send>
  void breatheOut(Send&& send) {
    outMs_ = 0;
    for (int k = 0; k < Stack::KEYS; ++k) settle(k, send);
    blow(0, send);
  }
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
