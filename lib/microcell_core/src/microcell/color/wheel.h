#pragma once
// The colour wheel every microcell device draws with: a point in any scale is an angle on a ring
// (its place in the cycle) and a turn of a helix (which cycle), and the angle is its colour.
//   hue is direction: where a thing sits on its ring,
//   lightness is height: low dark, high bright (a note's octave, a control's level),
//   saturation is specificity: a note is as vivid as the screen shows, a page is a wash, a plain
//   choice is grey with a tint of what it belongs to.
// The ring is the family's pitch-colour contract, version 2 (yggi/music-commons contracts/
// pitch-colour, #96 @ 5d910a9): a colour is a point in OKLCH (Ottosson's OKLab in lightness, chroma
// and hue), the angle its hue, so an even step round the ring is an even step to the eye and how
// light a colour is says its height alone. Pitch is the first ring: a semitone 30 degrees, C at 0;
// a note's octave its lightness, 0.72 from C4 to B4 and 0.075 an octave; its chroma the most vivid
// sRGB shows there. At the fourth octave: C rose-red, C# red, D orange, D# amber, E yellow-green,
// F green, F# teal, G light blue, G# azure, A blue-violet, A# violet, B magenta (Sebastian,
// 2026-12-18, replacing the painter's twelve anchors of 2026-12-16). Colours are 0xRRGGBB. Pure.
#include <cmath>
#include <cstdint>

