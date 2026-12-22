#include <unity.h>

#include <cmath>
#include <cstdlib>

#include <microcell/sig/self_touch.h>
#include <microcell/sig/sense.h>
#include <microcell/sig/sig.h>

using namespace mc::sig;

void setUp() {}
void tearDown() {}

// A small, repeatable noise source (no rand(): tests share nothing).
struct Lcg {
  uint32_t s = 12345;
  float next() {  // -1..1
    s = s * 1664525u + 1013904223u;
    return static_cast<float>(s >> 8) / 8388608.0f - 1.0f;
  }
};

// ---------------------------------------------------------------- calibration

void test_calibration_unipolar_reversed_and_deadzone() {
  Calibration c;
  c.lo = 100; c.hi = 3100;
  TEST_ASSERT_FLOAT_WITHIN(1e-6, 0.0f, c.apply(0));
  TEST_ASSERT_FLOAT_WITHIN(1e-6, 0.5f, c.apply(1600));
  TEST_ASSERT_FLOAT_WITHIN(1e-6, 1.0f, c.apply(4000));
  c.lo = 3100; c.hi = 100;  // a pot wired the other way round
  TEST_ASSERT_FLOAT_WITHIN(1e-6, 1.0f, c.apply(100));
  c.lo = 0; c.hi = 1000; c.deadzone = 0.1f;
  TEST_ASSERT_FLOAT_WITHIN(1e-6, 0.0f, c.apply(80));
  TEST_ASSERT_FLOAT_WITHIN(1e-4, 0.5f, c.apply(550));  // stretched, no jump at the edge
  TEST_ASSERT_FLOAT_WITHIN(1e-6, 1.0f, c.apply(1000));
  c.invert = true;
  TEST_ASSERT_FLOAT_WITHIN(1e-6, 1.0f, c.apply(0));
}

void test_calibration_centred_halves_scale_on_their_own() {
  Calibration c;
  c.centered = true;
  c.lo = 0; c.hi = 3000; c.center = 1800;  // a joystick resting off-centre
  TEST_ASSERT_FLOAT_WITHIN(1e-6, 0.0f, c.apply(1800));
  TEST_ASSERT_FLOAT_WITHIN(1e-6, 0.5f, c.apply(2400));
  TEST_ASSERT_FLOAT_WITHIN(1e-6, -0.5f, c.apply(900));
  TEST_ASSERT_FLOAT_WITHIN(1e-6, -1.0f, c.apply(-50));
  c.deadzone = 0.05f;
  TEST_ASSERT_FLOAT_WITHIN(1e-6, 0.0f, c.apply(1850));
  TEST_ASSERT_FLOAT_WITHIN(1e-6, 1.0f, c.apply(3000));
  c.lo = 3000; c.hi = 0; c.deadzone = 0;  // reversed axis
  TEST_ASSERT_FLOAT_WITHIN(1e-6, 1.0f, c.apply(0));
  TEST_ASSERT_FLOAT_WITHIN(1e-6, -1.0f, c.apply(3000));
  c.invert = true;
  TEST_ASSERT_FLOAT_WITHIN(1e-6, -1.0f, c.apply(0));
}

void test_range_learner() {
  RangeLearner l;
  for (int v = 300; v <= 2900; v += 50) l.learn(static_cast<float>(v));
  l.captureRest(1500);
  Calibration base;
  base.centered = true;
  Calibration c = l.result(base, 0.0f);
  TEST_ASSERT_FLOAT_WITHIN(1e-3, 300, c.lo);
  TEST_ASSERT_FLOAT_WITHIN(1e-3, 2900, c.hi);
  TEST_ASSERT_FLOAT_WITHIN(1e-3, 1500, c.center);
  Calibration m = l.result(base, 0.05f);
  TEST_ASSERT_FLOAT_WITHIN(1e-3, 430, m.lo);
}

// ---------------------------------------------------------------- smoothing

void test_one_pole_time_constant() {
  OnePole p;
  p.tau = 0.1f;
  p.reset(0);
  float y = 0;
  for (int i = 0; i < 100; ++i) y = p.step(1.0f, 0.001f);  // 0.1 s
  TEST_ASSERT_FLOAT_WITHIN(0.01f, 0.632f, y);
  OnePole pass;
  pass.tau = 0;
  TEST_ASSERT_EQUAL_FLOAT(0.7f, pass.step(0.7f, 0.001f));
}

