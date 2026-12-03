#include <unity.h>

#include "../../src/ux/euclid.h"
#include "../../src/ux/gestures.h"
#include "../../src/ux/surface_map.h"

void setUp() {}
void tearDown() {}

void test_euclid_classic_patterns() {
  TEST_ASSERT_EQUAL_HEX32(0x1111, ux::euclidMask(16, 4, 0));  // 4-on-the-floor
  TEST_ASSERT_EQUAL_HEX32(0x49, ux::euclidMask(8, 3, 0));     // tresillo x..x..x.
  TEST_ASSERT_EQUAL_HEX32(0x92, ux::euclidMask(8, 3, 1));     // rotated right by one
  TEST_ASSERT_EQUAL_HEX32(0x49, ux::euclidMask(8, 3, 8));     // rotation wraps modulo steps
  TEST_ASSERT_EQUAL_HEX32(0, ux::euclidMask(16, 0, 0));
  TEST_ASSERT_EQUAL_HEX32(0xFF, ux::euclidMask(8, 12, 0));    // pulses clamp to steps
  TEST_ASSERT_EQUAL_HEX32(0xFFFFFFFF, ux::euclidMask(32, 32, 0));
  TEST_ASSERT_EQUAL_HEX32(0, ux::euclidMask(0, 3, 0));
}

void test_euclid_lane_accent_and_probability() {
  ux::EuclidGlobals g;
  g.accent = 20;
  g.prob = 50;
  ux::EuclidLane l;
  l.touch(g);
  l.vel = 90;
  l.prob = 80;
  l.pulses = 3;
  l.steps = 8;                                         // x..x..x.
  TEST_ASSERT_TRUE(l.isFirstHit(0));
  TEST_ASSERT_FALSE(l.isFirstHit(3));
  TEST_ASSERT_EQUAL_UINT8(110, ux::hitVelocity(l, 0, g));
  TEST_ASSERT_EQUAL_UINT8(90, ux::hitVelocity(l, 3, g));
  TEST_ASSERT_EQUAL_UINT8(40, ux::hitProbability(l, g)); // 80% lane x 50% global
  l.flips = 0x01;                                      // flip the downbeat away
  TEST_ASSERT_FALSE(l.hitAt(0));
  TEST_ASSERT_TRUE(l.isFirstHit(3));                   // accent moves to the first remaining hit
}

void test_euclid_lane_defaults_and_polymeter() {
  ux::EuclidGlobals g;
  g.defSteps = 5;
  g.defVel = 70;
  ux::EuclidLane l;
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
  ux::EuclidGlobals g;
  ux::EuclidLane l;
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

  ux::EuclidLane silent;                                       // mutation never wakes a 0-pulse lane
  silent.touch(g);
  silent.mutate = 100;
  for (int i = 0; i < 16 * 50; ++i) silent.advance(rng);
  TEST_ASSERT_EQUAL_UINT8(0, silent.curPulses());
}

void test_euclid_lane_rates() {
  ux::EuclidGlobals g;
  ux::EuclidLane l;
  l.touch(g);
  TEST_ASSERT_EQUAL_STRING("1/8", ux::RATE_NAMES[l.rate]);   // new lanes run in 8ths
  TEST_ASSERT_EQUAL_UINT8(12, l.rateTicks());                 // 24 PPQN
  for (uint8_t i = 1; i < ux::RATE_COUNT; ++i) TEST_ASSERT_TRUE(ux::RATE_TICKS[i] < ux::RATE_TICKS[i - 1]); // slow -> fast
  g.defRate = 5;
  ux::EuclidLane m;
  m.touch(g);
  TEST_ASSERT_EQUAL_UINT8(6, m.rateTicks());                  // 1/16 from the new-lane default
}

