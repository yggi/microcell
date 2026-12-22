#include <unity.h>

#include <cmath>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

#include <microcell/cells/instrument.h>
#include <microcell/controls.h>

#include "../../src/board.h"
#include "../../src/checks.h"
#include "../../src/controls.h"
#include "../../src/output.h"

using namespace protocell;

void setUp() {}
void tearDown() {}

static const mc::ControlTable table(PROTOCELL);

// ---- the controls

void test_table_is_sound() {
  TEST_ASSERT_EQUAL_INT(-1, table.firstProblem());
  std::string m;
  table.appendManifest(m);
  TEST_ASSERT_TRUE(m.find("\"device\":\"protocell\"") != std::string::npos);
  TEST_ASSERT_EQUAL_UINT32(m.size(), table.manifestLength());
}

// What a host reads before it sends an instrument: the format, and the slots after the built-in ones
void test_the_manifest_says_what_it_takes() {
  std::string m;
  table.appendManifest(m);
  char want[200];
  std::snprintf(want, sizeof(want), "\"cells\":{\"plays\":[\"instrument\"],\"bytecode\":%d,\"dictionary\":\"%08x\",\"profile\":3,\"voices\":16,\"bank\":1,\"first\":8,\"last\":127}",
                mc::cells::bytecode::VERSION, static_cast<unsigned>(mc::cells::bytecode::DICTIONARY_HASH));
  TEST_ASSERT_TRUE_MESSAGE(m.find(want) != std::string::npos, want);
  TEST_ASSERT_EQUAL_INT(SLOT_FIRST, instruments::COUNT);
}

// Every instrument it carries is played by the cells library as it is, is a program of the cells engine's bank, and has
// no more knobs than the controls reach
void test_the_instruments_are_the_engines_programs() {
  const mc::EngineDecl* cells = table.engineByBank(BANK_INSTRUMENTS);
  TEST_ASSERT_NOT_NULL(cells);
  TEST_ASSERT_EQUAL_STRING("cells", cells->id);
  TEST_ASSERT_EQUAL_UINT8(instruments::COUNT, cells->factoryCount);
  for (int k = 0; k < instruments::COUNT; ++k) {
    mc::cells::Instrument in;
    TEST_ASSERT_TRUE_MESSAGE(in.begin(instruments::BYTECODE[k].data, instruments::BYTECODE[k].size, 48000), in.why().c_str());
    TEST_ASSERT_TRUE(in.knobs() <= KNOBS);
    mc::cells::Instrument::Key key;
    TEST_ASSERT_TRUE(in.press(in.kit() ? in.kitNote(0) : 60, 1, &key));
  }
}

void test_the_knobs_are_eight_controls_in_a_row() {
  for (uint8_t k = 0; k < KNOBS; ++k) {
    const int i = table.indexOfNrpn(static_cast<uint16_t>(N_KNOB + k));
    TEST_ASSERT_TRUE(i >= 0);
    TEST_ASSERT_EQUAL_UINT8(CC_KNOB + k, table.at(static_cast<uint16_t>(i)).cc);
    TEST_ASSERT_EQUAL_UINT8(CELLS, table.at(static_cast<uint16_t>(i)).scope);
  }
}

void test_identity_is_model_7() { TEST_ASSERT_EQUAL_UINT8(0x07, PROTOCELL.identityModel); }

// ---- the output stage

namespace {

// `seconds` of a sine at `amplitude` on both sides (as the stage pans a voice in the middle: .707 each)
struct Played {
  std::vector<int16_t> left, right;
  int peak(size_t from = 0) const {
    int p = 0;
    for (size_t k = from; k < left.size(); ++k) p = std::max(p, std::abs(static_cast<int>(left[k])));
    return p;
  }
};
Played play(Output& o, float amplitude, float seconds, float hz = 440) {
  Played p;
  float in[64];
  int16_t out[128];
  const size_t frames = static_cast<size_t>(seconds * 48000);
  for (size_t at = 0; at < frames; at += 64) {
    for (size_t k = 0; k < 64; ++k) in[k] = 0.70710678f * amplitude * std::sin(6.2831853f * hz * static_cast<float>(at + k) / 48000.0f);
    o.run(in, in, out, 64);
    for (size_t k = 0; k < 64; ++k) p.left.push_back(out[2 * k]), p.right.push_back(out[2 * k + 1]);
  }
  return p;
}

}  // namespace

