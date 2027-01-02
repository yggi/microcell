// A cells piece's core as bytecode (yggi/cells decision 139, docs/language/bytecode.md): the reader. It takes the
// bytes cell-universe sends (or a vector of yggi/cells fixtures/native/) and gives the header (version,
// profile, cells version), the instrument table (each head's range as MIDI notes and its oneshot), the piece's
// interface (cells decision 143: its signature's parameters and every control as cells' `controlsOf`
// gives it) and the body as tokens, each number and word already decoded, for the core grammar's parser (yggi/microcell#62).
// `text()` writes the tokens back as the core text, byte for byte, which is how the vectors check this reader.
//
// A piece carries its own words (version 3, cells decision 157): each is looked up once among those the parser knows
// (dictionary.h), and one it doesn't know stays a word of the piece, for the parser to refuse by its name where a line
// uses it. So a piece cored by a later cells plays here as long as it uses no new word.
//
// It refuses another bytecode version and an opcode it lacks, naming the opcode and the byte. Plain C++17, no Arduino; the pools are views into the caller's bytes,
// which must outlive the Bytecode.
//
// Written from yggi/cells src/engine/core/bytecode.ts @ v0.46.0 (decode, read); cells is MIT.
#pragma once

#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>

#include "dictionary.h"

namespace mc::cells::bytecode {

// A run of bytes inside the bytecode: a pool's entry, the cells version, a control's address or unit.
struct View {
  const char* data = nullptr;
  uint32_t size = 0;
  std::string str() const { return std::string(data, size); }
  bool operator==(const char* s) const { return std::strlen(s) == size && std::memcmp(data, s, size) == 0; }
};

// A token of the body. `op` is its opcode as written (a short name or word, a small whole number, a decimal keep
// theirs); `kind` is what it is, for the parser.
struct Token {
  enum Kind : uint8_t { Layout, Mark, Name, Word, Key, PoolWord, PoolKey, Number, Text, Char };
  uint8_t op = 0;
  Kind kind = Layout;
  bool spaced = false;  // one space follows it
  uint32_t index = 0;   // Name: the names pool; Word/Key: the dictionary; PoolWord/PoolKey: the piece's words, one the dictionary lacks; Text: its pool; Number: the numbers pool where spelled; Spaces: the count; Char: the code point
  double value = 0;     // Number: its value
  uint64_t digits = 0;  // Number: a decimal's digits
  uint32_t at = 0;      // its first byte's place in the bytecode
  uint8_t spelling = 0; // Number: 0 a whole number, 1..5 a decimal of that many fractional digits, 6 a double, 7 spelled in the pool
};

struct Instrument {
  uint32_t name = 0;  // into names
  bool hasRange = false;
  int32_t lo = 0, hi = 0;  // MIDI notes
  bool hasOneshot = false;
  double oneshot = 0;
};

// A parameter of the piece's signature: a stand-in a host replaces (&in, &bar) or a panel's knob (&cutoff), with what
// its default's line stands for.
struct Parameter {
  enum Kind : uint8_t { Meter, Level, Notes, Harmony, Value };
  uint32_t name = 0;  // into names
  Kind kind = Meter;
};

// A control a device binds, as cells' `controlsOf` gives it: drawn without parsing the body. Its address is stable
// under edits elsewhere ("arp/param:legato", "steps/braid"); a braid's high is its length in steps.
struct Control {
  enum Kind : uint8_t { Number, Choice, Note, Braid, Text };
  View address;
  Kind kind = Number;
  bool played = false;  // moved while the piece plays, with no compile
  bool whole = false;   // a whole number: a count, an index, a turn
  bool log = false;     // a knob that multiplies as it turns
  double value = 0, lo = 0, hi = 0;
  uint32_t valueAt = 0, valueEnd = 0;  // where its `value` stands in the bytecode, for who writes it anew (steps.h)
  uint32_t highAt = 0, highEnd = 0;    // and its `hi`
  View unit;
  std::vector<View> choices;  // a choice's or a note's names
  View braid;                 // a braid's steps as written
  View text;                  // a text's value
};

class Bytecode {
 public:
  // Reads `bytes`; false and `error()` where it can't.
  bool read(const uint8_t* bytes, size_t size) {
    begin_ = p_ = bytes;
    end_ = bytes + size;
    error_.clear();
    names.clear(); words.clear(); numbers.clear(); texts.clear();
    instruments.clear(); parameters.clear(); controls.clear(); tokens.clear();
    static const uint8_t MAGIC[4] = {'C', 'E', 'L', 'B'};
    for (uint8_t m : MAGIC)
      if (byte() != m) return fail("no CELB at its start");
    version = byte();
    if (ok() && version != VERSION) return fail("version " + std::to_string(version) + ", this reader reads " + std::to_string(VERSION));
    profile = byte();
    cells = view();
    for (std::vector<View>* pool : {&names, &words, &numbers, &texts}) {
      uint64_t n = varint();
      for (uint64_t k = 0; k < n && ok(); k++) pool->push_back(view());
    }
    known_.clear();
    for (const View& w : words) known_.push_back(wordIndex(w));
    for (uint64_t n = varint(); n > 0 && ok(); n--) {
      Instrument e;
      e.name = static_cast<uint32_t>(varint());
      uint8_t flags = byte();
      if ((e.hasRange = flags & 1)) {
        e.lo = static_cast<int32_t>(zigzag());
        e.hi = static_cast<int32_t>(zigzag());
      }
      if ((e.hasOneshot = flags & 2)) e.oneshot = number();
      instruments.push_back(e);
    }
    for (uint64_t n = varint(); n > 0 && ok(); n--) {
      Parameter e;
      e.name = static_cast<uint32_t>(varint());
      const uint8_t kind = byte();
      if (ok() && kind > Parameter::Value) return fail("a parameter of a kind this reader doesn't know (" + std::to_string(kind) + ")");
      e.kind = static_cast<Parameter::Kind>(kind);
      parameters.push_back(e);
    }
    for (uint64_t n = varint(); n > 0 && ok(); n--) {
      Control c;
      c.address = view();
      const uint8_t kind = byte();
      if (ok() && kind > Control::Text) return fail("control " + c.address.str() + " is of a kind this reader doesn't know (" + std::to_string(kind) + ")");
      c.kind = static_cast<Control::Kind>(kind);
      const uint8_t flags = byte();
      c.played = flags & 1;
      c.whole = flags & 2;
      c.log = flags & 4;
      c.valueAt = static_cast<uint32_t>(p_ - begin_);
      c.value = number();
      c.valueEnd = static_cast<uint32_t>(p_ - begin_);
      c.lo = number();
      c.highAt = static_cast<uint32_t>(p_ - begin_);
      c.hi = number();
      c.highEnd = static_cast<uint32_t>(p_ - begin_);
      c.unit = view();
      if (c.kind == Control::Choice || c.kind == Control::Note)
        for (uint64_t k = varint(); k > 0 && ok(); k--) c.choices.push_back(view());
      else if (c.kind == Control::Braid) c.braid = view();
      else if (c.kind == Control::Text) c.text = view();
      controls.push_back(std::move(c));
    }
    while (ok() && p_ < end_) body();
    return ok();
  }

