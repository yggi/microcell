// A spike of cells' renderer on the device (vox-cell's feasibility question, not its engine yet):
// one voice's note path as cells' `createRenderer` sounds it, in float32, so a note cells' live
// player is handed (`pressedNote`) sounds here as it does there. It covers what the seed's saw bass
// needs: a built-in wave as band-limited tables, a note's envelope, a moving low-pass on the voice's
// chain (an `env` track or a fixed point), the voice's level and pan. Proven against cells' own
// render by tools/cells_golden (run.sh); timed on the board by the hardware check's "Cells note".
//
// Lifted from yggi/cells src/engine/render.ts @ 366d5b30 (waveOf, builtinTerms, tableFor,
// envelopeAt, schedule, the voice's `sound` and `filter` steps) and src/engine/biquad.ts @ 366d5b30
// (Biquad, Web Audio's BiquadFilterNode); cells is MIT. Plain C++, no Arduino: the board and the
// desktop build it alike.
#pragma once

#include <cmath>
#include <cstddef>
#include <cstdint>

// The audio path's functions, placed in internal RAM on the board (-DVOX_HOT=... in platformio.ini):
// run from flash they share the cache with the panel's PSRAM traffic and stall on each flash write.
#ifndef VOX_HOT
#define VOX_HOT
#endif

namespace voxcell {
namespace cellsport {

constexpr int TABLE = 2048;                  // render.ts TABLE
constexpr int MOST_HARMONICS = TABLE / 2 - 1;  // render.ts MOST_HARMONICS
constexpr int LEVELS = 11;                   // ceil(log2(1023)) + 1: a table for each 2^l harmonics
constexpr int BLOCK = 32;                    // render.ts BLOCK: a filter's coefficients a block
constexpr float NOTE_PEAK = 0.35f;           // render.ts NOTE_PEAK
constexpr float VOICE_GAIN = 0.4f;           // render.ts VOICE_GAIN
constexpr float PI_F = 3.14159265358979f;

enum class Builtin : uint8_t { Sine, Triangle, Sawtooth, Square };

// A built-in wave's tables, `tables[l]` its harmonics up to 2^l, scaled so the fullest peaks at 1.
// 11 x 2048 floats = 88 KB: the caller hands the memory in (PSRAM on the board).
struct Wave {
  float* tables = nullptr;  // LEVELS * TABLE
  static constexpr size_t BYTES = sizeof(float) * LEVELS * TABLE;

  // render.ts builtinTerms, as Web Audio's oscillators define them (sine terms by harmonic).
  static double term(Builtin type, int k) {
    switch (type) {
      case Builtin::Sine: return k == 1 ? 1 : 0;
      case Builtin::Sawtooth: return (2 / (M_PI * k)) * (k % 2 ? 1 : -1);
      case Builtin::Square: return (2 / (M_PI * k)) * (1 - (k % 2 ? -1 : 1));
      case Builtin::Triangle: return (8 * std::sin(M_PI * k / 2)) / ((M_PI * k) * (M_PI * k));
    }
    return 0;
  }

  // render.ts waveOf: summed in double as cells does, from one table of sines, a level at a time,
  // each level the one before plus its new harmonics (the same sums in the same order), then scaled
  // by the fullest's peak. About 2 million double sums for a wave with every harmonic: a second or
  // so on the S3, so built once, off the audio core.
  void build(Builtin type, float* memory, double* scratch /* 2 x TABLE doubles */) {
    tables = memory;
    double* sines = scratch + TABLE;
    for (int i = 0; i < TABLE; ++i) sines[i] = std::sin(2 * M_PI * i / TABLE);
    const int top = type == Builtin::Sine ? 1 : MOST_HARMONICS;
    const int levels = type == Builtin::Sine ? 1 : LEVELS;
    for (int i = 0; i < TABLE; ++i) scratch[i] = 0;
    int done = 0;
    for (int l = 0; l < LEVELS; ++l) {
      const int most = l < levels ? (top < (1 << l) ? top : (1 << l)) : top;
      for (int k = done + 1; k <= most; ++k) {
        const double b = term(type, k);
        if (b == 0) continue;
        for (int i = 0; i < TABLE; ++i) scratch[i] += b * sines[(static_cast<long>(k) * i) % TABLE];
      }
      done = most;
      for (int i = 0; i < TABLE; ++i) tables[l * TABLE + i] = static_cast<float>(scratch[i]);
    }
    float peak = 0;
    for (int i = 0; i < TABLE; ++i) peak = std::fmax(peak, std::fabs(tables[(LEVELS - 1) * TABLE + i]));
    const float scale = peak > 0 ? 1 / peak : 0;
    for (int i = 0; i < LEVELS * TABLE; ++i) tables[i] *= scale;
  }

