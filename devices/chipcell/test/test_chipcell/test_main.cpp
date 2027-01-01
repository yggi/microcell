#include <unity.h>

#include <cstring>
#include <string>

#include <microcell/chip/programs.h>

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

// chip.yaml names the factory's programs, presets.h holds them.
void test_the_declared_factory_is_the_cores() {
  TEST_ASSERT_EQUAL_UINT8(MELODY_PRESET_COUNT, CHIPCELL.engines[0].factoryCount);
  TEST_ASSERT_EQUAL_UINT8(RHYTHM_PRESET_COUNT, CHIPCELL.engines[1].factoryCount);
  for (uint8_t s = 0; s < MELODY_PRESET_COUNT; ++s) TEST_ASSERT_EQUAL_STRING(MELODY_PRESET_NAMES[s], CHIPCELL.engines[0].factoryNames[s]);
  for (uint8_t s = 0; s < RHYTHM_PRESET_COUNT; ++s) TEST_ASSERT_EQUAL_STRING(RHYTHM_PRESET_NAMES[s], CHIPCELL.engines[1].factoryNames[s]);
}

void test_a_snapshot_holds_both_engines_and_the_factory_is_read_only() {
  Chip c;
  Programs<8> p(c);
  TEST_ASSERT_FALSE(p.recall(0, 0));  // nothing stored yet
  TEST_ASSERT_TRUE(p.recall(1, 2));
  TEST_ASSERT_TRUE(p.recall(2, 1));
  float mel, rhy, got;
  TEST_ASSERT_TRUE(p.get(MELODY_PARAMS + 1, mel));
  TEST_ASSERT_TRUE(p.get(RHYTHM_PARAMS + RP_KIT, rhy));
  TEST_ASSERT_TRUE(p.store(0, 3));
  TEST_ASSERT_TRUE(p.recall(1, 0));
  TEST_ASSERT_TRUE(p.recall(2, 0));
  TEST_ASSERT_TRUE(p.recall(0, 3));
  p.get(MELODY_PARAMS + 1, got);
  TEST_ASSERT_EQUAL_FLOAT(mel, got);
  p.get(RHYTHM_PARAMS + RP_KIT, got);
  TEST_ASSERT_EQUAL_FLOAT(rhy, got);
  TEST_ASSERT_TRUE(p.value(0, 3, RHYTHM_PARAMS + RP_KIT, got));
  TEST_ASSERT_EQUAL_FLOAT(rhy, got);
  TEST_ASSERT_FALSE(p.store(1, 0));
  TEST_ASSERT_FALSE(p.store(0, 8));
  TEST_ASSERT_FALSE(p.get(N_OUT_MODE, got));  // the device's own control
  TEST_ASSERT_EQUAL_STRING("Snapshot 4", p.name(0, 3));
  TEST_ASSERT_EQUAL_STRING("", p.name(2, RHYTHM_PRESET_COUNT));
}

int main(int, char**) {
  UNITY_BEGIN();
  RUN_TEST(test_table_is_sound);
  RUN_TEST(test_every_parameter_has_its_control_with_the_cores_range);
  RUN_TEST(test_presets_stay_in_range_and_differ);
  RUN_TEST(test_every_preset_sounds);
  RUN_TEST(test_the_declared_factory_is_the_cores);
  RUN_TEST(test_a_snapshot_holds_both_engines_and_the_factory_is_read_only);
  return UNITY_END();
}