void test_one_euro_still_when_held_quick_when_moved() {
  Lcg n;
  OneEuro e;
  OnePole slow;  // a one-pole as steady at rest as the 1€ filter is
  slow.tau = 1.0f / (TWO_PI_F * e.p.minCutoff);
  float maxDev = 0;
  for (int i = 0; i < 2000; ++i) {  // 2 s held at 0.5 with ±1% noise
    float y = e.step(0.5f + 0.01f * n.next(), 0.001f);
    slow.step(0.5f, 0.001f);
    if (i > 500) maxDev = std::fmax(maxDev, std::fabs(y - 0.5f));
  }
  TEST_ASSERT_LESS_THAN_FLOAT(0.002f, maxDev);  // the jitter is cut to a fifth or less
  // A fast move (0.5 -> 1 in 50 ms): 1€ keeps up, the steady one-pole drags.
  float y = 0, s = 0;
  for (int i = 1; i <= 50; ++i) {
    float x = 0.5f + 0.5f * i / 50.0f;
    y = e.step(x, 0.001f);
    s = slow.step(x, 0.001f);
  }
  TEST_ASSERT_GREATER_THAN_FLOAT(0.85f, y);
  TEST_ASSERT_LESS_THAN_FLOAT(0.65f, s);
}

// ---------------------------------------------------------------- curves and steps

void test_curves_meet_the_ends_and_rise() {
  for (int c = 0; c < CURVE_COUNT; ++c) {
    Curve cv = static_cast<Curve>(c);
    TEST_ASSERT_FLOAT_WITHIN(1e-5, 0.0f, shape(0, cv, 0.7f));
    TEST_ASSERT_FLOAT_WITHIN(1e-5, 1.0f, shape(1, cv, 0.7f));
    float prev = -1;
    for (int i = 0; i <= 100; ++i) {
      float y = shape(i / 100.0f, cv, 0.7f);
      TEST_ASSERT_TRUE(y >= prev);
      prev = y;
    }
    TEST_ASSERT_FLOAT_WITHIN(1e-5, 0.3f, shape(0.3f, cv, 0.0f));  // amount 0 is linear
  }
  TEST_ASSERT_LESS_THAN_FLOAT(0.25f, shape(0.5f, CURVE_EXP, 0.5f));
  TEST_ASSERT_GREATER_THAN_FLOAT(0.75f, shape(0.5f, CURVE_LOG, 0.5f));
  TEST_ASSERT_FLOAT_WITHIN(1e-5, 0.5f, shape(0.5f, CURVE_S, 0.5f));
  TEST_ASSERT_FLOAT_WITHIN(1e-5, -shape(0.4f, CURVE_EXP, 0.5f), shapeBipolar(-0.4f, CURVE_EXP, 0.5f));
}

void test_steps_hold_at_a_boundary() {
  Steps s;
  s.count = 4;  // cells 0.25 wide, hysteresis 1/16
  TEST_ASSERT_EQUAL_INT(1, s.step(0.3f));
  TEST_ASSERT_EQUAL_INT(1, s.step(0.26f));
  TEST_ASSERT_EQUAL_INT(1, s.step(0.51f));  // past the edge, not past the hysteresis
  TEST_ASSERT_EQUAL_INT(1, s.step(0.49f));
  TEST_ASSERT_EQUAL_INT(2, s.step(0.6f));
  TEST_ASSERT_EQUAL_INT(2, s.step(0.49f));
  TEST_ASSERT_EQUAL_INT(1, s.step(0.4f));
  TEST_ASSERT_EQUAL_INT(3, s.step(1.0f));
  TEST_ASSERT_EQUAL_INT(0, s.step(0.0f));
}

void test_degree_note_pentatonic() {
  const uint16_t PENTA = 0b001010010101;  // 0 2 4 7 9
  const int want[] = {60, 62, 64, 67, 69, 72, 74};
  for (int d = 0; d < 7; ++d) TEST_ASSERT_EQUAL_INT(want[d], degreeNote(d, 60, PENTA));
  TEST_ASSERT_EQUAL_INT(57, degreeNote(-1, 60, PENTA));
  TEST_ASSERT_EQUAL_INT(48, degreeNote(-5, 60, PENTA));
  TEST_ASSERT_EQUAL_INT(45, degreeNote(-6, 60, PENTA));
  TEST_ASSERT_EQUAL_INT(65, degreeNote(5, 60, 0));  // no mask: chromatic
  TEST_ASSERT_EQUAL_UINT8(127, clampNote(140));
}

// ---------------------------------------------------------------- gates and gestures

void test_hysteresis_and_debounce() {
  Hysteresis h;
  TEST_ASSERT_FALSE(h.update(0.5f));
  TEST_ASSERT_TRUE(h.update(0.6f));
  TEST_ASSERT_FALSE(h.update(0.45f));
  TEST_ASSERT_TRUE(h.update(0.4f));
  TEST_ASSERT_FALSE(h.state);

  Debounce d;
  d.reset(false);
  uint32_t t = 1000;
  // Bounces for 3 ms, then holds.
  for (int i = 0; i < 3; ++i) { TEST_ASSERT_FALSE(d.update(i % 2 == 0, t)); ++t; }
  int changes = 0;
  for (int i = 0; i < 10; ++i) changes += d.update(true, t++);
  TEST_ASSERT_EQUAL_INT(1, changes);
  TEST_ASSERT_TRUE(d.state);
}

