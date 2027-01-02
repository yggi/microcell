// A piece played live (yggi/microcell#63): the planner a window ahead, the renderer pressing what arrives through the
// queue. tools/cells_vectors/run.sh plays every piece the renderer can against cells' own player; these check the
// queue, that a piece played live sounds as it does with every note pressed first, and the noise and waveform it reads
// of cells' own, on cores cells' `encode` wrote at v0.46.0.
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
    0x43, 0x45, 0x4c, 0x42, 0x03, 0x01, 0x00, 0x03, 0x01, 0x61, 0x01, 0x62, 0x01, 0x63, 0x01, 0x01, 0x5f, 0x00, 0x00, 0x00, 0x00,
    0x00, 0xbc, 0x55, 0xb0, 0xac, 0xae, 0xa1, 0x00, 0x19, 0x01, 0xbd, 0x5a, 0xe0, 0x56, 0x23, 0xb8, 0x03, 0x01, 0xbe, 0x54, 0xdb,
    0x06, 0xbc, 0x8b, 0xbd, 0x8b, 0x27, 0x05, 0x07};

// &a step=4 0 ~ 0 ~
// &sd s=white hpf=1500 env=&t
// &t map=adsr 0 .12 0 .05
// &w loop=110
// &c map=sample [&a * &sd, &a * &w * .5]
const std::vector<uint8_t> NOISE_AND_STAIRS = {
    0x43, 0x45, 0x4c, 0x42, 0x03, 0x01, 0x00, 0x05, 0x01, 0x61, 0x02, 0x73, 0x64, 0x01, 0x74, 0x01, 0x77, 0x01, 0x63, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0xbc, 0x55, 0xb0, 0xac, 0x99, 0xac, 0x19, 0x01, 0xbd, 0x5a, 0xe2, 0x66, 0xa3, 0xdc, 0x0b, 0x58, 0x3e,
    0x01, 0xbe, 0x54, 0xd7, 0xac, 0xa8, 0x0c, 0xac, 0x28, 0x05, 0x01, 0xbf, 0x56, 0x23, 0x6e, 0x01, 0xc0, 0x54, 0xdb, 0x06, 0xbc,
    0x8b, 0x3d, 0x8a, 0xbc, 0x8b, 0xbf, 0x8b, 0x27, 0x05, 0x07};

// &a step=4 0 0 7 ~
// &b step=4 ~ 0 ~ ~
// &v s=sine loop=445 pan=.2
// &m map=midi(2) [&a * &v * .25, &b * &v]
// &o map=sample [&a * &v]
const std::vector<uint8_t> MIDI_AND_PAN = {
    0x43, 0x45, 0x4c, 0x42, 0x03, 0x01, 0x00, 0x05, 0x01, 0x61, 0x01, 0x62, 0x01, 0x76, 0x01, 0x6d, 0x01, 0x6f, 0x02, 0x03, 0x70,
    0x61, 0x6e, 0x04, 0x6d, 0x69, 0x64, 0x69, 0x00, 0x00, 0x00, 0x00, 0x00, 0xbc, 0x55, 0xb0, 0xac, 0xac, 0xb3, 0x19, 0x01, 0xbd,
    0x55, 0xb0, 0x99, 0xac, 0x99, 0x19, 0x01, 0xbe, 0x5a, 0xe0, 0x56, 0xa3, 0xbd, 0x03, 0x22, 0x00, 0x27, 0x02, 0x01, 0xbf, 0x54,
    0x21, 0x01, 0x08, 0x2e, 0x89, 0x06, 0xbc, 0x8b, 0xbe, 0x8b, 0x28, 0x19, 0x8a, 0xbd, 0x8b, 0x3e, 0x07, 0x01, 0xc0, 0x54, 0xdb,
    0x06, 0xbc, 0x8b, 0x3e, 0x07};

