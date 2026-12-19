#pragma once
// vox-cell's hardware and capabilities test on the Guition 4848S040 (mc::hwtest): every part the
// ambient synth would use, checked one by one on its own screen, with a report on the USB serial port.
// Beyond "does it work", four checks measure what the concept depends on: how many pad voices and
// how much reverb render in time at 48 kHz (Synth budget), what a note of cells' renderer ported to
// C++ costs (Cells note: the seed's heaviest instruments through microcell's cells library), how fast the Game of Life and a full frame
// reach the panel (Frames), and whether the sound stays whole while the screen, the flash and the
// radio work hard (Steady sound).
//
// Cores: the audio task alone on core 1; this test's loop, the panel's bounce buffers, touch and the
// radio on core 0 (platformio.ini sets ARDUINO_RUNNING_CORE=0).
#include <Arduino.h>
#include <Preferences.h>
#include <SD.h>
#include <SPI.h>
#include <WiFi.h>
#include <esp_chip_info.h>
#include <esp_heap_caps.h>
#include <esp_timer.h>

#include <microcell/cells/bytecode.h>
#include <microcell/cells/parser.h>
#include <microcell/cells/press.h>
#include <microcell/cells/render.h>
#include <microcell/hwtest/suite.h>
#include <microcell/in/gt911.h>
#include <microcell/out/audio_i2s.h>

// the audio path in internal RAM, not run from flash (bench.h)
#define VOX_HOT IRAM_ATTR
#include "bench.h"
#include "board_4848.h"
#include "cells_instruments.h"
#include "display_4848.h"
#include "life.h"

