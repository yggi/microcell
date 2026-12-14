#include <unity.h>

#include <microcell/seq/euclid.h>

void setUp() {}
void tearDown() {}

void test_euclid_classic_patterns() {
  TEST_ASSERT_EQUAL_HEX32(0x1111, mc::seq::euclidMask(16, 4, 0));  // 4-on-the-floor
  TEST_ASSERT_EQUAL_HEX32(0x49, mc::seq::euclidMask(8, 3, 0));     // tresillo x..x..x.
  TEST_ASSERT_EQUAL_HEX32(0x92, mc::seq::euclidMask(8, 3, 1));     // rotated right by one
  TEST_ASSERT_EQUAL_HEX32(0x49, mc::seq::euclidMask(8, 3, 8));     // rotation wraps modulo steps
  TEST_ASSERT_EQUAL_HEX32(0, mc::seq::euclidMask(16, 0, 0));
  TEST_ASSERT_EQUAL_HEX32(0xFF, mc::seq::euclidMask(8, 12, 0));    // pulses clamp to steps
  TEST_ASSERT_EQUAL_HEX32(0xFFFFFFFF, mc::seq::euclidMask(32, 32, 0));
  TEST_ASSERT_EQUAL_HEX32(0, mc::seq::euclidMask(0, 3, 0));
}

void test_euclid_lane_accent_and_probability() {
  mc::seq::EuclidGlobals g;
  g.accent = 20;
  g.prob = 50;
  mc::seq::EuclidLane l;
  l.touch(g);
  l.vel = 90;
  l.prob = 80;
  l.pulses = 3;
  l.steps = 8;                                         // x..x..x.
  TEST_ASSERT_TRUE(l.isFirstHit(0));
  TEST_ASSERT_FALSE(l.isFirstHit(3));
  TEST_ASSERT_EQUAL_UINT8(110, mc::seq::hitVelocity(l, 0, g));
  TEST_ASSERT_EQUAL_UINT8(90, mc::seq::hitVelocity(l, 3, g));
  TEST_ASSERT_EQUAL_UINT8(40, mc::seq::hitProbability(l, g)); // 80% lane x 50% global
  l.flips = 0x01;                                      // flip the downbeat away
  TEST_ASSERT_FALSE(l.hitAt(0));
  TEST_ASSERT_TRUE(l.isFirstHit(3));                   // accent moves to the first remaining hit
}

void test_euclid_lane_defaults_and_polymeter() {
  mc::seq::EuclidGlobals g;
  g.defSteps = 5;
  g.defVel = 70;
  mc::seq::EuclidLane l;
  TEST_ASSERT_FALSE(l.isActive());                     // untouched lanes stay silent
  l.touch(g);
  TEST_ASSERT_EQUAL_UINT8(5, l.steps);
  TEST_ASSERT_EQUAL_UINT8(70, l.vel);
  l.steps = 9;
  l.touch(g);                                          // a used lane keeps its own settings
  TEST_ASSERT_EQUAL_UINT8(9, l.steps);
  uint32_t rng = 7;
  for (uint8_t i = 0; i < 9; ++i) TEST_ASSERT_EQUAL_UINT8(i, l.advance(rng)); // own cycle length
  TEST_ASSERT_EQUAL_UINT8(0, l.advance(rng));
  l.pulses = 2;
  TEST_ASSERT_TRUE(l.isActive());
  l.muted = true;
  TEST_ASSERT_FALSE(l.isActive());
}

void test_euclid_mutate_tiers() {
  mc::seq::EuclidGlobals g;
  mc::seq::EuclidLane l;
  l.touch(g);
  l.steps = 16;
  l.pulses = 5;
  uint32_t rng = 3;
  uint32_t base = l.hits();
  for (int i = 0; i < 16 * 50; ++i) l.advance(rng);            // mutate 0: constant
  TEST_ASSERT_EQUAL_HEX32(base, l.hits());

  l.mutate = 20;                                               // low: rotation only
  bool rotated = false;
  for (int i = 0; i < 16 * 200; ++i) {
    l.advance(rng);
    rotated |= (l.mRot != 0);
    TEST_ASSERT_EQUAL_INT8(0, l.mProb);
    TEST_ASSERT_EQUAL_UINT8(5, l.curPulses());
    TEST_ASSERT_EQUAL_UINT8(16, l.curLen());
  }
  TEST_ASSERT_TRUE(rotated);

  l.mutate = 100;                                              // highest: everything, bounded
  bool prob = false, pulses = false, steps = false;
  for (int i = 0; i < 16 * 400; ++i) {
    l.advance(rng);
    prob |= l.mProb != 0;
    pulses |= l.mPulses != 0;
    steps |= l.mSteps != 0;
    TEST_ASSERT_TRUE(l.mProb >= -50 && l.mProb <= 50);
    TEST_ASSERT_TRUE(l.mPulses >= -3 && l.mPulses <= 3);
    TEST_ASSERT_TRUE(l.curLen() >= 12 && l.curLen() <= 20);
    TEST_ASSERT_TRUE(l.curPulses() >= 1 && l.curPulses() <= l.curLen());
  }
  TEST_ASSERT_TRUE(prob && pulses && steps);

  l.mutate = 0;
  l.mutateCycle(rng);                                          // back to 0 snaps to the settings
  TEST_ASSERT_EQUAL_HEX32(base, l.hits());

  mc::seq::EuclidLane silent;                                       // mutation never wakes a 0-pulse lane
  silent.touch(g);
  silent.mutate = 100;
  for (int i = 0; i < 16 * 50; ++i) silent.advance(rng);
  TEST_ASSERT_EQUAL_UINT8(0, silent.curPulses());
}

