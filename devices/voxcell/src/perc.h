#pragma once
#include <cmath>
#include <cstddef>
#include <cstdint>

#include "bench.h"

// vox-cell's percussion: a scan line sweeps the field's 24 columns once a generation (instrument.h's
// scan); a birth under it strikes a body (wood, a tine, glass, a bell, felt or a shaker, by the mood's
// kit and the cell's band), and the lowest band thumps four times a sweep while it lives. A struck body
// is modal: two or three of its partials, each a decaying sine (a rotation a sample), behind a 1.5 ms
// mallet; glass and the shaker add a breath of noise, the thump falls into its pitch. The body names
// are cells' resonators' (body=bar, tine, bell, ...), so a hit can become a cells resonator once
// microcell's interpreter plays them (profile 4). At the pads' rate (bench::VRATE), into their bus.
// Pure, float, no heap.
namespace voxcell::perc {

using bench::VRATE;

enum class Body : uint8_t { Thump, Wood, Tine, Glass, Bell, Felt, Shaker };

// A body: its partials (a ratio to the note, a share, seconds to fall by 1/e), its noise (share and
// seconds) and the octaves over the cell's note it sounds at
struct Mode {
  float ratio, amp, decayS;
};
struct Shape {
  Mode mode[3];
  float noise, noiseS;
  int octave;
};
inline constexpr Shape SHAPES[7] = {
    {{{1.0f, 1.0f, 0.22f}, {0, 0, 0}, {0, 0, 0}}, 0.0f, 0.0f, -1},                          // thump: a sine, falling into its pitch
    {{{1.0f, 1.0f, 0.14f}, {2.76f, 0.5f, 0.07f}, {5.40f, 0.25f, 0.035f}}, 0.0f, 0.0f, 1},   // wood: a bar's partials
    {{{1.0f, 1.0f, 0.7f}, {5.93f, 0.22f, 0.12f}, {0, 0, 0}}, 0.0f, 0.0f, 1},                 // tine: a kalimba's
    {{{1.0f, 0.6f, 0.09f}, {2.76f, 0.4f, 0.05f}, {0, 0, 0}}, 0.15f, 0.012f, 2},              // glass: a tick, a breath of noise
    {{{1.0f, 1.0f, 0.9f}, {2.0f, 0.5f, 0.6f}, {2.76f, 0.35f, 0.35f}}, 0.0f, 0.0f, 1},        // bell
    {{{1.0f, 1.0f, 0.25f}, {2.3f, 0.3f, 0.08f}, {0, 0, 0}}, 0.0f, 0.0f, 0},                  // felt: dark, soft
    {{{0, 0, 0}, {0, 0, 0}, {0, 0, 0}}, 0.6f, 0.06f, 0},                                     // shaker: noise alone
};

// A mood's kit: what a birth strikes in the middle bands and in the top one, the thump's share (0:
// none), the kit's level (0: no percussion)
struct Kit {
  Body mid, top;
  float thump, level;
};
inline constexpr Kit KITS[5] = {
    {Body::Wood, Body::Glass, 0.8f, 0.5f},    // garden
    {Body::Tine, Body::Shaker, 0.9f, 0.45f},  // tide
    {Body::Felt, Body::Wood, 0.7f, 0.4f},     // moss
    {Body::Glass, Body::Glass, 0.0f, 0.4f},   // rain: no floor, as it has no pad
    {Body::Bell, Body::Glass, 0.6f, 0.35f},   // coral
};

// A strike, as the instrument gives it: the cell under the line (-1: none, a thump with no cell), what,
// at which MIDI pitch, how loud and where
struct Strike {
  int16_t cell = -1;
  Body body = Body::Wood;
  float pitch = 60, level = 0, pan = 0;
};

// One struck body
class Hit {
public:
  void start(const Strike& s, uint32_t seed) {
    const Shape& sh = SHAPES[static_cast<int>(s.body)];
    thump = s.body == Body::Thump;
    hz = 440.0f * std::pow(2.0f, (s.pitch - 69.0f) / 12.0f);
    modes = 0;
    for (int k = 0; k < 3; ++k) {  // the partials it has, under the band's top, first
      const Mode& m = sh.mode[k];
      const float f = hz * m.ratio;
      if (!(m.amp > 0 && f < VRATE * 0.45f)) continue;
      re[modes] = m.amp, im[modes] = 0;
      decay[modes] = std::exp(-1.0f / (m.decayS * VRATE));
      turn(modes, f);
      ++modes;
    }
    noise = sh.noise, noiseFall = sh.noiseS > 0 ? std::exp(-1.0f / (sh.noiseS * VRATE)) : 0;
    rng = seed | 1, prev = 0;
    mallet = 0;
    const float p = (s.pan + 1.0f) * 0.25f * 3.14159265f;  // equal power
    gl = s.level * std::cos(p), gr = s.level * std::sin(p);
    fall = thump ? 1.0f : 0.0f;  // the thump starts 1.6 times higher, falling within 30 ms
    active = true;
  }
  bool active = false;
  float loudness() const { return std::fabs(re[0]) + std::fabs(im[0]) + noise; }

