#include <unity.h>

#include <cstring>
#include <string>

#include "../../src/controls.h"

using namespace companion;

void setUp() {}
void tearDown() {}

static const mc::ControlTable table(COMPANION);

void test_table_is_sound() {
  TEST_ASSERT_EQUAL_INT(-1, table.firstProblem());
  std::string m;
  table.appendManifest(m);
  TEST_ASSERT_TRUE(m.find("\"device\":\"companion\"") != std::string::npos);
  TEST_ASSERT_EQUAL_UINT32(m.size(), table.manifestLength());
}

// cell-universe vendors the manifest and pins its hash: a change here is a change there.
void test_manifest_hash_is_pinned() {
  TEST_ASSERT_EQUAL_HEX32(0xc37cdc86, table.manifestHash());  // 3.2.0: the tracks' tone controls (fifth)
}

// Eight tracks of TP_COUNT controls and eight strips of SP_COUNT, each at its block's NRPN.
void test_tracks_and_strips_sit_at_their_nrpn() {
  for (uint8_t t = 0; t < 8; ++t)
    for (uint8_t p = 0; p < TP_COUNT; ++p) {
      const int i = table.indexOfNrpn(TRACK_NRPN_BASE + TRACK_NRPN_STRIDE * t + p);
      TEST_ASSERT_TRUE_MESSAGE(i >= 0, "track control missing");
      char id[8];
      snprintf(id, sizeof(id), "t%u.", t + 1);
      TEST_ASSERT_EQUAL_INT(0, std::strncmp(table.at(i).id, id, std::strlen(id)));
    }
  for (uint8_t s = 0; s < 8; ++s)
    for (uint8_t p = 0; p < SP_COUNT; ++p)
      TEST_ASSERT_TRUE(table.indexOfNrpn(STRIP_NRPN_BASE + STRIP_NRPN_STRIDE * s + p) >= 0);
  TEST_ASSERT_TRUE(TP_COUNT <= TRACK_NRPN_STRIDE);
  TEST_ASSERT_TRUE(SP_COUNT <= STRIP_NRPN_STRIDE);
}

int main(int, char**) {
  UNITY_BEGIN();
  RUN_TEST(test_table_is_sound);
  RUN_TEST(test_manifest_hash_is_pinned);
  RUN_TEST(test_tracks_and_strips_sit_at_their_nrpn);
  return UNITY_END();
}
