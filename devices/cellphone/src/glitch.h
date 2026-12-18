#pragma once
// The broken screen's effects on the mix: each crack in the screen is a slot here, and a slot's
// kind is its number; each has an XY pad (0..255 each, 128 the middle). Pure; run by the audio task
// on the summed block, in the slots' order.
//
//   STUTTER  a slice of the groove caught and looped (beat repeat): X the slice (a quarter, a half,
//            one or two sixteenths), Y how much of it replaces the groove
//   CRUSH    fewer bits and samples held: X the bits (16 down to 4), Y the samples held (1 to 16)
//   FILTER   a resonant low-pass: X the cutoff (200 Hz to 5 kHz), Y the resonance
//   RING     ring modulation by a sine: X its frequency (30 Hz, a tremble, to 2 kHz, a clang), Y
//            how much
//   WARBLE   a worn tape: the pitch wavers (a short delay swept by a slow wobble and a fast
//            flutter): X the wobble's speed, Y its depth
//
// Which kinds an app's glass breaks into, and where each starts, is the app's (sounds.h).
//
// Each slot also has an amount: how far its crack is open (255 wide open, the effect alone; less
// mixes the groove back in). The shell writes single bytes (on, x, y, amount) from its core; the
// audio task reads them each block.
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstring>

namespace cellphone {

class Glitch {
public:
  enum Kind : uint8_t { STUTTER = 0, CRUSH, FILTER, RING, WARBLE, KINDS };
  static constexpr int SLOTS = KINDS;  // a slot a kind
  static constexpr size_t MAX_SLICE = 8192;  // samples: 256 ms at 32 kHz

  struct Slot {
    volatile uint8_t on = 0, x = 128, y = 128, amount = 255;
  };
  Slot slot[SLOTS];

  void clear() {
    for (auto& s : slot) s.on = 0;
  }
  bool any() const {
    for (const auto& s : slot)
      if (s.on) return true;
    return false;
  }

  // `stepLen`: a sixteenth in samples, for the stutter's slices.
  void process(int16_t* buf, size_t n, uint32_t stepLen, uint32_t rate) {
    for (int i = 0; i < SLOTS; ++i) {
      const Slot& s = slot[i];
      State& st = state_[i];
      if (!s.on) {
        st.active = false;
        continue;
      }
      if (!st.active) st = State(), st.active = true;
      const int32_t a = s.amount;
      for (size_t done = 0; done < n;) {  // in pieces, the dry kept to mix back by the amount
        const size_t k = n - done < CHUNK ? n - done : CHUNK;
        int16_t* b = buf + done;
        int16_t dry[CHUNK];
        if (a < 255) memcpy(dry, b, k * sizeof *b);
        switch (i) {
          case STUTTER: stutter(st, s, b, k, stepLen); break;
          case CRUSH: crush(st, s, b, k); break;
          case FILTER: filter(st, s, b, k, rate); break;
          case RING: ring(st, s, b, k, rate); break;
          default: warble(st, s, b, k, rate); break;
        }
        if (a < 255)
          for (size_t j = 0; j < k; ++j) b[j] = int16_t((int32_t(b[j]) * a + int32_t(dry[j]) * (255 - a)) / 255);
        done += k;
      }
    }
  }

private:
  static constexpr size_t CHUNK = 64;
  struct State {
    bool active = false;
    // stutter
    uint32_t slice = 0, wpos = 0, rpos = 0;
    bool looping = false;
    // crush
    int32_t held = 0;
    uint8_t holdLeft = 0;
    // filter
    float lp = 0, bp = 0, f = 0, damp = 2;
    uint8_t fx = 0xFF, fy = 0xFF;
    // ring, warble
    float phase = 0, phase2 = 0;
    uint32_t tapeW = 0;
  };
  State state_[SLOTS];
  int16_t loop_[MAX_SLICE];  // the stutter's
  static constexpr uint32_t TAPE = 1024;  // the warble's delay line: 32 ms at 32 kHz
  int16_t tape_[TAPE] = {};

