#pragma once
#include <cstdint>

// A resistive touch panel read by an XPT2046 (the Cheap Yellow Display's), and its calibration.
//
// The calibration is pure: four taps on crosses near the corners give, per screen axis, which raw
// axis follows it (panels come either way round) and the raw values at two known positions; any raw
// point then maps linearly onto the screen. Tested on the computer (test/test_resistive_touch).
//
// The driver bit-bangs the XPT2046's SPI, so the panel needs no SPI host of its own: on the CYD the
// touch controller sits on pins of its own (CLK 25, MOSI 32, MISO 39, CS 33, IRQ 36) while both SPI
// hosts are taken by the display (HSPI) and the microSD slot (VSPI). Commands from the XPT2046's data
// sheet (Texas Instruments SBAS265F): 0xD0 X, 0x90 Y, 0xB0 Z1, 0xC0 Z2, 12-bit differential reads
// with the converter powered down between them. Read, not yet run on hardware.
namespace mc::in {

struct RawTouch {
  int16_t x = 0, y = 0;  // 0..4095
  int16_t z = 0;         // pressure, 0 none
};

struct TouchCalibration {
  // screen x from raw `swap ? y : x`, screen y from the other; at screen a0/a1 the raw read r0/r1
  bool swap = false;
  int16_t xr0 = 0, xr1 = 4095, yr0 = 0, yr1 = 4095;  // raw at the screen positions xs0/xs1, ys0/ys1
  int16_t xs0 = 0, xs1 = 319, ys0 = 0, ys1 = 239;
  bool valid = false;

  // The crosses to tap, in order: top left, top right, bottom left, bottom right, `inset` from the edges.
  static void targets(int w, int h, int inset, int16_t (&tx)[4], int16_t (&ty)[4]) {
    tx[0] = tx[2] = static_cast<int16_t>(inset);
    tx[1] = tx[3] = static_cast<int16_t>(w - 1 - inset);
    ty[0] = ty[1] = static_cast<int16_t>(inset);
    ty[2] = ty[3] = static_cast<int16_t>(h - 1 - inset);
  }

  // From the four raw taps on targets(w, h, inset). False when they can't be told apart (a tap missed).
  bool fit(int w, int h, int inset, const RawTouch (&raw)[4]) {
    // which raw axis moves when the screen's x does (top left to top right, bottom left to bottom right)
    const int dxx = (raw[1].x - raw[0].x) + (raw[3].x - raw[2].x);
    const int dxy = (raw[1].y - raw[0].y) + (raw[3].y - raw[2].y);
    swap = abs(dxy) > abs(dxx);
    auto u = [&](const RawTouch& r) { return swap ? r.y : r.x; };  // follows screen x
    auto v = [&](const RawTouch& r) { return swap ? r.x : r.y; };  // follows screen y
    xr0 = static_cast<int16_t>((u(raw[0]) + u(raw[2])) / 2);
    xr1 = static_cast<int16_t>((u(raw[1]) + u(raw[3])) / 2);
    yr0 = static_cast<int16_t>((v(raw[0]) + v(raw[1])) / 2);
    yr1 = static_cast<int16_t>((v(raw[2]) + v(raw[3])) / 2);
    xs0 = ys0 = static_cast<int16_t>(inset);
    xs1 = static_cast<int16_t>(w - 1 - inset);
    ys1 = static_cast<int16_t>(h - 1 - inset);
    // a span under a tenth of the range: the taps weren't where the crosses were
    valid = abs(xr1 - xr0) > 400 && abs(yr1 - yr0) > 400;
    return valid;
  }

  // A raw point on the screen, clamped to it.
  void map(const RawTouch& r, int w, int h, int& x, int& y) const {
    const int u = swap ? r.y : r.x, v = swap ? r.x : r.y;
    x = xs0 + static_cast<int>(static_cast<long>(u - xr0) * (xs1 - xs0) / (xr1 - xr0 ? xr1 - xr0 : 1));
    y = ys0 + static_cast<int>(static_cast<long>(v - yr0) * (ys1 - ys0) / (yr1 - yr0 ? yr1 - yr0 : 1));
    x = x < 0 ? 0 : (x >= w ? w - 1 : x);
    y = y < 0 ? 0 : (y >= h ? h - 1 : y);
  }

private:
  static int abs(int a) { return a < 0 ? -a : a; }
};

// The median of three reads: a resistive panel's single reads jump.
inline int16_t median3(int16_t a, int16_t b, int16_t c) {
  if (a > b) { const int16_t t = a; a = b; b = t; }
  if (b > c) { const int16_t t = b; b = c; c = t; }
  return a > b ? a : b;
}

}  // namespace mc::in

#ifdef ARDUINO
#include <Arduino.h>

namespace mc::in {

class Xpt2046 {
public:
  // `zMin`: the pressure a touch needs (the data sheet's Z1/Z2 estimate, 0..4095).
  void begin(int clk, int mosi, int miso, int cs, int irq, int16_t zMin = 300) {
    pClk = clk, pMosi = mosi, pMiso = miso, pCs = cs, pIrq = irq, threshold = zMin;
    pinMode(pClk, OUTPUT);
    pinMode(pMosi, OUTPUT);
    pinMode(pCs, OUTPUT);
    pinMode(pMiso, INPUT);
    if (pIrq >= 0) pinMode(pIrq, INPUT);
    digitalWrite(pCs, HIGH);
    digitalWrite(pClk, LOW);
  }

  // A read; z is 0 when nothing touches.
  RawTouch read() {
    RawTouch t;
    if (pIrq >= 0 && digitalRead(pIrq) == HIGH) return t;  // PENIRQ is low while touched
    digitalWrite(pCs, LOW);
    const int16_t z1 = cmd(0xB0), z2 = cmd(0xC0);
    t.z = static_cast<int16_t>(z1 + 4095 - z2);
    if (t.z >= threshold) {
      int16_t xs[3], ys[3];
      for (int i = 0; i < 3; ++i) xs[i] = cmd(0xD0), ys[i] = cmd(0x90);
      t.x = median3(xs[0], xs[1], xs[2]);
      t.y = median3(ys[0], ys[1], ys[2]);
    } else {
      t.z = 0;
    }
    cmd(0xD0 & ~0x03);  // the last read leaves the converter powered down, PENIRQ on
    digitalWrite(pCs, HIGH);
    return t;
  }

private:
  int16_t cmd(uint8_t c) {
    for (int i = 7; i >= 0; --i) {
      digitalWrite(pMosi, (c >> i) & 1);
      digitalWrite(pClk, HIGH);
      digitalWrite(pClk, LOW);
    }
    digitalWrite(pMosi, LOW);
    uint16_t v = 0;
    for (int i = 0; i < 16; ++i) {
      digitalWrite(pClk, HIGH);
      v = static_cast<uint16_t>((v << 1) | digitalRead(pMiso));
      digitalWrite(pClk, LOW);
    }
    return static_cast<int16_t>(v >> 3);  // 12 bits, after the busy bit
  }

  int pClk = -1, pMosi = -1, pMiso = -1, pCs = -1, pIrq = -1;
  int16_t threshold = 300;
};

}  // namespace mc::in
#endif
