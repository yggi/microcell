#include <unity.h>

#include <microcell/ota/health.h>

using namespace mc::ota;

void setUp() {}
void tearDown() {}

static HealthPolicy pending(uint32_t now = 1000) {
  HealthPolicy p;
  p.begin(true, BASE_CHECKS, now);
  return p;
}

static void passAll(HealthPolicy& p) {
  p.pass(CHECK_SETUP);
  p.pass(CHECK_CONTROLS);
  p.pass(CHECK_LOOP);
}

void test_an_app_not_just_updated_is_left_alone() {
  HealthPolicy p;
  p.begin(false, BASE_CHECKS, 0);
  TEST_ASSERT_EQUAL(Verdict::NotPending, p.step(0));
  TEST_ASSERT_EQUAL(Verdict::NotPending, p.step(10 * 60 * 1000));
  TEST_ASSERT_FALSE(p.isPending());
}

void test_kept_only_after_its_checks_and_the_settle_time() {
  HealthPolicy p = pending(1000);
  passAll(p);
  TEST_ASSERT_EQUAL(Verdict::Waiting, p.step(1000 + p.settleMs - 1));
  TEST_ASSERT_EQUAL(Verdict::Keep, p.step(1000 + p.settleMs));
  TEST_ASSERT_EQUAL(Verdict::NotPending, p.step(1000 + p.settleMs + 1));
}

void test_waits_on_an_outstanding_check_then_rolls_back_at_the_deadline() {
  HealthPolicy p = pending(0);
  p.pass(CHECK_CONTROLS);
  p.pass(CHECK_LOOP);
  TEST_ASSERT_EQUAL(Verdict::Waiting, p.step(p.settleMs));
  TEST_ASSERT_EQUAL_UINT32(checkBit(CHECK_SETUP), p.outstanding());
  TEST_ASSERT_EQUAL(Verdict::Waiting, p.step(p.deadlineMs - 1));
  TEST_ASSERT_EQUAL(Verdict::RollBack, p.step(p.deadlineMs));
  TEST_ASSERT_EQUAL(Verdict::NotPending, p.step(p.deadlineMs + 1));
}

void test_a_failed_check_rolls_back_at_once() {
  HealthPolicy p = pending(0);
  passAll(p);
  p.fail(CHECK_CONTROLS);
  TEST_ASSERT_EQUAL(Verdict::RollBack, p.step(1));
}

void test_a_required_host_confirmation_holds_the_verdict() {
  HealthPolicy p = pending(0);
  p.require(CHECK_HOST);
  passAll(p);
  TEST_ASSERT_EQUAL(Verdict::Waiting, p.step(p.settleMs));
  p.pass(CHECK_HOST);
  TEST_ASSERT_EQUAL(Verdict::Keep, p.step(p.settleMs + 1));
}

void test_device_checks_count_like_the_base_ones() {
  HealthPolicy p;
  p.begin(true, BASE_CHECKS | checkBit(DEVICE_CHECKS + 2), 0);
  passAll(p);
  TEST_ASSERT_EQUAL(Verdict::Waiting, p.step(p.settleMs));
  p.pass(DEVICE_CHECKS + 2);
  TEST_ASSERT_EQUAL(Verdict::Keep, p.step(p.settleMs));
}

void test_millis_wrapping_is_survived() {
  HealthPolicy p = pending(0xFFFFF000u);
  passAll(p);
  TEST_ASSERT_EQUAL(Verdict::Waiting, p.step(0xFFFFF000u + 100));
  TEST_ASSERT_EQUAL(Verdict::Keep, p.step(0xFFFFF000u + p.settleMs)); // wraps past zero
}

int main() {
  UNITY_BEGIN();
  RUN_TEST(test_an_app_not_just_updated_is_left_alone);
  RUN_TEST(test_kept_only_after_its_checks_and_the_settle_time);
  RUN_TEST(test_waits_on_an_outstanding_check_then_rolls_back_at_the_deadline);
  RUN_TEST(test_a_failed_check_rolls_back_at_once);
  RUN_TEST(test_a_required_host_confirmation_holds_the_verdict);
  RUN_TEST(test_device_checks_count_like_the_base_ones);
  RUN_TEST(test_millis_wrapping_is_survived);
  return UNITY_END();
}
