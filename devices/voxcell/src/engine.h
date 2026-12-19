#pragma once
#include <cmath>
#include <cstddef>
#include <cstring>

#include "bench.h"
#include "instrument.h"

// vox-cell's sound: the instrument's twelve targets played by the bench's pad voices (at 24 kHz,
// upsampled once) into its reverb. Each voice glides to its target's level and pan; a voice is
// retuned only when its target names another note, which the instrument does once it has faded.
// Pure: the device's audio task and tools/play_session.cpp call it a block at a time.
namespace voxcell {

class Engine {
public:
  static constexpr size_t MAX_BLOCK = bench::Pad<instrument::VOICES>::MAX_BLOCK;

  void begin() {
    for (int v = 0; v < instrument::VOICES; ++v) {
      auto& pv = pad.voice[v];
      pv.setTimes(0.05f, 0.05f);  // the gate opens at once; the level does the shaping
      pv.setLevel(0, 0.1f);
      pv.start(50, 0, 0x9E3779B9u * static_cast<uint32_t>(v + 1));
      note[v] = -1;
      cutoff[v] = -1;
    }
    pad.count = instrument::VOICES;
    pad.reverb.decay = 0.9f, pad.reverb.mix = 0.5f;
  }

  // The latest targets: applied at the next block
  void set(const instrument::Target* t) {
    for (int v = 0; v < instrument::VOICES; ++v) {
      auto& pv = pad.voice[v];
      if (t[v].note >= 0 && t[v].note != note[v]) pv.setNote(t[v].pitch), note[v] = t[v].note;
      pv.setLevel(t[v].note >= 0 ? t[v].level * GAIN : 0, t[v].tau);
      pv.setPan(t[v].pan);
      if (std::fabs(t[v].cutoff - cutoff[v]) > 0.005f) pv.setFilter(t[v].cutoff, 0.2f), cutoff[v] = t[v].cutoff;
    }
  }

  // n frames (even, MAX_BLOCK at most) of interleaved stereo at 48 kHz
  void render(float* out, size_t n) { pad.render(out, n); }

  bench::Pad<instrument::VOICES> pad;

private:
  static constexpr float GAIN = 0.35f;  // twelve full voices stay under the soft clip's knee
  int8_t note[instrument::VOICES] = {};
  float cutoff[instrument::VOICES] = {};
};

}  // namespace voxcell
