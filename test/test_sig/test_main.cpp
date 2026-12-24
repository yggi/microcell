#include <unity.h>

#include <cmath>
#include <cstdlib>

#include <microcell/sig/approach.h>
#include <microcell/sig/contact.h>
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

// ---------------------------------------------------------------- a pin felt all three ways (contact.h)

namespace {
struct Three {
  float counts, us, ohms;
};
struct Pin {
  Contact c;
  Lcg n;
  int ons = 0, offs = 0;
  Three at{};
  // From where it was to `to` in `rise` ms, then there: `ms` in all, wandering as protocell's pins did in its rounds
  uint8_t play(Three to, int ms, float rise = 0, float unrest = 1) {
    const Three from = at.counts > 0 ? at : to;
    uint8_t all = 0;
    for (int k = 0; k < ms; k += 4) {
      const float f = rise > 0 ? std::min(1.0f, static_cast<float>(k + 4) / rise) : 1;
      const auto on = [&](float a, float b, float wander) { return logOf(a) + f * (logOf(b) - logOf(a)) + unrest * wander * n.next(); };
      const float z[WAYS] = {on(from.counts, to.counts, 0.0007f), on(from.us, to.us, 0.006f), std::min(logOf(MOST_OHMS), on(from.ohms, to.ohms, 0.002f))};
      const uint8_t e = c.update(z, 0.004f);
      ons += (e & TOUCH_ON) != 0, offs += (e & TOUCH_OFF) != 0;
      all |= e;
    }
    at = to;
    return all;
  }
};
constexpr float END = 4194303, OPEN = MOST_OHMS;
// What has hung on protocell's pin 9 in its runs, at rest and touched, and what else is meant to play. The touch count's
// range is the same at any length of a reading.
struct Wired {
  const char* name;
  Three rest, touched;
  Way way;
} WIRED[] = {
    {"mesh", {52190, 0.83f, OPEN}, {186700, 2.56f, OPEN}, Way::Touch},
    {"wet sponge", {58720, 0.83f, OPEN}, {END, 0.73f, 216000}, Way::Resistance},
    {"bowl", {69340, 1.10f, OPEN}, {177600, 2.40f, OPEN}, Way::Touch},
    {"more metal, a charge past its time", {103200, 1.563f, OPEN}, {END, 3.123f, OPEN}, Way::Charge},
    {"a wire and a grounded hand", {43000, 0.66f, OPEN}, {END, 0.5f, 80000}, Way::Resistance},
    {"a pressure sensor", {END, 300, 50000}, {END, 300, 5000}, Way::Resistance},
    {"a light sensor, shaded", {END, 300, 5000}, {END, 300, 40000}, Way::Resistance},
    {"the lightest touch of a bare pin", {14433, 0.5f, OPEN}, {16191, 0.52f, OPEN}, Way::Touch},
};
Three part(const Wired& t, float f) {
  const auto of = [f](float a, float b) { return a * std::pow(b / a, f); };
  return {t.touched.counts >= END ? END : of(t.rest.counts, t.touched.counts), of(t.rest.us, t.touched.us), of(t.rest.ohms, t.touched.ohms)};
}
}  // namespace

// Nobody told it what hangs there: silent at rest, and every touch from the first one is a note
void test_every_thing_plays_from_the_first_touch() {
  for (const Wired& t : WIRED) {
    Pin p;
    p.c.begin({});
    TEST_ASSERT_EQUAL_HEX8_MESSAGE(0, p.play(t.rest, 5000), t.name);
    for (int k = 1; k <= 4; ++k) {
      p.play(t.touched, 150, 8);
      TEST_ASSERT_EQUAL_INT_MESSAGE(k, p.ons, t.name);
      if (k > 1) TEST_ASSERT_TRUE_MESSAGE(p.c.pressure() > 0.85f, t.name);
      p.play(t.rest, 150, 8);
      TEST_ASSERT_EQUAL_INT_MESSAGE(k, p.offs, t.name);
    }
    TEST_ASSERT_EQUAL_INT_MESSAGE(static_cast<int>(t.way), static_cast<int>(p.c.found().way), t.name);
    // half as firm is about half the way, and the pressure starts at the threshold
    p.play(part(t, 0.5f), 150, 8);
    if (t.way == Way::Resistance && t.rest.ohms == OPEN) continue;
    TEST_ASSERT_FLOAT_WITHIN_MESSAGE(0.1f, 0.5f, p.c.amount(), t.name);
    TEST_ASSERT_TRUE_MESSAGE(p.c.pressure() > 0.25f && p.c.pressure() < p.c.amount(), t.name);
  }
}

