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

// a grid turning a fifth a beat, a table of numbers turning two a half beat over its scale, even(3, 7) over that:
// &a meter("*-+-") step=2
// &k step=pulse stride=7
// &s over=&k 0 2 4 5 7 9 11
// &t over=&s step=pulse/2 stride=2 0 1 2 3 4 5 6
// &g over=&t even(3, 7)
// &l over=&g step=pulse*2 0 1
// &v s=sine loop=440
// &o map=sample [&l * &v]
const std::vector<uint8_t> TURNING = {
    0x43, 0x45, 0x4c, 0x42, 0x02, 0xff, 0xfe, 0xad, 0xf3, 0x05, 0x02, 0x00, 0x08, 0x01, 0x61, 0x01, 0x6b, 0x01, 0x73, 0x01, 0x74,
    0x01, 0x67, 0x01, 0x6c, 0x01, 0x76, 0x01, 0x6f, 0x00, 0x00, 0x01, 0x04, 0x2a, 0x2d, 0x2b, 0x2d, 0x00, 0x00, 0x00, 0xbd, 0x69,
    0x08, 0x26, 0x00, 0x89, 0x55, 0x2f, 0x01, 0xbe, 0x55, 0xdd, 0x22, 0x07, 0x34, 0x01, 0xbf, 0x5c, 0xbe, 0xad, 0xaf, 0xb1, 0xb2,
    0xb4, 0xb6, 0x38, 0x01, 0xc0, 0x5c, 0xbf, 0x55, 0x5d, 0x0e, 0xaf, 0x22, 0x07, 0xaf, 0xad, 0xae, 0xaf, 0xb0, 0xb1, 0xb2, 0x33,
    0x01, 0xc1, 0x5c, 0xc0, 0x78, 0x08, 0x30, 0x8a, 0x34, 0x09, 0x01, 0xc2, 0x5c, 0xc1, 0x55, 0x5d, 0x0b, 0xaf, 0xad, 0x2e, 0x01,
    0xc3, 0x58, 0xe5, 0x5a, 0x24, 0xb8, 0x03, 0x01, 0xc4, 0x56, 0xeb, 0x06, 0xc2, 0x8b, 0x43, 0x07};

// &a step=2 legato=.5 0 [2 4] <5 7> 9(3,8)
// &v s=sine loop=440 env=&e
// &e map=adsr 0 .1 0 .1
// &o map=sample [&a * &v]
const std::vector<uint8_t> NESTED = {
    0x43, 0x45, 0x4c, 0x42, 0x02, 0xff, 0xfe, 0xad, 0xf3, 0x05, 0x01, 0x00, 0x04, 0x01, 0x61, 0x01, 0x76, 0x01, 0x65, 0x01, 0x6f,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0xbd, 0x55, 0xaf, 0x22, 0x27, 0xa8, 0x05, 0xad, 0x06, 0xaf, 0x31, 0x87, 0x15, 0xb2, 0x34,
    0x96, 0x36, 0x08, 0x30, 0x0a, 0x35, 0x09, 0x01, 0xbe, 0x58, 0xe5, 0x5a, 0xa4, 0xb8, 0x03, 0x59, 0x3f, 0x01, 0xbf, 0x56, 0xd7,
    0xad, 0xa8, 0x01, 0xad, 0x28, 0x01, 0x01, 0xc0, 0x56, 0xeb, 0x06, 0xbd, 0x8b, 0x3e, 0x07};

