// vox-cell's instrument on the computer: a tap plants and sounds, a drag paints, the heaviest notes
// get the twelve voices, a note that goes leaves its voice free once faded.
#include <unity.h>

#include <cstring>

#include "../../src/engine.h"
#include "../../src/instrument.h"
#include "../../src/rings.h"

using namespace voxcell;
using namespace voxcell::instrument;
using Inst = Instrument<480>;

void setUp() {}
void tearDown() {}

static int alive(const Inst& in) {
  int n = 0;
  for (int i = 0; i < CELLS; ++i) n += in.life.state[i] ? 1 : 0;
  return n;
}
static int sounding(const Inst& in) {
  int n = 0;
  for (int v = 0; v < VOICES; ++v) n += in.voices()[v].note >= 0 && in.voices()[v].level > 0 ? 1 : 0;
  return n;
}

void test_a_tap_plants_and_sounds_at_once() {
  static Inst in;
  in.begin(1, 0);  // an empty field
  TEST_ASSERT_EQUAL_INT(0, sounding(in));
  Finger f{0, 100, 300, 30};  // row 15
  in.update(&f, 1, 1000);
  TEST_ASSERT_TRUE(in.update(nullptr, 0, 1100));  // let go within the tap time
  TEST_ASSERT_TRUE(alive(in) >= 5 && alive(in) <= 7);
  TEST_ASSERT_EQUAL_INT(1, sounding(in));
  const Target* t = in.voices();
  for (int v = 0; v < VOICES; ++v)
    if (t[v].note >= 0) {
      TEST_ASSERT_EQUAL_INT(1, t[v].note % BANDS);  // rows 12-17 are the second band from the bottom
      TEST_ASSERT_TRUE(t[v].pan < 0);               // the left side
      TEST_ASSERT_TRUE(t[v].tau < 0.2f);            // a touch glides fast
    }
}

void test_a_drag_paints_its_path_in_one_colour() {
  static Inst in;
  in.begin(1, 0);
  for (int k = 0; k <= 10; ++k) {
    Finger f{0, static_cast<int16_t>(20 + 40 * k), 250, 30};
    in.update(&f, 1, 1000 + 20 * k);
  }
  in.update(nullptr, 0, 1300);
  TEST_ASSERT_TRUE(alive(in) >= 10);
  uint8_t colour = 0;
  for (int i = 0; i < CELLS; ++i)
    if (in.life.state[i]) {
      if (!colour) colour = in.life.state[i];
      TEST_ASSERT_EQUAL_UINT8(colour, in.life.state[i]);
    }
  TEST_ASSERT_TRUE(in.sparkle > 0);
}

void test_the_heaviest_notes_get_the_twelve_voices() {
  static Inst in;
  in.begin(7, 40);  // a dense soup: all 20 notes alive
  TEST_ASSERT_EQUAL_INT(VOICES, sounding(in));
  bool seen[Inst::NOTES] = {};
  for (int v = 0; v < VOICES; ++v) {
    const int n = in.voices()[v].note;
    TEST_ASSERT_FALSE(seen[n]);  // no note twice
    seen[n] = true;
    TEST_ASSERT_TRUE(in.voices()[v].level > 0 && in.voices()[v].level <= 1);
  }
}

void test_a_gone_note_frees_its_voice_after_fading() {
  static Inst in;
  in.begin(1, 0);
  Finger f{0, 240, 60, 30};
  in.update(&f, 1, 1000);
  in.update(nullptr, 0, 1100);
  int voice = -1;
  for (int v = 0; v < VOICES; ++v)
    if (in.voices()[v].note >= 0) voice = v;
  TEST_ASSERT_TRUE(voice >= 0);
  std::memset(in.life.state, 0, sizeof(in.life.state));  // the field cleared
  in.update(nullptr, 0, 2000);                            // a generation: fading
  TEST_ASSERT_EQUAL_FLOAT(0, in.voices()[voice].level);
  TEST_ASSERT_TRUE(in.voices()[voice].note >= 0);  // still its note while it fades
  for (uint32_t t = 2900; t < 6000; t += 900) in.update(nullptr, 0, t);
  TEST_ASSERT_EQUAL_INT(-1, in.voices()[voice].note);
}

void test_the_engine_plays_the_targets() {
  static Inst in;
  static Engine engine;
  in.begin(7, 25);
  engine.begin();
  engine.set(in.voices());
  float buf[64 * 2];
  float peak = 0;
  for (int b = 0; b < 48000 / 64; ++b) {
    engine.render(buf, 64);
    for (float v : buf) {
      TEST_ASSERT_FALSE(std::isnan(v));
      peak = std::fmax(peak, std::fabs(v));
    }
  }
  TEST_ASSERT_TRUE(peak > 0.05f && peak < 3.0f);
}

