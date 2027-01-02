// The core grammar's parser on bytecode (yggi/microcell#62). Every vector of yggi/cells is parsed and its tree compared
// with cells' own by tools/cells_vectors/run.sh; these are cores written out by cells' `encode` at v0.46.0 (version 3).
#include <unity.h>
#include <string>
#include <vector>
#include <microcell/cells/parser.h>

using namespace mc::cells;

namespace {

// &bd note=36 s=sine loop=G1 pitch=0..24 * &(map=adsr 0 .05 0 0) env=&a
// &a map=adsr attack=.01 decay=.2 sustain=0 release=.05
const std::vector<uint8_t> KICK = {
    0x43, 0x45, 0x4c, 0x42, 0x03, 0x00, 0x00, 0x02, 0x02, 0x62, 0x64, 0x01, 0x61, 0x05, 0x02, 0x47, 0x31, 0x06, 0x61, 0x74, 0x74,
    0x61, 0x63, 0x6b, 0x05, 0x64, 0x65, 0x63, 0x61, 0x79, 0x07, 0x73, 0x75, 0x73, 0x74, 0x61, 0x69, 0x6e, 0x07, 0x72, 0x65, 0x6c,
    0x65, 0x61, 0x73, 0x65, 0x00, 0x00, 0x00, 0x00, 0x00, 0xbc, 0x63, 0xa3, 0x24, 0x5a, 0xe0, 0x56, 0xa1, 0x00, 0x64, 0x2c, 0x03,
    0xa3, 0x18, 0x8b, 0x1f, 0x26, 0x08, 0x54, 0xd7, 0xac, 0xa8, 0x05, 0xac, 0x2c, 0x89, 0x58, 0x3d, 0x01, 0xbd, 0x54, 0xd7, 0x22,
    0x01, 0xa8, 0x01, 0x22, 0x02, 0xa7, 0x02, 0x22, 0x03, 0xac, 0x22, 0x04, 0x28, 0x05};

// &a meter("*-+-") step=&b laps=2
// &b step=2
// &c scale(even(7, 12, 2), D)
// &d over=&c step=pulse*2 [0,2,4#]@2 0!2 3 _ ~ &a[::-1] &bd:0:.5
// &e [.9 + &a * -.3, &b]
// (profile 1's forms)
const std::vector<uint8_t> STEPPED = {
    0x43, 0x45, 0x4c, 0x42, 0x03, 0x01, 0x00, 0x06, 0x01, 0x61, 0x01, 0x62, 0x01, 0x63, 0x01, 0x64, 0x02, 0x62, 0x64, 0x01, 0x65,
    0x03, 0x04, 0x6c, 0x61, 0x70, 0x73, 0x01, 0x44, 0x01, 0x5f, 0x00, 0x01, 0x04, 0x2a, 0x2d, 0x2b, 0x2d, 0x00, 0x00, 0x00, 0xbc,
    0x5d, 0x08, 0x25, 0x00, 0x89, 0x55, 0xbd, 0x22, 0x00, 0x2e, 0x01, 0xbd, 0x55, 0x2e, 0x01, 0xbe, 0x6e, 0x08, 0x74, 0x08, 0x33,
    0x8a, 0x38, 0x8a, 0x2e, 0x09, 0x8a, 0x21, 0x01, 0x09, 0x01, 0xbf, 0x5c, 0xbe, 0x55, 0x59, 0x0b, 0xae, 0x06, 0x2c, 0x0a, 0x2e,
    0x0a, 0x30, 0x1e, 0x07, 0x0f, 0xae, 0x2c, 0x10, 0xae, 0xaf, 0xa1, 0x02, 0x99, 0x3c, 0x06, 0x17, 0x17, 0x0d, 0x2d, 0x87, 0x40,
    0x17, 0x2c, 0x17, 0x27, 0x05, 0x01, 0xc1, 0x06, 0xa7, 0x09, 0x8c, 0xbc, 0x8b, 0x0d, 0x27, 0x03, 0x8a, 0x3d, 0x07};

// &a 0 [&b|&c] (a choice of cells)
// &b 1
// &c 2
const std::vector<uint8_t> CELL_CHOICE = {
    0x43, 0x45, 0x4c, 0x42, 0x03, 0x02, 0x00, 0x03, 0x01, 0x61, 0x01, 0x62, 0x01, 0x63, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0xbc,
    0xac, 0x06, 0x3d, 0x14, 0x3e, 0x07, 0x01, 0xbd, 0x2d, 0x01, 0xbe, 0x2e};

// &a 0 2b (a number lowered by a letter: not read yet)
const std::vector<uint8_t> FLAT = {
    0x43, 0x45, 0x4c, 0x42, 0x03, 0x00, 0x00, 0x01, 0x01, 0x61, 0x01, 0x02, 0x32, 0x62, 0x00, 0x00, 0x00, 0x00, 0x00, 0xbc, 0xac,
    0x21, 0x00};

// &a 0 [2|4] (a choice of numbers, one drawn a lap)
const std::vector<uint8_t> CHOICE = {
    0x43, 0x45, 0x4c, 0x42, 0x03, 0x02, 0x00, 0x01, 0x01, 0x61, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0xbc, 0xac, 0x06, 0x2e, 0x14,
    0x30, 0x07};

// Words no parser here knows, which the piece spells (bytecode version 3): an attribute, and a word
//   &v s=saw loop=100 wobble=3
//   &l step=1 0
//   &o map=sample [&l * &v]
const std::vector<uint8_t> UNKNOWN = {
    0x43, 0x45, 0x4c, 0x42, 0x03, 0x01, 0x00, 0x03, 0x01, 0x76, 0x01, 0x6c, 0x01, 0x6f, 0x01, 0x06, 0x77, 0x6f, 0x62, 0x62,
    0x6c, 0x65, 0x00, 0x00, 0x00, 0x00, 0x00, 0xbc, 0x5a, 0xe8, 0x56, 0xa3, 0x64, 0x22, 0x00, 0x2f, 0x01, 0xbd, 0x55, 0xad,
    0x2c, 0x01, 0xbe, 0x54, 0xdb, 0x06, 0xbd, 0x8b, 0x3c, 0x07};

//   &v s=saw loop=100
//   &l jiggle step=1 0
//   &o map=sample [&l * &v]
const std::vector<uint8_t> UNKNOWN_WORD = {
    0x43, 0x45, 0x4c, 0x42, 0x03, 0x01, 0x00, 0x03, 0x01, 0x76, 0x01, 0x6c, 0x01, 0x6f, 0x01, 0x06, 0x6a, 0x69, 0x67, 0x67,
    0x6c, 0x65, 0x00, 0x00, 0x00, 0x00, 0x00, 0xbc, 0x5a, 0xe8, 0x56, 0x23, 0x64, 0x01, 0xbd, 0xa1, 0x00, 0x55, 0xad, 0x2c,
    0x01, 0xbe, 0x54, 0xdb, 0x06, 0xbd, 0x8b, 0x3c, 0x07};

bool parse(const std::vector<uint8_t>& bytes, bytecode::Bytecode& b, Parser& p) {
  return b.read(bytes.data(), bytes.size()) && p.parse(b);
}

}  // namespace