// &h step=2 0 2@2 4
// &i map=amp step=2 1 .5 .8 .6
// &k s=sine loop=440 env=&e
// &e map=adsr 0 .1 .5 .1
// &g off step=2 7
// &o play=&h level=&i*.5 [&k]
// &r map=sample [&o, &g * &k]
const std::vector<uint8_t> GATED = {
    0x43, 0x45, 0x4c, 0x42, 0x02, 0xff, 0xfe, 0xad, 0xf3, 0x05, 0x01, 0x00, 0x07, 0x01, 0x68, 0x01, 0x69, 0x01, 0x6b, 0x01, 0x65,
    0x01, 0x67, 0x01, 0x6f, 0x01, 0x72, 0x01, 0x03, 0x6f, 0x66, 0x66, 0x00, 0x00, 0x00, 0x00, 0x00, 0xbd, 0x55, 0xaf, 0xad, 0x2f,
    0x0f, 0xaf, 0x31, 0x01, 0xbe, 0x56, 0xf7, 0x55, 0xaf, 0xae, 0xa8, 0x05, 0xa8, 0x08, 0x28, 0x06, 0x01, 0xbf, 0x58, 0xe5, 0x5a,
    0xa4, 0xb8, 0x03, 0x59, 0x40, 0x01, 0xc0, 0x56, 0xd7, 0xad, 0xa8, 0x01, 0xa8, 0x05, 0x28, 0x01, 0x01, 0xc1, 0xa3, 0x00, 0x55,
    0xaf, 0x34, 0x01, 0xc2, 0x22, 0x50, 0xbd, 0x22, 0x55, 0x3e, 0x0b, 0xa8, 0x05, 0x06, 0x3f, 0x07, 0x01, 0xc3, 0x56, 0xeb, 0x06,
    0x42, 0x8a, 0xc1, 0x8b, 0x3f, 0x07};

// A band of two performers, a gate and a role of another, switched by its selector; a level that is a value sum
// &t step=1 0 2
// &u step=1 4
// &k s=sine loop=220 env=&e
// &e map=adsr 0 .1 0 0
// &g1 play=&t level=&lv &k
// &g2 play=&u^$-12 &k
// &r map=role &g2
// &band &g1 &r
// &sel over=&band step=.5 0 [0,1] ~ 1
// &lv [&w * .5 + .5]
// &w step=.5 1 0
// &o map=sample [&g1, &g2 * .5]
const std::vector<uint8_t> BANDED = {
    0x43, 0x45, 0x4c, 0x42, 0x02, 0xff, 0xfe, 0xad, 0xf3, 0x05, 0x02, 0x00, 0x0c, 0x01, 0x74, 0x01, 0x75, 0x01, 0x6b, 0x01, 0x65,
    0x02, 0x67, 0x31, 0x02, 0x6c, 0x76, 0x02, 0x67, 0x32, 0x01, 0x72, 0x04, 0x62, 0x61, 0x6e, 0x64, 0x03, 0x73, 0x65, 0x6c, 0x01,
    0x77, 0x01, 0x6f, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0xbd, 0x55, 0xae, 0xad, 0x2f, 0x01, 0xbe, 0x55, 0xae, 0x31, 0x01, 0xbf,
    0x58, 0xe5, 0x5a, 0xa4, 0xdc, 0x01, 0x59, 0x40, 0x01, 0xc0, 0x56, 0xd7, 0xad, 0xa8, 0x01, 0xad, 0x2d, 0x01, 0xc1, 0x22, 0x50,
    0xbd, 0x22, 0x55, 0xc2, 0x3f, 0x01, 0xc3, 0x22, 0x50, 0x3e, 0x02, 0x0d, 0xb9, 0x3f, 0x01, 0xc4, 0x56, 0xa1, 0x5a, 0x43, 0x01,
    0xc5, 0xc1, 0x44, 0x01, 0xc6, 0x5c, 0xc5, 0x55, 0xa8, 0x05, 0xad, 0x06, 0x2d, 0x0a, 0x2e, 0x87, 0x99, 0x2e, 0x01, 0xc2, 0x06,
    0xc7, 0x8b, 0xa8, 0x05, 0x8c, 0x28, 0x05, 0x07, 0x01, 0xc7, 0x55, 0xa8, 0x05, 0xae, 0x2d, 0x01, 0xc8, 0x56, 0xeb, 0x06, 0x41,
    0x8a, 0xc3, 0x8b, 0x28, 0x05, 0x07};