// The mesh struck fast and slow, hard and soft: velocities a player can tell apart
void test_the_strikes_speed_is_the_velocity() {
  const Wired& t = WIRED[0];
  const auto strike = [&](float firm, float rise) {
    Pin p;
    p.c.begin({});
    p.play(t.rest, 1000);
    for (int k = 0; k < 6; ++k) p.play(t.touched, 100, 8), p.play(t.rest, 100, 8);
    p.play(part(t, firm), 150, rise);
    TEST_ASSERT_EQUAL_INT(7, p.ons);
    return p.c.velocity();
  };
  const float hard = strike(1, 8), slower = strike(1, 20), slow = strike(1, 60), soft = strike(0.4f, 8);
  TEST_ASSERT_TRUE(hard > 0.75f);
  TEST_ASSERT_TRUE(slower < 0.7f * hard && slow < 0.7f * slower);
  TEST_ASSERT_TRUE(soft < 0.7f * hard);
}

// A grounded hand once drove a wire's count to its end, and the pin was read by its resistance from then on: deaf to
// anybody who isn't grounded (protocell, 2026-12-22)
void test_no_touch_makes_a_pin_deaf_to_the_next() {
  Pin p;
  p.c.begin({});
  const Three rest{43000, 0.66f, OPEN}, plain{120000, 0.9f, OPEN}, grounded{END, 0.5f, 80000};
  p.play(rest, 1000);
  for (int k = 0; k < 5; ++k) p.play(grounded, 200, 8), p.play(rest, 200, 8);
  for (int k = 0; k < 3; ++k) {
    TEST_ASSERT_EQUAL_HEX8(TOUCH_ON, p.play(plain, 200, 8));
    TEST_ASSERT_TRUE(p.c.pressure() > 0.3f);
    TEST_ASSERT_EQUAL_HEX8(TOUCH_OFF, p.play(rest, 200, 8));
  }
  TEST_ASSERT_TRUE(p.c.pressure() == 0);
}

void test_the_range_follows_the_player() {
  Pin p;
  p.c.begin({});
  const Three rest{16000, 0.6f, OPEN};
  p.play(rest, 500);
  const auto hit = [&](float ratio) {
    p.play({16000 * ratio, 0.6f, OPEN}, 60, 8);
    const float pressure = p.c.pressure();
    p.play(rest, 60, 8);
    return pressure;
  };
  for (int k = 0; k < 20; ++k) hit(3);
  TEST_ASSERT_TRUE(hit(3) > 0.9f);
  hit(11);  // one blow: the usual touch still plays well
  TEST_ASSERT_TRUE(hit(3) > 0.5f);
  for (int k = 0; k < 80; ++k) hit(1.5f);  // a lighter player has the range after a while
  TEST_ASSERT_TRUE(hit(1.5f) > 0.7f);
  for (int k = 0; k < 3; ++k) hit(11);
  const int before = p.ons;
  TEST_ASSERT_TRUE(hit(1.12f) < 0.15f);  // and the lightest of the runs is still a note
  TEST_ASSERT_EQUAL_INT(before + 1, p.ons);
}

