#include <unity.h>

#include <cstring>

#include <microcell/gear/gm.h>
#include <microcell/ui/widgets.h>

void test_ascii_bar_unipolar() {
  char buf[16];
  mc::ui::formatAsciiBar(buf, sizeof(buf), 0, 0, 127, 8, false);
  TEST_ASSERT_EQUAL_STRING("[--------]", buf);

  mc::ui::formatAsciiBar(buf, sizeof(buf), 64, 0, 127, 8, false);
  TEST_ASSERT_EQUAL_STRING("[====----]", buf);

  mc::ui::formatAsciiBar(buf, sizeof(buf), 127, 0, 127, 8, false);
  TEST_ASSERT_EQUAL_STRING("[========]", buf);

  // Out-of-range values clamp cleanly
  mc::ui::formatAsciiBar(buf, sizeof(buf), -50, 0, 127, 8, false);
  TEST_ASSERT_EQUAL_STRING("[--------]", buf);
  mc::ui::formatAsciiBar(buf, sizeof(buf), 500, 0, 127, 8, false);
  TEST_ASSERT_EQUAL_STRING("[========]", buf);
}

void test_ascii_bar_bipolar_and_guard() {
  char buf[16];
  mc::ui::formatAsciiBar(buf, sizeof(buf), 0, -24, 24, 8, true);
  TEST_ASSERT_EQUAL_STRING("[----|---]", buf); // center marker at index 4 of 8

  mc::ui::formatAsciiBar(buf, sizeof(buf), -24, -24, 24, 8, true);
  TEST_ASSERT_EQUAL_STRING("[|====---]", buf);

  mc::ui::formatAsciiBar(buf, sizeof(buf), 24, -24, 24, 8, true);
  TEST_ASSERT_EQUAL_STRING("[----===|]", buf);

  // Tiny buffer safely outputs empty string without overflow
  char tiny[4] = "xxx";
  mc::ui::formatAsciiBar(tiny, sizeof(tiny), 64, 0, 127, 8, false);
  TEST_ASSERT_EQUAL_STRING("", tiny);
}

void test_sam2695_drum_kit_sanitization() {
  TEST_ASSERT_EQUAL_UINT(5, mc::gm::DRUM_KIT_COUNT);
  TEST_ASSERT_EQUAL_UINT8(0,   mc::gm::sanitizeDrumKit(0));
  TEST_ASSERT_EQUAL_UINT8(16,  mc::gm::sanitizeDrumKit(16));
  TEST_ASSERT_EQUAL_UINT8(40,  mc::gm::sanitizeDrumKit(40));
  TEST_ASSERT_EQUAL_UINT8(48,  mc::gm::sanitizeDrumKit(48));
  TEST_ASSERT_EQUAL_UINT8(127, mc::gm::sanitizeDrumKit(127));

  // Unmapped GS drum kit PCs must snap back to Standard Kit (0)
  TEST_ASSERT_EQUAL_UINT8(0, mc::gm::sanitizeDrumKit(1));
  TEST_ASSERT_EQUAL_UINT8(0, mc::gm::sanitizeDrumKit(8));
  TEST_ASSERT_EQUAL_UINT8(0, mc::gm::sanitizeDrumKit(24));
  TEST_ASSERT_EQUAL_UINT8(0, mc::gm::sanitizeDrumKit(25));
  TEST_ASSERT_EQUAL_UINT8(0, mc::gm::sanitizeDrumKit(56));

  TEST_ASSERT_EQUAL_UINT8(0, mc::gm::drumKitIndex(0));
  TEST_ASSERT_EQUAL_UINT8(1, mc::gm::drumKitIndex(16));
  TEST_ASSERT_EQUAL_UINT8(4, mc::gm::drumKitIndex(127));
  TEST_ASSERT_EQUAL_UINT8(0, mc::gm::drumKitIndex(99));

  TEST_ASSERT_EQUAL_STRING("Power Kit", mc::gm::drumKitName(16));
  TEST_ASSERT_EQUAL_STRING("CM-64/32 Kit", mc::gm::drumKitName(127));
  TEST_ASSERT_EQUAL_STRING("Standard Kit", mc::gm::drumKitName(99));
}

int main(int, char**) {
  UNITY_BEGIN();
  RUN_TEST(test_ascii_bar_unipolar);
  RUN_TEST(test_ascii_bar_bipolar_and_guard);
  RUN_TEST(test_sam2695_drum_kit_sanitization);
  return UNITY_END();
}
