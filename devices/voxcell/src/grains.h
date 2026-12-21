#pragma once
#include <cmath>
#include <cstddef>
#include <cstdint>

#include "bench.h"

// vox-cell's births and its breath, as sound (step 4 of the touch scheme): every cell the rule gives
// birth to rings a short grain (two sines, one phase-modulating the other: glass, a bell or a pluck),
// and each breath's first generation a soft low thump (a sine falling an octave into its pitch).
// Both run at the pad's rate (bench::VRATE) into its half-rate mix, so they share its upsampler and
// its reverb. Pure, float, no heap.
namespace voxcell::grains {

using bench::VRATE;

// sin(2 pi p) for p in [0, 1): a parabola, refined once (within 0.1 %)
inline float sin01(float p) {
  const float x = p - 0.5f;                                 // -0.5 to 0.5: sin(2 pi p) = -sin(2 pi x)
  const float s = -8.0f * x * (1.0f - 2.0f * std::fabs(x));  // -1 to 1, a parabola an arch
  return s * (0.775f + 0.225f * std::fabs(s));
}
// p's fraction, for p above -8
inline float frac(float p) {
  p += 8.0f;
  return p - static_cast<float>(static_cast<int>(p));
}

enum class Kind : uint8_t { Glass, Bell, Pluck };

// A grain's shape: the modulator's ratio to the carrier, its depth and how fast that falls, how fast
// the grain falls
struct Shape {
  float ratio, index, indexS, decayS;
};
static constexpr Shape SHAPES[3] = {
    {3.0f, 0.9f, 0.25f, 1.6f},   // glass: a harmonic shine, long
    {1.41f, 2.2f, 0.5f, 2.4f},   // bell: inharmonic, longer
    {1.0f, 3.0f, 0.06f, 0.45f},  // pluck: bright for an instant, short
};

class GrainVoice {
public:
  // Starts a grain: MIDI pitch, level 0 to 1, pan -1 to 1
  void start(float midiNote, float level, float pan, Kind kind) {
    const Shape& s = SHAPES[static_cast<int>(kind)];
    const float f = 440.0f * std::pow(2.0f, (midiNote - 69.0f) / 12.0f);
    dc = f / VRATE;
    dm = dc * s.ratio;
    c = 0, m = 0;
    index = s.index;
    indexFall = std::exp(-1.0f / (s.indexS * VRATE));
    fall = std::exp(-1.0f / (s.decayS * VRATE));
    amp = 0;
    peak = level;
    rise = level / (0.004f * VRATE);  // a 4 ms attack: no click
    const float a = (pan * 0.5f + 0.5f) * bench::PI_F * 0.5f;
    gl = std::cos(a), gr = std::sin(a);
    rising = true;
  }
  bool sounding() const { return rising || amp > 0.0005f; }
  float loudness() const { return rising ? peak : amp; }
  // Faded out over 30 ms (a pool made smaller)
  void choke() {
    rising = false;
    fall = std::exp(-1.0f / (0.03f * VRATE));
  }

  // Adds n frames at VRATE into interleaved stereo `out`
  VOX_HOT void render(float* __restrict out, size_t n) {
    if (!sounding()) return;
    float pc = c, pm = m, a = amp, ix = index;
    const float k = fall, ki = indexFall, up = rise, top = peak;
    bool r = rising;
    for (size_t i = 0; i < n; ++i) {
      const float v = sin01(frac(pc + ix * sin01(pm))) * a;
      pc += dc, pm += dm;
      if (pc >= 1.0f) pc -= 1.0f;
      if (pm >= 1.0f) pm -= 1.0f;
      ix *= ki;
      if (r) {
        a += up;
        if (a >= top) a = top, r = false;
      } else {
        a *= k;
      }
      out[2 * i] += v * gl;
      out[2 * i + 1] += v * gr;
    }
    c = pc, m = pm, amp = a, index = ix, rising = r;
  }

private:
  float c = 0, m = 0, dc = 0, dm = 0, index = 0, indexFall = 1, fall = 1, amp = 0, peak = 0, rise = 0;
  float gl = 0.7f, gr = 0.7f;
  bool rising = false;
};

// The breath's thump: a sine an octave above its pitch falling to it in about 30 ms, 4 ms in, a
// quarter of a second out, in the middle
class PulseVoice {
public:
  void start(float midiNote, float level) {
    f0 = 440.0f * std::pow(2.0f, (midiNote - 69.0f) / 12.0f) / VRATE;
    bend = 1.0f;
    bendFall = std::exp(-1.0f / (0.03f * VRATE));
    fall = std::exp(-1.0f / (0.25f * VRATE));
    peak = level, amp = 0, rise = level / (0.004f * VRATE), rising = true;
  }
  bool sounding() const { return rising || amp > 0.0005f; }

