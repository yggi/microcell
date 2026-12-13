// light_demo: the chroma field (chroma_melody and chroma_rhythm) playing its own demo arp and beat
// on an 8x8 WS2812 matrix, through the light output: mapping, colour order, gamma with the rhythm
// layer's pump, brightness and a current cap. Serial: 't' test pattern, 'o' next colour order,
// 's' serpentine on/off, 'r' next origin corner, '+'/'-' brightness.
#include <Arduino.h>

#include <microcell/chroma/field.h>
#include <microcell/out/light.h>
#include <microcell/out/ws2812.h>

#ifndef LED_PIN
#define LED_PIN 44
#endif
#ifndef MATRIX_W
#define MATRIX_W 8
#endif
#ifndef MATRIX_H
#define MATRIX_H 8
#endif
static constexpr int LEDS = MATRIX_W * MATRIX_H;

static mc::chroma::Field<LEDS> field;
static mc::out::Light<LEDS> light;
static mc::out::Ws2812<LEDS> strip;
static uint8_t bytes[LEDS * 3];

void setup() {
  Serial.begin(115200);
  field.setGeometry(MATRIX_W, MATRIX_H);
  field.init();
  field.demoArpOn = true;
  field.percBeatOn = true;
  light.setGeometry(MATRIX_W, MATRIX_H);
  light.setMapping(true, 0, false);
  light.colorOrder = 1;        // GRB, as most WS2812 are
  light.brightness = 40;       // low: 64 LEDs at full white draw about 3.8 A
  light.maxMilliamps = 400;    // within USB and a small LiPo's reach
  if (!strip.begin(LED_PIN, LEDS)) Serial.println("RMT: no channel");
}

void loop() {
  static uint32_t last = millis();
  static uint8_t origin = 0;
  static bool serp = true;
  while (Serial.available()) {
    switch (Serial.read()) {
      case 't': field.testPatternOn = !field.testPatternOn; break;
      case 'o': light.colorOrder = (light.colorOrder + 1) % 6; Serial.printf("order %s\n", mc::out::COLOR_ORDERS[light.colorOrder]); break;
      case 's': serp = !serp; light.setMapping(serp, origin, false); break;
      case 'r': origin = (origin + 1) & 3; light.setMapping(serp, origin, false); break;
      case '+': light.brightness = light.brightness > 245 ? 255 : light.brightness + 10; break;
      case '-': light.brightness = light.brightness < 10 ? 0 : light.brightness - 10; break;
    }
  }
  uint32_t now = millis();
  if (now - last < 16) { delay(1); return; }
  float dt = (now - last) * 0.001f;
  last = now;
  light.gamma = field.cfg.baseGamma;
  field.step(dt);  // the boot rainbow is ChromaField's (FastLED); here the field shows at once
  float mA = light.flush(field.previewRgb, field.rawFrame, bytes, field.gammaPush);
  strip.show(bytes);
  static uint32_t lastLog = 0;
  if (now - lastLog > 2000) { lastLog = now; Serial.printf("about %.0f mA before the cap\n", mA); }
}
