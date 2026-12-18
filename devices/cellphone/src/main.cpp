// cell-phone: the groove phone on a classic Cheap Yellow Display (ESP32-2432S028R). The shell
// (shell/shell.h) on the picture chip (mc::ppu), held upright, and the band (band->h): six chips on
// the shared groove's clock, mixed into the DAC by the audio task. The hardware test is its test
// mode (test_mode.cpp), started from Options > About. Plan: docs/cell-phone.md.
//
// Serial (115200): "panel N", "spi N", "turn" (the other way up), "calibrate", "test", "budget".
#include <Arduino.h>
#include <Preferences.h>
#include <esp_heap_caps.h>
#include <esp_timer.h>

#include <new>

#include <microcell/in/resistive_touch.h>
#include <microcell/in/touch.h>
#include <microcell/ota/tag.h>
#include <microcell/out/audio_dac.h>

#include "board_cyd.h"
#include "display_cyd.h"
#include "shell/shell.h"

#ifndef CELLPHONE_VERSION
#define CELLPHONE_VERSION "0.0.2-shell"
#endif

MC_IMAGE_TAG("cellphone");

void testModeSetup();
void testModeLoop();

namespace {

using namespace cellphone;

Preferences prefs;
bool testMode = false;
cyd::Display* display = nullptr;
mc::in::Xpt2046 touch;
mc::in::TouchCalibration calibration;  // upright (prefs "touchcalp"); the test keeps its own
// The way up: 2 turned 180 degrees (the default since 2026-12-18, Sebastian), 0 as the board was
// first held. The calibration keeps the way up it was taken in ("calturn"), so turning needs no
// new one: the touch is turned with the picture.
uint8_t turn = 2, calTurn = 0;
// On the heap, from setup(): together (about 100 KB) they do not fit the classic ESP32's static
// DRAM, and before setup (at static construction) the heap is not all there yet: a `new` of them
// there aborted at boot (Sebastian's CYD, 2026-12-15).
tiles::Chr* chr = nullptr;
Ppu* ppu = nullptr;
cellphone::Band* band = nullptr;
mc::out::AudioDac dac;
Shell* shell = nullptr;
mc::in::TouchAntenna antenna;  // GPIO 27: a hand near it bends the pitch (no wire: it reads nothing)
bool antennaOn = false;

// --- the audio task ------------------------------------------------------------------------------

volatile uint32_t renderUsAvg = 0, renderUsMax = 0;
volatile uint8_t voicesMax = 0;
volatile bool dacIdle = false;
constexpr uint32_t BLOCK_US = 1000000ull * cellphone::Band::BLOCK / cellphone::Band::RATE;  // 2000
constexpr uint32_t IDLE_AFTER = cellphone::Band::RATE / 5;  // 0.2 s of silence: the DAC off (it hisses)

void audioTask(void*) {
  int16_t buf[cellphone::Band::BLOCK];
  uint32_t n = 0, acc = 0, peak = 0, quiet = 0;
  uint8_t vmax = 0;
  for (;;) {
    const int64_t t0 = esp_timer_get_time();
    band->render(buf, cellphone::Band::BLOCK);
    const uint32_t us = uint32_t(esp_timer_get_time() - t0);
    acc += us;
    if (us > peak) peak = us;
    if (band->voices() > vmax) vmax = band->voices();
    if (++n == 500) renderUsAvg = acc / n, renderUsMax = peak, voicesMax = vmax, acc = n = peak = vmax = 0;
    quiet = band->mixPeak() > 256 ? 0 : quiet + cellphone::Band::BLOCK;
    if (quiet >= IDLE_AFTER) {
      // silent: the DAC off, the groove's clock kept running at about the DAC's pace
      dac.stop();
      dacIdle = true;
      vTaskDelay(pdMS_TO_TICKS(BLOCK_US / 1000));
      continue;
    }
    if (dac.isStopped()) dac.start(), dacIdle = false;
    dac.write(buf, cellphone::Band::BLOCK, band->sim.settings.volume);
  }
}

int loadPct() { return int(renderUsAvg * 100 / BLOCK_US); }

// --- what the shell asks of the handset ----------------------------------------------------------

class Handset : public Host {
public:
  bool loadSim(int slot, groove::Sim& out) override {
    uint8_t b[groove::SIM_BYTES];
    char key[8];
    snprintf(key, sizeof key, "sim%d", slot);
    const size_t n = prefs.getBytesLength(key);  // a version 3 SIM is shorter
    return n && n <= sizeof b && prefs.getBytes(key, b, n) == n && groove::unpack(b, n, out);
  }
  bool saveSim(int slot, const groove::Sim& s) override {
    uint8_t b[groove::SIM_BYTES];
    groove::pack(s, b);
    char key[8];
    snprintf(key, sizeof key, "sim%d", slot);
    return prefs.putBytes(key, b, sizeof b) == sizeof b;
  }
  // the phone starts with a new SIM every time; only the slot chosen is kept
  void keep(const groove::Sim&, int slot) override {
    if (prefs.getUChar("slot", 0) != slot) prefs.putUChar("slot", uint8_t(slot));
  }
  void runTest() override {
    prefs.putUChar("test", 1);
    Serial.println("cellphone: restarting into the hardware test");
    delay(100);
    ESP.restart();
  }
  int load() override { return loadPct(); }
  const char* about(int line) override {
    switch (line) {
      case 0: snprintf(b_, sizeof b_, "CELL-PHONE %s", CELLPHONE_VERSION); break;
      case 2: snprintf(b_, sizeof b_, "PANEL %s, SPI %u MHZ", cyd::PANEL_NAMES[display->variant()], unsigned(prefs.getUChar("spi", 80))); break;
      case 3: snprintf(b_, sizeof b_, "AUDIO 32 KHZ, 6 CHIPS"); break;
      case 4: snprintf(b_, sizeof b_, "RENDER %u US OF %u", unsigned(renderUsAvg), unsigned(BLOCK_US)); break;
      case 5: snprintf(b_, sizeof b_, "  AT MOST %u US", unsigned(renderUsMax)); break;
      case 6: snprintf(b_, sizeof b_, "LOAD %d%% OF A CORE", loadPct()); break;
      case 7: snprintf(b_, sizeof b_, "VOICES %u NOW, %u AT MOST", unsigned(band->voices()), unsigned(voicesMax)); break;
      case 8: snprintf(b_, sizeof b_, "DAC %s", dacIdle ? "OFF (SILENT)" : "ON"); break;
      case 9: snprintf(b_, sizeof b_, "HEAP %u KB FREE", unsigned(ESP.getFreeHeap() >> 10)); break;
      case 11: snprintf(b_, sizeof b_, "BOOT: HOME"); break;
      case 12: snprintf(b_, sizeof b_, "SERIAL 115200: PANEL N,"); break;
      case 13: snprintf(b_, sizeof b_, "  SPI N, TURN, CALIBRATE"); break;
      case 1: case 10: b_[0] = 0; break;
      default: return nullptr;
    }
    return b_;
  }

private:
  char b_[40];
};
Handset handset;

// --- the panel -----------------------------------------------------------------------------------

void restart(const char* why) {
  Serial.printf("cellphone: %s, restarting\n", why);
  delay(200);
  ESP.restart();
}

// The prefs of the working name, once: panel type, SPI clock and the test's calibration.
void migratePrefs() {
  if (prefs.isKey("panel") || prefs.getBool("migrated", false)) return;
  Preferences old;
  if (old.begin("pocketcell", true)) {
    if (old.isKey("panel")) prefs.putUChar("panel", old.getUChar("panel", 0));
    if (old.isKey("spi")) prefs.putUChar("spi", old.getUChar("spi", 80));
    uint8_t cal[64];
    const size_t n = old.getBytesLength("touchcal");
    if (n && n <= sizeof cal && old.getBytes("touchcal", cal, n) == n) prefs.putBytes("touchcal", cal, n);
    old.end();
    Serial.println("cellphone: prefs taken over from pocketcell");
  }
  prefs.putBool("migrated", true);
}

// Four crosses, tapped in turn, upright; kept in prefs ("touchcalp").
void calibrate() {
  constexpr int INSET = 20;
  int16_t tx[4], ty[4];
  mc::in::TouchCalibration::targets(SCREEN_W, SCREEN_H, INSET, tx, ty);
  for (;;) {
    mc::in::RawTouch raw[4];
    for (int i = 0; i < 4; ++i) {
      display->fillScreen(TFT_BLACK);
      display->setFont(&fonts::Font2);
      display->setTextDatum(middle_center);
      display->setTextColor(TFT_WHITE, TFT_BLACK);
      display->drawString("tap the centre", SCREEN_W / 2, SCREEN_H / 2 - 20);
      display->drawString("of each cross", SCREEN_W / 2, SCREEN_H / 2);
      display->setTextColor(TFT_MAGENTA, TFT_BLACK);
      display->drawString("a stylus or a nail is best", SCREEN_W / 2, SCREEN_H / 2 + 24);
      display->drawFastHLine(tx[i] - 12, ty[i], 25, TFT_CYAN);
      display->drawFastVLine(tx[i], ty[i] - 12, 25, TFT_CYAN);
      while (touch.read().z) delay(10);
      int32_t sx = 0, sy = 0, n = 0;
      for (;;) {
        const mc::in::RawTouch t = touch.read();
        if (t.z) {
          if (n < 16) sx += t.x, sy += t.y, ++n;
        } else if (n >= 4) {
          break;
        } else {
          sx = sy = n = 0;
        }
        delay(10);
      }
      raw[i].x = int16_t(sx / n), raw[i].y = int16_t(sy / n);
    }
    if (calibration.fit(SCREEN_W, SCREEN_H, INSET, raw)) break;
  }
  prefs.putBytes("touchcalp", &calibration, sizeof calibration);
  prefs.putUChar("calturn", turn), calTurn = turn;
  Serial.printf("cellphone touch calibrated upright: swap %d, x %d..%d, y %d..%d\n", calibration.swap, calibration.xr0,
                calibration.xr1, calibration.yr0, calibration.yr1);
}

void flush() {
  display->startWrite();
  ppu->flush([](int x, int y, int w, int h, const uint16_t* px) {
    display->pushImage(x, y, w, h, reinterpret_cast<const lgfx::rgb565_t*>(px));
  });
  display->endWrite();
}

void serialCommands() {
  static char line[24];
  static size_t len = 0;
  while (Serial.available()) {
    const int c = Serial.read();
    if (c != '\r' && c != '\n') {
      if (len < sizeof line - 1) line[len++] = char(c);
      continue;
    }
    line[len] = 0;
    len = 0;
    unsigned v = 0;
    if (sscanf(line, "panel %u", &v) == 1 && v < cyd::PANEL_VARIANTS) prefs.putUChar("panel", uint8_t(v)), restart("panel");
    else if (sscanf(line, "spi %u", &v) == 1 && v >= 10 && v <= 80) prefs.putUChar("spi", uint8_t(v)), restart("SPI clock");
    else if (!strcmp(line, "turn")) prefs.putUChar("turn", turn ? 0 : 2), restart("turned");
    else if (!strcmp(line, "calibrate")) prefs.remove("touchcalp"), restart("calibrating");
    else if (!strcmp(line, "test")) handset.runTest();
    else if (!strcmp(line, "antenna"))
      Serial.printf("cellphone antenna: raw %u, baseline %.0f, a touch's rise %.0f, closeness %.2f, as the band has it %.2f\n",
                    unsigned(antenna.rawCount()), antenna.proximity().baseline(), antenna.proximity().touchRise(),
                    antenna.closeness(), band->antennaNow());
    else if (!strcmp(line, "antenna again")) antenna.recalibrate(), Serial.println("cellphone antenna: hands away, measuring");
    else if (!strcmp(line, "budget"))
      Serial.printf("cellphone budget: render %u us (at most %u) of %u us a block = %d%% of a core; voices %u now, %u at most\n",
                    unsigned(renderUsAvg), unsigned(renderUsMax), unsigned(BLOCK_US), loadPct(), unsigned(band->voices()),
                    unsigned(voicesMax));
  }
}

}  // namespace