// Runs a press pattern through Gestures one millisecond a scan: each pair is (down?, ms).
static uint8_t run(Gestures& g, uint32_t& t, bool down, uint32_t ms) {
  uint8_t all = 0;
  for (uint32_t i = 0; i < ms; ++i) all |= g.update(down, t++);
  return all;
}

void test_gestures_tap_hold_long() {
  Gestures g;
  uint32_t t = 0xFFFFFF00u;  // across the millisecond counter's wrap
  TEST_ASSERT_EQUAL_HEX8(G_PRESS, run(g, t, true, 100));
  TEST_ASSERT_EQUAL_HEX8(G_RELEASE | G_TAP, run(g, t, false, 1));  // no doubles: no wait
  TEST_ASSERT_EQUAL_HEX8(G_PRESS | G_HOLD, run(g, t, true, 500));
  TEST_ASSERT_EQUAL_HEX8(G_LONG, run(g, t, true, 800));
  TEST_ASSERT_EQUAL_HEX8(G_RELEASE, run(g, t, false, 300));  // no tap after a hold
}

void test_gestures_double_waits_for_the_second() {
  Gestures g;
  g.cfg.doubleMs = 250;
  uint32_t t = 0;
  run(g, t, true, 80);
  TEST_ASSERT_EQUAL_HEX8(G_RELEASE, run(g, t, false, 100));  // a tap pending
  TEST_ASSERT_EQUAL_HEX8(G_PRESS, run(g, t, true, 80));
  TEST_ASSERT_EQUAL_HEX8(G_RELEASE | G_DOUBLE, run(g, t, false, 400));
  // A single tap is reported once the double window has passed.
  run(g, t, true, 80);
  TEST_ASSERT_EQUAL_HEX8(G_RELEASE, run(g, t, false, 250));
  TEST_ASSERT_EQUAL_HEX8(G_TAP, run(g, t, false, 2));
  // A second press after the window: the first was a tap, the second a press of its own.
  run(g, t, true, 80);
  run(g, t, false, 200);
  TEST_ASSERT_EQUAL_HEX8(G_TAP | G_PRESS, run(g, t, false, 100) | run(g, t, true, 1));
}

// ---------------------------------------------------------------- touch

static uint8_t feed(TouchSignal& p, uint32_t& t, float raw, uint32_t ms, Lcg* n = nullptr, float noise = 0) {
  uint8_t all = 0;
  for (uint32_t i = 0; i < ms; ++i) all |= p.update(raw + (n ? noise * n->next() : 0), t++);
  return all;
}

void test_touch_baseline_strike_pressure_release() {
  Lcg n;
  TouchSignal p;
  uint32_t t = 0;
  TEST_ASSERT_EQUAL_HEX8(0, feed(p, t, 30000, 20, &n, 60));
  TEST_ASSERT_TRUE(p.ready());
  TEST_ASSERT_FLOAT_WITHIN(60, 30000, p.baseline());
  TEST_ASSERT_EQUAL_HEX8(0, feed(p, t, 30000, 500, &n, 60));  // noise alone never touches

  // A firm touch: +6000 counts (amount 0.8 of the first guess of 7500).
  TEST_ASSERT_EQUAL_HEX8(0, feed(p, t, 36000, 4, &n, 60));  // still in the strike window
  TEST_ASSERT_FALSE(p.touched());
  TEST_ASSERT_EQUAL_HEX8(TOUCH_ON, feed(p, t, 36000, 4, &n, 60));
  TEST_ASSERT_TRUE(p.touched());
  TEST_ASSERT_GREATER_THAN_FLOAT(0.9f, p.velocity());
  float base = p.baseline();
  // Pressing harder: pressure follows within a few time constants; the baseline stays frozen.
  feed(p, t, 37500, 100, &n, 60);
  TEST_ASSERT_FLOAT_WITHIN(0.03f, 1.0f, p.pressure());
  TEST_ASSERT_EQUAL_FLOAT(base, p.baseline());
  feed(p, t, 33000, 100, &n, 60);
  TEST_ASSERT_FLOAT_WITHIN(0.05f, 0.4f, p.pressure());  // the full contact is now the 7500 rise
  TEST_ASSERT_EQUAL_HEX8(TOUCH_OFF, feed(p, t, 30000, 5, &n, 60));
  TEST_ASSERT_FALSE(p.touched());
  TEST_ASSERT_EQUAL_FLOAT(0, p.pressure());
}

