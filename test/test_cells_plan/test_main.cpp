// The planner, profile 1 (yggi/microcell#63). Every example of profile 1 or less in yggi/cells' native vectors is laid
// and its 40 s of events compared with cells' own by tools/cells_vectors/run.sh; these are cores written out by
// cells' `encode` at v0.38.0 (again at v0.40.0, and the later ones there), their notes as cells lays them (eventsOf, run there).
#include <unity.h>
#include <algorithm>
#include <cmath>
#include <vector>
#include <microcell/cells/plan.h>

using namespace mc::cells;

namespace {

// &a step=4 0 2 _ ~
// &b s=sine loop=440
// &c map=sample [&a * &b * .5]
const std::vector<uint8_t> STEPS = {
    0x43, 0x45, 0x4c, 0x42, 0x02, 0xff, 0xfe, 0xad, 0xf3, 0x05, 0x01, 0x00, 0x03, 0x01, 0x61, 0x01, 0x62, 0x01, 0x63, 0x01, 0x01,
    0x5f, 0x00, 0x00, 0x00, 0x00, 0x00, 0xbd, 0x55, 0xb1, 0xad, 0xaf, 0xa3, 0x00, 0x19, 0x01, 0xbe, 0x58, 0xe5, 0x5a, 0x24, 0xb8,
    0x03, 0x01, 0xbf, 0x56, 0xeb, 0x06, 0xbd, 0x8b, 0xbe, 0x8b, 0x28, 0x05, 0x07};

// &a meter("*-+-") step=&b
// &b step=2
// &parts step=pulse/2 &one &two
// &plan over=&parts step=pulse/4 0 1
// &l step=&two*2 0 1
// &v s=sine loop=220
// &c map=sample [&l * &v]
const std::vector<uint8_t> SECTIONS = {
    0x43, 0x45, 0x4c, 0x42, 0x02, 0xff, 0xfe, 0xad, 0xf3, 0x05, 0x01, 0x00, 0x09, 0x01, 0x61, 0x01, 0x62, 0x05, 0x70, 0x61, 0x72,
    0x74, 0x73, 0x03, 0x6f, 0x6e, 0x65, 0x03, 0x74, 0x77, 0x6f, 0x04, 0x70, 0x6c, 0x61, 0x6e, 0x01, 0x6c, 0x01, 0x76, 0x01, 0x63,
    0x00, 0x00, 0x01, 0x04, 0x2a, 0x2d, 0x2b, 0x2d, 0x00, 0x00, 0x00, 0xbd, 0x69, 0x08, 0x26, 0x00, 0x89, 0x55, 0x3e, 0x01, 0xbe,
    0x55, 0x2f, 0x01, 0xbf, 0x55, 0x5d, 0x0e, 0xaf, 0xc0, 0x41, 0x01, 0xc2, 0x5c, 0xbf, 0x55, 0x5d, 0x0e, 0xb1, 0xad, 0x2e, 0x01,
    0xc3, 0x55, 0x41, 0x0b, 0xaf, 0xad, 0x2e, 0x01, 0xc4, 0x58, 0xe5, 0x5a, 0x24, 0xdc, 0x01, 0x01, 0xc5, 0x56, 0xeb, 0x06, 0xc3,
    0x8b, 0x44, 0x07};

// &s 0 2 4 5 7 9 11
// &m 0 2
// &a over=&s step=6 &m &m^1 &m^$-2
// &v s=sine loop=440
// &c map=sample [&a * &v]
const std::vector<uint8_t> MOVED = {
    0x43, 0x45, 0x4c, 0x42, 0x02, 0xff, 0xfe, 0xad, 0xf3, 0x05, 0x02, 0x00, 0x05, 0x01, 0x73, 0x01, 0x6d, 0x01, 0x61, 0x01, 0x76,
    0x01, 0x63, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0xbd, 0xad, 0xaf, 0xb1, 0xb2, 0xb4, 0xb6, 0x38, 0x01, 0xbe, 0xad, 0x2f, 0x01,
    0xbf, 0x5c, 0xbd, 0x55, 0xb3, 0xbe, 0x3e, 0x11, 0xae, 0x3e, 0x02, 0x0d, 0x2f, 0x01, 0xc0, 0x58, 0xe5, 0x5a, 0x24, 0xb8, 0x03,
    0x01, 0xc1, 0x56, 0xeb, 0x06, 0xbf, 0x8b, 0x40, 0x07};

// &j map=ratios 1 9/8 5/4 3/2 2
// &a over=&j step=4 0 1 4 5
// &v s=sine loop=200
// &c map=sample [&a * &v] [&a * &v * .5]
const std::vector<uint8_t> RATIOS = {
    0x43, 0x45, 0x4c, 0x42, 0x02, 0xff, 0xfe, 0xad, 0xf3, 0x05, 0x01, 0x00, 0x04, 0x01, 0x6a, 0x01, 0x61, 0x01, 0x76, 0x01, 0x63,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0xbd, 0x56, 0xa1, 0xf8, 0x01, 0xae, 0x36, 0x0e, 0xb5, 0x32, 0x0e, 0xb1, 0x30, 0x0e, 0xaf,
    0x2f, 0x01, 0xbe, 0x5c, 0xbd, 0x55, 0xb1, 0xad, 0xae, 0xb1, 0x32, 0x01, 0xbf, 0x58, 0xe5, 0x5a, 0x24, 0xc8, 0x01, 0x01, 0xc0,
    0x56, 0xeb, 0x06, 0xbe, 0x8b, 0x3f, 0x87, 0x06, 0xbe, 0x8b, 0xbf, 0x8b, 0x28, 0x05, 0x07};

// &s ramp loop=1 0 1
// &a step=1 0
// &v s=saw loop=220 lpf=100..1100 * &s
// &c map=sample [&a * &v]
const std::vector<uint8_t> SWEPT = {
    0x43, 0x45, 0x4c, 0x42, 0x02, 0xff, 0xfe, 0xad, 0xf3, 0x05, 0x03, 0x00, 0x04, 0x01, 0x73, 0x01, 0x61, 0x01, 0x76, 0x01, 0x63,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0xbd, 0xee, 0x5a, 0xae, 0xad, 0x2e, 0x01, 0xbe, 0x55, 0xae, 0x2d, 0x01, 0xbf, 0x58, 0xf0,
    0x5a, 0xa4, 0xdc, 0x01, 0x66, 0x24, 0x64, 0x03, 0xa4, 0xcc, 0x08, 0x8b, 0x3d, 0x01, 0xc0, 0x56, 0xeb, 0x06, 0xbe, 0x8b, 0x3f,
    0x07};

// &s 0 2 4 5 7 9 11
// &m 0 1 2
// &a over=&s step=6 &m[>>] &m[::-1] inverse(&m[0:2])
// &v s=sine loop=440
// &c map=sample [&a * &v]
const std::vector<uint8_t> TURNED = {
    0x43, 0x45, 0x4c, 0x42, 0x02, 0xff, 0xfe, 0xad, 0xf3, 0x05, 0x02, 0x00, 0x05, 0x01, 0x73, 0x01, 0x6d, 0x01, 0x61, 0x01, 0x76,
    0x01, 0x63, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0xbd, 0xad, 0xaf, 0xb1, 0xb2, 0xb4, 0xb6, 0x38, 0x01, 0xbe, 0xad, 0xae, 0x2f,
    0x01, 0xbf, 0x5c, 0xbd, 0x55, 0xb3, 0x3e, 0x06, 0x05, 0x87, 0x3e, 0x06, 0x17, 0x17, 0x0d, 0x2e, 0x87, 0x21, 0x91, 0x02, 0x08,
    0x3e, 0x06, 0x2d, 0x17, 0x2f, 0x07, 0x09, 0x01, 0xc0, 0x58, 0xe5, 0x5a, 0x24, 0xb8, 0x03, 0x01, 0xc1, 0x56, 0xeb, 0x06, 0xbf,
    0x8b, 0x40, 0x07};

// &l seed=3 step=8 0? [4|7] 2?.9 5
// &v s=sine loop=440
// &c map=sample [&l * &v]
const std::vector<uint8_t> CHANCE = {
    0x43, 0x45, 0x4c, 0x42, 0x02, 0xff, 0xfe, 0xad, 0xf3, 0x05, 0x02, 0x00, 0x03, 0x01, 0x6c, 0x01, 0x76, 0x01, 0x63, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0xbd, 0x6a, 0xb0, 0x55, 0xb5, 0x2d, 0x93, 0x06, 0x31, 0x14, 0x34, 0x87, 0x2f, 0x13, 0xa8, 0x09, 0x32,
    0x01, 0xbe, 0x58, 0xe5, 0x5a, 0x24, 0xb8, 0x03, 0x01, 0xbf, 0x56, 0xeb, 0x06, 0xbd, 0x8b, 0x3e, 0x07};

bool lay(const std::vector<uint8_t>& bytes, bytecode::Bytecode& b, Parser& p, plan::Planner& pl) {
  return b.read(bytes.data(), bytes.size()) && p.parse(b) && pl.lay(p.cells);
}

std::vector<plan::Note> sorted(std::vector<plan::Note> n) {
  std::sort(n.begin(), n.end(), [](const plan::Note& a, const plan::Note& b) { return a.at < b.at; });
  return n;
}

bool near(double a, double b) { return std::fabs(a - b) < 1e-6; }

}  // namespace