// &c step=1 [0,4,7] [2,5,9]
// &g step=2 0 12
// &l map=amp step=4 .5 1
// &v s=sine loop=220 env=&e
// &w s=tri loop=880 env=&e
// &e map=adsr 0 .1 .5 .1
// &o map=sample [(&g + &c) * &v, &l * &w]
const std::vector<uint8_t> VOICED = {
    0x43, 0x45, 0x4c, 0x42, 0x02, 0xff, 0xfe, 0xad, 0xf3, 0x05, 0x01, 0x00, 0x07, 0x01, 0x63, 0x01, 0x67, 0x01, 0x6c, 0x01, 0x76,
    0x01, 0x65, 0x01, 0x77, 0x01, 0x6f, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0xbd, 0x55, 0xae, 0x06, 0x2d, 0x0a, 0x31, 0x0a, 0x34,
    0x87, 0x06, 0x2f, 0x0a, 0x32, 0x0a, 0x36, 0x07, 0x01, 0xbe, 0x55, 0xaf, 0xad, 0x39, 0x01, 0xbf, 0x56, 0xf7, 0x55, 0xb1, 0xa8,
    0x05, 0x2e, 0x01, 0xc0, 0x58, 0xe5, 0x5a, 0xa4, 0xdc, 0x01, 0x59, 0x41, 0x01, 0xc2, 0x58, 0xf2, 0x5a, 0xa4, 0xf0, 0x06, 0x59,
    0x41, 0x01, 0xc1, 0x56, 0xd7, 0xad, 0xa8, 0x01, 0xa8, 0x05, 0x28, 0x01, 0x01, 0xc3, 0x56, 0xeb, 0x06, 0x08, 0xbe, 0x8c, 0x3d,
    0x89, 0x8b, 0x40, 0x8a, 0xbf, 0x8b, 0x42, 0x07};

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

void test_tables_that_turn_as_they_step() {
  bytecode::Bytecode b;
  Parser p;
  plan::Planner pl;
  TEST_ASSERT_TRUE_MESSAGE(lay(TURNING, b, p, pl), pl.error().c_str());
  // as cells lays it: each beat the key a fifth on, each half beat the scale's table two entries on
  const auto n = sorted(pl.between(0, 1.9));
  const double freq[8] = {440, 554.365262, 659.255114, 830.609395, 622.253967, 739.988845, 932.327523, 1108.730524};
  TEST_ASSERT_EQUAL(8, n.size());
  for (int i = 0; i < 8; i++) TEST_ASSERT_TRUE(near(n[i].at, i / 4.0) && near(n[i].freq, freq[i]));
}

void test_steps_within_steps_and_laps_held_short() {
  bytecode::Bytecode b;
  Parser p;
  plan::Planner pl;
  TEST_ASSERT_TRUE_MESSAGE(lay(NESTED, b, p, pl), pl.error().c_str());
  // as cells lays it: [2 4] halves its step, <5 7> takes one a lap, 9(3,8) strikes 3 of 8, each held half its step
  const auto n = sorted(pl.between(0, 3.9));
  const double at[14] = {0, .5, .75, 1, 1.5, 1.6875, 1.875, 2, 2.5, 2.75, 3, 3.5, 3.6875, 3.875};
  const double dur[14] = {.25, .125, .125, .25, .03125, .03125, .03125, .25, .125, .125, .25, .03125, .03125, .03125};
  const double semis[14] = {0, 2, 4, 5, 9, 9, 9, 0, 2, 4, 7, 9, 9, 9};
  TEST_ASSERT_EQUAL(14, n.size());
  for (int i = 0; i < 14; i++)
    TEST_ASSERT_TRUE(near(n[i].at, at[i]) && near(n[i].dur, dur[i]) && near(n[i].freq, 440 * std::exp2(semis[i] / 12)));
}

void test_a_gate_its_level_moving_under_a_held_note_and_a_line_switched_off() {
  bytecode::Bytecode b;
  Parser p;
  plan::Planner pl;
  TEST_ASSERT_TRUE_MESSAGE(lay(GATED, b, p, pl), pl.error().c_str());
  // as cells lays it: the gate's line through &o at its level (.5 a gain, &i its levels), the held 2@2 moved by &i
  // under it; &g off, laid and marked, not heard
  const auto n = sorted(pl.between(0, 1.9));
  TEST_ASSERT_EQUAL(7, n.size());
  int gated = 0, off = 0;
  for (const auto& x : n) {
    if (x.off) {
      off++;
      TEST_ASSERT_TRUE(near(x.freq, 659.255114) && x.instrument.empty());
      continue;
    }
    gated++;
    TEST_ASSERT_EQUAL_STRING("o", x.instrument.c_str());
    TEST_ASSERT_TRUE(near(x.gains[0], .5));
    if (near(x.at, .5)) {
      TEST_ASSERT_TRUE(near(x.dur, 1) && near(x.level, .5));
      TEST_ASSERT_EQUAL(1, x.levels.size());
      TEST_ASSERT_TRUE(near(x.levels[0].at, 1) && near(x.levels[0].level, .8) && !x.levels[0].ramp);
    } else TEST_ASSERT_EQUAL(0, x.levels.size());
  }
  TEST_ASSERT_EQUAL(3, gated);
  TEST_ASSERT_EQUAL(4, off);
}

