// vox-cell: an ambient synth on the Guition ESP32-4848S040 (a 4-inch 480 x 480 touch panel on an
// ESP32-S3). It boots into the instrument (play.h: the field of the Game of Life as its score); the
// board's hardware and capabilities test (hardware_test.h, on mc::hwtest) is its other mode: the
// panel, five-finger touch, I2S sound to the speaker or a DAC on header H1, the synth bench, frames,
// steady sound, microSD, DIN MIDI on UART0 and Wi-Fi.
//
// Serial (115200, the CH340 on the USB-C): "test" restarts into the hardware test (so does "test" on
// the bottom-left corner's ring; the test's header's left comes back), "vol N" (0-100) sets the volume,
// "load" prints the sound task's load since the last "load" (and the voice's share), "voice N" (0-8) how many of the
// loudest notes the cells voice plays (0: the pads alone; prefs "voice"), "perc 0|1" the scan line's percussion
// off or on (prefs "perc"); in the test, the report as checks
// change, "report" prints it all, "pclk N" (8-16) sets the panel's pixel clock and restarts. With
// MIDI on (the bottom-left ring's "midi"), UART0 is MIDI's at 31250 and the console is silent.
#include <Arduino.h>
#include <Preferences.h>
#include <Wire.h>
#include <esp_heap_caps.h>

#include <new>

#include <microcell/ota/tag.h>

#include "hardware_test.h"
#include "play.h"

#ifndef VOXCELL_VERSION
#define VOXCELL_VERSION "0.0.1-test"
#endif

MC_IMAGE_TAG("voxcell");

namespace {

using namespace voxcell;

Preferences prefs;
board::Display display;
mc::in::Gt911 touch;
Suite* suite = nullptr;
play::Play* player = nullptr;  // the instrument; null in the hardware test
// The open check's panel, drawn off screen and copied onto the frame in one go: drawn straight onto the
// frame the panel shows, it flickered as each area was cleared and drawn again (the first run)
lgfx::LGFX_Sprite* panel = nullptr;
static void pushPanel(const mc::hwtest::Rect& at) { panel->pushSprite(at.x, at.y); }
char headline[96];

void printLine(const char* line) {
  if (!hw.midiMode) Serial.println(line);
}

// small: Font2 (16 px), body and titles: Font4 (26 px); twice the CYD's, as the layout is
void font(Gfx& g, mc::hwtest::Role r) {
  g.setTextSize(1);
  g.setFont(r == mc::hwtest::Role::Small ? static_cast<const lgfx::IFont*>(&fonts::Font2) : &fonts::Font4);
}

void pollCommands() {
  if (hw.midiMode || (player && player->midi)) return;  // UART0 is MIDI's
  static char line[24];
  static size_t len = 0;
  while (Serial.available()) {
    const int c = Serial.read();
    if (c != '\r' && c != '\n') {
      if (len < sizeof(line) - 1) line[len++] = static_cast<char>(c);
      continue;
    }
    line[len] = '\0';
    len = 0;
    unsigned v = 0;
    if (std::strcmp(line, "test") == 0 && player) {
      prefs.putBool("test", true);
      Serial.println("voxcell: restarting into the hardware test");
      delay(200);
      ESP.restart();
    } else if (std::strcmp(line, "load") == 0 && player) {
      const play::Play::Load l = player->load();
      const float of = 100.0f / play::Play::BLOCK_US;
      Serial.printf("voxcell load: sound mean %lu us, worst %lu us of %lu (%.1f%% of core 1); voice %lu us (%.1f%%), %d of %d notes sounding; percussion %lu us (%.1f%%); worst block while %s%s\n",
                    static_cast<unsigned long>(l.meanUs), static_cast<unsigned long>(l.worstUs), static_cast<unsigned long>(play::Play::BLOCK_US),
                    of * l.meanUs, static_cast<unsigned long>(l.voiceUs), of * l.voiceUs, l.voiceSounding, l.voiceNotes,
                    static_cast<unsigned long>(l.percUs), of * l.percUs, l.worstWhile,
                    l.worstPressed ? ", the voice pressing" : "");
      Serial.printf("voxcell screen: %.1f frames a second, drawing mean %lu us, worst %lu us\n", l.fps,
                    static_cast<unsigned long>(l.drawMeanUs), static_cast<unsigned long>(l.drawWorstUs));
      if (player->voiceWhy) Serial.printf("voxcell: no voice: %s\n", player->voiceWhy);
      else Serial.printf("voxcell: the voice set up in %lu ms on core 1; its tables %u KB in internal RAM, %u KB in PSRAM; internal RAM free %u KB\n",
                         static_cast<unsigned long>(player->voiceSetupMs), static_cast<unsigned>(cellsHotInternal / 1024),
                         static_cast<unsigned>(cellsHotPsram / 1024),
                         static_cast<unsigned>(heap_caps_get_free_size(MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT) / 1024));
    } else if (std::sscanf(line, "perc %u", &v) == 1 && v <= 1 && player) {
      player->setPercussion(v == 1);
      Serial.printf("voxcell: the percussion %s\n", v ? "on" : "off");
    } else if (std::sscanf(line, "voice %u", &v) == 1 && v <= Engine::MAX_NOTES && player) {
      player->setVoiceNotes(static_cast<int>(v));
      Serial.printf("voxcell: the voice plays the %u loudest notes (0: the pads alone)\n", v);
    } else if (std::sscanf(line, "vol %u", &v) == 1 && v <= 100 && player) {
      player->volumePct = static_cast<uint8_t>(v);
      prefs.putUChar("vol", static_cast<uint8_t>(v));
    } else if (!suite) {
    } else if (std::strcmp(line, "report") == 0) suite->reportAll();
    else if (std::sscanf(line, "pclk %u", &v) == 1 && v >= 6 && v <= 20) {
      prefs.putUChar("pclk", static_cast<uint8_t>(v));
      Serial.printf("voxcell: restarting with a %u MHz pixel clock\n", v);
      delay(200);
      ESP.restart();
    }
  }
}

void leaveTest() {
  prefs.putBool("test", false);
  delay(100);
  ESP.restart();
}

}  // namespace

