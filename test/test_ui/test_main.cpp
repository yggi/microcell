#include <unity.h>

#include <microcell/ui/face.h>
#include <microcell/ui/json.h>

using namespace mc::ui;

void setUp() {}
void tearDown() {}

void test_json_reads_what_a_face_holds() {
  json::Reader r;
  json::Value v;
  TEST_ASSERT_TRUE(r.parse(std::string(R"({"a": [1, -2.5, "x\"y", true, null], "b": {"c": "A"}})"), v));
  TEST_ASSERT_EQUAL_INT(5, static_cast<int>(v["a"].size()));
  TEST_ASSERT_TRUE(v["a"][1].num() == -2.5);
  TEST_ASSERT_EQUAL_STRING("x\"y", v["a"][2].str().c_str());
  TEST_ASSERT_TRUE(v["a"][3].flag());
  TEST_ASSERT_TRUE(v["a"][4].isNull());
  TEST_ASSERT_EQUAL_STRING("A", v["b"]["c"].str().c_str());
  TEST_ASSERT_TRUE(v["missing"]["deeper"].isNull());
}

void test_json_says_where_it_fails() {
  json::Reader r;
  json::Value v;
  TEST_ASSERT_FALSE(r.parse(std::string(R"({"a": [1, 2})"), v));
  TEST_ASSERT_EQUAL_UINT32(11, r.errorAt);
  TEST_ASSERT_FALSE(r.parse(std::string("[1] 2"), v));
  TEST_ASSERT_FALSE(r.parse(std::string("{\"a\" 1}"), v));
}

// Two pages as choices, an auto column of keys, a part by choice: the shape cell-universe's microcell faces have.
static const char* FACE = R"({
  "choices": [{"id": "one", "label": "One"}, {"id": "two", "label": "Two", "tint": "#ff0000"}],
  "chosen": "one",
  "columns": ["auto", 1, 2],
  "areas": ["keys screen screen", "keys main main"],
  "cells": {
    "keys": {"kind": "keys", "keys": [{"choice": "one"}, {"choice": "two"}], "columns": 1, "tall": true},
    "screen": {"kind": "screen"},
    "main": {"kind": "part", "part": "{choice}-main"}
  },
  "parts": {
    "one-main": {"id": "p1", "name": "One", "channel": 2, "children": [
      {"type": "knob", "id": "a", "label": "A", "bind": [{"kind": "nrpn", "number": 260, "range": [0, 16383], "channel": 1}]},
      {"type": "xy", "id": "m", "label": "Morph", "size": 2, "bind": [{"kind": "nrpn", "number": 1, "axis": "x"}, {"kind": "nrpn", "number": 2, "axis": "y"}]}
    ]},
    "two-main": {"id": "p2", "name": "Two", "children": [{"group": "g", "label": "G", "columns": 2, "children": [
      {"type": "steps", "id": "s", "label": "S", "size": 2, "rows": 2}, {"type": "switch", "id": "w", "label": "W"}, {"type": "mystery", "id": "q"}
    ]}]}
  },
  "look": {"face": "#101010", "accent": "#00ff00"}
})";

void test_a_face_reads_in_devicefaces_shape() {
  Face f;
  std::string err;
  TEST_ASSERT_TRUE_MESSAGE(readFace(std::string(FACE), f, err), err.c_str());
  TEST_ASSERT_EQUAL_INT(0, static_cast<int>(faceProblems(f).size()));
  TEST_ASSERT_EQUAL_UINT32(0xff0000, f.choices[1].tint);
  TEST_ASSERT_TRUE(f.columns[0] == Face::AUTO);
  TEST_ASSERT_EQUAL_STRING("screen", f.areas[0][2].c_str());
  TEST_ASSERT_EQUAL_STRING("two-main", partFor(f.cell("main")->part, "two").c_str());
  const Panel* one = f.part("one-main");
  TEST_ASSERT_EQUAL_UINT16(260, one->nodes[0].bind[0].nrpn);
  TEST_ASSERT_EQUAL_UINT8(1, one->nodes[0].bind[0].channel);
  TEST_ASSERT_EQUAL_UINT8(2, one->nodes[1].bind[0].channel);  // the panel's channel when the binding says none
  TEST_ASSERT_EQUAL_CHAR('y', one->nodes[1].bind[1].axis);
  const Panel* two = f.part("two-main");
  TEST_ASSERT_EQUAL_UINT8(2, two->columns);  // a group's columns are its panel's
  TEST_ASSERT_TRUE(two->nodes[0].type == NodeType::Steps);
  TEST_ASSERT_TRUE(two->nodes[2].type == NodeType::Unknown);
  TEST_ASSERT_EQUAL_UINT32(0x00ff00, f.look.accent);
  TEST_ASSERT_EQUAL_UINT32(0x3a3d44, f.look.line);  // unsaid: the default
}

void test_problems_as_cell_universe_says_them() {
  Face f;
  std::string err;
  readFace(std::string(FACE), f, err);
  f.chosen = "three";
  f.areas[1] = {"keys", "main", "keys"};
  f.parts.pop_back();
  const auto p = faceProblems(f);
  bool chosen = false, part = false, rect = false;
  for (const auto& s : p) {
    chosen |= s == "the choice made first, three, is not a choice";
    part |= s == "area main: no part two-main";
    rect |= s == "area keys is not a rectangle";
  }
  TEST_ASSERT_TRUE(chosen);
  TEST_ASSERT_TRUE(part);
  TEST_ASSERT_TRUE(rect);
}

