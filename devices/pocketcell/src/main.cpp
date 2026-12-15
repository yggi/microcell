// pocketcell: the groove phone on a classic Cheap Yellow Display (ESP32-2432S028R). Today it is its
// hardware and capabilities test (hardware_test.h, on mc::hwtest), the board's bring-up before the
// phone's apps; it stays as the phone's test mode once they exist. Concept:
// https://claude.ai/artifact/CM22ZC3bVvPcP7RTTSmkzB
#include <Arduino.h>
#include <Preferences.h>

#include <microcell/ota/tag.h>

#include "hardware_test.h"

#ifndef POCKETCELL_VERSION
#define POCKETCELL_VERSION "0.0.1-test"
#endif

MC_IMAGE_TAG("pocketcell");

using namespace pocketcell;

static Preferences prefs;
static cyd::Display* display = nullptr;
static lgfx::LGFX_Sprite* panel = nullptr;
static mc::in::Xpt2046 touch;
static mc::in::TouchCalibration calibration;
static Suite* suite = nullptr;
static char headline[96];

static void printLine(const char* line) { Serial.println(line); }

static void font(Gfx& g, mc::hwtest::Role r) {
  g.setTextSize(1);
  g.setFont(r == mc::hwtest::Role::Small ? static_cast<const lgfx::IFont*>(&fonts::Font0) : &fonts::Font2);
}

static void pushPanel(const Rect& at) { panel->pushSprite(at.x, at.y); }

static void pollPanelCommand();

// The next panel type, kept, and a restart into it: the way out of a scrambled screen without touch.
static void nextPanel() {
  const uint8_t next = (display->variant() + 1) % cyd::PANEL_VARIANTS;
  prefs.putUChar("panel", next);
  Serial.printf("pocketcell panel: restarting with %s (%u)\n", cyd::PANEL_NAMES[next], next);
  delay(200);
  ESP.restart();
}

// A touch held long enough to read: the raw point averaged over its first reads, once lifted. BOOT
// meanwhile tries the next panel type (the screen may be too scrambled to show the crosses).
static bool waitTap(mc::in::RawTouch& out) {
  while (touch.read().z) delay(10);  // a finger still down from before
  int32_t sx = 0, sy = 0, n = 0;
  bool bootWasHigh = false;
  for (;;) {
    const bool bootLow = digitalRead(cyd::BOOT_BUTTON) == LOW;
    if (!bootLow) bootWasHigh = true;
    else if (bootWasHigh) nextPanel();  // a press, not a line held low all along
    pollPanelCommand();
    const mc::in::RawTouch t = touch.read();
    if (t.z) {
      if (n < 16) sx += t.x, sy += t.y, ++n;
    } else if (n >= 4) {
      out.x = static_cast<int16_t>(sx / n);
      out.y = static_cast<int16_t>(sy / n);
      return true;
    } else {
      sx = sy = n = 0;
    }
    delay(10);
  }
}

// "panel N" typed on the serial port (115200): that panel type, kept, and a restart.
static void pollPanelCommand() {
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
    if (std::sscanf(line, "panel %u", &v) == 1 && v < cyd::PANEL_VARIANTS) {
      prefs.putUChar("panel", static_cast<uint8_t>(v));
      Serial.printf("pocketcell panel: restarting with %s (%u)\n", cyd::PANEL_NAMES[v], v);
      delay(200);
      ESP.restart();
    }
  }
}

// Four crosses near the corners, tapped in turn; kept in prefs ("touchcal").
static void calibrate() {
  constexpr int INSET = 20;
  int16_t tx[4], ty[4];
  mc::in::TouchCalibration::targets(cyd::W, cyd::H, INSET, tx, ty);
  for (;;) {
    mc::in::RawTouch raw[4];
    for (int i = 0; i < 4; ++i) {
      display->fillScreen(pal::BG);
      display->setFont(&fonts::Font2);
      display->setTextColor(pal::TEXT, pal::BG);
      display->setTextDatum(middle_center);
      display->drawString("Touch: tap the centre of each cross", cyd::W / 2, cyd::H / 2 - 10);
      display->setTextColor(pal::MUTED, pal::BG);
      display->drawString("a stylus or a fingernail is best", cyd::W / 2, cyd::H / 2 + 10);
      char p[64];
      std::snprintf(p, sizeof(p), "panel %s: picture wrong? press BOOT", cyd::PANEL_NAMES[display->variant()]);
      display->drawString(p, cyd::W / 2, cyd::H / 2 + 30);
      display->drawFastHLine(tx[i] - 12, ty[i], 25, pal::CYAN);
      display->drawFastVLine(tx[i], ty[i] - 12, 25, pal::CYAN);
      waitTap(raw[i]);
      Serial.printf("pocketcell touch raw %d: %d %d\n", i, raw[i].x, raw[i].y);
    }
    if (calibration.fit(cyd::W, cyd::H, INSET, raw)) break;
  }
  prefs.putBytes("touchcal", &calibration, sizeof(calibration));
  Serial.printf("pocketcell touch calibrated: swap %d, x %d..%d, y %d..%d\n", calibration.swap, calibration.xr0,
                calibration.xr1, calibration.yr0, calibration.yr1);
}

