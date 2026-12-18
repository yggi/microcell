#pragma once
// The matrix's top layer: a word or number in a 3x5 font over the chroma field for a moment
// (the patch, the root, the scale, the octave), then a fade back, and a blinking corner while the
// battery is low. It draws into the field's frame (logical order, rows top-down, before gamma),
// so the light output treats it as the field's own. Pure.
#include <cstdint>
#include <cstring>

namespace soundpal {

// 3x5 glyphs: five rows of three bits, the top row in bits 14..12.
inline uint16_t glyph(char c) {
  static const uint16_t DIGITS[10] = {
    0x7B6F, 0x2C97, 0x73E7, 0x73CF, 0x5BC9, 0x79CF, 0x79EF, 0x7292, 0x7BEF, 0x7BCF,
  };
  static const uint16_t LETTERS[26] = {
    0x2BED, 0x6BAE, 0x3923, 0x6B6E, 0x79A7, 0x79A4, 0x396B, 0x5BED, 0x7497, 0x126A, 0x5BAD, 0x4927, 0x5FED,
    0x6B6D, 0x2B6A, 0x6BA4, 0x2B73, 0x6BAD, 0x388E, 0x7492, 0x5B6F, 0x5B6A, 0x5BFD, 0x5AAD, 0x5A92, 0x72A7,
  };
  if (c >= '0' && c <= '9') return DIGITS[c - '0'];
  if (c >= 'A' && c <= 'Z') return LETTERS[c - 'A'];
  if (c >= 'a' && c <= 'z') return LETTERS[c - 'a'];
  switch (c) {
    case '#': return 0x5F7D;
    case '-': return 0x01C0;
    case '+': return 0x05D0;
    default:  return 0;
  }
}

inline bool glyphPixel(char c, int x, int y) {
  if (x < 0 || x > 2 || y < 0 || y > 4) return false;
  return (glyph(c) >> ((4 - y) * 3 + (2 - x))) & 1;
}

class Overlay {
public:
  static constexpr uint8_t MAX_CHARS = 3;
  uint16_t fadeMs = 250;
  bool lowBattery = false;

  // Up to two characters fit an 8-wide matrix (3 + 1 + 3); a third is drawn if the matrix is wider.
  void show(const char* text, uint8_t r, uint8_t g, uint8_t b, uint32_t nowMs, uint16_t ms = 900) {
    std::strncpy(txt, text, MAX_CHARS);
    txt[MAX_CHARS] = 0;
    col[0] = r; col[1] = g; col[2] = b;
    from = nowMs;
    len = ms;
  }

  // A number: its sign as a character up to 9, as the colour beyond (red below zero), so -12..12
  // and 1..99 fit two characters.
  void showNumber(int n, bool sign, uint8_t r, uint8_t g, uint8_t b, uint32_t nowMs) {
    char s[4] = {0, 0, 0, 0};
    int a = n < 0 ? -n : n;
    if (a > 99) a = 99;
    if (sign && a < 10) { s[0] = n < 0 ? '-' : (n > 0 ? '+' : ' '); s[1] = static_cast<char>('0' + a); }
    else if (a < 10) s[0] = static_cast<char>('0' + a);
    else { s[0] = static_cast<char>('0' + a / 10); s[1] = static_cast<char>('0' + a % 10); }
    if (sign && n <= -10) { r = 255; g = 60; b = 40; }
    show(s[0] == ' ' ? "0" : s, r, g, b, nowMs);
  }

  // 0..1: how much of the overlay shows now.
  float alpha(uint32_t nowMs) const {
    if (!len) return 0.0f;
    const uint32_t t = nowMs - from;
    if (t >= len) return 0.0f;
    const uint32_t left = len - t;
    return left >= fadeMs ? 1.0f : static_cast<float>(left) / fadeMs;
  }
  bool active(uint32_t nowMs) const { return alpha(nowMs) > 0.0f; }

  // Over the frame: the field dims behind the text, so it reads on any scene.
  void compose(uint8_t* rgb, int w, int h, uint32_t nowMs) const {
    const float a = alpha(nowMs);
    if (a > 0.0f) {
      const int n = static_cast<int>(std::strlen(txt));
      const int width = n * 4 - 1;
      const int x0 = (w - width) / 2 < 0 ? 0 : (w - width) / 2;
      const int y0 = (h - 5) / 2 < 0 ? 0 : (h - 5) / 2;
      const float dim = 1.0f - 0.7f * a;
      for (int y = 0; y < h; ++y) {
        for (int x = 0; x < w; ++x) {
          uint8_t* p = rgb + (y * w + x) * 3;
          const int ci = (x - x0) / 4, gx = (x - x0) % 4;
          const bool on = x >= x0 && ci < n && gx < 3 && glyphPixel(txt[ci], gx, y - y0);
          for (int k = 0; k < 3; ++k) {
            const float bg = p[k] * dim;
            p[k] = static_cast<uint8_t>(on ? bg + (col[k] - bg) * a : bg);
          }
        }
      }
    }
    if (lowBattery && ((nowMs / 500) & 1)) {
      uint8_t* p = rgb + ((h - 1) * w + (w - 1)) * 3;
      p[0] = 255; p[1] = 0; p[2] = 0;
    }
  }

  const char* text() const { return txt; }

private:
  char txt[MAX_CHARS + 1] = {};
  uint8_t col[3] = {255, 255, 255};
  uint32_t from = 0;
  uint32_t len = 0;
};

}  // namespace soundpal
