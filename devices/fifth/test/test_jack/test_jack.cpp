#include <unity.h>

#include "../../src/jack.h"

using fifth::JackSwitch;

void setUp() {}
void tearDown() {}

namespace {
struct Amp {
  bool on = true, works = true;
  int writes = 0;
  bool operator()(bool v) {
    ++writes;
    if (works) on = v;
    return works;
  }
};
}  // namespace

void test_headphones_silence_the_speaker_until_unplugged() {
  JackSwitch j;
  Amp amp;
  for (int i = 0; i < 5; ++i) j.read(false, amp);
  TEST_ASSERT_EQUAL_INT(0, amp.writes);
  for (int i = 0; i < 5; ++i) j.read(true, amp);
  TEST_ASSERT_FALSE(amp.on);
  TEST_ASSERT_EQUAL_INT(1, amp.writes);
  for (int i = 0; i < 5; ++i) j.read(false, amp);
  TEST_ASSERT_TRUE(amp.on);
  TEST_ASSERT_EQUAL_INT(2, amp.writes);
}

void test_a_bounce_changes_nothing() {
  JackSwitch j;
  Amp amp;
  for (int i = 0; i < 10; ++i) j.read(i % 2, amp);
  TEST_ASSERT_EQUAL_INT(0, amp.writes);
}

void test_a_failed_write_is_tried_again() {
  JackSwitch j;
  Amp amp;
  amp.works = false;
  for (int i = 0; i < 3; ++i) j.read(true, amp);
  TEST_ASSERT_TRUE(j.speaker());
  amp.works = true;
  j.read(true, amp);
  TEST_ASSERT_FALSE(amp.on);
  TEST_ASSERT_FALSE(j.speaker());
}

// The speaker ended and begun with the headphones still in: the amplifier is on again, and goes off again.
void test_the_speaker_begun_again_with_headphones_in() {
  JackSwitch j;
  Amp amp;
  for (int i = 0; i < 3; ++i) j.read(true, amp);
  amp.on = true;
  j.speakerBegan();
  j.read(true, amp);
  TEST_ASSERT_FALSE(amp.on);
}

int main() {
  UNITY_BEGIN();
  RUN_TEST(test_headphones_silence_the_speaker_until_unplugged);
  RUN_TEST(test_a_bounce_changes_nothing);
  RUN_TEST(test_a_failed_write_is_tried_again);
  RUN_TEST(test_the_speaker_begun_again_with_headphones_in);
  return UNITY_END();
}
