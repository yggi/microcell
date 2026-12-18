#pragma once
// cellphone's hardware and capabilities test: every part of the classic Cheap Yellow Display the
// groove phone would use, checked one by one on its own screen (mc::hwtest), with a report on the
// USB serial port. Beyond "does it work", three checks measure what the concept depends on: how many
// chip voices render in time (Synth budget), how fast a paletted full-screen sprite reaches the panel
// (Frame rate) and how steady a 1 ms tick stays while the screen redraws (Timing).
#include <Arduino.h>
#include <Preferences.h>
#include <SD.h>
#include <SPI.h>
#include <WiFi.h>
#include <esp_chip_info.h>
#include <esp_timer.h>
#include <freertos/queue.h>

#include <microcell/chip/chip.h>
#include <microcell/hwtest/suite.h>
#include <microcell/in/touch.h>
#include <microcell/in/resistive_touch.h>
#include <microcell/out/audio_dac.h>

#include "board_cyd.h"
#include "display_cyd.h"

namespace cellphone {

using Gfx = lgfx::LovyanGFX;
using mc::hwtest::Check;
using mc::hwtest::CheckDecl;
using mc::hwtest::Rect;
using mc::hwtest::Status;
using mc::hwtest::Verdict;
using Suite = mc::hwtest::Suite<Gfx>;
namespace pal = mc::ui::pal;

// What the checks share, set up by main.cpp
struct Shared {
  cyd::Display* display = nullptr;
  Preferences* prefs = nullptr;
  bool calibrateAsked = false;  // the Touch check asks main.cpp for the calibration screen
  uint32_t spiMHz = 40;          // the panel's SPI write clock (prefs "spi")
};
inline Shared hw;

// ---------------------------------------------------------------------------------------------------
// The sound: one chip rendered on core 1 into the DAC, the phrase the Speaker check plays stepped there

struct Audio {
  mc::chip::Chip chip;
  mc::out::AudioDac out;
  volatile bool started = false, paused = false, playing = false;
  // 64ths: 1/16 to start (x2 was far too loud on the CYD's amplifier, Sebastian's first run, and
  // 1/8 still loud on his second)
  volatile uint8_t gain = 4;
  volatile bool idle = false;  // the DAC off: nothing played for a while (an idle DAC hisses through the amp)
  static constexpr uint32_t IDLE_AFTER = mc::chip::SAMPLE_RATE / 2;  // samples of silence
  volatile uint32_t renderUsAvg = 0, renderUsMax = 0, step = 0;
  uint32_t sampleInStep = 0;
  volatile uint32_t quiet = 0;  // samples since the last one above the noise floor

  // A bar of 16 sixteenths at 120 bpm: a bassline on the melody voice, kick and hat on the rhythm ones.
  static constexpr uint32_t SAMPLES_A_STEP = mc::chip::SAMPLE_RATE / 8;  // a sixteenth at 120 bpm
  static constexpr int8_t BASS[16] = {36, -1, 36, 48, -1, 36, 39, -1, 36, -1, 43, 36, -1, 46, 48, -1};
  static constexpr uint8_t HITS[16] = {1, 0, 2, 0, 1, 0, 2, 0, 1, 0, 2, 1, 0, 0, 2, 2};  // 1 kick, 2 hat

  bool begin() {
    chip.setMelodyVoices(1);
    chip.setMelodyParam(mc::chip::MP_PLAY_MODE, mc::chip::PLAY_MONO);
    if (!out.begin(mc::chip::SAMPLE_RATE, cyd::AUDIO_DAC_CHANNEL)) return false;
    xTaskCreatePinnedToCore(task, "audio", 6144, this, 5, nullptr, 1);
    started = true;
    return true;
  }

  void playPhrase() {
    quiet = 0;
    step = 0;
    sampleInStep = 0;
    playing = true;
  }

  void sequence() {
    if (!playing || sampleInStep) return;
    const uint8_t s = step % 16;
    chip.allNotesOff();
    if (BASS[s] >= 0) chip.noteOn(static_cast<uint8_t>(BASS[s]), 100);
    if (HITS[s] == 1) chip.hit(36, 120);
    if (HITS[s] == 2) chip.hit(42, 80);
    if (++step >= 32) playing = false, chip.allNotesOff();  // two bars
  }

