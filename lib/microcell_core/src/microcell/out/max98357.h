#pragma once
// The output stage before a MAX98357A, the I2S amplifier: the engines' stereo mix to its one speaker. Mono on both slots
// (the amplifier plays the left one), the volume glided, then a limiter that holds every sample under a ceiling set by
// the amplifier's gain, so a loud patch is turned down instead of browning out the USB port. Pure.
//
// The ceiling, from the MAX98357A's datasheet (read, not measured): its output in dBV is the sample in dBFS + 2.1 dB +
// its gain. 7.96 dBV (2.5 V RMS) is 1.6 W into 4 ohms, about what a 500 mA port can feed beside the board.
// Lifted from devices/protocell/src/output.h @ b158c77, which plays through it.
#include <atomic>
#include <cmath>
#include <cstddef>
#include <cstdint>

namespace mc::out::max98357 {

// The gains a GPIO can set on its GAIN pin: driven high, left open, driven low
enum Gain : uint8_t { GAIN_3DB = 0, GAIN_9DB = 1, GAIN_12DB = 2 };
static constexpr int GAIN_DB[] = {3, 9, 12};

static constexpr float CEILING_DBV = 7.96f, AMP_DBV_AT_FULL_SCALE = 2.1f;

inline float ceilingFor(Gain g) {
  const float db = CEILING_DBV - AMP_DBV_AT_FULL_SCALE - static_cast<float>(GAIN_DB[g]);
  return db >= 0 ? 1.0f : std::pow(10.0f, db / 20.0f);
}

class Output {
public:
  void begin(uint32_t rate) {
    release = 1.0f - std::exp(-1.0f / (0.100f * static_cast<float>(rate)));
    glide = 1.0f - std::exp(-1.0f / (0.010f * static_cast<float>(rate)));
  }

  // From any task. The volume is 0..1, squared to a gain (0.5 is -12 dB).
  void setVolume(float v) { volume_.store(v < 0 ? 0 : v > 1 ? 1 : v, std::memory_order_relaxed); }
  float volume() const { return volume_.load(std::memory_order_relaxed); }
  void setCeiling(float c) { ceiling_.store(c, std::memory_order_relaxed); }
  float ceiling() const { return ceiling_.load(std::memory_order_relaxed); }
  // The most the limiter turned down since the last call, as a gain (1: it did nothing)
  float takeReduction() { return least_.exchange(1.0f, std::memory_order_relaxed); }

  // `n` frames, on the audio task: left and right in, one signal out on both slots
  void run(const float* left, const float* right, int16_t* out, size_t n) {
    const float v = volume(), want = v * v, top = ceiling();
    float least = 1.0f;
    for (size_t k = 0; k < n; ++k) {
      level += (want - level) * glide;
      const float x = (left[k] + right[k]) * HALF_POWER * level;  // a voice in the middle at its own level
      const float a = std::fabs(x);
      reduce += (1.0f - reduce) * release;
      if (a * reduce > top) reduce = top / a;  // at once: no sample passes the ceiling
      if (reduce < least) least = reduce;
      const int16_t s = static_cast<int16_t>(std::lrintf(x * reduce * 32767.0f));
      out[2 * k] = out[2 * k + 1] = s;
    }
    if (least < least_.load(std::memory_order_relaxed)) least_.store(least, std::memory_order_relaxed);
  }

private:
  static constexpr float HALF_POWER = 0.70710678f;
  std::atomic<float> volume_{0.7f}, ceiling_{1.0f}, least_{1.0f};
  float level = 0, reduce = 1.0f;  // (from silence: no click as it starts)
  float glide = 0.002f, release = 0.0002f;
};

}  // namespace mc::out::max98357