// &a step=1 0
// &f body=fork loop=440 ring=2 board=none couple=&g coupling=.1 0
// &g body=fork loop=440 ring=2 board=none 0
// &c map=sample [&a * &f * .5, &g * .5]
const std::vector<uint8_t> FORKS = {
    0x43, 0x45, 0x4c, 0x42, 0x03, 0x04, 0x00, 0x04, 0x01, 0x61, 0x01, 0x66, 0x01, 0x67, 0x01, 0x63, 0x07, 0x04, 0x62, 0x6f, 0x64,
    0x79, 0x04, 0x66, 0x6f, 0x72, 0x6b, 0x04, 0x72, 0x69, 0x6e, 0x67, 0x05, 0x62, 0x6f, 0x61, 0x72, 0x64, 0x04, 0x6e, 0x6f, 0x6e,
    0x65, 0x06, 0x63, 0x6f, 0x75, 0x70, 0x6c, 0x65, 0x08, 0x63, 0x6f, 0x75, 0x70, 0x6c, 0x69, 0x6e, 0x67, 0x00, 0x00, 0x00, 0x00,
    0x00, 0xbc, 0x55, 0xad, 0x2c, 0x01, 0xbd, 0x22, 0x00, 0xa1, 0x01, 0x56, 0xa3, 0xb8, 0x03, 0x22, 0x02, 0xae, 0x22, 0x03, 0xa1,
    0x04, 0x22, 0x05, 0xbe, 0x22, 0x06, 0xa7, 0x01, 0x2c, 0x01, 0xbe, 0x22, 0x00, 0xa1, 0x01, 0x56, 0xa3, 0xb8, 0x03, 0x22, 0x02,
    0xae, 0x22, 0x03, 0xa1, 0x04, 0x2c, 0x01, 0xbf, 0x54, 0xdb, 0x06, 0xbc, 0x8b, 0xbd, 0x8b, 0x27, 0x05, 0x8a, 0xbe, 0x8b, 0x27,
    0x05, 0x07, 0x01};

constexpr long SECONDS = 3, FRAMES = SECONDS * 48000, BLOCK = 64;

struct Piece {
  bytecode::Bytecode b;
  Parser p;
  bool read() { return b.read(STEPS.data(), STEPS.size()) && p.parse(b); }
};

}  // namespace

void setUp() {}
void tearDown() {}

// &keys from (&in, &inLevel, &bar)
// &bar meter("*-+-") step=2
// &in [0,4,7]
// &inLevel map=amp 1
// &a step=&in free(0, -48..48)
// &b loop=261.6255653005986
// &keys map=midi [(&in + &a) * &inLevel * &b]
// (processor-transpose of cells v0.40.1's native vectors, encoded again at v0.46.0, cells #1238)
const std::vector<uint8_t> TRANSPOSE = {
    0x43, 0x45, 0x4c, 0x42, 0x03, 0x02, 0x00, 0x06, 0x04, 0x6b, 0x65, 0x79, 0x73, 0x02, 0x69, 0x6e, 0x07, 0x69, 0x6e, 0x4c, 0x65,
    0x76, 0x65, 0x6c, 0x03, 0x62, 0x61, 0x72, 0x01, 0x61, 0x01, 0x62, 0x01, 0x04, 0x6d, 0x69, 0x64, 0x69, 0x00, 0x01, 0x04, 0x2a,
    0x2d, 0x2b, 0x2d, 0x00, 0x03, 0x01, 0x03, 0x02, 0x01, 0x03, 0x00, 0x01, 0x0d, 0x61, 0x2f, 0x70, 0x61, 0x72, 0x61, 0x6d, 0x3a,
    0x76, 0x61, 0x6c, 0x75, 0x65, 0x00, 0x01, 0x00, 0x00, 0x00, 0x5f, 0x00, 0x60, 0x00, 0xbc, 0xe9, 0x08, 0x3d, 0x8a, 0x3e, 0x8a,
    0x3f, 0x09, 0x01, 0xbf, 0x5d, 0x08, 0x25, 0x00, 0x89, 0x55, 0x2e, 0x01, 0xbd, 0x06, 0x2c, 0x0a, 0x30, 0x0a, 0x33, 0x07, 0x01,
    0xbe, 0x54, 0xf8, 0x2d, 0x01, 0xc0, 0x55, 0xbd, 0x5f, 0x08, 0x2c, 0x8a, 0x0d, 0x23, 0x30, 0x03, 0x23, 0x30, 0x09, 0x01, 0xc1,
    0x56, 0x26, 0x56, 0xb9, 0xc2, 0x50, 0x02, 0x5a, 0x70, 0x40, 0x01, 0xbc, 0x54, 0xa1, 0x00, 0x06, 0x08, 0xbd, 0x8c, 0x40, 0x89,
    0x8b, 0xbe, 0x8b, 0x41, 0x07};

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
    while (qa.pop(&c)) all.take(c);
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

