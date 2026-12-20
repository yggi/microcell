#pragma once
#include <cmath>
#include <cstdint>

// Round touch elements, drawn into a tile (or any sprite) by a compositor's painter: a halo, a bevelled button, a
// knob with a segmented track and a lit arc, a pill. Each draws only what falls in the sprite it is given, at x, y
// relative to it, so a tile composes its part of an element and the next tile the rest. Colours are 16-bit 565;
// a halo and a bevel blend toward the colour under them, which the caller names. Lifted from vox-cell's rings
// (devices/voxcell/src/play.h), where they began. Pure: `G` is any sprite with LovyanGFX's fillSmoothCircle,
// fillArc and fillRect.
namespace mc::screen {

// a + (b - a) * k in 565, per channel
inline uint16_t blend565(uint16_t a, uint16_t b, float k) {
  k = k < 0 ? 0 : k > 1 ? 1 : k;
  const auto ch = [&](int shift, int mask) {
    const int x = a >> shift & mask, y = b >> shift & mask;
    return static_cast<uint16_t>(static_cast<int>(x + (y - x) * k + 0.5f) & mask) << shift;
  };
  return static_cast<uint16_t>(ch(11, 31) | ch(5, 63) | ch(0, 31));
}

// A soft light round a circle r: `width` pixels of rings, `colour` at the circle falling to `under` outside
// (as annuli two pixels deep, outermost first: circles a pixel apart leave holes between them)
template <class G> void halo(G& g, int x, int y, int r, int width, uint16_t colour, uint16_t under, float strength = 1) {
  for (int i = width; i > 0; i -= 2) {
    const float k = 1.0f - static_cast<float>(i) / (width + 1);
    g.fillArc(x, y, r + i, r + i - 2, 0.0f, 360.0f, blend565(under, colour, strength * k * k));
  }
}

// A button: a disc with light from above-left (a lighter crescent on its upper rim), `lift` how much
struct Bevel {
  uint16_t body, light;
  float lift = 0.35f;
};
template <class G> void button(G& g, int x, int y, int r, const Bevel& b) {
  if (r < 3) return g.fillSmoothCircle(x, y, r, b.body);
  const int o = r / 9 + 1;
  g.fillSmoothCircle(x, y, r, blend565(b.body, b.light, b.lift));
  g.fillSmoothCircle(x + o / 2, y + o, r - o, b.body);
}

// A knob: a bevelled body, its range a track of `segments` with gaps, its value lit from `from` (degrees, 0 to the
// right, clockwise) `sweep` round, the light rising from `low` to `high` along it, a pointer at the value and, when
// `setting` >= 0, a tick outside where it was set. value and setting 0 to 1.
struct KnobLook {
  uint16_t body, light, track, low, high, pointer = 0xFFFF, tick = 0xC618;
  int from = 120, sweep = 300, segments = 12, thick = 5;
};
template <class G> void knob(G& g, int x, int y, int r, float value, float setting, const KnobLook& k) {
  value = value < 0 ? 0 : value > 1 ? 1 : value;
  const int inner = r - k.thick - 3;
  if (inner > 3) button(g, x, y, inner, {k.body, k.light});
  const float seg = static_cast<float>(k.sweep) / k.segments, gap = k.segments > 1 ? 3.0f : 0;
  const float lit = value * k.sweep;
  for (int s = 0; s < k.segments; ++s) {
    const float a0 = s * seg + gap * 0.5f, a1 = (s + 1) * seg - gap * 0.5f;
    if (a1 <= lit) {  // whole, in its place on the rise
      g.fillArc(x, y, r, r - k.thick, k.from + a0, k.from + a1, blend565(k.low, k.high, (s + 0.5f) / k.segments));
    } else if (a0 < lit) {  // the one the value is in: lit to it, the rest track
      g.fillArc(x, y, r, r - k.thick, k.from + a0, k.from + lit, blend565(k.low, k.high, (s + 0.5f) / k.segments));
      g.fillArc(x, y, r, r - k.thick, k.from + lit, k.from + a1, k.track);
    } else {
      g.fillArc(x, y, r, r - k.thick, k.from + a0, k.from + a1, k.track);
    }
  }
  const auto at = [&](float turn, float out, int size, uint16_t col) {
    const float a = (k.from + turn * k.sweep) * 0.017453293f;
    g.fillSmoothCircle(x + static_cast<int>(std::lround(out * std::cos(a))), y + static_cast<int>(std::lround(out * std::sin(a))), size, col);
  };
  if (setting >= 0) at(setting > 1 ? 1 : setting, static_cast<float>(r + 6), 2, k.tick);
  at(value, r - k.thick * 0.5f, k.thick / 2 + 2, k.pointer);
}

// A pill w wide (ends included), h high, centred on x, y
template <class G> void pill(G& g, int x, int y, int w, int h, uint16_t colour) {
  const int r = h / 2, half = w / 2 - r;
  if (half > 0) g.fillRect(x - half, y - r, 2 * half + 1, h, colour);
  g.fillSmoothCircle(x - (half > 0 ? half : 0), y, r, colour);
  g.fillSmoothCircle(x + (half > 0 ? half : 0), y, r, colour);
}

}  // namespace mc::screen