void setUp() {}
void tearDown() {}

void test_a_line_on_a_voice_through_a_card() {
  bytecode::Bytecode b;
  Parser p;
  plan::Planner pl;
  TEST_ASSERT_TRUE_MESSAGE(lay(STEPS, b, p, pl), pl.error().c_str());
  const auto n = sorted(pl.between(0, 2));
  TEST_ASSERT_EQUAL(4, n.size());  // two a lap, a lap a second
  TEST_ASSERT_TRUE(near(n[0].at, 0) && near(n[0].dur, 0.25) && near(n[0].freq, 440) && near(n[0].gains[0], 0.5));
  TEST_ASSERT_TRUE(near(n[1].at, 0.25) && near(n[1].dur, 0.5) && near(n[1].freq, 493.883301));  // 2 _: held two steps
  TEST_ASSERT_TRUE(near(n[2].at, 1) && n[3].value == 2 && n[3].voice == "b");
}

void test_a_section_counts_from_its_start() {
  bytecode::Bytecode b;
  Parser p;
  plan::Planner pl;
  TEST_ASSERT_TRUE_MESSAGE(lay(SECTIONS, b, p, pl), pl.error().c_str());
  // &two plays the second bar of every two (2 s a bar), &l on it twice its rate, from its 0 each time
  const auto n = sorted(pl.between(0, 8));
  const double at[8] = {2, 2.5, 3, 3.5, 6, 6.5, 7, 7.5};
  TEST_ASSERT_EQUAL(8, n.size());
  for (int i = 0; i < 8; i++) TEST_ASSERT_TRUE(near(n[i].at, at[i]) && near(n[i].dur, 0.5) && near(n[i].freq, i % 2 ? 233.081881 : 220));
}