// A noise of no seed= is keyed on what its cell plays (cells' noisePlaces, run at v0.38.0: noise#28lu9hlaa1m, the
// same place as drumtrack's &sd, which plays alike), and a voice of no s= plays its braid as its waveform, here its
// grid's staircase (cells' waveform and harmonics, run there).
void test_a_noise_of_no_seed_and_a_braid_as_its_wave() {
  bytecode::Bytecode b;
  Parser p;
  TEST_ASSERT_TRUE(b.read(NOISE_AND_STAIRS.data(), NOISE_AND_STAIRS.size()) && p.parse(b));
  const auto places = drawkey::noisePlaces(p.cells);
  TEST_ASSERT_EQUAL(1, places.size());
  TEST_ASSERT_EQUAL_STRING("noise#28lu9hlaa1m", places.at("sd").c_str());
  const Cell* w = nullptr;
  for (const Cell& c : p.cells)
    if (c.name == "w") w = &c;
  std::vector<float> x;
  std::string why;
  TEST_ASSERT_TRUE_MESSAGE(wave::cycle(*w, &x, &why), why.c_str());
  TEST_ASSERT_EQUAL_FLOAT(-1, x[0]);
  TEST_ASSERT_EQUAL_FLOAT(-1, x[21]);
  TEST_ASSERT_EQUAL_FLOAT(-0.8181818127632141f, x[22]);
  TEST_ASSERT_EQUAL_FLOAT(1, x[255]);
  std::vector<double> re, im;
  TEST_ASSERT_TRUE(wave::harmonics(*w, &re, &im, &why));
  TEST_ASSERT_EQUAL_FLOAT(-0.008522727526724339f, static_cast<float>(re[1]));
  TEST_ASSERT_EQUAL_FLOAT(-0.6944594383239746f, static_cast<float>(im[1]));
  TEST_ASSERT_EQUAL_FLOAT(-0.052968647330999374f, static_cast<float>(im[13]));
  live::Score score;
  live::Stage stage;
  TEST_ASSERT_TRUE_MESSAGE(score.begin(p.cells), score.error().c_str());
  TEST_ASSERT_TRUE_MESSAGE(stage.begin(p.cells, score.voices(), &score.keys()), stage.error().c_str());
  TEST_ASSERT_EQUAL(2, score.voices().size());
}

// Its MIDI card's notes as messages at their frames: 445 Hz is A4 and 19.6 cents, so a bend goes first on the
// channel; &a's velocity from its gain there (.25: 64), &b's 127. Where &b strikes the key &a strikes at the same
// frame, the key is let go before it is struck again, and the earlier note's own off is not sent. Silenced, every
// key still held is let go.
void test_its_midi_card_sends_notes_at_their_frames() {
  bytecode::Bytecode b;
  Parser p;
  TEST_ASSERT_TRUE(b.read(MIDI_AND_PAN.data(), MIDI_AND_PAN.size()) && p.parse(b));
  live::Score score;
  live::Stage stage;
  TEST_ASSERT_TRUE_MESSAGE(score.begin(p.cells), score.error().c_str());
  TEST_ASSERT_TRUE_MESSAGE(stage.begin(p.cells, score.voices(), &score.keys()), stage.error().c_str());
  live::Cues q;
  std::vector<live::Message> sent;
  auto midi = [&](const live::Message& m) { sent.push_back(m); };
  std::vector<float> a(BLOCK);
  for (long f = 0; f < 30000; f += BLOCK) {  // (3 steps: frames 0, 12000, 24000; the last off at 36000 not reached)
    score.fill(q, stage.position());
    stage.render(q, a.data(), BLOCK, midi);
  }
  TEST_ASSERT_TRUE(sent.size() >= 2);
  TEST_ASSERT_EQUAL(0, sent[0].frame);
  TEST_ASSERT_EQUAL_HEX8(0xe1, sent[0].data[0]);  // a bend on channel 2
  const int bend = sent[0].data[1] | (sent[0].data[2] << 7);
  TEST_ASSERT_EQUAL(8192 + 801, bend);  // (19.56 cents of 200, of 8192: 801.3)
  TEST_ASSERT_EQUAL_HEX8(0x91, sent[1].data[0]);
  TEST_ASSERT_EQUAL(69, sent[1].data[1]);
  TEST_ASSERT_EQUAL(64, sent[1].data[2]);
  // at 12000: &a's first note off, then &a's and &b's on the same key, the second letting the first go
  std::vector<int> at12;
  for (const auto& m : sent)
    if (m.frame == 12000) at12.push_back(m.data[0]);
  TEST_ASSERT_EQUAL(4, at12.size());
  TEST_ASSERT_EQUAL_HEX8(0x81, at12[0]);
  TEST_ASSERT_EQUAL_HEX8(0x91, at12[1]);
  TEST_ASSERT_EQUAL_HEX8(0x81, at12[2]);
  TEST_ASSERT_EQUAL_HEX8(0x91, at12[3]);
  // at 24000: one off for key 69 (&b's; &a's second was let go already), and &a's 7 struck (key 76, the bend kept)
  int offs = 0, ons = 0;
  for (const auto& m : sent)
    if (m.frame == 24000) {
      if ((m.data[0] & 0xf0) == 0x80) offs++, TEST_ASSERT_EQUAL(69, m.data[1]);
      if ((m.data[0] & 0xf0) == 0x90) ons++, TEST_ASSERT_EQUAL(76, m.data[1]);
      TEST_ASSERT_NOT_EQUAL(0xe1, m.data[0]);
    }
  TEST_ASSERT_EQUAL(1, offs);
  TEST_ASSERT_EQUAL(1, ons);
  sent.clear();
  stage.silence(midi);
  TEST_ASSERT_EQUAL(1, sent.size());  // key 76, held past the last block
  TEST_ASSERT_EQUAL_HEX8(0x81, sent[0].data[0]);
  TEST_ASSERT_EQUAL(76, sent[0].data[1]);
}

