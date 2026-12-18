#pragma once
// The telephone line's own sounds, as the network makes them rather than as a chip plays notes:
// DTMF, the two sine tones a keypad sends for each key (the low row tone and the high column
// tone, as ITU-T Q.23 fixes them). Pure.
#include <cmath>
#include <cstddef>
#include <cstdint>

namespace cellphone {

// The keypad's frequencies: rows 697 770 852 941 Hz, columns 1209 1336 1477 (1633: A-D) Hz.
inline bool dtmfTones(char key, float& low, float& high) {
  static const char* const ROWS[4] = {"123A", "456B", "789C", "*0#D"};
  static const float ROW_HZ[4] = {697, 770, 852, 941}, COL_HZ[4] = {1209, 1336, 1477, 1633};
  for (int r = 0; r < 4; ++r)
    for (int c = 0; c < 4; ++c)
      if (ROWS[r][c] == key) return low = ROW_HZ[r], high = COL_HZ[c], true;
  return false;
}

// One DTMF tone at a time, for `ms` milliseconds, with 2 ms edges so it clicks no more than a
// real keypad does.
class Dtmf {
public:
  explicit Dtmf(float rate = 32000.0f) : rate_(rate) {}
  void press(char key, int ms = 90) {
    float lo, hi;
    if (!dtmfTones(key, lo, hi)) return;
    stepLo_ = lo / rate_, stepHi_ = hi / rate_;
    phLo_ = phHi_ = 0;
    left_ = total_ = uint32_t(ms * rate_ / 1000.0f);
  }
  bool sounding() const { return left_ > 0; }
  // `n` samples added into `out` at `gain` (0..1).
  void add(int16_t* out, size_t n, float gain) {
    const uint32_t edge = uint32_t(rate_ * 0.002f);
    for (size_t i = 0; i < n && left_; ++i, --left_) {
      const uint32_t done = total_ - left_;
      const float a = done < edge ? float(done) / edge : (left_ < edge ? float(left_) / edge : 1.0f);
      phLo_ += stepLo_, phHi_ += stepHi_;
      phLo_ -= phLo_ >= 1 ? 1 : 0, phHi_ -= phHi_ >= 1 ? 1 : 0;
      const float s = (std::sin(6.2831853f * phLo_) + std::sin(6.2831853f * phHi_)) * 0.5f * a * gain;
      const int v = out[i] + int(s * 32767.0f);
      out[i] = int16_t(v > 32767 ? 32767 : (v < -32768 ? -32768 : v));
    }
  }

private:
  float rate_, stepLo_ = 0, stepHi_ = 0, phLo_ = 0, phHi_ = 0;
  uint32_t left_ = 0, total_ = 0;
};

}  // namespace cellphone

namespace cellphone {

// The phone's own line sound (its first LINE, the default): each step of the number dialed sounds
// as the DTMF pair of its digit, as a keypad sends it, tuned so its row tone sits two octaves
// over the note, with a soft sine on the note under it for body (Sebastian, 2026-12-18: an octave
// lower than first built, which was too shrill). Played like a
// bassline: an accent louder and brighter, a slide glides into the note without a new attack.
// Its four knobs are the DIALTONE pads': TONE (cutoff, resonance of a resonant low-pass over the
// pair, driven a little so there is something to filter) and RING (the filter's envelope, the
// decay). Pure; floats, no heap.
class Keytone {
public:
  explicit Keytone(float rate = 32000.0f) : rate_(rate) {}

  // The digit the next note dials ('0'..'9', '*', '#'): its tone pair's ratio.
  void key(char k) {
    float lo, hi;
    if (dtmfTones(k, lo, hi)) ratio_ = hi / lo;
  }
  // The knobs, 0..255 each (128 as built).
  void setKnobs(uint8_t cutoff, uint8_t resonance, uint8_t envelope, uint8_t decay) {
    cutoff_ = 300.0f * std::exp2(cutoff / 255.0f * 4.6f);  // 300 Hz .. 7.3 kHz
    q_ = 1.0f - resonance / 255.0f * 0.85f;
    env_ = envelope / 255.0f;
    decay_ = std::exp(-1.0f / (rate_ * 0.05f * std::exp2(decay / 255.0f * 4.6f)));  // 50 ms .. 1.2 s
  }

