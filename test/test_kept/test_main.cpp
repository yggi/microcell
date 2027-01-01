#include <unity.h>

#include <cstring>

#include <microcell/kept.h>

// What a device keeps, and how a performance CC finds its control (kept.h).
static const mc::Control CONTROLS[] = {
  {"out.volume", "Volume", "Output", 0, mc::CtlType::Float, 0, 1, 0.5f, 0x001, 7, mc::CTL_PERSIST, nullptr, 0, ""},
  {"play.panic", "Panic", "Play", 0, mc::CtlType::Trigger, 0, 1, 0, 0x002, mc::CTL_NO_CC, 0, nullptr, 0, ""},
  {"lead.tone", "Tone", "Tone", 1, mc::CtlType::Float, -1, 1, 0, 0x100, 74, mc::CTL_PRESET, nullptr, 0, ""},
  {"drums.pitch", "Pitch", "Tone", 2, mc::CtlType::Float, 0, 10, 5, 0x200, 74, mc::CTL_PRESET, nullptr, 0, ""},
};
static const mc::EngineDecl ENGINES[] = {{"lead", "Lead", 1, 0, nullptr}, {"drums", "Drums", 2, 0, nullptr}};
static const mc::DeviceDecl DEVICE = {"testdev", "Test", "0.1.0", 7, CONTROLS, 4, ENGINES, 2, {0, 0, false}};
static const mc::DeviceDecl SHORTER = {"testdev", "Test", "0.1.0", 7, CONTROLS + 1, 3, ENGINES, 2, {0, 0, false}};

struct Host : mc::ControlHost {
  float v[4] = {0, 0, 0, 0};
  float get(uint16_t i) override { return v[i]; }
  void set(uint16_t i, float x) override { v[i] = x; }
  bool recall(uint8_t, uint8_t) override { return false; }
  bool store(uint8_t, uint8_t) override { return false; }
  uint8_t slotCount(uint8_t) override { return 0; }
  const char* slotName(uint8_t, uint8_t) override { return ""; }
  bool slotValue(uint8_t, uint8_t, uint16_t, float&) override { return false; }
};

void setUp() {}
void tearDown() {}

void test_defaults_are_the_tables() {
  Host h;
  mc::setDefaults(mc::ControlTable(DEVICE), h);
  TEST_ASSERT_EQUAL_FLOAT(0.5f, h.v[0]);
  TEST_ASSERT_EQUAL_FLOAT(5, h.v[3]);
}

void test_kept_values_come_back_but_for_triggers() {
  const mc::ControlTable t(DEVICE);
  Host h;
  const float set[4] = {0.8f, 1, -0.3f, 7};
  std::memcpy(h.v, set, sizeof(set));
  mc::KeptValues<4> kept;
  kept.take(t, h);
  TEST_ASSERT_EQUAL_UINT32(4 + 4 * 4, sizeof(kept));  // the blob units have in NVS: the key, then the values
  Host after;
  TEST_ASSERT_TRUE(kept.give(t, after));
  TEST_ASSERT_EQUAL_FLOAT(0.8f, after.v[0]);
  TEST_ASSERT_EQUAL_FLOAT(0, after.v[1]);
  TEST_ASSERT_EQUAL_FLOAT(-0.3f, after.v[2]);
  TEST_ASSERT_EQUAL_FLOAT(7, after.v[3]);
}

void test_another_tables_values_are_refused() {
  Host h;
  mc::KeptValues<4> kept;
  kept.take(mc::ControlTable(DEVICE), h);
  Host after;
  after.v[0] = 0.25f;
  TEST_ASSERT_FALSE(kept.give(mc::ControlTable(SHORTER), after));
  TEST_ASSERT_EQUAL_FLOAT(0.25f, after.v[0]);
}

void test_a_cc_goes_to_its_engine_or_the_device() {
  const mc::ControlTable t(DEVICE);
  Host h;
  TEST_ASSERT_TRUE(mc::performanceCc(t, h, 2, 74, 127));
  TEST_ASSERT_EQUAL_FLOAT(0, h.v[2]);
  TEST_ASSERT_EQUAL_FLOAT(10, h.v[3]);
  TEST_ASSERT_TRUE(mc::performanceCc(t, h, 1, 7, 127));
  TEST_ASSERT_EQUAL_FLOAT(1, h.v[0]);
  TEST_ASSERT_FALSE(mc::performanceCc(t, h, 1, 99, 127));
}

int main(int, char**) {
  UNITY_BEGIN();
  RUN_TEST(test_defaults_are_the_tables);
  RUN_TEST(test_kept_values_come_back_but_for_triggers);
  RUN_TEST(test_another_tables_values_are_refused);
  RUN_TEST(test_a_cc_goes_to_its_engine_or_the_device);
  return UNITY_END();
}
