#include <unity.h>

#include <microcell/in/resistive_touch.h>

using namespace mc::in;

void setUp() {}
void tearDown() {}

// A panel as one might be wired: raw y follows the screen's x (reversed), raw x the screen's y.
static RawTouch panel(int sx, int sy) {
  RawTouch r;
  r.y = static_cast<int16_t>(3800 - sx * 3500 / 319);
  r.x = static_cast<int16_t>(300 + sy * 3400 / 239);
  r.z = 900;
  return r;
}

void test_fit_finds_swapped_reversed_axes_and_maps_back() {
  int16_t tx[4], ty[4];
  TouchCalibration::targets(320, 240, 20, tx, ty);
  TEST_ASSERT_EQUAL_INT16(299, tx[3]);
  TEST_ASSERT_EQUAL_INT16(219, ty[2]);
  RawTouch raw[4];
  for (int i = 0; i < 4; ++i) raw[i] = panel(tx[i], ty[i]);
  TouchCalibration c;
  TEST_ASSERT_TRUE(c.fit(320, 240, 20, raw));
  TEST_ASSERT_TRUE(c.swap);
  int x, y;
  c.map(panel(160, 120), 320, 240, x, y);
  TEST_ASSERT_INT_WITHIN(2, 160, x);
  TEST_ASSERT_INT_WITHIN(2, 120, y);
  c.map(panel(5, 235), 320, 240, x, y);
  TEST_ASSERT_INT_WITHIN(2, 5, x);
  TEST_ASSERT_INT_WITHIN(2, 235, y);
  // off the panel's edge: clamped
  RawTouch far = panel(0, 0);
  far.y = 4095;
  c.map(far, 320, 240, x, y);
  TEST_ASSERT_EQUAL_INT(0, x);
}

void test_straight_panel_is_not_swapped() {
  int16_t tx[4], ty[4];
  TouchCalibration::targets(320, 240, 20, tx, ty);
  RawTouch raw[4];
  for (int i = 0; i < 4; ++i) {
    raw[i].x = static_cast<int16_t>(200 + tx[i] * 11);
    raw[i].y = static_cast<int16_t>(250 + ty[i] * 15);
  }
  TouchCalibration c;
  TEST_ASSERT_TRUE(c.fit(320, 240, 20, raw));
  TEST_ASSERT_FALSE(c.swap);
  RawTouch m;
  m.x = 200 + 100 * 11;
  m.y = 250 + 50 * 15;
  int x, y;
  c.map(m, 320, 240, x, y);
  TEST_ASSERT_INT_WITHIN(1, 100, x);
  TEST_ASSERT_INT_WITHIN(1, 50, y);
}

void test_taps_in_one_place_are_refused() {
  RawTouch raw[4];
  for (auto& r : raw) r.x = 2000, r.y = 2000;
  TouchCalibration c;
  TEST_ASSERT_FALSE(c.fit(320, 240, 20, raw));
  TEST_ASSERT_FALSE(c.valid);
}

void test_median3() {
  TEST_ASSERT_EQUAL_INT16(5, median3(9, 5, 1));
  TEST_ASSERT_EQUAL_INT16(5, median3(5, 5, 100));
  TEST_ASSERT_EQUAL_INT16(7, median3(3, 7, 8));
}

int main() {
  UNITY_BEGIN();
  RUN_TEST(test_fit_finds_swapped_reversed_axes_and_maps_back);
  RUN_TEST(test_straight_panel_is_not_swapped);
  RUN_TEST(test_taps_in_one_place_are_refused);
  RUN_TEST(test_median3);
  return UNITY_END();
}