  const std::string& error() const { return error_; }

  // The core text the tokens spell, byte for byte (cells' `decode`).
  std::string text() const {
    std::string out;
    for (const Token& t : tokens) {
      out += spell(t);
      if (t.spaced) out += ' ';
    }
    return out;
  }

  // One token as the core text spells it, without the space after it.
  std::string spell(const Token& t) const {
    std::string out;
    char buf[40];
    switch (t.kind) {
      case Token::Layout:
        if (t.op == Op::Line) out += '\n';
        else out.append(t.index, ' ');
        break;
      case Token::Mark: out += MARK[t.op - Op::ShiftGrid]; break;
      case Token::Name: out += '&'; out.append(names[t.index].data, names[t.index].size); break;
      case Token::Word: out += WORD[t.index]; break;
      case Token::Key: out += WORD[t.index]; out += '='; break;
      case Token::PoolWord: out.append(words[t.index].data, words[t.index].size); break;
      case Token::PoolKey: out.append(words[t.index].data, words[t.index].size); out += '='; break;
      case Token::Text: out += '"'; out.append(texts[t.index].data, texts[t.index].size); out += '"'; break;
      case Token::Char: appendUtf8(out, t.index); break;
      case Token::Number:
        if (t.spelling == 7) out.append(numbers[t.index].data, numbers[t.index].size);
        else if (t.spelling == 0 && t.value >= 0 && t.value < 1e9) out += std::to_string(static_cast<uint32_t>(t.value));  // (printf takes 0.1 ms for a double on an S3)
        else if (t.spelling == 0) { std::snprintf(buf, sizeof buf, "%.0f", t.value); out += buf; }
        else if (t.spelling <= 5) out += decimalText(t.digits, t.spelling);
        else out += jsNumber(t.value);
        break;
    }
    return out;
  }