  void stutter(State& st, const Slot& s, int16_t* buf, size_t n, uint32_t stepLen) {
    static const uint8_t QUARTERS[4] = {1, 2, 4, 8};  // a slice in quarter sixteenths
    uint32_t slice = stepLen * QUARTERS[s.x >> 6] / 4;
    if (slice > MAX_SLICE) slice = MAX_SLICE;
    if (slice < 64) slice = 64;
    if (slice != st.slice) st.slice = slice, st.wpos = st.rpos = 0, st.looping = false;  // caught anew
    int16_t* loop = loop_;
    const int32_t wet = s.y;  // 0..255
    for (size_t i = 0; i < n; ++i) {
      if (!st.looping) {
        loop[st.wpos] = buf[i];
        if (++st.wpos >= st.slice) st.looping = true, st.rpos = 0;
        continue;
      }
      const int32_t v = loop[st.rpos];
      if (++st.rpos >= st.slice) st.rpos = 0;
      buf[i] = int16_t((v * wet + int32_t(buf[i]) * (255 - wet)) / 255);
    }
  }

  static void crush(State& st, const Slot& s, int16_t* buf, size_t n) {
    const int bits = 16 - (s.x * 12) / 255;  // 16 .. 4
    const uint8_t hold = uint8_t(1 + (s.y * 15) / 255);
    const int shift = 16 - bits;
    for (size_t i = 0; i < n; ++i) {
      if (st.holdLeft == 0) {
        st.held = (int32_t(buf[i]) >> shift) << shift;
        st.holdLeft = hold;
      }
      --st.holdLeft;
      buf[i] = int16_t(st.held);
    }
  }

  static float sine(float ph) {  // ph in turns; a cheap parabola, good enough for a modulator
    ph -= float(int(ph));
    const float x = ph < 0.5f ? ph * 4.0f - 1.0f : 3.0f - ph * 4.0f;  // triangle -1..1
    return x * (1.5f - 0.5f * x * x);                                 // rounded toward a sine
  }

  static void ring(State& st, const Slot& s, int16_t* buf, size_t n, uint32_t rate) {
    const float hz = 30.0f * std::pow(66.0f, s.x / 255.0f);  // 30 Hz .. 2 kHz
    const float inc = hz / float(rate), wet = s.y / 255.0f;
    for (size_t i = 0; i < n; ++i) {
      st.phase += inc;
      if (st.phase >= 1.0f) st.phase -= 1.0f;
      const float v = buf[i] * (1.0f - wet + wet * sine(st.phase));
      buf[i] = int16_t(v);
    }
  }

  void warble(State& st, const Slot& s, int16_t* buf, size_t n, uint32_t rate) {
    const float wow = (0.3f + 5.7f * s.x / 255.0f) / float(rate), flutter = 11.0f / float(rate);
    const float depth = 4.0f + 250.0f * s.y / 255.0f;  // samples of delay swept
    for (size_t i = 0; i < n; ++i) {
      tape_[st.tapeW % TAPE] = buf[i];
      st.phase += wow, st.phase2 += flutter;
      if (st.phase >= 1.0f) st.phase -= 1.0f;
      if (st.phase2 >= 1.0f) st.phase2 -= 1.0f;
      const float d = 8.0f + depth * (0.5f + 0.5f * sine(st.phase)) + 3.0f * sine(st.phase2);
      const float at = float(st.tapeW) - d;
      const int32_t a = int32_t(at < 0 ? 0 : at);
      const float f = at < 0 ? 0 : at - float(a);
      const float v = tape_[uint32_t(a) % TAPE] * (1.0f - f) + tape_[uint32_t(a + 1) % TAPE] * f;
      ++st.tapeW;
      buf[i] = int16_t(v);
    }
  }

  static void filter(State& st, const Slot& s, int16_t* buf, size_t n, uint32_t rate) {
    if (s.x != st.fx || s.y != st.fy) {  // a state-variable low-pass (Chamberlin), worked out on a change
      st.fx = s.x, st.fy = s.y;
      const float fc = 200.0f * std::pow(25.0f, s.x / 255.0f);  // 200 Hz .. 5 kHz
      st.f = 2.0f * std::sin(3.14159265f * fc / float(rate));
      st.damp = 2.0f - 1.8f * (s.y / 255.0f);  // 2 (none) .. 0.2 (ringing)
    }
    for (size_t i = 0; i < n; ++i) {
      const float in = buf[i];
      st.lp += st.f * st.bp;
      const float hp = in - st.lp - st.damp * st.bp;
      st.bp += st.f * hp;
      float v = st.lp;
      v = v > 32767.f ? 32767.f : (v < -32768.f ? -32768.f : v);
      buf[i] = int16_t(v);
    }
  }
};

}  // namespace cellphone