  // Adds m frames into interleaved stereo at VRATE
  void render(float* __restrict half, size_t m) {
    static constexpr int SUB = 16;  // the thump retuned this often
    const float malletStep = 1.0f / (0.0015f * VRATE);
    for (size_t i0 = 0; i0 < m; i0 += SUB) {
      const size_t i1 = i0 + SUB < m ? i0 + SUB : m;
      if (thump) {
        fall *= std::exp(-static_cast<float>(i1 - i0) / (0.03f * VRATE));
        if (modes) turn(0, hz * (1.0f + 0.6f * fall));
      }
      for (size_t i = i0; i < i1; ++i) {
        float y = 0;
        for (int k = 0; k < modes; ++k) {
          const float r = re[k] * c[k] - im[k] * s[k], q = re[k] * s[k] + im[k] * c[k];
          re[k] = r, im[k] = q;
          y += q;
        }
        if (noise > 1e-4f) {
          rng = rng * 1664525u + 1013904223u;
          const float w = static_cast<float>(static_cast<int32_t>(rng)) * (1.0f / 2147483648.0f);
          y += noise * (w - prev);  // a first difference: bright, no rumble
          prev = w;
          noise *= noiseFall;
        }
        if (mallet < 1.0f) y *= mallet, mallet += malletStep;
        half[2 * i] += gl * y, half[2 * i + 1] += gr * y;
      }
    }
    float left = noise;
    for (int k = 0; k < modes; ++k) left += std::fabs(re[k]) + std::fabs(im[k]);
    if (left < SILENT) active = false;  // -54 dB under a full strike: lost in the mix
  }

private:
  void turn(int k, float f) {
    const float w = 6.2831853f * f / VRATE;
    c[k] = decay[k] * std::cos(w), s[k] = decay[k] * std::sin(w);
  }
  static constexpr float SILENT = 2e-3f;
  int modes = 0;
  bool thump = false;
  float re[3] = {}, im[3] = {}, c[3] = {}, s[3] = {}, decay[3] = {};
  float hz = 0, fall = 0, noise = 0, noiseFall = 0, prev = 0, mallet = 1, gl = 0, gr = 0;
  uint32_t rng = 1;
};

// N struck bodies at once; a new strike takes a silent one's place, or the quietest's
template <int N> class Perc {
public:
  void add(const Strike& s) {
    int best = 0;
    float quiet = 1e9f;
    for (int i = 0; i < N; ++i) {
      if (!hit[i].active) {
        best = i;
        break;
      }
      const float l = hit[i].loudness();
      if (l < quiet) quiet = l, best = i;
    }
    hit[best].start(s, ++seed * 2654435761u);
  }
  void render(float* __restrict half, size_t m) {
    for (auto& h : hit)
      if (h.active) h.render(half, m);
  }
  int sounding() const {
    int k = 0;
    for (const auto& h : hit) k += h.active;
    return k;
  }

private:
  Hit hit[N];
  uint32_t seed = 0;
};

}  // namespace voxcell::perc
