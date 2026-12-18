// The cells bytecode reader (yggi/cells decision 139, yggi/microcell#62). Every vector of yggi/cells is read by
// tools/cells_vectors/run.sh; these are two cores written out by cells' `encode` at v0.37.2, and the refusals.
#include <unity.h>
#include <string>
#include <vector>
#include <microcell/cells/bytecode.h>

using namespace mc::cells::bytecode;

namespace {

const char* BASS_TEXT =
    "&bass s=saw loop=65.40639132514966 range=E1..G3 lpf=60..3000 * &cutoff lpq=1..12 * &res env=&a\n&cutoff .4\n&a map=adsr .005 .2 .7 .05";
const std::vector<uint8_t> BASS = {
    0x43, 0x45, 0x4c, 0x42, 0x01, 0xdd, 0xf9, 0xeb, 0xeb, 0x05, 0x03, 0x00, 0x04, 0x04, 0x62, 0x61, 0x73, 0x73, 0x06, 0x63, 0x75,
    0x74, 0x6f, 0x66, 0x66, 0x03, 0x72, 0x65, 0x73, 0x01, 0x61, 0x02, 0x02, 0x45, 0x31, 0x02, 0x47, 0x33, 0x00, 0x00, 0x01, 0x00,
    0x01, 0x38, 0x6e, 0x00, 0xbd, 0x58, 0xf0, 0x5a, 0xa7, 0x56, 0xb9, 0xc2, 0x50, 0x02, 0x5a, 0x50, 0x40, 0x7e, 0x23, 0x00, 0x03,
    0xa3, 0x01, 0x66, 0x24, 0x3c, 0x03, 0xa4, 0xb8, 0x17, 0x8b, 0xbe, 0x76, 0x2e, 0x03, 0xb9, 0x8b, 0xbf, 0x59, 0x40, 0x01, 0xbe,
    0x28, 0x04, 0x01, 0xc0, 0x56, 0xd7, 0xaa, 0x05, 0xa8, 0x02, 0xa8, 0x07, 0x29, 0x05};

const char* FREE_TEXT = "&a step=free(0.4, 0.2..0.8, unit=bpm) 0 ~ 4";
const std::vector<uint8_t> FREE = {
    0x43, 0x45, 0x4c, 0x42, 0x01, 0xdd, 0xf9, 0xeb, 0xeb, 0x05, 0x02, 0x00, 0x01, 0x01, 0x61, 0x00, 0x00, 0x00, 0x00, 0x01, 0x00,
    0x01, 0x08, 0x01, 0x04, 0x01, 0x10, 0x03, 0x62, 0x70, 0x6d, 0xbd, 0x55, 0x6d, 0x08, 0x27, 0x9a, 0x99, 0x99, 0x99, 0x99, 0x99,
    0xd9, 0x3f, 0x8a, 0x27, 0x9a, 0x99, 0x99, 0x99, 0x99, 0x99, 0xc9, 0x3f, 0x03, 0x27, 0x9a, 0x99, 0x99, 0x99, 0x99, 0x99, 0xe9,
    0x3f, 0x8a, 0x73, 0x74, 0x89, 0xad, 0x99, 0x31};

}  // namespace

void setUp() {}
void tearDown() {}

void test_reads_back_its_core() {
  Bytecode b;
  TEST_ASSERT_TRUE(b.read(BASS.data(), BASS.size()));
  TEST_ASSERT_EQUAL_STRING(BASS_TEXT, b.text().c_str());
  TEST_ASSERT_TRUE(b.read(FREE.data(), FREE.size()));
  TEST_ASSERT_EQUAL_STRING(FREE_TEXT, b.text().c_str());
}

void test_header_and_instrument_table() {
  Bytecode b;
  TEST_ASSERT_TRUE(b.read(BASS.data(), BASS.size()));
  TEST_ASSERT_EQUAL(1, b.version);
  TEST_ASSERT_EQUAL_HEX32(DICTIONARY_HASH, b.dictionary);
  TEST_ASSERT_EQUAL(1, b.instruments.size());
  const Instrument& bass = b.instruments[0];
  TEST_ASSERT_TRUE(b.names[bass.name] == "bass");
  TEST_ASSERT_TRUE(bass.hasRange);
  TEST_ASSERT_EQUAL(28, bass.lo);  // E1
  TEST_ASSERT_EQUAL(55, bass.hi);  // G3
  TEST_ASSERT_FALSE(bass.hasOneshot);
}