void test_a_chord_held_in_a_pitch_sum_and_a_volume_that_steps() {
  bytecode::Bytecode b;
  Parser p;
  plan::Planner pl;
  TEST_ASSERT_TRUE_MESSAGE(lay(VOICED, b, p, pl), pl.error().c_str());
  // as cells lays it: each note of &g once an entry of the chord &c holds under it; &l's steps &w's notes, at its pitch
  const auto n = sorted(pl.between(0, .9));
  int v = 0, w = 0;
  const double vs[6] = {220, 277.182631, 329.627557, 440, 554.365262, 659.255114};
  const double ws[4] = {.5, 1, .5, 1};
  for (const auto& x : n) {
    if (x.voice == "v") {
      TEST_ASSERT_TRUE(v < 6 && near(x.freq, vs[v]) && near(x.at, v < 3 ? 0 : .5));
      v++;
    } else {
      TEST_ASSERT_TRUE(w < 4 && near(x.freq, 880) && near(x.level, ws[w]) && near(x.at, w * .25));
      w++;
    }
  }
  TEST_ASSERT_EQUAL(6, v);
  TEST_ASSERT_EQUAL(4, w);
}

void test_a_band_switches_its_performers() {
  bytecode::Bytecode b;
  Parser p;
  plan::Planner pl;
  TEST_ASSERT_TRUE_MESSAGE(lay(BANDED, b, p, pl), pl.error().c_str());
  // as cells lays it: &g1 where &sel picks entry 0 (0 to 4 s, and from 8), &g2 (a role's gate) where it picks 1 (2 to 8 s),
  // an octave down from &u's 4; &g1's level &w * .5 + .5, a half from 2 s to 4
  const auto n = sorted(pl.between(0, 9.5));
  TEST_ASSERT_EQUAL(10, n.size());
  const double g1[6] = {0, 1, 2, 3, 8, 9}, g2[4] = {2, 3, 6, 7};
  int a = 0, c = 0;
  for (const auto& x : n) {
    if (x.instrument == "g1") {
      TEST_ASSERT_TRUE(a < 6 && near(x.at, g1[a]) && near(x.freq, a % 2 ? 246.941651 : 220) && near(x.gains[0], 1));
      TEST_ASSERT_TRUE(near(x.level, x.at >= 2 && x.at < 4 ? .5 : 1));
      a++;
    } else {
      TEST_ASSERT_EQUAL_STRING("g2", x.instrument.c_str());
      TEST_ASSERT_TRUE(c < 4 && near(x.at, g2[c]) && near(x.freq, 138.591315) && near(x.gains[0], .5));
      c++;
    }
  }
  TEST_ASSERT_EQUAL(6, a);
  TEST_ASSERT_EQUAL(4, c);
}