// ---------------------------------------------------------------- a bare pin, read three ways (sense.h)

// A finger, foil, a big metal thing, a pressure sensor and two bare contacts, each as the three ways would read it: at
// rest, touched, and how far it wanders, as a share. The first is a protocell's pin; the others are worked out from the
// pull-up and Espressif's figures, not measured.
struct Thing {
  float rest[WAYS], touched[WAYS], wander[WAYS];
};
static bool learnt(const Thing& x, Sensing* out, Learner* l) {
  Lcg n;
  l->begin();
  for (int w = 0; w < WAYS; ++w) {
    for (int i = 0; i < 20; ++i) l->rest(static_cast<Way>(w), logOf(x.rest[w] * (1 + x.wander[w] * n.next())));
    l->touched(static_cast<Way>(w), logOf(x.rest[w]));  // (a round before the finger came)
    l->touched(static_cast<Way>(w), logOf(x.touched[w]));
  }
  return l->result(out);
}

void test_learning_keeps_the_way_that_fits() {
  Learner l;
  Sensing s;
  TEST_ASSERT_TRUE(learnt({{14432, 0.45f, MOST_OHMS}, {94464, 5, MOST_OHMS}, {0.001f, 0.05f, 0}}, &s, &l));
  TEST_ASSERT_TRUE(s.way == Way::Touch && !s.falls);
  TEST_ASSERT_FLOAT_WITHIN(0.02f, std::log(94464.0f / 14432), s.full);
  // so much metal that the count hardly moves: the time to fill it does
  TEST_ASSERT_TRUE(learnt({{200000, 45, MOST_OHMS}, {202000, 52, MOST_OHMS}, {0.002f, 0.004f, 0}}, &s, &l));
  TEST_ASSERT_TRUE(s.way == Way::Charge && !s.falls);
  // it conducts when pressed, which upsets the other two as well
  TEST_ASSERT_TRUE(learnt({{16000, 0.6f, MOST_OHMS}, {400000, 1000, 8000}, {0.001f, 0.05f, 0}}, &s, &l));
  TEST_ASSERT_TRUE(s.way == Way::Resistance && s.falls);
  // a light sensor shaded: its resistance grows
  TEST_ASSERT_TRUE(learnt({{16000, 1000, 5000}, {16000, 1000, 40000}, {0.001f, 0, 0.01f}}, &s, &l));
  TEST_ASSERT_TRUE(s.way == Way::Resistance && !s.falls);
  // nobody touched it
  TEST_ASSERT_FALSE(learnt({{16000, 0.45f, MOST_OHMS}, {16010, 0.46f, MOST_OHMS}, {0.001f, 0.05f, 0}}, &s, &l));
}

void test_a_learnt_pin_feels_light_and_firm_touches_alike() {
  Lcg n;
  TouchSignal p;
  p.cfg = sense({Way::Touch, false, 2.2f});  // learnt from the firmest of the runs, +786 %
  uint32_t t = 0;
  const auto play = [&](float raw, uint32_t ms) {
    uint8_t all = 0;
    for (uint32_t i = 0; i < ms; i += 4, t += 4) all |= p.update(logOf(raw + 16 * n.next()), t);
    return all;
  };
  TEST_ASSERT_EQUAL_HEX8(0, play(16315, 3000));
  TEST_ASSERT_EQUAL_HEX8(TOUCH_ON, play(16315 * 8.86f, 60));
  TEST_ASSERT_TRUE(p.velocity() > 0.99f);
  TEST_ASSERT_EQUAL_HEX8(TOUCH_OFF, play(16315, 60));
  TEST_ASSERT_EQUAL_HEX8(TOUCH_ON, play(18279, 60));  // the lightest, +12 %, after the firmest
  TEST_ASSERT_TRUE(p.velocity() < 0.2f);
  TEST_ASSERT_EQUAL_HEX8(TOUCH_OFF, play(16315, 60));
}

// ---------------------------------------------------------------- a pin that calibrates itself (self_touch.h)

struct SelfRig {
  SelfTouch p;
  Lcg n;
  uint32_t t = 0;
  int ons = 0, offs = 0;
  // Readings around `raw`, each off by up to `wander` as a share
  uint8_t play(float raw, uint32_t ms, float wander = 0.001f) {
    uint8_t all = 0;
    for (uint32_t i = 0; i < ms; i += 4, t += 4) {
      const uint8_t e = p.update(logOf(raw * (1 + wander * n.next())), t);
      ons += (e & TOUCH_ON) != 0, offs += (e & TOUCH_OFF) != 0;
      all |= e;
    }
    return all;
  }
};

