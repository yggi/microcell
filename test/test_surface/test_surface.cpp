#include <unity.h>

#include <microcell/surface/nav.h>
#include <microcell/surface/pads.h>

namespace ux = mc::surface;

void setUp() {}
void tearDown() {}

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

void test_channel_pad_ramp() {
  ux::Rgb base{0x7F, 0x00, 0x20};
  ux::Rgb idle = ux::channelPad(base, false, 0);
  ux::Rgb sel  = ux::channelPad(base, true, 0);
  ux::Rgb hit  = ux::channelPad(base, false, 127);
  TEST_ASSERT_TRUE(idle.r < sel.r);
  TEST_ASSERT_TRUE(sel == base);
  TEST_ASSERT_TRUE(hit.g > idle.g); // flashes towards white
  ux::Rgb d = ux::dimmed(base);
  TEST_ASSERT_TRUE(d.r > 0 && d.r < base.r); // dim, not off
}

enum class M : uint8_t { A, B, C };
struct Row {
  M mode;
  const char* name;
};
const Row ROWS[] = {{M::A, "a1"}, {M::A, "a2"}, {M::B, "b1"}, {M::C, "c1"}, {M::B, "b2"}};

// Banks are found by mode in table order; each mode keeps its own choice; the mode before a jump is kept.
void test_nav_walks_banks_by_mode() {
  mc::surface::Nav<Row, 5, 3> nav(ROWS);
  TEST_ASSERT_EQUAL_STRING("a1", nav.def().name);
  nav.select(1);
  TEST_ASSERT_EQUAL_STRING("a2", nav.def().name);
  nav.enter(M::B);
  TEST_ASSERT_EQUAL_UINT8(2, nav.count());
  nav.select(7);  // clamps to the mode's last bank
  TEST_ASSERT_EQUAL_STRING("b2", nav.def().name);
  TEST_ASSERT_EQUAL_UINT32(4, nav.current());
  TEST_ASSERT_TRUE(nav.previousMode() == M::A);
  nav.enter(M::A);
  TEST_ASSERT_EQUAL_STRING("a2", nav.def().name);  // remembered
  TEST_ASSERT_TRUE(nav.previousMode() == M::B);
}

int main(int, char**) {
  UNITY_BEGIN();
  RUN_TEST(test_tap_latches_hold_reverts);
  RUN_TEST(test_tap_hold_multiple_pads_independent);
  RUN_TEST(test_activity_decay);
  RUN_TEST(test_channel_pad_ramp);
  RUN_TEST(test_nav_walks_banks_by_mode);
  return UNITY_END();
}
