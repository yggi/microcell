#pragma once
// What protocell's hardware test makes of what it measured: each check's verdict and a line saying why. Pure; the
// measuring is hardware_test.h's.
#include <cmath>
#include <cstdarg>
#include <cstdint>
#include <cstdio>

namespace protocell::checks {

// Yours: only ears or eyes can say
enum class Verdict : uint8_t { Pass, Fail, Yours };

inline const char* word(Verdict v) { return v == Verdict::Pass ? "pass" : v == Verdict::Fail ? "FAIL" : "yours"; }

struct Result {
  Verdict verdict = Verdict::Fail;
  char detail[150] = "";
};

inline Result say(Verdict v, const char* fmt, ...) __attribute__((format(printf, 2, 3)));
inline Result say(Verdict v, const char* fmt, ...) {
  Result r;
  r.verdict = v;
  va_list ap;
  va_start(ap, fmt);
  std::vsnprintf(r.detail, sizeof(r.detail), fmt, ap);
  va_end(ap);
  return r;
}

// The amplifier's GAIN pin with GPIO 1 letting go: the chip holds it in its 9 dB band, 0.4 to 0.6 of its supply (the
// datasheet), so 1.8 to 3 V on 4.5 to 5 V. Near 0 V, it has no power or isn't there.
inline Result amp(uint32_t millivolts) {
  const unsigned long mv = millivolts;
  if (mv < 300) return say(Verdict::Fail, "GAIN reads %lu mV: the amplifier has no power, or its GAIN isn't on GPIO 1", mv);
  if (mv < 1700) return say(Verdict::Fail, "GAIN reads %lu mV, expected about half the amplifier's supply: something else pulls on it", mv);
  return say(Verdict::Pass, "GAIN rests at %lu mV, about half the amplifier's supply", mv);
}

struct Loop {
  uint32_t sent = 0, back = 0, wrong = 0;  // messages
  uint32_t sumUs = 0, worstUs = 0;         // round trips
};

// MIDI out of 5 and into 6 over the jumper. Three bytes take 960 us at 31,250 baud.
inline Result loop(const Loop& l) {
  const auto n = [](uint32_t v) { return static_cast<unsigned long>(v); };
  if (l.back == 0 && l.wrong == 0) return say(Verdict::Fail, "none of %lu messages came back: is the jumper on 5 and 6?", n(l.sent));
  const uint32_t mean = l.back ? l.sumUs / l.back : 0;
  if (l.back < l.sent || l.wrong)
    return say(Verdict::Fail, "%lu of %lu messages came back, %lu wrong", n(l.back), n(l.sent), n(l.wrong));
  return say(l.worstUs <= 3000 ? Verdict::Pass : Verdict::Fail, "%lu of %lu messages back, %lu us there and back, %lu at worst (960 of it on the wire)",
             n(l.back), n(l.sent), n(mean), n(l.worstUs));
}

// One touch pin: its count at rest, how far it wandered there, its highest since
struct Pad {
  uint32_t rest = 0, spread = 0, peak = 0;
  // risen by 2 % and by three times what it wanders at rest
  bool touched() const { return rest && peak > rest + rest / 50 && peak > rest + 3 * spread; }
  uint32_t risePercent() const { return rest && peak > rest ? static_cast<uint32_t>(100ull * (peak - rest) / rest) : 0; }
};

inline Result touch(const Pad* p, uint8_t n) {
  uint8_t dead = 0, touched = 0;
  for (uint8_t i = 0; i < n; ++i) dead += p[i].rest == 0, touched += p[i].touched();
  if (dead) return say(Verdict::Fail, "%u of %u pins read nothing", dead, n);
  if (touched < n) return say(Verdict::Yours, "every pin reads; %u of %u felt a touch (the rest weren't touched, or don't feel it)", touched, n);
  return say(Verdict::Pass, "every pin reads and felt a touch");
}

struct Steady {
  uint32_t blocks = 0, budgetUs = 0, meanUs = 0, worstUs = 0;
  uint32_t over = 0, underruns = 0, late = 0, dropped = 0;  // blocks, DMA buffers, messages, messages
  uint64_t spanUs = 0;
  bool answered = false;
};

// A minute played: every block in time, every message at its frame, and the blocks as many as the rate says.
inline Result steady(const Steady& s, uint32_t rate, uint32_t block) {
  const auto n = [](uint32_t v) { return static_cast<unsigned long>(v); };
  if (!s.answered || !s.blocks || !s.spanUs) return say(Verdict::Fail, "the audio task didn't answer");
  const double hz = static_cast<double>(s.blocks) * block * 1e6 / static_cast<double>(s.spanUs);
  const bool clean = !s.over && !s.underruns && !s.late && !s.dropped, right = hz > rate * 0.999 && hz < rate * 1.001;
  return say(clean && right ? Verdict::Pass : Verdict::Fail,
             "%lu blocks at %.0f Hz, mean %lu us, worst %lu of %lu; %lu late, %lu underruns, %lu messages late, %lu lost", n(s.blocks), hz,
             n(s.meanUs), n(s.worstUs), n(s.budgetUs), n(s.over), n(s.underruns), n(s.late), n(s.dropped));
}

// Readings in a row: how far they wander about their mean, as a share of it
class Wander {
public:
  void add(float v) {
    const double d = static_cast<double>(v) - middle;
    middle += d / ++n;
    squares += d * (static_cast<double>(v) - middle);
    if (n == 1 || v != last) ++changes;
    last = v;
  }
  double mean() const { return middle; }
  double percent() const { return n > 1 && middle > 0 ? 100 * std::sqrt(squares / (n - 1)) / middle : 0; }
  uint32_t fresh() const { return changes; }  // readings that differ from the one before: a slow scan repeats itself

private:
  uint32_t n = 0, changes = 0;
  double middle = 0, squares = 0;
  float last = 0;
};

// The three ways read in turn beside what reads the pins today: every pin in 4 ms, and no pin's touch count wandering
// more than it does now. A count is whole, so one that never moves is held to a count's worth.
static constexpr uint32_t ROUND_US = 4000;
inline Result ways(uint32_t worstUs, const Wander* today, const Wander* own, uint8_t n) {
  static constexpr double END = 4194303;  // the chip's counter's
  uint8_t noisier = 0, dead = 0;
  for (uint8_t i = 0; i < n; ++i) {
    dead += own[i].mean() <= 0 || own[i].mean() >= END;
    const double least = today[i].mean() > 0 ? 100 / today[i].mean() : 0;
    noisier += own[i].percent() > (today[i].percent() > least ? today[i].percent() : least);
  }
  const unsigned long us = worstUs;
  if (dead) return say(Verdict::Fail, "%u of %u pins read nothing, or the counter's end", dead, n);
  return say(worstUs <= ROUND_US && !noisier ? Verdict::Pass : Verdict::Fail, "a round in %lu us at worst, of %lu; %u of %u pins wander more than today", us,
             static_cast<unsigned long>(ROUND_US), noisier, n);
}

inline Result memory(uint32_t flash, uint32_t psram, uint32_t wantFlash, uint32_t wantPsram) {
  const auto kb = [](uint32_t v) { return static_cast<unsigned long>(v / 1024); };
  // (PSRAM reports a little less than its size once the core has taken its share)
  const bool ok = flash == wantFlash && psram >= wantPsram - wantPsram / 16;
  return say(ok ? Verdict::Pass : Verdict::Fail, "%lu KB of flash (%lu expected), %lu KB of PSRAM (%lu expected)", kb(flash), kb(wantFlash), kb(psram),
             kb(wantPsram));
}

}  // namespace protocell::checks
