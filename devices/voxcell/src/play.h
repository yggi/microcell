#pragma once
// vox-cell's instrument on the board: the field drawn full screen, the fingers read each loop, the
// engine rendered on core 1. The pure parts are instrument.h, engine.h and look.h; this is their
// host: the panel, the GT911, I2S, the hand-off of the voices' targets between the cores.
#include <Arduino.h>
#include <freertos/FreeRTOS.h>

#include <microcell/in/gt911.h>
#include <microcell/out/audio_i2s.h>

#include "board_4848.h"
#include "display_4848.h"
#include "engine.h"
#include "instrument.h"
#include "look.h"

namespace voxcell::play {

using Inst = instrument::Instrument<board::W>;

struct Play {
  Inst in;
  look::Palette<Inst> pal;
  uint16_t colour565[instrument::MAX_DEGREES][instrument::BANDS][look::LEVELS];
  uint16_t ground = 0;
  Engine* engine = nullptr;  // on the heap, in internal RAM (its reverb is about 57 KB)
  mc::out::AudioI2s out;
  // the targets, handed from the loop (core 0) to the audio task (core 1)
  portMUX_TYPE lock = portMUX_INITIALIZER_UNLOCKED;
  instrument::Target shared[instrument::VOICES];
  volatile bool fresh = false;
  volatile uint8_t volumePct = 40;
  instrument::Finger fingers[5];
  int fingerCount = 0;
  bool drawnOnce = false;
  int keyDrawn = 0;  // the key the colours were made for

  bool begin(uint32_t seed) {
    in.begin(seed);
    colours();
    engine = new Engine();
    engine->begin();
    publish();
    if (!out.begin(48000, board::I2S_BCK, board::I2S_WS, board::I2S_DOUT, BLOCK, 8)) return false;
    xTaskCreatePinnedToCore(task, "sound", 8192, this, configMAX_PRIORITIES - 2, nullptr, 1);
    return true;
  }

  // The loop's turn: the latest fingers (n < 0: the chip had nothing new), the field, the screen
  void loop(lgfx::LGFX_Device& d, const mc::in::TouchPoint* pts, int n, uint32_t now) {
    if (n >= 0) {
      fingerCount = n;
      for (int i = 0; i < n; ++i) fingers[i] = {pts[i].id, pts[i].x, pts[i].y, pts[i].size};
    }
    if (in.update(fingers, fingerCount, now)) publish();
    in.life.fade(36);
    draw(d);
  }

private:
  static constexpr size_t BLOCK = 64;  // 1.33 ms at 48 kHz

  // the palette for the field's key, in the panel's 16 bits
  void colours() {
    pal.build(in);
    ground = lgfx::color565(look::GROUND >> 16, (look::GROUND >> 8) & 0xFF, look::GROUND & 0xFF);
    for (int d = 0; d < instrument::MAX_DEGREES; ++d)
      for (int b = 0; b < instrument::BANDS; ++b)
        for (int k = 0; k < look::LEVELS; ++k) {
          const uint32_t c = pal.colour[d][b][k];
          colour565[d][b][k] = lgfx::color565(c >> 16, (c >> 8) & 0xFF, c & 0xFF);
        }
    keyDrawn = in.keyVersion;
  }

  void publish() {
    portENTER_CRITICAL(&lock);
    for (int v = 0; v < instrument::VOICES; ++v) shared[v] = in.voices()[v];
    fresh = true;
    portEXIT_CRITICAL(&lock);
  }

  void draw(lgfx::LGFX_Device& d) {
    const int C = Inst::CELL;
    // a new key: every cell in its new colour
    const bool all = in.keyVersion != keyDrawn;
    if (all) colours();
    d.startWrite();
    if (!drawnOnce) d.fillScreen(ground), drawnOnce = true;
    for (int i = 0; i < instrument::CELLS; ++i) {
      if (!all && !in.life.changed[i]) continue;
      const int x = (i % instrument::COLS) * C, y = (i / instrument::COLS) * C;
      const int k = (in.life.glow[i] * (in.age[i] >= 8 ? 13 : 16)) >> 8;
      d.fillRect(x + 1, y + 1, C - 2, C - 2,
                 colour565[in.life.hue[i] % instrument::MAX_DEGREES][Inst::bandOf(i / instrument::COLS)][k > 15 ? 15 : k]);
    }
    d.endWrite();
  }

  static void task(void* arg) {
    auto& p = *static_cast<Play*>(arg);
    static float mix[BLOCK * 2];
    static int16_t pcm[BLOCK * 2];
    instrument::Target t[instrument::VOICES];
    for (;;) {
      if (p.fresh) {
        portENTER_CRITICAL(&p.lock);
        for (int v = 0; v < instrument::VOICES; ++v) t[v] = p.shared[v];
        p.fresh = false;
        portEXIT_CRITICAL(&p.lock);
        p.engine->set(t);
      }
      p.engine->render(mix, BLOCK);
      bench::toPcm(mix, pcm, BLOCK, p.volumePct / 100.0f);
      p.out.write(pcm, BLOCK);
    }
  }
};

}  // namespace voxcell::play
