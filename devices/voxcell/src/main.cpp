// vox-cell: an ambient synth on the Guition ESP32-4848S040 (a 4-inch 480 x 480 touch panel on an
// ESP32-S3). For now its firmware is the board's hardware and capabilities test (hardware_test.h, on
// mc::hwtest): the panel, five-finger touch, I2S sound to the speaker or a DAC on header H1, the
// synth bench, frames, steady sound, microSD, DIN MIDI on UART0 and Wi-Fi.
//
// Serial (115200, the CH340 on the USB-C): the report as checks change; "report" prints it all,
// "pclk N" (8-16) sets the panel's pixel clock and restarts.
#include <Arduino.h>
#include <Preferences.h>
#include <Wire.h>

#include <microcell/ota/tag.h>

#include "hardware_test.h"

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
  if (hw.midiMode) return;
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
    if (std::strcmp(line, "report") == 0) suite->reportAll();
    else if (std::sscanf(line, "pclk %u", &v) == 1 && v >= 6 && v <= 20) {
      prefs.putUChar("pclk", static_cast<uint8_t>(v));
      Serial.printf("voxcell: restarting with a %u MHz pixel clock\n", v);
      delay(200);
      ESP.restart();
    }
  }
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
  hw.display = &display;
  hw.prefs = &prefs;
  touchCheck.chip = &touch;
  touch.begin(Wire, board::TOUCH_SDA, board::TOUCH_SCL);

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
  suite = new Suite(host, CHECKS, CHECK_COUNT, states, display, panel, board::W, board::H);
  suite->begin(millis());
}

void loop() {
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
