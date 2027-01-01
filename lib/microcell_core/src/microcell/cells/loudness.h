#pragma once
// How loud a cells instrument plays, heard once as it is built, so that a device can set every instrument it plays at
// one level: the built-in ones and those a host sent alike, none louder or quieter than another for being written so.
#include <cmath>
#include <cstddef>
#include <cstdint>

#include "instrument.h"

namespace mc::cells {

struct Loudness {
  static constexpr int NOTES[3] = {36, 60, 84};        // a melodic instrument's probes, over its loudest register
  static constexpr int HITS[3] = {36, 38, 42};         // a kit's: a kick, a snare, a closed hat
  static constexpr float VELOCITY = 100.0f / 127.0f;   // as a step plays by default
  static constexpr double HELD = 0.8;                  // seconds each is held and heard for
  static constexpr double WINDOW = 0.05;               // seconds: its loudness is its loudest window's RMS (a pad's swell, a pluck's strike)
  static constexpr float QUIETEST = 1e-4f;             // below it, nothing was heard: no level is read from it

  // The RMS of the probe, of an instrument built anew from `code` at `rate`: a melodic one's loudest of three notes two
  // octaves apart (a bass is heard low, a lead high), a kit's mean of its hits; 0 when it doesn't build or plays nothing.
  // Renders HELD seconds a probe: up to a few hundred ms of core 0 on fifth, once a build.
  static float of(const uint8_t* code, size_t size, double rate) {
    Instrument in;
    if (!in.begin(code, size, rate)) return 0;
    float loudest = 0, sum = 0;
    if (!in.kit()) {
      for (int note : NOTES) loudest = std::fmax(loudest, heard(in, note, rate));
      return loudest;
    }
    for (int note : HITS) sum += heard(in, note, rate);
    return sum / 3;
  }

  // The gain that brings `rms` to `target`, kept within 1/16 and 16 (24 dB either way) so that a probe that missed
  // the instrument's range can't blow it up; 1 when nothing was heard.
  static float trim(float rms, float target) {
    if (!(rms > QUIETEST)) return 1;
    const float g = target / rms;
    return g < 0.0625f ? 0.0625f : g > 16 ? 16 : g;
  }

private:
  static float heard(Instrument& in, int note, double rate) {
    Instrument::Key key;
    if (!in.press(note, VELOCITY, &key)) return 0;
    float out[64];
    double sum = 0, loudest = 0;
    long n = 0;
    const long frames = static_cast<long>(HELD * rate), window = static_cast<long>(WINDOW * rate);
    for (long at = 0; at < frames; at += 64) {
      in.render(out, 64);
      for (float x : out) sum += static_cast<double>(x) * x;
      if ((n += 64) >= window) loudest = std::fmax(loudest, sum / n), sum = 0, n = 0;
    }
    in.release(key);
    in.choke(0, 0);
    for (int k = 0; k < 8; ++k) in.render(out, 64);  // (let go, before the next)
    return static_cast<float>(std::sqrt(loudest));
  }
};

}  // namespace mc::cells