void test_windows_lay_what_the_whole_lays() {
  bytecode::Bytecode b;
  Parser p;
  plan::Planner pl;
  TEST_ASSERT_TRUE(lay(SECTIONS, b, p, pl));
  size_t whole = pl.between(0, 40).size(), windows = 0;
  const double w = 2048.0 / 48000;
  for (double t = 0; t < 40; t += w) windows += pl.between(t, std::min(40.0, t + w)).size();
  TEST_ASSERT_EQUAL(whole, windows);
}

void test_a_reference_moved_by_degrees_and_by_semitones() {
  bytecode::Bytecode b;
  Parser p;
  plan::Planner pl;
  TEST_ASSERT_TRUE_MESSAGE(lay(MOVED, b, p, pl), pl.error().c_str());
  // &m, then a degree up the scale (before it reads the table), then two semitones down (after it), as cells lays it
  const auto n = sorted(pl.between(0, 1));
  const double freq[6] = {440, 554.365262, 493.883301, 587.329536, 391.995436, 493.883301};
  TEST_ASSERT_EQUAL(6, n.size());
  for (int i = 0; i < 6; i++) TEST_ASSERT_TRUE(near(n[i].at, i / 6.0) && near(n[i].freq, freq[i]));
}

void test_a_reference_turned_picked_and_inverted() {
  bytecode::Bytecode b;
  Parser p;
  plan::Planner pl;
  TEST_ASSERT_TRUE_MESSAGE(lay(TURNED, b, p, pl), pl.error().c_str());
  // turned a unit on (its first wraps a lap of the scale up), backwards, then its first two mirrored round 0, as cells lays it
  const auto n = sorted(pl.between(0, 1.3));
  const double freq[8] = {493.883301, 554.365262, 880, 554.365262, 493.883301, 440, 440, 415.304698};
  TEST_ASSERT_EQUAL(8, n.size());
  for (int i = 0; i < 8; i++) TEST_ASSERT_TRUE(near(n[i].at, i / 6.0) && near(n[i].freq, freq[i]));
}

