#pragma once
// ChromaField's engine: the library's chroma field (lib/microcell_core/src/microcell/chroma/) on
// a light output (out/light.h), its LEDs driven by FastLED. Geometry stays a build choice here
// (MATRIX_W x MATRIX_H, any size down to a 1D strip: MATRIX_W=<leds>, MATRIX_H=1); the library
// takes it at run time.
#include <Arduino.h>
#include <FastLED.h>
#include <microcell/chroma/field.h>
#include <microcell/midi.h>
#include <microcell/out/light.h>

#ifndef MATRIX_W
#define MATRIX_W 20 // default geometry; override with -DMATRIX_W / -DMATRIX_H build flags
#endif
#ifndef MATRIX_H
#define MATRIX_H 20
#endif
#ifndef LED_DATA_PIN
#define LED_DATA_PIN 13
#endif
#ifndef MIDI_RX_PIN
#define MIDI_RX_PIN 11
#endif
#ifndef MIDI_TX_PIN
#define MIDI_TX_PIN 12
#endif

static constexpr int MW = MATRIX_W;
static constexpr int MH = MATRIX_H;
static constexpr int NUM_LEDS = MW * MH;
static_assert(MW >= 1 && MH >= 1, "MATRIX_W / MATRIX_H must be >= 1");
static_assert(MW > 1 || MH == 1, "1D strips are MATRIX_W=<leds> MATRIX_H=1 (pitch maps to X)");
static_assert(NUM_LEDS <= 4096, "LED count exceeds the uint16 LUT / RAM budget (~90 B per LED)");
static constexpr float INV_W1 = MW > 1 ? 1.0f / (MW - 1) : 0.0f;
static constexpr float INV_H1 = MH > 1 ? 1.0f / (MH - 1) : 0.0f;

using namespace mc::chroma;

class ChromaFieldEngine : public Field<NUM_LEDS> {
public:
  mc::out::Light<::NUM_LEDS> light;

  ChromaFieldEngine() {
    cfg.ledPin = LED_DATA_PIN;
    cfg.midiRxPin = MIDI_RX_PIN;
    cfg.midiTxPin = MIDI_TX_PIN;
  }

  void init() {
    setGeometry(::MW, ::MH);
    light.setGeometry(::MW, ::MH);
    Field::init();
    rebuildXyLut();
    light.ensureGamma(cfg.baseGamma);
  }

  // The output's mapping from the config (serpentine, origin, rows or columns first).
  void rebuildXyLut() { light.setMapping(cfg.serpentine, cfg.origin, cfg.verticalAxis); }

  void step(float dt, CRGB* leds) {
    light.colorOrder = cfg.colorOrder;
    light.gamma = cfg.baseGamma;
    bool rainbow = Field::step(dt);
    light.flush(previewRgb, rawFrame, reinterpret_cast<uint8_t*>(leds), gammaPush);
    if (rainbow) overlayRainbow(leds);
  }

  // OTA progress bar over the whole field in logical order (rows top-down; a strip fills left to right).
  void renderProgress(CRGB* leds, uint8_t pct) {
    light.colorOrder = cfg.colorOrder;
    mc::out::progress(previewRgb, NUM_LEDS, pct);
    light.flush(previewRgb, true, reinterpret_cast<uint8_t*>(leds));
  }

private:
  // The boot rainbow (every LED through every hue, then a crossfade into the field), over the
  // output as sent, after gamma.
  void overlayRainbow(CRGB* leds) {
    float fadeSec = 0.7f;
    float left = rainbowLeft();
    float alpha = left >= fadeSec ? 1.0f : fmaxf(0.0f, left / fadeSec);
    uint8_t a8 = (uint8_t)(alpha * 255.0f + 0.5f);
    float t = rainbowTotal() - left;
    // Diagonal sweep: full spectrum along X, a third along Y, scrolling one full cycle every 1.4 s
    float phase = t * (360.0f / 1.4f);
    for (int y = 0; y < MH; y++) {
      for (int x = 0; x < MW; x++) {
        int idx = y * MW + x;
        float hue = (float)x * INV_W1 * 300.0f + (float)y * INV_H1 * 120.0f - phase;
        hue = fmodf(hue, 360.0f);
        if (hue < 0.0f) hue += 360.0f;
        CRGB c = CHSV((uint8_t)(hue * (256.0f / 360.0f)), 255, RAINBOW_LEVEL);
        int p3 = idx * 3;
        previewRgb[p3]     = lerp8by8(previewRgb[p3],     c.r, a8);
        previewRgb[p3 + 1] = lerp8by8(previewRgb[p3 + 1], c.g, a8);
        previewRgb[p3 + 2] = lerp8by8(previewRgb[p3 + 2], c.b, a8);
        CRGB ordered;
        light.writeOrdered(reinterpret_cast<uint8_t*>(&ordered), c.r, c.g, c.b);
        nblend(leds[light.ledOf(idx)], ordered, a8);
      }
    }
  }
};
