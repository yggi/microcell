#include <unity.h>

#include <cmath>
#include <cstring>
#include <string>

#include <microcell/rhythm/tap_rhythm.h>

using namespace mc::rhythm;
using Rhythm = TapRhythm<4>;

namespace {

uint32_t seed = 1;
// a hand's error: roughly normal, `ms` wide
float jitter(float ms) {
  float s = 0;
  for (int i = 0; i < 4; ++i) {
    seed = seed * 1664525u + 1013904223u;
    s += static_cast<float>(seed >> 8) / 16777216.0f - 0.5f;
  }
  return s * ms * 1.7f;
}

// `lanes` (one pattern per channel, 'x' a hit) played `loops` times from `start`, a step `stepMs`, odd steps
// `swing` late, each hit `spread` ms loose; returns the time of the last tap
uint32_t play(Rhythm& r, const char* const* lanes, int channels, float stepMs, int loops, float spread = 8, float swing = 0,
              uint32_t start = 1000) {
  const int L = static_cast<int>(std::strlen(lanes[0]));
  uint32_t last = 0;
  for (int k = 0; k < L * loops; ++k)
    for (int c = 0; c < channels; ++c)
      if (lanes[c][k % L] == 'x') {
        last = start + static_cast<uint32_t>(std::lround(stepMs * k + ((k & 1) ? swing : 0) + jitter(spread)));
        r.tap(last, static_cast<uint8_t>(c));
      }
  return last;
}

}  // namespace

void setUp() { seed = 1; }
void tearDown() {}

// euclid(k, n, shift) as cells writes it (its events read from cells @ 2ff0bc5)
void test_euclid_is_as_cells_spreads_it() {
  const auto steps = [](uint32_t m) {
    char s[33] = {};
    for (int i = 0; i < 32; ++i) s[i] = (m >> i & 1u) ? 'x' : '.';
    return std::string(s);
  };
  TEST_ASSERT_EQUAL_STRING("x..x..x.........................", steps(euclid(3, 8, 0)).c_str());
  TEST_ASSERT_EQUAL_STRING("x..x..x..x..x...................", steps(euclid(5, 16, 0)).c_str());
  TEST_ASSERT_EQUAL_STRING("x..x.x.x..x.x.x.................", steps(euclid(7, 16, 0)).c_str());
  TEST_ASSERT_EQUAL_STRING("x..x.x..x.x.....................", steps(euclid(5, 12, 0)).c_str());
  TEST_ASSERT_EQUAL_STRING("..x..x..x..x..x.................", steps(euclid(5, 16, 2)).c_str());
}

// Seven steady taps are a beat: locked, its tempo (four are not yet evidence enough)
void test_a_steady_beat_locks_by_its_seventh_tap() {
  static Rhythm r;
  const char* lanes[] = {"x"};
  play(r, lanes, 1, 500, 4);
  TEST_ASSERT_FALSE(r.locked());
  play(r, lanes, 1, 500, 3, 8, 0, 3000);
  TEST_ASSERT_TRUE(r.locked());
  TEST_ASSERT_FLOAT_WITHIN(2.0f, 120.0f, r.model().bpm());
}

// Taps at random are no rhythm: never locked
void test_random_taps_never_lock() {
  static Rhythm r;
  uint32_t t = 1000;
  for (int i = 0; i < 40; ++i) {
    seed = seed * 1664525u + 1013904223u;
    t += 120 + (seed >> 8) % 700;
    r.tap(t, static_cast<uint8_t>((seed >> 4) % 3));
    TEST_ASSERT_FALSE(r.locked());
  }
}

// The tresillo: a loop of eight sixteenths at 100 bpm, its hits on 0, 3 and 6, written as cells' euclid(3, 8)
void test_the_tresillo_is_learnt_as_a_euclid() {
  static Rhythm r;
  const char* lanes[] = {"x..x..x."};
  play(r, lanes, 1, 150, 4);
  const auto& m = r.model();
  TEST_ASSERT_TRUE(r.locked());
  TEST_ASSERT_EQUAL_INT(8, m.loop);
  TEST_ASSERT_FLOAT_WITHIN(1.0f, 100.0f, m.bpm());
  for (int j = 0; j < 8; ++j) TEST_ASSERT_TRUE((m.hit[0][j] > 0.5f) == (j == 0 || j == 3 || j == 6));
  char text[256];
  r.describe(text, sizeof text);
  TEST_ASSERT_NOT_NULL(std::strstr(text, "&tempo step=100bpm"));
  TEST_ASSERT_NOT_NULL(std::strstr(text, "&c0 step=16n euclid(3, 8)"));
}

