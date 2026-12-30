#include <unity.h>

#include <algorithm>
#include <cstdio>
#include <cstdlib>

#include "face_vectors.h"
#include "pitch_colour_vectors.h"

#include <microcell/ui/curves.h>
#include <microcell/ui/face.h>
#include <microcell/ui/finger.h>
#include <microcell/ui/gesture.h>
#include <microcell/ui/magnify.h>
#include <microcell/ui/slide.h>
#include <microcell/ui/hues.h>
#include <microcell/ui/text.h>
#include <microcell/ui/theme.h>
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

// How a device draws, plays and colours a control: its own keys, read where they are.
void test_views_holds_tints_and_roles() {
  Face f;
  std::string err;
  TEST_ASSERT_TRUE_MESSAGE(readFace(std::string(R"({"choices": [{"id": "a", "label": "A", "tint": "amber"}], "chosen": "a",
    "columns": [1], "areas": ["m"], "cells": {"m": {"kind": "part", "part": "p"}},
    "parts": {"p": {"children": [
      {"type": "knob", "id": "ch", "view": "spinner", "hold": "none", "tint": "#102030", "format": "note"},
      {"type": "curve", "id": "f", "view": "lowpass", "tint": "violet.deep",
       "bind": [{"kind": "nrpn", "number": 8, "role": "cutoff"}, {"kind": "nrpn", "number": 9, "role": "resonance"}]},
      {"type": "tracks", "id": "t", "hold": "mute", "tint": "nonsense"}]}}})"), f, err), err.c_str());
  TEST_ASSERT_EQUAL_HEX32(hue::rgb(8), f.choices[0].tint);
  const auto& n = f.part("p")->nodes;
  TEST_ASSERT_EQUAL_STRING("spinner", n[0].view.c_str());
  TEST_ASSERT_EQUAL_STRING("none", n[0].hold.c_str());
  TEST_ASSERT_EQUAL_STRING("note", n[0].format.c_str());
  TEST_ASSERT_EQUAL_HEX32(0x102030, n[0].tint);
  TEST_ASSERT_TRUE(n[1].type == NodeType::Curve);
  TEST_ASSERT_EQUAL_STRING("lowpass", n[1].view.c_str());
  TEST_ASSERT_EQUAL_HEX32(hue::rgb(3, hue::DEEP), n[1].tint);
  TEST_ASSERT_EQUAL_STRING("cutoff", n[1].bind[0].role.c_str());
  TEST_ASSERT_EQUAL_STRING("resonance", n[1].bind[1].role.c_str());
  TEST_ASSERT_EQUAL_STRING("mute", n[2].hold.c_str());
  TEST_ASSERT_EQUAL_HEX32(0, n[2].tint);  // a name that is no hue: none
}

void test_hues_by_name() {
  TEST_ASSERT_EQUAL_HEX32(0xF0D828, hue::parse("amber", 0));
  TEST_ASSERT_EQUAL_HEX32(0xFFB040, hue::parse("orange", 0));
  TEST_ASSERT_EQUAL_HEX32(0x0A4258, hue::parse("cyan.deep", 0));
  TEST_ASSERT_EQUAL_HEX32(0xFCFCFC, hue::parse("grey.pale", 0));
  TEST_ASSERT_EQUAL_HEX32(0xABCDEF, hue::parse("#abcdef", 0));
  TEST_ASSERT_EQUAL_HEX32(7, hue::parse("cyan.loud", 7));
  TEST_ASSERT_EQUAL_HEX32(7, hue::parse("#abc", 7));
  TEST_ASSERT_EQUAL_HEX32(7, hue::parse("", 7));
  TEST_ASSERT_EQUAL_HEX32(0x808080, hue::mix(0x000000, 0xFFFFFF, 128) & 0xFEFEFE);
}

// A tap, a hold, repeats that come faster, a drag: told apart by time and distance alone.
void test_a_press_is_a_tap_a_hold_or_a_drag() {
  Press p(Press::Timing{400, 200, 50, 10});
  p.down(100, 100, 0);
  TEST_ASSERT_TRUE(p.at(103, 104, 100) == Press::Event::None);  // a wobble is still
  TEST_ASSERT_TRUE(p.up() == Press::Event::Tap);

  p.down(100, 100, 1000);
  TEST_ASSERT_TRUE(p.at(100, 100, 1399) == Press::Event::None);
  TEST_ASSERT_TRUE(p.holdProgress(1200) > 0.49f && p.holdProgress(1200) < 0.51f);
  TEST_ASSERT_TRUE(p.at(100, 100, 1400) == Press::Event::Hold);
  TEST_ASSERT_TRUE(p.at(100, 100, 1500) == Press::Event::None);  // said once
  TEST_ASSERT_TRUE(p.up() == Press::Event::None);                // a hold is no tap

  p.down(100, 100, 2000);
  TEST_ASSERT_TRUE(p.at(100, 130, 2100) == Press::Event::Drag);
  TEST_ASSERT_TRUE(p.at(100, 100, 2600) == Press::Event::None);  // back where it started: still a drag, no hold
  TEST_ASSERT_TRUE(p.dragged());
  TEST_ASSERT_TRUE(p.up() == Press::Event::None);

  // repeating: the first at the hold, then 200 ms, then shorter each time, never under 50
  p.down(0, 0, 0);
  TEST_ASSERT_TRUE(p.at(0, 0, 400, true) == Press::Event::Repeat);
  TEST_ASSERT_TRUE(p.at(0, 0, 599, true) == Press::Event::None);
  TEST_ASSERT_TRUE(p.at(0, 0, 600, true) == Press::Event::Repeat);
  uint32_t t = 600, last = 600, gap = 1000;
  int repeats = 0;
  while (t < 5000) {
    if (p.at(0, 0, ++t, true) == Press::Event::Repeat) {
      TEST_ASSERT_TRUE(t - last <= gap);
      TEST_ASSERT_TRUE(t - last >= 50);
      gap = t - last, last = t, ++repeats;
    }
  }
  TEST_ASSERT_EQUAL_UINT32(50, gap);
  TEST_ASSERT_TRUE(repeats > 50);
}

void test_curves_have_their_shapes() {
  // the low-pass: flat far below, -3 dB at a flat Q's cutoff, a peak at a high one, falling 12 dB an octave
  TEST_ASSERT_FLOAT_WITHIN(0.1f, 0.0f, curve::lowpassDb(-6, 0.7071f));
  TEST_ASSERT_FLOAT_WITHIN(0.1f, -3.0f, curve::lowpassDb(0, 0.7071f));
  TEST_ASSERT_TRUE(curve::lowpassDb(0, 4) > 11);
  TEST_ASSERT_FLOAT_WITHIN(0.3f, 12.0f, curve::lowpassDb(3, 0.7071f) - curve::lowpassDb(4, 0.7071f));
  // the envelope: up, down to sustain, held, released to nothing, each stage ending where it says
  curve::Envelope e;
  e.attack = 10, e.decay = 20, e.sustain = 0.5f, e.gate = 50, e.release = 30;
  TEST_ASSERT_FLOAT_WITHIN(1e-4f, 0.5f, e.at(5));
  TEST_ASSERT_FLOAT_WITHIN(1e-4f, 1.0f, e.at(10));
  TEST_ASSERT_TRUE(e.at(20) < 1 && e.at(20) > 0.5f);
  TEST_ASSERT_FLOAT_WITHIN(1e-4f, 0.5f, e.at(30));
  TEST_ASSERT_FLOAT_WITHIN(1e-4f, 0.5f, e.at(49));
  TEST_ASSERT_TRUE(e.at(60) < 0.5f && e.at(60) > 0);
  TEST_ASSERT_FLOAT_WITHIN(1e-4f, 0.0f, e.at(80));
  TEST_ASSERT_FLOAT_WITHIN(1e-4f, 0.0f, e.at(-1));
  // the vibrato: nothing before its delay, a crest a quarter cycle after, faded in
  TEST_ASSERT_FLOAT_WITHIN(1e-4f, 0.0f, curve::vibrato(9, 10, 1));
  TEST_ASSERT_FLOAT_WITHIN(1e-3f, 1.0f, curve::vibrato(10.25f, 10, 1));
  TEST_ASSERT_FLOAT_WITHIN(1e-3f, 0.25f, curve::vibrato(10.25f, 10, 1, 1));
}

void test_text_is_cut_to_fit() {
  auto letters = [](const char* s) { return static_cast<int>(std::strlen(s)) * 10; };  // ten pixels a letter
  char out[16];
  TEST_ASSERT_FALSE(fitText("Cutoff", 60, letters, out, sizeof(out)));
  TEST_ASSERT_EQUAL_STRING("Cutoff", out);
  TEST_ASSERT_TRUE(fitText("Resonance", 60, letters, out, sizeof(out)));
  TEST_ASSERT_EQUAL_STRING("Reso..", out);
  TEST_ASSERT_TRUE(fitText("Vib depth", 60, letters, out, sizeof(out)));
  TEST_ASSERT_EQUAL_STRING("Vib..", out);  // no space left before the dots
  TEST_ASSERT_TRUE(fitText("Anything", 10, letters, out, sizeof(out)));
  TEST_ASSERT_EQUAL_STRING("", out);
  TEST_ASSERT_TRUE(fitText("A very long name indeed", 1000, letters, out, 8));
  TEST_ASSERT_EQUAL_STRING("A ver..", out);  // cut by the room in `out` too
  const int sizes[3] = {24, 18, 12};
  auto sized = [](const char* s, int px) { return static_cast<int>(std::strlen(s)) * px / 2; };
  TEST_ASSERT_EQUAL_INT(24, fitSize("Pan", 40, sizes, 3, sized));
  TEST_ASSERT_EQUAL_INT(18, fitSize("Chorus", 60, sizes, 3, sized));
  TEST_ASSERT_EQUAL_INT(12, fitSize("Expression", 10, sizes, 3, sized));
}

void test_the_wheel_places_points_and_pitches() {
  namespace c = mc::color;
  // any scale: its place in the cycle is the angle, the cycle the turn of the helix
  TEST_ASSERT_EQUAL_FLOAT(90, c::angleOf(3, 12));
  TEST_ASSERT_EQUAL_FLOAT(180, c::angleOf(-2, 4));
  TEST_ASSERT_EQUAL_FLOAT(0, c::angleOf(7, 7));
  TEST_ASSERT_EQUAL_INT(1, c::turnOf(7, 7));
  TEST_ASSERT_EQUAL_INT(-1, c::turnOf(-0.5f, 12));
  // pitch as cells' pitchHue: a semitone 30 degrees, C at 0, whatever the octave
  TEST_ASSERT_EQUAL_FLOAT(0, c::pitchAngle(60));
  TEST_ASSERT_EQUAL_FLOAT(210, c::pitchAngle(43));
  TEST_ASSERT_EQUAL_FLOAT(330, c::pitchAngle(-1));
  TEST_ASSERT_EQUAL_INT(4, c::octaveOf(60));
  TEST_ASSERT_EQUAL_INT(-1, c::octaveOf(0));
  // the ring is OKLCH's hue circle at the fourth octave's lightness, as vivid as sRGB shows
  TEST_ASSERT_EQUAL_HEX32(c::note(60), c::ring(c::pitchAngle(0)));
  TEST_ASSERT_EQUAL_HEX32(c::note(67), c::ring(c::pitchAngle(7)));
  TEST_ASSERT_EQUAL_HEX32(c::ring(0), c::ring(360));
}

void test_the_wheel_washes_and_shades() {
  namespace c = mc::color;
  TEST_ASSERT_EQUAL_HEX32(0x808080, c::grey(0.5f) & 0xFEFEFE);
  // no saturation: the grey as light as the colour; full: the colour
  const uint32_t blue = c::ring(210);
  const int l = c::luma(blue);
  TEST_ASSERT_EQUAL_HEX32(c::rgb(l, l, l), c::wash(blue, 0));
  TEST_ASSERT_EQUAL_HEX32(blue, c::wash(blue, 1));
  // height: 0 black, 0.5 itself, 1 white
  TEST_ASSERT_EQUAL_HEX32(0x000000, c::shade(blue, 0));
  TEST_ASSERT_EQUAL_HEX32(blue, c::shade(blue, 0.5f));
  TEST_ASSERT_EQUAL_HEX32(0xFFFFFF, c::shade(blue, 1));
  // a tone: lightness alone says how light, whatever the hue; no saturation is a grey
  TEST_ASSERT_INT_WITHIN(1, c::red(c::tone(90, 0, 0.6f)), c::green(c::tone(90, 0, 0.6f)));
  TEST_ASSERT_EQUAL_HEX32(0x000000, c::tone(30, 1, 0));
  TEST_ASSERT_EQUAL_HEX32(0xFFFFFF, c::tone(30, 1, 1));
  // a note: darker low and brighter high, kept readable at the ends
  TEST_ASSERT_TRUE(c::luma(c::note(36)) < c::luma(c::note(60)));
  TEST_ASSERT_TRUE(c::luma(c::note(84)) > c::luma(c::note(60)));
  TEST_ASSERT_TRUE(c::luma(c::note(0)) > 20 && c::luma(c::note(127)) < 250);
}

// The family's pitch-colour contract, version 2: every note's colour within 1 a channel.
void test_the_wheel_meets_pitch_colour_v2() {
  namespace c = mc::color;
  int missed = 0;
  for (const auto& v : PITCH_COLOUR_V2) {
    const uint32_t got = c::note(v.midi);
    const bool ok = std::abs(c::red(got) - c::red(v.hex)) <= 1 && std::abs(c::green(got) - c::green(v.hex)) <= 1 &&
                    std::abs(c::blue(got) - c::blue(v.hex)) <= 1;
    if (!ok) {
      ++missed;
      std::printf("midi %d: %06X, the contract %06X\n", v.midi, static_cast<unsigned>(got), static_cast<unsigned>(v.hex));
    }
  }
  TEST_ASSERT_EQUAL_INT(128, static_cast<int>(sizeof(PITCH_COLOUR_V2) / sizeof(PITCH_COLOUR_V2[0])));
  TEST_ASSERT_EQUAL_INT(0, missed);
}

void test_the_theme_says_how_specific() {
  namespace c = mc::color;
  // a note is more saturated than a category, a category than a page, a page than a choice
  auto chroma = [](uint32_t x) {
    const int hi = std::max({c::red(x), c::green(x), c::blue(x)}), lo = std::min({c::red(x), c::green(x), c::blue(x)});
    return hi - lo;
  };
  TEST_ASSERT_TRUE(chroma(theme::note(67)) > chroma(theme::category(210)));
  TEST_ASSERT_TRUE(chroma(theme::category(210)) > chroma(theme::page(210)));
  TEST_ASSERT_TRUE(chroma(theme::page(210)) > chroma(theme::choice(210, false)));
  // a dark ground, bright things on it
  TEST_ASSERT_TRUE(c::luma(theme::ground()) < c::luma(theme::key()));
  TEST_ASSERT_TRUE(c::luma(theme::key()) < c::luma(theme::line()));
  TEST_ASSERT_TRUE(c::luma(theme::ink()) > 220);
  TEST_ASSERT_TRUE(c::luma(theme::choice(0, true)) > c::luma(theme::choice(0, false)));
  // pages round the ring in their order
  TEST_ASSERT_EQUAL_FLOAT(0, theme::pageAngle(0, 11));
  TEST_ASSERT_FLOAT_WITHIN(0.01f, 360.0f * 4 / 11, theme::pageAngle(4, 11));
  // a face names a point on the wheel: "@angle/saturation/lightness"
  TEST_ASSERT_EQUAL_HEX32(theme::page(210), hue::parse("@210/42/66", 0));
  TEST_ASSERT_EQUAL_HEX32(c::ring(210), hue::parse("@210", 0));
  TEST_ASSERT_EQUAL_HEX32(c::tone(90, 0.3f, c::RING_LIGHT), hue::parse("@90/30", 0));
  TEST_ASSERT_EQUAL_HEX32(7, hue::parse("@", 7));
  TEST_ASSERT_EQUAL_HEX32(7, hue::parse("@90/x", 7));
  TEST_ASSERT_EQUAL_HEX32(7, hue::parse("@1/2/3/4", 7));
}

// The family's face contract, version 1: every vector's problems, areas and controls, exactly.
void test_the_face_contract_v1() {
  json::Reader r;
  json::Value file, lifted;
  TEST_ASSERT_TRUE(r.parse(std::string(FACE_VECTORS), file));
  TEST_ASSERT_TRUE(r.parse(std::string(FACE_LIFTED), lifted));
  TEST_ASSERT_EQUAL_STRING("face", file["contract"].str().c_str());
  TEST_ASSERT_EQUAL_INT(1, static_cast<int>(file["version"].num()));
  auto named = [&](const std::string& n) -> const json::Value& {
    const json::Value& w = file["faces"][n.c_str()];
    return w.isObject() ? w : lifted["faces"][n.c_str()];
  };
  int problems = 0, layouts = 0, panels = 0, missed = 0;
  for (const auto& v : file["vectors"].items) {
    Face f;
    std::string err;
    const json::Value& fv = v["face"].isString() ? named(v["face"].str()) : v["face"];
    TEST_ASSERT_TRUE_MESSAGE(readFace(fv, f, err), err.c_str());
    const std::string kind = v["kind"].str();
    if (kind == "problems") {
      ++problems;
      const auto got = faceProblems(f);
      bool same = got.size() == v["problems"].items.size();
      for (size_t i = 0; same && i < got.size(); ++i) same = got[i] == v["problems"][i].str();
      if (!same) ++missed, std::printf("problems of %s differ\n", v["name"].isString() ? v["name"].str().c_str() : v["face"].str().c_str());
    } else if (kind == "layout") {
      ++layouts;
      const auto& b = v["box"];
      const Rect box{static_cast<int>(b["x"].num()), static_cast<int>(b["y"].num()), static_cast<int>(b["w"].num()), static_cast<int>(b["h"].num())};
      const auto got = layoutFace(f, box, static_cast<int>(v["gap"].num()), [&](const Cell& c) {
        for (const auto& m : f.cells)
          if (&m.second == &c) return static_cast<int>(v["auto"][m.first.c_str()].num(0));
        return 0;
      });
      bool same = got.size() == v["areas"].items.size();
      for (size_t i = 0; same && i < got.size(); ++i) {
        const auto& a = v["areas"][i];
        same = got[i].name == a["name"].str() && got[i].r.x == a["x"].num() && got[i].r.y == a["y"].num() && got[i].r.w == a["w"].num() &&
               got[i].r.h == a["h"].num();
      }
      if (!same) ++missed, std::printf("layout of %s at %d differs\n", v["face"].str().c_str(), box.w);
    } else if (kind == "panel") {
      ++panels;
      const Panel* p = f.part(v["part"].str());
      TEST_ASSERT_NOT_NULL(p);
      int cols = p->columns;
      if (cols == 0)
        for (const auto& n : p->nodes) cols += n.size;
      const auto& b = v["box"];
      const Rect box{static_cast<int>(b["x"].num()), static_cast<int>(b["y"].num()), static_cast<int>(b["w"].num()), static_cast<int>(b["h"].num())};
      const auto got = layoutPanel(*p, box, static_cast<int>(v["gap"].num()));
      bool same = cols == v["columns"].num() && got.size() == v["controls"].items.size();
      for (size_t i = 0; same && i < got.size(); ++i) {
        const auto& c = v["controls"][i];
        same = got[i].r.x == c["x"].num() && got[i].r.y == c["y"].num() && got[i].r.w == c["w"].num() && got[i].r.h == c["h"].num();
      }
      if (!same) ++missed, std::printf("part %s of %s differs\n", v["part"].str().c_str(), v["face"].str().c_str());
    }
  }
  TEST_ASSERT_EQUAL_INT(12, problems);
  TEST_ASSERT_EQUAL_INT(8, layouts);
  TEST_ASSERT_EQUAL_INT(16, panels);
  TEST_ASSERT_EQUAL_INT(0, missed);
}

// A finger that comes down anywhere on a 1280 px wide screen, with the value anywhere, slides it to
// both its ends and lands on every whole value where there is room.
void test_a_slide_reaches_both_ends_from_anywhere() {
  for (bool across : {true, false})
    for (int at = 0; at < 1280; at += 40)
      for (float v : {40.0f, 41.0f, 120.0f, 239.0f, 240.0f}) {
        Slide sl;
        Slide::Way w;
        w.lo = 40, w.hi = 240, w.pxPer = 4.5f, w.perS = 200, w.from = 0, w.to = 1280, w.across = across;
        uint32_t ms = 0;
        const int more = across ? 1279 : 0, less = across ? 0 : 1279;
        sl.begin(w, at, v, ms);
        TEST_ASSERT_EQUAL_FLOAT(v, sl.move(at, ms += 16));  // nothing moved, nothing changed
        auto drag = [&](int from, int to) {
          for (int i = 1; i <= 20; ++i) sl.move(from + (to - from) * i / 20, ms += 16);
          for (int i = 0; i < 150; ++i) sl.move(to, ms += 16);  // held there
          return sl.value();
        };
        if (std::abs(more - at) >= Slide::MOVED) TEST_ASSERT_EQUAL_FLOAT(240, drag(at, more));
        TEST_ASSERT_EQUAL_FLOAT(40, drag(more, less));
        if (std::abs(more - at) >= Slide::MOVED) TEST_ASSERT_EQUAL_FLOAT(240, drag(less, more));
      }
}

// Its ends are drawn where the finger finds them: on the screen when there is room for them, shortened
// to it, and the value under the finger.
void test_a_slides_track_is_where_the_finger_goes() {
  Slide sl;
  Slide::Way w;
  w.lo = 0, w.hi = 100, w.pxPer = 9, w.from = 0, w.to = 1280, w.across = true;
  sl.begin(w, 1000, 50, 0);
  TEST_ASSERT_EQUAL_INT(1000, sl.where(50));
  TEST_ASSERT_EQUAL_INT(1279 - Slide::EDGE, sl.where(100));  // shortened: 450 px would leave the screen
  TEST_ASSERT_EQUAL_INT(550, sl.where(0));                   // 450 px, as there is room
  sl.move(1100, 16);
  TEST_ASSERT_INT_WITHIN(1, 1100, sl.where(sl.value()));
}

// Detents have no end: they go on at the edge while the finger stays, and stop when it leaves it.
void test_a_slide_without_ends_runs_at_the_edge() {
  Slide sl;
  Slide::Way w;
  w.from = 64, w.to = 720;
  sl.begin(w, 690, 0, 0);
  TEST_ASSERT_EQUAL_FLOAT(0, sl.move(690, 1000));  // down near the edge, not moved: nothing runs
  sl.move(715, 1016);
  const float a = sl.value();
  sl.move(715, 2016);
  TEST_ASSERT_FLOAT_WITHIN(0.1f, a - 12, sl.value());
  const float b = sl.move(600, 2032);
  TEST_ASSERT_EQUAL_FLOAT(b, sl.move(600, 5000));
}

void test_a_finger_means_the_nearest() {
  const Rect r[2] = {{0, 0, 50, 50}, {58, 0, 50, 50}};
  auto at = [&](int i) { return r[i]; };
  TEST_ASSERT_EQUAL_INT(0, nearest(2, at, 52, 10, 8));
  TEST_ASSERT_EQUAL_INT(1, nearest(2, at, 55, 10, 8));
  TEST_ASSERT_EQUAL_INT(1, nearest(2, at, 60, 57, 8));
  TEST_ASSERT_EQUAL_INT(-1, nearest(2, at, 60, 70, 8));
  int x = 120, y = -4;
  onto(r[1], x, y);
  TEST_ASSERT_TRUE(r[1].contains(x, y));
  TEST_ASSERT_FLOAT_WITHIN(0.01f, 11.56f, pxPerMm(1280, 720, 5));
}

void test_magnify_by_kind_and_by_name() {
  Node n;
  n.type = NodeType::Knob;
  TEST_ASSERT_TRUE(magnifyOf(n) == Magnify::Ring);
  n.view = "slider";
  TEST_ASSERT_TRUE(magnifyOf(n) == Magnify::Track);
  n.view = "spinner";
  TEST_ASSERT_TRUE(magnifyOf(n) == Magnify::Words);
  n.magnify = "none";
  TEST_ASSERT_TRUE(magnifyOf(n) == Magnify::None);
  n.magnify = "big";
  TEST_ASSERT_TRUE(magnifyOf(n) == Magnify::Unknown);
  // words clear of the finger, on the screen
  const Rect screen{0, 64, 1280, 656};
  for (int y : {70, 400, 715}) {
    const auto r = clearOf(1270, y, 360, 180, screen);
    TEST_ASSERT_TRUE(!r.contains(1270, y) && r.x + r.w <= 1280 && r.y >= 64 && r.y + r.h <= 720);
  }
}

int main() {
  UNITY_BEGIN();
  RUN_TEST(test_a_slide_reaches_both_ends_from_anywhere);
  RUN_TEST(test_a_slides_track_is_where_the_finger_goes);
  RUN_TEST(test_a_slide_without_ends_runs_at_the_edge);
  RUN_TEST(test_a_finger_means_the_nearest);
  RUN_TEST(test_magnify_by_kind_and_by_name);
  RUN_TEST(test_json_reads_what_a_face_holds);
  RUN_TEST(test_json_says_where_it_fails);
  RUN_TEST(test_a_face_reads_in_devicefaces_shape);
  RUN_TEST(test_problems_as_cell_universe_says_them);
  RUN_TEST(test_areas_fill_the_bounds_auto_first);
  RUN_TEST(test_a_panel_places_each_control_where_it_fits);
  RUN_TEST(test_the_face_contract_v1);
  RUN_TEST(test_a_brains_own_types_and_keys);
  RUN_TEST(test_views_holds_tints_and_roles);
  RUN_TEST(test_hues_by_name);
  RUN_TEST(test_a_press_is_a_tap_a_hold_or_a_drag);
  RUN_TEST(test_curves_have_their_shapes);
  RUN_TEST(test_text_is_cut_to_fit);
  RUN_TEST(test_the_wheel_places_points_and_pitches);
  RUN_TEST(test_the_wheel_washes_and_shades);
  RUN_TEST(test_the_wheel_meets_pitch_colour_v2);
  RUN_TEST(test_the_theme_says_how_specific);
  return UNITY_END();
}
