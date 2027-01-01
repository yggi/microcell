#include <unity.h>

#include <microcell/brain/ux/colors.h>
#include <microcell/brain/ux/surface_map.h>

using namespace mc::brain;

void setUp() {}
void tearDown() {}

void test_drum_lane_colors_by_kind() {
  TEST_ASSERT_TRUE(ux::drumLaneColor(12) == ux::drumLaneColor(13));   // closed + open hat: same kind
  TEST_ASSERT_FALSE(ux::drumLaneColor(8) == ux::drumLaneColor(12));  // kick vs hat
  TEST_ASSERT_TRUE(ux::drumLaneColor(0) == ux::drumLaneColor(14));    // toms
  ux::Rgb d = ux::dimmed(ux::drumLaneColor(8));
  TEST_ASSERT_TRUE(d.r > 0 && d.r < ux::drumLaneColor(8).r);         // empty lanes: dim, not off
}

void test_instrument_colors() {
  TEST_ASSERT_TRUE(ux::instrumentColor(true, false, 33) == ux::instrumentColor(true, true, 0));
  TEST_ASSERT_FALSE(ux::instrumentColor(false, false, 33) == ux::instrumentColor(false, false, 0));
}

void test_surface_map_navigation() {
  using ux::Bank;
  using ux::Mode;
  TEST_ASSERT_EQUAL_UINT8(2, ux::bankCount(Mode::Tracks));
  TEST_ASSERT_EQUAL_UINT8(1, ux::bankCount(Mode::Global));
  TEST_ASSERT_TRUE(ux::bankAt(Mode::Sequence, 0) == Bank::Steps);
  TEST_ASSERT_TRUE(ux::bankAt(Mode::Sequence, 7) == Bank::Scenes); // clamps to last bank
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
  RUN_TEST(test_instrument_colors);
  RUN_TEST(test_surface_map_navigation);
  return UNITY_END();
}