// Kick, snare and hats: one grid for all, each channel its own steps
void test_a_rock_beat_is_three_channels_on_one_loop() {
  static Rhythm r;
  const char* lanes[] = {"x.......x.x.....", "....x.......x...", "x.x.x.x.x.x.x.x."};
  play(r, lanes, 3, 136, 8, 10);
  const auto& m = r.model();
  TEST_ASSERT_TRUE(r.locked());
  TEST_ASSERT_FLOAT_WITHIN(1.5f, 110.0f, m.bpm());
  // on a grid of eighths, the bar as played: kick on 1 and the "and" of 3, snare on 2 and 4, hats on every step
  TEST_ASSERT_FLOAT_WITHIN(2.0f, 272.0f, m.step);
  TEST_ASSERT_EQUAL_INT(8, m.loop);
  for (int j = 0; j < 8; ++j) {
    TEST_ASSERT_TRUE((m.hit[0][j] > 0.5f) == (j == 0 || j == 4 || j == 5));
    TEST_ASSERT_TRUE((m.hit[1][j] > 0.5f) == (j == 2 || j == 6));
    TEST_ASSERT_TRUE(m.hit[2][j] > 0.7f);
  }
}

// Stopped, the player is missed at the first step the model was sure of, a moment after it; the loop goes on in time
void test_a_stopped_player_is_missed_and_the_loop_goes_on() {
  static Rhythm r;
  const char* lanes[] = {"x.....x........."};  // a lub-dub
  const uint32_t last = play(r, lanes, 1, 125, 4, 6);
  TEST_ASSERT_TRUE(r.locked());
  const uint32_t next = 1000 + 125 * 64;  // the next lub, as written
  TEST_ASSERT_EQUAL_INT32(INT32_MIN, r.missed(next - 10));
  const int32_t n = r.missed(next + 60);
  TEST_ASSERT_TRUE(n != INT32_MIN);
  TEST_ASSERT_INT32_WITHIN(15, static_cast<int32_t>(next), static_cast<int32_t>(r.timeOf(n)));
  TEST_ASSERT_TRUE(r.timeOf(n) > last);
  // the dub 750 ms later, the next lub 2 s later, nothing between (whatever the grid's step)
  const auto at = [&](uint32_t t) { return r.wanted(r.stepAt(t - 20)); };
  TEST_ASSERT_TRUE(at(next + 750) > 0.7f && at(next + 2000) > 0.7f);
  TEST_ASSERT_TRUE(at(next + 375) < 0.3f && at(next + 1250) < 0.3f);
  TEST_ASSERT_INT32_WITHIN(15, static_cast<int32_t>(next + 2000), static_cast<int32_t>(r.timeOf(r.stepAt(next + 1980))));
}

// Swung sixteenths: the swing found, the hits on the grid, the swing written as cells' swing=16n:r
void test_swing_is_found_and_written() {
  static Rhythm r;
  const char* lanes[] = {"x...x...", "xxxxxxxx"};
  play(r, lanes, 2, 125, 6, 6, 30);
  const auto& m = r.model();
  TEST_ASSERT_TRUE(r.locked());
  TEST_ASSERT_FLOAT_WITHIN(8.0f, 30.0f, m.swing);
  char text[256];
  r.describe(text, sizeof text);
  TEST_ASSERT_NOT_NULL(std::strstr(text, "swing=16n:.6"));
}

// A stray tap between the steps is described as a stray, and the pattern stays as played
void test_a_stray_tap_leaves_the_pattern_be() {
  static Rhythm r;
  const char* lanes[] = {"x..x..x."};
  play(r, lanes, 1, 150, 3);
  r.tap(1000 + 150 * 22 + 75, 0);  // half a step off, between two empty steps
  play(r, lanes, 1, 150, 2, 8, 0, 1000 + 150 * 24);
  const auto& m = r.model();
  TEST_ASSERT_EQUAL_INT(8, m.loop);
  TEST_ASSERT_TRUE(m.strays >= 1);
  for (int j = 0; j < 8; ++j) TEST_ASSERT_TRUE((m.hit[0][j] > 0.5f) == (j == 0 || j == 3 || j == 6));
}

