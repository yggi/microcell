#include <unity.h>

#include "../../src/ux/euclid.h"
#include "../../src/ux/gestures.h"
#include "../../src/ux/surface_map.h"

void setUp() {}
void tearDown() {}

void test_euclid_classic_patterns() {
  TEST_ASSERT_EQUAL_HEX32(0x1111, ux::euclidMask(16, 4, 0));  // 4-on-the-floor
  TEST_ASSERT_EQUAL_HEX32(0x49, ux::euclidMask(8, 3, 0));     // tresillo x..x..x.
  TEST_ASSERT_EQUAL_HEX32(0x92, ux::euclidMask(8, 3, 1));     // rotated right by one
  TEST_ASSERT_EQUAL_HEX32(0x49, ux::euclidMask(8, 3, 8));     // rotation wraps modulo steps
  TEST_ASSERT_EQUAL_HEX32(0, ux::euclidMask(16, 0, 0));
  TEST_ASSERT_EQUAL_HEX32(0xFF, ux::euclidMask(8, 12, 0));    // pulses clamp to steps
  TEST_ASSERT_EQUAL_HEX32(0xFFFFFFFF, ux::euclidMask(32, 32, 0));
  TEST_ASSERT_EQUAL_HEX32(0, ux::euclidMask(0, 3, 0));
}

void test_euclid_first_hit_accented() {
  uint32_t rng = ux::euclidSeed(1);
  TEST_ASSERT_EQUAL_UINT8(110, ux::euclidVelocity(0, 110, rng));
  rng = ux::euclidSeed(1);
  uint8_t soft = 0;
  for (uint8_t i = 1; i < 16; ++i) {
    uint8_t v = ux::euclidVelocity(i, 50, rng);
    TEST_ASSERT_TRUE(v == 50 || v == 35);
    if (v == 35) ++soft;
  }
  TEST_ASSERT_TRUE(soft > 0);
}

void test_tap_latches_hold_reverts() {
  ux::TapHold th;
  uint8_t action = 0xFF;
  th.press(9, 1000, 1);
  TEST_ASSERT_TRUE(th.isDown(9));
  TEST_ASSERT_FALSE(th.release(9, 1100, action)); // tap: stays engaged
  TEST_ASSERT_EQUAL_UINT8(1, action);
  TEST_ASSERT_FALSE(th.isDown(9));

  th.press(9, 2000, 2);
  TEST_ASSERT_TRUE(th.release(9, 2000 + ux::TapHold::HOLD_MS, action)); // hold: revert
  TEST_ASSERT_EQUAL_UINT8(2, action);

  TEST_ASSERT_FALSE(th.release(9, 3000, action)); // release without press is ignored
}

void test_tap_hold_multiple_pads_independent() {
  ux::TapHold th;
  uint8_t a = 0;
  th.press(8, 0, 1);
  th.press(10, 500, 2);
  TEST_ASSERT_EQUAL_HEX16((1U << 8) | (1U << 10), th.heldMask());
  TEST_ASSERT_TRUE(th.release(8, 600, a));   // held 600 ms
  TEST_ASSERT_FALSE(th.release(10, 600, a)); // tapped 100 ms
  TEST_ASSERT_EQUAL_UINT8(2, a);
}

void test_activity_decay() {
  TEST_ASSERT_EQUAL_UINT8(100, ux::activityLevel(100, 0, 200));
  TEST_ASSERT_EQUAL_UINT8(50, ux::activityLevel(100, 100, 200));
  TEST_ASSERT_EQUAL_UINT8(0, ux::activityLevel(100, 200, 200));
  TEST_ASSERT_EQUAL_UINT8(0, ux::activityLevel(0, 0, 200));
}

void test_channel_pad_colors() {
  ux::Rgb base{0x7F, 0x00, 0x20};
  ux::Rgb idle = ux::channelPad(base, false, 0);
  ux::Rgb sel  = ux::channelPad(base, true, 0);
  ux::Rgb hit  = ux::channelPad(base, false, 127);
  TEST_ASSERT_TRUE(idle.r < sel.r);
  TEST_ASSERT_TRUE(sel == base);
  TEST_ASSERT_TRUE(hit.g > idle.g); // flashes towards white
  TEST_ASSERT_TRUE(ux::instrumentColor(true, false, 33) == ux::instrumentColor(true, true, 0));
  TEST_ASSERT_FALSE(ux::instrumentColor(false, false, 33) == ux::instrumentColor(false, false, 0));
}

void test_surface_map_navigation() {
  using ux::Bank;
  using ux::Mode;
  TEST_ASSERT_EQUAL_UINT8(2, ux::bankCount(Mode::Tracks));
  TEST_ASSERT_EQUAL_UINT8(1, ux::bankCount(Mode::Global));
  TEST_ASSERT_TRUE(ux::bankAt(Mode::Sequence, 0) == Bank::Steps);
  TEST_ASSERT_TRUE(ux::bankAt(Mode::Sequence, 7) == Bank::Cells); // clamps to last bank
  TEST_ASSERT_EQUAL_UINT8(1, ux::bankIndexInMode(Bank::MixL6));
  // Table rows are indexed by their own enum
  for (uint8_t i = 0; i < ux::BANK_COUNT; ++i) {
    TEST_ASSERT_EQUAL_UINT8(i, static_cast<uint8_t>(ux::BANKS[i].bank));
  }
  TEST_ASSERT_TRUE(ux::bankDef(Bank::TrackConfig).guard == ux::Guard::HoldTrackPad);
}

int main(int, char**) {
  UNITY_BEGIN();
  RUN_TEST(test_euclid_classic_patterns);
  RUN_TEST(test_euclid_first_hit_accented);
  RUN_TEST(test_tap_latches_hold_reverts);
  RUN_TEST(test_tap_hold_multiple_pads_independent);
  RUN_TEST(test_activity_decay);
  RUN_TEST(test_channel_pad_colors);
  RUN_TEST(test_surface_map_navigation);
  return UNITY_END();
}
