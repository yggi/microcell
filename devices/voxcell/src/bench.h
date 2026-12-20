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
// The pad's voices run at half the rate: an ambient pad's filter stays at 8 kHz or below, so the
// saws lose nothing audible there, and they cost half. Pad upsamples their sum once (Halfband).
static constexpr float VRATE = RATE / 2;
static constexpr float PI_F = 3.14159265358979f;

class PadVoice {
public:
  void start(float midiNote, float pan, uint32_t seed) {
    setNote(midiNote);
    for (int i = 0; i < 3; ++i) {
      seed = seed * 1664525u + 1013904223u;
      phase[i] = static_cast<float>(seed >> 8) / 16777216.0f;
    }
    setPan(pan);
    gate = true;
  }
  // Retuned in place: the saws keep their phases (the instrument retunes a voice only once it is silent).
  // `spread` scales the saws' detune (1: -9, 0, +7 cents).
  void setNote(float midiNote, float spread = 1.0f) {
    const float f = 440.0f * std::pow(2.0f, (midiNote - 69.0f) / 12.0f);
    static constexpr float CENTS[3] = {-9.0f, 0.0f, 7.0f};
    for (int i = 0; i < 3; ++i) {
      dt[i] = f * std::pow(2.0f, spread * CENTS[i] / 1200.0f) / VRATE;
      inv[i] = 1.0f / dt[i];
    }
  }
  // pan -1 (left) to 1 (right), equal power
  void setPan(float pan) {
    const float a = (pan * 0.5f + 0.5f) * PI_F * 0.5f;
    gl = std::cos(a);
    gr = std::sin(a);
  }
  // The envelope's times, in seconds (2 in, 4 out by default)
  void setTimes(float attackS, float releaseS) {
    att = 1.0f / (attackS * VRATE);
    rel = 1.0f / (releaseS * VRATE);
  }
  // A level (0 to 1) the voice glides to, `tau` seconds a step of 1/e (ramped within each block)
  void setLevel(float target, float tauS) {
    lvlTarget = target;
    tau = tauS > 0.001f ? tauS : 0.001f;
  }
  void setLevelNow(float v) { lvl = lvlTarget = v; }
  float level() const { return lvl; }
  void release() { gate = false; }
  bool sounding() const { return gate || env > 0.0005f; }

  // cutoff 0..1 (about 60 Hz to 8 kHz), resonance 0..1
  void setFilter(float cutoff, float resonance) {
    const float hz = 60.0f * std::pow(133.0f, cutoff);
    g = std::tan(PI_F * hz / VRATE);
    k = 2.0f - 1.9f * resonance;
  }