void setUp() {}
void tearDown() {}

void test_a_voice_its_lambda_and_its_envelope() {
  bytecode::Bytecode b;
  Parser p;
  TEST_ASSERT_TRUE(parse(KICK, b, p));
  TEST_ASSERT_EQUAL(3, p.cells.size());
  const Cell& bd = p.cells[0];
  TEST_ASSERT_EQUAL_STRING("bd", bd.name.c_str());
  TEST_ASSERT_EQUAL(36, bd.drumNote);
  TEST_ASSERT_TRUE(bd.blank);
  TEST_ASSERT_TRUE(bd.hasStep && bd.step.whole && bd.step.kind == Step::Env);
  TEST_ASSERT_EQUAL_STRING("G1", bd.step.name.c_str());
  TEST_ASSERT_EQUAL_STRING("sine", bd.param("s")->text.c_str());
  TEST_ASSERT_NULL(bd.param("note"));
  TEST_ASSERT_TRUE(bd.hasEnv);
  TEST_ASSERT_EQUAL_STRING("a", bd.env.name.c_str());
  const ParamCell* pitch = bd.paramCell("pitch");
  TEST_ASSERT_NOT_NULL(pitch);
  TEST_ASSERT_TRUE(pitch->hasRange && pitch->lo == 0 && pitch->hi == 24);
  TEST_ASSERT_EQUAL(1, pitch->factors.size());
  // the unnamed cell, named by its line and the column of its '(' as cells names it, after its line's cell
  TEST_ASSERT_EQUAL_STRING("\xCE\xBB" "1_42", pitch->factors[0].name.c_str());
  const Cell& lambda = p.cells[1];
  TEST_ASSERT_EQUAL_STRING(pitch->factors[0].name.c_str(), lambda.name.c_str());
  TEST_ASSERT_TRUE(lambda.isLambda);
  TEST_ASSERT_EQUAL_STRING("map=adsr 0 .05 0 0", lambda.lambda.c_str());
  TEST_ASSERT_EQUAL_STRING("adsr", lambda.map.c_str());
  TEST_ASSERT_EQUAL(4, lambda.braid.size());
  TEST_ASSERT_TRUE(lambda.braid[1].value == 0.05);
}

