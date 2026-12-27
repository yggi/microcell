#include <unity.h>

#include <cmath>
#include <cstdlib>
#include <set>
#include <vector>

// The tables' memory as a board places it (MC_CELLS_HOT_MALLOC): "fast" while `fastNow`, each block remembered as such
static bool fastNow = false;
static std::set<const void*> fastBlocks;
void* testHotMalloc(std::size_t bytes) {
  void* p = std::malloc(bytes);
  if (fastNow) fastBlocks.insert(p);
  return p;
}
void testHotFree(void* p) {
  fastBlocks.erase(p);
  std::free(p);
}
#define MC_CELLS_HOT_MALLOC testHotMalloc
#define MC_CELLS_HOT_FREE testHotFree
#define MC_CELLS_FAST 1  // as voxcell builds it: choke acts only there
#include <microcell/cells/voice.h>

#include "vox.h"

void setUp() {}
void tearDown() {}

using Voice = mc::cells::Voice<3, 4, 2, 64>;

static float rms(Voice& v, double seconds) {
  float buf[64], sum = 0;
  long n = 0;
  for (long f = 0; f < static_cast<long>(seconds * 24000); f += 64, n += 64) {
    v.render(buf, 64);
    for (float x : buf) sum += x * x;
  }
  return std::sqrt(sum / static_cast<float>(n));
}

// The rms of the signal's steps: what a lowpass opening raises
static float edge(Voice& v, double seconds) {
  float buf[64], last = 0, sum = 0;
  long n = 0;
  for (long f = 0; f < static_cast<long>(seconds * 24000); f += 64, n += 64) {
    v.render(buf, 64);
    for (float x : buf) sum += (x - last) * (x - last), last = x;
  }
  return std::sqrt(sum / static_cast<float>(n));
}

void test_a_voice_reads_its_bytecode_and_refuses_garbage() {
  static Voice v;
  TEST_ASSERT_TRUE(v.begin(vox::BYTECODE, sizeof(vox::BYTECODE), vox::LAYERS, 3, 24000));
  static Voice bad;
  const uint8_t junk[] = {1, 2, 3, 4};
  const char* why = nullptr;
  TEST_ASSERT_FALSE(bad.begin(junk, sizeof(junk), vox::LAYERS, 3, 24000, &why));
  TEST_ASSERT_NOT_NULL(why);
  float buf[64];
  bad.render(buf, 64);  // silent, not broken
  TEST_ASSERT_EQUAL_FLOAT(0, buf[0]);
}

void test_notes_sound_and_fall_silent_when_let_go() {
  static Voice v;
  v.begin(vox::BYTECODE, sizeof(vox::BYTECODE), vox::LAYERS, 3, 24000);
  TEST_ASSERT_TRUE(rms(v, 0.1) == 0);
  v.press(0, 60, 0.5f), v.press(1, 67, 0.5f);
  TEST_ASSERT_EQUAL_INT(2, v.holding());
  TEST_ASSERT_TRUE(rms(v, 1.0) > 0.01f);
  v.release(0), v.release(1);
  TEST_ASSERT_EQUAL_INT(0, v.holding());
  rms(v, 6.0);  // vox's releases: 2 to 2.5 s
  TEST_ASSERT_TRUE(rms(v, 0.2) < 1e-4f);
}

// A note pressed staged: a layer a block, whole after as many blocks as it has layers, about as loud as one pressed at once
void test_a_staged_note_is_pressed_a_layer_a_block() {
  static Voice a, b;
  a.begin(vox::BYTECODE, sizeof(vox::BYTECODE), vox::LAYERS, 3, 24000);
  b.begin(vox::BYTECODE, sizeof(vox::BYTECODE), vox::LAYERS, 3, 24000);
  a.press(0, 60, 0.5f);
  b.press(0, 60, 0.5f, true);
  TEST_ASSERT_FALSE(a.pressing());
  TEST_ASSERT_TRUE(b.pressing());
  float buf[64];
  for (int k = 1; k < a.layerCount(); ++k) b.render(buf, 64), a.render(buf, 64);
  TEST_ASSERT_FALSE(b.pressing());
  TEST_ASSERT_EQUAL_UINT32(1, b.presses);
  const float ra = rms(a, 1.0), rb = rms(b, 1.0);
  TEST_ASSERT_TRUE(rb > 0.01f);
  TEST_ASSERT_FLOAT_WITHIN(0.3f * ra, ra, rb);  // (its layers a block or two apart: their phases, and so the sum, differ a little)
  // let go before it is whole: what it pressed let go, the rest never pressed
  b.press(1, 67, 0.5f, true);
  b.release(1);
  TEST_ASSERT_FALSE(b.pressing());
  TEST_ASSERT_EQUAL_INT(1, b.holding());
}

void test_a_layers_share_and_a_knob_change_the_sound() {
  static Voice a, b;
  for (Voice* v : {&a, &b}) {
    v->begin(vox::BYTECODE, sizeof(vox::BYTECODE), vox::LAYERS, 3, 24000);
    v->knob(0, 0, "bloom");
    v->turn(0, 0.4f);
    v->press(0, 57, 0.6f);
  }
  const float same = rms(a, 0.5), also = rms(b, 0.5);
  TEST_ASSERT_FLOAT_WITHIN(1e-6f, same, also);  // the same, sample for sample
  b.mix(0, 0);  // the body out (sub waits on weight): in lockstep, since the attack still rises
  float lessA = 0, lessB = 0;
  for (int k = 0; k < 20; ++k) lessA += rms(a, 0.025), lessB += rms(b, 0.025);
  TEST_ASSERT_TRUE(lessB < lessA);
  b.mix(0, 1);
  b.turn(0, 1.0f);  // bloom open: the body brighter, louder through its filter
  rms(a, 0.2), rms(b, 0.2);
  const float ea = edge(a, 0.5), eb = edge(b, 0.5);
  TEST_ASSERT_TRUE(eb > 1.2f * ea);  // 0.0059 -> 0.0076 here
}

