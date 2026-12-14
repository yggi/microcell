#include <unity.h>

#include "../../src/checks.h"

using namespace fifth;

void setUp() {}
void tearDown() {}

static const CheckDecl USB = {"usb_host", "USB-A host", "devices enumerate", Verdict::Auto};

void test_status_moves_and_reports_changes() {
  CheckState st;
  TEST_ASSERT_TRUE(setStatus(st, Status::Running, "waiting", 10));
  TEST_ASSERT_FALSE(setStatus(st, Status::Running, "waiting", 20));
  TEST_ASSERT_EQUAL_UINT32(10, st.changedMs);
  TEST_ASSERT_TRUE(setStatus(st, Status::Running, "1 device", 30));
  TEST_ASSERT_TRUE(setStatus(st, Status::Pass, nullptr, 40));
  TEST_ASSERT_EQUAL_STRING("1 device", st.detail);
  TEST_ASSERT_FALSE(setDetail(st, "1 device"));
  TEST_ASSERT_TRUE(setDetail(st, "2 devices"));
  TEST_ASSERT_EQUAL(Status::Pass, st.status);
}

void test_detail_is_cut_not_overrun() {
  CheckState st;
  char longText[200];
  memset(longText, 'x', sizeof(longText) - 1);
  longText[sizeof(longText) - 1] = '\0';
  setStatus(st, Status::Fail, longText, 1);
  TEST_ASSERT_EQUAL_size_t(sizeof(st.detail) - 1, strlen(st.detail));
}

void test_report_and_summary_lines() {
  CheckState st;
  setStatus(st, Status::Pass, "2 devices, 1 MIDI", 1);
  char line[160];
  reportLine(line, sizeof(line), USB, st);
  TEST_ASSERT_EQUAL_STRING("fifth check usb_host pass: 2 devices, 1 MIDI", line);
  CheckState bare;
  reportLine(line, sizeof(line), USB, bare);
  TEST_ASSERT_EQUAL_STRING("fifth check usb_host untested", line);

  CheckState all[4];
  setStatus(all[0], Status::Pass, nullptr, 1);
  setStatus(all[1], Status::Fail, nullptr, 1);
  setStatus(all[2], Status::Skipped, nullptr, 1);
  Tally t = tally(all, 4);
  summaryLine(line, sizeof(line), t);
  TEST_ASSERT_EQUAL_STRING("fifth summary 1 pass, 1 FAIL, 1 skipped, 1 open", line);
}

void test_level_bar() {
  char bar[16];
  levelBar(bar, sizeof(bar), 0.5f, 10);
  TEST_ASSERT_EQUAL_STRING("[#####-----]", bar);
  levelBar(bar, sizeof(bar), 2.0f, 4);
  TEST_ASSERT_EQUAL_STRING("[####]", bar);
  levelBar(bar, 4, 0.5f, 10);
  TEST_ASSERT_EQUAL_STRING("", bar);
}

void test_jitter_meter() {
  JitterMeter j;
  j.reset(1000);
  j.tick(0);
  j.tick(1000);
  j.tick(2300);  // 300 late
  j.tick(2900);  // 400 early
  TEST_ASSERT_EQUAL_UINT32(3, j.ticks());
  TEST_ASSERT_EQUAL_UINT32(400, j.worstUs());
  TEST_ASSERT_EQUAL_UINT32(233, j.meanUs());
}

int main() {
  UNITY_BEGIN();
  RUN_TEST(test_status_moves_and_reports_changes);
  RUN_TEST(test_detail_is_cut_not_overrun);
  RUN_TEST(test_report_and_summary_lines);
  RUN_TEST(test_level_bar);
  RUN_TEST(test_jitter_meter);
  return UNITY_END();
}