void test_areas_fill_the_bounds_auto_first() {
  Face f;
  std::string err;
  readFace(std::string(FACE), f, err);
  const auto placed = layoutFace(f, Rect{0, 0, 1000, 400}, 10, [](const Cell& c) { return c.kind == Cell::Kind::Keys ? 120 : 0; });
  TEST_ASSERT_EQUAL_INT(3, static_cast<int>(placed.size()));
  for (const auto& a : placed) {
    if (a.name == "keys") {
      TEST_ASSERT_EQUAL_INT(0, a.r.x);
      TEST_ASSERT_EQUAL_INT(120, a.r.w);
      TEST_ASSERT_EQUAL_INT(400, a.r.h);
    } else if (a.name == "screen") {
      TEST_ASSERT_EQUAL_INT(130, a.r.x);
      TEST_ASSERT_EQUAL_INT(870, a.r.w);  // 1000 - 120 - two gaps, all of it: the 1 and the 2 share it
      TEST_ASSERT_EQUAL_INT(195, a.r.h);
    } else {
      TEST_ASSERT_EQUAL_INT(205, a.r.y);
    }
  }
}

void test_a_panel_places_each_control_where_it_fits() {
  Face f;
  std::string err;
  readFace(std::string(FACE), f, err);
  const auto two = layoutPanel(*f.part("two-main"), Rect{0, 0, 210, 330}, 10);
  TEST_ASSERT_EQUAL_INT(3, static_cast<int>(two.size()));
  // steps: both columns, two of the three rows; the switch and the mystery side by side under it
  TEST_ASSERT_EQUAL_INT(210, two[0].r.w);
  TEST_ASSERT_EQUAL_INT(2 * 103 + 10, two[0].r.h);
  TEST_ASSERT_EQUAL_INT(2 * (103 + 10), two[1].r.y);
  TEST_ASSERT_EQUAL_INT(0, two[1].r.x);
  TEST_ASSERT_EQUAL_INT(110, two[2].r.x);
  const auto one = layoutPanel(*f.part("one-main"), Rect{0, 0, 300, 100}, 0);
  TEST_ASSERT_EQUAL_INT(100, one[0].r.w);  // one row of three columns: the knob one, the xy two
  TEST_ASSERT_EQUAL_INT(200, one[1].r.w);
  TEST_ASSERT_TRUE(one[1].r.contains(150, 50));
}

// The brain's own types and keys: a binding that follows the active track, a keyboard's range.
void test_a_brains_own_types_and_keys() {
  Face f;
  std::string err;
  const char* text = R"({"choices": [{"id": "a"}], "chosen": "a", "columns": [1], "areas": ["m"],
    "cells": {"m": {"kind": "part", "part": "p"}},
    "parts": {"p": {"id": "p", "name": "P", "children": [
      {"type": "program", "id": "program", "bind": [{"kind": "nrpn", "number": 258, "follow": "track"}]},
      {"type": "fader", "id": "v", "bind": [{"kind": "nrpn", "number": 260}]},
      {"type": "keyboard", "id": "k", "low": 36, "high": 60},
      {"type": "perform", "id": "fx"}, {"type": "button", "id": "b"},
      {"type": "encoder", "id": "e", "bank": "step", "enc": 3}, {"type": "action", "id": "duplicate"},
      {"type": "drums", "id": "d"}, {"type": "euclid", "id": "eu"}, {"type": "cells", "id": "c"}]}}})";
  TEST_ASSERT_TRUE_MESSAGE(readFace(std::string(text), f, err), err.c_str());
  const auto& n = f.part("p")->nodes;
  TEST_ASSERT_TRUE(n[0].type == NodeType::Program);
  TEST_ASSERT_TRUE(n[0].bind[0].follow);
  TEST_ASSERT_TRUE(n[1].type == NodeType::Fader);
  TEST_ASSERT_FALSE(n[1].bind[0].follow);
  TEST_ASSERT_TRUE(n[2].type == NodeType::Keyboard);
  TEST_ASSERT_EQUAL_UINT8(36, n[2].low);
  TEST_ASSERT_EQUAL_UINT8(60, n[2].high);
  TEST_ASSERT_TRUE(n[3].type == NodeType::Perform);
  TEST_ASSERT_TRUE(n[4].type == NodeType::Button);
  TEST_ASSERT_TRUE(n[5].type == NodeType::Encoder);
  TEST_ASSERT_EQUAL_STRING("step", n[5].bank.c_str());
  TEST_ASSERT_EQUAL_UINT8(3, n[5].enc);
  TEST_ASSERT_TRUE(n[6].type == NodeType::Action);
  TEST_ASSERT_TRUE(n[7].type == NodeType::Drums);
  TEST_ASSERT_TRUE(n[8].type == NodeType::Euclid);
  TEST_ASSERT_TRUE(n[9].type == NodeType::Cells);
}

int main() {
  UNITY_BEGIN();
  RUN_TEST(test_json_reads_what_a_face_holds);
  RUN_TEST(test_json_says_where_it_fails);
  RUN_TEST(test_a_face_reads_in_devicefaces_shape);
  RUN_TEST(test_problems_as_cell_universe_says_them);
  RUN_TEST(test_areas_fill_the_bounds_auto_first);
  RUN_TEST(test_a_panel_places_each_control_where_it_fits);
  RUN_TEST(test_a_brains_own_types_and_keys);
  return UNITY_END();
}
