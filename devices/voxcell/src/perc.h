#pragma once
#include <cmath>
#include <cstddef>
#include <cstdint>

#include "bench.h"

// vox-cell's percussion. The finger drums: four corner sounds as vectors, a hit their blend (blend()). The
// field's own: an unseen sweep passes the field's 24 columns once a generation (instrument.h's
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
static constexpr int BODIES = 7;

// A body: its partials (a ratio to the note, a share, seconds to fall by 1/e), its noise (share and
// seconds), the octaves over the cell's note it sounds at, how far over its pitch it starts (0: none),
// falling into it within `dropS`, and how dark its noise is (0: a first difference, bright; 1: white)
struct Mode {
  float ratio, amp, decayS;
};
struct Shape {
  Mode mode[3];
  float noise, noiseS;
  int octave;
  float drop, dropS, dark;
  float malletS = 0.0015f;  // the attack: how long the mallet takes to reach full
};
// The finger drums' mallet: soft, a felt rather than a stick
inline constexpr float SOFT_MALLET_S = 0.006f;
inline constexpr Shape SHAPES[BODIES] = {
    {{{1.0f, 1.0f, 0.22f}, {0, 0, 0}, {0, 0, 0}}, 0.0f, 0.0f, -1, 0.6f, 0.03f, 0},             // thump: a sine, falling into its pitch
    {{{1.0f, 1.0f, 0.14f}, {2.76f, 0.5f, 0.07f}, {5.40f, 0.25f, 0.035f}}, 0.0f, 0.0f, 1, 0, 0, 0},   // wood: a bar's partials
    {{{1.0f, 1.0f, 0.7f}, {5.93f, 0.22f, 0.12f}, {0, 0, 0}}, 0.0f, 0.0f, 1, 0, 0, 0},                 // tine: a kalimba's
    {{{1.0f, 0.6f, 0.09f}, {2.76f, 0.4f, 0.05f}, {0, 0, 0}}, 0.15f, 0.012f, 2, 0, 0, 0},              // glass: a tick, a breath of noise
    {{{1.0f, 1.0f, 0.9f}, {2.0f, 0.5f, 0.6f}, {2.76f, 0.35f, 0.35f}}, 0.0f, 0.0f, 1, 0, 0, 0},        // bell
    {{{1.0f, 1.0f, 0.25f}, {2.3f, 0.3f, 0.08f}, {0, 0, 0}}, 0.0f, 0.0f, 0, 0, 0, 0},                  // felt: dark, soft
    {{{0, 0, 0}, {0, 0, 0}, {0, 0, 0}}, 0.6f, 0.06f, 0, 0, 0, 0},                                     // shaker: noise alone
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
// at which MIDI pitch, how loud and where; whether a finger struck it, and its General MIDI drum note (0:
// none, the pitch goes out)
// A finger drum's echoes (room.h): each after delayMs, at gain/255 of it, from pan (-127 left to 127 right)
struct Echo {
  uint16_t delayMs = 0;
  uint8_t gain = 0;
  int8_t pan = 0;
};
static constexpr int ECHOES = 8;
struct Strike {
  int16_t cell = -1;
  Body body = Body::Wood;
  float pitch = 60, level = 0, pan = 0;
  bool finger = false;  // a finger drum: `shape` sounds, not body's, its pitch absolute (octave 0)
  uint8_t gm = 0;
  Shape shape{};
  uint8_t echoes = 0;
  Echo echo[ECHOES] = {};
};
// An echo of a finger drum: quieter, from its side, darker (its upper partials and its noise half gone) and shorter
inline Strike echoOf(const Strike& s, const Echo& e) {
  Strike o = s;
  o.echoes = 0;
  o.level = s.level * static_cast<float>(e.gain) / 255.0f;
  o.pan = static_cast<float>(e.pan) / 127.0f;
  for (auto& m : o.shape.mode) {
    if (m.ratio > 1.5f) m.amp *= 0.5f;
    m.decayS *= 0.8f;
  }
  o.shape.noise *= 0.5f;
  o.shape.dark = o.shape.dark + 0.4f > 1.0f ? 1.0f : o.shape.dark + 0.4f;
  o.shape.drop *= 0.5f;
  return o;
}

// The finger drums' engine: four sounds as vectors, one at each corner of the field (kick bottom left,
// snare bottom right, a metal hat top left, the mood's body top right), a hit sounding their blend by where
// it lands; then shaped by how the part is played: `heavy` (slow and steady: lower, longer, a deeper drop,
// less noise) and `light` (fast and varied: shorter, brighter, thinner). A corner's pitch is absolute MIDI.
struct Vector {
  Shape shape;
  float pitch;
};
enum Corner : uint8_t { KICK, SNARE, HAT, PERC };  // bottom left, bottom right, top left, top right
// (gentle: a kick that barely drops, a snare's noise dark and under its tone, a hat of soft, dark air)
inline constexpr Shape KICK_SHAPE = {{{1.0f, 1.0f, 0.30f}, {0, 0, 0}, {0, 0, 0}}, 0.0f, 0.0f, 0, 0.7f, 0.05f, 0};
inline constexpr Shape SNARE_SHAPE = {{{1.0f, 0.8f, 0.09f}, {1.47f, 0.3f, 0.06f}, {0, 0, 0}}, 0.4f, 0.09f, 0, 0.2f, 0.02f, 0.6f};
inline constexpr Shape HAT_SHAPE = {{{1.0f, 0.12f, 0.025f}, {1.47f, 0.08f, 0.02f}, {2.2f, 0.05f, 0.015f}}, 0.28f, 0.04f, 0, 0, 0, 0.45f};
// The blend of four vectors by weights summing to 1, then shaped by heavy and light (0 to 1 each); its pitch out
inline Shape blend(const Vector (&v)[4], const float (&w)[4], float heavy, float light, float& pitch) {
  Shape out{};
  float tone = 0, pitchSum = 0, noiseW = 0, dropW = 0;
  for (int c = 0; c < 4; ++c) {
    const Shape& sh = v[c].shape;
    float amps = 0;
    for (int k = 0; k < 3; ++k) {
      const float a = w[c] * sh.mode[k].amp;
      out.mode[k].amp += a, out.mode[k].ratio += a * sh.mode[k].ratio, out.mode[k].decayS += a * sh.mode[k].decayS;
      amps += sh.mode[k].amp;
    }
    tone += w[c] * amps, pitchSum += w[c] * amps * v[c].pitch;
    const float n = w[c] * sh.noise;
    out.noise += n, out.noiseS += n * sh.noiseS, out.dark += n * sh.dark, noiseW += n;
    const float d = w[c] * sh.drop;
    out.drop += d, out.dropS += d * sh.dropS, dropW += d;
  }
  for (auto& m : out.mode)
    if (m.amp > 1e-4f) m.ratio /= m.amp, m.decayS /= m.amp;
    else m = Mode{0, 0, 0};
  if (noiseW > 0) out.noiseS /= noiseW, out.dark /= noiseW;
  if (dropW > 0) out.dropS /= dropW;
  pitch = tone > 0 ? pitchSum / tone : 60.0f;
  // how it is played
  pitch -= 5.0f * heavy;
  for (auto& m : out.mode) m.decayS *= (1.0f + 0.6f * heavy) * (1.0f - 0.5f * light), m.amp *= 1.0f - 0.5f * light;
  out.noise *= (1.0f - 0.5f * heavy) * (1.0f + 0.5f * light);
  out.noiseS *= (1.0f + 0.3f * heavy) * (1.0f - 0.4f * light);
  out.dark *= 1.0f - light;
  out.drop += 0.4f * heavy;
  if (out.dropS <= 0) out.dropS = 0.04f;
  return out;
}

// One struck body
class Hit {
public:
  void start(const Strike& s, uint32_t seed) {
    const Shape& sh = s.finger ? s.shape : SHAPES[static_cast<int>(s.body)];
    drop = sh.drop, dropFall = sh.dropS > 0 ? std::exp(-static_cast<float>(SUB) / (sh.dropS * VRATE)) : 0;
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
    noise = sh.noise, bright = 1.0f - sh.dark, noiseFall = sh.noiseS > 0 ? std::exp(-1.0f / (sh.noiseS * VRATE)) : 0;
    rng = seed | 1, prev = 0;
    mallet = 0;
    malletStep = 1.0f / ((sh.malletS > 0 ? sh.malletS : 0.0015f) * VRATE);
    const float p = (s.pan + 1.0f) * 0.25f * 3.14159265f;  // equal power
    gl = s.level * std::cos(p), gr = s.level * std::sin(p);
    fall = drop > 0 ? 1.0f : 0.0f;  // a thump starts 1.6 times higher, falling within 30 ms; a kick 2.5 times
    active = true;
  }
  bool active = false;
  float loudness() const { return std::fabs(re[0]) + std::fabs(im[0]) + noise; }

  // Adds m frames into interleaved stereo at VRATE
  void render(float* __restrict half, size_t m) {
    for (size_t i0 = 0; i0 < m; i0 += SUB) {
      const size_t i1 = i0 + SUB < m ? i0 + SUB : m;
      if (fall > 1e-4f) {
        fall *= dropFall;
        if (modes) turn(0, hz * (1.0f + drop * fall));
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
          y += noise * (w - bright * prev);  // a first difference: bright, no rumble (white as it darkens)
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
  static constexpr int SUB = 16;  // frames between a dropping pitch's retunings
  static constexpr float SILENT = 2e-3f;
  int modes = 0;
  float re[3] = {}, im[3] = {}, c[3] = {}, s[3] = {}, decay[3] = {};
  float malletStep = 1;
  float hz = 0, fall = 0, drop = 0, dropFall = 0, bright = 1, noise = 0, noiseFall = 0, prev = 0, mallet = 1, gl = 0, gr = 0;
  uint32_t rng = 1;
};

// N struck bodies at once; a new strike takes a silent one's place, or the quietest's
template <int N> class Perc {
public:
  // A strike `frames` from now (at VRATE): held until then (PENDING at most; a full queue drops the quietest)
  void later(const Strike& s, uint32_t frames) {
    if (!frames) return add(s);
    int at = -1;
    for (int i = 0; i < PENDING; ++i)
      if (!due[i].frames) {
        at = i;
        break;
      }
    if (at < 0) {
      at = 0;
      for (int i = 1; i < PENDING; ++i)
        if (due[i].strike.level < due[at].strike.level) at = i;
      if (due[at].strike.level >= s.level) return;
    }
    due[at] = {s, frames};
  }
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
    for (auto& d : due)
      if (d.frames) {
        if (d.frames <= m) d.frames = 0, add(d.strike);
        else d.frames -= static_cast<uint32_t>(m);
      }
    for (auto& h : hit)
      if (h.active) h.render(half, m);
  }
  int waiting() const {
    int k = 0;
    for (const auto& d : due) k += d.frames != 0;
    return k;
  }
  int sounding() const {
    int k = 0;
    for (const auto& h : hit) k += h.active;
    return k;
  }

private:
  static constexpr int PENDING = 16;
  struct Due {
    Strike strike;
    uint32_t frames = 0;  // 0: free
  };
  Due due[PENDING];
  Hit hit[N];
  uint32_t seed = 0;
};

}  // namespace voxcell::perc
