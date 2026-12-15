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