  static void task(void* arg) {
    auto& a = *static_cast<Audio*>(arg);
    int16_t buf[mc::out::AudioDac::BLOCK];
    uint32_t n = 0, acc = 0, peak = 0;
    for (;;) {
      // nothing to play for half a second: the DAC off until the next phrase
      if (!a.playing && a.quiet >= IDLE_AFTER) {
        a.out.stop();
        a.idle = true;
        vTaskDelay(pdMS_TO_TICKS(10));
        continue;
      }
      if (a.out.isStopped()) a.out.start(), a.idle = false;
      if (a.paused) {
        std::memset(buf, 0, sizeof(buf));
      } else {
        const int64_t t0 = esp_timer_get_time();
        size_t done = 0;
        while (done < mc::out::AudioDac::BLOCK) {
          a.sequence();
          size_t k = mc::out::AudioDac::BLOCK - done;
          if (a.playing && k > SAMPLES_A_STEP - a.sampleInStep) k = SAMPLES_A_STEP - a.sampleInStep;
          a.chip.render(buf + done, k);
          done += k;
          if (a.playing) a.sampleInStep = (a.sampleInStep + k) % SAMPLES_A_STEP;
        }
        const uint32_t us = static_cast<uint32_t>(esp_timer_get_time() - t0);
        acc += us;
        if (us > peak) peak = us;
        if (++n == 500) a.renderUsAvg = acc / n, a.renderUsMax = peak, acc = n = peak = 0;
        bool loud = false;
        for (int16_t v : buf) loud |= v > 256 || v < -256;
        a.quiet = loud ? 0 : a.quiet + mc::out::AudioDac::BLOCK;
      }
      a.out.write(buf, mc::out::AudioDac::BLOCK, a.gain);
    }
  }
};
inline Audio audio;

// ---------------------------------------------------------------------------------------------------
// The checks

struct ChipCheck : Check<Gfx> {
  ChipCheck() : Check({"chip", "Chip", "the ESP32, its flash, RAM and this image's slot", Verdict::Auto}) {}
  void start(Suite& s) override {
    esp_chip_info_t ci;
    esp_chip_info(&ci);
    const uint32_t flash = ESP.getFlashChipSize() >> 20;
    char d[96];
    std::snprintf(d, sizeof(d), "ESP32 rev %u.%u, %u cores %u MHz, flash %u MB, PSRAM %u KB, heap %u KB (block %u KB)",
                  ci.revision / 100, ci.revision % 100, ci.cores, static_cast<unsigned>(ESP.getCpuFreqMHz()),
                  static_cast<unsigned>(flash), static_cast<unsigned>(ESP.getPsramSize() >> 10),
                  static_cast<unsigned>(ESP.getFreeHeap() >> 10),
                  static_cast<unsigned>(heap_caps_get_largest_free_block(MALLOC_CAP_8BIT) >> 10));
    s.set(*this, flash >= 4 && ci.cores == 2 ? Status::Pass : Status::Fail, d);
  }
  void draw(Suite&, Gfx& g, const Rect& v, uint32_t) override {
    char l[80];
    std::snprintf(l, sizeof(l), "app %u KB of a %u KB slot", static_cast<unsigned>(ESP.getSketchSize() >> 10),
                  static_cast<unsigned>((ESP.getSketchSize() + ESP.getFreeSketchSpace()) >> 10));
    g.setTextColor(pal::TEXT, pal::SURFACE);
    g.drawString(l, v.x, v.y);
    std::snprintf(l, sizeof(l), "free heap now %u KB", static_cast<unsigned>(ESP.getFreeHeap() >> 10));
    g.drawString(l, v.x, v.y + 14);
  }
};

struct DisplayCheck : Check<Gfx> {
  DisplayCheck() : Check({"display", "Display", "colours, gradients, a sharp grid; the panel type", Verdict::Yours}) {}
  uint8_t pattern = 0;
  char ids[48] = "";
  void start(Suite& s) override {
    // the controller's own words, the bytes as they come (a dummy first): RDDID (0x04; an ST7789
    // answers 85 85 52) and ID4 (0xD3; an ILI9341 answers 00 93 41)
    auto bytes = [](uint32_t v, char* out, size_t cap) {
      std::snprintf(out, cap, "%02X %02X %02X %02X", static_cast<unsigned>(v & 0xFF), static_cast<unsigned>((v >> 8) & 0xFF),
                    static_cast<unsigned>((v >> 16) & 0xFF), static_cast<unsigned>(v >> 24));
    };
    char a[16], b[16];
    bytes(hw.display->panel()->readCommand(0x04, 0, 4), a, sizeof(a));
    bytes(hw.display->panel()->readCommand(0xD3, 0, 4), b, sizeof(b));
    std::snprintf(ids, sizeof(ids), "RDDID %s, ID4 %s", a, b);
    s.detail(*this, "panel %s; %s", cyd::PANEL_NAMES[hw.display->variant()], ids);
  }
  uint8_t actions() const override { return 2; }
  const char* actionLabel(uint8_t i) const override { return i ? "Panel" : "Next"; }
  void action(Suite& s, uint8_t i) override {
    if (i == 0) {
      ++pattern;
      return;
    }
    const uint8_t next = (hw.display->variant() + 1) % cyd::PANEL_VARIANTS;
    hw.prefs->putUChar("panel", next);
    s.print("cellphone display: restarting with panel %s", cyd::PANEL_NAMES[next]);
    delay(200);
    ESP.restart();
  }
  bool direct() const override { return true; }
  uint16_t frameMs() const override { return 1000; }
  void draw(Suite&, Gfx& g, const Rect& v, uint32_t) override {
    switch (pattern % 3) {
      case 0: {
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

struct TouchCheck : Check<Gfx> {
  TouchCheck() : Check({"touch", "Touch", "taps land on three targets in a row; calibrated once", Verdict::Auto}) {}
  int tx = 0, ty = 0, lastX = -1, lastY = -1, hits = 0, misses = 0;
  void newTarget(const Rect& v) {
    tx = 20 + static_cast<int>(esp_random() % static_cast<uint32_t>(v.w - 40));
    ty = 50 + static_cast<int>(esp_random() % static_cast<uint32_t>(v.h > 70 ? v.h - 60 : 10));
  }
  void open(Suite& s) override {
    hits = misses = 0;
    newTarget(s.layout().panel);
  }
  uint8_t actions() const override { return 1; }
  const char* actionLabel(uint8_t) const override { return "Calibrate"; }
  void action(Suite&, uint8_t) override { hw.calibrateAsked = true; }
  void touch(Suite& s, int x, int y, bool first) override {
    lastX = x, lastY = y;
    if (!first) return;
    const int dx = x - tx, dy = y - ty;
    if (dx * dx + dy * dy <= 12 * 12) ++hits;
    else ++misses;
    s.detail(*this, "%d on target, %d off; last %d px away", hits, misses,
             static_cast<int>(std::sqrt(static_cast<float>(dx * dx + dy * dy))));
    if (hits >= 3 && s.status(*this) != Status::Pass) s.set(*this, Status::Pass, nullptr);
    newTarget(s.layout().panel);
  }
  uint16_t frameMs() const override { return 50; }
  void draw(Suite&, Gfx& g, const Rect&, uint32_t) override {
    g.drawCircle(tx, ty, 12, pal::CYAN);
    g.drawFastHLine(tx - 16, ty, 33, pal::CYAN);
    g.drawFastVLine(tx, ty - 16, 33, pal::CYAN);
    if (lastX >= 0) g.fillCircle(lastX, lastY, 3, pal::AMBER);
  }
};

struct SpeakerCheck : Check<Gfx> {
  SpeakerCheck() : Check({"speaker", "Speaker", "the chip synth through the DAC on GPIO26 and the amplifier", Verdict::Yours}) {}
  void open(Suite& s) override {
    if (!audio.started && !audio.begin()) s.set(*this, Status::Fail, "the DAC didn't start");
    else play(s);
  }
  void play(Suite& s) {
    audio.playPhrase();
    if (audio.gain >= 64) s.detail(*this, "two bars at 32 kHz, volume x%u", audio.gain / 64);
    else s.detail(*this, "two bars at 32 kHz, volume 1/%u", 64 / audio.gain);
  }
  uint8_t actions() const override { return 2; }
  const char* actionLabel(uint8_t i) const override { return i ? "Volume" : "Play"; }
  void action(Suite& s, uint8_t i) override {
    if (i == 1) audio.gain = audio.gain >= 128 ? 1 : audio.gain * 2;  // 1/64 up to x2 in doublings
    play(s);
  }
  void draw(Suite&, Gfx& g, const Rect& v, uint32_t) override {
    char l[80];
    std::snprintf(l, sizeof(l), "render %lu us avg, %lu max of 2000 a block", static_cast<unsigned long>(audio.renderUsAvg),
                  static_cast<unsigned long>(audio.renderUsMax));
    g.setTextColor(pal::TEXT, pal::SURFACE);
    g.drawString(l, v.x, v.y);
    g.drawString(audio.playing ? "playing" : audio.idle ? "DAC off while silent" : "Play again; Volume steps", v.x, v.y + 14);
  }
};

// How many chips (4 voices each) render in time: one chip, all four voices sounding, timed for a
// second of audio; the audio task paused meanwhile so it doesn't count twice.
struct BudgetCheck : Check<Gfx> {
  BudgetCheck() : Check({"budget", "Synth budget", "chip voices that render in time, at 32, 22 and 16 kHz", Verdict::Auto}) {}
  bool asked = true;
  float load = 0;  // of one core, one chip at 32 kHz
  void open(Suite&) override { asked = true; }
  uint8_t actions() const override { return 1; }
  const char* actionLabel(uint8_t) const override { return "Measure"; }
  void action(Suite&, uint8_t) override { asked = true; }
  static uint32_t fit(float load, uint32_t hz) {  // chips in 60 % of a core
    const float l = load * static_cast<float>(hz) / mc::chip::SAMPLE_RATE;
    return l > 0 ? static_cast<uint32_t>(0.6f / l) : 0;
  }
  void poll(Suite& s, uint32_t) override {
    if (!asked || !s.isOpen(*this)) return;
    asked = false;
    audio.paused = true;
    delay(5);
    static mc::chip::Chip c;  // static: its echo and state are a few KB, too much for the loop's stack
    c.reset();
    c.setMelodyVoices(2);
    c.setMelodyParam(mc::chip::MP_FILTER, mc::chip::FILTER_LP);
    c.setMelodyParam(mc::chip::MP_ARP, 3);
    c.noteOn(48, 100);
    c.noteOn(55, 100);
    int16_t buf[64];
    const int64_t t0 = esp_timer_get_time();
    for (uint32_t i = 0; i < mc::chip::SAMPLE_RATE / 64; ++i) {
      if (i % 64 == 0) c.hit(36, 110), c.hit(42, 90);  // both rhythm voices busy
      c.render(buf, 64);
    }
    const int64_t us = esp_timer_get_time() - t0;
    audio.paused = false;
    load = static_cast<float>(us) / 1e6f;
    const uint32_t v32 = 4 * fit(load, 32000), v22 = 4 * fit(load, 22050), v16 = 4 * fit(load, 16000);
    char d[96];
    std::snprintf(d, sizeof(d), "a chip takes %.1f%% of a core; voices in 60%%: %lu at 32k, %lu at 22k, %lu at 16k",
                  load * 100, static_cast<unsigned long>(v32), static_cast<unsigned long>(v22),
                  static_cast<unsigned long>(v16));
    // the groove phone's concept wants 10 voices (five apps)
    s.set(*this, v32 >= 10 || v22 >= 10 ? Status::Pass : Status::Fail, d);
  }
  void draw(Suite&, Gfx& g, const Rect& v, uint32_t) override {
    g.setTextColor(pal::MUTED, pal::SURFACE);
    g.drawString("the groove phone wants 10 voices (five apps)", v.x, v.y);
  }
};

// A 4-bit paletted sprite the size of the screen (the groove phone's frame), pushed through the panel
// rect: its time per pixel says what a full frame would take.
struct FrameCheck : Check<Gfx> {
  FrameCheck() : Check({"frames", "Frame rate", "a full-screen sprite (4 or 8 bits) reaches the panel fast", Verdict::Auto}) {}
  lgfx::LGFX_Sprite* sprite = nullptr;
  uint8_t depth = 4;
  uint8_t actions() const override { return 1; }
  const char* actionLabel(uint8_t) const override { return depth == 4 ? "8 bit" : "4 bit"; }
  void action(Suite& s, uint8_t) override {
    close(s);
    depth = depth == 4 ? 8 : 4;
    s.set(*this, Status::Running, "");
    open(s);
  }
  uint32_t frames = 0;
  int64_t pushUs = 0;
  uint32_t pixels = 0;
  void open(Suite& s) override {
    frames = 0, pushUs = 0;
    const size_t block = heap_caps_get_largest_free_block(MALLOC_CAP_8BIT);
    sprite = new lgfx::LGFX_Sprite(hw.display);
    sprite->setColorDepth(depth);
    if (!sprite->createSprite(cyd::W, cyd::H)) {
      s.set(*this, Status::Fail, depth == 4 ? "no room for a 38 KB sprite" : "no room for a 77 KB sprite");
      s.print("cellphone frames: largest block %u bytes", static_cast<unsigned>(block));
      delete sprite;
      sprite = nullptr;
      return;
    }
    if (depth == 4)
      for (uint8_t i = 0; i < 16; ++i) sprite->setPaletteColor(i, lgfx::color888(i * 16, 255 - i * 12, (i * 53) & 255));
  }
  void close(Suite&) override {
    if (sprite) sprite->deleteSprite(), delete sprite, sprite = nullptr;
  }
  bool direct() const override { return true; }
  uint16_t frameMs() const override { return 0; }
  void draw(Suite& s, Gfx& g, const Rect& v, uint32_t now) override {
    if (!sprite) return;
    // A palette index at 4 bits; at 8 an RGB888 value the sprite turns into its RGB332 (an int would
    // be taken as RGB565: shades of blue, Sebastian's second run)
    for (int i = 0; i < 16; ++i) {
      const int x = (i * 20 + now / 8) % cyd::W;
      if (depth == 4) sprite->fillRect(x, 0, 20, cyd::H, static_cast<uint8_t>(i));
      else sprite->fillRect(x, 0, 20, cyd::H, static_cast<uint32_t>(lgfx::color888(i * 16, 255 - i * 12, (i * 53) & 255)));
    }
    hw.display->setClipRect(v.x, v.y, v.w, v.h);
    const int64_t t0 = esp_timer_get_time();
    sprite->pushSprite(0, 0);
    pushUs += esp_timer_get_time() - t0;
    hw.display->clearClipRect();
    pixels = static_cast<uint32_t>(v.w * v.h);
    if (++frames % 30 == 0) {
      const float usFull = static_cast<float>(pushUs) / frames * (cyd::W * cyd::H) / pixels;
      const float fps = 1e6f / usFull;
      char d[96];
      std::snprintf(d, sizeof(d), "%u bit, SPI %lu MHz: full frame %.1f ms, %.0f fps; heap left %u KB", depth,
                    static_cast<unsigned long>(hw.spiMHz), usFull / 1000, fps,
                    static_cast<unsigned>(ESP.getFreeHeap() >> 10));
      if (frames >= 60) s.set(*this, fps >= 25 ? Status::Pass : Status::Fail, d);
      else s.detail(*this, "%s", d);
    }
    (void)g;
  }
};

struct TimingCheck : Check<Gfx> {
  TimingCheck() : Check({"timing", "Timing", "a 1 ms tick keeps time while the screen redraws", Verdict::Auto}) {}
  esp_timer_handle_t timer = nullptr;
  int64_t since = 0;
  inline static mc::hwtest::JitterMeter jitter;
  static void onTick(void*) { jitter.tick(esp_timer_get_time()); }
  void start(Suite&) override {
    esp_timer_create_args_t a = {};
    a.callback = onTick;
    a.name = "tick";
    esp_timer_create(&a, &timer);
    jitter.reset(1000);
    esp_timer_start_periodic(timer, 1000);
  }
  void open(Suite&) override { restart(); }
  void restart() {
    jitter.reset(1000);
    since = esp_timer_get_time();
  }
  uint8_t actions() const override { return 1; }
  const char* actionLabel(uint8_t) const override { return "Restart"; }
  void action(Suite& s, uint8_t) override {
    restart();
    s.set(*this, Status::Running, nullptr);
  }
  void poll(Suite& s, uint32_t) override {
    if (!s.isOpen(*this)) return;
    const bool done = esp_timer_get_time() - since > 10000000;
    char d[96];
    std::snprintf(d, sizeof(d), "worst %lu us, mean %lu us over %lu ticks%s", static_cast<unsigned long>(jitter.worstUs()),
                  static_cast<unsigned long>(jitter.meanUs()), static_cast<unsigned long>(jitter.ticks()),
                  audio.started ? ", audio running" : "");
    if (done && s.status(*this) == Status::Running) s.set(*this, jitter.worstUs() < 500 ? Status::Pass : Status::Fail, d);
    else s.detail(*this, "%s", d);
  }
  uint16_t frameMs() const override { return 0; }  // the load: a redraw every loop
  void draw(Suite&, Gfx& g, const Rect& v, uint32_t now) override {
    for (int i = 0; i < 16; ++i) g.fillRect(v.x + i * v.w / 16, v.y, v.w / 16, v.h, (i + now / 100) % 2 ? pal::DIM : pal::BG);
    g.drawFastVLine(v.x + static_cast<int>((now / 4) % v.w), v.y, v.h, pal::CYAN);
  }
};

struct LedCheck : Check<Gfx> {
  LedCheck() : Check({"led", "RGB LED", "the LED shows red, green, blue and white in turn", Verdict::Yours}) {}
  static void show(bool r, bool g, bool b) {
    digitalWrite(cyd::LED_R, !r);
    digitalWrite(cyd::LED_G, !g);
    digitalWrite(cyd::LED_B, !b);
  }
  void start(Suite&) override {
    for (int p : {cyd::LED_R, cyd::LED_G, cyd::LED_B}) pinMode(p, OUTPUT);
    show(false, false, false);
  }
  void close(Suite&) override { show(false, false, false); }
  void poll(Suite& s, uint32_t now) override {
    if (!s.isOpen(*this)) return;
    const uint8_t k = (now / 600) % 4;
    show(k == 0 || k == 3, k == 1 || k == 3, k == 2 || k == 3);
  }
};

struct LightCheck : Check<Gfx> {
  LightCheck() : Check({"light", "Light sensor", "the reading moves when you cover the sensor", Verdict::Auto}) {}
  int lo = 4095, hi = 0, now_ = 0;
  void start(Suite&) override { analogSetPinAttenuation(cyd::LDR, ADC_0db); }
  void poll(Suite& s, uint32_t) override {
    if (!s.isOpen(*this)) return;
    now_ = analogRead(cyd::LDR);
    if (now_ < lo) lo = now_;
    if (now_ > hi) hi = now_;
    if (hi - lo > 200 && s.status(*this) != Status::Pass) s.set(*this, Status::Pass, nullptr);
    s.detail(*this, "now %d, seen %d to %d", now_, lo, hi);
  }
  void draw(Suite&, Gfx& g, const Rect& v, uint32_t) override {
    g.fillRect(v.x, v.y, v.w, 16, pal::BG);
    g.fillRect(v.x, v.y, v.w * now_ / 4095, 16, pal::AMBER);
    g.setTextColor(pal::MUTED, pal::SURFACE);
    g.drawString("cover the sensor beside the LED, then light it", v.x, v.y + 24);
  }
};

struct SdCheck : Check<Gfx> {
  SdCheck() : Check({"sd", "microSD", "a card mounts, 32 KB written and read back", Verdict::Auto}) {}
  SPIClass spi{VSPI};
  void start(Suite& s) override { test(s); }
  uint8_t actions() const override { return 1; }
  const char* actionLabel(uint8_t) const override { return "Again"; }
  void action(Suite& s, uint8_t) override { test(s); }
  void test(Suite& s) {
    SD.end();
    spi.begin(cyd::SD_SCLK, cyd::SD_MISO, cyd::SD_MOSI, cyd::SD_CS);
    if (!SD.begin(cyd::SD_CS, spi, 20000000)) {
      s.set(*this, Status::Fail, "no card, or it didn't mount (FAT32)");
      return;
    }
    static uint8_t block[512];
    File f = SD.open("/cellphone-test.bin", FILE_WRITE);
    bool ok = f;
    for (int i = 0; ok && i < 64; ++i) {
      for (int k = 0; k < 512; ++k) block[k] = static_cast<uint8_t>(i * 7 + k);
      ok = f.write(block, sizeof(block)) == sizeof(block);
    }
    if (f) f.close();
    f = SD.open("/cellphone-test.bin", FILE_READ);
    for (int i = 0; ok && i < 64; ++i) {
      ok = f.read(block, sizeof(block)) == sizeof(block);
      for (int k = 0; ok && k < 512; ++k) ok = block[k] == static_cast<uint8_t>(i * 7 + k);
    }
    if (f) f.close();
    SD.remove("/cellphone-test.bin");
    char d[96];
    std::snprintf(d, sizeof(d), "%s card, %llu MB%s", SD.cardType() == CARD_SDHC ? "SDHC" : "SD",
                  static_cast<unsigned long long>(SD.cardSize() >> 20), ok ? ", 32 KB read back" : ", read back FAILED");
    s.set(*this, ok ? Status::Pass : Status::Fail, d);
  }
};

struct WifiCheck : Check<Gfx> {
  WifiCheck() : Check({"wifi", "Wi-Fi", "the radio scans and sees networks", Verdict::Auto}) {}
  bool scanning = false;
  void start(Suite& s) override { scan(s); }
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
    WiFi.mode(WIFI_OFF);  // the radio off again: its bursts are noise on the speaker
  }
};

// What the groove phone would speak to a browser through: the CH340 both ways (Web Serial later).
struct SerialCheck : Check<Gfx> {
  SerialCheck() : Check({"serial", "USB serial", "a line typed in a terminal (115200) comes back", Verdict::Auto}) {}
  char line[64] = "";
  size_t len = 0;
  void poll(Suite& s, uint32_t) override {
    while (Serial.available()) {
      const int c = Serial.read();
      if (c == '\r' || c == '\n') {
        if (!len) continue;
        line[len] = '\0';
        len = 0;
        unsigned v = 0;
        if (std::sscanf(line, "panel %u", &v) == 1 && v < cyd::PANEL_VARIANTS) {
          hw.prefs->putUChar("panel", static_cast<uint8_t>(v));
          s.print("cellphone panel: restarting with %s (%u)", cyd::PANEL_NAMES[v], v);
          delay(200);
          ESP.restart();
        }
        if (std::sscanf(line, "spi %u", &v) == 1 && v >= 10 && v <= 80) {
          hw.prefs->putUChar("spi", static_cast<uint8_t>(v));
          s.print("cellphone panel: restarting with SPI at %u MHz", v);
          delay(200);
          ESP.restart();
        }
        if (std::strcmp(line, "calibrate") == 0) {
          hw.calibrateAsked = true;
          s.print("cellphone touch: calibrating again");
          continue;
        }
        s.print("cellphone serial heard: %s", line);
        char d[96];
        std::snprintf(d, sizeof(d), "heard \"%s\"", line);
        s.set(*this, Status::Pass, d);
      } else if (len < sizeof(line) - 1) {
        line[len++] = static_cast<char>(c);
      }
    }
  }
  void start(Suite& s) override { s.detail(*this, "type a line in a terminal at 115200, then Enter"); }
};

// The antenna: a wire on GPIO 27 (touch channel T7) read as how near a hand is (in place of the
// CN1 jumper check of before: the compact list holds 14, and the antenna is what CN1 is for now). Passes once a
// hand came close (more than half way) and went away again.
struct AntennaCheck : Check<Gfx> {
  AntennaCheck() : Check({"antenna", "Antenna", "a wire on GPIO 27 feels a hand coming near (captouch)", Verdict::Auto}) {}
  mc::in::TouchAntenna antenna;
  bool ok = false, seenNear = false;
  void open(Suite& s) override { begin(s); }
  uint8_t actions() const override { return 1; }
  const char* actionLabel(uint8_t) const override { return "Again"; }
  void action(Suite& s, uint8_t) override { begin(s); }
  void begin(Suite& s) {
    ok = antenna.begin(cyd::ANTENNA), seenNear = false;
    if (!ok) s.set(*this, Status::Fail, "GPIO 27 is no touch pin on this chip");
    else s.set(*this, Status::Running, "hands away: measuring");
  }
  void poll(Suite& s, uint32_t ms) override {
    if (!ok || !s.isOpen(*this)) return;
    const float c = antenna.scan(ms);
    if (!antenna.proximity().ready()) return;
    if (c > 0.5f) seenNear = true;
    if (seenNear && c < 0.05f && s.status(*this) != Status::Pass) s.set(*this, Status::Pass, nullptr);
    s.detail(*this, "raw %u, baseline %.0f, near %d%%", unsigned(antenna.rawCount()), antenna.proximity().baseline(), int(c * 100));
  }
  void draw(Suite&, Gfx& g, const Rect& v, uint32_t) override {
    g.fillRect(v.x, v.y, v.w, 16, pal::BG);
    g.fillRect(v.x, v.y, int(v.w * antenna.closeness()), 16, pal::AMBER);
    g.setTextColor(pal::MUTED, pal::SURFACE);
    g.drawString("a wire on CN1's GPIO 27: bring a hand near, touch it, go", v.x, v.y + 24);
  }
};

struct BootButtonCheck : Check<Gfx> {
  BootButtonCheck() : Check({"boot", "BOOT button", "the BOOT button reads pressed and released", Verdict::Auto}) {}
  bool seenDown = false, seenUp = false;
  void start(Suite& s) override {
    pinMode(cyd::BOOT_BUTTON, INPUT_PULLUP);
    s.detail(*this, "press BOOT once");
  }
  void poll(Suite& s, uint32_t) override {
    const bool down = digitalRead(cyd::BOOT_BUTTON) == LOW;
    if (!down) seenUp = true;
    if (down && seenUp && !seenDown) seenDown = true, s.detail(*this, "pressed");
    if (!down && seenDown && s.status(*this) != Status::Pass) s.set(*this, Status::Pass, "pressed and released");
  }
};

inline ChipCheck chipCheck;
inline DisplayCheck displayCheck;
inline TouchCheck touchCheck;
inline SpeakerCheck speakerCheck;
inline BudgetCheck budgetCheck;
inline FrameCheck frameCheck;
inline TimingCheck timingCheck;
inline LedCheck ledCheck;
inline LightCheck lightCheck;
inline SdCheck sdCheck;
inline WifiCheck wifiCheck;
inline SerialCheck serialCheck;
inline AntennaCheck antennaCheck;
inline BootButtonCheck bootCheck;

inline Check<Gfx>* const CHECKS[] = {&chipCheck,  &displayCheck, &touchCheck, &speakerCheck, &budgetCheck,
                                     &frameCheck, &timingCheck,  &ledCheck,   &lightCheck,   &sdCheck,
                                     &wifiCheck,  &serialCheck,  &antennaCheck, &bootCheck};
inline constexpr uint8_t CHECK_COUNT = sizeof(CHECKS) / sizeof(CHECKS[0]);
inline mc::hwtest::CheckState states[CHECK_COUNT];

}  // namespace cellphone
