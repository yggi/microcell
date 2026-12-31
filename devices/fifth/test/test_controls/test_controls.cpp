#include <unity.h>

#include <string>

#include "../../src/controls.h"

using namespace fifth;

void setUp() {}
void tearDown() {}

static const mc::ControlTable table(FIFTH);

void test_table_is_sound() {
  TEST_ASSERT_EQUAL_INT(-1, table.firstProblem());
  std::string m;
  table.appendManifest(m);
  TEST_ASSERT_TRUE(m.find("\"device\":\"fifth\"") != std::string::npos);
  TEST_ASSERT_EQUAL_UINT32(m.size(), table.manifestLength());
}

// fifth runs the brain: every control companion has, at the same NRPN, so a page or a tool written for
// one reaches the other.
void test_the_brains_controls_at_their_nrpn() {
  TEST_ASSERT_EQUAL_INT(0, table.indexOfNrpn(N_BPM));
  TEST_ASSERT_TRUE(table.indexOfNrpn(N_PLAY) >= 0);
  TEST_ASSERT_TRUE(table.indexOfNrpn(TRACK_NRPN_BASE + 7 * TRACK_NRPN_STRIDE + TP_SWING) >= 0);
  TEST_ASSERT_TRUE(table.indexOfNrpn(N_L6_CHANNEL) >= 0);
  for (uint8_t s = 0; s < 8; ++s)  // and the L6max strips with their auxes
    for (uint8_t p = 0; p < SP_END; ++p) TEST_ASSERT_TRUE(table.indexOfNrpn(static_cast<uint16_t>(STRIP_NRPN_BASE + STRIP_NRPN_STRIDE * s + p)) >= 0);
}

// The Cells route's instruments: the built-in ones as an engine, and slots a host may send into, as cell-universe reads them
// (its microcell driver sends to any unit whose manifest has "cells").
void test_the_manifest_offers_cells_slots() {
  std::string m;
  table.appendManifest(m);
  TEST_ASSERT_TRUE(m.find("\"cells\":{\"plays\":[\"instrument\",\"processor\"],\"bytecode\":2,") != std::string::npos);
  TEST_ASSERT_TRUE(m.find("\"bank\":1,\"first\":64,\"last\":127") != std::string::npos);
  TEST_ASSERT_TRUE(m.find("\"tine_piano\"") != std::string::npos);
  TEST_ASSERT_TRUE(m.find("\"processors\"") == std::string::npos);
}

// The Chip route's two engines, as ChipCell names them, each on a bank of its own in this manifest.
// Every track's chain of processors: three links, each a control at the track's block, the slot of one sent
void test_the_manifest_offers_chains() {
  std::string m;
  table.appendManifest(m);
  TEST_ASSERT_TRUE(m.find("\"chains\":{\"links\":3,\"control\":\"t{track}.p{link}\",\"steps\":1}") != std::string::npos);
  for (uint8_t t = 0; t < 8; ++t)
    for (uint8_t k = 0; k < TRACK_CHAIN; ++k) {
      const int i = table.indexOfNrpn(static_cast<uint16_t>(TRACK_KNOB_NRPN_BASE + TRACK_KNOB_NRPN_STRIDE * t + TRACK_CHAIN_AT + k));
      TEST_ASSERT_TRUE(i >= 0);
      const std::string id = "t" + std::to_string(t + 1) + ".p" + std::to_string(k + 1);
      TEST_ASSERT_EQUAL_STRING(id.c_str(), table.at(static_cast<uint16_t>(i)).id);
    }
}

void test_the_manifest_names_the_chip() {
  std::string m;
  table.appendManifest(m);
  TEST_ASSERT_TRUE(m.find("{\"id\":\"chip_melody\",\"label\":\"Chip melody\",\"bank\":2,") != std::string::npos);
  TEST_ASSERT_TRUE(m.find("{\"id\":\"chip_rhythm\",\"label\":\"Chip rhythm\",\"bank\":3,") != std::string::npos);
}

void test_identity_is_model_6() { TEST_ASSERT_EQUAL_UINT8(0x06, FIFTH.identityModel); }

int main() {
  UNITY_BEGIN();
  RUN_TEST(test_table_is_sound);
  RUN_TEST(test_the_brains_controls_at_their_nrpn);
  RUN_TEST(test_the_manifest_offers_cells_slots);
  RUN_TEST(test_the_manifest_offers_chains);
  RUN_TEST(test_the_manifest_names_the_chip);
  RUN_TEST(test_identity_is_model_6);
  return UNITY_END();
}