  // render.ts tableFor: the fullest table whose harmonics all stay under Nyquist; null above it.
  VOX_HOT const float* tableFor(float hz, float rate) const {
    const int allowed = static_cast<int>(std::floor(rate / 2 / std::fabs(hz)));
    if (allowed < 1) return nullptr;
    int l = 0;
    while (l + 1 < LEVELS && (2 << l) <= allowed) ++l;
    return tables + l * TABLE;
  }
};

// The breakpoints a moving parameter is laid as (render.ts Auto, its `set` and `exp` kinds: what
// `schedule` lays for a frequency).
struct Line {
  struct Point {
    double at;
    float value;
    bool ramp;  // an exponential ramp from the point before; else a step
  };
  static constexpr int MOST = 6;
  Point p[MOST];
  int n = 0;
  void clear() { n = 0; }
  void push(double at, float value, bool ramp) {
    if (n < MOST) p[n++] = {at, value, ramp};
  }
  float at(double t) const {
    if (!n) return 0;
    float cur = p[0].value;
    double t0 = p[0].at;
    for (int j = 0; j < n; ++j) {
      if (p[j].at <= t) {
        cur = p[j].value, t0 = p[j].at;
        continue;
      }
      if (p[j].ramp && j > 0 && p[j].at > t0) {
        const double x = std::fmin(1.0, std::fmax(0.0, (t - t0) / (p[j].at - t0)));
        if (cur > 0 && p[j].value > 0) return cur * std::pow(p[j].value / cur, static_cast<float>(x));
        return cur + (p[j].value - cur) * static_cast<float>(x);
      }
      break;
    }
    return cur;
  }
};

// A `ParamTrack` of kind `env` (series.ts): from, to its peak over the attack, to its sustain's share
// over the decay, held, back to from over the release.
struct EnvTrack {
  float from = 0, peak = 0, attack = 0, decay = 0, sustain = 0, release = 0;
};

// render.ts `schedule` for a frequency (lpf/hpf/bpf): exponential ramps, at least 1 Hz; the note
// held `held` seconds (its gate), as a key let go lays it.
inline void schedule(Line& line, const EnvTrack& e, double time, double held) {
  auto v = [](float x) { return std::fmax(1.0f, x); };
  const float hold = e.from + (e.peak - e.from) * e.sustain;
  const double h = time + std::fmax(held, e.attack + e.decay + 0.003);
  line.clear();
  line.push(time, v(e.from), false);
  line.push(time + std::fmax(0.001f, e.attack), v(e.peak), true);
  line.push(time + std::fmax(0.002f, e.attack + e.decay), v(hold), true);
  line.push(h, v(hold), false);
  line.push(h + std::fmax(0.005f, e.release), v(e.from), true);
}

// biquad.ts: Web Audio's low-pass, its Q read in dB; transposed direct form II, one channel.
struct LowPass {
  float b0 = 1, b1 = 0, b2 = 0, a1 = 0, a2 = 0, z1 = 0, z2 = 0;
  void set(float freq, float qDb, float rate) {
    const float f = std::fmin(std::fmax(freq, 1.0f), rate / 2 - 1);
    const float w0 = 2 * PI_F * f / rate, c = std::cos(w0);
    const float alpha = std::sin(w0) / (2 * std::pow(10.0f, qDb / 20));
    const float a0 = 1 + alpha;
    a1 = -2 * c / a0, a2 = (1 - alpha) / a0;
    b0 = (1 - c) / 2 / a0, b1 = (1 - c) / a0, b2 = b0;
  }
  VOX_HOT float run(float x) {
    const float y = b0 * x + z1;
    z1 = b1 * x - a1 * y + z2;
    z2 = b2 * x - a2 * y;
    return y;
  }
};

// One note, as render.ts's Note holds it: its amplitude envelope (envelopeAt), its phase. Its
// times are kept in float seconds from its start, so the per-frame path has no double in it (the
// S3 has a single-precision FPU only): a frame's time is its count from the note's first frame
// over the rate, plus where the note fell between two frames (`lead`).
struct Note {
  double at = 0;
  int64_t start = 0, last = INT64_MAX;  // its first frame, and the frame after its last
  float lead = 0, gate = 1e9f;          // seconds: its first frame from `at`, its gate from `at`
  float peak = 0, attack = 0.005f, decay = 0.1f, sustain = 1, release = 0.05f;
  float freq = 0;
  uint32_t phase = 0, step = 0;  // a 32-bit phase: the table index its top 11 bits
  bool on = false;
  // The falls of its decay and its release, carried from frame to frame: one exp where each starts,
  // then a multiply a frame (an exp a frame is about as dear as the rest of the note on the S3).
  float fall = -1, fallBy = 1, ring = -1, ringBy = 1, gateLevel = 0;

