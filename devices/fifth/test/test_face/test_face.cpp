#include <unity.h>

#include <fstream>
#include <sstream>
#include <string>

#include <microcell/ui/face.h>

#include "../../src/controls.h"

using namespace fifth;

void setUp() {}
void tearDown() {}

// layouts/face.json, found beside this file as it was compiled
static std::string faceText() {
  std::string here = __FILE__;
  here = here.substr(0, here.find_last_of('/'));
  std::ifstream in(here + "/../../layouts/face.json");
  std::stringstream ss;
  ss << in.rdbuf();
  return ss.str();
}

void test_the_face_reads_and_stands() {
  const std::string text = faceText();
  TEST_ASSERT_TRUE_MESSAGE(!text.empty(), "layouts/face.json not found");
  mc::ui::Face f;
  std::string err;
  TEST_ASSERT_TRUE_MESSAGE(mc::ui::readFace(text, f, err), err.c_str());
  const auto problems = mc::ui::faceProblems(f);
  TEST_ASSERT_EQUAL_INT_MESSAGE(0, static_cast<int>(problems.size()), problems.empty() ? "" : problems[0].c_str());
}

// Every control the face binds is one of fifth's, by NRPN: a knob that reaches nothing is a typo.
void test_every_binding_is_a_control() {
  mc::ui::Face f;
  std::string err;
  mc::ui::readFace(faceText(), f, err);
  const mc::ControlTable table(FIFTH);
  int bound = 0;
  for (const auto& p : f.parts)
    for (const auto& n : p.second.nodes)
      for (const auto& b : n.bind) {
        ++bound;
        TEST_ASSERT_TRUE_MESSAGE(table.indexOfNrpn(b.nrpn) >= 0, n.id.c_str());
        // one that follows the active track names track 1's control, and every track has it
        if (b.follow)
          for (uint16_t t = 1; t < 8; ++t) TEST_ASSERT_TRUE_MESSAGE(table.indexOfNrpn(static_cast<uint16_t>(b.nrpn + t * 0x20)) >= 0, n.id.c_str());
      }
  TEST_ASSERT_TRUE(bound >= 19);  // transport 3, mixer 16
}

// face_json.h is layouts/face.json as tools/fifth_face/embed.py wrote it: one forgotten run is a stale face.
void test_the_embedded_face_is_the_file() { TEST_ASSERT_TRUE_MESSAGE(faceText() == FACE_JSON, "run tools/fifth_face/embed.py"); }

// The manifest carries the face, whitespace dropped, so cell-universe draws the same pages.
void test_the_manifest_carries_the_face() {
  const mc::ControlTable table(FIFTH);
  std::string m;
  table.appendManifest(m);
  const auto at = m.find(",\"layouts\":{\"face\":{\"choices\":[");
  TEST_ASSERT_TRUE(at != std::string::npos);
  TEST_ASSERT_EQUAL_CHAR('}', m.back());
  // read back out of the manifest, it is the same face
  const auto start = m.find("{\"choices\"", at);
  mc::ui::Face f;
  std::string err;
  TEST_ASSERT_TRUE_MESSAGE(mc::ui::readFace(m.substr(start, m.size() - start - 2), f, err), err.c_str());
  TEST_ASSERT_EQUAL_INT(9, static_cast<int>(f.choices.size()));
}

void test_it_fills_the_screen() {
  mc::ui::Face f;
  std::string err;
  mc::ui::readFace(faceText(), f, err);
  const auto areas = mc::ui::layoutFace(f, mc::ui::Rect{0, 0, 1280, 720}, 8, [](const mc::ui::Cell&) { return 160; });
  TEST_ASSERT_EQUAL_INT(4, static_cast<int>(areas.size()));
  for (const auto& a : areas) {
    TEST_ASSERT_TRUE(a.r.x + a.r.w <= 1280);
    TEST_ASSERT_TRUE(a.r.y + a.r.h <= 720);
    TEST_ASSERT_TRUE(a.r.w > 0 && a.r.h > 0);
  }
}

int main() {
  UNITY_BEGIN();
  RUN_TEST(test_the_face_reads_and_stands);
  RUN_TEST(test_every_binding_is_a_control);
  RUN_TEST(test_it_fills_the_screen);
  RUN_TEST(test_the_embedded_face_is_the_file);
  RUN_TEST(test_the_manifest_carries_the_face);
  return UNITY_END();
}