void test_an_envelope_by_its_slots() {
  bytecode::Bytecode b;
  Parser p;
  TEST_ASSERT_TRUE(parse(KICK, b, p));
  const Cell& a = p.cells[2];
  TEST_ASSERT_EQUAL_STRING("a", a.name.c_str());
  TEST_ASSERT_EQUAL_STRING("adsr", a.map.c_str());
  TEST_ASSERT_EQUAL(4, a.braid.size());
  const double want[] = {.01, .2, 0, .05};
  for (int i = 0; i < 4; i++) TEST_ASSERT_TRUE(a.braid[i].value == want[i]);
  TEST_ASSERT_EQUAL(0, a.params.size());  // the slots are its braid, not parameters
}

void test_profile_1s_forms() {
  bytecode::Bytecode b;
  Parser p;
  TEST_ASSERT_TRUE_MESSAGE(parse(STEPPED, b, p), p.error().c_str());
  TEST_ASSERT_EQUAL(6, p.cells.size());  // a b c, c's key, d e
  const Cell& a = p.cells[0];
  TEST_ASSERT_EQUAL(4, a.braid.size());  // meter("*-+-"): 0 2 1 2, a beat a step
  TEST_ASSERT_TRUE(a.braid[1].value == 2 && a.braid[2].value == 1 && a.perBeat == 1 && a.laps == 2);
  TEST_ASSERT_TRUE(a.step.kind == Step::Driven && a.step.driver.name == "b");
  const Cell& c = p.cells[2];
  const Cell& key = p.cells[3];
  TEST_ASSERT_TRUE(c.scan && c.hasOver && c.over.name == key.name);
  const double steps[7] = {2, 1, 2, 2, 1, 2, 2};  // even(7, 12, 2): the major scale's intervals
  for (int i = 0; i < 7; i++) TEST_ASSERT_TRUE(c.scanSteps[i] == steps[i]);
  TEST_ASSERT_EQUAL_STRING("key:\xCE\xBB" "3_3", key.name.c_str());
  TEST_ASSERT_TRUE(key.hasShift && key.shift == 2);  // D
  const Cell& d = p.cells[4];
  TEST_ASSERT_TRUE(d.step.kind == Step::Tap && d.step.name == "pulse" && d.step.ratio == 2);
  TEST_ASSERT_EQUAL(6, d.braid.size());
  TEST_ASSERT_TRUE(d.braid[0].kind == Atom::Chord && d.braid[0].alters[2] == 1 && d.braid[0].elongate == 2);
  TEST_ASSERT_TRUE(d.braid[1].repeat == 2 && d.braid[2].value == 3 && d.braid[2].elongate == 2);  // 3 _ is 3@2
  TEST_ASSERT_TRUE(d.braid[4].kind == Atom::Cellref && d.braid[4].pick.kind == Pick::Slice && d.braid[4].pick.step == -1 && !d.braid[4].pick.hasFrom);
  TEST_ASSERT_TRUE(d.braid[5].hasLevel && d.braid[5].level == 0.5);
  const Atom& mix = p.cells[5].braid[0];
  TEST_ASSERT_EQUAL(2, mix.terms.size());
  TEST_ASSERT_TRUE(mix.terms[0].kind == Expr::Sum && mix.terms[0].items[1].kind == Expr::Prod && mix.terms[0].items[1].items[1].value == -0.3);
  TEST_ASSERT_TRUE(mix.terms[1].kind == Expr::Cellref && mix.terms[1].ref.name == "b");
}

