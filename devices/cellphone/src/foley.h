#pragma once
// The office's machines, as sounds: synthesised foley, not a chip. Four voices, one a machine,
// each restarted by its hit:
//
//   0 the bin     the kick: a kicked metal waste-paper bin, a falling thud with a tinny rattle
//   1 the stapler the clap: a press (a dull click) and, a moment later, the staple biting
//   2 the stamp   the snare: a wooden thump and the slap of the paper under it
//   3 the shredder the hats: a motor's buzz and paper torn, a short burst of teeth
//
// Two macros over all of them: PAPER (0..255, 128 as built) tunes them down or up an octave,
// INK (0..255) shortens or lengthens them by up to two times; the room (0..2) is the track's sound:
// the office, a big open-plan floor (longer, a slap of echo), the basement (darker, crushed).
// Pure: floats a sample, no heap; about as costly as one chip voice each.
#include <cmath>
#include <cstddef>
#include <cstdint>

namespace cellphone {

class Foley {
public:
  static constexpr int MACHINES = 4;

  explicit Foley(float rate = 32000.0f) : rate_(rate) {}

  void setMacros(uint8_t paper, uint8_t ink, uint8_t room) {
    pitch_ = std::exp2((paper - 128) / 128.0f);
    length_ = std::exp2((ink - 128) / 128.0f);
    room_ = room % 3;
  }

  // A machine fires (note 0..3), velocity 1..127.
  void hit(uint8_t machine, uint8_t vel) {
    if (machine >= MACHINES || vel == 0) return;
    Voice& v = voice_[machine];
    v.on = true, v.t = 0, v.amp = vel / 127.0f;
    v.ph1 = v.ph2 = v.ph3 = 0, v.lp = v.bp1 = v.bp2 = 0;
  }
  // The groove's own calls (an Out for groove::play): only hits mean anything here.
  void noteOn(uint8_t, uint8_t) {}
  void noteOff(uint8_t) {}
  void allNotesOff() {}
  bool sounding() const {
    for (const Voice& v : voice_)
      if (v.on) return true;
    return false;
  }

  // `n` samples, written (not added).
  void render(int16_t* out, size_t n) {
    for (size_t i = 0; i < n; ++i) {
      float s = 0;
      for (int m = 0; m < MACHINES; ++m)
        if (voice_[m].on) s += sample(m);
      if (room_ == 1) {  // open plan: a slap of echo off the far wall
        const float e = echo_[echoAt_] / 16384.0f, w = s + e * 0.35f;
        echo_[echoAt_] = int16_t((w > 1.9f ? 1.9f : (w < -1.9f ? -1.9f : w)) * 16384.0f);
        echoAt_ = (echoAt_ + 1) % ECHO;
        s += e * 0.45f;
      } else if (room_ == 2) {  // the basement: darker, crushed
        dark_ += (s - dark_) * 0.25f;
        s = std::trunc(dark_ * 24.0f) / 24.0f;
      }
      s = s > 1 ? 1 : (s < -1 ? -1 : s);
      out[i] = int16_t(s * 26000.0f);
    }
  }

private:
  struct Voice {
    bool on = false;
    uint32_t t = 0;
    float amp = 1, ph1 = 0, ph2 = 0, ph3 = 0, lp = 0, bp1 = 0, bp2 = 0;
  };
  static constexpr int ECHO = 2400;  // 75 ms at 32 kHz

  float noise() {
    seed_ = seed_ * 1664525u + 1013904223u;
    return int32_t(seed_) / 2147483648.0f;
  }
  static float env(float t, float decay) { return std::exp(-t / decay); }
  float tri(float& ph, float hz) {
    ph += hz / rate_;
    ph -= std::floor(ph);
    return ph < 0.5f ? ph * 4 - 1 : 3 - ph * 4;
  }
  float square(float& ph, float hz) {
    ph += hz / rate_;
    ph -= std::floor(ph);
    return ph < 0.5f ? 1.0f : -1.0f;
  }
  // A two-pole band-pass around `hz` (state in a, b): a ringing body.
  float band(Voice& v, float in, float hz, float q) {
    const float f = 2.0f * std::sin(3.14159265f * (hz < rate_ / 6 ? hz : rate_ / 6) / rate_);
    v.bp2 += f * v.bp1;
    const float hp = in - v.bp2 - v.bp1 / q;
    v.bp1 += f * hp;
    return v.bp1;
  }

  float sample(int m) {
    Voice& v = voice_[m];
    const float t = v.t / rate_, len = length_ * (room_ == 1 ? 1.4f : 1.0f), p = pitch_;
    ++v.t;
    float s = 0, end = 0;
    switch (m) {
      case 0: {  // the bin: a thud falling from 140 to 48 Hz, and the tin rattling
        const float f = (48.0f + 92.0f * env(t, 0.03f)) * p;
        s = tri(v.ph1, f) * env(t, 0.16f * len) * 1.1f;
        const float rattle = (square(v.ph2, 417.0f * p) + square(v.ph3, 593.0f * p)) * 0.5f;
        s += band(v, rattle + noise() * 0.4f, 1900.0f * p, 3.0f) * env(t, 0.05f * len) * 0.35f;
        end = 0.6f * len;
        break;
      }
      case 1: {  // the stapler: a press, then 45 ms later the staple biting (bright, short)
        const float press = noise() * env(t, 0.006f) * 0.6f;
        const float t2 = t - 0.045f / (0.6f + 0.4f * len);
        const float bite = t2 >= 0 ? (noise() * 0.5f + square(v.ph1, 2600.0f * p) * 0.5f) * env(t2, 0.012f * len) : 0;
        s = band(v, press + bite, 3100.0f * p, 2.0f) * 0.9f + bite * 0.25f;
        end = 0.25f * len;
        break;
      }
      case 2: {  // the stamp: a wooden thump at 190 Hz and the paper's slap
        s = tri(v.ph1, (190.0f + 120.0f * env(t, 0.01f)) * p) * env(t, 0.05f * len) * 0.8f;
        s += band(v, noise(), 1250.0f * p, 1.4f) * env(t, 0.03f * len) * 0.9f;
        end = 0.3f * len;
        break;
      }
      default: {  // the shredder: a motor's buzz and torn paper, its teeth at 34 Hz
        const float teeth = 0.55f + 0.45f * (square(v.ph2, 34.0f * p) > 0 ? 1.0f : 0.0f);
        v.lp += (noise() - v.lp) * 0.55f;
        const float torn = (noise() - v.lp) * teeth;  // the high part of the noise
        const float motor = (square(v.ph1, 96.0f * p) * 0.25f) * env(t, 0.2f * len);
        const float a = t < 0.004f ? t / 0.004f : env(t - 0.004f, 0.07f * len);
        s = (torn * 0.7f + motor) * a;
        end = 0.45f * len;
        break;
      }
    }
    if (t > end) v.on = false;
    return s * v.amp * 0.8f;
  }

  float rate_;
  Voice voice_[MACHINES];
  float pitch_ = 1, length_ = 1, dark_ = 0;
  uint8_t room_ = 0;
  uint32_t seed_ = 0x0FF1CE;
  int16_t echo_[ECHO] = {};  // 4.8 KB
  int echoAt_ = 0;
};

}  // namespace cellphone
