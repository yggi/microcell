#pragma once
#include <cmath>
#include <cstdint>

// ============================================================================
// The light output: a W x H frame of RGB in logical order (rows top-down, left to right) to the
// LEDs as wired. What belongs to the whole output, whatever layers draw into the frame:
//
//   mapping      serpentine or not, the corner the chain starts at, rows or columns first
//   colour order the chip's byte order (RGB, GRB, BRG, GBR, BGR, RBG)
//   gamma        a base, plus the pushes layers send each frame (ChromaField's rhythm layer
//                pushes its gamma pump times the beat), clamped to 0.85..2.7
//   brightness   a scale, and a current cap that dims a frame that would draw more than allowed
//
// Pure: it writes bytes; the driver (out/ws2812.h, or FastLED on ChromaField) sends them.
// ============================================================================

namespace mc::out {

static constexpr const char* COLOR_ORDERS[6] = {"RGB", "GRB", "BRG", "GBR", "BGR", "RBG"};

// Orientation test: corner blocks TL red, TR green, BL blue, BR yellow (on a strip: start red,
// end green), a white tick line along the first row, cyan along the first column.
inline void testPattern(uint8_t* rgb, int w, int h) {
  const int cx = w >= 12 ? 3 : (w >= 4 ? w / 4 : 1);
  const int cy = h >= 12 ? 3 : (h >= 4 ? h / 4 : 1);
  for (int y = 0; y < h; y++) {
    for (int x = 0; x < w; x++) {
      uint8_t r = 0, g = 0, b = 0;
      if (x < cx && y < cy)                    { r = 255; }
      else if (x >= w - cx && y < cy)          { g = 255; }
      else if (x < cx && y >= h - cy)          { b = 255; }
      else if (x >= w - cx && y >= h - cy)     { r = 255; g = 220; }
      else if (h > 4 && y == 1 && x > cx && x < w - cx - 1) { r = 180; g = 180; b = 180; }
      else if (w > 4 && x == 1 && y > cy && y < h - cy - 1) { g = 160; b = 200; }
      else if (((x + y) & 3) == 0)             { r = 12; g = 12; b = 18; }
      int p3 = (y * w + x) * 3;
      rgb[p3] = r; rgb[p3 + 1] = g; rgb[p3 + 2] = b;
    }
  }
}

// A progress bar over the whole frame in logical order (a strip fills from its start).
inline void progress(uint8_t* rgb, int n, uint8_t pct) {
  int lit = (int)((uint32_t)n * pct / 100u);
  for (int idx = 0; idx < n; idx++) {
    uint8_t r = 0, g = 0, b = 0;
    if (idx < lit) { g = 150; b = 255; }
    else if ((idx & 3) == 0) { r = 6; g = 6; b = 10; }
    int p3 = idx * 3;
    rgb[p3] = r; rgb[p3 + 1] = g; rgb[p3 + 2] = b;
  }
}

template <int MaxLeds>
class Light {
public:
  uint8_t colorOrder = 0;    // index into COLOR_ORDERS
  float gamma = 1.5f;        // the base; layers push on top of it
  uint8_t brightness = 255;  // 255: unscaled (ChromaField leaves brightness to FastLED)
  uint16_t maxMilliamps = 0; // 0: no cap
  float mAPerChannel = 20.0f / 255.0f;  // a WS2812 channel at full: about 20 mA
  float mAIdle = 1.0f;                  // a dark WS2812: about 1 mA

  bool setGeometry(int w, int h) {
    if (w < 1 || h < 1 || w * h > MaxLeds) return false;
    W = w; H = h; N = w * h;
    buildMap();
    return true;
  }
  int width() const { return W; }
  int height() const { return H; }
  int size() const { return N; }

  // origin: 0 top left, 1 bottom left, 2 top right, 3 bottom right. vertical: the chain runs in
  // columns. serpentine: every other row (column) runs back.
  void setMapping(bool serpentine, uint8_t origin, bool vertical) {
    serp = serpentine; orig = origin; vert = vertical;
    buildMap();
  }
  uint16_t ledOf(int idx) const { return xyToLed[idx]; }

