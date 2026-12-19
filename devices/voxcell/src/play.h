#pragma once
// vox-cell's instrument on the board: the field drawn full screen, the fingers read each loop, the
// engine rendered on core 1, the corner rings drawn over the field while one is open. The pure
// parts are instrument.h, engine.h, look.h and rings.h; this is their host: the panel, the GT911,
// I2S, the hand-off of the voices' targets between the cores, scenes and settings in Preferences.
#include <Arduino.h>
#include <Preferences.h>
#include <freertos/FreeRTOS.h>

#include <microcell/in/gt911.h>
#include <microcell/out/audio_i2s.h>

#include "board_4848.h"
#include "display_4848.h"
#include "engine.h"
#include "instrument.h"
#include "look.h"
#include "rings.h"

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
  volatile int moodShared = 0;
  volatile uint8_t volumePct = 40;
  instrument::Finger fingers[5];
  int fingerCount = 0;
  rings::Rings<board::W> rings;
  Preferences* prefs = nullptr;
  void (*enterTest)() = nullptr;
  uint8_t light = 4;  // of LIGHTS: the backlight
  static constexpr int LIGHTS = 5;
  bool drawnOnce = false;
  int keyDrawn = 0;  // the key the colours were made for

  bool begin(uint32_t seed) {
    in.begin(seed);
    if (prefs) {
      volumePct = prefs->getUChar("vol", 25);
      light = prefs->getUChar("light", LIGHTS - 1) % LIGHTS;
      in.setMood(prefs->getUChar("mood", 0));
      in.setScale(prefs->getUChar("scale", 0));
    }
    board::backlight(duty());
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
    instrument::Finger field[5];
    rings::Pick pick;
    const int k = rings.update(fingers, fingerCount, now, field, pick);
    if (pick.corner != rings::Corner::None && pick.index >= 0) act(pick);
    if (in.update(field, k, now)) publish();
    in.life.fade(36);
    if (rings.open() != rings::Corner::None) drawRing(d);
    else draw(d);
  }

  uint16_t duty() const { return static_cast<uint16_t>(board::BL_FLOOR + (1023 - board::BL_FLOOR) * light / (LIGHTS - 1)); }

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

  // what a ring's lift picked
  void act(const rings::Pick& p) {
    switch (p.corner) {
      case rings::Corner::Mood:
        in.setMood(p.index);
        if (prefs) prefs->putUChar("mood", static_cast<uint8_t>(p.index));
        break;
      case rings::Corner::Scale:
        in.setScale(p.index);
        if (prefs) prefs->putUChar("scale", static_cast<uint8_t>(p.index));
        break;
      case rings::Corner::Sound:
        switch (static_cast<rings::Sound>(p.index)) {
          case rings::Sound::Quieter: volumePct = volumePct >= 5 ? volumePct - 5 : 0; break;
          case rings::Sound::Louder: volumePct = volumePct <= 95 ? volumePct + 5 : 100; break;
          case rings::Sound::Dimmer: light = light ? light - 1 : 0; break;
          case rings::Sound::Brighter: light = light < LIGHTS - 1 ? light + 1 : light; break;
          case rings::Sound::Test:
            if (enterTest) enterTest();
            break;
        }
        board::backlight(duty());
        if (prefs) prefs->putUChar("vol", volumePct), prefs->putUChar("light", light);
        break;
      case rings::Corner::Scenes: {
        char key[8];
        std::snprintf(key, sizeof(key), "scene%d", p.index);
        if (!prefs) break;
        if (p.keep) {
          const instrument::Scene sc = in.snapshot();
          prefs->putBytes(key, &sc, sizeof(sc));
        } else if (prefs->getBytesLength(key) == sizeof(instrument::Scene)) {
          static instrument::Scene sc;
          prefs->getBytes(key, &sc, sizeof(sc));
          in.load(sc);
        }
        break;
      }
      default: break;
    }
    publish();
  }

  // An open ring: the field set aside (it lives on, unseen), the items on the ground
  void drawRing(lgfx::LGFX_Device& d) {
    if (!rings.takeChanged()) {
      // only the keeping arc grows
      const int h = rings.hotItem();
      if (h >= 0 && rings.open() == rings::Corner::Scenes && rings.keeping() > 0) {
        const rings::Item& it = rings.items()[h];
        d.fillArc(it.x, it.y, 54, 50, -90, -90 + static_cast<int>(360 * rings.keeping()), TFT_WHITE);
      }
      return;
    }
    d.startWrite();
    d.fillScreen(ground);
    const rings::Item* it = rings.items();
    const rings::Corner c = rings.open();
    int current = -1;
    if (c == rings::Corner::Mood) current = in.moodIndex;
    if (c == rings::Corner::Scale) current = in.scaleIndex;
    d.setFont(&fonts::Font2);
    d.setTextDatum(lgfx::middle_center);
    for (int i = 0; i < rings.count(); ++i) {
      const bool hot = i == rings.hotItem();
      const int r = hot ? 44 : 36;
      bool filled = true;
      if (c == rings::Corner::Scenes && prefs) {
        char key[8];
        std::snprintf(key, sizeof(key), "scene%d", i);
        filled = prefs->getBytesLength(key) == sizeof(instrument::Scene);
      }
      const uint16_t col = colour565[i % in.scale.count][2][hot ? 15 : 10];
      if (filled) d.fillCircle(it[i].x, it[i].y, r, col);
      else d.drawCircle(it[i].x, it[i].y, r, col), d.drawCircle(it[i].x, it[i].y, r - 1, col);
      if (i == current) d.drawCircle(it[i].x, it[i].y, r + 5, TFT_WHITE), d.drawCircle(it[i].x, it[i].y, r + 6, TFT_WHITE);
      d.setTextColor(TFT_WHITE);
      d.drawString(it[i].label, it[i].x, it[i].y);
    }
    d.endWrite();
    drawnOnce = false;  // closed, the field is drawn whole again
  }

  void publish() {
    portENTER_CRITICAL(&lock);
    for (int v = 0; v < instrument::VOICES; ++v) shared[v] = in.voices()[v];
    moodShared = in.moodIndex;
    fresh = true;
    portEXIT_CRITICAL(&lock);
  }

  void draw(lgfx::LGFX_Device& d) {
    const int C = Inst::CELL;
    // a new key: every cell in its new colour; after a ring: every cell
    const bool all = in.keyVersion != keyDrawn || !drawnOnce;
    if (in.keyVersion != keyDrawn) colours();
    rings.takeChanged();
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
    int mood = -1;
    for (;;) {
      if (p.fresh) {
        portENTER_CRITICAL(&p.lock);
        for (int v = 0; v < instrument::VOICES; ++v) t[v] = p.shared[v];
        const int m = p.moodShared;
        p.fresh = false;
        portEXIT_CRITICAL(&p.lock);
        p.engine->set(t);
        if (m != mood) p.engine->mood(instrument::MOODS[m]), mood = m;
      }
      p.engine->render(mix, BLOCK);
      bench::toPcm(mix, pcm, BLOCK, p.volumePct / 100.0f);
      p.out.write(pcm, BLOCK);
    }
  }
};

}  // namespace voxcell::play
