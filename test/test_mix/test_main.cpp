#include <unity.h>

#include <microcell/mix/solo.h>

namespace {
struct Strip {
  bool muted = false;
  bool solo = false;
};
}  // namespace

void setUp() {}
void tearDown() {}

void test_mute_without_solo() {
  Strip s[4];
  s[1].muted = true;
  TEST_ASSERT_FALSE(mc::mix::anySolo(s));
  TEST_ASSERT_FALSE(mc::mix::effectiveMuted(s, 0));
  TEST_ASSERT_TRUE(mc::mix::effectiveMuted(s, 1));
}

void test_solo_wins_over_mute() {
  Strip s[4];
  s[1].muted = true;
  s[1].solo = true;
  s[2].solo = true;
  TEST_ASSERT_TRUE(mc::mix::anySolo(s));
  TEST_ASSERT_TRUE(mc::mix::effectiveMuted(s, 0));
  TEST_ASSERT_FALSE(mc::mix::effectiveMuted(s, 1));  // soloed and muted: sounds
  TEST_ASSERT_FALSE(mc::mix::effectiveMuted(s, 2));
  TEST_ASSERT_TRUE(mc::mix::effectiveMuted(s, 3));
}

int main(int, char**) {
  UNITY_BEGIN();
  RUN_TEST(test_mute_without_solo);
  RUN_TEST(test_solo_wins_over_mute);
  return UNITY_END();
}