  VOX_HOT void render(float* __restrict out, size_t n) {
    if (!sounding()) return;
    float p = phase, a = amp, b = bend;
    for (size_t i = 0; i < n; ++i) {
      const float v = sin01(p) * a * 0.7071f;
      p += f0 * (1.0f + b);
      if (p >= 1.0f) p -= 1.0f;
      b *= bendFall;
      if (rising) {
        a += rise;
        if (a >= peak) a = peak, rising = false;
      } else {
        a *= fall;
      }
      out[2 * i] += v;
      out[2 * i + 1] += v;
    }
    phase = p, amp = a, bend = b;
  }

private:
  float phase = 0, f0 = 0, bend = 0, bendFall = 1, fall = 1, amp = 0, peak = 0, rise = 0;
  bool rising = false;
};

// A pool of grains, each started after its delay (the births of a generation are spread over it)
template <int N> class Grains {
public:
  // Rings `midiNote` after `delayFrames` frames at VRATE; with all N sounding, the quietest makes room
  void add(float midiNote, float level, float pan, Kind kind, uint32_t delayFrames) {
    int slot = -1;
    for (int i = 0; i < limit; ++i)
      if (!due[i].pending && !voice[i].sounding()) {
        slot = i;
        break;
      }
    if (slot < 0) {
      float least = 2;
      for (int i = 0; i < limit; ++i) {
        const float l = due[i].pending ? due[i].level : voice[i].loudness();
        if (l < least) least = l, slot = i;
      }
      if (level < least) return;  // quieter than all of them: dropped
    }
    due[slot] = {true, midiNote, level, pan, kind, delayFrames};
  }

  // Adds n frames at VRATE into interleaved stereo `out`
  VOX_HOT void render(float* __restrict out, size_t n) {
    for (int i = 0; i < N; ++i) {
      Due& d = due[i];
      if (d.pending) {
        if (d.wait >= n) {
          d.wait -= static_cast<uint32_t>(n);
        } else {
          // the grain begins this block, d.wait frames in
          voice[i].render(out, d.wait);  // the old one's tail, until it is cut
          voice[i].start(d.note, d.level, d.pan, d.kind);
          voice[i].render(out + 2 * d.wait, n - d.wait);
          d.pending = false;
          continue;
        }
      }
      voice[i].render(out, n);
    }
  }
  // At most `n` grains sounding (1 to N; a governor's: rt/governor.h): those past it fade out at once
  void setLimit(int n) {
    limit = n < 1 ? 1 : n > N ? N : n;
    for (int i = limit; i < N; ++i) due[i].pending = false, voice[i].choke();
  }
  int sizeLimit() const { return limit; }
  int sounding() const {
    int k = 0;
    for (int i = 0; i < N; ++i) k += voice[i].sounding() || due[i].pending ? 1 : 0;
    return k;
  }

  GrainVoice voice[N];
  PulseVoice pulse;

private:
  struct Due {
    bool pending;
    float note, level, pan;
    Kind kind;
    uint32_t wait;
  };
  Due due[N] = {};
  int limit = N;
};

}  // namespace voxcell::grains