// a hand of fingers, each at its place, played for `ms` in 20 ms loops from `t`
static uint32_t hand(Inst& in, uint32_t t, uint32_t ms, int n, const int (*xy)[2], int dx = 0, int dy = 0) {
  for (uint32_t e = 0; e <= ms; e += 20) {
    Finger f[5];
    for (int i = 0; i < n; ++i)
      f[i] = {static_cast<uint8_t>(i), static_cast<int16_t>(xy[i][0] + dx * static_cast<int>(e) / static_cast<int>(ms ? ms : 1)),
              static_cast<int16_t>(xy[i][1] + dy * static_cast<int>(e) / static_cast<int>(ms ? ms : 1)), 30};
    in.update(f, n, t + e);
  }
  in.update(nullptr, 0, t + ms + 20);
  return t + ms + 40;
}

void test_a_double_tap_launches_a_glider() {
  static Inst in;
  in.begin(1, 0);
  const int at[1][2] = {{100, 100}};
  uint32_t t = hand(in, 1000, 60, 1, at);
  hand(in, t + 100, 60, 1, at);
  TEST_ASSERT_EQUAL_INT(5, alive(in));
  const int before = alive(in);
  for (int g = 0; g < 8; ++g) in.update(nullptr, 0, 2000 + 900 * g);
  TEST_ASSERT_EQUAL_INT(before, alive(in));  // a glider keeps its five cells as it walks
}

void test_a_hold_keeps_cells_alive_and_swells_its_note() {
  static Inst in;
  in.begin(1, 0);
  const int at[1][2] = {{240, 240}};
  // held for four generations: its plus survives them
  for (uint32_t e = 0; e <= 4000; e += 20) {
    Finger f{0, 240, 240, static_cast<uint16_t>(e < 1000 ? 30 : 75)};  // pressed harder after a second
    in.update(&f, 1, 1000 + e);
  }
  (void)at;
  TEST_ASSERT_TRUE(alive(in) >= 5);
  float most = 0;
  for (int v = 0; v < VOICES; ++v) most = std::fmax(most, in.voices()[v].cutoff);
  TEST_ASSERT_TRUE(most > 0.8f);  // pressed: open
}

void test_a_pinch_sets_the_rate_and_a_turn_the_key() {
  static Inst in;
  in.begin(1, 10);
  const int two[2][2] = {{200, 240}, {280, 240}};
  // apart to twice the span: half as fast
  for (uint32_t e = 0; e <= 400; e += 20) {
    const int w = 40 + static_cast<int>(e) / 10;
    Finger f[2] = {{0, static_cast<int16_t>(240 - w), 240, 30}, {1, static_cast<int16_t>(240 + w), 240, 30}};
    in.update(f, 2, 1000 + e);
  }
  in.update(nullptr, 0, 1500);
  TEST_ASSERT_UINT32_WITHIN(60, 1800, in.generationMs);
  // a turn of 30 degrees: a fifth up
  const float r = 80;
  for (int a = 0; a <= 30; a += 2) {
    const float rad = a / 57.2957795f;
    Finger f[2] = {{0, static_cast<int16_t>(240 - r * std::cos(rad)), static_cast<int16_t>(240 - r * std::sin(rad)), 30},
                   {1, static_cast<int16_t>(240 + r * std::cos(rad)), static_cast<int16_t>(240 + r * std::sin(rad)), 30}};
    in.update(f, 2, 2000 + 20 * a);
  }
  in.update(nullptr, 0, 3000);
  TEST_ASSERT_EQUAL_INT(7, in.key);
  (void)two;
}

void test_three_fingers_swiped_exhale_the_field() {
  static Inst in;
  in.begin(3, 30);
  const int three[3][2] = {{150, 200}, {240, 180}, {330, 200}};
  uint32_t t = hand(in, 1000, 300, 3, three, 0, 150);
  TEST_ASSERT_TRUE(alive(in) > 0);
  for (int g = 0; g < 8; ++g) in.update(nullptr, 0, t + 900 * (g + 1));
  TEST_ASSERT_EQUAL_INT(0, alive(in));
}

void test_a_palm_held_freezes_the_field() {
  static Inst in;
  in.begin(3, 30);
  const int five[5][2] = {{100, 300}, {170, 220}, {240, 200}, {310, 220}, {380, 300}};
  hand(in, 1000, 2200, 5, five);
  TEST_ASSERT_TRUE(in.frozen);
  uint8_t snap[CELLS];
  std::memcpy(snap, in.life.state, sizeof(snap));
  for (int g = 0; g < 4; ++g) in.update(nullptr, 0, 4000 + 900 * g);
  TEST_ASSERT_EQUAL_MEMORY(snap, in.life.state, sizeof(snap));
}

void test_a_mood_sets_the_rule_and_its_sound() {
  static Inst in;
  in.begin(3, 25);
  in.setMood(3);  // rain: Seeds, B2/S
  TEST_ASSERT_EQUAL_UINT16(1u << 2, in.life.birth);
  TEST_ASSERT_EQUAL_UINT16(0, in.life.survive);
  in.update(nullptr, 0, 1000);
  in.update(nullptr, 0, 1900);  // a generation: in Seeds nothing survives one
  for (int v = 0; v < VOICES; ++v) TEST_ASSERT_TRUE(in.voices()[v].level <= MOODS[3].level + 1e-6f);
}

