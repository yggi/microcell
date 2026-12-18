// The core grammar's parser on bytecode (yggi/microcell#62). Every vector of yggi/cells is parsed and its tree compared
// with cells' own by tools/cells_vectors/run.sh; these are two cores written out by cells' `encode` at v0.37.2.
#include <unity.h>
#include <string>
#include <vector>
#include <microcell/cells/parser.h>

using namespace mc::cells;

namespace {

// &bd note=36 s=sine loop=G1 pitch=0..24 * &(map=adsr 0 .05 0 0) env=&a
// &a map=adsr attack=.01 decay=.2 sustain=0 release=.05
const std::vector<uint8_t> KICK = {
    0x43, 0x45, 0x4c, 0x42, 0x01, 0xdd, 0xf9, 0xeb, 0xeb, 0x05, 0x03, 0x00, 0x02, 0x02, 0x62, 0x64, 0x01, 0x61, 0x05, 0x02, 0x47,
    0x31, 0x06, 0x61, 0x74, 0x74, 0x61, 0x63, 0x6b, 0x05, 0x64, 0x65, 0x63, 0x61, 0x79, 0x07, 0x73, 0x75, 0x73, 0x74, 0x61, 0x69,
    0x6e, 0x07, 0x72, 0x65, 0x6c, 0x65, 0x61, 0x73, 0x65, 0x00, 0x00, 0x00, 0x00, 0xbd, 0x62, 0xa4, 0x24, 0x58, 0xe5, 0x5a, 0xa3,
    0x00, 0x71, 0x2d, 0x03, 0xa4, 0x18, 0x8b, 0x1f, 0x26, 0x08, 0x56, 0xd7, 0xad, 0xa9, 0x05, 0xad, 0x2d, 0x89, 0x59, 0x3e, 0x01,
    0xbe, 0x56, 0xd7, 0x23, 0x01, 0x1b, 0xa9, 0x01, 0x23, 0x02, 0x1b, 0xa8, 0x02, 0x23, 0x03, 0x1b, 0xad, 0x23, 0x04, 0x1b, 0x29,
    0x05};

// &a 0 2!2 4 (a step repeated: profile 1)
const std::vector<uint8_t> REPEAT = {
    0x43, 0x45, 0x4c, 0x42, 0x01, 0xdd, 0xf9, 0xeb, 0xeb, 0x05, 0x01, 0x00, 0x01, 0x01, 0x61, 0x00, 0x00, 0x00, 0x00, 0x00, 0xbd,
    0xad, 0x2f, 0x10, 0xaf, 0x31};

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

void test_refuses_a_form_past_profile_0() {
  bytecode::Bytecode b;
  Parser p;
  TEST_ASSERT_FALSE(parse(REPEAT, b, p));
  TEST_ASSERT_TRUE(p.error().find("line 1") != std::string::npos);
  TEST_ASSERT_TRUE(p.error().find("!") != std::string::npos);
}

int main() {
  UNITY_BEGIN();
  RUN_TEST(test_a_voice_its_lambda_and_its_envelope);
  RUN_TEST(test_an_envelope_by_its_slots);
  RUN_TEST(test_refuses_a_form_past_profile_0);
  return UNITY_END();
}