void setup() {
  Serial.begin(115200);
  prefs.begin("pocketcell");
  hw.spiMHz = prefs.getUChar("spi", 40);
  display = new cyd::Display(prefs.getUChar("panel", 0), hw.spiMHz);
  display->init();
  display->setRotation(1);
  display->setBrightness(255);
  hw.display = display;
  hw.prefs = &prefs;

  pinMode(cyd::BOOT_BUTTON, INPUT_PULLUP);
  Serial.printf("pocketcell panel %s (%u); another: BOOT on the calibration screen, or type \"panel N\" (0-%u); "
                "touch again: BOOT within 2 s of starting, or type \"calibrate\"; panels:",
                cyd::PANEL_NAMES[display->variant()], display->variant(), cyd::PANEL_VARIANTS - 1);
  for (uint8_t i = 0; i < cyd::PANEL_VARIANTS; ++i) Serial.printf(" %u %s%s", i, cyd::PANEL_NAMES[i], i + 1 < cyd::PANEL_VARIANTS ? "," : "\n");
  touch.begin(cyd::TOUCH_CLK, cyd::TOUCH_MOSI, cyd::TOUCH_MISO, cyd::TOUCH_CS, cyd::TOUCH_IRQ);
  // BOOT pressed in the first two seconds, or no calibration kept: the crosses (also "calibrate" on
  // the serial port). Not BOOT held through reset: that starts the ROM's download mode instead.
  display->fillScreen(pal::BG);
  display->setFont(&fonts::Font2);
  display->setTextColor(pal::MUTED, pal::BG);
  display->setTextDatum(middle_center);
  display->drawString("press BOOT now to calibrate the touch again", cyd::W / 2, cyd::H / 2);
  // a press is BOOT going low after it was seen high: a line held low from the start (the USB serial
  // bridge's auto-reset wiring can hold GPIO0 while a terminal is open) is no press
  bool bootHeld = false, seenHigh = false;
  for (int i = 0; i < 200 && !bootHeld; ++i) {
    const bool low = digitalRead(cyd::BOOT_BUTTON) == LOW;
    if (!low) seenHigh = true;
    else if (seenHigh) bootHeld = true;
    delay(10);
  }
  if (!seenHigh) Serial.println("pocketcell: BOOT (GPIO0) reads low throughout; ignored");
  if (bootHeld) {
    Serial.println("pocketcell touch: BOOT at start, calibrating again");
    for (int i = 0; i < 300 && digitalRead(cyd::BOOT_BUTTON) == LOW; ++i) delay(10);  // let go, at most 3 s
  }
  if (bootHeld || prefs.getBytes("touchcal", &calibration, sizeof(calibration)) != sizeof(calibration) ||
      !calibration.valid)
    calibrate();

  // The panel drawn off screen, 8 bits a pixel (about 57 KB); without the room, straight on the panel.
  const mc::hwtest::Layout layout(cyd::W, cyd::H);
  panel = new lgfx::LGFX_Sprite(display);
  panel->setColorDepth(8);
  if (!panel->createSprite(layout.panel.w, layout.panel.h)) delete panel, panel = nullptr;

  std::snprintf(headline, sizeof(headline), "pocketcell hardware test %s, board CYD (panel %s)", POCKETCELL_VERSION,
                cyd::PANEL_NAMES[display->variant()]);
  mc::hwtest::Host<Gfx> host;
  host.device = "pocketcell";
  host.title = "pocketcell test";
  host.headline = headline;
  host.print = printLine;
  host.font = font;
  host.pushPanel = panel ? pushPanel : nullptr;
  suite = new Suite(host, CHECKS, CHECK_COUNT, states, *display, panel, cyd::W, cyd::H);
  suite->begin(millis());
}

void loop() {
  // a touch: pressed once two reads in a row agree it is down, then held until it lifts
  static uint8_t downReads = 0;
  const mc::in::RawTouch t = touch.read();
  if (t.z) {
    int x, y;
    calibration.map(t, cyd::W, cyd::H, x, y);
    if (++downReads == 2) suite->press(x, y);
    else if (downReads > 2) suite->hold(x, y), downReads = 3;
  } else {
    downReads = 0;
  }
  if (hw.calibrateAsked) {
    hw.calibrateAsked = false;
    calibrate();
    suite->invalidate();
  }
  suite->loop(millis());
  delay(1);
}