void test_tails_past_the_held_notes_are_choked() {
  static Voice v;
  v.begin(vox::BYTECODE, sizeof(vox::BYTECODE), vox::LAYERS, 3, 24000);
  for (int k = 0; k < 4; ++k) v.press(k % 4, 48 + 5 * k, 0.5f), rms(v, 0.1);
  for (int k = 0; k < 4; ++k) v.release(k);
  v.choke(0);  // no tails at all
  rms(v, 0.1);
  TEST_ASSERT_TRUE(rms(v, 0.1) < 1e-4f);
  TEST_ASSERT_EQUAL_UINT32(4, v.presses);
}

static bool inFast(const void* p) { return fastBlocks.count(p) > 0; }
static bool never(const void*) { return false; }

void test_warm_moves_the_tables_its_range_reads_and_only_those() {
  using namespace mc::cells::render;
  static Voice v;
  TEST_ASSERT_TRUE(v.begin(vox::BYTECODE, sizeof(vox::BYTECODE), vox::LAYERS, 3, 24000));
  auto& saw = const_cast<Wave&>(builtinWave(Builtin::Sawtooth)).tables;
  TEST_ASSERT_TRUE(saw.size() >= 8);
  std::vector<const void*> builtAt;
  std::vector<std::vector<TableSample>> before;
  for (const auto& t : saw) builtAt.push_back(t.data()), before.emplace_back(t.begin(), t.end());
  fastNow = true;  // (built slow; from here what is allocated is fast)
  TEST_ASSERT_EQUAL_UINT32(0, v.warm(38, 74, never));  // nowhere faster: nothing moved
  for (size_t l = 0; l < saw.size(); ++l) TEST_ASSERT_EQUAL_PTR(builtAt[l], saw[l].data());
  TEST_ASSERT_TRUE(v.warm(38, 74, inFast) > 0);
  // the body's saw from D2 to D5 at 24 kHz reads levels 4 (D5: 20 harmonics) to 7 (D2: 163): those moved, intact
  for (size_t l = 0; l < saw.size(); ++l) {
    const bool moved = saw[l].data() != builtAt[l];
    TEST_ASSERT_EQUAL_MESSAGE(l >= 4 && l <= 7, moved, "level moved");
    TEST_ASSERT_TRUE(std::vector<TableSample>(saw[l].begin(), saw[l].end()) == before[l]);
  }
  TEST_ASSERT_EQUAL_UINT32(0, v.warm(38, 74, inFast));  // already there
}

// What a board isn't made to work out (a second or more of it): the reverb's energy as numbers, and its waves and noises
// in float, each what the long way gives
void test_a_boards_short_ways_give_what_the_long_ones_do() {
  using namespace mc::cells::render;
  static constexpr double LEFT[8] = {29.7, 37.1, 41.1, 43.7, 53.3, 59.3, 61.7, 71.9}, RIGHT[8] = {31.3, 35.9, 39.7, 47.1, 51.7, 57.1, 67.3, 73.3};
  const double tau = std::log(3.8) / std::log(200.0);  // (render.h Reverb's)
  for (const double* lines : {LEFT, RIGHT})
    for (const double rate : {24000.0, 44100.0, 48000.0}) {
      const double given = Network::given(lines[0], rate);
      TEST_ASSERT_TRUE(given > 0);
      Network net(lines, tau, rate, 1);
      TEST_ASSERT_TRUE(std::fabs(net.ring(tau, rate) / given - 1) < 1e-4);
    }
  // a sawtooth's fullest level, summed in double here
  const Wave& saw = builtinWave(Builtin::Sawtooth);
  const auto terms = builtinTerms(Builtin::Sawtooth);
  std::vector<double> want(TABLE, 0.0);
  double peak = 0;
  for (int i = 0; i < TABLE; i++) {
    for (int k = 1; k <= MOST_HARMONICS; k++) want[i] += terms[k] * sines()[(static_cast<long>(k) * i) % TABLE];
    peak = std::fmax(peak, std::fabs(want[i]));
  }
  const auto& full = saw.tables.back();
  TEST_ASSERT_EQUAL_INT(TABLE + 1, static_cast<int>(full.size()));
  for (int i = 0; i < TABLE; i++) TEST_ASSERT_TRUE(std::fabs(fromTable(full[i + 1]) - want[i] / peak) < 1e-4);
  // a white noise's numbers
  Seeded random(1);
  const std::vector<float> white = *noise(0, 24000);
  for (int i = 0; i < 1000; i++) TEST_ASSERT_TRUE(std::fabs(white[i] - (random.next() * 2 - 1)) < 1e-6);
}

int main() {
  UNITY_BEGIN();
  RUN_TEST(test_a_voice_reads_its_bytecode_and_refuses_garbage);
  RUN_TEST(test_warm_moves_the_tables_its_range_reads_and_only_those);
  RUN_TEST(test_notes_sound_and_fall_silent_when_let_go);
  RUN_TEST(test_a_staged_note_is_pressed_a_layer_a_block);
  RUN_TEST(test_a_layers_share_and_a_knob_change_the_sound);
  RUN_TEST(test_a_boards_short_ways_give_what_the_long_ones_do);
  RUN_TEST(test_tails_past_the_held_notes_are_choked);
  return UNITY_END();
}
