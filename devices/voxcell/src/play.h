#pragma once
// vox-cell's instrument on the board: the field drawn full screen, the fingers read each loop, the
// engine rendered on core 1, the corner rings drawn over the field while one is open. The pure
// parts are instrument.h, engine.h, grains.h, look.h and rings.h; this is their host: the panel, the
// GT911, I2S, the hand-off of the voices' targets and the births' grains between the cores, scenes
// and settings in Preferences, and MIDI on UART0 (H1's RXD and TXD, the serial console's pins: while
// MIDI is on, the console is off).
#include <Arduino.h>
#include <algorithm>
#include <cstring>
#include <Preferences.h>
#include <freertos/FreeRTOS.h>

#include <esp_heap_caps.h>
#include <esp_timer.h>
#include <new>
#include <microcell/in/gt911.h>
#include <microcell/midi.h>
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
  instrument::Events eventsShared;  // the grains not yet taken by the audio task
  volatile bool eventsFresh = false;
  // the audio task's time a block, for "load"
  volatile uint32_t loadSumUs = 0, loadWorstUs = 0, loadBlocks = 0;
  bool midi = false;  // MIDI on UART0 at 31250 (prefs "midi"); the console at 115200 when off
  volatile uint8_t volumePct = 40;
  instrument::Finger fingers[5];
  int fingerCount = 0;
  rings::Rings<board::W> rings;
  Preferences* prefs = nullptr;
  void (*enterTest)() = nullptr;
  uint8_t light = 100;  // the backlight, percent above BL_FLOOR
  bool soundDirty = false;  // a fader moved: kept in Preferences once the ring closes
  bool drawnOnce = false;
  bool ringDrawn = false;  // the open ring's overlay is on the screen
  uint8_t under[instrument::CELLS] = {};  // cells an overlay's item covers (the field doesn't draw them)
  int faderDrawn[2] = {-1, -1};
  int keyDrawn = 0;  // the key the colours were made for

  bool begin(uint32_t seed) {
    in.begin(seed);
    if (prefs) {
      volumePct = prefs->getUChar("vol", 25);
      // percent ("bright"); before the faders, five steps ("light", 0 to 4)
      light = prefs->isKey("bright") ? prefs->getUChar("bright", 100) : static_cast<uint8_t>(prefs->getUChar("light", 4) % 5 * 25);
      if (light > 100) light = 100;
      in.setMood(prefs->getUChar("mood", 0));
      in.setScale(prefs->getUChar("scale", 0));
      if (prefs->getBool("midi", false)) setMidi(true);
    }
    board::backlight(duty());
    colours();
    // internal RAM, as its comment says: a plain new of its size would land in PSRAM, too slow for the sound
    void* mem = heap_caps_malloc(sizeof(Engine), MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
    engine = mem ? new (mem) Engine() : new Engine();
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
    if (pick.fader >= 0) fade(static_cast<rings::Sound>(pick.fader), pick.value);
    if (pick.corner != rings::Corner::None && pick.index >= 0) act(pick);
    if (soundDirty && rings.open() == rings::Corner::None) {
      soundDirty = false;
      if (prefs) prefs->putUChar("vol", volumePct), prefs->putUChar("bright", light);
    }
    if (midi) midiIn();
    if (in.update(field, k, now)) publish();
    ring(in.takeEvents(), now);
    if (midi) midiDue(now);
    in.life.fade(36);
    draw(d);
  }

  // MIDI on H1 (UART0 at 31250), or the console back (115200)
  void setMidi(bool on) {
    if (on == midi) return;
    if (on) {
      Serial.println("voxcell: MIDI on H1 (RXD in, TXD out); the console is off until the sound ring's \"midi\" again");
      Serial.flush();
      Serial.updateBaudRate(31250);
      parser.reset();
    } else {
      for (auto& d : due)
        if (d.on == 0 && d.at) sendNote(0x80, d.note, 0), d.at = 0;  // what is still sounding, ended
      Serial.flush();
      Serial.updateBaudRate(115200);
      Serial.println("voxcell: MIDI off, the console is back");
    }
    midi = on;
    if (prefs) prefs->putBool("midi", on);
  }

  // The audio task's load since the last call: its mean and worst block, in microseconds of BLOCK_US
  void load(uint32_t& meanUs, uint32_t& worstUs) {
    const uint32_t n = loadBlocks;
    meanUs = n ? loadSumUs / n : 0, worstUs = loadWorstUs;
    loadSumUs = 0, loadWorstUs = 0, loadBlocks = 0;
  }
  static constexpr uint32_t BLOCK_US = 1333;

  uint16_t duty() const { return static_cast<uint16_t>(board::BL_FLOOR + (1023 - board::BL_FLOOR) * light / 100); }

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
          case rings::Sound::Test:
            if (enterTest) enterTest();
            break;
          case rings::Sound::Midi: setMidi(!midi); break;
          default: break;  // the faders: set as they moved
        }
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

  // A generation's grains and thump to the audio task; with MIDI on, its births out as notes
  void ring(const instrument::Events& e, uint32_t now) {
    if (e.grains == 0 && e.pulse <= 0) return;
    portENTER_CRITICAL(&lock);
    if (!eventsFresh) eventsShared = instrument::Events{};
    for (int g = 0; g < e.grains && eventsShared.grains < instrument::MAX_GRAINS; ++g) eventsShared.grain[eventsShared.grains++] = e.grain[g];
    if (e.pulse > 0) eventsShared.pulse = e.pulse, eventsShared.pulsePitch = e.pulsePitch;
    eventsFresh = true;
    portEXIT_CRITICAL(&lock);
    if (!midi) return;
    for (int g = 0; g < e.grains; ++g) {
      const auto& gr = e.grain[g];
      const int note = static_cast<int>(gr.pitch + 0.5f);
      const int vel = 20 + static_cast<int>(100.0f * (gr.level > 1 ? 1 : gr.level));
      schedule(now + gr.delayMs, note, vel);
      schedule(now + gr.delayMs + NOTE_MS, note, 0);
    }
  }

  // MIDI in: note on plants a seed, CC 1 sets the rate (any channel)
  void midiIn() {
    mc::MidiMsg m;
    while (Serial.available() > 0)
      if (parser.feed(static_cast<uint8_t>(Serial.read()), m)) {
        if (m.isNoteOn()) in.noteIn(m.data1, m.data2), publish();
        else if (m.isCc() && m.data1 == 1) in.rateIn(m.data2);
      }
  }

  // births out as notes on channel 1, NOTE_MS long, each when its grain rings
  static constexpr uint32_t NOTE_MS = 180;
  static constexpr int DUE = 2 * 2 * instrument::MAX_GRAINS;  // two generations' ons and offs
  struct Due {
    uint32_t at;  // 0: free
    uint8_t note, on;  // on: velocity, 0 an off
  };
  Due due[DUE] = {};
  mc::MidiStreamParser parser;

  void schedule(uint32_t at, int note, int vel) {
    if (!at) at = 1;
    for (auto& d : due)
      if (!d.at) {
        d = {at, static_cast<uint8_t>(note & 0x7F), static_cast<uint8_t>(vel & 0x7F)};
        return;
      }
    // full: the note is dropped, but never its off (an off takes the oldest on's place)
    if (vel) return;
    for (auto& d : due)
      if (d.on) {
        d = {at, static_cast<uint8_t>(note & 0x7F), 0};
        return;
      }
  }
  void midiDue(uint32_t now) {
    for (auto& d : due)
      if (d.at && static_cast<int32_t>(now - d.at) >= 0) {
        sendNote(d.on ? 0x90 : 0x80, d.note, d.on);
        d.at = 0;
      }
  }
  static void sendNote(uint8_t status, uint8_t note, uint8_t vel) {
    const uint8_t b[3] = {status, note, vel};
    Serial.write(b, 3);
  }

  void publish() {
    portENTER_CRITICAL(&lock);
    for (int v = 0; v < instrument::VOICES; ++v) shared[v] = in.voices()[v];
    moodShared = in.moodIndex;
    fresh = true;
    portEXIT_CRITICAL(&lock);
  }

  // A fader's value set: the volume or the light, at once
  void fade(rings::Sound f, float v) {
    const uint8_t pct = static_cast<uint8_t>(v * 100.0f + 0.5f);
    if (f == rings::Sound::Volume && pct != volumePct) volumePct = pct, soundDirty = true;
    if (f == rings::Sound::Light && pct != light) light = pct, soundDirty = true, board::backlight(duty());
  }

  // The field, and an open ring's items over it: the field lives on beneath, dimmed, the cells under
  // an item left to the item's plate. Only what changed is drawn (the panel shows each write).
  void draw(lgfx::LGFX_Device& d) {
    const bool open = rings.open() != rings::Corner::None;
    const bool ringChanged = rings.takeChanged();
    bool all = in.keyVersion != keyDrawn || !drawnOnce;
    if (in.keyVersion != keyDrawn) colours();
    if (open != ringDrawn) {  // opened or closed: the field again, dimmed or whole
      std::memset(under, 0, sizeof(under));
      if (open) cover();
      ringDrawn = open, all = true;
      faderDrawn[0] = faderDrawn[1] = -1;
    }
    d.startWrite();
    if (!drawnOnce) {
      d.fillScreen(ground), drawnOnce = true;
      if (!out.running()) {  // say why it is silent where it can be seen
        d.setFont(&fonts::Font2);
        d.setTextDatum(lgfx::bottom_center);
        d.setTextColor(TFT_WHITE, ground);
        char why[96];
        std::snprintf(why, sizeof(why), "no sound: %s", out.error());
        d.drawString(why, board::W / 2, board::H - 4);
      }
    }
    const int C = Inst::CELL;
    for (int i = 0; i < instrument::CELLS; ++i) {
      if ((!all && !in.life.changed[i]) || under[i]) continue;
      const int x = (i % instrument::COLS) * C, y = (i / instrument::COLS) * C;
      int k = (in.life.glow[i] * (in.age[i] >= 8 ? 13 : 16)) >> 8;
      if (k > 15) k = 15;
      if (open) k >>= 1;  // beneath an overlay, at half light
      d.fillRect(x + 1, y + 1, C - 2, C - 2, colour565[in.life.hue[i] % instrument::MAX_DEGREES][Inst::bandOf(i / instrument::COLS)][k]);
    }
    if (open) {
      if (all || ringChanged) drawItems(d);
      else drawFaders(d, false);
      // the keeping arc grows on a rested scene slot
      const int h = rings.hotItem();
      if (h >= 0 && rings.open() == rings::Corner::Scenes && rings.keeping() > 0) {
        const rings::Item& it = rings.items()[h];
        d.fillArc(it.x, it.y, 54, 50, -90, -90 + static_cast<int>(360 * rings.keeping()), TFT_WHITE);
      }
    }
    d.endWrite();
  }

  // An item's plate: whole cells round it, the field kept off them
  static void plate(const rings::Item& it, int& x0, int& y0, int& x1, int& y1) {
    const int C = Inst::CELL;
    const int hw = it.fader() ? it.w / 2 + 10 : 58, top = it.fader() ? it.h / 2 + 30 : 58, bottom = it.fader() ? it.h / 2 + 10 : 58;
    x0 = std::max(0, (it.x - hw) / C), x1 = std::min(instrument::COLS - 1, (it.x + hw) / C);
    y0 = std::max(0, (it.y - top) / C), y1 = std::min(instrument::ROWS - 1, (it.y + bottom) / C);
  }
  void cover() {
    for (int i = 0; i < rings.count(); ++i) {
      int x0, y0, x1, y1;
      plate(rings.items()[i], x0, y0, x1, y1);
      for (int y = y0; y <= y1; ++y)
        for (int x = x0; x <= x1; ++x) under[y * instrument::COLS + x] = 1;
    }
  }

  void drawItems(lgfx::LGFX_Device& d) {
    const int C = Inst::CELL;
    const rings::Item* it = rings.items();
    const rings::Corner c = rings.open();
    int current = -1;
    if (c == rings::Corner::Mood) current = in.moodIndex;
    if (c == rings::Corner::Scale) current = in.scaleIndex;
    if (c == rings::Corner::Sound && midi) current = static_cast<int>(rings::Sound::Midi);
    d.setFont(&fonts::Font2);
    d.setTextDatum(lgfx::middle_center);
    for (int i = 0; i < rings.count(); ++i) {
      int x0, y0, x1, y1;
      plate(it[i], x0, y0, x1, y1);
      d.fillRect(x0 * C, y0 * C, (x1 - x0 + 1) * C, (y1 - y0 + 1) * C, ground);
      if (it[i].fader()) continue;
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
    drawFaders(d, true);
  }

  // The sound ring's faders: a bar filled to its value, its value over it; drawn when it moved
  void drawFaders(lgfx::LGFX_Device& d, bool force) {
    if (rings.open() != rings::Corner::Sound) return;
    const int values[2] = {volumePct, light};
    for (int f = 0; f < 2; ++f) {
      if (!force && faderDrawn[f] == values[f]) continue;
      faderDrawn[f] = values[f];
      const rings::Item& it = rings.items()[f];
      const bool hot = rings.hotItem() == f;
      const uint16_t col = colour565[f * 2 % in.scale.count][2][hot ? 15 : 11];
      const int x = it.x - it.w / 2, y = it.y - it.h / 2, fill = it.h * values[f] / 100;
      d.fillRoundRect(x, y, it.w, it.h - fill, 8, ground);
      d.fillRoundRect(x, y + it.h - fill, it.w, fill, 8, col);
      d.drawRoundRect(x, y, it.w, it.h, 8, col);
      d.drawRoundRect(x + 1, y + 1, it.w - 2, it.h - 2, 7, col);
      char label[16];
      std::snprintf(label, sizeof(label), "%s %d%%", it.label, values[f]);
      d.setFont(&fonts::Font2);
      d.setTextDatum(lgfx::bottom_center);
      d.setTextColor(TFT_WHITE, ground);
      d.fillRect(it.x - it.w / 2 - 10, y - 26, it.w + 20, 22, ground);
      d.drawString(label, it.x, y - 6);
    }
  }

  static void task(void* arg) {
    auto& p = *static_cast<Play*>(arg);
    static float mix[BLOCK * 2];
    static int16_t pcm[BLOCK * 2];
    instrument::Target t[instrument::VOICES];
    instrument::Events e;
    int mood = -1;
    for (;;) {
      if (p.eventsFresh) {
        portENTER_CRITICAL(&p.lock);
        e = p.eventsShared;
        p.eventsFresh = false;
        portEXIT_CRITICAL(&p.lock);
        p.engine->ring(e);
      }
      if (p.fresh) {
        portENTER_CRITICAL(&p.lock);
        for (int v = 0; v < instrument::VOICES; ++v) t[v] = p.shared[v];
        const int m = p.moodShared;
        p.fresh = false;
        portEXIT_CRITICAL(&p.lock);
        p.engine->set(t);
        if (m != mood) p.engine->mood(instrument::MOODS[m]), mood = m;
      }
      const int64_t t0 = esp_timer_get_time();
      p.engine->render(mix, BLOCK);
      bench::toPcm(mix, pcm, BLOCK, p.volumePct / 100.0f);
      const uint32_t us = static_cast<uint32_t>(esp_timer_get_time() - t0);
      p.loadSumUs = p.loadSumUs + us, p.loadBlocks = p.loadBlocks + 1;
      if (us > p.loadWorstUs) p.loadWorstUs = us;
      p.out.write(pcm, BLOCK);
    }
  }
};

}  // namespace voxcell::play
