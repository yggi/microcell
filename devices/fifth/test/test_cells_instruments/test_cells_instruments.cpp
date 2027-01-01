// fifth's built-in cells instruments (src/cells/instruments.h), held to what they were chosen by (README.md): each builds
// and sounds as the board builds it, has knobs that all fit the Sound page, plays at a level like the others', and a kit
// answers every drum lane.
#define MC_CELLS_REAL float
#define MC_CELLS_FAST 1
#include <unity.h>

#include <cmath>
#include <cstdio>
#include <cstring>

#include <microcell/cells/engine.h>
#include <microcell/cells/instrument.h>
#include <microcell/cells/loudness.h>
#include <microcell/gear/gm.h>

#include "../../src/cells/instruments.h"
#include "../../src/cells/parts.h"

using namespace fifth::cells;
using mc::cells::Instrument;

void setUp() {}
void tearDown() {}

static constexpr int RATE = 48000, SOUND_KNOBS = 4;

static bool isKit(const char* id) { return std::strncmp(id, "kit_", 4) == 0; }

// The peak of `note` held half a second, and what is left ringing five seconds after
struct Heard {
  float peak = 0, after = 0;
};
static Heard hear(Instrument& in, int note) {
  Heard h;
  Instrument::Key key;
  float out[64];
  if (!in.press(note, 0.8f, &key)) return h;
  for (int at = 0; at < 6 * RATE; at += 64) {
    if (at / 64 == RATE / 2 / 64) in.release(key);
    in.render(out, 64);
    for (float x : out) {
      TEST_ASSERT_TRUE(std::isfinite(x));
      h.peak = std::fmax(h.peak, std::fabs(x));
      if (at > 11 * RATE / 2) h.after = std::fmax(h.after, std::fabs(x));
    }
  }
  return h;
}

void test_each_sounds_has_knobs_and_ends() {
  TEST_ASSERT_TRUE(instruments::COUNT <= SLOT_FIRST);
  for (const auto& s : instruments::SEEDS) {
    Instrument in;
    TEST_ASSERT_TRUE_MESSAGE(in.begin(s.bytecode, s.size, RATE), (std::string(s.id) + ": " + in.why()).c_str());
    TEST_ASSERT_TRUE_MESSAGE(in.knobs() >= 1 && in.knobs() <= SOUND_KNOBS, s.id);
    TEST_ASSERT_TRUE_MESSAGE(std::strlen(s.id) < 16, s.id);  // (the face's room for a program's name)
    TEST_ASSERT_EQUAL_MESSAGE(isKit(s.id), in.kit(), s.id);
    if (in.kit()) continue;
    const Heard h = hear(in, std::strstr(s.id, "bass") || !std::strcmp(s.id, "reese") ? 36 : 60);
    TEST_ASSERT_TRUE_MESSAGE(h.peak > 0.015f && h.peak < 0.25f, (std::string(s.id) + " peaks at " + std::to_string(h.peak)).c_str());
    TEST_ASSERT_TRUE_MESSAGE(h.after < h.peak / 100, (std::string(s.id) + " rings on").c_str());
  }
}

// Each is heard and set at the chip's level as it is built (sound.h): the gain that takes stays within 24 dB, so no probe
// missed one; set by it, they all play alike; and the probe is the same each time, so a rebuilt one keeps its level.
void test_each_is_set_at_one_level() {
  float least = 100, most = 0;
  for (const auto& s : instruments::SEEDS) {
    const float heard = mc::cells::Loudness::of(s.bytecode, s.size, RATE) * mc::cells::Engine::LEVEL;
    const float g = mc::cells::Loudness::trim(heard, TARGET);
    TEST_ASSERT_TRUE_MESSAGE(g > 0.0625f && g < 16, (std::string(s.id) + " heard at " + std::to_string(heard)).c_str());
    TEST_ASSERT_FLOAT_WITHIN_MESSAGE(TARGET * 0.01f, TARGET, heard * g, s.id);
    TEST_ASSERT_EQUAL_FLOAT_MESSAGE(heard / mc::cells::Engine::LEVEL, mc::cells::Loudness::of(s.bytecode, s.size, RATE), s.id);
    least = std::fmin(least, g), most = std::fmax(most, g);
  }
  std::printf("gains from %.2f to %.2f\n", least, most);
  TEST_ASSERT_EQUAL_FLOAT(1, mc::cells::Loudness::trim(0, TARGET));  // (nothing heard: as written)
  TEST_ASSERT_EQUAL_FLOAT(16, mc::cells::Loudness::trim(0.001f, TARGET));
}

void test_a_kit_answers_every_drum_lane() {
  int kits = 0;
  for (const auto& s : instruments::SEEDS) {
    if (!isKit(s.id)) continue;
    ++kits;
    Instrument in;
    TEST_ASSERT_TRUE_MESSAGE(in.begin(s.bytecode, s.size, RATE), in.why().c_str());
    for (int lane = 0; lane < 16; ++lane) {
      const Heard h = hear(in, mc::gm::DRUM_PAD_NOTES[lane]);
      TEST_ASSERT_TRUE_MESSAGE(h.peak > 0.01f && h.peak < 0.35f, (std::string(s.id) + ", " + mc::gm::DRUM_PAD_NAMES[lane] + " peaks at " + std::to_string(h.peak)).c_str());
    }
  }
  TEST_ASSERT_EQUAL(4, kits);
}

// A kit's sixteen voices cost only while they sound: a dry one (no echo, no room) sleeps as soon as its hit has ended
void test_a_dry_hit_sleeps_when_it_ends() {
  for (const auto& s : instruments::SEEDS) {
    if (!isKit(s.id)) continue;
    Instrument in;
    TEST_ASSERT_TRUE_MESSAGE(in.begin(s.bytecode, s.size, RATE), in.why().c_str());
    Instrument::Key key;
    TEST_ASSERT_TRUE(in.press(42, 0.8f, &key));
    float out[64];
    in.render(out, 64);
    TEST_ASSERT_EQUAL_MESSAGE(1, in.awake(), s.id);
    for (int at = 0; at < RATE / 5; at += 64) in.render(out, 64);
    TEST_ASSERT_EQUAL_MESSAGE(0, in.awake(), s.id);
  }
}

int main(int, char**) {
  UNITY_BEGIN();
  RUN_TEST(test_each_sounds_has_knobs_and_ends);
  RUN_TEST(test_each_is_set_at_one_level);
  RUN_TEST(test_a_kit_answers_every_drum_lane);
  RUN_TEST(test_a_dry_hit_sleeps_when_it_ends);
  return UNITY_END();
}