  // The gamma for this frame, and its table (rebuilt only when it moved by 0.015 or more).
  float effectiveGamma(float push) const { return clampf(gamma + push, 0.85f, 2.7f); }
  void ensureGamma(float g) {
    if (fabsf(g - lastGamma) < 0.015f) return;
    lastGamma = g;
    lut[0] = 0; lut[1] = 0;
    for (int i = 2; i < 256; i++) lut[i] = (uint8_t)clampf(powf((float)i / 255.0f, g) * 255.0f + 0.5f, 2.0f, 255.0f);
  }
  uint8_t gammaOf(uint8_t v) const { return lut[v]; }

  void writeOrdered(uint8_t* dst, uint8_t r, uint8_t g, uint8_t b) const {
    switch (colorOrder) {
      case 1:  dst[0] = g; dst[1] = r; dst[2] = b; break;
      case 2:  dst[0] = b; dst[1] = r; dst[2] = g; break;
      case 3:  dst[0] = g; dst[1] = b; dst[2] = r; break;
      case 4:  dst[0] = b; dst[1] = g; dst[2] = r; break;
      case 5:  dst[0] = r; dst[1] = b; dst[2] = g; break;
      default: dst[0] = r; dst[1] = g; dst[2] = b; break;
    }
  }

  // The frame to the LEDs' bytes (3 a LED, in chain order): gamma with this frame's push (none
  // for a raw frame such as a test pattern), colour order, then brightness and the current cap.
  // Returns the estimated draw in mA (before the cap).
  float flush(const uint8_t* rgb, bool raw, uint8_t* out, float push = 0.0f) {
    if (!raw) ensureGamma(effectiveGamma(push));
    for (int idx = 0; idx < N; idx++) {
      const uint8_t* s = rgb + idx * 3;
      uint8_t* d = out + xyToLed[idx] * 3;
      if (raw) writeOrdered(d, s[0], s[1], s[2]);
      else writeOrdered(d, lut[s[0]], lut[s[1]], lut[s[2]]);
    }
    return limit(out);
  }

private:
  int W = 1, H = 1, N = 1;
  bool serp = true, vert = false;
  uint8_t orig = 0;
  uint16_t xyToLed[MaxLeds] = {};
  uint8_t lut[256] = {};
  float lastGamma = -1.0f;

  static float clampf(float v, float lo, float hi) { return v < lo ? lo : (v > hi ? hi : v); }

  void buildMap() {
    for (int y = 0; y < H; y++) {
      for (int x = 0; x < W; x++) {
        int mx = (orig == 2 || orig == 3) ? (W - 1 - x) : x;
        int my = (orig == 1 || orig == 3) ? (H - 1 - y) : y;
        int ledIdx;
        if (!vert) {
          int rx = (serp && (my & 1)) ? (W - 1 - mx) : mx;
          ledIdx = my * W + rx;
        } else {
          int cy = (serp && (mx & 1)) ? (H - 1 - my) : my;
          ledIdx = mx * H + cy;
        }
        if (ledIdx < 0) ledIdx = 0;
        if (ledIdx >= N) ledIdx = N - 1;
        xyToLed[y * W + x] = (uint16_t)ledIdx;
      }
    }
  }

  // Brightness, then the cap: the whole frame scaled down so its estimate fits.
  float limit(uint8_t* out) const {
    if (brightness == 255 && maxMilliamps == 0) return 0.0f;
    uint32_t sum = 0;
    for (int i = 0; i < N * 3; i++) {
      if (brightness < 255) out[i] = (uint8_t)((out[i] * (brightness + 1)) >> 8);
      sum += out[i];
    }
    float mA = sum * mAPerChannel + N * mAIdle;
    if (maxMilliamps && mA > maxMilliamps) {
      float avail = maxMilliamps - N * mAIdle;
      float k = avail > 0 && sum > 0 ? avail / (sum * mAPerChannel) : 0.0f;
      uint16_t k8 = (uint16_t)(k * 256.0f);
      for (int i = 0; i < N * 3; i++) out[i] = (uint8_t)((out[i] * k8) >> 8);
    }
    return mA;
  }
};

}  // namespace mc::out
