// vox-cell's instrument on the computer: a tap plants and sounds, a drag paints, the heaviest notes
// get the twelve voices, a note that goes leaves its voice free once faded.
#include <unity.h>

#include <cstring>

#include "../../src/engine.h"
#include "../../src/instrument.h"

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

int main() {
  UNITY_BEGIN();
  RUN_TEST(test_a_tap_plants_and_sounds_at_once);
  RUN_TEST(test_a_drag_paints_its_path_in_one_colour);
  RUN_TEST(test_the_heaviest_notes_get_the_twelve_voices);
  RUN_TEST(test_a_gone_note_frees_its_voice_after_fading);
  RUN_TEST(test_the_engine_plays_the_targets);
  return UNITY_END();
}