void test_euclid_lane_rates() {
  mc::seq::EuclidGlobals g;
  mc::seq::EuclidLane l;
  l.touch(g);
  TEST_ASSERT_EQUAL_STRING("1/8", mc::seq::RATE_NAMES[l.rate]);   // new lanes run in 8ths
  TEST_ASSERT_EQUAL_UINT8(12, l.rateTicks());                 // 24 PPQN
  for (uint8_t i = 1; i < mc::seq::RATE_COUNT; ++i) TEST_ASSERT_TRUE(mc::seq::RATE_TICKS[i] < mc::seq::RATE_TICKS[i - 1]); // slow -> fast
  g.defRate = 5;
  mc::seq::EuclidLane m;
  m.touch(g);
  TEST_ASSERT_EQUAL_UINT8(6, m.rateTicks());                  // 1/16 from the new-lane default
}

void test_euclid_long_gates() {
  mc::seq::EuclidLane l;
  char b[8];
  l.gate = 50;  mc::seq::formatGate(l, true, b, sizeof(b));  TEST_ASSERT_EQUAL_STRING("50%", b);
  TEST_ASSERT_EQUAL_UINT8(1, l.ratchets());
  l.gate = 300; mc::seq::formatGate(l, true, b, sizeof(b));  TEST_ASSERT_EQUAL_STRING("3x", b);
  TEST_ASSERT_EQUAL_UINT8(3, l.ratchets());
  l.gate = 250; mc::seq::formatGate(l, false, b, sizeof(b)); TEST_ASSERT_EQUAL_STRING("2.5st", b);
  l.gate = 800; TEST_ASSERT_EQUAL_UINT8(4, l.ratchets()); // drums cap at 4x
}

void test_euclid_arp_modes() {
  mc::seq::EuclidLane l;
  l.addNote(67);
  l.addNote(60);
  l.addNote(64);
  l.addNote(60);                                       // duplicate ignored, notes kept sorted
  TEST_ASSERT_EQUAL_UINT8(3, l.noteCount);
  TEST_ASSERT_EQUAL_UINT8(60, l.notes[0]);
  uint32_t rng = 1;
  uint8_t out[mc::seq::EuclidLane::MAX_NOTES];
  TEST_ASSERT_EQUAL_UINT8(3, mc::seq::arpNotes(l, 0, rng, out)); // Chord: all notes on every hit

  const uint8_t up[4] = {60, 64, 67, 60}, down[4] = {67, 64, 60, 67}, updn[6] = {60, 64, 67, 64, 60, 64};
  l.arp = mc::seq::Arp::Up;
  for (uint8_t i = 0; i < 4; ++i) { TEST_ASSERT_EQUAL_UINT8(1, mc::seq::arpNotes(l, i, rng, out)); TEST_ASSERT_EQUAL_UINT8(up[i], out[0]); }
  l.arp = mc::seq::Arp::Down;
  for (uint8_t i = 0; i < 4; ++i) { mc::seq::arpNotes(l, i, rng, out); TEST_ASSERT_EQUAL_UINT8(down[i], out[0]); }
  l.arp = mc::seq::Arp::UpDown;
  for (uint8_t i = 0; i < 6; ++i) { mc::seq::arpNotes(l, i, rng, out); TEST_ASSERT_EQUAL_UINT8(updn[i], out[0]); }
  l.arp = mc::seq::Arp::Random;
  for (uint8_t i = 0; i < 16; ++i) { mc::seq::arpNotes(l, i, rng, out); TEST_ASSERT_TRUE(out[0] == 60 || out[0] == 64 || out[0] == 67); }
}

int main(int, char**) {
  UNITY_BEGIN();
  RUN_TEST(test_euclid_classic_patterns);
  RUN_TEST(test_euclid_lane_accent_and_probability);
  RUN_TEST(test_euclid_lane_defaults_and_polymeter);
  RUN_TEST(test_euclid_arp_modes);
  RUN_TEST(test_euclid_mutate_tiers);
  RUN_TEST(test_euclid_long_gates);
  RUN_TEST(test_euclid_lane_rates);
  return UNITY_END();
}
