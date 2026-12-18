// The pure parts of vox-cell's hardware test, on the computer: the bench's pad and reverb, the
// coloured Game of Life, the GT911's point bytes.
#include <unity.h>

#include <cmath>

#include <microcell/in/gt911.h>

#include "../../src/bench.h"
#include "../../src/life.h"

using namespace voxcell;

void setUp() {}
void tearDown() {}

void test_pad_swells_rings_out_and_stays_in_range() {
  static bench::Pad<12> pad;
  pad.start(12, 7);
  float buf[128 * 2];
  float early = 0, full = 0, tail = 0;
  for (int b = 0; b < 48000 * 8 / 128; ++b) {
    if (b == 48000 * 4 / 128) pad.releaseAll();
    pad.render(buf, 128);
    float peak = 0;
    for (float v : buf) {
      TEST_ASSERT_FALSE(std::isnan(v));
      peak = std::fmax(peak, std::fabs(v));
    }
    if (b < 20) early = std::fmax(early, peak);
    if (b > 48000 * 3 / 128 && b < 48000 * 4 / 128) full = std::fmax(full, peak);
    if (b > 48000 * 8 / 128 - 20) tail = std::fmax(tail, peak);
  }
  TEST_ASSERT_TRUE(early < full);  // a 2 s swell
  TEST_ASSERT_TRUE(full > 0.2f && full < 4.0f);
  TEST_ASSERT_TRUE(tail < full * 0.5f);  // 4 s after the release it has mostly rung out
}

void test_pcm_soft_clips() {
  const float in[4] = {0.0f, 100.0f, -100.0f, 0.5f};
  int16_t out[4];
  bench::toPcm(in, out, 2, 1.0f);
  TEST_ASSERT_EQUAL_INT16(0, out[0]);
  TEST_ASSERT_TRUE(out[1] > 32000 && out[2] < -32000);
  TEST_ASSERT_TRUE(out[3] > 10000 && out[3] < 12000);  // 0.5 / 1.5
}

void test_life_blinker_and_colour_majority() {
  static Life<8, 8> life;
  std::memset(life.state, 0, sizeof(life.state));
  // a blinker: two colour-3 cells and one colour-5: the newborns take colour 3
  life.state[3 * 8 + 2] = 3;
  life.state[3 * 8 + 3] = 5;
  life.state[3 * 8 + 4] = 3;
  TEST_ASSERT_EQUAL_INT(3, life.step());
  TEST_ASSERT_EQUAL_UINT8(3, life.state[2 * 8 + 3]);
  TEST_ASSERT_EQUAL_UINT8(5, life.state[3 * 8 + 3]);  // the middle survives in its own colour
  TEST_ASSERT_EQUAL_UINT8(3, life.state[4 * 8 + 3]);
  TEST_ASSERT_EQUAL_INT(2, life.births);
  life.step();
  TEST_ASSERT_EQUAL_UINT8(0, life.state[2 * 8 + 3]);
}

void test_life_fades_and_says_what_changed() {
  static Life<4, 4> life;
  std::memset(life.state, 0, sizeof(life.state));
  std::memset(life.glow, 0, sizeof(life.glow));
  life.state[5] = 2;
  TEST_ASSERT_EQUAL_INT(1, life.fade(64));
  TEST_ASSERT_TRUE(life.changed[5]);
  TEST_ASSERT_EQUAL_UINT8(63, life.glow[5]);
  for (int i = 0; i < 200; ++i) life.fade(64);
  TEST_ASSERT_EQUAL_UINT8(255, life.glow[5]);
  TEST_ASSERT_EQUAL_INT(0, life.fade(64));
  life.state[5] = 0;
  life.fade(64);
  TEST_ASSERT_TRUE(life.glow[5] < 255);
  TEST_ASSERT_EQUAL_UINT8(1, life.hue[5]);  // a dying cell keeps its colour
}

void test_gt911_status_and_points() {
  TEST_ASSERT_EQUAL_INT(-1, mc::in::gt911::pointsIn(0x02));  // not ready
  TEST_ASSERT_EQUAL_INT(0, mc::in::gt911::pointsIn(0x80));   // every finger lifted
  TEST_ASSERT_EQUAL_INT(3, mc::in::gt911::pointsIn(0x83));
  TEST_ASSERT_EQUAL_INT(5, mc::in::gt911::pointsIn(0x8F));   // never more than five
  const uint8_t raw[8] = {2, 0xDF, 0x01, 0x10, 0x00, 0x20, 0x00, 0};
  const mc::in::TouchPoint p = mc::in::gt911::parsePoint(raw);
  TEST_ASSERT_EQUAL_UINT8(2, p.id);
  TEST_ASSERT_EQUAL_INT16(479, p.x);
  TEST_ASSERT_EQUAL_INT16(16, p.y);
  TEST_ASSERT_EQUAL_UINT16(32, p.size);
}

int main() {
  UNITY_BEGIN();
  RUN_TEST(test_pad_swells_rings_out_and_stays_in_range);
  RUN_TEST(test_pcm_soft_clips);
  RUN_TEST(test_life_blinker_and_colour_majority);
  RUN_TEST(test_life_fades_and_says_what_changed);
  RUN_TEST(test_gt911_status_and_points);
  return UNITY_END();
}