namespace mc::color {

// ---- points on a ring or a helix

// The angle (0 to 360) of position `pos` on a ring of `cycle` steps (12 semitones, 7 degrees of a
// scale, 16 steps of a bar, 11 pages): its place in the cycle, the cycle's start at 0.
inline float angleOf(float pos, float cycle) {
  if (!(cycle > 0)) return 0;
  float a = std::fmod(pos / cycle, 1.0f) * 360.0f;
  if (a < 0) a += 360.0f;
  return a;
}
// The turn of the helix it is on (which octave, which bar): 0 for the first cycle, -1 below.
inline int turnOf(float pos, float cycle) { return cycle > 0 ? static_cast<int>(std::floor(pos / cycle)) : 0; }

// A pitch's angle: a semitone 30 degrees, C at 0 (cells' pitchHue).
inline float pitchAngle(int note) { return static_cast<float>(((note % 12) + 12) % 12) * 30.0f; }
// A MIDI note's octave as scientific pitch names it (60 is C4: 4).
inline int octaveOf(int note) { return turnOf(static_cast<float>(note), 12) - 1; }

// ---- channels

inline constexpr uint8_t red(uint32_t c) { return static_cast<uint8_t>(c >> 16); }
inline constexpr uint8_t green(uint32_t c) { return static_cast<uint8_t>(c >> 8); }
inline constexpr uint8_t blue(uint32_t c) { return static_cast<uint8_t>(c); }
inline constexpr uint32_t rgb(int r, int g, int b) {
  return static_cast<uint32_t>(r < 0 ? 0 : r > 255 ? 255 : r) << 16 | static_cast<uint32_t>(g < 0 ? 0 : g > 255 ? 255 : g) << 8 |
         static_cast<uint32_t>(b < 0 ? 0 : b > 255 ? 255 : b);
}
// `a` towards `b` by `k` (0 a, 1 b).
inline uint32_t mix(uint32_t a, uint32_t b, float k) {
  k = k < 0 ? 0 : k > 1 ? 1 : k;
  auto ch = [&](uint8_t x, uint8_t y) { return static_cast<int>(std::lround(x + (y - x) * k)); };
  return rgb(ch(red(a), red(b)), ch(green(a), green(b)), ch(blue(a), blue(b)));
}
// How light a colour looks, 0 to 255 (Rec. 601's weights).
inline constexpr int luma(uint32_t c) { return (red(c) * 299 + green(c) * 587 + blue(c) * 114) / 1000; }

// ---- the ring: OKLCH

// OKLCH (lightness 0 to 1, chroma, hue in degrees) to linear sRGB, unclamped: OKLab to LMS', cubed,
// LMS to RGB, by Ottosson's matrices as the contract gives them.
inline void oklchLinear(float L, float C, float hue, float out[3]) {
  const float r = hue * 0.017453292519943295f, a = C * std::cos(r), b = C * std::sin(r);
  float l = L + 0.3963377774f * a + 0.2158037573f * b, m = L - 0.1055613458f * a - 0.0638541728f * b,
        s = L - 0.0894841775f * a - 1.291485548f * b;
  l = l * l * l, m = m * m * m, s = s * s * s;
  out[0] = 4.0767416621f * l - 3.3077115913f * m + 0.2309699292f * s;
  out[1] = -1.2684380046f * l + 2.6097574011f * m - 0.3413193965f * s;
  out[2] = -0.0041960863f * l - 0.7034186147f * m + 1.707614701f * s;
}
// The most vivid chroma sRGB shows at lightness `L` and `hue`: every linear channel in [0, 1].
inline float maxChroma(float L, float hue) {
  float lo = 0, hi = 0.5f, c[3];
  for (int i = 0; i < 22; ++i) {  // to about 1e-7
    const float mid = (lo + hi) / 2;
    oklchLinear(L, mid, hue, c);
    if (c[0] >= 0 && c[0] <= 1 && c[1] >= 0 && c[1] <= 1 && c[2] >= 0 && c[2] <= 1) lo = mid;
    else hi = mid;
  }
  return lo;
}
inline uint8_t encode(float x) {
  x = x < 0 ? 0 : x > 1 ? 1 : x;
  return static_cast<uint8_t>(std::lround(255 * (x <= 0.0031308f ? 12.92f * x : 1.055f * std::pow(x, 1 / 2.4f) - 0.055f)));
}
// OKLCH as 0xRRGGBB, each linear channel clamped to [0, 1].
inline uint32_t oklch(float L, float C, float hue) {
  float c[3];
  oklchLinear(L, C, hue, c);
  return static_cast<uint32_t>(encode(c[0])) << 16 | static_cast<uint32_t>(encode(c[1])) << 8 | encode(c[2]);
}

// The ring's own lightness: the fourth octave's, where a thing coloured by its angle alone sits.
static constexpr float RING_LIGHT = 0.72f;
// The ring's colour at `angle` degrees: as vivid as the screen shows at the ring's lightness.
inline uint32_t ring(float angle) {
  angle = angleOf(angle, 360);
  return oklch(RING_LIGHT, maxChroma(RING_LIGHT, angle), angle);
}

// A grey of lightness `light` (0 black, 1 white).
inline uint32_t grey(float light) {
  const int v = static_cast<int>(std::lround((light < 0 ? 0 : light > 1 ? 1 : light) * 255));
  return rgb(v, v, v);
}
// A colour less specific: towards the grey it looks as light as, by 1 - `sat` (1 itself, 0 that grey).
inline uint32_t wash(uint32_t c, float sat) {
  const int l = luma(c);
  return mix(rgb(l, l, l), c, sat);
}
// A colour at a height: 0.5 itself, lower towards black, higher towards white.
inline uint32_t shade(uint32_t c, float light) {
  return light < 0.5f ? mix(0x000000, c, light * 2) : mix(c, 0xFFFFFF, (light - 0.5f) * 2);
}
// A direction, a specificity, a height: OKLCH at `angle`, lightness `light` (0 black, 1 white), and
// `sat` of the most vivid chroma the screen shows there (1 as vivid as it goes, 0 grey).
inline uint32_t tone(float angle, float sat, float light) {
  angle = angleOf(angle, 360);
  light = light < 0 ? 0 : light > 1 ? 1 : light;
  sat = sat < 0 ? 0 : sat > 1 ? 1 : sat;
  return oklch(light, sat * maxChroma(light, angle), angle);
}

// ---- notes

// A note's height: OKLCH lightness 0.72 from C4 to B4, 0.075 an octave, kept within 0.30 and 0.92.
inline float noteLight(int note, float perOctave = 0.075f) {
  const float l = RING_LIGHT + static_cast<float>(octaveOf(note) - 4) * perOctave;
  return l < 0.30f ? 0.30f : l > 0.92f ? 0.92f : l;
}
// A note's colour: its pitch's angle, its octave's height, as vivid as the screen shows there (`sat` 1).
inline uint32_t note(int note, float sat = 1.0f) { return tone(pitchAngle(note), sat, noteLight(note)); }

}  // namespace mc::color