// 7.96 dBV into the amplifier's speaker at any gain, never past full scale
void test_ceiling_follows_the_gain() {
  TEST_ASSERT_EQUAL_FLOAT(1.0f, ceilingFor(GAIN_3DB));
  TEST_ASSERT_FLOAT_WITHIN(0.005f, 0.697f, ceilingFor(GAIN_9DB));   // -3.14 dB
  TEST_ASSERT_FLOAT_WITHIN(0.005f, 0.493f, ceilingFor(GAIN_12DB));  // -6.14 dB
}

void test_a_voice_keeps_its_level_and_both_slots_carry_it() {
  Output o;
  o.begin(48000);
  o.setVolume(1);
  const Played p = play(o, 0.25f, 0.5f);
  TEST_ASSERT_INT_WITHIN(60, 8192, p.peak(12000));
  for (size_t k = 0; k < p.left.size(); ++k) TEST_ASSERT_EQUAL_INT16(p.left[k], p.right[k]);
  TEST_ASSERT_FLOAT_WITHIN(0.001f, 1.0f, o.takeReduction());  // the limiter kept out of it
}

void test_no_sample_passes_the_ceiling() {
  for (Gain g : {GAIN_3DB, GAIN_9DB, GAIN_12DB}) {
    Output o;
    o.begin(48000);
    o.setVolume(1);
    o.setCeiling(ceilingFor(g));
    const int top = static_cast<int>(std::lrintf(ceilingFor(g) * 32767));
    const Played p = play(o, 4.0f, 0.5f);  // sixteen loud voices at once
    TEST_ASSERT_LESS_OR_EQUAL_INT(top, p.peak());
    TEST_ASSERT_GREATER_THAN_INT(top * 95 / 100, p.peak(12000));  // and near it, not crushed
    TEST_ASSERT_TRUE(o.takeReduction() < 0.3f);
    TEST_ASSERT_EQUAL_FLOAT(1.0f, o.takeReduction());  // taken: starts over
  }
}

void test_the_limiter_lets_go() {
  Output o;
  o.begin(48000);
  o.setVolume(1);
  o.setCeiling(0.5f);
  play(o, 4.0f, 0.2f);
  const Played p = play(o, 0.25f, 1.0f);
  TEST_ASSERT_INT_WITHIN(60, 8192, p.peak(40000));
}

// From silence to the volume and between volumes without a step bigger than the wave's own
void test_volume_glides() {
  Output o;
  o.begin(48000);
  o.setVolume(1);
  Played p = play(o, 0.5f, 0.1f, 50);
  o.setVolume(0);
  const Played q = play(o, 0.5f, 0.2f, 50);
  p.left.insert(p.left.end(), q.left.begin(), q.left.end());
  int step = 0;
  for (size_t k = 1; k < p.left.size(); ++k) step = std::max(step, std::abs(p.left[k] - p.left[k - 1]));
  TEST_ASSERT_LESS_THAN_INT(200, step);
  TEST_ASSERT_LESS_THAN_INT(2, std::abs(static_cast<int>(p.left.back())));
}

// ---- the checks' verdicts

using checks::Verdict;

void test_amp_verdicts() {
  TEST_ASSERT_TRUE(checks::amp(0).verdict == Verdict::Fail);
  TEST_ASSERT_TRUE(checks::amp(1200).verdict == Verdict::Fail);
  TEST_ASSERT_TRUE(checks::amp(2400).verdict == Verdict::Pass);
}