void test_a_scene_comes_back_as_it_was_kept() {
  static Inst in;
  in.begin(5, 25);
  in.setMood(2), in.setScale(2);
  in.key = 5, in.generationMs = 1500;
  const Scene kept = in.snapshot();
  in.begin(9, 10);
  TEST_ASSERT_TRUE(in.load(kept));
  TEST_ASSERT_EQUAL_INT(2, in.moodIndex);
  TEST_ASSERT_EQUAL_INT(2, in.scaleIndex);
  TEST_ASSERT_EQUAL_INT(5, in.key);
  TEST_ASSERT_EQUAL_UINT32(1500, in.generationMs);
  TEST_ASSERT_EQUAL_MEMORY(kept.cells, in.life.state, sizeof(kept.cells));
}

void test_a_scale_change_keeps_each_cell_in_the_scale() {
  static Inst in;
  in.begin(5, 30);
  in.setScale(2);  // dorian, seven degrees
  in.setScale(0);  // back to five
  for (int i = 0; i < CELLS; ++i) TEST_ASSERT_TRUE(in.life.state[i] <= 5);
}

using R = rings::Rings<480>;
static int ringStep(R& r, const Finger* f, int n, uint32_t now, rings::Pick& p) {
  Finger out[5];
  return r.update(f, n, now, out, p);
}

void test_a_corner_held_opens_its_ring_and_a_lift_picks() {
  static R r;
  rings::Pick p;
  Finger f{0, 20, 20, 30};
  TEST_ASSERT_EQUAL_INT(0, ringStep(r, &f, 1, 0, p));  // kept from the field
  ringStep(r, &f, 1, 500, p);
  TEST_ASSERT_TRUE(r.open() == rings::Corner::None);
  ringStep(r, &f, 1, 1000, p);
  TEST_ASSERT_TRUE(r.open() == rings::Corner::Mood);
  const rings::Item it = r.items()[3];
  Finger on{0, it.x, it.y, 30};
  ringStep(r, &on, 1, 1100, p);
  ringStep(r, nullptr, 0, 1200, p);
  TEST_ASSERT_TRUE(p.corner == rings::Corner::Mood);
  TEST_ASSERT_EQUAL_INT(3, p.index);
  TEST_ASSERT_TRUE(r.open() == rings::Corner::None);
}

void test_a_quick_corner_touch_reaches_the_field_as_a_tap() {
  static R r;
  static Inst in;
  in.begin(1, 0);
  rings::Pick p;
  Finger f{0, 460, 20, 30}, out[5];
  int n = r.update(&f, 1, 1000, out, p);
  in.update(out, n, 1000);
  n = r.update(nullptr, 0, 1100, out, p);  // lifted: the field gets the touch now
  TEST_ASSERT_EQUAL_INT(1, n);
  in.update(out, n, 1100);
  n = r.update(nullptr, 0, 1120, out, p);
  in.update(out, n, 1120);
  TEST_ASSERT_TRUE(alive(in) >= 5);
}

void test_resting_on_a_scene_slot_keeps_the_field_there() {
  static R r;
  rings::Pick p;
  Finger f{0, 470, 470, 30};
  ringStep(r, &f, 1, 0, p);
  ringStep(r, &f, 1, 1000, p);
  TEST_ASSERT_TRUE(r.open() == rings::Corner::Scenes);
  const rings::Item it = r.items()[5];
  Finger on{0, it.x, it.y, 30};
  for (uint32_t t = 1100; t < 2800; t += 50) ringStep(r, &on, 1, t, p);
  ringStep(r, nullptr, 0, 2900, p);
  TEST_ASSERT_TRUE(p.keep);
  TEST_ASSERT_EQUAL_INT(5, p.index);
}

int main() {
  UNITY_BEGIN();
  RUN_TEST(test_a_tap_plants_and_sounds_at_once);
  RUN_TEST(test_a_drag_paints_its_path_in_one_colour);
  RUN_TEST(test_the_heaviest_notes_get_the_twelve_voices);
  RUN_TEST(test_a_gone_note_frees_its_voice_after_fading);
  RUN_TEST(test_the_engine_plays_the_targets);
  RUN_TEST(test_a_double_tap_launches_a_glider);
  RUN_TEST(test_a_hold_keeps_cells_alive_and_swells_its_note);
  RUN_TEST(test_a_pinch_sets_the_rate_and_a_turn_the_key);
  RUN_TEST(test_three_fingers_swiped_exhale_the_field);
  RUN_TEST(test_a_palm_held_freezes_the_field);
  RUN_TEST(test_a_mood_sets_the_rule_and_its_sound);
  RUN_TEST(test_a_scene_comes_back_as_it_was_kept);
  RUN_TEST(test_a_scale_change_keeps_each_cell_in_the_scale);
  RUN_TEST(test_a_corner_held_opens_its_ring_and_a_lift_picks);
  RUN_TEST(test_a_quick_corner_touch_reaches_the_field_as_a_tap);
  RUN_TEST(test_resting_on_a_scene_slot_keeps_the_field_there);
  return UNITY_END();
}