void setup() {
  Serial.begin(115200);
  delay(100);
  prefs.begin("voxcell");
  board::backlightBegin(prefs.getUInt("blhz", board::BL_HZ));
  board::backlight(0);
  display.panel.pclkHz = prefs.getUChar("pclk", 12) * 1000000u;
  if (!display.init()) {
    // nothing to draw on: say so where it can be read, and keep saying it
    for (;;) {
      Serial.println("voxcell: the panel didn't start (RGB bus or its frame in PSRAM)");
      delay(2000);
    }
  }
  display.fillScreen(pal::BG);
  board::backlight(1023);
  touch.begin(Wire, board::TOUCH_SDA, board::TOUCH_SCL);
  if (!prefs.getBool("test", false)) {
    // in internal RAM: the I2S driver refuses a callback context in PSRAM (CONFIG_I2S_ISR_IRAM_SAFE),
    // and a plain new of anything over 4 KB lands there (CONFIG_SPIRAM_MALLOC_ALWAYSINTERNAL)
    void* mem = heap_caps_malloc(sizeof(play::Play), MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
    player = mem ? new (mem) play::Play() : new play::Play();
    player->prefs = &prefs;
    player->enterTest = [] {
      prefs.putBool("test", true);
      delay(100);
      ESP.restart();
    };
    Serial.printf("voxcell %s: playing; \"test\" for the hardware test, \"load\" for the sound's load\n", VOXCELL_VERSION);
    if (!player->begin(esp_random()) && !player->midi) Serial.printf("voxcell: no sound (%s)\n", player->out.error());
    return;
  }
  hw.display = &display;
  hw.prefs = &prefs;
  touchCheck.chip = &touch;

  std::snprintf(headline, sizeof(headline), "voxcell hardware test %s, board 4848S040, pixel clock %lu MHz",
                VOXCELL_VERSION, static_cast<unsigned long>(display.panel.pclkHz / 1000000));
  // 16 bits a pixel in PSRAM (about 300 KB at 480 x 480); without the room, straight onto the frame
  const mc::hwtest::Layout layout(board::W, board::H);
  panel = new lgfx::LGFX_Sprite(&display);
  panel->setPsram(true);
  panel->setColorDepth(16);
  if (!panel->createSprite(layout.panel.w, layout.panel.h)) delete panel, panel = nullptr;

  mc::hwtest::Host<Gfx> host;
  host.device = "voxcell";
  host.title = "vox-cell test";
  host.headline = headline;
  host.print = printLine;
  host.font = font;
  host.pushPanel = panel ? pushPanel : nullptr;
  host.leave = leaveTest;
  host.leaveHint = "tap here to play";
  suite = new Suite(host, CHECKS, CHECK_COUNT, states, display, panel, board::W, board::H);
  suite->begin(millis());
}

void loop() {
  if (player) {
    mc::in::TouchPoint pts[5];
    const int n = touch.read(pts, 5);
    pollCommands();
    player->loop(display, pts, n, millis());
    delay(4);  // about 60 frames a second: the cells grow and shrink smoothly
    return;
  }
  // every finger the GT911 has; the first one taps and drags the test
  static bool down = false;
  mc::in::TouchPoint pts[5];
  const int n = touch.read(pts, 5);
  if (n >= 0) {
    hw.fingerCount = n;
    for (int i = 0; i < n; ++i) hw.fingers[i] = pts[i];
    if (n > 0 && !down) suite->press(pts[0].x, pts[0].y);
    else if (n > 0) suite->hold(pts[0].x, pts[0].y);
    down = n > 0;
  }
  pollCommands();
  suite->loop(millis());
  delay(5);
}