// Begun stereo, a stage plays its left as a mono one does, sample for sample, and its right too: a voice of pan=.2
// louder on the left.
void test_stereo_keeps_the_left_and_adds_the_right() {
  bytecode::Bytecode b;
  Parser p;
  TEST_ASSERT_TRUE(b.read(MIDI_AND_PAN.data(), MIDI_AND_PAN.size()) && p.parse(b));
  live::Score s1, s2;
  live::Stage mono, both;
  TEST_ASSERT_TRUE(s1.begin(p.cells) && s2.begin(p.cells));
  TEST_ASSERT_TRUE(mono.begin(p.cells, s1.voices(), &s1.keys()));
  TEST_ASSERT_TRUE(both.begin(p.cells, s2.voices(), &s2.keys(), 48000, true));
  live::Cues q1, q2;
  std::vector<float> m(BLOCK), l(BLOCK), r(BLOCK);
  double left = 0, right = 0;
  auto none = [](const live::Message&) {};
  for (long f = 0; f < 48000; f += BLOCK) {
    s1.fill(q1, mono.position());
    s2.fill(q2, both.position());
    mono.render(q1, m.data(), BLOCK);
    both.render(q2, l.data(), r.data(), BLOCK, none);
    for (long k = 0; k < BLOCK; k++) {
      TEST_ASSERT_EQUAL_FLOAT(m[k], l[k]);
      left += l[k] * l[k], right += r[k] * r[k];
    }
  }
  TEST_ASSERT_TRUE(right > 0);
  TEST_ASSERT_TRUE(left > 2 * right);
}


// A processor over the keys held (Score::hold, cells #1238): begun over C E G, its lasting notes struck at 0; E let go
// at 0.5 s takes over at the next window (frame 24,576), where C and G, sounding in both, are held on and not struck
// again; all let go at 1 s, at frame 49,152, their keys let go there.
void test_keys_held_take_over_at_a_window() {
  bytecode::Bytecode b;
  Parser p;
  TEST_ASSERT_TRUE(b.read(TRANSPOSE.data(), TRANSPOSE.size()) && p.parse(b));
  live::Score score;
  live::Stage stage;
  TEST_ASSERT_TRUE_MESSAGE(score.begin(p.cells, {60, 64, 67}, {100, 100, 100}), score.error().c_str());
  TEST_ASSERT_TRUE_MESSAGE(stage.begin(p.cells, score.voices(), &score.keys()), stage.error().c_str());
  live::Cues q;
  std::vector<live::Message> sent;
  auto midi = [&](const live::Message& m) { sent.push_back(m); };
  std::vector<float> a(BLOCK);
  for (long f = 0; f < 60000; f += BLOCK) {
    if (f == 22528) TEST_ASSERT_TRUE(score.hold({60, 67}, {100, 100}, 0.5));
    if (f == 47104) TEST_ASSERT_TRUE(score.hold({}, {}, 1.0));
    score.fill(q, stage.position());
    stage.render(q, a.data(), BLOCK, midi);
  }
  std::vector<std::pair<long, int>> ons, offs;
  for (const auto& m : sent) {
    if ((m.data[0] & 0xf0) == 0x90) ons.push_back({m.frame, m.data[1]});
    if ((m.data[0] & 0xf0) == 0x80) offs.push_back({m.frame, m.data[1]});
  }
  TEST_ASSERT_EQUAL(3, ons.size());
  for (const auto& o : ons) TEST_ASSERT_EQUAL(0, o.first);
  TEST_ASSERT_EQUAL(3, offs.size());
  TEST_ASSERT_EQUAL(24576, offs[0].first);
  TEST_ASSERT_EQUAL(64, offs[0].second);
  TEST_ASSERT_EQUAL(49152, offs[1].first);
  TEST_ASSERT_EQUAL(49152, offs[2].first);
  TEST_ASSERT_EQUAL(0, stage.late());
}

