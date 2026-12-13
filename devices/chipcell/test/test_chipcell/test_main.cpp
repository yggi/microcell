#include <unity.h>

#include <cstring>
#include <string>

#include "../../src/controls.h"

using namespace chipcell;

void setUp() {}
void tearDown() {}

static const mc::ControlTable table(CHIPCELL);

void test_table_is_sound() {
  TEST_ASSERT_EQUAL_INT(-1, table.firstProblem());
  std::string m;
  table.appendManifest(m);
  TEST_ASSERT_TRUE(m.find("\"device\":\"chipcell\"") != std::string::npos);
  TEST_ASSERT_TRUE(m.find("\"factory\":[\"NES Lead\"") != std::string::npos);
  TEST_ASSERT_EQUAL_UINT32(m.size(), table.manifestLength());
}

// Every engine parameter has its control at block + 0x10 + index, with the core's range.
void test_every_parameter_has_its_control_with_the_cores_range() {
  for (uint8_t i = 0; i < MP_COUNT; ++i) {
    const int c = table.indexOfNrpn(MELODY_PARAMS + i);
    TEST_ASSERT_TRUE_MESSAGE(c >= 0, "melody parameter without a control");
    const mc::Control& ctl = table.at(c);
    TEST_ASSERT_EQUAL_FLOAT(MELODY_RANGES[i].lo, ctl.lo);
    TEST_ASSERT_EQUAL_FLOAT(MELODY_RANGES[i].hi, ctl.hi);
    TEST_ASSERT_EQUAL_FLOAT(MELODY_RANGES[i].def, ctl.def);
    TEST_ASSERT_TRUE(ctl.flags & mc::CTL_PRESET);
  }
  for (uint8_t i = 0; i < RP_COUNT; ++i) {
    const int c = table.indexOfNrpn(RHYTHM_PARAMS + i);
    TEST_ASSERT_TRUE_MESSAGE(c >= 0, "rhythm parameter without a control");
    const mc::Control& ctl = table.at(c);
    TEST_ASSERT_EQUAL_FLOAT(RHYTHM_RANGES[i].lo, ctl.lo);
    TEST_ASSERT_EQUAL_FLOAT(RHYTHM_RANGES[i].hi, ctl.hi);
    TEST_ASSERT_EQUAL_FLOAT(RHYTHM_RANGES[i].def, ctl.def);
  }
}

void test_presets_stay_in_range_and_differ() {
  for (uint8_t s = 0; s < MELODY_PRESET_COUNT; ++s) {
    int changed = 0;
    for (const PresetSet& set : MELODY_PRESETS[s].sets) {
      if (set.param == 0xFF) continue;
      TEST_ASSERT_TRUE(set.param < MP_COUNT);
      TEST_ASSERT_TRUE(set.value >= MELODY_RANGES[set.param].lo && set.value <= MELODY_RANGES[set.param].hi);
      ++changed;
    }
    TEST_ASSERT_TRUE(changed > 0);
  }
  for (uint8_t s = 0; s < RHYTHM_PRESET_COUNT; ++s) {
    for (const PresetSet& set : RHYTHM_PRESETS[s].sets) {
      if (set.param == 0xFF) continue;
      TEST_ASSERT_TRUE(set.param < RP_COUNT);
      TEST_ASSERT_TRUE(set.value >= RHYTHM_RANGES[set.param].lo && set.value <= RHYTHM_RANGES[set.param].hi);
    }
    TEST_ASSERT_EQUAL_FLOAT(s, rhythmPresetValue(s, RP_KIT));  // kit n is preset n
  }
}

void test_every_preset_sounds() {
  for (uint8_t s = 0; s < MELODY_PRESET_COUNT; ++s) {
    Chip c;
    applyMelodyPreset(c, s);
    c.noteOn(48, 110);
    c.noteOn(55, 110);
    int16_t buf[8000];
    c.render(buf, 8000);
    int peak = 0;
    for (int16_t v : buf) peak = std::max(peak, std::abs(static_cast<int>(v)));
    TEST_ASSERT_TRUE_MESSAGE(peak > 1500, MELODY_PRESETS[s].name);
  }
}

int main(int, char**) {
  UNITY_BEGIN();
  RUN_TEST(test_table_is_sound);
  RUN_TEST(test_every_parameter_has_its_control_with_the_cores_range);
  RUN_TEST(test_presets_stay_in_range_and_differ);
  RUN_TEST(test_every_preset_sounds);
  return UNITY_END();
}
