// input_monitor: every input module of the library on real pins, printed over USB serial.
//
//   pads   amount (0..1) a pad, '*' while touched; on/off events with velocity
//   joy    x, y (-1..1, after calibration) and the click's gestures
//   enc    detent steps (accelerated) and the push's gestures
//
// Serial commands: 'c' recalibrates the pads (hands off), 'r' shows raw readings (touch counts,
// millivolts), 'l' learns the joystick (move it round its whole travel for 3 s, then let go).
#include <Arduino.h>

#include <microcell/in/analog.h>
#include <microcell/in/button.h>
#include <microcell/in/encoder.h>
#include <microcell/in/touch.h>
#include <microcell/sig/sig.h>

#ifndef JOY_X_PIN
#define JOY_X_PIN 1
#endif
#ifndef JOY_Y_PIN
#define JOY_Y_PIN 2
#endif
#ifndef JOY_CLICK_PIN
#define JOY_CLICK_PIN 5
#endif
#ifndef ENC_A_PIN
#define ENC_A_PIN 6
#endif
#ifndef ENC_B_PIN
#define ENC_B_PIN 7
#endif
#ifndef ENC_PUSH_PIN
#define ENC_PUSH_PIN 8
#endif

using namespace mc;

#if SOC_TOUCH_SENSOR_SUPPORTED
static const uint8_t PAD_PINS[] = {9, 10, 11, 12, 13};
static in::TouchPads pads;
#endif
static const uint8_t JOY_PINS[] = {JOY_X_PIN, JOY_Y_PIN};
static in::AnalogInputs analog;
static sig::Axis joy[2];
static in::Button joyClick, encPush;
static in::Encoder enc;
static bool showRaw = false;
static uint32_t learnUntil = 0;
static sig::RangeLearner learner[2];

static const char* gestureName(uint8_t g) {
  if (g & sig::G_DOUBLE) return "double";
  if (g & sig::G_LONG) return "long";
  if (g & sig::G_HOLD) return "hold";
  if (g & sig::G_TAP) return "tap";
  return nullptr;
}

void setup() {
  Serial.begin(115200);
  delay(500);
#if SOC_TOUCH_SENSOR_SUPPORTED
  if (!pads.begin(PAD_PINS, sizeof(PAD_PINS))) Serial.println("a pad pin is not a touch pin");
#endif
  analog.begin(JOY_PINS, 2);
  for (auto& a : joy) {
    a.cfg.cal.centered = true;
    a.cfg.cal.lo = 150;    // millivolts; 'l' learns the real ends and centre
    a.cfg.cal.hi = 3050;
    a.cfg.cal.center = 1600;
    a.cfg.cal.deadzone = 0.06f;
  }
  joyClick.begin(JOY_CLICK_PIN);
  encPush.begin(ENC_PUSH_PIN);
  encPush.gestures.cfg.doubleMs = 250;
  if (!enc.begin(ENC_A_PIN, ENC_B_PIN)) Serial.println("encoder: no pulse counter unit");
  Serial.println("input_monitor: c recalibrate pads, r raw, l learn joystick");
}

void loop() {
  static uint32_t lastPrint = 0;
  uint32_t now = millis();

  while (Serial.available()) {
    int ch = Serial.read();
#if SOC_TOUCH_SENSOR_SUPPORTED
    if (ch == 'c') { pads.recalibrate(); Serial.println("pads: recalibrating, hands off"); }
#endif
    if (ch == 'r') showRaw = !showRaw;
    if (ch == 'l') {
      for (auto& l : learner) l.reset();
      learnUntil = now + 3000;
      Serial.println("joystick: move it round its whole travel, then let go");
    }
  }

#if SOC_TOUCH_SENSOR_SUPPORTED
  if (pads.scan(now)) {
    for (uint8_t i = 0; i < pads.size(); ++i) {
      uint8_t e = pads.eventsOf(i);
      if (e & sig::TOUCH_ON) Serial.printf("pad %u on  velocity %.2f\n", i, pads.pad(i).velocity());
      if (e & sig::TOUCH_OFF) Serial.printf("pad %u off\n", i);
    }
  }
#endif

  analog.scan();
  for (uint8_t i = 0; i < 2; ++i) {
    float mv = analog.mvOf(i);
    if (learnUntil) learner[i].learn(mv);
    joy[i].update(mv, now);
  }
  if (learnUntil && static_cast<int32_t>(now - learnUntil) >= 0) {
    learnUntil = 0;
    for (uint8_t i = 0; i < 2; ++i) {
      learner[i].captureRest(analog.mvOf(i));
      joy[i].cfg.cal = learner[i].result(joy[i].cfg.cal);
      Serial.printf("joy %c: lo %.0f centre %.0f hi %.0f mV\n", i ? 'y' : 'x', joy[i].cfg.cal.lo,
                    joy[i].cfg.cal.center, joy[i].cfg.cal.hi);
    }
  }

  if (const char* g = gestureName(joyClick.update(now))) Serial.printf("joy click %s\n", g);
  if (const char* g = gestureName(encPush.update(now))) Serial.printf("enc push %s\n", g);
  if (int steps = enc.update(now)) Serial.printf("enc %+d\n", steps);

  if (now - lastPrint >= 100) {
    lastPrint = now;
    Serial.print("pads");
#if SOC_TOUCH_SENSOR_SUPPORTED
    for (uint8_t i = 0; i < pads.size(); ++i) {
      if (showRaw) Serial.printf(" %6lu/%6.0f", static_cast<unsigned long>(pads.rawOf(i)), pads.pad(i).baseline());
      else Serial.printf(" %4.2f%c", pads.pad(i).touched() ? pads.pad(i).pressure() : pads.pad(i).amount(),
                         pads.pad(i).touched() ? '*' : ' ');
    }
#endif
    if (showRaw) Serial.printf("  joy %4.0f %4.0f mV\n", analog.mvOf(0), analog.mvOf(1));
    else Serial.printf("  joy %+5.2f %+5.2f\n", joy[0].value(), joy[1].value());
  }
  delay(1);
}