// The things clipped to protocell's pin 9 in its runs, by the way that fits each: nobody told it which
void test_a_pin_finds_the_range_of_what_hangs_on_it() {
  static constexpr struct { Way way; float rest, touched; } THINGS[] = {
      {Way::Touch, 52190, 186700}, {Way::Touch, 69340, 177600}, {Way::Touch, 103200, 605800}, {Way::Charge, 0.83f, 2.56f}, {Way::Resistance, MOST_OHMS, 216000}};
  for (const auto& x : THINGS) {
    SelfRig r;
    r.p.begin({x.way, false, 0, 0, 0});
    TEST_ASSERT_EQUAL_HEX8(0, r.play(x.rest, 3000));
    const float all = std::log(x.touched / x.rest);
    for (int k = 0; k < 3; ++k) r.play(x.touched, 100), r.play(x.rest, 100);
    TEST_ASSERT_EQUAL_INT(3, r.ons);
    TEST_ASSERT_EQUAL_INT(3, r.offs);
    TEST_ASSERT_FLOAT_WITHIN(0.02f, std::fabs(all), r.p.found().full);
    r.play(x.touched, 100);
    TEST_ASSERT_TRUE(r.p.velocity() > 0.95f && r.p.pressure() > 0.95f);
    r.play(x.rest, 100);
    r.play(x.rest * std::exp(all * 0.4f), 100);  // softer: less of both
    TEST_ASSERT_FLOAT_WITHIN(0.06f, 0.4f, r.p.velocity());
    TEST_ASSERT_FLOAT_WITHIN(0.06f, 0.4f, r.p.pressure());
  }
}

void test_the_range_follows_the_player() {
  SelfRig r;
  r.p.begin({});
  r.play(16000, 500);
  const auto hit = [&](float ratio) { r.play(16000 * ratio, 60), r.play(16000, 60); };
  for (int k = 0; k < 20; ++k) hit(3);
  TEST_ASSERT_TRUE(r.p.velocity() > 0.9f);
  hit(11);  // one blow: the usual touch still plays well
  hit(3);
  TEST_ASSERT_TRUE(r.p.velocity() > 0.5f);
  for (int k = 0; k < 80; ++k) hit(1.5f);  // a lighter player has the range after a while
  TEST_ASSERT_TRUE(r.p.velocity() > 0.7f);
  for (int k = 0; k < 3; ++k) hit(11);
  TEST_ASSERT_TRUE(r.p.velocity() > 0.8f);
  const int before = r.ons;
  hit(1.12f);  // and the lightest of the runs is still a note
  TEST_ASSERT_EQUAL_INT(before + 1, r.ons);
  TEST_ASSERT_TRUE(r.p.velocity() < 0.15f);
}

// A bowl clipped to the wire while it plays: a note at most, and then the bowl is what rests there. A hand held as long
// isn't: it is never that still.
void test_what_is_clipped_to_a_pin_becomes_its_rest() {
  SelfRig r;
  r.p.begin({});
  r.play(16000, 500);
  r.play(69340, 9000);
  TEST_ASSERT_TRUE(r.p.open());
  TEST_ASSERT_EQUAL_HEX8(TOUCH_OFF, r.play(69340, 2000));
  TEST_ASSERT_EQUAL_HEX8(0, r.play(69340, 5000));
  TEST_ASSERT_EQUAL_HEX8(TOUCH_ON, r.play(177600, 20000, 0.02f));
  TEST_ASSERT_EQUAL_HEX8(TOUCH_OFF, r.play(69340, 100));
  // taken off again: followed down, nothing played, and the bare pin feels the next touch
  TEST_ASSERT_EQUAL_HEX8(0, r.play(16000, 3000));
  TEST_ASSERT_EQUAL_HEX8(TOUCH_ON, r.play(80000, 100));
}

// The wet sponge of the run: the count at its end while touched says so, and its range isn't learned from that; it goes on being
// felt, as a grounded finger that did the same on a bare wire is by the next who isn't
void test_a_thing_that_conducts_is_noticed() {
  SelfRig r;
  r.p.begin({});
  r.play(58720, 500);
  TEST_ASSERT_FALSE(r.p.conducts());
  TEST_ASSERT_EQUAL_HEX8(TOUCH_ON, r.play(4194000, 12000, 0));
  TEST_ASSERT_TRUE(r.p.conducts());
  TEST_ASSERT_EQUAL_HEX8(TOUCH_OFF, r.play(58720, 100));
  TEST_ASSERT_EQUAL_UINT8(1, r.p.found().touches);
  TEST_ASSERT_FLOAT_WITHIN(1e-6f, sensingOf(Way::Touch).full, r.p.found().full);
  TEST_ASSERT_EQUAL_HEX8(TOUCH_ON, r.play(150000, 200));
  TEST_ASSERT_FALSE(r.p.conducts());
  TEST_ASSERT_EQUAL_HEX8(TOUCH_OFF, r.play(58720, 100));
}

