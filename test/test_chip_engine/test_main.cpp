#include <unity.h>

#include <cmath>
#include <microcell/chip/engine.h>

using mc::MidiMsg;
using mc::chip::Engine;

void setUp() {}
void tearDown() {}

namespace {
float peak(Engine& e, size_t frames) {
  static float l[256], r[256];
  float most = 0;
  for (size_t done = 0; done < frames; done += 256) {
    e.render(l, r, 256);
    for (size_t k = 0; k < 256; ++k) most = std::fmax(most, std::fabs(l[k]));
  }
  return most;
}
}  // namespace

// A note on any channel but 10 is chip_melody's; let go, it fades to silence.
void test_a_note_plays_the_melody() {
  static Engine e;
  e.begin(mc::chip::SAMPLE_RATE);
  TEST_ASSERT_TRUE(e.running());
  TEST_ASSERT_EQUAL_FLOAT(0.0f, peak(e, 1024));
  TEST_ASSERT_TRUE(e.silent());
  e.midi(MidiMsg::noteOn(1, 60, 100));
  TEST_ASSERT_TRUE(peak(e, 4096) > 0.01f);
  TEST_ASSERT_FALSE(e.silent());
  e.midi(MidiMsg::noteOff(1, 60));
  peak(e, mc::chip::SAMPLE_RATE * 2);
  TEST_ASSERT_TRUE(e.silent());
}

// Channel 10 is chip_rhythm's: a kick (36) is a hit, which sounds with no note's end.
void test_channel_10_hits_the_kit() {
  static Engine e;
  e.begin(mc::chip::SAMPLE_RATE);
  e.midi(MidiMsg::noteOn(10, 36, 110));
  TEST_ASSERT_TRUE(peak(e, 2048) > 0.01f);
}

// A program is a preset: chip_melody's on its channels, the kit's on 10.
void test_a_program_is_a_preset() {
  static Engine e;
  e.begin(mc::chip::SAMPLE_RATE);
  e.midi(MidiMsg::programChange(1, 3));
  for (uint8_t i = 0; i < mc::chip::MP_COUNT; ++i) TEST_ASSERT_EQUAL_FLOAT(mc::chip::melodyPresetValue(3, i), e.chip.melodyParam(i));
  e.midi(MidiMsg::programChange(10, 2));
  for (uint8_t i = 0; i < mc::chip::RP_COUNT; ++i) TEST_ASSERT_EQUAL_FLOAT(mc::chip::rhythmPresetValue(2, i), e.chip.rhythmParam(i));
}

// The GM sound controllers move a melody preset's sound about its own values: 64 is the preset's, 0 and 127 the ends.
void test_the_sound_controllers_move_the_preset() {
  static Engine e;
  e.begin(mc::chip::SAMPLE_RATE);
  e.midi(MidiMsg::programChange(1, 2));
  const auto& r = mc::chip::MELODY_RANGES[mc::chip::MP_CUTOFF];
  e.midi(MidiMsg::cc(1, 74, 127));
  TEST_ASSERT_EQUAL_FLOAT(r.hi, e.chip.melodyParam(mc::chip::MP_CUTOFF));
  e.midi(MidiMsg::cc(1, 74, 0));
  TEST_ASSERT_EQUAL_FLOAT(r.lo, e.chip.melodyParam(mc::chip::MP_CUTOFF));
  e.midi(MidiMsg::cc(1, 74, 64));
  TEST_ASSERT_EQUAL_FLOAT(mc::chip::melodyPresetValue(2, mc::chip::MP_CUTOFF), e.chip.melodyParam(mc::chip::MP_CUTOFF));
  e.midi(MidiMsg::cc(1, 73, 127));
  TEST_ASSERT_EQUAL_FLOAT(mc::chip::MELODY_RANGES[mc::chip::MP_ATTACK].hi, e.chip.melodyParam(mc::chip::MP_ATTACK));
  e.midi(MidiMsg::cc(10, 74, 0));  // (channel 10 is the kit's: no melody sound moves)
  TEST_ASSERT_EQUAL_FLOAT(mc::chip::melodyPresetValue(2, mc::chip::MP_CUTOFF), e.chip.melodyParam(mc::chip::MP_CUTOFF));
}

// Begun at a rate the build isn't for, it plays nothing rather than out of tune.
void test_another_rate_is_refused() {
  static Engine e;
  e.begin(mc::chip::SAMPLE_RATE + 1);
  TEST_ASSERT_FALSE(e.running());
  e.midi(MidiMsg::noteOn(1, 60, 100));
  TEST_ASSERT_EQUAL_FLOAT(0.0f, peak(e, 1024));
}

int main() {
  UNITY_BEGIN();
  RUN_TEST(test_a_note_plays_the_melody);
  RUN_TEST(test_channel_10_hits_the_kit);
  RUN_TEST(test_a_program_is_a_preset);
  RUN_TEST(test_the_sound_controllers_move_the_preset);
  RUN_TEST(test_another_rate_is_refused);
  return UNITY_END();
}
