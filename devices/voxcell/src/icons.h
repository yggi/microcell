#pragma once
#include <cmath>
#include <cstdint>

// vox-cell's icons, drawn with a panel's primitives (LovyanGFX's names: fillCircle, drawWideLine,
// fillTriangle, drawArc, fillRect), each centred on (x, y) within a circle of radius r: the corners'
// items say what they do with these instead of words. Header-only, a template on the panel.
namespace voxcell::icons {

static constexpr float DEG = 3.14159265f / 180.0f;

// a speaker and two waves
template <class G> void volume(G& g, int x, int y, int r, uint16_t c) {
  const int s = r / 3;
  g.fillRect(x - 2 * s, y - s / 2 - 1, s, s + 2, c);
  g.fillTriangle(x - s, y - s / 2 - 1, x - s, y + s / 2 + 1, x + s / 4 - s / 2, y, c);
  g.fillTriangle(x - s, y - s - 2, x - s, y + s + 2, x, y, c);
  g.drawArc(x, y, s + 4, s + 2, -45, 45, c);
  g.drawArc(x, y, 2 * s + 4, 2 * s + 2, -45, 45, c);
}

// a sun: a disc and eight rays
template <class G> void light(G& g, int x, int y, int r, uint16_t c) {
  g.fillCircle(x, y, r / 4, c);
  for (int k = 0; k < 8; ++k) {
    const float a = k * 45 * DEG;
    g.drawWideLine(x + static_cast<int>(r * 0.45f * std::cos(a)), y + static_cast<int>(r * 0.45f * std::sin(a)),
                   x + static_cast<int>(r * 0.7f * std::cos(a)), y + static_cast<int>(r * 0.7f * std::sin(a)), 1.5f, c);
  }
}

// the rate: two chevrons, fast forward
template <class G> void speed(G& g, int x, int y, int r, uint16_t c) {
  const int s = r / 3;
  for (int k = -1; k <= 1; k += 2) {
    const int cx = x + k * s / 2;
    g.drawWideLine(cx - s / 2, y - s, cx + s / 2, y, 2.0f, c);
    g.drawWideLine(cx + s / 2, y, cx - s / 2, y + s, 2.0f, c);
  }
}

// the hardware test: four squares, one hollow
template <class G> void test(G& g, int x, int y, int r, uint16_t c) {
  const int s = r / 3, gap = 3;
  g.fillRect(x - s - gap / 2, y - s - gap / 2, s, s, c);
  g.fillRect(x + gap / 2, y - s - gap / 2, s, s, c);
  g.fillRect(x - s - gap / 2, y + gap / 2, s, s, c);
  g.drawRect(x + gap / 2, y + gap / 2, s, s, c);
}

// a DIN socket: a ring, five pins on its upper arc, a key at its foot
template <class G> void midi(G& g, int x, int y, int r, uint16_t c) {
  const int s = r * 6 / 10;
  g.drawCircle(x, y, s, c);
  g.drawCircle(x, y, s - 1, c);
  for (int k = 0; k < 5; ++k) {
    const float a = (180 + 45 * k) * DEG;  // left, up-left, up, up-right, right
    g.fillCircle(x + static_cast<int>(s * 0.62f * std::cos(a)), y + static_cast<int>(s * 0.62f * std::sin(a)), 2, c);
  }
  g.fillRect(x - 2, y + s - 5, 5, 4, c);
}

// about: an i in a ring
template <class G> void about(G& g, int x, int y, int r, uint16_t c) {
  const int s = r * 6 / 10;
  g.drawCircle(x, y, s, c);
  g.drawCircle(x, y, s - 1, c);
  g.fillCircle(x, y - s / 2, 2, c);
  g.fillRect(x - 1, y - s / 5, 3, s * 3 / 4, c);
}

// The moods
template <class G> void garden(G& g, int x, int y, int r, uint16_t c, uint16_t heart) {  // a flower
  for (int k = 0; k < 5; ++k) {
    const float a = (k * 72 - 90) * DEG;
    g.fillCircle(x + static_cast<int>(r * 0.32f * std::cos(a)), y + static_cast<int>(r * 0.32f * std::sin(a)), r / 5, c);
  }
  g.fillCircle(x, y, r / 7, heart);
}
template <class G> void tide(G& g, int x, int y, int r, uint16_t c) {  // two waves
  for (int k = -1; k <= 1; k += 2) {
    const int cy = y + k * r / 5;
    for (int i = 0; i < 3; ++i) g.drawArc(x - r / 3 + i * r / 3, cy, r / 6 + 1, r / 6 - 1, i % 2 ? 0 : 180, i % 2 ? 180 : 360, c);
  }
}
template <class G> void moss(G& g, int x, int y, int r, uint16_t c) {  // a little maze
  static constexpr uint8_t MAZE[5] = {0b11101, 0b00101, 0b11111, 0b10000, 0b10111};
  const int s = r / 4, x0 = x - 5 * s / 2, y0 = y - 5 * s / 2;
  for (int row = 0; row < 5; ++row)
    for (int col = 0; col < 5; ++col)
      if (MAZE[row] >> (4 - col) & 1) g.fillRect(x0 + col * s + 1, y0 + row * s + 1, s - 2, s - 2, c);
}
template <class G> void rain(G& g, int x, int y, int r, uint16_t c) {  // three drops
  static constexpr int8_t AT[3][2] = {{-4, -2}, {0, 3}, {4, -3}};
  for (const auto& p : AT) {
    const int dx = x + p[0] * r / 12, dy = y + p[1] * r / 12;
    g.fillCircle(dx, dy, r / 8, c);
    g.fillTriangle(dx - r / 8, dy, dx + r / 8, dy, dx, dy - r / 3, c);
  }
}
template <class G> void coral(G& g, int x, int y, int r, uint16_t c) {  // a blob of discs
  static constexpr int8_t AT[5][3] = {{0, 0, 4}, {-4, -2, 3}, {4, -3, 3}, {-2, 4, 3}, {4, 3, 2}};
  for (const auto& p : AT) g.fillCircle(x + p[0] * r / 14, y + p[1] * r / 14, p[2] * r / 14, c);
}

// A scale on the pitch wheel: twelve places round a ring, the scale's own filled in their colours
// (`colours[k]` for semitone k over the tonic), the tonic larger
template <class G> void scale(G& g, int x, int y, int r, const uint8_t* steps, int count, const uint16_t* colours, uint16_t dim) {
  for (int k = 0; k < 12; ++k) {
    bool in = false;
    for (int i = 0; i < count; ++i) in |= steps[i] == k;
    const float a = (k * 30 - 90) * DEG;
    const int px = x + static_cast<int>(r * 0.6f * std::cos(a)), py = y + static_cast<int>(r * 0.6f * std::sin(a));
    if (in) g.fillCircle(px, py, k == 0 ? r / 6 : r / 8, colours[k]);
    else g.fillCircle(px, py, 2, dim);
  }
}

// The voice's macros

// bloom: a flower opening, five petals round a disc
template <class G> void bloom(G& g, int x, int y, int r, uint16_t c) {
  g.fillCircle(x, y, r / 8 + 1, c);
  for (int k = 0; k < 5; ++k) {
    const float a = (k * 72 - 90) * DEG;
    g.drawCircle(x + static_cast<int>(r * 0.36f * std::cos(a)), y + static_cast<int>(r * 0.36f * std::sin(a)), r / 5, c);
  }
}

// air: three strokes of wind, the middle one longest
template <class G> void air(G& g, int x, int y, int r, uint16_t c) {
  const int s = r / 3;
  for (int k = -1; k <= 1; ++k) {
    const int len = k ? s : s + s / 2, yy = y + k * s * 2 / 3;
    g.drawWideLine(x - len, yy, x + len - s / 2, yy, 1.5f, c);
    g.drawArc(x + len - s / 2, yy - s / 4, s / 4 + 1, s / 4, -90, 90, c);
  }
}

// glow: a four-pointed sparkle
template <class G> void glow(G& g, int x, int y, int r, uint16_t c) {
  const int l = r / 2, w = r / 9 + 1;
  g.fillTriangle(x - w, y, x + w, y, x, y - l, c), g.fillTriangle(x - w, y, x + w, y, x, y + l, c);
  g.fillTriangle(x, y - w, x, y + w, x - l, y, c), g.fillTriangle(x, y - w, x, y + w, x + l, y, c);
  g.fillCircle(x + l * 2 / 3, y - l * 2 / 3, w, c);
}

// weight: a heavy half-disc resting on a line
template <class G> void weight(G& g, int x, int y, int r, uint16_t c) {
  const int s = r / 3;
  g.fillArc(x, y + s, s + s / 2, 0, 180, 360, c);
  g.drawWideLine(x - 2 * s, y + s + 2, x + 2 * s, y + s + 2, 1.5f, c);
}

// grit: grains scattered, uneven
template <class G> void grit(G& g, int x, int y, int r, uint16_t c) {
  static constexpr int8_t P[7][3] = {{-5, -4, 2}, {2, -6, 1}, {6, -1, 2}, {-2, 1, 1}, {-6, 4, 1}, {3, 5, 2}, {0, -1, 1}};
  const float k = r / 16.0f;
  for (const auto& p : P) g.fillRect(x + static_cast<int>(p[0] * k), y + static_cast<int>(p[1] * k), p[2] * 2 + 1, p[2] * 2 + 1, c);
}

// life: a glider, five cells
template <class G> void life(G& g, int x, int y, int r, uint16_t c) {
  static constexpr int8_t P[5][2] = {{0, -1}, {1, 0}, {-1, 1}, {0, 1}, {1, 1}};
  const int s = r / 5 + 1;
  for (const auto& p : P) g.fillRect(x + p[0] * (s + 2) - s / 2, y + p[1] * (s + 2) - s / 2 - s / 2, s, s, c);
}

}  // namespace voxcell::icons