// A pin taken for a resistance with nothing on it (a hand at the start, a sensor unplugged) says that it is deaf. One
// that rests open because a touch is what makes it conduct, as learned, doesn't.
void test_a_resistance_that_is_gone_is_noticed() {
  SelfRig bare, gone, sponge;
  bare.p.begin({Way::Resistance, false, 0, 0, 0});
  bare.play(MOST_OHMS, 9000, 0);
  TEST_ASSERT_FALSE(bare.p.bare());
  bare.play(MOST_OHMS, 2000, 0);
  TEST_ASSERT_TRUE(bare.p.bare());
  gone.p.begin({Way::Resistance, false, 0, 0, 0});
  gone.play(90000, 12000);
  TEST_ASSERT_FALSE(gone.p.bare());
  gone.play(MOST_OHMS, 11000, 0);
  TEST_ASSERT_TRUE(gone.p.bare());
  sponge.p.begin({Way::Resistance, true, 0.33f, 0, 1});
  sponge.play(MOST_OHMS, 20000, 0);
  TEST_ASSERT_FALSE(sponge.p.bare());
  TEST_ASSERT_EQUAL_HEX8(TOUCH_ON, sponge.play(216000, 100));
}

// A light sensor: shaded it rises, and a pressure sensor falls. The first touch says which.
void test_a_resistance_goes_either_way() {
  SelfRig light, press;
  light.p.begin({Way::Resistance, false, 0, 0, 0});
  press.p.begin({Way::Resistance, false, 0, 0, 0});
  light.play(5000, 500), press.play(MOST_OHMS, 500, 0);
  TEST_ASSERT_EQUAL_HEX8(TOUCH_ON, light.play(40000, 100));
  TEST_ASSERT_EQUAL_HEX8(TOUCH_ON, press.play(8000, 100));
  TEST_ASSERT_EQUAL_HEX8(TOUCH_OFF, light.play(5000, 100));
  TEST_ASSERT_EQUAL_HEX8(TOUCH_OFF, press.play(MOST_OHMS, 100, 0));
  TEST_ASSERT_TRUE(!light.p.found().falls && press.p.found().falls);
  TEST_ASSERT_EQUAL_HEX8(0, light.play(3000, 1000));  // brighter still is no touch
}

void test_readings_of_a_pin() {
  TEST_ASSERT_FLOAT_WITHIN(1, 45000, ohms(1650));
  TEST_ASSERT_FLOAT_WITHIN(0.1f, MOST_OHMS, ohms(3100));  // an open pin, as far as the ADC reads
  TEST_ASSERT_FLOAT_WITHIN(0.1f, MOST_OHMS, ohms(3050));  // and with something humming on it
  uint32_t times[5] = {108, 5000, 110, 109, 700};  // two fills an interrupt fell into
  TEST_ASSERT_FLOAT_WITHIN(0.01f, 109, fillTime(times, 5));
}

// ---------------------------------------------------------------- proximity (an antenna)

static float feedP(Proximity& p, uint32_t& t, float raw, uint32_t ms) {
  for (uint32_t i = 0; i < ms; ++i) p.update(raw, t++);
  return p.closeness();
}

// The original ESP32's counts fall as a hand comes near (a baseline of 1000, a touch 200 down).
void test_proximity_follows_a_hand() {
  Proximity p;
  p.cfg.falling = true;
  uint32_t t = 0;
  TEST_ASSERT_EQUAL_FLOAT(0, feedP(p, t, 1000, 40));
  TEST_ASSERT_TRUE(p.ready());
  TEST_ASSERT_EQUAL_FLOAT(0, feedP(p, t, 999, 500));  // noise: nothing near
  const float far = feedP(p, t, 990, 200);              // a hand far off: a little
  const float mid = feedP(p, t, 960, 200);
  const float close = feedP(p, t, 920, 200);
  TEST_ASSERT_TRUE(far > 0 && mid > far && close > mid);
  TEST_ASSERT_FLOAT_WITHIN(0.02f, 1.0f, feedP(p, t, 800, 200));  // touched: the whole way
  TEST_ASSERT_TRUE(feedP(p, t, 600, 200) > 0.99f);                // a firmer touch: the range grows
  TEST_ASSERT_TRUE(feedP(p, t, 900, 200) < 0.75f);                // so a near hand reads less now
  // held still near the antenna for a minute: not taken for drift
  const float held = feedP(p, t, 950, 60000);
  TEST_ASSERT_TRUE(held > 0.2f);
  TEST_ASSERT_EQUAL_FLOAT(0, feedP(p, t, 1000, 300));  // gone
  // the room drifts: followed while nothing is near
  feedP(p, t, 1010, 120000);
  TEST_ASSERT_FLOAT_WITHIN(2, 1010, p.baseline());
  TEST_ASSERT_EQUAL_FLOAT(0, p.closeness());
}