void setup() {
  Serial.begin(115200);
  prefs.begin("cellphone");
  migratePrefs();
  if (prefs.getUChar("test", 0)) {  // About asked for the hardware test: this start only
    prefs.putUChar("test", 0);
    prefs.end();
    testMode = true;
    testModeSetup();
    return;
  }

  display = new cyd::Display(prefs.getUChar("panel", 0), prefs.getUChar("spi", 80));
  display->init();
  // a calibration from before "calturn" was taken the way "turn" said then (none: as first held)
  calTurn = prefs.isKey("calturn") ? prefs.getUChar("calturn", 0) : prefs.getUChar("turn", 0);
  turn = prefs.getUChar("turn", 2) ? 2 : 0;
  display->setRotation(turn);  // upright, 240 x 320
  display->setBrightness(255);
  display->fillScreen(TFT_BLACK);
  pinMode(cyd::BOOT_BUTTON, INPUT_PULLUP);
  touch.begin(cyd::TOUCH_CLK, cyd::TOUCH_MOSI, cyd::TOUCH_MISO, cyd::TOUCH_CS, cyd::TOUCH_IRQ);
  Serial.printf("cellphone %s: panel %s (%u), %u x %u; touch again: BOOT within 2 s, or \"calibrate\"\n", CELLPHONE_VERSION,
                cyd::PANEL_NAMES[display->variant()], display->variant(), unsigned(display->width()), unsigned(display->height()));

  // BOOT pressed (going low after it was seen high) in the first two seconds: calibrate again
  display->setFont(&fonts::Font2);
  display->setTextDatum(middle_center);
  display->setTextColor(TFT_MAGENTA, TFT_BLACK);
  display->drawString("BOOT now: touch again", SCREEN_W / 2, SCREEN_H / 2);
  bool again = false, seenHigh = false;
  for (int i = 0; i < 200 && !again; ++i) {
    const bool low = digitalRead(cyd::BOOT_BUTTON) == LOW;
    if (!low) seenHigh = true;
    else if (seenHigh) again = true;
    delay(10);
  }
  if (again)
    for (int i = 0; i < 300 && digitalRead(cyd::BOOT_BUTTON) == LOW; ++i) delay(10);
  if (again || prefs.getBytes("touchcalp", &calibration, sizeof calibration) != sizeof calibration || !calibration.valid)
    calibrate();

  chr = new (std::nothrow) tiles::Chr;
  ppu = new (std::nothrow) Ppu;
  band = new (std::nothrow) cellphone::Band;
  if (!chr || !ppu || !band) {
    Serial.printf("cellphone: no room for the shell (heap %u KB, largest block %u KB)\n", unsigned(ESP.getFreeHeap() >> 10),
                  unsigned(heap_caps_get_largest_free_block(MALLOC_CAP_8BIT) >> 10));
    display->drawString("NO ROOM: SEE SERIAL", SCREEN_W / 2, SCREEN_H / 2 + 20);
    for (;;) delay(1000);
  }

  // a new SIM, every voice empty; saved ones are loaded from Options
  prefs.remove("now");  // what older firmware kept of the last groove
  band->sim = groove::freshSim();
  band->begin();
  if (!dac.begin(cellphone::Band::RATE, cyd::AUDIO_DAC_CHANNEL)) Serial.println("cellphone: the DAC did not start");
  // core 0: free with the radio off, so the shell has core 1 to itself
  xTaskCreatePinnedToCore(audioTask, "audio", 8192, nullptr, 5, nullptr, 0);

  analogSetPinAttenuation(cyd::LDR, ADC_0db);  // as the hardware test reads it
  tiles::ink(*chr);
  shell = new Shell(*ppu, *chr, *band, handset);
  shell->begin(prefs.getUChar("slot", 0) % groove::SIM_SLOTS);
  antennaOn = antenna.begin(cyd::ANTENNA);  // its first readings, hands away, are its baseline
  if (!antennaOn) Serial.println("cellphone: GPIO 27 is no touch pin here, no antenna");
  ppu->markAll();
  Serial.printf("cellphone: shell up, heap %u KB free\n", unsigned(ESP.getFreeHeap() >> 10));
}

