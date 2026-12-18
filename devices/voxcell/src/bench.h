#pragma once
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstring>

// The sound vox-cell's concept leans on, written to be measured, not yet to be played: a pad voice
// (three detuned band-limited saws, a state-variable low-pass, a slow envelope, spread across the
// stereo field) and a stereo reverb (four delay lines mixed by a Hadamard matrix, damped, behind two
// all-pass diffusers a side). The hardware test times them on the S3 to say how many voices and how
// much reverb fit a core at 48 kHz; tools/render_bench.cpp renders them to a WAV on the computer. Pure,
// float, no heap.
// The audio path's functions, placed in internal RAM on the board (-DVOX_HOT=... in platformio.ini):
// run from flash they share the cache with the panel's PSRAM traffic and stall on each flash write.
#ifndef VOX_HOT
#define VOX_HOT
#endif

namespace voxcell::bench {

static constexpr float RATE = 48000.0f;
static constexpr float PI_F = 3.14159265358979f;

// PolyBLEP: the step of a saw's reset smoothed over a sample either side
VOX_HOT inline float polyBlep(float t, float dt) {
  if (t < dt) {
    t /= dt;
    return t + t - t * t - 1.0f;
  }
  if (t > 1.0f - dt) {
    t = (t - 1.0f) / dt;
    return t * t + t + t + 1.0f;
  }
  return 0.0f;
}

class PadVoice {
public:
  void start(float midiNote, float pan, uint32_t seed) {
    const float f = 440.0f * std::pow(2.0f, (midiNote - 69.0f) / 12.0f);
    static constexpr float CENTS[3] = {-9.0f, 0.0f, 7.0f};
    for (int i = 0; i < 3; ++i) {
      dt[i] = f * std::pow(2.0f, CENTS[i] / 1200.0f) / RATE;
      seed = seed * 1664525u + 1013904223u;
      phase[i] = static_cast<float>(seed >> 8) / 16777216.0f;
    }
    const float a = (pan * 0.5f + 0.5f) * PI_F * 0.5f;
    gl = std::cos(a);
    gr = std::sin(a);
    gate = true;
  }
  void release() { gate = false; }
  bool sounding() const { return gate || env > 0.0005f; }

  // cutoff 0..1 (about 60 Hz to 8 kHz), resonance 0..1
  void setFilter(float cutoff, float resonance) {
    const float hz = 60.0f * std::pow(133.0f, cutoff);
    g = std::tan(PI_F * hz / RATE);
    k = 2.0f - 1.9f * resonance;
  }

  // Adds n frames into interleaved stereo `out`.
  VOX_HOT void render(float* out, size_t n) {
    const float att = 1.0f / (2.0f * RATE), rel = 1.0f / (4.0f * RATE);  // 2 s in, 4 s out
    const float a1 = 1.0f / (1.0f + g * (g + k)), a2 = g * a1, a3 = g * a2;
    for (size_t i = 0; i < n; ++i) {
      float s = 0.0f;
      for (int o = 0; o < 3; ++o) {
        float t = phase[o];
        s += 2.0f * t - 1.0f - polyBlep(t, dt[o]);
        t += dt[o];
        phase[o] = t >= 1.0f ? t - 1.0f : t;
      }
      // TPT state-variable filter, low-pass out (Zavalishin)
      const float v3 = s - ic2;
      const float v1 = a1 * ic1 + a2 * v3;
      const float v2 = ic2 + a2 * ic1 + a3 * v3;
      ic1 = 2.0f * v1 - ic1;
      ic2 = 2.0f * v2 - ic2;
      env += gate ? (env < 1.0f ? att : 0.0f) : (env > 0.0f ? -rel : 0.0f);
      if (env < 0.0f) env = 0.0f;
      const float v = v2 * env * (1.0f / 3.0f);
      out[2 * i] += v * gl;
      out[2 * i + 1] += v * gr;
    }
  }

private:
  float phase[3] = {}, dt[3] = {};
  float g = 0.2f, k = 1.4f, ic1 = 0.0f, ic2 = 0.0f;
  float env = 0.0f, gl = 0.7f, gr = 0.7f;
  bool gate = false;
};

// A delay line of a fixed length, read at its end
template <size_t N> struct Line {
  float buf[N] = {};
  size_t pos = 0;
  float read() const { return buf[pos]; }
  void write(float v) {
    buf[pos] = v;
    pos = pos + 1 == N ? 0 : pos + 1;
  }
};

// A Schroeder all-pass of a fixed length
template <size_t N> struct AllPass {
  Line<N> line;
  float process(float x, float gain) {
    const float d = line.read();
    const float y = d - gain * x;
    line.write(x + gain * y);
    return y;
  }
};

class Reverb {
public:
  // decay 0..1 (feedback), damp 0..1 (high-frequency loss a pass), mix 0..1
  float decay = 0.86f, damp = 0.35f, mix = 0.45f;