  // A double as JavaScript's String(x) spells it: the shortest digits that read back as x, plain from 1e-6 to 1e21.
  static std::string jsNumber(double x) {
    if (x == 0) return "0";
    char buf[40];
    int precision = 1;
    for (; precision <= 17; precision++) {
      std::snprintf(buf, sizeof buf, "%.*e", precision - 1, x);
      if (std::strtod(buf, nullptr) == x) break;
    }
    std::string s = buf;
    bool negative = s[0] == '-';
    if (negative) s.erase(0, 1);
    size_t e = s.find('e');
    int exponent = std::atoi(s.c_str() + e + 1);
    std::string digits;
    for (size_t i = 0; i < e; i++)
      if (s[i] != '.') digits += s[i];
    while (digits.size() > 1 && digits.back() == '0') digits.pop_back();
    int n = exponent + 1;  // the decimal point's place in the digits
    int k = static_cast<int>(digits.size());
    std::string out;
    if (k <= n && n <= 21) out = digits + std::string(n - k, '0');
    else if (0 < n && n <= 21) out = digits.substr(0, n) + "." + digits.substr(n);
    else if (-6 < n && n <= 0) out = "0." + std::string(-n, '0') + digits;
    else {
      out = digits.substr(0, 1);
      if (k > 1) out += "." + digits.substr(1);
      out += (n - 1 >= 0 ? "e+" : "e-") + std::to_string(std::abs(n - 1));
    }
    return negative ? "-" + out : out;
  }

  uint8_t version = 0;
  uint8_t profile = 0;
  View cells;
  std::vector<View> names, words, numbers, texts;
  std::vector<Instrument> instruments;
  std::vector<Parameter> parameters;
  std::vector<Control> controls;
  std::vector<Token> tokens;

 private:
  bool ok() const { return error_.empty(); }
  bool fail(const std::string& why) {
    if (error_.empty()) error_ = "bytecode: " + why;
    return false;
  }
  uint8_t byte() {
    if (p_ >= end_) { fail("it ends before its body does"); return 0; }
    return *p_++;
  }
  uint64_t varint() {
    uint64_t n = 0;
    for (int shift = 0; shift < 64 && ok(); shift += 7) {
      uint8_t b = byte();
      n |= static_cast<uint64_t>(b & 0x7f) << shift;
      if (b < 0x80) return n;
    }
    return n;
  }
  int64_t zigzag() {
    uint64_t v = varint();
    return v & 1 ? -static_cast<int64_t>((v + 1) / 2) : static_cast<int64_t>(v / 2);
  }
  View view() {
    uint64_t n = varint();
    if (static_cast<uint64_t>(end_ - p_) < n) { fail("a text runs past its end"); return {}; }
    View v{reinterpret_cast<const char*>(p_), static_cast<uint32_t>(n)};
    p_ += n;
    return v;
  }
  double readDouble() {
    if (end_ - p_ < 8) { fail("a double runs past its end"); return 0; }
    uint64_t bits = 0;
    for (int i = 0; i < 8; i++) bits |= static_cast<uint64_t>(p_[i]) << (8 * i);
    p_ += 8;
    double x;
    std::memcpy(&x, &bits, 8);
    return x;
  }
  // A table's number: a byte of fractional digits and a zigzag mantissa, or 255 and a double.
  double number() {
    uint8_t k = byte();
    if (k == 255) return readDouble();
    return static_cast<double>(zigzag()) / std::pow(10.0, k);
  }

  // A word of the piece's among those the parser knows, or -1.
  static int wordIndex(const View& w) {
    for (int i = 0; i < WORDS; i++)
      if (w == WORD[i]) return i;
    return -1;
  }

  static int shortWordIndex(int k, bool* key) {
    static int index[SHORT_WORDS];
    static bool keys[SHORT_WORDS];
    static bool built = false;
    if (!built) {
      for (int s = 0; s < SHORT_WORDS; s++) {
        std::string w = SHORT_WORD[s];
        keys[s] = !w.empty() && w.back() == '=';
        if (keys[s]) w.pop_back();
        index[s] = -1;
        for (int i = 0; i < WORDS; i++)
          if (w == WORD[i]) { index[s] = i; break; }
      }
      built = true;
    }
    *key = keys[k];
    return index[k];
  }

  // A decimal's spelling: its digits with the point `k` from the end, no leading 0 (".45", "1.4").
  std::string decimalText(uint64_t digits, int k) const {
    std::string d = std::to_string(digits);
    if (static_cast<int>(d.size()) < k) d = std::string(k - d.size(), '0') + d;
    return d.substr(0, d.size() - k) + "." + d.substr(d.size() - k);
  }