  // Adds n frames (at VRATE) into interleaved stereo `out`. The state is read into locals first: written
  // through `out` (a float*), members would be reloaded and stored every sample, as the compiler
  // can't tell they don't alias. The envelope moves by one step a block (its turn at the top
  // clamped once a block), so the loop has no branch but the saws' resets.
  VOX_HOT void render(float* __restrict out, size_t n) {
    if (lvl == 0.0f && lvlTarget == 0.0f) return;  // silent by its level (vox-cell's voice plays its note): no cost
    const float a1 = 1.0f / (1.0f + g * (g + k)), a2 = g * a1, a3 = g * a2;
    float p0 = phase[0], p1 = phase[1], p2 = phase[2];
    const float d0 = dt[0], d1 = dt[1], d2 = dt[2];
    const float i0 = inv[0], i1 = inv[1], i2 = inv[2];
    float s1 = ic1, s2 = ic2, e = env;
    const float step = gate ? (e < 1.0f ? att : 0.0f) : (e > 0.0f ? -rel : 0.0f);
    const float l = gl * (1.0f / 3.0f), r = gr * (1.0f / 3.0f);
    // the level's glide over this block, as a ramp: one exp a block, only while it moves
    float lv = lvl, dl = 0.0f;
    if (lvlTarget != lvl) {
      const float to = lvl + (lvlTarget - lvl) * (1.0f - std::exp(-static_cast<float>(n) / (tau * VRATE)));
      const float end = std::fabs(lvlTarget - to) < 1e-4f ? lvlTarget : to;
      dl = (end - lvl) / static_cast<float>(n);
      lvl = end;
    }
    for (size_t i = 0; i < n; ++i) {
      const float s = saw(p0, d0, i0) + saw(p1, d1, i1) + saw(p2, d2, i2);
      // TPT state-variable filter, low-pass out (Zavalishin)
      const float v3 = s - s2;
      const float v1 = a1 * s1 + a2 * v3;
      const float v2 = s2 + a2 * s1 + a3 * v3;
      s1 = 2.0f * v1 - s1;
      s2 = 2.0f * v2 - s2;
      e += step;
      lv += dl;
      const float v = v2 * e * lv;
      out[2 * i] += v * l;
      out[2 * i + 1] += v * r;
    }
    phase[0] = p0, phase[1] = p1, phase[2] = p2;
    ic1 = s1, ic2 = s2;
    env = e > 1.0f ? 1.0f : e < 0.0f ? 0.0f : e;
  }

private:
  // One band-limited saw's sample, its phase stepped; the PolyBLEP's divide taken as a multiply
  VOX_HOT static float saw(float& t, float dt, float inv) {
    float v = 2.0f * t - 1.0f;
    if (t < dt) {
      const float x = t * inv;
      v -= x + x - x * x - 1.0f;
    } else if (t > 1.0f - dt) {
      const float x = (t - 1.0f) * inv;
      v -= x * x + x + x + 1.0f;
    }
    t += dt;
    if (t >= 1.0f) t -= 1.0f;
    return v;
  }
  float phase[3] = {}, dt[3] = {}, inv[3] = {};
  float att = 1.0f / (2.0f * VRATE), rel = 1.0f / (4.0f * VRATE);  // 2 s in, 4 s out
  float lvl = 1.0f, lvlTarget = 1.0f, tau = 0.5f;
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
  // decay 0..1 (feedback), damp 0..1 (high-frequency loss a pass), mix 0..1; shimmer 0..0.5: how much
  // of the tail is fed back an octave up (0: none)
  float decay = 0.86f, damp = 0.35f, mix = 0.45f, shimmer = 0.0f;

  // In place on interleaved stereo frames.
  VOX_HOT void process(float* __restrict io, size_t n) {
    const float keep = 1.0f - damp, dry = 1.0f - mix;
    float q0 = lp[0], q1 = lp[1], q2 = lp[2], q3 = lp[3];  // in locals: see PadVoice::render
    const float sh = shimmer, keepShare = std::sqrt(1.0f - sh * sh);  // equal power: the tail's length kept
    float sq = shq, sh0 = shLow;
    size_t sp = shPos, sd = shD;
    for (size_t i = 0; i < n; ++i) {
      const float inL = io[2 * i], inR = io[2 * i + 1];
      const float dl = apL2.process(apL1.process(inL, 0.6f), 0.6f);
      const float dr = apR2.process(apR1.process(inR, 0.6f), 0.6f);
      const float a = l0.read(), b = l1.read(), c = l2.read(), d = l3.read();
      // Hadamard 4: an even mix of every line into every other
      const float h0 = 0.5f * (a + b + c + d), h1 = 0.5f * (a - b + c - d);
      const float h2 = 0.5f * (a + b - c - d), h3 = 0.5f * (a - b - c + d);
      q0 += (h0 - q0) * keep;
      q1 += (h1 - q1) * keep;
      q2 += (h2 - q2) * keep;
      q3 += (h3 - q3) * keep;
      // the shimmer: a share of the feedback taken from the lines' common part an octave up (two taps
      // of a delay line read at twice its speed, crossfaded so each wraps unheard), softened; mixed in
      // at equal power, so the tail still falls by about `decay` a pass
      const size_t ib = (sd + SHIFT / 2) & (SHIFT - 1);
      const float ga = static_cast<float>(sd < SHIFT / 2 ? sd : SHIFT - sd) * (2.0f / SHIFT);
      const float up = ga * shift[(sp - sd) & (SHIFT - 1)] + (1.0f - ga) * shift[(sp - ib) & (SHIFT - 1)];
      sq += (up - sq) * 0.3f;  // a low-pass near 2.7 kHz
      sh0 += (sq - sh0) * 0.02f;  // and a high-pass near 150 Hz: nothing low or steady goes round again
      const float lifted = sq - sh0;
      shift[sp] = 0.5f * (q0 + q1 + q2 + q3);
      sp = (sp + 1) & (SHIFT - 1);
      sd = sd ? sd - 1 : SHIFT - 1;  // the read falls behind the write by one less each sample: twice the speed
      const float keepQ = decay * keepShare, lift = decay * sh * lifted;
      l0.write(dl + keepQ * q0 + lift);
      l1.write(dr + keepQ * q1 + lift);
      l2.write(dl + keepQ * q2 + lift);
      l3.write(dr + keepQ * q3 + lift);
      const float wl = a + c, wr = b + d;
      io[2 * i] = inL * dry + wl * mix;
      io[2 * i + 1] = inR * dry + wr * mix;
    }
    lp[0] = q0, lp[1] = q1, lp[2] = q2, lp[3] = q3;
    shq = sq, shLow = sh0, shPos = sp, shD = sd;
  }