// Two forks on one table (resonator.h): &f struck once a second, &g never, rung by &f through couple=; each at its level
// to the card, panned as a mono sound is. A stage given no resonators refuses the piece; one played in blocks of 64
// sounds as one played in blocks of 1000, frame for frame.
void test_a_struck_resonator_rings_the_one_coupled_to_it() {
  bytecode::Bytecode b;
  Parser p;
  TEST_ASSERT_TRUE(b.read(FORKS.data(), FORKS.size()) && p.parse(b));
  live::Score score;
  TEST_ASSERT_TRUE_MESSAGE(score.begin(p.cells), score.error().c_str());
  TEST_ASSERT_EQUAL(2, score.bodies().size());
  const BodySpec& f = score.bodies()[0];
  const BodySpec& g = score.bodies()[1];
  TEST_ASSERT_EQUAL_STRING("fork", f.body.c_str());
  TEST_ASSERT_EQUAL(1, f.couples.size());
  TEST_ASSERT_EQUAL_STRING("g", f.couples[0].to.c_str());
  TEST_ASSERT_TRUE(std::fabs(f.couples[0].k - 0.1) < 1e-12);
  TEST_ASSERT_TRUE(std::fabs(f.gains[0] - 0.5 * std::cos(3.14159265358979323846 / 4)) < 1e-12);
  TEST_ASSERT_TRUE(std::fabs(g.gains[1] - f.gains[1]) < 1e-12);  // (the never struck one rings in its mix alone)
  live::Stage none;
  TEST_ASSERT_FALSE(none.begin(p.cells, score.voices(), &score.keys(), 48000, false, &score.tapes()));
  auto play = [&](long block, std::vector<float>* out) {
    live::Score sc;
    live::Stage st;
    TEST_ASSERT_TRUE(sc.begin(p.cells));
    TEST_ASSERT_TRUE_MESSAGE(st.begin(p.cells, sc.voices(), &sc.keys(), 48000, false, &sc.tapes(), &sc.bodies()), st.error().c_str());
    live::Cues q;
    out->assign(FRAMES, 0.f);
    for (long at = 0; at < FRAMES; at += block) {
      sc.fill(q, st.position());
      st.render(q, out->data() + at, std::min(block, FRAMES - at));
    }
  };
  std::vector<float> a, c;
  play(BLOCK, &a);
  play(1000, &c);
  double peak = 0;
  for (long k = 0; k < FRAMES; k++) {
    TEST_ASSERT_EQUAL_FLOAT(a[static_cast<size_t>(k)], c[static_cast<size_t>(k)]);
    peak = std::max(peak, static_cast<double>(std::fabs(a[static_cast<size_t>(k)])));
  }
  TEST_ASSERT_TRUE(peak > 0.01);
  // (&g alone, rung only by &f: it sounds)
  render::Resonator rf(f, 48000), rg(g, 48000);
  rf.strike(0, 0, 0.5);
  double heard = 0;
  for (long k = 0; k < 48000; k++) {
    const double a2g = rf.coupled.read(), g2a = rg.coupled.read();
    rf.step(k, 0.1 * g2a);
    heard = std::max(heard, std::fabs(rg.step(k, 0.1 * a2g)));
  }
  TEST_ASSERT_TRUE(heard > 1e-4);
}

int main() {
  UNITY_BEGIN();
  RUN_TEST(test_the_queue_keeps_order_and_refuses_when_full);
  RUN_TEST(test_the_score_lays_a_window_ahead);
  RUN_TEST(test_played_live_it_sounds_as_pressed_whole);
  RUN_TEST(test_a_cue_after_its_frame_is_late);
  RUN_TEST(test_a_noise_of_no_seed_and_a_braid_as_its_wave);
  RUN_TEST(test_its_midi_card_sends_notes_at_their_frames);
  RUN_TEST(test_stereo_keeps_the_left_and_adds_the_right);
  RUN_TEST(test_keys_held_take_over_at_a_window);
  RUN_TEST(test_a_struck_resonator_rings_the_one_coupled_to_it);
  return UNITY_END();
}