void test_free_table() {
  Bytecode b;
  TEST_ASSERT_TRUE(b.read(FREE.data(), FREE.size()));
  TEST_ASSERT_EQUAL(1, b.frees.size());
  TEST_ASSERT_TRUE(b.names[b.frees[0].name] == "a");
  TEST_ASSERT_TRUE(b.frees[0].value == 0.4);
  TEST_ASSERT_TRUE(b.frees[0].lo == 0.2);
  TEST_ASSERT_TRUE(b.frees[0].hi == 0.8);
  TEST_ASSERT_TRUE(b.frees[0].unit == "bpm");
}

void test_tokens_decoded() {
  Bytecode b;
  TEST_ASSERT_TRUE(b.read(BASS.data(), BASS.size()));
  // &bass, then s= (a short key), then saw (a word)
  TEST_ASSERT_EQUAL(Token::Name, b.tokens[0].kind);
  TEST_ASSERT_EQUAL(Token::Key, b.tokens[1].kind);
  TEST_ASSERT_EQUAL_STRING("s", WORD[b.tokens[1].index]);
  TEST_ASSERT_EQUAL(Token::Word, b.tokens[2].kind);
  TEST_ASSERT_EQUAL_STRING("saw", WORD[b.tokens[2].index]);
  // loop=65.40639132514966 a double, read as its value
  TEST_ASSERT_EQUAL(Token::Number, b.tokens[4].kind);
  TEST_ASSERT_TRUE(b.tokens[4].value == 65.40639132514966);
  // the last token, .05, a decimal of two digits
  const Token& last = b.tokens.back();
  TEST_ASSERT_EQUAL(Token::Number, last.kind);
  TEST_ASSERT_EQUAL(2, last.spelling);
  TEST_ASSERT_TRUE(last.value == 0.05);
}

void test_refuses_what_it_cannot_read() {
  Bytecode b;
  std::vector<uint8_t> unknown = BASS;
  unknown.push_back(Op::Reserved);
  TEST_ASSERT_FALSE(b.read(unknown.data(), unknown.size()));
  TEST_ASSERT_EQUAL_STRING("bytecode: opcode 127 at byte 98 is no form this reader knows", b.error().c_str());
  std::vector<uint8_t> version = BASS;
  version[4] = 9;
  TEST_ASSERT_FALSE(b.read(version.data(), version.size()));
  TEST_ASSERT_EQUAL_STRING("bytecode: version 9, this reader reads 1", b.error().c_str());
  std::vector<uint8_t> dictionary = BASS;
  dictionary[5] ^= 1;
  TEST_ASSERT_FALSE(b.read(dictionary.data(), dictionary.size()));
  TEST_ASSERT_NOT_NULL(std::strstr(b.error().c_str(), "dictionary"));
  TEST_ASSERT_FALSE(b.read(BASS.data(), 40));
  const uint8_t junk[4] = {0, 1, 2, 3};
  TEST_ASSERT_FALSE(b.read(junk, 4));
  TEST_ASSERT_EQUAL_STRING("bytecode: no CELB at its start", b.error().c_str());
}

void test_numbers_as_javascript_spells_them() {
  TEST_ASSERT_EQUAL_STRING("65.40639132514966", Bytecode::jsNumber(65.40639132514966).c_str());
  TEST_ASSERT_EQUAL_STRING("0.1", Bytecode::jsNumber(0.1).c_str());
  TEST_ASSERT_EQUAL_STRING("1e-7", Bytecode::jsNumber(1e-7).c_str());
  TEST_ASSERT_EQUAL_STRING("0.000001", Bytecode::jsNumber(1e-6).c_str());
  TEST_ASSERT_EQUAL_STRING("1e+21", Bytecode::jsNumber(1e21).c_str());
  TEST_ASSERT_EQUAL_STRING("123456789012345680000", Bytecode::jsNumber(123456789012345680000.0).c_str());
  TEST_ASSERT_EQUAL_STRING("-2.5", Bytecode::jsNumber(-2.5).c_str());
}

int main() {
  UNITY_BEGIN();
  RUN_TEST(test_reads_back_its_core);
  RUN_TEST(test_header_and_instrument_table);
  RUN_TEST(test_free_table);
  RUN_TEST(test_tokens_decoded);
  RUN_TEST(test_refuses_what_it_cannot_read);
  RUN_TEST(test_numbers_as_javascript_spells_them);
  return UNITY_END();
}