void test_steps_left_to_chance_drawn_as_cells_draws_them() {
  bytecode::Bytecode b;
  Parser p;
  plan::Planner pl;
  TEST_ASSERT_TRUE_MESSAGE(lay(CHANCE, b, p, pl), pl.error().c_str());
  // dropped and chosen on the line's seed, each lap its own throw (cells' events over its first two laps)
  const auto n = sorted(pl.between(0, 1.99));
  const double at[9] = {.125, .375, .5, .625, .875, 1.125, 1.375, 1.625, 1.875};
  const double freq[9] = {659.255114, 587.329536, 440, 554.365262, 587.329536, 659.255114, 587.329536, 659.255114, 587.329536};
  TEST_ASSERT_EQUAL(9, n.size());
  for (int i = 0; i < 9; i++) TEST_ASSERT_TRUE(near(n[i].at, at[i]) && near(n[i].freq, freq[i]));
}

void test_a_grid_of_ratios_and_a_card_of_two_sides() {
  bytecode::Bytecode b;
  Parser p;
  plan::Planner pl;
  TEST_ASSERT_TRUE_MESSAGE(lay(RATIOS, b, p, pl), pl.error().c_str());
  // positions on the grid: its ratios a lap, the period (2) a lap up; the card's first step left, its second right
  const auto n = sorted(pl.between(0, 1));
  const double freq[4] = {200, 225, 400, 450};
  TEST_ASSERT_EQUAL(4, n.size());
  for (int i = 0; i < 4; i++) TEST_ASSERT_TRUE(near(n[i].freq, freq[i]) && near(n[i].gains[0], 1) && near(n[i].gains[1], 0.5));
}

void test_a_parameter_moved_by_a_ramp() {
  bytecode::Bytecode b;
  Parser p;
  plan::Planner pl;
  TEST_ASSERT_TRUE_MESSAGE(lay(SWEPT, b, p, pl), pl.error().c_str());
  // lpf= over each note: where it starts, ramping to the ramp's next step, then to just before the note's end
  const auto n = sorted(pl.between(0, 2));
  TEST_ASSERT_EQUAL(2, n.size());
  TEST_ASSERT_EQUAL(1, n[1].moves.size());
  const auto& pts = n[1].moves[0].points;
  TEST_ASSERT_EQUAL_STRING("lpf", n[1].moves[0].key.c_str());
  TEST_ASSERT_EQUAL(3, pts.size());
  TEST_ASSERT_TRUE(near(pts[0].at, 1) && near(pts[0].value, 100) && !pts[0].ramp);
  TEST_ASSERT_TRUE(near(pts[1].at, 1.5) && near(pts[1].value, 1100) && pts[1].ramp);
  TEST_ASSERT_TRUE(near(pts[2].at, 2) && std::fabs(pts[2].value - 100.001) < 1e-9 && pts[2].ramp);
}

int main() {
  UNITY_BEGIN();
  RUN_TEST(test_a_line_on_a_voice_through_a_card);
  RUN_TEST(test_a_section_counts_from_its_start);
  RUN_TEST(test_windows_lay_what_the_whole_lays);
  RUN_TEST(test_a_reference_moved_by_degrees_and_by_semitones);
  RUN_TEST(test_a_reference_turned_picked_and_inverted);
  RUN_TEST(test_steps_left_to_chance_drawn_as_cells_draws_them);
  RUN_TEST(test_a_grid_of_ratios_and_a_card_of_two_sides);
  RUN_TEST(test_a_parameter_moved_by_a_ramp);
  return UNITY_END();
}