  // In place on interleaved stereo frames.
  VOX_HOT void process(float* io, size_t n) {
    for (size_t i = 0; i < n; ++i) {
      const float inL = io[2 * i], inR = io[2 * i + 1];
      const float dl = apL2.process(apL1.process(inL, 0.6f), 0.6f);
      const float dr = apR2.process(apR1.process(inR, 0.6f), 0.6f);
      const float a = l0.read(), b = l1.read(), c = l2.read(), d = l3.read();
      // Hadamard 4: an even mix of every line into every other
      const float h0 = 0.5f * (a + b + c + d), h1 = 0.5f * (a - b + c - d);
      const float h2 = 0.5f * (a + b - c - d), h3 = 0.5f * (a - b - c + d);
      lp[0] += (h0 - lp[0]) * (1.0f - damp);
      lp[1] += (h1 - lp[1]) * (1.0f - damp);
      lp[2] += (h2 - lp[2]) * (1.0f - damp);
      lp[3] += (h3 - lp[3]) * (1.0f - damp);
      l0.write(dl + decay * lp[0]);
      l1.write(dr + decay * lp[1]);
      l2.write(dl + decay * lp[2]);
      l3.write(dr + decay * lp[3]);
      const float wl = a + c, wr = b + d;
      io[2 * i] = inL * (1.0f - mix) + wl * mix;
      io[2 * i + 1] = inR * (1.0f - mix) + wr * mix;
    }
  }

  // the memory its lines take, in bytes
  static constexpr size_t bytes() { return (2203 + 2593 + 3011 + 3407 + 2 * (557 + 211) + 2 * (577 + 241)) * sizeof(float); }

private:
  Line<2203> l0;
  Line<2593> l1;
  Line<3011> l2;
  Line<3407> l3;
  AllPass<557> apL1;
  AllPass<211> apL2;
  AllPass<577> apR1;
  AllPass<241> apR2;
  float lp[4] = {};
};

// Interleaved float frames to 16-bit, soft-clipped
VOX_HOT inline void toPcm(const float* in, int16_t* out, size_t frames, float gain) {
  for (size_t i = 0; i < 2 * frames; ++i) {
    float v = in[i] * gain;
    v = v / (1.0f + std::fabs(v));  // soft clip
    out[i] = static_cast<int16_t>(v * 32767.0f);
  }
}

// A pad of `voices` voices on a slow chord, its reverb, rendered a block at a time.
template <int MAX_VOICES> class Pad {
public:
  void start(int voices, uint32_t seed) {
    static constexpr float CHORD[6] = {50, 57, 62, 65, 69, 72};  // D minor, open
    count = voices > MAX_VOICES ? MAX_VOICES : voices;
    for (int v = 0; v < count; ++v) {
      voice[v].setFilter(0.55f, 0.25f);
      voice[v].start(CHORD[v % 6] + 12.0f * static_cast<float>(v / 6 % 2), (v % 2 ? 0.6f : -0.6f) * (v % 3) / 2.0f,
                     seed + static_cast<uint32_t>(v) * 7919u);
    }
  }
  void releaseAll() {
    for (int v = 0; v < count; ++v) voice[v].release();
  }
  // n frames of interleaved stereo, the reverb on when `wet`
  VOX_HOT void render(float* out, size_t n, bool wet = true) {
    std::memset(out, 0, n * 2 * sizeof(float));
    for (int v = 0; v < count; ++v) voice[v].render(out, n);
    if (wet) reverb.process(out, n);
  }
  int count = 0;
  PadVoice voice[MAX_VOICES];
  Reverb reverb;
};

}  // namespace voxcell::bench
