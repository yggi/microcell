#pragma once
#include <cmath>
#include <cstddef>
#include <cstdint>

#include "engine.h"

namespace mc::engine {

// The test engine: eight sine voices on any channel, a 5 ms attack and a 150 ms release, a quarter
// of full scale at velocity 127. What the hardware check plays to prove a device's audio path.
class Sine : public Engine {
public:
  static constexpr uint8_t VOICES = 8;

  const char* id() const override { return "test"; }

  void begin(uint32_t r) override {
    rate = static_cast<float>(r);
    for (size_t i = 0; i < TABLE; ++i) table[i] = std::sin(6.28318530718f * i / TABLE);
    attackStep = 1.0f / (0.005f * rate);
    releaseStep = 1.0f / (0.150f * rate);
    for (Voice& v : voices) v = Voice{};
  }

  void midi(const MidiMsg& m) override {
    if (m.isNoteOn()) return on(m.data1, m.data2);
    if (m.isNoteOff()) return off(m.data1);
    if (m.isCc() && (m.data1 == 120 || m.data1 == 123))
      for (Voice& v : voices) v.held = false;
  }

  void render(float* left, float* right, size_t n) override {
    for (size_t k = 0; k < n; ++k) left[k] = 0;
    for (Voice& v : voices) {
      if (v.env <= 0 && !v.held) continue;
      for (size_t k = 0; k < n; ++k) {
        v.env += v.held ? attackStep : -releaseStep;
        if (v.env > 1) v.env = 1;
        if (v.env < 0) { v.env = 0; break; }
        left[k] += table[v.phase >> (32 - BITS)] * v.env * v.gain;
        v.phase += v.inc;
      }
    }
    for (size_t k = 0; k < n; ++k) right[k] = left[k];
  }

  uint8_t sounding() const {
    uint8_t c = 0;
    for (const Voice& v : voices) c += v.held || v.env > 0;
    return c;
  }

private:
  static constexpr uint8_t BITS = 10;
  static constexpr size_t TABLE = 1u << BITS;

  struct Voice {
    uint8_t note = 0;
    bool held = false;
    float env = 0, gain = 0;
    uint32_t phase = 0, inc = 0;
    uint32_t age = 0;
  };

  float table[TABLE] = {};
  Voice voices[VOICES];
  float rate = 48000, attackStep = 0, releaseStep = 0;
  uint32_t ages = 0;

  void on(uint8_t note, uint8_t vel) {
    Voice* pick = &voices[0];
    for (Voice& v : voices) {
      if (!v.held && v.env <= 0) { pick = &v; break; }
      if (v.age < pick->age) pick = &v;  // else the oldest
    }
    const float hz = 440.0f * std::pow(2.0f, (note - 69) / 12.0f);
    *pick = Voice{note, true, 0, 0.25f * vel / 127.0f, 0, static_cast<uint32_t>(hz / rate * 4294967296.0), ++ages};
  }

  void off(uint8_t note) {
    for (Voice& v : voices)
      if (v.held && v.note == note) v.held = false;
  }
};

}  // namespace mc::engine
