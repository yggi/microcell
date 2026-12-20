// A piece played live (yggi/microcell#63): the planner a window ahead, the renderer pressing what arrives through the
// queue. tools/cells_vectors/run.sh plays every piece the renderer can against cells' own player; these check the
// queue, and that a piece played live sounds as it does with every note pressed first, on a core cells' `encode`
// wrote at v0.38.0.
#include <unity.h>
#include <cmath>
#include <vector>
#include <microcell/cells/bytecode.h>
#include <microcell/cells/live.h>

using namespace mc::cells;

namespace {

// &a step=4 0 2 _ ~
// &b s=sine loop=440
// &c map=sample [&a * &b * .5]
const std::vector<uint8_t> STEPS = {
    0x43, 0x45, 0x4c, 0x42, 0x01, 0xdd, 0xf9, 0xeb, 0xeb, 0x05, 0x01, 0x00, 0x03, 0x01, 0x61, 0x01, 0x62, 0x01, 0x63, 0x01, 0x01,
    0x5f, 0x00, 0x00, 0x00, 0x00, 0xbd, 0x55, 0xb1, 0xad, 0xaf, 0xa3, 0x00, 0x19, 0x01, 0xbe, 0x58, 0xe5, 0x5a, 0x24, 0xb8, 0x03,
    0x01, 0xbf, 0x56, 0xeb, 0x06, 0xbd, 0x8b, 0xbe, 0x8b, 0x28, 0x05, 0x07};

constexpr long SECONDS = 3, FRAMES = SECONDS * 48000, BLOCK = 64;

struct Piece {
  bytecode::Bytecode b;
  Parser p;
  bool read() { return b.read(STEPS.data(), STEPS.size()) && p.parse(b); }
};

}  // namespace

void setUp() {}
void tearDown() {}

void test_the_queue_keeps_order_and_refuses_when_full() {
  live::Queue<int, 4> q;
  for (int round = 0; round < 3; round++) {  // (past the end of its slots, and round again)
    for (int k = 0; k < 4; k++) TEST_ASSERT_TRUE(q.push(round * 10 + k));
    TEST_ASSERT_FALSE(q.push(99));
    TEST_ASSERT_EQUAL(4, q.size());
    int v;
    for (int k = 0; k < 4; k++) {
      TEST_ASSERT_TRUE(q.pop(&v));
      TEST_ASSERT_EQUAL(round * 10 + k, v);
    }
    TEST_ASSERT_FALSE(q.pop(&v));
  }
}

void test_the_score_lays_a_window_ahead() {
  Piece piece;
  TEST_ASSERT_TRUE(piece.read());
  live::Score score;
  TEST_ASSERT_TRUE_MESSAGE(score.begin(piece.p.cells), score.error().c_str());
  TEST_ASSERT_EQUAL(1, score.voices().size());
  TEST_ASSERT_EQUAL_STRING("b", score.voices()[0].c_str());
  live::Cues q;
  score.fill(q, 0);
  TEST_ASSERT_EQUAL(2 * live::WINDOW, score.ahead());  // the window the renderer is in, and the next
  live::Cue c;
  TEST_ASSERT_TRUE(q.pop(&c));  // the note at 0
  TEST_ASSERT_TRUE(c.at == 0);
  TEST_ASSERT_TRUE(c.freq == 440);
  TEST_ASSERT_FALSE(q.pop(&c));
  score.fill(q, live::WINDOW - 1);
  TEST_ASSERT_EQUAL(2 * live::WINDOW, score.ahead());
  score.fill(q, live::WINDOW);
  TEST_ASSERT_EQUAL(3 * live::WINDOW, score.ahead());
}

// Played live through a queue of two slots, it sounds sample for sample as with every note pressed first, and nothing
// arrives late.
void test_played_live_it_sounds_as_pressed_whole() {
  Piece piece;
  TEST_ASSERT_TRUE(piece.read());
  live::Score score, whole;
  TEST_ASSERT_TRUE(score.begin(piece.p.cells) && whole.begin(piece.p.cells));
  live::Stage stage, all;
  TEST_ASSERT_TRUE_MESSAGE(stage.begin(piece.p.cells, score.voices(), &score.keys()), stage.error().c_str());
  TEST_ASSERT_TRUE(all.begin(piece.p.cells, whole.voices(), &whole.keys()));
  static live::Cues qa;
  while (whole.ahead() < FRAMES + live::WINDOW) {
    whole.fill(qa, whole.ahead());
    live::Cue c;
    while (qa.pop(&c)) all.press(c);
  }
  live::Queue<live::Cue, 2> q;
  std::vector<float> a(BLOCK), b(BLOCK);
  double heard = 0;
  for (long f = 0; f < FRAMES; f += BLOCK) {
    score.fill(q, stage.position());
    stage.render(q, a.data(), BLOCK);
    all.render(qa, b.data(), BLOCK);
    for (long k = 0; k < BLOCK; k++) {
      TEST_ASSERT_EQUAL_FLOAT(b[k], a[k]);
      heard = std::fmax(heard, std::fabs(a[k]));
    }
  }
  TEST_ASSERT_EQUAL(7, stage.pressed());  // two a lap, a lap a second, and the one at 3 s, laid a window ahead
  TEST_ASSERT_EQUAL(7, all.pressed());
  TEST_ASSERT_EQUAL(0, stage.late());
  TEST_ASSERT_TRUE(heard > 0.05);
}

// A cue read after its first frame has passed is counted late, and still sounds.
void test_a_cue_after_its_frame_is_late() {
  Piece piece;
  TEST_ASSERT_TRUE(piece.read());
  live::Score score;
  TEST_ASSERT_TRUE(score.begin(piece.p.cells));
  live::Stage stage;
  TEST_ASSERT_TRUE(stage.begin(piece.p.cells, score.voices(), &score.keys()));
  live::Cues q;
  std::vector<float> a(BLOCK);
  stage.render(q, a.data(), BLOCK);  // a block before anything is laid
  score.fill(q, stage.position());
  stage.render(q, a.data(), BLOCK);
  TEST_ASSERT_EQUAL(1, stage.pressed());
  TEST_ASSERT_EQUAL(1, stage.late());
  double heard = 0;
  for (float v : a) heard = std::fmax(heard, std::fabs(v));
  TEST_ASSERT_TRUE(heard > 0);
}

int main() {
  UNITY_BEGIN();
  RUN_TEST(test_the_queue_keeps_order_and_refuses_when_full);
  RUN_TEST(test_the_score_lays_a_window_ahead);
  RUN_TEST(test_played_live_it_sounds_as_pressed_whole);
  RUN_TEST(test_a_cue_after_its_frame_is_late);
  return UNITY_END();
}
