#pragma once
// The office's machines, as sounds: synthesised foley, not a chip. Four voices, one a machine,
// each restarted by its hit:
//
//   0 the bin      the kick: a metal waste-paper bin kicked, a deep falling thump and the tin crashing
//   1 the stapler  the closed hat: one tight metallic bite
//   2 the stamp    the tom: a wooden body, falling a little, and the handle's knock
//   3 the shredder the snare: paper torn, the cutter's body, the motor's grit
//
// Two macros over all of them: PAPER (0..255, 128 as built) tunes them down or up an octave,
// INK (0..255) shortens or lengthens them by up to two times; the room (0..2) is the track's sound:
// the corner office, a big open-plan floor (longer, a slap of echo), the cellar (darker, crushed).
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
      case 0: {  // the bin kicked: a deep thump falling from 170 to 46 Hz with a click, then the tin crashing
        const float f = (46.0f + 124.0f * env(t, 0.025f)) * p;
        s = tri(v.ph1, f) * env(t, 0.22f * len) * 1.0f;
        s += noise() * env(t, 0.003f) * 0.5f;  // the toe on the tin
        float crash = 0;  // inharmonic partials, the dented tin ringing
        crash += square(v.ph2, 347.0f * p) + square(v.ph3, 513.0f * p);
        v.lp += (noise() - v.lp) * 0.3f;
        crash = band(v, crash * 0.4f + (noise() - v.lp) * 0.6f, 2600.0f * p, 1.6f);
        s += crash * env(t, 0.16f * len) * 0.45f * (t < 0.008f ? t / 0.008f : 1.0f);
        end = 0.7f * len;
        break;
      }
      case 1: {  // the stapler, a closed hat: one tight metallic bite
        v.lp += (noise() - v.lp) * 0.45f;
        const float hiss = noise() - v.lp;  // the top of the noise
        const float metal = (square(v.ph1, 3370.0f * p) + square(v.ph2, 5120.0f * p)) * 0.3f;
        s = band(v, hiss + metal, 7200.0f * p, 1.2f) * env(t, 0.018f * len) * 0.45f;
        end = 0.12f * len;
        break;
      }
      case 2: {  // the stamp, a tom: a wooden body falling from 150 to 104 Hz, the knock of the handle
        const float f = (104.0f + 46.0f * env(t, 0.06f)) * p;
        s = tri(v.ph1, f) * env(t, 0.2f * len) * 1.0f;
        s += band(v, noise(), 880.0f * p, 3.0f) * env(t, 0.012f) * 0.7f;
        end = 0.8f * len;
        break;
      }
      default: {  // the shredder, a snare: paper torn (bright noise), the cutter's body, the motor's grit
        v.lp += (noise() - v.lp) * 0.5f;
        const float torn = noise() - v.lp * 0.7f;
        const float teeth = 0.65f + 0.35f * (square(v.ph2, 62.0f * p) > 0 ? 1.0f : 0.0f);
        const float body = tri(v.ph1, (190.0f + 60.0f * env(t, 0.01f)) * p) * env(t, 0.045f * len);
        s = torn * teeth * env(t, 0.11f * len) * 0.85f + body * 0.6f;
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