  static void appendUtf8(std::string& out, uint32_t c) {
    if (c < 0x80) out += static_cast<char>(c);
    else if (c < 0x800) { out += static_cast<char>(0xC0 | (c >> 6)); out += static_cast<char>(0x80 | (c & 0x3F)); }
    else if (c < 0x10000) { out += static_cast<char>(0xE0 | (c >> 12)); out += static_cast<char>(0x80 | ((c >> 6) & 0x3F)); out += static_cast<char>(0x80 | (c & 0x3F)); }
    else { out += static_cast<char>(0xF0 | (c >> 18)); out += static_cast<char>(0x80 | ((c >> 12) & 0x3F)); out += static_cast<char>(0x80 | ((c >> 6) & 0x3F)); out += static_cast<char>(0x80 | (c & 0x3F)); }
  }

  void body() {
    const uint8_t* at = p_;
    uint8_t b = byte();
    Token t;
    t.at = static_cast<uint32_t>(at - begin_);
    t.op = b & 0x7f;
    t.spaced = b & 0x80;
    uint8_t op = t.op;
    if (op >= Op::ShortWord && op < Op::Reserved) {
      bool key = false;
      int w = shortWordIndex(op - Op::ShortWord, &key);
      if (w < 0) { fail("a short word the dictionary lacks"); return; }
      t.kind = key ? Token::Key : Token::Word;
      t.index = static_cast<uint32_t>(w);
    } else if (op >= Op::ShortName && op < Op::ShortWord) {
      t.kind = Token::Name;
      t.index = op - Op::ShortName;
    } else if (op >= Op::SmallInt && op < Op::ShortName) {
      t.kind = Token::Number;
      t.value = op - Op::SmallInt;
    } else if (op >= Op::Decimal && op < Op::SmallInt) {
      t.kind = Token::Number;
      t.spelling = static_cast<uint8_t>(op - Op::Decimal + 1);
      t.digits = varint();
      t.value = static_cast<double>(t.digits) / std::pow(10.0, t.spelling);
    } else if (op >= Op::ShiftGrid && op < Op::ShiftGrid + MARKS) {
      t.kind = Token::Mark;
    } else {
      switch (op) {
        case Op::Spaces: t.kind = Token::Layout; t.index = static_cast<uint32_t>(varint()); break;
        case Op::Line: t.kind = Token::Layout; break;
        case Op::Char: t.kind = Token::Char; t.index = static_cast<uint32_t>(varint()); break;
        case Op::Name: t.kind = Token::Name; t.index = static_cast<uint32_t>(varint()); break;
        case Op::Word:
        case Op::Key: {
          const uint64_t w = varint();
          if (w >= words.size()) { fail("an index past its pool"); return; }
          const int known = known_[w];
          if (known >= 0) t.kind = op == Op::Key ? Token::Key : Token::Word, t.index = static_cast<uint32_t>(known);
          else t.kind = op == Op::Key ? Token::PoolKey : Token::PoolWord, t.index = static_cast<uint32_t>(w);
          break;
        }
        case Op::Int: t.kind = Token::Number; t.value = static_cast<double>(varint()); break;
        case Op::Number:
          t.kind = Token::Number; t.spelling = 7; t.index = static_cast<uint32_t>(varint());
          if (t.index < numbers.size()) t.value = std::strtod(numbers[t.index].str().c_str(), nullptr);
          break;
        case Op::Text: t.kind = Token::Text; t.index = static_cast<uint32_t>(varint()); break;
        case Op::Double: t.kind = Token::Number; t.spelling = 6; t.value = readDouble(); break;
        default: {
          char why[96];
          std::snprintf(why, sizeof why, "opcode %u at byte %ld is no form this reader knows", op, static_cast<long>(at - begin_));
          fail(why);
          return;
        }
      }
    }
    if (!ok()) return;
    if ((t.kind == Token::Name && t.index >= names.size()) || (t.kind == Token::Text && t.index >= texts.size()) ||
        (t.kind == Token::Number && t.spelling == 7 && t.index >= numbers.size())) {
      fail("an index past its pool");
      return;
    }
    tokens.push_back(t);
  }

  std::vector<int> known_;  // each of the piece's words in the dictionary, -1 where it lacks it
  const uint8_t* begin_ = nullptr;
  const uint8_t* p_ = nullptr;
  const uint8_t* end_ = nullptr;
  std::string error_;
};

}  // namespace mc::cells::bytecode