// A bowl clipped to the wire while it plays: a note at most, and then the bowl is what rests there. A hand held as long
// isn't: it is never that still.
void test_what_is_clipped_to_a_pin_becomes_its_rest() {
  Pin p;
  p.c.begin({});
  const Three bare{16000, 0.5f, OPEN}, bowl{69340, 1.1f, OPEN}, touched{177600, 2.4f, OPEN};
  p.play(bare, 500);
  TEST_ASSERT_EQUAL_HEX8(TOUCH_ON, p.play(bowl, 9000));
  TEST_ASSERT_EQUAL_HEX8(TOUCH_OFF, p.play(bowl, 2000));
  TEST_ASSERT_EQUAL_HEX8(0, p.play(bowl, 5000));
  TEST_ASSERT_EQUAL_HEX8(TOUCH_ON, p.play(touched, 20000, 8, 20));
  TEST_ASSERT_EQUAL_HEX8(TOUCH_OFF, p.play(bowl, 100));
  // taken off again: followed down, nothing played, and the bare pin feels the next touch
  TEST_ASSERT_EQUAL_HEX8(0, p.play(bare, 3000));
  TEST_ASSERT_EQUAL_HEX8(TOUCH_ON, p.play({80000, 0.7f, OPEN}, 100));
}

// Two contacts shut are as still as a clip, and stay shut; a hand there at the start is let go of
void test_a_contact_held_and_a_hand_at_the_start() {
  Pin button;
  button.c.begin({});
  button.play({43000, 0.66f, OPEN}, 500);
  TEST_ASSERT_EQUAL_HEX8(TOUCH_ON, button.play({END, 300, 10}, 30000));
  TEST_ASSERT_EQUAL_HEX8(TOUCH_OFF, button.play({43000, 0.66f, OPEN}, 100));
  Pin hand;
  hand.c.begin({});
  hand.play({END, 0.9f, 80000}, 500);
  hand.play({43000, 0.66f, OPEN}, 11000);
  TEST_ASSERT_FALSE(hand.c.open());
  TEST_ASSERT_EQUAL_HEX8(TOUCH_ON, hand.play({90000, 0.8f, OPEN}, 100, 8));
}

// Once a touch has said which way a light sensor goes, more light is no touch. A hand coming near slowly isn't noise.
void test_a_side_and_a_slow_hand() {
  Pin light;
  light.c.begin({});
  light.play({END, 300, 5000}, 500);
  light.play({END, 300, 40000}, 100), light.play({END, 300, 5000}, 200);
  TEST_ASSERT_TRUE(light.ons == 1 && !light.c.found().falls);
  TEST_ASSERT_EQUAL_HEX8(0, light.play({END, 300, 3000}, 1000));
  Pin slow;
  slow.c.begin({});
  slow.play({43000, 0.66f, OPEN}, 1000);
  TEST_ASSERT_EQUAL_HEX8(TOUCH_ON, slow.play({48200, 0.66f, OPEN}, 1500, 1000));
}

// Set to one way, the others are not heard
void test_a_pin_set_to_one_way() {
  Pin p;
  p.c.begin({}, 1 << static_cast<int>(Way::Resistance));
  p.play({43000, 0.66f, OPEN}, 500);
  TEST_ASSERT_EQUAL_HEX8(0, p.play({200000, 2, OPEN}, 500));
  TEST_ASSERT_EQUAL_HEX8(TOUCH_ON, p.play({200000, 2, 50000}, 100));
}

// A neighbour still held, or the hand still near, leaves a pin above its rest: the note ends all the same, and the next
// touch is one again (a gate that waits for the rest hangs there)
void test_what_is_left_of_a_touch_holds_no_note() {
  for (const float left : {1.03f, 1.06f, 1.15f, 1.25f}) {
    Pin p;
    p.c.begin({});
    p.play({43000, 0.66f, OPEN}, 1000);
    for (int k = 1; k <= 30; ++k) {
      p.play({90000, 0.8f, OPEN}, 120, 8);
      TEST_ASSERT_EQUAL_INT(k, p.ons);
      p.play({43000 * left, 0.66f, OPEN}, 100, 12);
      TEST_ASSERT_EQUAL_INT(k, p.offs);
    }
    TEST_ASSERT_EQUAL_HEX8(0, p.play({43000 * left, 0.66f, OPEN}, 20000));
    TEST_ASSERT_EQUAL_HEX8(0, p.play({43000, 0.66f, OPEN}, 1000));
    TEST_ASSERT_EQUAL_HEX8(TOUCH_ON, p.play({90000, 0.8f, OPEN}, 100, 8));
  }
}