// A meter's swing (swing.h, cells #18, decision 071): in 4/4 under swung eighths at 2/3, an eighth's second at 2/3 of
// its beat, a sixteenth even within its swung eighth, a beat and the bar line where they are; a group of three straight.
void test_a_swing_leans_pairs_and_keeps_the_beats() {
  namespace sw = mc::cells::swing;
  sw::Meter m;
  m.pulses = 4, m.beats = {1, 1, 1, 1}, m.levels = {{.5, 2.0 / 3}};
  TEST_ASSERT_TRUE(std::fabs((2.0 / 3) - sw::swingAt(m, .5)) < 1e-12);
  TEST_ASSERT_TRUE(std::fabs((1 + 1.0 / 3) - sw::swingAt(m, 1.25, .25)) < 1e-12);
  TEST_ASSERT_TRUE(std::fabs((3) - sw::swingAt(m, 3)) < 1e-12);
  TEST_ASSERT_TRUE(std::fabs((4.5 + 1.0 / 6) - sw::swingAt(m, 4.5)) < 1e-12);
  sw::Tap eighths;
  TEST_ASSERT_TRUE(eighths.begin(m, .5));
  TEST_ASSERT_EQUAL(8, eighths.k);
  TEST_ASSERT_TRUE(eighths.placed);
  TEST_ASSERT_TRUE(std::fabs((2.0 / 3) - eighths.place(1)) < 1e-12);
  TEST_ASSERT_TRUE(std::fabs((4 + 1 + 2.0 / 3) - eighths.place(11)) < 1e-12);
  sw::Meter seven;  // (7/8 as 2+2+3 eighths: its pairs lean, its three stays even)
  seven.pulses = 7, seven.beats = {2, 2, 3}, seven.levels = {{1, .6}};
  TEST_ASSERT_TRUE(std::fabs((1.2) - sw::swingAt(seven, 1)) < 1e-12);
  TEST_ASSERT_TRUE(std::fabs((5) - sw::swingAt(seven, 5)) < 1e-12);
  TEST_ASSERT_TRUE(std::fabs((1.0 / 3) - sw::divisionOf(2.0 / 3, 1)) < 1e-12);
}

// A motor's warp and a belt on it (warp.h): read at any time, in any order, the same as worked out step by step from
// rest, as cells' physics.ts keeps every step; a spring that winds down stops the clock, and what it never reaches is
// infinitely far.
void test_a_motor_warps_its_clock_and_a_belt_follows_it() {
  using mc::cells::Motion;
  std::unique_ptr<Motion> w(mc::cells::makeMotor(6, 1.2, .4, 36, .01));
  // (the reference: every step kept)
  std::vector<double> tau{0};
  double v = 0;
  for (long i = 0; i < 20000; i++) {
    const double t = static_cast<double>(i) * Motion::DT;
    const double spring = std::max(0.0, 1 - std::pow(t / 36, 4)), target = 1 + .01 * std::sin(2 * M_PI * 0.55 * t);
    v += ((6 * (target - v) * spring - .4 * v) / 1.2) * Motion::DT;
    tau.push_back(tau.back() + v * Motion::DT);
  }
  for (double t : {30.0, .5, 12.3456, 29.999, .001, 39.9}) {
    const double i = t / Motion::DT;
    const long k = static_cast<long>(std::floor(i));
    TEST_ASSERT_TRUE(tau[k] + (tau[k + 1] - tau[k]) * (i - k) == w->nominal(t));
  }
  for (double t : {1.0, 17.5, 33.3}) TEST_ASSERT_TRUE(std::fabs((t) - (w->real(w->nominal(t)))) <= 1e-9);
  const double stops = w->stopsAt();
  TEST_ASSERT_TRUE(stops > 36 && stops < 60);
  TEST_ASSERT_TRUE(std::isinf(w->real(w->nominal(stops) + 1)));
  // (a belt on it swings about it, and settles as it holds its speed)
  std::unique_ptr<Motion> b(mc::cells::makeBelt(30, 1.5, NAN, INFINITY, w.get()));
  TEST_ASSERT_TRUE(b->nominal(1) != w->nominal(1));
  TEST_ASSERT_TRUE(std::fabs((w->nominal(20)) - (b->nominal(20))) <= .01);
  TEST_ASSERT_TRUE(std::fabs((5.0) - (b->real(b->nominal(5)))) <= 1e-9);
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
  RUN_TEST(test_tables_that_turn_as_they_step);
  RUN_TEST(test_steps_within_steps_and_laps_held_short);
  RUN_TEST(test_a_gate_its_level_moving_under_a_held_note_and_a_line_switched_off);
  RUN_TEST(test_a_chord_held_in_a_pitch_sum_and_a_volume_that_steps);
  RUN_TEST(test_a_band_switches_its_performers);
  RUN_TEST(test_a_swing_leans_pairs_and_keeps_the_beats);
  RUN_TEST(test_a_motor_warps_its_clock_and_a_belt_follows_it);
  return UNITY_END();
}
