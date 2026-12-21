// A key pressed into a parsed core and rendered (yggi/microcell#62, step 3). tools/cells_vectors/run.sh holds every seed
// instrument's render to cells' own; this is the press of one core written out by cells' `encode` at v0.37.2, and a
// render's shape: silent before the key, sounding while held, ringing out after it is let go.
#include <unity.h>
#include <cmath>
#include <string>
#include <vector>
#include <microcell/cells/render.h>

using namespace mc::cells;

namespace {

// &bd note=36 s=sine loop=G1 pitch=0..24 * &(map=adsr 0 .05 0 0) env=&a
// &a map=adsr attack=.01 decay=.2 sustain=0 release=.05
const std::vector<uint8_t> KICK = {
    0x43, 0x45, 0x4c, 0x42, 0x02, 0xff, 0xfe, 0xad, 0xf3, 0x05, 0x00, 0x00, 0x02, 0x02, 0x62, 0x64, 0x01, 0x61, 0x05, 0x02, 0x47,
    0x31, 0x06, 0x61, 0x74, 0x74, 0x61, 0x63, 0x6b, 0x05, 0x64, 0x65, 0x63, 0x61, 0x79, 0x07, 0x73, 0x75, 0x73, 0x74, 0x61, 0x69,
    0x6e, 0x07, 0x72, 0x65, 0x6c, 0x65, 0x61, 0x73, 0x65, 0x00, 0x00, 0x00, 0x00, 0x00, 0xbd, 0x62, 0xa4, 0x24, 0x58, 0xe5, 0x5a,
    0xa3, 0x00, 0x71, 0x2d, 0x03, 0xa4, 0x18, 0x8b, 0x1f, 0x26, 0x08, 0x56, 0xd7, 0xad, 0xa9, 0x05, 0xad, 0x2d, 0x89, 0x59, 0x3e,
    0x01, 0xbe, 0x56, 0xd7, 0x23, 0x01, 0x1b, 0xa9, 0x01, 0x23, 0x02, 0x1b, 0xa8, 0x02, 0x23, 0x03, 0x1b, 0xad, 0x23, 0x04, 0x1b,
    0x29, 0x05};

bool pressed(Pressed* note, VoiceSpec* spec) {
  static bytecode::Bytecode b;
  static Parser p;
  if (!b.read(KICK.data(), KICK.size()) || !p.parse(b)) return false;
  Press press;
  return press.press(p.cells, "bd", 0, note, spec);
}

double rms(const std::vector<float>& x, size_t from, size_t to) {
  double s = 0;
  for (size_t i = from; i < to; i++) s += static_cast<double>(x[i]) * x[i];
  return std::sqrt(s / static_cast<double>(to - from));
}

}  // namespace

void setUp() {}
void tearDown() {}

void test_the_note_a_key_starts() {
  Pressed note;
  VoiceSpec spec;
  TEST_ASSERT_TRUE(pressed(&note, &spec));
  TEST_ASSERT_TRUE(std::fabs(note.freq - 48.999429497718666) < 1e-9);  // G1
  TEST_ASSERT_TRUE(note.held);
  TEST_ASSERT_TRUE(note.hasEnv && note.env.decay == 0.2 && note.env.release == 0.05);
  const Track* pitch = note.param("pitch");
  TEST_ASSERT_NOT_NULL(pitch);
  TEST_ASSERT_EQUAL(Track::Env, pitch->kind);
  TEST_ASSERT_TRUE(pitch->from == 0 && pitch->peak == 24 && pitch->env.decay == 0.05);
  TEST_ASSERT_EQUAL(VoiceSpec::Sine, spec.source);
}

void test_held_then_let_go() {
  Pressed note;
  VoiceSpec spec;
  TEST_ASSERT_TRUE(pressed(&note, &spec));
  render::Synth synth;
  TEST_ASSERT_TRUE(synth.begin(spec, 48000, 1));
  std::vector<float> out(24000);
  synth.render(out.data(), 2400);  // .05 s of nothing: no key yet
  note.at = 0.05;
  synth.press(note);
  synth.render(out.data() + 2400, 9600);
  synth.release(0.25);
  synth.render(out.data() + 12000, 12000);
  TEST_ASSERT_TRUE(rms(out, 0, 2400) == 0);
  const double held = rms(out, 2400, 4800), after = rms(out, 16800, 24000);
  TEST_ASSERT_TRUE(held > 0.01);
  TEST_ASSERT_TRUE(after < held / 100);  // .1 s past a release of .05: rung out
  for (float x : out) TEST_ASSERT_TRUE(std::fabs(x) < 1);
}

// Two keys held at once, the first let go by its number: it rings out, and the second sounds on as it would alone.
void test_two_keys_one_let_go() {
  Pressed note;
  VoiceSpec spec;
  TEST_ASSERT_TRUE(pressed(&note, &spec));
  auto run = [&](bool both) {
    render::Synth synth;
    synth.begin(spec, 48000, 1);
    std::vector<float> out(14400);
    Pressed a = note, b = note;
    b.at = 0.01, b.freq = note.freq * 1.5;
    const int keyA = both ? synth.press(a) : 0;
    TEST_ASSERT_TRUE(!both || keyA > 0);
    const int keyB = synth.press(b);
    TEST_ASSERT_TRUE(keyB > keyA);
    synth.render(out.data(), 1440);
    if (both) synth.release(keyA, 0.03);
    synth.render(out.data() + 1440, 12960);
    return out;
  };
  const auto x = run(true), y = run(false);
  const double rx = rms(x, 12000, 14400), ry = rms(y, 12000, 14400);  // .25 to .3 s: the first key rung out
  TEST_ASSERT_TRUE(ry > 0.001);
  TEST_ASSERT_TRUE(std::fabs(rx - ry) < ry * 0.05);
  TEST_ASSERT_TRUE(rms(x, 480, 1440) > rms(y, 480, 1440));  // both sounding before the let-go
}

// Tails beyond a bound faded out (a board's build): the held key sounds on, the oldest let go ones end within the fade.
void test_choke_ends_the_oldest_tails() {
  Pressed note;
  VoiceSpec spec;
  TEST_ASSERT_TRUE(pressed(&note, &spec));
  render::Synth synth;
  synth.begin(spec, 48000, 1);
  std::vector<float> out(4800);
  int keys[4];
  for (int k = 0; k < 4; ++k) {
    Pressed n = note;
    n.freq = note.freq * (1 + k * 0.25);
    keys[k] = synth.press(n);
  }
  synth.render(out.data(), 480);
  for (int k = 0; k < 3; ++k) synth.release(keys[k], 0.01);
  synth.render(out.data() + 480, 480);
  TEST_ASSERT_EQUAL(4, static_cast<int>(synth.sounding()));
  synth.choke(1, 0.005);
  synth.render(out.data() + 960, 480);
#if MC_CELLS_FAST
  TEST_ASSERT_EQUAL(1, static_cast<int>(synth.sounding()));
#else
  TEST_ASSERT_EQUAL(4, static_cast<int>(synth.sounding()));  // (cells' renderer plays every tail)
#endif
  for (size_t i = 1; i < 1440; ++i) TEST_ASSERT_TRUE(std::fabs(out[i] - out[i - 1]) < 0.2f);
}

int main() {
  UNITY_BEGIN();
  RUN_TEST(test_choke_ends_the_oldest_tails);
  RUN_TEST(test_the_note_a_key_starts);
  RUN_TEST(test_held_then_let_go);
  RUN_TEST(test_two_keys_one_let_go);
  return UNITY_END();
}