// A hand over the pin is near, not touching; it lands with one note, and a held note may be eased
void test_near_is_not_touched() {
  Pin p;
  p.c.begin({});
  const Three rest{43000, 0.66f, OPEN}, near{52000, 0.68f, OPEN}, held{186000, 1.1f, OPEN}, eased{75000, 0.75f, OPEN};
  p.play(rest, 1000);
  for (int k = 0; k < 3; ++k) p.play(held, 150, 8), p.play(rest, 300, 8);
  TEST_ASSERT_TRUE(p.c.proximity() < 0.02f);
  TEST_ASSERT_EQUAL_HEX8(0, p.play(near, 800, 500));
  TEST_ASSERT_TRUE(p.c.proximity() > 0.3f && p.c.proximity() < 0.9f && p.c.pressure() == 0);
  TEST_ASSERT_EQUAL_HEX8(TOUCH_ON, p.play(held, 200, 8));
  TEST_ASSERT_TRUE(p.c.pressure() > 0.85f);
  TEST_ASSERT_EQUAL_HEX8(0, p.play(eased, 1500, 700));
  TEST_ASSERT_TRUE(p.c.pressure() > 0.1f && p.c.pressure() < 0.5f);
  TEST_ASSERT_EQUAL_HEX8(TOUCH_OFF, p.play(near, 100, 8));
}

// With its base learned a pin plays at once, and a hand there at the start holds nothing. What drifts is followed so far.
void test_a_base_learned_is_where_it_starts() {
  Contact::Base b;
  b.rest[0] = logOf(43000), b.rest[1] = logOf(0.66f), b.rest[2] = logOf(OPEN), b.known = true;
  Pin hand;
  hand.c.begin({}, Contact::ALL, b);
  TEST_ASSERT_EQUAL_HEX8(0, hand.play({120000, 0.9f, OPEN}, 2000));
  TEST_ASSERT_TRUE(hand.c.proximity() > 0.9f);
  TEST_ASSERT_EQUAL_HEX8(0, hand.play({43000, 0.66f, OPEN}, 60));
  TEST_ASSERT_EQUAL_HEX8(TOUCH_ON, hand.play({120000, 0.9f, OPEN}, 60, 8));
  Pin warm;
  warm.c.begin({}, Contact::ALL, b);
  TEST_ASSERT_EQUAL_HEX8(0, warm.play({47000, 0.66f, OPEN}, 60000, 60000));
  TEST_ASSERT_TRUE(warm.c.proximity() < 0.5f);
  TEST_ASSERT_FLOAT_WITHIN(1e-6f, b.rest[0], warm.c.base().rest[0]);
  TEST_ASSERT_EQUAL_HEX8(TOUCH_ON, warm.play({120000, 0.9f, OPEN}, 60, 8));
}

// The near zone (approach.h), on a hand `mm` off whose effect falls with the square of its distance, and on three things
// a pin may have on it: a bare one, a wire, foil
namespace {
struct Hand {
  Approach a;
  Lcg n;
  float strength, wander = 0.0005f, reach = 0.8f;
  explicit Hand(float s) : strength(s) { a.begin(), away(4000); }
  float read(float up, int ms, bool open = false, bool others = false) {
    float v = 0;
    for (int k = 0; k < ms; k += 4) v = a.update(9.6f + up + wander * n.next(), open, open && k > 8, others, reach, 0.004f);
    return v;
  }
  float at(float mm, int ms = 400, bool others = false) { return read(strength / (1 + mm * mm / 25), ms, false, others); }
  float away(int ms) { return read(0, ms); }
  void strike(float mmPerMs) {
    for (float d = 150; d > 0; d -= 4 * mmPerMs) at(d, 4);
    read(0.8f, 200, true), away(1500);
  }
};
}  // namespace