  float open(float w) const {
    if (w < 0) return 0;
    if (w < attack) return peak * w / attack;
    const float s = peak * sustain;
    return decay > 0 ? s + (peak - s) * std::exp(-(w - attack) / (decay / 3)) : s;
  }
  // w: seconds since `at`
  float envelopeAt(float w) const {
    if (w < gate) return open(w);
    return open(gate) * std::exp(-(w - gate) / (std::fmax(release, 0.005f) / 3));
  }
  // envelopeAt for the next frame of a run of frames `inv` seconds apart: the same curve, its falls
  // carried rather than taken again.
  VOX_HOT float next(float w, float inv) {
    if (w < gate) {
      if (w < 0) return 0;
      if (w < attack) return peak * w / attack;
      const float s = peak * sustain;
      if (!(decay > 0)) return s;
      if (fall < 0) fall = std::exp(-(w - attack) / (decay / 3)), fallBy = std::exp(-inv / (decay / 3));
      else fall *= fallBy;
      return s + (peak - s) * fall;
    }
    const float tau = std::fmax(release, 0.005f) / 3;
    if (ring < 0) gateLevel = open(gate), ring = std::exp(-(w - gate) / tau), ringBy = std::exp(-inv / tau);
    else ring *= ringBy;
    return gateLevel * ring;
  }
};

// A voice's chain: its notes summed, then its low-pass (render.ts: a voice's filters run on its
// chain, after its notes are summed, coefficients from the block's first frame). Mono here: a
// centred note's two sides are the same; `left` is its pan's share (cos of a quarter turn).
template <int MAX_NOTES>
struct Voice {
  const Wave* wave = nullptr;
  float rate = 48000;
  Note notes[MAX_NOTES];
  Line lpf;
  float lpq = 0;  // dB, a `points` track of one point
  LowPass filter;
  uint64_t frame = 0;  // the next frame rendered

  // A note pressed at `at` seconds: its frequency, its level (the mix's gain on it), its envelope;
  // its filter track laid as held until `release` is called. The oldest note goes for it if full.
  Note& press(double at, float freq, float level, float attack, float decay, float sustain, float release) {
    Note* n = &notes[0];
    for (auto& x : notes)
      if (!x.on) {
        n = &x;
        break;
      }
    *n = Note{};
    n->at = at, n->freq = freq, n->peak = NOTE_PEAK * level;
    n->attack = attack, n->decay = decay, n->sustain = sustain, n->release = release;
    n->step = static_cast<uint32_t>(std::llround(static_cast<double>(freq) / rate * 4294967296.0));
    n->start = static_cast<int64_t>(std::ceil(at * rate - 1e-6));  // render.ts NOTE_SLACK
    n->lead = static_cast<float>(n->start / static_cast<double>(rate) - at);
    n->on = true;
    return *n;
  }
  // A key let go at `at`: its gate closes, it rings out its release (render.ts: end = gate +
  // release x 4 + 50 ms), and the filter track is laid again with the length it was held.
  void letGo(Note& n, double at, const EnvTrack* track) {
    n.gate = static_cast<float>(at - n.at);
    n.last = static_cast<int64_t>(std::ceil((at + n.release * 4 + 0.05) * rate));
    if (track) schedule(lpf, *track, n.at, at - n.at);
  }

  // `frames` frames (a multiple of BLOCK, from a block's start) added into `out`, at VOICE_GAIN and
  // the centre's pan share.
  VOX_HOT void render(float* out, int frames) {
    static constexpr float CENTRE = 0.70710678f;  // cos(pi / 4)
    float dry[BLOCK];
    const float inv = 1 / rate;
    for (int b = 0; b < frames; b += BLOCK) {
      for (int i = 0; i < BLOCK; ++i) dry[i] = 0;
      for (auto& n : notes) {
        if (!n.on) continue;
        const float* table = wave->tableFor(n.freq, rate);
        for (int i = 0; i < BLOCK; ++i) {
          const int64_t f = static_cast<int64_t>(frame) + b + i;
          if (f < n.start || f >= n.last) continue;
          if (f == n.start) n.phase = 0;
          float s = 0;
          if (table) {
            const uint32_t k = n.phase >> 21;
            const float frac = static_cast<float>(n.phase & 0x1FFFFF) * (1.0f / 2097152.0f);
            const float s0 = table[k], s1 = table[(k + 1) & (TABLE - 1)];
            s = s0 + (s1 - s0) * frac;
          }
          n.phase += n.step;
          dry[i] += s * n.next(static_cast<float>(static_cast<int32_t>(f - n.start)) * inv + n.lead, inv) * CENTRE;
        }
        if (static_cast<int64_t>(frame) + b + BLOCK >= n.last) n.on = false;
      }
      filter.set(lpf.at(static_cast<double>(frame + b) / rate), lpq, rate);
      for (int i = 0; i < BLOCK; ++i) out[b + i] += filter.run(dry[i]) * VOICE_GAIN;
    }
    frame += frames;
  }
};

}  // namespace cellsport
}  // namespace voxcell