void test_euclid_long_gates() {
  ux::EuclidLane l;
  char b[8];
  l.gate = 50;  ux::formatGate(l, true, b, sizeof(b));  TEST_ASSERT_EQUAL_STRING("50%", b);
  TEST_ASSERT_EQUAL_UINT8(1, l.ratchets());
  l.gate = 300; ux::formatGate(l, true, b, sizeof(b));  TEST_ASSERT_EQUAL_STRING("3x", b);
  TEST_ASSERT_EQUAL_UINT8(3, l.ratchets());
  l.gate = 250; ux::formatGate(l, false, b, sizeof(b)); TEST_ASSERT_EQUAL_STRING("2.5st", b);
  l.gate = 800; TEST_ASSERT_EQUAL_UINT8(4, l.ratchets()); // drums cap at 4x
}

void test_drum_lane_colors_by_kind() {
  TEST_ASSERT_TRUE(ux::drumLaneColor(12) == ux::drumLaneColor(13));   // closed + open hat: same kind
  TEST_ASSERT_FALSE(ux::drumLaneColor(8) == ux::drumLaneColor(12));  // kick vs hat
  TEST_ASSERT_TRUE(ux::drumLaneColor(0) == ux::drumLaneColor(14));    // toms
  ux::Rgb d = ux::dimmed(ux::drumLaneColor(8));
  TEST_ASSERT_TRUE(d.r > 0 && d.r < ux::drumLaneColor(8).r);         // empty lanes: dim, not off
}

void test_euclid_arp_modes() {
  ux::EuclidLane l;
  l.addNote(67);
  l.addNote(60);
  l.addNote(64);
  l.addNote(60);                                       // duplicate ignored, notes kept sorted
  TEST_ASSERT_EQUAL_UINT8(3, l.noteCount);
  TEST_ASSERT_EQUAL_UINT8(60, l.notes[0]);
  uint32_t rng = 1;
  uint8_t out[ux::EuclidLane::MAX_NOTES];
  TEST_ASSERT_EQUAL_UINT8(3, ux::arpNotes(l, 0, rng, out)); // Chord: all notes on every hit

  const uint8_t up[4] = {60, 64, 67, 60}, down[4] = {67, 64, 60, 67}, updn[6] = {60, 64, 67, 64, 60, 64};
  l.arp = ux::Arp::Up;
  for (uint8_t i = 0; i < 4; ++i) { TEST_ASSERT_EQUAL_UINT8(1, ux::arpNotes(l, i, rng, out)); TEST_ASSERT_EQUAL_UINT8(up[i], out[0]); }
  l.arp = ux::Arp::Down;
  for (uint8_t i = 0; i < 4; ++i) { ux::arpNotes(l, i, rng, out); TEST_ASSERT_EQUAL_UINT8(down[i], out[0]); }
  l.arp = ux::Arp::UpDown;
  for (uint8_t i = 0; i < 6; ++i) { ux::arpNotes(l, i, rng, out); TEST_ASSERT_EQUAL_UINT8(updn[i], out[0]); }
  l.arp = ux::Arp::Random;
  for (uint8_t i = 0; i < 16; ++i) { ux::arpNotes(l, i, rng, out); TEST_ASSERT_TRUE(out[0] == 60 || out[0] == 64 || out[0] == 67); }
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
  RUN_TEST(test_euclid_classic_patterns);
  RUN_TEST(test_euclid_lane_accent_and_probability);
  RUN_TEST(test_euclid_lane_defaults_and_polymeter);
  RUN_TEST(test_euclid_arp_modes);
  RUN_TEST(test_euclid_mutate_tiers);
  RUN_TEST(test_euclid_long_gates);
  RUN_TEST(test_euclid_lane_rates);
  RUN_TEST(test_drum_lane_colors_by_kind);
  RUN_TEST(test_tap_latches_hold_reverts);
  RUN_TEST(test_tap_hold_multiple_pads_independent);
  RUN_TEST(test_activity_decay);
  RUN_TEST(test_channel_pad_colors);
  RUN_TEST(test_surface_map_navigation);
  return UNITY_END();
}