void test_the_near_zone_learns_where_a_touch_begins() {
  for (const float strength : {0.03f, 0.1f, 0.4f}) {
    Hand h(strength);
    for (const float speed : {0.3f, 1.0f, 0.5f, 0.8f, 0.2f, 1.5f, 0.6f}) h.strike(speed);
    TEST_ASSERT_EQUAL_UINT8(7, h.a.found().touches);
    TEST_ASSERT_EQUAL_UINT16(0, h.a.unseen() + h.a.beside());
    h.read(0.8f, 200, true), h.away(1500);  // (out of nowhere)
    h.at(8, 100, true), h.read(0.8f, 200, true, true), h.away(1500);
    TEST_ASSERT_EQUAL_UINT8(7, h.a.found().touches);
    TEST_ASSERT_EQUAL_UINT16(1, h.a.unseen());
    TEST_ASSERT_EQUAL_UINT16(1, h.a.beside());
    float most = 0;
    for (int k = 0; k < 500; ++k) most = std::fmax(most, h.away(4));
    TEST_ASSERT_EQUAL_FLOAT(0, most);  // nobody there: nothing
    const float far = h.at(15), mid = h.at(8), close = h.at(2);
    TEST_ASSERT_TRUE(mid > far && close >= mid && mid > 0.4f && close > 0.95f);  // whatever hangs on it
    h.away(2000);
    TEST_ASSERT_EQUAL_FLOAT(0, h.at(2, 400, true));  // beside a pin that is touched
    Approach again;
    again.begin(h.a.found());
    TEST_ASSERT_EQUAL_FLOAT(h.a.found().top, again.found().top);
  }
  Hand wire(0.1f);
  TEST_ASSERT_TRUE(wire.at(20) > 0.2f);  // at two centimetres, where the reading has risen by .6 %
  wire.away(1000), wire.reach = 0.1f;
  TEST_ASSERT_EQUAL_FLOAT(0, wire.at(20));
}

void test_the_near_zone_forgets_what_stands_still() {
  Hand h(0.1f);
  float least = 1;
  for (int k = 0; k < 5000; ++k) {  // a hand that hovers for 20 s stays
    const float v = h.at(14 + 3 * std::sin(static_cast<float>(k) * 0.01f), 4);
    if (k > 200) least = std::fmin(least, v);
  }
  TEST_ASSERT_TRUE(least > 0.3f);
  h.away(3000);
  TEST_ASSERT_TRUE(h.read(0.02f, 400) > 0.8f);  // a cup put down
  TEST_ASSERT_EQUAL_FLOAT(0, h.read(0.02f, 12000));
  h.read(0, 3000);  // and taken away
  TEST_ASSERT_TRUE(h.at(8) > 0.8f);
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
  RUN_TEST(test_every_thing_plays_from_the_first_touch);
  RUN_TEST(test_the_strikes_speed_is_the_velocity);
  RUN_TEST(test_no_touch_makes_a_pin_deaf_to_the_next);
  RUN_TEST(test_the_range_follows_the_player);
  RUN_TEST(test_what_is_clipped_to_a_pin_becomes_its_rest);
  RUN_TEST(test_a_contact_held_and_a_hand_at_the_start);
  RUN_TEST(test_a_side_and_a_slow_hand);
  RUN_TEST(test_a_pin_set_to_one_way);
  RUN_TEST(test_what_is_left_of_a_touch_holds_no_note);
  RUN_TEST(test_near_is_not_touched);
  RUN_TEST(test_a_base_learned_is_where_it_starts);
  RUN_TEST(test_the_near_zone_learns_where_a_touch_begins);
  RUN_TEST(test_the_near_zone_forgets_what_stands_still);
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
