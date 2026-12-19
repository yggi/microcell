#pragma once
#include <cmath>
#include <cstddef>
#include <cstring>

#include "bench.h"
#include "grains.h"
#include "instrument.h"

// vox-cell's sound: the instrument's twelve targets played by the bench's pad voices (at 24 kHz,
// upsampled once) into its reverb, with the births' grains and the breath's thump beside them (into
// the same upsampler and reverb, whose shimmer lifts the grains' tails an octave). Each voice glides to its target's level and pan; a voice is
// retuned when its target's pitch moves: another note (which the instrument gives it once faded),
// or a new key or scale.
// Pure: the device's audio task and tools/play_session.cpp call it a block at a time.
namespace voxcell {

class Engine {
public:
  static constexpr size_t MAX_BLOCK = bench::Pad<instrument::VOICES>::MAX_BLOCK;

  void begin() {
    for (int v = 0; v < instrument::VOICES; ++v) {
      auto& pv = pad.voice[v];
      pv.setTimes(0.05f, 0.05f);  // the gate opens at once; the level does the shaping
      pv.setLevelNow(0);
      pv.start(50, 0, 0x9E3779B9u * static_cast<uint32_t>(v + 1));
      pitch[v] = -1;
      cutoff[v] = -1;
    }
    pad.count = instrument::VOICES;
    pad.reverb.decay = 0.9f, pad.reverb.mix = 0.5f;
  }

  // The latest targets: applied at the next block
  void set(const instrument::Target* t) {
    for (int v = 0; v < instrument::VOICES; ++v) {
      auto& pv = pad.voice[v];
      // a new note, or the same note in a new key or scale: retuned in place
      if (t[v].note >= 0 && t[v].pitch != pitch[v]) pv.setNote(t[v].pitch), pitch[v] = t[v].pitch;
      pv.setLevel(t[v].note >= 0 ? t[v].level * GAIN : 0, t[v].tau);
      pv.setPan(t[v].pan);
      if (std::fabs(t[v].cutoff - cutoff[v]) > 0.005f) pv.setFilter(t[v].cutoff, 0.2f), cutoff[v] = t[v].cutoff;
    }
  }

  // A mood's reverb
  void mood(const instrument::Mood& m) { pad.reverb.decay = m.decay, pad.reverb.mix = m.wet, pad.reverb.shimmer = m.shimmer; }

  // What a generation rang, from now (its grains each after their delay)
  void ring(const instrument::Events& e) {
    for (int g = 0; g < e.grains; ++g) {
      const auto& gr = e.grain[g];
      grain.add(gr.pitch, gr.level * GRAIN_GAIN, gr.pan, gr.kind, static_cast<uint32_t>(gr.delayMs) * static_cast<uint32_t>(bench::VRATE) / 1000u);
    }
    if (e.pulse > 0) grain.pulse.start(e.pulsePitch, e.pulse * PULSE_GAIN);
  }

  // n frames (even, MAX_BLOCK at most) of interleaved stereo at 48 kHz
  void render(float* out, size_t n) {
    pad.render(out, n, [this](float* half, size_t m) {
      grain.render(half, m);
      grain.pulse.render(half, m);
    });
  }

  static constexpr int GRAINS = 12;  // sounding at once: a generation's eight, and the last ones' tails
  bench::Pad<instrument::VOICES> pad;
  grains::Grains<GRAINS> grain;

private:
  static constexpr float GAIN = 0.35f;  // twelve full voices stay under the soft clip's knee
  static constexpr float GRAIN_GAIN = 0.3f, PULSE_GAIN = 0.8f;
  float pitch[instrument::VOICES] = {};
  float cutoff[instrument::VOICES] = {};
};

}  // namespace voxcell
