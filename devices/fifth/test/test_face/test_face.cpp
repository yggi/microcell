#include <set>
#include <unity.h>

#include <fstream>
#include <initializer_list>
#include <sstream>
#include <string>

#include <microcell/ui/face.h>
#include <microcell/ui/magnify.h>

#include "../../src/controls.h"
#include "../../src/face_names.h"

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

// Every encoder names a bank the screen shows and every action a tool it has: one it doesn't is a dead key.
void test_every_encoder_and_action_is_known() {
  mc::ui::Face f;
  std::string err;
  mc::ui::readFace(faceText(), f, err);
  int encoders = 0, actions = 0;
  std::set<std::string> actionIds;
  for (const auto& p : f.parts)
    for (const auto& n : p.second.nodes) {
      if (n.type == mc::ui::NodeType::Encoder) {
        ++encoders;
        TEST_ASSERT_TRUE_MESSAGE(encBankOf(n.bank.c_str()) >= 0, n.id.c_str());
        TEST_ASSERT_TRUE_MESSAGE(n.enc < 8, n.id.c_str());
      }
      if (n.type == mc::ui::NodeType::Action && actionIds.insert(n.id).second) {  // (a page's other face repeats its own)
        ++actions;
        TEST_ASSERT_TRUE_MESSAGE(toolOf(n.id.c_str()) >= 0 || isStepTool(n.id.c_str()) || screenOf(n.id.c_str()) >= 0, n.id.c_str());
      }
    }
  TEST_ASSERT_TRUE(encoders >= 17);  // Euclid's 15, Cells' 2 (a step's locks are in its details)
  TEST_ASSERT_EQUAL_INT(TOOL_COUNT + SCREEN_COUNT, actions);  // each tool once, each screen (a step's two are in its details)
}

// Every view, hold, format and curve role is one the screen draws: one it doesn't is a control drawn
// plainly, a curve without its handle.
void test_every_view_hold_and_role_is_known() {
  mc::ui::Face f;
  std::string err;
  mc::ui::readFace(faceText(), f, err);
  const mc::ControlTable table(FIFTH);
  auto in = [](const std::string& v, std::initializer_list<const char*> ok) {
    for (const char* o : ok)
      if (v == o) return true;
    return false;
  };
  int curves = 0, spinners = 0, sliders = 0, segmented = 0;
  for (const auto& p : f.parts)
    for (const auto& n : p.second.nodes) {
      TEST_ASSERT_TRUE_MESSAGE(in(n.hold, {"", "reset", "none", "confirm", "mute", "solo"}), n.id.c_str());
      TEST_ASSERT_TRUE_MESSAGE(in(n.format, {"", "note"}), n.id.c_str());
      TEST_ASSERT_TRUE_MESSAGE(mc::ui::magnifyOf(n) != mc::ui::Magnify::Unknown, n.id.c_str());
      if (n.type == mc::ui::NodeType::Curve) {
        ++curves;
        TEST_ASSERT_TRUE_MESSAGE(in(n.view, {"lowpass", "envelope", "vibrato"}), n.id.c_str());
        for (const auto& b : n.bind) {
          if (n.view == "lowpass") TEST_ASSERT_TRUE_MESSAGE(in(b.role, {"cutoff", "resonance"}), n.id.c_str());
          if (n.view == "envelope") TEST_ASSERT_TRUE_MESSAGE(in(b.role, {"attack", "decay", "sustain", "release"}), n.id.c_str());
          if (n.view == "vibrato") TEST_ASSERT_TRUE_MESSAGE(in(b.role, {"rate", "depth", "delay"}), n.id.c_str());
        }
        continue;
      }
      if (n.type == mc::ui::NodeType::Song) {
        TEST_ASSERT_TRUE_MESSAGE(in(n.view, {"order", "scenes", "clips", "onward", "bars", "times", "soon", "vary", "cut"}), n.id.c_str());
        continue;
      }
      TEST_ASSERT_TRUE_MESSAGE(in(n.view, {"", "spinner", "upright", "slider", "segments", "cycle", "presets", "one", "bipolar", "play", "record"}), n.id.c_str());
      if (n.view.empty()) continue;
      if (n.view == "play" || n.view == "record") {
        // the transport's keys: a switch bound to clock.play or seq.record
        TEST_ASSERT_TRUE_MESSAGE(n.type == mc::ui::NodeType::Switch, n.id.c_str());
        TEST_ASSERT_EQUAL_INT_MESSAGE(n.view == "play" ? 1 : 3, n.bind[0].nrpn, n.id.c_str());
        continue;
      }
      if (n.view == "one") {
        TEST_ASSERT_TRUE_MESSAGE(n.type == mc::ui::NodeType::Tracks, n.id.c_str());
        continue;
      }
      TEST_ASSERT_TRUE_MESSAGE(n.type == mc::ui::NodeType::Knob, n.id.c_str());
      if (n.view == "spinner") ++spinners;
      if (n.view == "slider") ++sliders;
      if (n.view == "segments") {
        // a few options, each wide enough to touch
        ++segmented;
        const auto& c = table.at(static_cast<uint16_t>(table.indexOfNrpn(n.bind[0].nrpn)));
        TEST_ASSERT_TRUE_MESSAGE(c.hi - c.lo + 1 <= 4, n.id.c_str());
      }
    }
  TEST_ASSERT_EQUAL_INT(3, curves);       // the filter, the envelope, the vibrato
  TEST_ASSERT_EQUAL_INT(2, sliders);      // tempo and swing
  TEST_ASSERT_TRUE(spinners >= 34);       // length, the routes' 32, the keys' 3
  TEST_ASSERT_EQUAL_INT(3, segmented);    // when the keys take effect; Touch's kind of chords, how far its value reaches
}

