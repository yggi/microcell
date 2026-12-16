#pragma once
// The colour wheel every microcell device draws with: a point in any scale is an angle on a ring
// (its place in the cycle) and a turn of a helix (which cycle), and the angle is its colour.
//   hue is direction: where a thing sits on its ring,
//   lightness is height: low dark, high bright (a note's octave, a control's level),
//   saturation is specificity: a note is fully saturated, a page is a wash, a plain choice is grey
//   with a tint of what it belongs to.
// Pitch is the first ring: twelve semitones a turn, a semitone 30 degrees, C at 0, as cells' pitchHue
// (yggi/cells src/theory/modes.ts) and ChromaField's note colours (microcell/chroma/field.h) place it.
// The ring itself is a painter's wheel rather than RGB's: its twelve anchors are the chromatic
// scale's colours as cells names them, C red, D orange, E yellow, F green, G blue, A violet, B pink
// (Sebastian, 2026-12-16), with the sharps between, so yellow and green are not crowded into a
// sixth of the circle as HSL crowds them. Colours are 0xRRGGBB. Pure.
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

// ---- the ring

// The ring's twelve anchors, every 30 degrees from 0: the chromatic scale's colours, C to B.
static constexpr uint32_t RING[12] = {
    0xFF3B30,  //   0 C   red
    0xFF6420,  //  30 C#  vermilion
    0xFF9418,  //  60 D   orange
    0xFFC21A,  //  90 D#  amber
    0xF2E422,  // 120 E   yellow
    0x46D84A,  // 150 F   green
    0x1CCDB8,  // 180 F#  teal
    0x2E8CFF,  // 210 G   blue
    0x5560FF,  // 240 G#  indigo
    0x9A55FF,  // 270 A   violet
    0xD84EE8,  // 300 A#  magenta
    0xFF5AAE,  // 330 B   pink
};
static constexpr const char* RING_NAMES[12] = {"red", "vermilion", "orange", "amber", "yellow", "green",
                                               "teal", "blue", "indigo", "violet", "magenta", "pink"};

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

// The ring's colour at `angle` degrees, between its two nearest anchors.
inline uint32_t ring(float angle) {
  angle = angleOf(angle, 360);
  const float at = angle / 30.0f;
  const int i = static_cast<int>(at) % 12;
  return mix(RING[i], RING[(i + 1) % 12], at - static_cast<float>(static_cast<int>(at)));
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
// A direction, a specificity, a height: the ring's colour at `angle`, washed to `sat`, shaded to `light`.
inline uint32_t tone(float angle, float sat, float light) { return shade(wash(ring(angle), sat), light); }

// ---- notes

// A note's height: an octave a step of `perOctave` from C4 at 0.5, low dark, high bright, kept
// readable at both ends.
inline float noteLight(int note, float perOctave = 0.07f) {
  const float l = 0.5f + static_cast<float>(octaveOf(note) - 4) * perOctave;
  return l < 0.24f ? 0.24f : l > 0.78f ? 0.78f : l;
}
// A note's colour: fully saturated, its pitch's angle, its octave's height.
inline uint32_t note(int note, float sat = 1.0f) { return tone(pitchAngle(note), sat, noteLight(note)); }

}  // namespace mc::color