  // the memory its lines take, in bytes
  static constexpr size_t bytes() {
    return (2203 + 2593 + 3011 + 3407 + 2 * (557 + 211) + 2 * (577 + 241) + SHIFT) * sizeof(float);
  }

private:
  static constexpr size_t SHIFT = 2048;  // the shimmer's window, 43 ms
  float shift[SHIFT] = {};
  float shq = 0, shLow = 0;
  size_t shPos = 0, shD = SHIFT - 1;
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

// Twice the rate, stereo: a 23-tap Kaiser half-band (beta 5.65; flat to 8 kHz within 0.01 dB, the
// images above 16 kHz 59 dB down). Even outputs are the input itself; odd ones take 12 taps.
template <size_t MAX_IN> class Halfband {
public:
  static constexpr int K = 6;
  // m interleaved stereo frames in, 2m out
  VOX_HOT void process(const float* __restrict in, float* __restrict out, size_t m) {
    static constexpr float C[K] = {0.623130253f, -0.174791987f, 0.0730012381f, -0.0287007497f, 0.00865070015f, -0.00118318674f};
    for (int ch = 0; ch < 2; ++ch) {
      float* b = buf[ch];
      for (size_t i = 0; i < m; ++i) b[H + i] = in[2 * i + ch];
      for (size_t c = 0; c < m; ++c) {
        const float* x = b + c + K - 1;  // the centre: x[0] and x[1] are the odd output's neighbours
        float odd = 0.0f;
        for (int j = 0; j < K; ++j) odd += C[j] * (x[-j] + x[j + 1]);
        out[4 * c + ch] = x[0];
        out[4 * c + 2 + ch] = odd;
      }
      for (int i = 0; i < H; ++i) b[i] = b[m + i];
    }
  }

private:
  static constexpr int H = 2 * K - 1;  // the history a block keeps
  float buf[2][H + MAX_IN] = {};
};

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
  static constexpr size_t MAX_BLOCK = 128;  // frames a render, even
  // n frames (even, MAX_BLOCK at most) of interleaved stereo at RATE, the reverb on when `wet`:
  // the voices at VRATE, summed, upsampled
  VOX_HOT void render(float* __restrict out, size_t n, bool wet = true) {
    render(out, n, [](float*, size_t) {}, wet);
  }
  // the same, `more(half, m)` adding its own m frames at VRATE before the upsampler
  template <class More> VOX_HOT void render(float* __restrict out, size_t n, More&& more, bool wet = true) {
    const size_t m = n / 2;
    std::memset(half, 0, m * 2 * sizeof(float));
    for (int v = 0; v < count; ++v) voice[v].render(half, m);
    more(half, m);
    up.process(half, out, m);
    if (wet) reverb.process(out, n);
  }
  int count = 0;
  PadVoice voice[MAX_VOICES];
  Reverb reverb;
  Halfband<MAX_BLOCK / 2> up;
  float half[MAX_BLOCK];  // MAX_BLOCK / 2 stereo frames at VRATE
};

}  // namespace voxcell::bench