// microcell's cells library's wave tables and delay lines (render.h MC_CELLS_HOT_MALLOC, set in platformio.ini):
// internal RAM while 64 KB of it stay free for the radio and the panel, else PSRAM, which the panel's DMA keeps busy.
// What went where is counted for the Cells check.
inline size_t cellsHotInternal = 0, cellsHotPsram = 0;
void* voxcell_hot_malloc(size_t bytes) {
  if (heap_caps_get_free_size(MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT) > bytes + 64 * 1024)
    if (void* p = heap_caps_malloc(bytes, MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT)) return cellsHotInternal += bytes, p;
  void* p = heap_caps_malloc(bytes, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
  if (p) cellsHotPsram += bytes;
  return p;
}
void voxcell_hot_free(void* p) { heap_caps_free(p); }

namespace voxcell {

using Gfx = lgfx::LovyanGFX;
using mc::hwtest::Check;
using mc::hwtest::Rect;
using mc::hwtest::Status;
using mc::hwtest::Verdict;
using Suite = mc::hwtest::Suite<Gfx>;
namespace pal = mc::ui::pal;

// What the checks share, set up by main.cpp
struct Shared {
  board::Display* display = nullptr;
  Preferences* prefs = nullptr;
  mc::in::TouchPoint fingers[5];
  int fingerCount = 0;   // down now
  int mostFingers = 0;   // down at once, since the Touch check opened
  bool midiMode = false;  // UART0 at 31250 for MIDI: the report stays off the wire meanwhile
};
inline Shared hw;

static constexpr int LINE = 22;  // a line of the small font, in the checks' views

// ---------------------------------------------------------------------------------------------------
// The sound: the bench's pad and reverb rendered on core 1 into the I2S output. The task also times
// the bench on request, on its own core, with the output fed silence meanwhile.

struct Audio {
  static constexpr size_t BLOCK = 64;  // frames: 1.33 ms at 48 kHz
  static constexpr uint32_t BLOCK_US = BLOCK * 1000000u / 48000u;
  mc::out::AudioI2s out;
  bench::Pad<24> pad;
  volatile bool started = false, playing = false, restart = false;
  volatile uint8_t voices = 8;
  volatile uint8_t side = 0;  // 0 both, 1 left only, 2 right only
  volatile uint8_t gainPct = 50;
  volatile uint32_t renderUsAvg = 0, renderUsMax = 0;  // over the last 500 blocks
  volatile uint32_t worstEver = 0;                     // since the last reset
  // the bench, timed in the task
  volatile bool benchAsked = false, benchDone = false;
  volatile uint32_t benchVoiceUs = 0, benchReverbUs = 0;  // per second of audio: one voice dry (at 24 kHz), the upsampler and the reverb
  // cells' instruments (microcell's cells library), timed in the task: for each, a second of one key held on its
  // voice, then of eight; set up on core 0 by the Cells check
  static constexpr int CELLS_MAX = 4;
  struct CellsRun {
    mc::cells::render::Synth* synth[2] = {nullptr, nullptr};  // one key, eight keys
    uint32_t us[2] = {0, 0};
  };
  CellsRun cells[CELLS_MAX];
  int cellsCount = 0;
  volatile bool cellsAsked = false, cellsDone = false;
  uint32_t cellsSetupMs = 0;
  char cellsError[128] = "";

  bool begin() {
    if (started) return true;
    if (!out.begin(48000, board::I2S_BCK, board::I2S_WS, board::I2S_DOUT, BLOCK, 8)) return false;
    xTaskCreatePinnedToCore(task, "audio", 16384, this, configMAX_PRIORITIES - 2, nullptr, 1);
    started = true;
    return true;
  }

  void play(uint8_t n) {
    voices = n;
    restart = true;  // the task starts the chord
    playing = true;
  }

  static void task(void* arg) {
    auto& a = *static_cast<Audio*>(arg);
    static float mix[BLOCK * 2];
    static int16_t pcm[BLOCK * 2];
    uint32_t n = 0, acc = 0, peak = 0;
    bool sounding = false;
    for (;;) {
      if (a.benchAsked) {
        a.runBench();
        a.benchAsked = false;
        a.benchDone = true;
        sounding = false;
      }
      if (a.cellsAsked) {
        a.measureCells();
        a.cellsAsked = false;
        a.cellsDone = true;
        sounding = false;
      }
      if (a.playing && (a.restart || !sounding)) a.pad.start(a.voices, esp_random()), sounding = true, a.restart = false;
      if (!a.playing && sounding) a.pad.releaseAll(), sounding = false;
      const int64_t t0 = esp_timer_get_time();
      a.pad.render(mix, BLOCK);
      bench::toPcm(mix, pcm, BLOCK, a.gainPct / 100.0f);
      if (a.side == 1)
        for (size_t i = 0; i < BLOCK; ++i) pcm[2 * i + 1] = 0;
      if (a.side == 2)
        for (size_t i = 0; i < BLOCK; ++i) pcm[2 * i] = 0;
      const uint32_t us = static_cast<uint32_t>(esp_timer_get_time() - t0);
      acc += us;
      if (us > peak) peak = us;
      if (us > a.worstEver) a.worstEver = us;
      if (++n == 500) a.renderUsAvg = acc / n, a.renderUsMax = peak, acc = n = peak = 0;
      a.out.write(pcm, BLOCK);
    }
  }

  // A second of audio, twice: four voices dry (at half the rate), then the upsampler and the reverb; the output fed nothing
  // meanwhile (it plays the silence auto_clear leaves, and counts those blocks as underruns, which
  // the Steady check takes into account by not measuring across a bench).
  void runBench() {
    static float buf[BLOCK * 2];
    pad.start(4, 99);
    int64_t t0 = esp_timer_get_time();
    for (uint32_t i = 0; i < 48000 / BLOCK; ++i) {
      std::memset(buf, 0, sizeof(buf));
      for (int v = 0; v < 4; ++v) pad.voice[v].render(buf, BLOCK / 2);  // the voices run at half the rate
    }
    benchVoiceUs = static_cast<uint32_t>((esp_timer_get_time() - t0) / 4);
    static float wide[BLOCK * 2];
    t0 = esp_timer_get_time();
    for (uint32_t i = 0; i < 48000 / BLOCK; ++i) pad.up.process(buf, wide, BLOCK / 2), pad.reverb.process(wide, BLOCK);
    benchReverbUs = static_cast<uint32_t>(esp_timer_get_time() - t0);
    pad.start(0, 1);
  }

  // An instrument's voice as two synths, one key held on one, eight on the other. False with `why` where it can't.
  static bool prepare(const cells_instruments::Instrument& in, CellsRun* run, std::string* why) {
    mc::cells::bytecode::Bytecode b;
    if (!b.read(in.bytecode, in.size)) return *why = b.error(), false;
    mc::cells::Parser parser;
    if (!parser.parse(b)) return *why = parser.error(), false;
    mc::cells::Press press;
    mc::cells::Pressed note;
    mc::cells::VoiceSpec spec;
    if (!press.press(parser.cells, in.voice, 0, &note, &spec)) return *why = press.error(), false;
    for (int k = 0; k < 2; ++k) {
      auto* synth = new mc::cells::render::Synth();
      synth->begin(spec, 48000, 1);
      // (eight keys a fourth apart, over two octaves, as a pad's chord spreads)
      for (int key = 0; key < (k ? 8 : 1); ++key) {
        mc::cells::Pressed n = note;
        n.freq = note.freq * std::pow(2.0, (key * 5 % 24) / 12.0);
        synth->press(n);
      }
      run->synth[k] = synth;
    }
    return true;
  }
  // The instruments set up here, on core 1, where nothing else waits on this task: the first time builds their wave
  // tables and noises in double, far longer than core 0's watchdog lets its loop go (seconds of it reset the board).
  // One instrument at a time, set up, timed and let go, so each has the internal RAM its tables and delay lines want
  // (voxcell_hot_malloc); each on synths begun anew, the keys pressed at their 0.
  bool measureCells() {
    cellsCount = 0;
    cellsError[0] = 0;
    cellsSetupMs = 0;
    for (const auto& in : cells_instruments::ALL) {
      if (cellsCount >= CELLS_MAX) break;
      CellsRun& run = cells[cellsCount];
      std::string why;
      const int64_t t0 = esp_timer_get_time();
      if (!prepare(in, &run, &why)) {
        std::snprintf(cellsError, sizeof(cellsError), "%s: %s", in.id, why.c_str());
        return false;
      }
      cellsSetupMs += static_cast<uint32_t>((esp_timer_get_time() - t0) / 1000);
      static float buf[BLOCK];
      for (int k = 0; k < 2; ++k) {
        const int64_t t1 = esp_timer_get_time();
        for (uint32_t b = 0; b < 48000 / BLOCK; ++b) run.synth[k]->render(buf, BLOCK);
        run.us[k] = static_cast<uint32_t>(esp_timer_get_time() - t1);
      }
      for (auto*& synth : run.synth) delete synth, synth = nullptr;
      cellsCount++;
    }
    return true;
  }
};
inline Audio audio;

// ---------------------------------------------------------------------------------------------------
// The checks

// A check that needs the sound, when I2S didn't start: which call failed, and its error.
inline void failI2s(Suite& s, const Check<Gfx>& c) {
  char d[80];
  std::snprintf(d, sizeof(d), "I2S didn't start (%s)", audio.out.error());
  s.set(c, Status::Fail, d);
}

struct ChipCheck : Check<Gfx> {
  ChipCheck() : Check({"chip", "Chip", "the S3, its 16 MB flash, 8 MB PSRAM and internal RAM", Verdict::Auto}) {}
  void start(Suite& s) override {
    esp_chip_info_t ci;
    esp_chip_info(&ci);
    const uint32_t flash = ESP.getFlashChipSize() >> 20, psram = ESP.getPsramSize() >> 20;
    char d[96];
    std::snprintf(d, sizeof(d), "S3 rev %u.%u, %u MHz, flash %lu MB, PSRAM %lu MB, internal free %u KB",
                  ci.revision / 100, ci.revision % 100, static_cast<unsigned>(ESP.getCpuFreqMHz()),
                  static_cast<unsigned long>(flash), static_cast<unsigned long>(psram),
                  static_cast<unsigned>(heap_caps_get_free_size(MALLOC_CAP_INTERNAL) >> 10));
    s.set(*this, flash >= 16 && psram >= 8 && ci.cores == 2 ? Status::Pass : Status::Fail, d);
  }
  void draw(Suite&, Gfx& g, const Rect& v, uint32_t) override {
    char l[96];
    g.setTextColor(pal::TEXT, pal::SURFACE);
    std::snprintf(l, sizeof(l), "app %u KB of a %u KB slot", static_cast<unsigned>(ESP.getSketchSize() >> 10),
                  static_cast<unsigned>((ESP.getSketchSize() + ESP.getFreeSketchSpace()) >> 10));
    g.drawString(l, v.x, v.y);
    std::snprintf(l, sizeof(l), "internal free %u KB, largest block %u KB",
                  static_cast<unsigned>(heap_caps_get_free_size(MALLOC_CAP_INTERNAL) >> 10),
                  static_cast<unsigned>(heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL) >> 10));
    g.drawString(l, v.x, v.y + LINE);
    std::snprintf(l, sizeof(l), "PSRAM free %u KB", static_cast<unsigned>(ESP.getFreePsram() >> 10));
    g.drawString(l, v.x, v.y + 2 * LINE);
  }
};

struct DisplayCheck : Check<Gfx> {
  DisplayCheck() : Check({"display", "Display", "colours in order, smooth gradients, a sharp grid, no flicker", Verdict::Yours}) {}
  uint8_t pattern = 0;
  void start(Suite& s) override {
    s.detail(*this, "pixel clock %lu MHz, bounce %u lines", static_cast<unsigned long>(hw.display->panel.pclkHz / 1000000),
             hw.display->panel.bounceLines);
  }
  uint8_t actions() const override { return 2; }
  const char* actionLabel(uint8_t i) const override { return i ? "Clock" : "Next"; }
  void action(Suite& s, uint8_t i) override {
    if (i == 0) {
      ++pattern;
      return;
    }
    // the next pixel clock, kept, and a restart: 8, 12, 16 MHz
    const uint8_t now = static_cast<uint8_t>(hw.display->panel.pclkHz / 1000000);
    const uint8_t next = now >= 16 ? 8 : now + 4;
    hw.prefs->putUChar("pclk", next);
    s.print("voxcell display: restarting with a %u MHz pixel clock", next);
    delay(200);
    ESP.restart();
  }
  uint16_t frameMs() const override { return 1000; }
  void draw(Suite&, Gfx& g, const Rect& v, uint32_t) override {
    switch (pattern % 3) {
      case 0: {
        // white yellow cyan green magenta red blue black: a swap of red and blue, or of bytes, shows here
        static const uint16_t bars[] = {0xFFFF, 0xFFE0, 0x07FF, 0x07E0, 0xF81F, 0xF800, 0x001F, 0x0000};
        for (int i = 0; i < 8; ++i) g.fillRect(v.x + i * v.w / 8, v.y, v.w / 8 + 1, v.h, bars[i]);
        break;
      }
      case 1:
        for (int x = 0; x < v.w; ++x) {
          const uint8_t c = static_cast<uint8_t>(x * 255 / (v.w - 1));
          g.drawFastVLine(v.x + x, v.y, v.h / 4, lgfx::color565(c, 0, 0));
          g.drawFastVLine(v.x + x, v.y + v.h / 4, v.h / 4, lgfx::color565(0, c, 0));
          g.drawFastVLine(v.x + x, v.y + v.h / 2, v.h / 4, lgfx::color565(0, 0, c));
          g.drawFastVLine(v.x + x, v.y + 3 * v.h / 4, v.h / 4, lgfx::color565(c, c, c));
        }
        break;
      default:
        g.fillRect(v.x, v.y, v.w, v.h, pal::BG);
        for (int x = 0; x < v.w; x += 10) g.drawFastVLine(v.x + x, v.y, v.h, x % 50 ? pal::DIM : pal::TEXT);
        for (int y = 0; y < v.h; y += 10) g.drawFastHLine(v.x, v.y + y, v.w, y % 50 ? pal::DIM : pal::TEXT);
        break;
    }
  }
};

// The backlight's PWM frequency and its dimming range, found by hand: a frequency from the button,
// then a finger held on the panel dims it to where it lies (left dark, right full); letting go sets
// it full again, so the screen is never left dark. The frequency chosen is kept (prefs "blhz").
struct BacklightCheck : Check<Gfx> {
  BacklightCheck() : Check({"backlight", "Backlight", "a frequency whose drag dims it evenly, with no whine or flicker", Verdict::Yours}) {}
  static constexpr uint32_t HZ[] = {20000, 10000, 5000, 2000, 1000, 500, 250};
  static constexpr uint8_t COUNT = sizeof(HZ) / sizeof(HZ[0]);
  uint8_t at = 0;
  uint16_t level = 1023, lastHeld = 1023;
  bool dragging = false;  // a touch that began on the panel: the tap that opened the check never moves it
  void start(Suite&) override {
    const uint32_t hz = hw.prefs->getUInt("blhz", board::BL_HZ);
    for (uint8_t i = 0; i < COUNT; ++i)
      if (HZ[i] == hz) at = i;
  }
  void open(Suite& s) override { full(), say(s); }
  void close(Suite&) override { full(); }
  void full() { board::backlight(level = 1023), dragging = false; }
  void say(Suite& s) {
    s.detail(*this, "%lu Hz: let go at duty %u of 1023", static_cast<unsigned long>(HZ[at]), lastHeld);
  }
  uint8_t actions() const override { return 1; }
  const char* actionLabel(uint8_t) const override { return "Frequency"; }
  void action(Suite& s, uint8_t) override {
    at = static_cast<uint8_t>((at + 1) % COUNT);
    board::backlightFrequency(HZ[at]);
    hw.prefs->putUInt("blhz", HZ[at]);
    full();
    say(s);
  }
  void touch(Suite& s, int x, int, bool pressed) override {
    if (pressed) dragging = true;
    if (!dragging) return;
    const int w = s.layout().panel.w;
    level = static_cast<uint16_t>(x <= 0 ? 0 : x >= w ? 1023 : static_cast<long>(x) * 1023 / w);
    lastHeld = level;
    board::backlight(level);
  }
  void poll(Suite& s, uint32_t) override {
    if (!dragging || hw.fingerCount > 0) return;
    full();  // let go: full again, and the duty it was let go at said
    say(s);
  }
  uint16_t frameMs() const override { return 100; }
  void draw(Suite&, Gfx& g, const Rect& v, uint32_t) override {
    g.setTextColor(pal::MUTED, pal::SURFACE);
    g.drawString("hold a finger here and drag: left dark, right full;", v.x, v.y);
    g.drawString("let go where it just goes dark, read the duty;", v.x, v.y + LINE);
    g.drawString("Frequency tries the next (kept); listen for whine", v.x, v.y + 2 * LINE);
    const int y = v.y + 4 * LINE, h = 40;
    g.drawRect(v.x, y, v.w, h, pal::BORDER);
    g.fillRect(v.x + 1, y + 1, (v.w - 2) * lastHeld / 1023, h - 2, pal::AMBER);
  }
};

struct TouchCheck : Check<Gfx> {
  TouchCheck() : Check({"touch", "Touch", "up to five fingers at once, each followed by its ring", Verdict::Auto}) {}
  mc::in::Gt911* chip = nullptr;
  void start(Suite& s) override {
    if (!chip || !chip->found()) s.set(*this, Status::Fail, "no GT911 at 0x5D or 0x14");
    else s.detail(*this, "GT%s at 0x%02X", chip->product(), chip->address());
  }
  void open(Suite&) override { hw.mostFingers = 0; }
  void poll(Suite& s, uint32_t) override {
    if (!s.isOpen(*this) || hw.fingerCount <= hw.mostFingers) return;
    hw.mostFingers = hw.fingerCount;
    s.detail(*this, "%d fingers at once", hw.mostFingers);
    if (hw.mostFingers >= 3 && s.status(*this) != Status::Pass) {
      char d[64];
      std::snprintf(d, sizeof(d), "%d fingers at once", hw.mostFingers);
      s.set(*this, Status::Pass, d);
    }
  }
  uint16_t frameMs() const override { return 40; }
  void draw(Suite& s, Gfx& g, const Rect& v, uint32_t) override {
    static const uint16_t ring[5] = {pal::CYAN, pal::AMBER, pal::MAGENTA, pal::GREEN, pal::VIOLET};
    g.setTextColor(pal::MUTED, pal::SURFACE);
    g.drawString("put up to five fingers down and move them", v.x, v.y);
    (void)s;
    for (int i = 0; i < hw.fingerCount; ++i) {  // the panel is drawn on the display itself: screen coordinates
      const int x = hw.fingers[i].x, y = hw.fingers[i].y;
      if (y < v.y + LINE || y > v.y + v.h) continue;
      const uint16_t c = ring[hw.fingers[i].id % 5];
      g.drawCircle(x, y, 28, c);
      g.drawCircle(x, y, 29, c);
      char id[4];
      std::snprintf(id, sizeof(id), "%u", hw.fingers[i].id);
      g.setTextColor(c, pal::SURFACE);
      g.drawString(id, x + 34, y - 8);
    }
  }
};

struct SoundCheck : Check<Gfx> {
  SoundCheck() : Check({"sound", "Sound out", "a pad over I2S: speaker (R21-R23) or a DAC on H1 (R25-R27)", Verdict::Yours}) {}
  void open(Suite& s) override {
    if (!audio.begin()) {
      failI2s(s, *this);
      return;
    }
    audio.play(8);
    say(s);
  }
  void close(Suite&) override { audio.playing = false; }
  void say(Suite& s) {
    static const char* const SIDES[3] = {"both sides", "left only", "right only"};
    s.detail(*this, "%s, 8 voices, 48 kHz, volume %u%%", audio.playing ? SIDES[audio.side] : "stopped", audio.gainPct);
  }
  uint8_t actions() const override { return 2; }
  const char* actionLabel(uint8_t i) const override { return i ? "Side" : (audio.playing ? "Stop" : "Play"); }
  void action(Suite& s, uint8_t i) override {
    if (i == 0) {
      if (audio.playing) audio.playing = false;
      else audio.play(8);
      s.buttonsChanged();
    } else {
      audio.side = static_cast<uint8_t>((audio.side + 1) % 3);
    }
    say(s);
  }
  // a drag sets the volume
  void touch(Suite& s, int x, int, bool) override {
    const int w = s.layout().panel.w;
    audio.gainPct = static_cast<uint8_t>(x <= 0 ? 0 : x >= w ? 100 : x * 100 / w);
    say(s);
  }
  uint16_t frameMs() const override { return 250; }
  void draw(Suite&, Gfx& g, const Rect& v, uint32_t) override {
    char l[96];
    g.setTextColor(pal::MUTED, pal::SURFACE);
    g.drawString("the NS4168 plays the right side only;", v.x, v.y);
    g.drawString("H1: BCK IO1, WS IO2, DIN IO40, 5V, GND", v.x, v.y + LINE);
    g.drawString("drag across to set the volume", v.x, v.y + 2 * LINE);
    g.setTextColor(pal::TEXT, pal::SURFACE);
    std::snprintf(l, sizeof(l), "render %lu us avg, %lu max of %lu a block", static_cast<unsigned long>(audio.renderUsAvg),
                  static_cast<unsigned long>(audio.renderUsMax), static_cast<unsigned long>(Audio::BLOCK_US));
    g.drawString(l, v.x, v.y + 4 * LINE);
    std::snprintf(l, sizeof(l), "underruns %lu", static_cast<unsigned long>(audio.out.underruns()));
    g.drawString(l, v.x, v.y + 5 * LINE);
  }
};

// How many pad voices and how much reverb render in time: timed on core 1, in the audio task.
struct BudgetCheck : Check<Gfx> {
  BudgetCheck() : Check({"budget", "Synth budget", "pad voices that fit half a core at 48 kHz, with the reverb", Verdict::Auto}) {}
  bool waiting = false;
  void open(Suite& s) override { measure(s); }
  uint8_t actions() const override { return 1; }
  const char* actionLabel(uint8_t) const override { return "Measure"; }
  void action(Suite& s, uint8_t) override { measure(s); }
  void measure(Suite& s) {
    if (!audio.begin()) {
      failI2s(s, *this);
      return;
    }
    audio.playing = false;
    audio.benchDone = false;
    audio.benchAsked = true;
    waiting = true;
    s.detail(*this, "measuring, about 2 s");
  }
  void poll(Suite& s, uint32_t) override {
    if (!waiting || !audio.benchDone) return;
    waiting = false;
    const float voice = audio.benchVoiceUs / 1e6f, reverb = audio.benchReverbUs / 1e6f;  // of a core
    const int fit = voice > 0 ? static_cast<int>((0.5f - reverb) / voice) : 0;
    char d[96];
    std::snprintf(d, sizeof(d), "a voice %.1f%% of a core, upsampler+reverb %.1f%%: %d voices with them in 50%%",
                  voice * 100, reverb * 100, fit);
    s.set(*this, fit >= 12 ? Status::Pass : Status::Fail, d);  // the concept's pad wants 12
  }
  void draw(Suite&, Gfx& g, const Rect& v, uint32_t) override {
    g.setTextColor(pal::MUTED, pal::SURFACE);
    g.drawString("a voice: 3 band-limited saws, a filter, an envelope, at 24 kHz", v.x, v.y);
    char l[64];
    std::snprintf(l, sizeof(l), "the reverb: 4 lines, 4 all-passes, %u KB", static_cast<unsigned>(bench::Reverb::bytes() >> 10));
    g.drawString(l, v.x, v.y + LINE);
    g.drawString("vox-cell's pad wants 12 voices", v.x, v.y + 2 * LINE);
  }
};

// cells' renderer on the device: the seed's heaviest instruments (cells_instruments.h), each read from its bytecode,
// parsed, pressed and rendered by microcell's cells library (lib/microcell_core/src/microcell/cells/, proven against
// cells' own renders on the computer by tools/cells_vectors), timed on core 1. Their tables are built on core 0 the
// first time, a second or two.
struct CellsCheck : Check<Gfx> {
  CellsCheck() : Check({"cells", "Cells note", "notes of the heaviest seed instrument that fit half a core at 48 kHz", Verdict::Auto}) {}
  bool waiting = false;
  void open(Suite& s) override { measure(s); }
  uint8_t actions() const override { return 1; }
  const char* actionLabel(uint8_t) const override { return "Measure"; }
  void action(Suite& s, uint8_t) override { measure(s); }
  void measure(Suite& s) {
    if (!audio.begin()) {
      failI2s(s, *this);
      return;
    }
    audio.playing = false;
    audio.cellsDone = false;
    audio.cellsAsked = true;
    waiting = true;
    s.detail(*this, "building the tables and measuring, up to a minute the first time");
  }
  void poll(Suite& s, uint32_t) override {
    if (!waiting || !audio.cellsDone) return;
    waiting = false;
    if (audio.cellsError[0]) {
      s.set(*this, Status::Fail, audio.cellsError);
      return;
    }
    // each instrument: a note, and its voice's own work; notes that fit half a core, as eight-note voices
    int worst = -1, worstFit = 0;
    // (the detail holds 95 characters: each instrument by its first four letters, a note's and its voice's share of
    // a core in %; then how much of the library's hot memory went to internal RAM and how much to PSRAM)
    char each[80] = "";
    size_t used = 0;
    for (int i = 0; i < audio.cellsCount; ++i) {
      const float one = audio.cells[i].us[0] / 1e6f, eight = audio.cells[i].us[1] / 1e6f;  // of a core
      const float note = (eight - one) / 7, voice = std::max(0.0f, one - note);
      const int fit = note > 0 ? static_cast<int>(0.5f / (note + voice / 8)) : 0;
      if (worst < 0 || fit < worstFit) worst = i, worstFit = fit;
      used += std::snprintf(each + used, sizeof(each) - std::min(used, sizeof(each)), " %.4s %.1f/%.1f", cells_instruments::ALL[i].id, note * 100, voice * 100);
      used = std::min(used, sizeof(each) - 1);
    }
    char d[96];
    std::snprintf(d, sizeof(d), "%d notes of %.12s; %%:%s; hot %uK int %uK ps", worstFit, worst < 0 ? "none" : cells_instruments::ALL[worst].id, each,
                  static_cast<unsigned>(cellsHotInternal / 1024), static_cast<unsigned>(cellsHotPsram / 1024));
    s.set(*this, worst >= 0 && worstFit >= 24 ? Status::Pass : Status::Fail, d);  // a pad's 12 voices, twice over
  }
  void draw(Suite&, Gfx& g, const Rect& v, uint32_t) override {
    g.setTextColor(pal::MUTED, pal::SURFACE);
    g.drawString("the seed's heaviest instruments, read from", v.x, v.y);
    g.drawString("their bytecode and played by microcell's cells", v.x, v.y + LINE);
    g.drawString("library (bit-exact with cells on the computer)", v.x, v.y + 2 * LINE);
    g.drawString("passes at 24 notes in half a core", v.x, v.y + 3 * LINE);
  }
};

// The Game of Life as vox-cell would draw it (15-pixel cells, glow fading in and out, only the cells
// that changed drawn again) and a full frame filled, both timed.
struct FramesCheck : Check<Gfx> {
  FramesCheck() : Check({"frames", "Frames", "the Game of Life at 30 frames a second or more", Verdict::Auto}) {}
  bool direct() const override { return true; }  // draws on the frame itself, timed as vox-cell will
  static constexpr int CELL = 15, COLS = 32, ROWS = 20;
  Life<COLS, ROWS> life;
  uint32_t rng = 0x9E3779B9u;
  Rect area;  // where the cells are drawn, on the display
  bool ready = false, timedFull = false;
  uint32_t lastStep = 0, lastReport = 0, frames = 0, drawUs = 0, fullUs = 0;
  uint16_t colours[Life<COLS, ROWS>::COLOURS][16];  // each colour at 16 glow levels, over the surface

  void start(Suite&) override {
    for (int c = 0; c < Life<COLS, ROWS>::COLOURS; ++c)
      for (int k = 0; k < 16; ++k) {
        const uint32_t rgb = LIFE_PALETTE[c];
        const int r = ((rgb >> 16) & 0xFF) * k / 15, gg = ((rgb >> 8) & 0xFF) * k / 15, b = (rgb & 0xFF) * k / 15;
        colours[c][k] = lgfx::color565(16 + r * 239 / 255, 20 + gg * 235 / 255, 24 + b * 231 / 255);
      }
  }
  void open(Suite&) override {
    life.seed(rng, 18);
    ready = timedFull = false;
    frames = drawUs = 0;
    lastReport = lastStep = millis();
  }
  uint16_t frameMs() const override { return 60000; }  // the panel's text once; the cells are drawn by poll()
  void draw(Suite& s, Gfx& g, const Rect& v, uint32_t) override {
    if (!timedFull) {
      // a full frame first, timed: the whole screen filled twice; then everything drawn again
      timedFull = true;
      const int64_t t0 = esp_timer_get_time();
      hw.display->fillScreen(pal::BG);
      hw.display->fillScreen(pal::SURFACE);
      fullUs = static_cast<uint32_t>((esp_timer_get_time() - t0) / 2);
      s.invalidate();
      return;
    }
    const Rect& p = s.layout().panel;  // drawn on the display itself: screen coordinates
    area = {p.x + (p.w - COLS * CELL) / 2, v.y + LINE, COLS * CELL, ROWS * CELL};
    if (area.y + area.h > p.y + p.h) area.h = (p.y + p.h - area.y) / CELL * CELL;
    g.setTextColor(pal::MUTED, pal::SURFACE);
    g.drawString("measuring; a finger drops cells", v.x, v.y);
    ready = true;
  }
  void poll(Suite& s, uint32_t now) override {
    if (!s.isOpen(*this) || !ready) return;
    const int64_t t0 = esp_timer_get_time();
    if (now - lastStep >= 240) {
      lastStep = now;
      if (life.step() < COLS * ROWS / 25) life.seed(rng, 18);
    }
    for (int i = 0; i < hw.fingerCount; ++i) {
      const int x = hw.fingers[i].x - area.x, y = hw.fingers[i].y - area.y;
      if (x >= 0 && y >= 0 && x < area.w && y < area.h) life.paint(x / CELL, y / CELL, hw.fingers[i].id, rng);
    }
    life.fade(36);
    Gfx& d = *hw.display;
    d.startWrite();
    for (int i = 0; i < COLS * ROWS; ++i) {
      if (!life.changed[i]) continue;
      const int x = area.x + (i % COLS) * CELL, y = area.y + (i / COLS) * CELL;
      if (y + CELL > area.y + area.h) continue;
      d.fillRect(x + 2, y + 2, CELL - 4, CELL - 4, colours[life.hue[i]][life.glow[i] >> 4]);
    }
    d.endWrite();
    drawUs += static_cast<uint32_t>(esp_timer_get_time() - t0);
    ++frames;
    if (now - lastReport >= 2000) {
      const float fps = frames * 1000.0f / (now - lastReport);
      char l[96];
      std::snprintf(l, sizeof(l), "life %.0f fps, %lu us a frame drawing; a full frame %lu us", fps,
                    static_cast<unsigned long>(frames ? drawUs / frames : 0), static_cast<unsigned long>(fullUs));
      s.set(*this, fps >= 30 ? Status::Pass : Status::Fail, l);
      d.setFont(&fonts::Font2);
      d.setTextDatum(0);
      d.setTextColor(pal::TEXT, pal::SURFACE);
      d.fillRect(area.x, area.y - LINE, area.w, LINE - 2, pal::SURFACE);
      d.drawString(l, area.x, area.y - LINE);
      frames = drawUs = 0;
      lastReport = now;
    }
  }
};

// The sound kept whole while everything else works: the pad playing, the screen redrawn in full as
// fast as it goes, and on request the flash written and the radio scanning. Underruns are DMA
// buffers sent as silence because the audio task was late.
struct SteadyCheck : Check<Gfx> {
  SteadyCheck() : Check({"steady", "Steady sound", "no dropout in 10 s of full redraws, flash writes and Wi-Fi", Verdict::Auto}) {}
  bool direct() const override { return true; }  // draws on the frame itself, timed as vox-cell will
  uint32_t since = 0, startUnder = 0, frames = 0, flashWrites = 0;
  bool running = false, flash = false, radio = false;
  void open(Suite& s) override { begin(s); }
  void close(Suite&) override {
    running = false;
    audio.playing = false;
  }
  void begin(Suite& s) {
    if (!audio.begin()) {
      failI2s(s, *this);
      return;
    }
    audio.play(12);
    delay(50);
    audio.worstEver = 0;
    startUnder = audio.out.underruns();
    since = millis();
    frames = flashWrites = 0;
    running = true;
    s.detail(*this, "running 10 s%s%s", flash ? ", writing flash" : "", radio ? ", Wi-Fi scanning" : "");
  }
  uint8_t actions() const override { return 2; }
  const char* actionLabel(uint8_t i) const override { return i ? "+ Wi-Fi" : "+ Flash"; }
  void action(Suite& s, uint8_t i) override {
    if (i == 0) flash = true;
    else {
      radio = true;
      WiFi.mode(WIFI_STA);
      WiFi.scanNetworks(true);
    }
    begin(s);
  }
  void poll(Suite& s, uint32_t now) override {
    if (!running || !s.isOpen(*this)) return;
    // the hard case for the panel: the lower part of the screen written in full, every loop
    const Rect& p = s.layout().panel;
    const int y0 = p.y + 6 * LINE;
    hw.display->fillRect(0, y0, board::W, p.y + p.h - y0, frames & 1 ? pal::MAGENTA : pal::CYAN);
    ++frames;
    if (flash && frames % 10 == 0) hw.prefs->putUInt("steady", frames), ++flashWrites;
    if (now - since < 10000) return;
    running = false;
    audio.playing = false;
    if (radio) {
      WiFi.scanDelete();
      WiFi.mode(WIFI_OFF);
    }
    const uint32_t under = audio.out.underruns() - startUnder;
    char d[96];
    std::snprintf(d, sizeof(d), "%lu underruns, worst block %lu us of %lu; %lu redraws, %lu flash writes%s",
                  static_cast<unsigned long>(under), static_cast<unsigned long>(audio.worstEver),
                  static_cast<unsigned long>(Audio::BLOCK_US), static_cast<unsigned long>(frames),
                  static_cast<unsigned long>(flashWrites), radio ? ", Wi-Fi on" : "");
    s.set(*this, under == 0 ? Status::Pass : Status::Fail, d);
    flash = radio = false;
  }
  uint16_t frameMs() const override { return 500; }
  void draw(Suite&, Gfx& g, const Rect& v, uint32_t) override {
    char l[80];
    g.setTextColor(pal::TEXT, pal::SURFACE);
    std::snprintf(l, sizeof(l), "12 voices with the reverb; render %lu us avg, %lu max",
                  static_cast<unsigned long>(audio.renderUsAvg), static_cast<unsigned long>(audio.renderUsMax));
    g.drawString(l, v.x, v.y);
    g.setTextColor(pal::MUTED, pal::SURFACE);
    g.drawString("+ Flash and + Wi-Fi run it again with them", v.x, v.y + LINE);
  }
};

struct SdCheck : Check<Gfx> {
  SdCheck() : Check({"sd", "microSD", "a card mounts, 256 KB written and read back, timed", Verdict::Auto}) {}
  SPIClass spi{FSPI};
  void start(Suite& s) override { test(s); }
  uint8_t actions() const override { return 1; }
  const char* actionLabel(uint8_t) const override { return "Again"; }
  void action(Suite& s, uint8_t) override { test(s); }
  void test(Suite& s) {
    SD.end();
    spi.begin(board::SD_SCK, board::SD_MISO, board::SD_MOSI, board::SD_CS);
    if (!SD.begin(board::SD_CS, spi, 10000000)) {
      s.set(*this, Status::Skipped, "no card, or it didn't mount (FAT32)");
      return;
    }
    static uint8_t block[4096];
    File f = SD.open("/voxcell-test.bin", FILE_WRITE);
    bool ok = f;
    int64_t t0 = esp_timer_get_time();
    for (int i = 0; ok && i < 64; ++i) {
      for (int k = 0; k < 4096; ++k) block[k] = static_cast<uint8_t>(i * 7 + k);
      ok = f.write(block, sizeof(block)) == sizeof(block);
    }
    if (f) f.close();
    const int64_t wUs = esp_timer_get_time() - t0;
    t0 = esp_timer_get_time();
    f = SD.open("/voxcell-test.bin", FILE_READ);
    for (int i = 0; ok && i < 64; ++i) {
      ok = f.read(block, sizeof(block)) == sizeof(block);
      for (int k = 0; ok && k < 4096; ++k) ok = block[k] == static_cast<uint8_t>(i * 7 + k);
    }
    if (f) f.close();
    const int64_t rUs = esp_timer_get_time() - t0;
    SD.remove("/voxcell-test.bin");
    char d[96];
    std::snprintf(d, sizeof(d), "%llu MB; write %lu KB/s, read %lu KB/s%s",
                  static_cast<unsigned long long>(SD.cardSize() >> 20),
                  static_cast<unsigned long>(wUs ? 256000000LL / wUs : 0),
                  static_cast<unsigned long>(rUs ? 256000000LL / rUs : 0), ok ? "" : ", read back FAILED");
    s.set(*this, ok ? Status::Pass : Status::Fail, d);
  }
};

// DIN MIDI on UART0 (header H1 pins 4 RXD and 6 TXD, or P1), at 31250 baud while the check runs: the
// serial report pauses meanwhile. A wire from TXD to RXD loops it back; a MIDI interface or keyboard
// on its in shows what it sends.
struct MidiCheck : Check<Gfx> {
  MidiCheck() : Check({"midi", "MIDI on H1", "UART0 at 31250: a loop from TXD to RXD, or a keyboard", Verdict::Auto}) {}
  uint32_t lastSend = 0;
  uint8_t sent = 0, got[3] = {}, gotN = 0;
  uint32_t echoes = 0, received = 0;
  char last[32] = "";
  void close(Suite& s) override { stop(s); }
  uint8_t actions() const override { return 1; }
  const char* actionLabel(uint8_t) const override { return hw.midiMode ? "Stop" : "Start"; }
  void action(Suite& s, uint8_t) override {
    if (hw.midiMode) {
      stop(s);
    } else {
      s.print("voxcell midi: UART0 at 31250 baud until Stop; the report pauses");
      Serial.flush();
      Serial.updateBaudRate(31250);
      hw.midiMode = true;
      echoes = received = 0;
      s.detail(*this, "listening; a note every half second goes out");
    }
    s.buttonsChanged();
  }
  void stop(Suite& s) {
    if (!hw.midiMode) return;
    Serial.flush();
    Serial.updateBaudRate(115200);
    hw.midiMode = false;
    s.print("voxcell midi: back to 115200 baud");
    s.buttonsChanged();
  }
  void poll(Suite& s, uint32_t now) override {
    if (!hw.midiMode) return;
    if (now - lastSend >= 500) {
      lastSend = now;
      sent = static_cast<uint8_t>(60 + (now / 500) % 12);
      const uint8_t on[3] = {0x90, sent, 100}, off[3] = {0x80, sent, 0};
      Serial.write(on, 3);
      Serial.write(off, 3);
    }
    while (Serial.available()) {
      const uint8_t b = static_cast<uint8_t>(Serial.read());
      if (b & 0x80) gotN = 0;
      if (gotN < 3) got[gotN++] = b;
      if (gotN == 3) {
        ++received;
        if ((got[0] & 0xF0) == 0x90 && got[1] == sent) ++echoes;
        std::snprintf(last, sizeof(last), "%02X %02X %02X", got[0], got[1], got[2]);
        gotN = 1;  // running status
      }
    }
    if (echoes >= 3 && s.status(*this) != Status::Pass) s.set(*this, Status::Pass, "loop back: our notes came back");
    else if (received >= 3 && echoes == 0 && s.status(*this) != Status::Pass) {
      char d[64];
      std::snprintf(d, sizeof(d), "MIDI in: %s", last);
      s.set(*this, Status::Pass, d);
    }
  }
  uint16_t frameMs() const override { return 250; }
  void draw(Suite&, Gfx& g, const Rect& v, uint32_t) override {
    char l[80];
    g.setTextColor(pal::MUTED, pal::SURFACE);
    g.drawString("a 3.3 V MIDI board on H1: RXD pin 4, TXD pin 6", v.x, v.y);
    g.drawString("unplug MIDI to flash; the console shares UART0", v.x, v.y + LINE);
    g.setTextColor(pal::TEXT, pal::SURFACE);
    std::snprintf(l, sizeof(l), "%s; %lu messages in, %lu ours back; last %s", hw.midiMode ? "on" : "off",
                  static_cast<unsigned long>(received), static_cast<unsigned long>(echoes), last[0] ? last : "-");
    g.drawString(l, v.x, v.y + 3 * LINE);
  }
};

struct WifiCheck : Check<Gfx> {
  WifiCheck() : Check({"wifi", "Wi-Fi", "the radio scans and sees networks", Verdict::Auto}) {}
  bool scanning = false;
  void open(Suite& s) override { scan(s); }
  uint8_t actions() const override { return 1; }
  const char* actionLabel(uint8_t) const override { return "Scan"; }
  void action(Suite& s, uint8_t) override { scan(s); }
  void scan(Suite& s) {
    WiFi.mode(WIFI_STA);
    WiFi.scanNetworks(true);
    scanning = true;
    s.detail(*this, "scanning");
  }
  void poll(Suite& s, uint32_t) override {
    if (!scanning) return;
    const int n = WiFi.scanComplete();
    if (n == WIFI_SCAN_RUNNING) return;
    scanning = false;
    if (n <= 0) {
      s.set(*this, Status::Fail, "no networks seen");
    } else {
      char d[96];
      std::snprintf(d, sizeof(d), "%d networks, strongest %d dBm", n, WiFi.RSSI(0));
      s.set(*this, Status::Pass, d);
    }
    WiFi.scanDelete();
    WiFi.mode(WIFI_OFF);
  }
};

inline ChipCheck chipCheck;
inline DisplayCheck displayCheck;
inline BacklightCheck backlightCheck;
inline TouchCheck touchCheck;
inline SoundCheck soundCheck;
inline BudgetCheck budgetCheck;
inline CellsCheck cellsCheck;
inline FramesCheck framesCheck;
inline SteadyCheck steadyCheck;
inline SdCheck sdCheck;
inline MidiCheck midiCheck;
inline WifiCheck wifiCheck;

inline Check<Gfx>* const CHECKS[] = {&chipCheck,  &displayCheck, &backlightCheck, &touchCheck,
                                     &soundCheck, &budgetCheck,  &cellsCheck,     &framesCheck,    &steadyCheck,
                                     &sdCheck,    &midiCheck,    &wifiCheck};
inline constexpr uint8_t CHECK_COUNT = sizeof(CHECKS) / sizeof(CHECKS[0]);
inline mc::hwtest::CheckState states[CHECK_COUNT];

}  // namespace voxcell