// A tempo that drifts: the model's step is where the tempo has got to
void test_a_drifting_tempo_is_followed() {
  static Rhythm r;
  uint32_t t = 1000;
  float step = 600;
  for (int k = 0; k < 28; ++k) {
    r.tap(t + static_cast<uint32_t>(jitter(8)), 0);
    t += static_cast<uint32_t>(step), step *= 0.995f;  // 100 bpm and faster
  }
  TEST_ASSERT_TRUE(r.locked());
  const float now = 600.0f * std::pow(0.995f, 27.0f);
  TEST_ASSERT_FLOAT_WITHIN(0.02f * now, now, r.model().step * static_cast<float>(r.model().beat == 2 ? 2 : 1));
}

// Five eighths: an odd loop is allowed where the taps say so
void test_an_odd_loop_is_learnt() {
  static Rhythm r;
  const char* lanes[] = {"x..x.", "xxxxx"};
  play(r, lanes, 2, 150, 8);
  const auto& m = r.model();
  TEST_ASSERT_EQUAL_INT(5, m.loop);
  TEST_ASSERT_TRUE(m.hit[0][0] > 0.7f && m.hit[0][3] > 0.7f && m.hit[0][1] < 0.3f);
}

// Two hands, one stops: that channel's missed() names its next wanted step while the other plays on
void test_one_channel_stopping_is_missed_alone() {
  static Rhythm r;
  const char* lanes[] = {"x...x...", "..x...x."};  // kick on the beat, snare off it
  play(r, lanes, 2, 125, 6, 6);
  TEST_ASSERT_TRUE(r.locked());
  // the kick plays on for one more bar, the snare stops
  const uint32_t t0 = 1000 + 125 * 48;
  r.tap(t0, 0);
  r.tap(t0 + 500, 0);
  TEST_ASSERT_EQUAL_INT32(INT32_MIN, r.missed(t0 + 520, 0));
  const int32_t n = r.missed(t0 + 520, 1);
  TEST_ASSERT_TRUE(n != INT32_MIN);
  TEST_ASSERT_INT32_WITHIN(15, static_cast<int32_t>(t0 + 250), static_cast<int32_t>(r.timeOf(n)));
  TEST_ASSERT_TRUE(r.chance(1, n) > 0.7f);
}

// A tap taken back leaves the model as it was without it
void test_an_untapped_tap_is_forgotten() {
  static Rhythm r;
  const char* lanes[] = {"x...x...x...x..."};
  const uint32_t last = play(r, lanes, 1, 125, 3, 4);
  TEST_ASSERT_TRUE(r.locked());
  const float bits = r.model().bits;
  const int taps = r.model().taps;
  r.tap(last + 190, 1);
  TEST_ASSERT_EQUAL_INT(taps + 1, r.model().taps);
  r.untap(last + 190, 1);
  TEST_ASSERT_EQUAL_INT(taps, r.model().taps);
  TEST_ASSERT_FLOAT_WITHIN(0.01f, bits, r.model().bits);
  r.reset();
  r.tap(5000, 0);
  r.untap(5000, 0);
  TEST_ASSERT_FALSE(r.locked());
  TEST_ASSERT_EQUAL_INT(0, r.model().taps);
}

int main() {
  UNITY_BEGIN();
  RUN_TEST(test_euclid_is_as_cells_spreads_it);
  RUN_TEST(test_a_steady_beat_locks_by_its_seventh_tap);
  RUN_TEST(test_random_taps_never_lock);
  RUN_TEST(test_the_tresillo_is_learnt_as_a_euclid);
  RUN_TEST(test_a_rock_beat_is_three_channels_on_one_loop);
  RUN_TEST(test_a_stopped_player_is_missed_and_the_loop_goes_on);
  RUN_TEST(test_swing_is_found_and_written);
  RUN_TEST(test_a_stray_tap_leaves_the_pattern_be);
  RUN_TEST(test_a_drifting_tempo_is_followed);
  RUN_TEST(test_an_odd_loop_is_learnt);
  RUN_TEST(test_one_channel_stopping_is_missed_alone);
  RUN_TEST(test_an_untapped_tap_is_forgotten);
  return UNITY_END();
}