void test_refuses_a_form_past_what_it_reads() {
  bytecode::Bytecode b;
  Parser p;
  TEST_ASSERT_FALSE(parse(FLAT, b, p));
  TEST_ASSERT_TRUE(p.error().find("line 1") != std::string::npos);
  TEST_ASSERT_TRUE(p.error().find("2b") != std::string::npos);
}

// A word of a later cells is refused where it stands, by its name
void test_an_unknown_word_is_refused_by_its_name() {
  bytecode::Bytecode b;
  Parser p;
  TEST_ASSERT_FALSE(parse(UNKNOWN, b, p));
  TEST_ASSERT_TRUE_MESSAGE(p.error().find("line 1") != std::string::npos && p.error().find("wobble") != std::string::npos, p.error().c_str());
  TEST_ASSERT_FALSE(parse(UNKNOWN_WORD, b, p));
  TEST_ASSERT_TRUE_MESSAGE(p.error().find("line 2") != std::string::npos && p.error().find("jiggle") != std::string::npos, p.error().c_str());
}

void test_a_choice_of_cells() {
  bytecode::Bytecode b;
  Parser p;
  TEST_ASSERT_TRUE_MESSAGE(parse(CELL_CHOICE, b, p), p.error().c_str());
  const Atom& c = p.cells[0].braid[1];
  TEST_ASSERT_TRUE(c.kind == Atom::Seq && c.choose && !c.alt && c.layers.size() == 2);
  TEST_ASSERT_TRUE(c.layers[0][0].kind == Atom::Cellref && c.layers[0][0].ref.name == "b" && c.layers[1][0].ref.name == "c");
}

void test_a_choice_of_numbers() {
  bytecode::Bytecode b;
  Parser p;
  TEST_ASSERT_TRUE_MESSAGE(parse(CHOICE, b, p), p.error().c_str());
  const Atom& c = p.cells[0].braid[1];
  TEST_ASSERT_TRUE(c.kind == Atom::Choice && c.notes.size() == 2 && c.notes[0] == 2 && c.notes[1] == 4);
}

void test_numbers_written_as_javascript_writes_them() {
  // (the keys cells draws chance and noise on: a tie rounds up, where printf rounds it to even)
  TEST_ASSERT_EQUAL_STRING("1.898438", toFixed(1.8984375, 6).c_str());
  TEST_ASSERT_EQUAL_STRING("-1.898438", toFixed(-1.8984375, 6).c_str());
  TEST_ASSERT_EQUAL_STRING("0.000000", toFixed(-0.0, 6).c_str());
  TEST_ASSERT_EQUAL_STRING("1.000000", toFixed(0.9999995, 6).c_str());
  TEST_ASSERT_EQUAL_STRING("10", toFixed(9.5, 0).c_str());
  TEST_ASSERT_EQUAL_STRING("0.333333", toFixed(1 / 3.0, 6).c_str());
  TEST_ASSERT_EQUAL_STRING("-12.67", toFixed(-38 / 3.0, 2).c_str());
  TEST_ASSERT_EQUAL_STRING("-0.000000", toFixed(-1e-9, 6).c_str());
  TEST_ASSERT_EQUAL_STRING("1000000000000000.00", toFixed(1e15, 2).c_str());
}

int main() {
  UNITY_BEGIN();
  RUN_TEST(test_a_voice_its_lambda_and_its_envelope);
  RUN_TEST(test_an_envelope_by_its_slots);
  RUN_TEST(test_profile_1s_forms);
  RUN_TEST(test_refuses_a_form_past_what_it_reads);
  RUN_TEST(test_an_unknown_word_is_refused_by_its_name);
  RUN_TEST(test_a_choice_of_cells);
  RUN_TEST(test_a_choice_of_numbers);
  RUN_TEST(test_numbers_written_as_javascript_writes_them);
  return UNITY_END();
}
