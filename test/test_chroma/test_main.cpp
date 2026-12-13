#include <unity.h>

#include <cmath>
#include <cstring>

#include <microcell/chroma/field.h>

using namespace mc::chroma;

void setUp() {}
void tearDown() {}

static Field<400> big;
static Field<64> small;
static Field<60> strip;

template <int N>
static uint32_t lit(const Field<N>& f) {
  uint32_t s = 0;
  for (int i = 0; i < f.size() * 3; ++i) s += f.previewRgb[i];
  return s;
}

void test_geometry_is_checked() {
  TEST_ASSERT_FALSE(small.setGeometry(9, 8));   // more than it holds
  TEST_ASSERT_FALSE(small.setGeometry(1, 8));   // a strip is w = leds, h = 1
  TEST_ASSERT_FALSE(small.setGeometry(0, 1));
  TEST_ASSERT_TRUE(small.setGeometry(8, 8));
  TEST_ASSERT_EQUAL_INT(64, small.size());
  TEST_ASSERT_TRUE(big.setGeometry(20, 20));
  TEST_ASSERT_FLOAT_WITHIN(1e-6, 1.0f, big.SPAN_UNIT);  // the reference size
  TEST_ASSERT_TRUE(strip.setGeometry(60, 1));
  TEST_ASSERT_FALSE(strip.HAS_Y);
}

// The demo arp and beat on each geometry: frames light up and the rhythm pushes the gamma (scene
// 0's pump is negative: the beat lightens the frame).
template <int N>
static void play(Field<N>& f, int w, int h) {
  f.setGeometry(w, h);
  f.init();
  f.startRainbow(0);
  f.demoArpOn = true;
  f.percBeatOn = true;
  float maxPush = 0;
  uint32_t maxLit = 0;
  for (int i = 0; i < 240; ++i) {
    TEST_ASSERT_FALSE(f.step(1.0f / 60.0f));
    TEST_ASSERT_FALSE(f.rawFrame);
    maxPush = std::fabs(f.gammaPush) > maxPush ? std::fabs(f.gammaPush) : maxPush;
    uint32_t l = lit(f);
    maxLit = l > maxLit ? l : maxLit;
  }
  TEST_ASSERT_GREATER_THAN_UINT32(static_cast<uint32_t>(f.size()) * 20u, maxLit);
  TEST_ASSERT_GREATER_THAN_FLOAT(0.05f, maxPush);
}

void test_plays_on_20x20_8x8_and_a_strip() {
  play(big, 20, 20);
  play(small, 8, 8);
  play(strip, 60, 1);
}

void test_test_pattern_is_raw() {
  small.setGeometry(8, 8);
  small.init();
  small.testPatternOn = true;
  small.step(0.016f);
  TEST_ASSERT_TRUE(small.rawFrame);
  TEST_ASSERT_EQUAL_UINT8(255, small.previewRgb[0]);
  small.testPatternOn = false;
}

void test_boot_rainbow_is_signalled() {
  small.setGeometry(8, 8);
  small.init();
  TEST_ASSERT_TRUE(small.rainbowActive());
  TEST_ASSERT_TRUE(small.step(0.5f));
  TEST_ASSERT_FLOAT_WITHIN(1e-4, 2.7f, small.rainbowLeft());
  for (int i = 0; i < 10; ++i) small.step(0.5f);
  TEST_ASSERT_FALSE(small.rainbowActive());
}

int main(int, char**) {
  UNITY_BEGIN();
  RUN_TEST(test_geometry_is_checked);
  RUN_TEST(test_plays_on_20x20_8x8_and_a_strip);
  RUN_TEST(test_test_pattern_is_raw);
  RUN_TEST(test_boot_rainbow_is_signalled);
  return UNITY_END();
}