void test_touch_light_touch_is_soft_and_blip_is_silent() {
  TouchSignal p;
  uint32_t t = 0;
  feed(p, t, 20000, 20);
  // A light touch: amount 0.3 -> velocity 0.5.
  TEST_ASSERT_EQUAL_HEX8(TOUCH_ON, feed(p, t, 21500, 10));
  TEST_ASSERT_FLOAT_WITHIN(0.02f, 0.5f, p.velocity());
  TEST_ASSERT_EQUAL_HEX8(TOUCH_OFF, feed(p, t, 20000, 5));
  // A blip shorter than the strike window reports nothing at all.
  TEST_ASSERT_EQUAL_HEX8(0, feed(p, t, 24000, 3) | feed(p, t, 20000, 5));
}

void test_touch_baseline_follows_drift_and_drops() {
  TouchSignal p;
  uint32_t t = 0;
  feed(p, t, 20000, 20);
  // Slow upward drift (humidity, a hand nearby): 500 counts over 20 s never touches.
  uint8_t ev = 0;
  for (int i = 0; i < 20000; ++i) ev |= p.update(20000 + i * 0.025f, t++);
  TEST_ASSERT_EQUAL_HEX8(0, ev);
  TEST_ASSERT_FLOAT_WITHIN(150, 20500, p.baseline());
  // A drop (unplugging USB changes the ground) is followed within a second.
  feed(p, t, 18000, 1000);
  TEST_ASSERT_FLOAT_WITHIN(50, 18000, p.baseline());
  TEST_ASSERT_EQUAL_HEX8(TOUCH_ON, feed(p, t, 22000, 10));
}

void test_touch_falling_counts() {
  TouchSignal p;
  p.cfg.falling = true;  // the original ESP32: counts drop with touch
  uint32_t t = 0;
  feed(p, t, 800, 20);
  TEST_ASSERT_EQUAL_HEX8(TOUCH_ON, feed(p, t, 650, 10));
}

// ---------------------------------------------------------------- encoder

void test_quadrature_decoding() {
  Quadrature q;
  // Clockwise: 00 -> 10 -> 11 -> 01 -> 00 (A leads).
  const bool seq[5][2] = {{0, 0}, {1, 0}, {1, 1}, {0, 1}, {0, 0}};
  int sum = 0;
  for (auto& s : seq) sum += q.update(s[0], s[1]);
  TEST_ASSERT_EQUAL_INT(4, sum);
  for (int i = 4; i >= 0; --i) sum += q.update(seq[i][0], seq[i][1]);
  TEST_ASSERT_EQUAL_INT(0, sum);
  TEST_ASSERT_EQUAL_INT(0, q.update(1, 1));  // a skipped state counts nothing
}

void test_detents_keep_partial_counts() {
  Detents d;
  TEST_ASSERT_EQUAL_INT(0, d.step(3));
  TEST_ASSERT_EQUAL_INT(1, d.step(1));
  TEST_ASSERT_EQUAL_INT(0, d.step(-2));  // a wobble at the detent
  TEST_ASSERT_EQUAL_INT(0, d.step(2));
  TEST_ASSERT_EQUAL_INT(-2, d.step(-8));
  TEST_ASSERT_EQUAL_INT(2, d.step(9));
  TEST_ASSERT_EQUAL_INT(1, d.step(3));  // the leftover 1 plus 3
  d.reverse = true;
  TEST_ASSERT_EQUAL_INT(-1, d.step(4));
}

void test_acceleration() {
  Acceleration a;
  uint32_t t = 1000;
  TEST_ASSERT_EQUAL_INT(1, a.apply(1, t));
  TEST_ASSERT_EQUAL_INT(1, a.apply(1, t += 200));  // slow
  TEST_ASSERT_EQUAL_INT(8, a.apply(1, t += 10));   // fast
  int mid = a.apply(1, t += 70);
  TEST_ASSERT_TRUE(mid > 1 && mid < 8);
  TEST_ASSERT_EQUAL_INT(-1, a.apply(-1, t += 10));  // a turn back starts slow
  TEST_ASSERT_EQUAL_INT(0, a.apply(0, t += 10));
}

// ---------------------------------------------------------------- axis and ribbon