// Whatever Touch's two ways set, each has one setting of a size, so nothing on the page moves.
void test_touch_keeps_its_places() {
  mc::ui::Face f;
  std::string err;
  mc::ui::readFace(faceText(), f, err);
  const auto* p = f.part("touch-main");
  const mc::ControlTable table(FIFTH);
  const uint16_t X = 0x59, Y = 0x5A;
  mc::ui::Rect pad{0, 0, 0, 0}, motion{0, 0, 0, 0};
  for (int x = 0; x < 22; ++x)
    for (int y = 0; y < 22; ++y) {
      auto shown = [&](const mc::ui::Node& n) {
        if (n.when.empty()) return true;
        for (const auto& w : n.when) {
          TEST_ASSERT_TRUE_MESSAGE(w.nrpn == X || w.nrpn == Y, n.id.c_str());
          for (int v : w.values) if (v == (w.nrpn == X ? x : y)) return true;
        }
        return false;
      };
      int sizeX = 0, sizeY = 0;
      for (const auto& pn : mc::ui::layoutPanel(*p, mc::ui::Rect{0, 0, 1260, 446}, 8, shown)) {
        const auto& n = *pn.node;
        for (const auto& b : n.bind) TEST_ASSERT_TRUE_MESSAGE(table.indexOfNrpn(b.nrpn) >= 0, n.id.c_str());
        if (n.way == 'x') sizeX += n.size * n.rows;
        if (n.way == 'y') sizeY += n.size * n.rows;
        if (n.id == "pad" && !pad.w) pad = pn.r;
        if (n.id == "touch_motion" && !motion.w) motion = pn.r;
        if (n.id == "pad") TEST_ASSERT_TRUE(pn.r.x == pad.x && pn.r.y == pad.y && pn.r.w == pad.w && pn.r.h == pad.h);
        if (n.id == "touch_motion") TEST_ASSERT_TRUE(pn.r.x == motion.x && pn.r.y == motion.y);
      }
      TEST_ASSERT_EQUAL_INT(24, sizeX);
      TEST_ASSERT_EQUAL_INT(16, sizeY);
    }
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
  const auto end = m.find("},\"cells\":", start);  // (the layouts' own brace, before the cells it takes)
  TEST_ASSERT_TRUE(end != std::string::npos);
  TEST_ASSERT_TRUE_MESSAGE(mc::ui::readFace(m.substr(start, end - start), f, err), err.c_str());
  TEST_ASSERT_EQUAL_INT(13, static_cast<int>(f.choices.size()));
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
  RUN_TEST(test_every_encoder_and_action_is_known);
  RUN_TEST(test_every_view_hold_and_role_is_known);
  RUN_TEST(test_touch_keeps_its_places);
  RUN_TEST(test_the_embedded_face_is_the_file);
  RUN_TEST(test_the_manifest_carries_the_face);
  return UNITY_END();
}