  // The groove's calls (an Out for groove::play).
  void noteOn(uint8_t note, uint8_t vel) {
    const float f = 440.0f * std::exp2((note - 69) / 12.0f);
    target_ = f;
    if (!(amp_ > 0.02f && holding_)) freq_ = f, amp_ = vel / 127.0f, fenv_ = 1.0f, click_ = 1.0f;
    accent_ = vel >= 120 ? 1.4f : 1.0f;
    holding_ = true;
  }
  void noteOff(uint8_t) { holding_ = false; }
  void allNotesOff() { holding_ = false; }
  void hit(uint8_t, uint8_t) {}
  // The antenna's bend, in semitones (0 as dialled), on the whole line.
  void setBend(float semis) { bend_ = std::exp2(semis / 12.0f); }

  // `n` samples, written (not added).
  void render(int16_t* out, size_t n) {
    const float glide = 1.0f - std::exp(-1.0f / (rate_ * 0.06f));
    for (size_t i = 0; i < n; ++i) {
      if (amp_ < 0.0005f) {
        out[i] = 0;
        lp_ *= 0.99f, bp_ *= 0.99f;
        continue;
      }
      freq_ += (target_ - freq_) * glide;
      const float f0 = freq_ * bend_, row = f0 * 4.0f, col = row * ratio_, body = f0;
      phRow_ += row / rate_, phCol_ += col / rate_, phBody_ += body / rate_;
      phRow_ -= phRow_ >= 1 ? 1 : 0, phCol_ -= phCol_ >= 1 ? 1 : 0, phBody_ -= phBody_ >= 1 ? 1 : 0;
      float s = 0.42f * (sine(phRow_) + sine(phCol_)) + 0.5f * sine(phBody_);
      s = s * 1.6f / (1.0f + std::fabs(s * 1.6f));  // driven a little
      // the resonant low-pass (state variable), opened by the envelope
      float fc = cutoff_ * (1.0f + env_ * 3.0f * fenv_ * accent_);
      fc = fc > rate_ * 0.14f ? rate_ * 0.14f : fc;  // 4.5 kHz: past it the filter ran away into a fixed screech
      const float f = 6.2831853f * fc / rate_;  // 2 sin(pi fc / rate), near enough this low
      lp_ += f * bp_;
      const float hp = s - lp_ - q_ * bp_;
      bp_ += f * hp;
      float v = lp_ * amp_ * accent_ * 0.8f;
      v += click_ * 0.08f * (phRow_ < 0.5f ? 1.0f : -1.0f), click_ *= 0.9f;  // the key's contact
      amp_ *= holding_ ? decay_ : decay_ * decay_;
      fenv_ *= 0.9993f;
      v = v > 1 ? 1 : (v < -1 ? -1 : v);
      out[i] = int16_t(v * 30000.0f);
    }
  }

private:
  static float sine(float ph) {  // a table, not sinf: three of these a sample
    static float t[1024];
    static bool ready = false;
    if (!ready) {
      for (int i = 0; i < 1024; ++i) t[i] = std::sin(6.2831853f * i / 1024);
      ready = true;
    }
    return t[int(ph * 1024.0f) & 1023];
  }
  float rate_, ratio_ = 1209.0f / 697.0f;
  float freq_ = 110, target_ = 110, bend_ = 1, amp_ = 0, fenv_ = 0, click_ = 0, accent_ = 1;
  float phRow_ = 0, phCol_ = 0, phBody_ = 0, lp_ = 0, bp_ = 0;
  float cutoff_ = 1800, q_ = 0.55f, env_ = 0.5f, decay_ = 0.999f;
  bool holding_ = false;
};

}  // namespace cellphone