void loop() {
  if (testMode) {
    testModeLoop();
    return;
  }
  const uint32_t ms = millis();
  // the finger: down once two reads in a row agree
  static uint8_t downReads = 0;
  const mc::in::RawTouch t = touch.read();
  if (t.z) {
    int x, y;
    calibration.map(t, SCREEN_W, SCREEN_H, x, y);
    if (turn != calTurn) x = SCREEN_W - 1 - x, y = SCREEN_H - 1 - y;
    if (downReads < 2) ++downReads;
    if (downReads >= 2) shell->touch(true, x, y, ms);
  } else {
    if (downReads >= 2) shell->touch(false, 0, 0, ms);
    downReads = 0;
  }
  // BOOT: home (a press is a fall after it was seen high)
  static bool bootHigh = false;
  const bool bootLow = digitalRead(cyd::BOOT_BUTTON) == LOW;
  if (!bootLow) bootHigh = true;
  else if (bootHigh) bootHigh = false, shell->home();
  // the antenna, every pass (about 2 ms): the bend glides, not steps
  if (antennaOn) shell->antenna(antenna.scan(ms));
  // about 30 frames a second
  static uint32_t nextFrame = 0;
  if (int32_t(ms - nextFrame) >= 0) {
    nextFrame = ms + 33;
    shell->light(analogRead(cyd::LDR), ms);
    shell->frame(ms);
    flush();
  }
  // the budget on the serial port every ten seconds
  static uint32_t nextReport = 10000;
  if (int32_t(ms - nextReport) >= 0) {
    nextReport = ms + 10000;
    Serial.printf("cellphone budget: render %u us (at most %u) of %u us = %d%% of a core; voices %u at most\n",
                  unsigned(renderUsAvg), unsigned(renderUsMax), unsigned(BLOCK_US), loadPct(), unsigned(voicesMax));
  }
  serialCommands();
  delay(2);
}
