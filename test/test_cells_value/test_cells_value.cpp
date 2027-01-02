// A slider set in a piece's bytecode (cells/value.h), against what cells' encoder makes of the piece with that number
// written. Both are yggi/cells v0.46.0's encodeCore() of
//   &v s=saw loop=C3 env=&e room=free(.2, 0..1) delay=free(.2, 0..1)
//   &e map=adsr .005 .3 .4 free(.4, .02..3)
//   &t step=free(100, 60..200, unit=bpm) 0
//   &s free(0, -24..24)
// with .2 .2 .4 0, and with .25 .25 1.5 -7.
#include <microcell/cells/value.h>
#include <unity.h>

#include <vector>

using mc::cells::value::set;

static const std::vector<uint8_t> BEFORE = {
    67, 69, 76, 66, 3, 2, 0, 4, 1, 118, 1, 101, 1, 116, 1, 115, 1, 2, 67, 51, 0, 0, 0, 0, 5, 12, 118, 47, 112, 97, 114, 97, 109, 58, 114, 111, 111,
    109, 0, 1, 1, 4, 0, 0, 0, 2, 0, 13, 118, 47, 112, 97, 114, 97, 109, 58, 100, 101, 108, 97, 121, 0, 1, 1, 4, 0, 0, 0, 2, 0, 13, 101, 47, 112, 97,
    114, 97, 109, 58, 118, 97, 108, 117, 101, 0, 1, 1, 8, 2, 4, 0, 6, 0, 6, 116, 47, 115, 116, 101, 112, 0, 1, 0, 224, 93, 0, 160, 56, 0, 192, 187, 1,
    3, 98, 112, 109, 13, 115, 47, 112, 97, 114, 97, 109, 58, 118, 97, 108, 117, 101, 0, 1, 0, 0, 0, 47, 0, 48, 0, 188, 90, 232, 86, 161, 0, 88, 189,
    107, 95, 8, 39, 2, 138, 44, 3, 45, 137, 119, 95, 8, 39, 2, 138, 44, 3, 45, 9, 1, 189, 84, 215, 169, 5, 167, 3, 167, 4, 95, 8, 39, 4, 138, 40, 2,
    3, 47, 9, 1, 190, 85, 95, 8, 35, 100, 138, 35, 60, 3, 35, 200, 1, 138, 97, 108, 137, 44, 1, 191, 95, 8, 44, 138, 13, 35, 24, 3, 35, 24, 9,
};
static const std::vector<uint8_t> AFTER = {
    67, 69, 76, 66, 3, 2, 0, 4, 1, 118, 1, 101, 1, 116, 1, 115, 1, 2, 67, 51, 0, 0, 0, 0, 5, 12, 118, 47, 112, 97, 114, 97, 109, 58, 114, 111, 111,
    109, 0, 1, 2, 50, 0, 0, 0, 2, 0, 13, 118, 47, 112, 97, 114, 97, 109, 58, 100, 101, 108, 97, 121, 0, 1, 2, 50, 0, 0, 0, 2, 0, 13, 101, 47, 112, 97,
    114, 97, 109, 58, 118, 97, 108, 117, 101, 0, 1, 1, 30, 2, 4, 0, 6, 0, 6, 116, 47, 115, 116, 101, 112, 0, 1, 0, 224, 93, 0, 160, 56, 0, 192, 187,
    1, 3, 98, 112, 109, 13, 115, 47, 112, 97, 114, 97, 109, 58, 118, 97, 108, 117, 101, 0, 1, 0, 13, 0, 47, 0, 48, 0, 188, 90, 232, 86, 161, 0, 88,
    189, 107, 95, 8, 40, 25, 138, 44, 3, 45, 137, 119, 95, 8, 40, 25, 138, 44, 3, 45, 9, 1, 189, 84, 215, 169, 5, 167, 3, 167, 4, 95, 8, 39, 15, 138,
    40, 2, 3, 47, 9, 1, 190, 85, 95, 8, 35, 100, 138, 35, 60, 3, 35, 200, 1, 138, 97, 108, 137, 44, 1, 191, 95, 8, 13, 51, 138, 13, 35, 24, 3, 35, 24,
    9,
};

void setUp() {}
void tearDown() {}

static std::vector<uint8_t> with(std::vector<uint8_t> code, std::vector<std::pair<size_t, double>> values) {
  for (const auto& [at, v] : values) {
    code = set(code.data(), code.size(), at, v);
    TEST_ASSERT_FALSE_MESSAGE(code.empty(), "not written");
  }
  return code;
}

void test_it_writes_what_cells_writes() {
  TEST_ASSERT_TRUE(with(BEFORE, {{0, .25}, {1, .25}, {2, 1.5}, {4, -7}}) == AFTER);
  TEST_ASSERT_TRUE(with(AFTER, {{4, 0}, {2, .4}, {1, .2}, {0, .2}}) == BEFORE);
}

void test_two_alike_on_one_line_are_told_apart() {
  mc::cells::bytecode::Bytecode b;
  const std::vector<uint8_t> one = with(BEFORE, {{1, .75}});
  TEST_ASSERT_TRUE(b.read(one.data(), one.size()));
  TEST_ASSERT_EQUAL_FLOAT(.2, b.controls[0].value);
  TEST_ASSERT_EQUAL_FLOAT(.75, b.controls[1].value);
  TEST_ASSERT_TRUE(b.text().find("room=free(.2, 0..1) delay=free(.75, 0..1)") != std::string::npos);
}

void test_it_stays_in_its_range_and_refuses_what_it_cannot_write() {
  mc::cells::bytecode::Bytecode b;
  const std::vector<uint8_t> most = with(BEFORE, {{2, 99}});
  TEST_ASSERT_TRUE(b.read(most.data(), most.size()));
  TEST_ASSERT_EQUAL_FLOAT(3, b.controls[2].value);
  TEST_ASSERT_TRUE(set(BEFORE.data(), BEFORE.size(), 9, 1).empty());  // no such control
  TEST_ASSERT_TRUE(set(BEFORE.data(), BEFORE.size(), 3, 1).empty());  // a tempo: its table counts an hour, its body a minute
  TEST_ASSERT_TRUE(set(BEFORE.data(), 20, 0, 1).empty());             // cut short
}

int main() {
  UNITY_BEGIN();
  RUN_TEST(test_it_writes_what_cells_writes);
  RUN_TEST(test_two_alike_on_one_line_are_told_apart);
  RUN_TEST(test_it_stays_in_its_range_and_refuses_what_it_cannot_write);
  return UNITY_END();
}