void test_axis_rests_quietly_and_reaches_the_ends() {
  Lcg n;
  Axis ax;
  ax.cfg.cal.lo = 150; ax.cfg.cal.hi = 3000;
  uint32_t t = 0;
  int sends = 0;
  for (int i = 0; i < 3000; ++i) sends += ax.update(1500 + 6 * n.next(), t++);  // a pot at rest, ±6 mV
  TEST_ASSERT_LESS_OR_EQUAL_INT(3, sends);
  for (int i = 0; i < 200; ++i) ax.update(3100 + 6 * n.next(), t++);
  TEST_ASSERT_EQUAL_FLOAT(1.0f, ax.value());
  for (int i = 0; i < 200; ++i) ax.update(0, t++);
  TEST_ASSERT_EQUAL_FLOAT(0.0f, ax.value());
}

void test_axis_centred_joystick_with_steps() {
  Axis ax;
  ax.cfg.cal.centered = true;
  ax.cfg.cal.lo = 0; ax.cfg.cal.hi = 3000; ax.cfg.cal.center = 1550;
  ax.cfg.cal.deadzone = 0.08f;
  ax.cfg.smoothing = SMOOTH_NONE;
  uint32_t t = 0;
  ax.update(1600, t++);
  TEST_ASSERT_EQUAL_FLOAT(0.0f, ax.value());
  ax.update(3000, t++);
  TEST_ASSERT_EQUAL_FLOAT(1.0f, ax.value());
  ax.update(0, t++);
  TEST_ASSERT_EQUAL_FLOAT(-1.0f, ax.value());
  ax.cfg.steps = 5;  // octave -2..+2
  TEST_ASSERT_TRUE(ax.update(1550, t++));
  TEST_ASSERT_EQUAL_INT(2, ax.step());
  TEST_ASSERT_FALSE(ax.update(1560, t++));
  TEST_ASSERT_TRUE(ax.update(3000, t++));
  TEST_ASSERT_EQUAL_INT(4, ax.step());
}

void test_ribbon_jumps_on_press_and_holds_on_release() {
  Ribbon r;
  r.position.cfg.cal.lo = 0; r.position.cfg.cal.hi = 1000;
  uint32_t t = 0;
  for (int i = 0; i < 100; ++i) r.update(200, 0.5f, t++);
  TEST_ASSERT_FLOAT_WITHIN(0.01f, 0.2f, r.value());
  TEST_ASSERT_EQUAL_HEX8(4, r.update(500, 0.0f, t++));  // released: no update from the floating wiper
  TEST_ASSERT_FLOAT_WITHIN(0.01f, 0.2f, r.value());
  uint8_t ev = r.update(900, 0.5f, t++);  // pressed elsewhere: straight there
  TEST_ASSERT_EQUAL_HEX8(2 | 1, ev);
  TEST_ASSERT_FLOAT_WITHIN(0.001f, 0.9f, r.value());
}

int main(int, char**) {
  UNITY_BEGIN();
  RUN_TEST(test_calibration_unipolar_reversed_and_deadzone);
  RUN_TEST(test_calibration_centred_halves_scale_on_their_own);
  RUN_TEST(test_range_learner);
  RUN_TEST(test_one_pole_time_constant);
  RUN_TEST(test_one_euro_still_when_held_quick_when_moved);
  RUN_TEST(test_curves_meet_the_ends_and_rise);
  RUN_TEST(test_steps_hold_at_a_boundary);
  RUN_TEST(test_degree_note_pentatonic);
  RUN_TEST(test_hysteresis_and_debounce);
  RUN_TEST(test_gestures_tap_hold_long);
  RUN_TEST(test_gestures_double_waits_for_the_second);
  RUN_TEST(test_touch_baseline_strike_pressure_release);
  RUN_TEST(test_touch_light_touch_is_soft_and_blip_is_silent);
  RUN_TEST(test_touch_baseline_follows_drift_and_drops);
  RUN_TEST(test_touch_falling_counts);
  RUN_TEST(test_learning_keeps_the_way_that_fits);
  RUN_TEST(test_a_learnt_pin_feels_light_and_firm_touches_alike);
  RUN_TEST(test_a_pin_finds_the_range_of_what_hangs_on_it);
  RUN_TEST(test_the_range_follows_the_player);
  RUN_TEST(test_what_is_clipped_to_a_pin_becomes_its_rest);
  RUN_TEST(test_a_thing_that_conducts_is_noticed);
  RUN_TEST(test_a_resistance_that_is_gone_is_noticed);
  RUN_TEST(test_a_resistance_goes_either_way);
  RUN_TEST(test_readings_of_a_pin);
  RUN_TEST(test_proximity_follows_a_hand);
  RUN_TEST(test_quadrature_decoding);
  RUN_TEST(test_detents_keep_partial_counts);
  RUN_TEST(test_acceleration);
  RUN_TEST(test_axis_rests_quietly_and_reaches_the_ends);
  RUN_TEST(test_axis_centred_joystick_with_steps);
  RUN_TEST(test_ribbon_jumps_on_press_and_holds_on_release);
  return UNITY_END();
}
