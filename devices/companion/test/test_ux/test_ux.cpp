#include <unity.h>

#include "../../src/ux/gestures.h"
#include "../../src/ux/surface_map.h"

void setUp() {}
void tearDown() {}

void test_drum_lane_colors_by_kind() {
  TEST_ASSERT_TRUE(ux::drumLaneColor(12) == ux::drumLaneColor(13));   // closed + open hat: same kind
  TEST_ASSERT_FALSE(ux::drumLaneColor(8) == ux::drumLaneColor(12));  // kick vs hat
  TEST_ASSERT_TRUE(ux::drumLaneColor(0) == ux::drumLaneColor(14));    // toms
  ux::Rgb d = ux::dimmed(ux::drumLaneColor(8));
  TEST_ASSERT_TRUE(d.r > 0 && d.r < ux::drumLaneColor(8).r);         // empty lanes: dim, not off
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
  RUN_TEST(test_drum_lane_colors_by_kind);
  RUN_TEST(test_tap_latches_hold_reverts);
  RUN_TEST(test_tap_hold_multiple_pads_independent);
  RUN_TEST(test_activity_decay);
  RUN_TEST(test_channel_pad_colors);
  RUN_TEST(test_surface_map_navigation);
  return UNITY_END();
}
