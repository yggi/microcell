#include <unity.h>

#include <cstring>

#include <microcell/out/digital.h>
#include <microcell/out/light.h>

using namespace mc::out;

void setUp() {}
void tearDown() {}

static uint8_t px(const uint8_t* b, int led, int ch) { return b[led * 3 + ch]; }

void test_mapping_serpentine_origin_vertical() {
  Light<12> l;
  TEST_ASSERT_TRUE(l.setGeometry(4, 3));
  TEST_ASSERT_FALSE(l.setGeometry(5, 3));
  l.setMapping(true, 0, false);
  TEST_ASSERT_EQUAL_UINT16(0, l.ledOf(0));
  TEST_ASSERT_EQUAL_UINT16(7, l.ledOf(4));   // row 1 runs back
  TEST_ASSERT_EQUAL_UINT16(4, l.ledOf(7));
  l.setMapping(false, 3, false);              // from the bottom right, rows left to right
  TEST_ASSERT_EQUAL_UINT16(11, l.ledOf(0));
  TEST_ASSERT_EQUAL_UINT16(0, l.ledOf(11));
  l.setMapping(false, 0, true);               // columns first
  TEST_ASSERT_EQUAL_UINT16(3, l.ledOf(1));    // (1,0) starts column 1
  TEST_ASSERT_EQUAL_UINT16(1, l.ledOf(4));    // (0,1)
  // Every mapping is a permutation.
  for (int o = 0; o < 4; ++o) for (int v = 0; v < 2; ++v) for (int s = 0; s < 2; ++s) {
    l.setMapping(s, static_cast<uint8_t>(o), v);
    bool seen[12] = {};
    for (int i = 0; i < 12; ++i) seen[l.ledOf(i)] = true;
    for (bool b : seen) TEST_ASSERT_TRUE(b);
  }
}

void test_flush_order_gamma_and_push() {
  Light<2> l;
  l.setGeometry(2, 1);
  l.setMapping(false, 0, false);
  l.gamma = 1.0f;
  l.ensureGamma(1.0f);
  const uint8_t rgb[6] = {200, 100, 50, 255, 0, 1};
  uint8_t out[6];
  l.colorOrder = 1;  // GRB
  l.flush(rgb, false, out);
  TEST_ASSERT_EQUAL_UINT8(100, px(out, 0, 0));
  TEST_ASSERT_EQUAL_UINT8(200, px(out, 0, 1));
  TEST_ASSERT_EQUAL_UINT8(50, px(out, 0, 2));
  TEST_ASSERT_EQUAL_UINT8(0, px(out, 1, 2));  // 1 is below the table's floor: dark
  // A push raises the gamma (darker mids) and is clamped to 2.7.
  l.colorOrder = 0;
  l.flush(rgb, false, out, 1.0f);
  TEST_ASSERT_TRUE(px(out, 0, 0) < 200);
  TEST_ASSERT_EQUAL_FLOAT(2.7f, l.effectiveGamma(5.0f));
  TEST_ASSERT_EQUAL_FLOAT(0.85f, l.effectiveGamma(-5.0f));
  // A raw frame skips gamma.
  l.flush(rgb, true, out, 1.0f);
  TEST_ASSERT_EQUAL_UINT8(200, px(out, 0, 0));
}

void test_brightness_and_current_cap() {
  Light<64> l;
  l.setGeometry(8, 8);
  l.gamma = 1.0f;
  l.ensureGamma(1.0f);
  uint8_t rgb[64 * 3], out[64 * 3];
  memset(rgb, 255, sizeof(rgb));
  float mA = l.flush(rgb, true, out);
  TEST_ASSERT_EQUAL_FLOAT(0.0f, mA);  // no brightness, no cap: nothing to estimate
  l.maxMilliamps = 400;
  mA = l.flush(rgb, true, out);
  TEST_ASSERT_FLOAT_WITHIN(1.0f, 64 * 60.0f + 64, mA);  // full white, about 3.9 A
  uint32_t sum = 0;
  for (uint8_t v : out) sum += v;
  TEST_ASSERT_TRUE(sum * (20.0f / 255.0f) + 64 <= 401.0f);
  TEST_ASSERT_TRUE(sum > 0);
  l.maxMilliamps = 0;
  l.brightness = 127;
  l.flush(rgb, true, out);
  TEST_ASSERT_EQUAL_UINT8(127, out[0]);
}

void test_test_pattern_and_progress() {
  uint8_t f[20 * 20 * 3];
  testPattern(f, 20, 20);
  TEST_ASSERT_EQUAL_UINT8(255, f[0]);                    // top left red
  TEST_ASSERT_EQUAL_UINT8(255, f[(19) * 3 + 1]);         // top right green
  TEST_ASSERT_EQUAL_UINT8(255, f[(19 * 20) * 3 + 2]);    // bottom left blue
  progress(f, 10, 50);
  TEST_ASSERT_EQUAL_UINT8(255, f[4 * 3 + 2]);
  TEST_ASSERT_EQUAL_UINT8(0, f[5 * 3 + 2]);
}

void test_pulse_and_blink() {
  Pulse p;
  p.widthMs = 5;
  TEST_ASSERT_FALSE(p.update(0));
  p.trigger(0xFFFFFFFEu);
  TEST_ASSERT_TRUE(p.update(1));
  TEST_ASSERT_FALSE(p.update(3));
  Blink b{100, 100, 600, 2};  // two blinks, then a pause: a cycle of 1 s
  TEST_ASSERT_TRUE(b.level(50));
  TEST_ASSERT_FALSE(b.level(150));
  TEST_ASSERT_TRUE(b.level(250));
  TEST_ASSERT_FALSE(b.level(500));
  TEST_ASSERT_TRUE(b.level(1050));
  Blink on{0, 0, 0, 0};
  TEST_ASSERT_TRUE(on.level(123));
  Blink off{};
  TEST_ASSERT_FALSE(off.level(123));
}

int main(int, char**) {
  UNITY_BEGIN();
  RUN_TEST(test_mapping_serpentine_origin_vertical);
  RUN_TEST(test_flush_order_gamma_and_push);
  RUN_TEST(test_brightness_and_current_cap);
  RUN_TEST(test_test_pattern_and_progress);
  RUN_TEST(test_pulse_and_blink);
  return UNITY_END();
}