void test_loop_verdicts() {
  checks::Loop l;
  l.sent = 64;
  TEST_ASSERT_TRUE(checks::loop(l).verdict == Verdict::Fail);
  TEST_ASSERT_NOT_NULL(strstr(checks::loop(l).detail, "jumper"));
  l.back = 64, l.sumUs = 64 * 1050, l.worstUs = 1200;
  TEST_ASSERT_TRUE(checks::loop(l).verdict == Verdict::Pass);
  TEST_ASSERT_NOT_NULL(strstr(checks::loop(l).detail, "1050 us"));
  l.worstUs = 5000;
  TEST_ASSERT_TRUE(checks::loop(l).verdict == Verdict::Fail);
  l.worstUs = 1200, l.back = 63;
  TEST_ASSERT_TRUE(checks::loop(l).verdict == Verdict::Fail);
}

void test_touch_verdicts() {
  checks::Pad p[board::PAD_COUNT];
  TEST_ASSERT_TRUE(checks::touch(p, board::PAD_COUNT).verdict == Verdict::Fail);
  for (checks::Pad& pad : p) pad = {30000, 60, 30050};
  TEST_ASSERT_TRUE(checks::touch(p, board::PAD_COUNT).verdict == Verdict::Yours);
  for (checks::Pad& pad : p) pad.peak = 33000;
  TEST_ASSERT_TRUE(checks::touch(p, board::PAD_COUNT).verdict == Verdict::Pass);
  TEST_ASSERT_EQUAL_UINT32(10, p[0].risePercent());
  p[0] = {30000, 2000, 33000};  // noisy: a rise it makes on its own isn't a touch
  TEST_ASSERT_FALSE(p[0].touched());
}

void test_steady_verdicts() {
  checks::Steady s;
  TEST_ASSERT_TRUE(checks::steady(s, 48000, 64).verdict == Verdict::Fail);
  s = {45000, 1333, 90, 200, 0, 0, 0, 0, 60000000, true};
  TEST_ASSERT_TRUE(checks::steady(s, 48000, 64).verdict == Verdict::Pass);
  s.underruns = 1;
  TEST_ASSERT_TRUE(checks::steady(s, 48000, 64).verdict == Verdict::Fail);
  s.underruns = 0, s.spanUs = 60500000;  // a clock 0.8 % slow
  TEST_ASSERT_TRUE(checks::steady(s, 48000, 64).verdict == Verdict::Fail);
}

void test_memory_verdicts() {
  TEST_ASSERT_TRUE(checks::memory(4 << 20, (2 << 20) - 2048, board::FLASH_BYTES, board::PSRAM_BYTES).verdict == Verdict::Pass);
  TEST_ASSERT_TRUE(checks::memory(4 << 20, 0, board::FLASH_BYTES, board::PSRAM_BYTES).verdict == Verdict::Fail);
}

int main() {
  UNITY_BEGIN();
  RUN_TEST(test_table_is_sound);
  RUN_TEST(test_the_manifest_says_what_it_takes);
  RUN_TEST(test_the_instruments_are_the_engines_programs);
  RUN_TEST(test_the_knobs_are_eight_controls_in_a_row);
  RUN_TEST(test_identity_is_model_7);
  RUN_TEST(test_ceiling_follows_the_gain);
  RUN_TEST(test_a_voice_keeps_its_level_and_both_slots_carry_it);
  RUN_TEST(test_no_sample_passes_the_ceiling);
  RUN_TEST(test_the_limiter_lets_go);
  RUN_TEST(test_volume_glides);
  RUN_TEST(test_amp_verdicts);
  RUN_TEST(test_loop_verdicts);
  RUN_TEST(test_touch_verdicts);
  RUN_TEST(test_steady_verdicts);
  RUN_TEST(test_memory_verdicts);
  return UNITY_END();
}
