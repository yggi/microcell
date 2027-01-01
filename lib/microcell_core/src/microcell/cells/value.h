#pragma once
// A slider of a piece (cells' `free(value, low..high)`) set in the piece's bytecode: its value in the table of controls
// and where the body plays it, every other byte as it was. What comes out is what cells' encoder makes of the piece with
// that number written (the test holds it to that), so a device builds its instrument or its processor again from it.
// steps.h writes a sequencer's braids the same way. Pure.
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <string>
#include <utility>
#include <vector>

#include "bytecode.h"

namespace mc::cells::value {

namespace detail {
inline void varint(std::vector<uint8_t>& to, uint64_t n) {
  for (; n >= 0x80; n >>= 7) to.push_back(static_cast<uint8_t>(n | 0x80));
  to.push_back(static_cast<uint8_t>(n));
}
// A number left free: its value's tokens, and its range
struct Free {
  size_t from = 0, to = 0;  // the bytes its value is written in
  double value = 0, lo = 0, hi = 0;
};
// At `free(` in token `t`: value, low..high; false where it is another form
inline bool readFree(const bytecode::Bytecode& b, size_t t, Free& f) {
  using bytecode::Op;
  using bytecode::Token;
  const auto number = [&](size_t& k, double& v) {
    const bool minus = k < b.tokens.size() && b.tokens[k].op == Op::Neg;
    if (minus) ++k;
    if (k >= b.tokens.size() || b.tokens[k].kind != Token::Number) return false;
    v = b.tokens[k++].value * (minus ? -1 : 1);
    return true;
  };
  size_t k = t + 2;
  if (k >= b.tokens.size() || b.tokens[t + 1].op != Op::CallOpen) return false;
  f.from = b.tokens[k].at;
  if (!number(k, f.value) || k + 1 >= b.tokens.size()) return false;
  f.to = b.tokens[k].at;
  ++k;  // (the comma)
  if (!number(k, f.lo)) return false;
  ++k;  // (the dots)
  return number(k, f.hi);
}
}  // namespace detail

// Control `at` of the piece set to `v`, to three decimals and inside its range; empty where that can't be written
inline std::vector<uint8_t> set(const uint8_t* code, size_t size, size_t at, double v) {
  using namespace bytecode;
  Bytecode b;
  if (!b.read(code, size) || at >= b.controls.size()) return {};
  const Control& c = b.controls[at];
  if (c.kind != Control::Number && c.kind != Control::Choice) return {};
  const auto cellOf = [](const Control& x) { const std::string a = x.address.str(); return a.substr(0, a.find('/')); };
  const std::string cell = cellOf(c);
  const auto same = [](double x, double y) { return std::fabs(x - y) < 1e-6 * (1 + std::fabs(y)); };
  // (two alike on one line: told apart by their order)
  int nth = 0;
  for (size_t k = 0; k < at; ++k)
    nth += cellOf(b.controls[k]) == cell && same(b.controls[k].value, c.value) && same(b.controls[k].lo, c.lo) && same(b.controls[k].hi, c.hi);

  detail::Free f;
  bool starts = true, here = false, found = false;
  for (size_t t = 0; t + 2 < b.tokens.size() && !found; ++t) {
    const Token& x = b.tokens[t];
    if (starts) here = x.kind == Token::Name && b.names[x.index] == cell.c_str();
    starts = x.op == Op::Line;
    if (!here || (x.kind != Token::Word && x.kind != Token::PoolWord) || b.spell(x) != "free" || !detail::readFree(b, t, f)) continue;
    found = same(f.value, c.value) && same(f.lo, c.lo) && same(f.hi, c.hi) && nth-- == 0;
  }
  if (!found) return {};

  v = v < c.lo ? c.lo : v > c.hi ? c.hi : v;
  const int64_t k = std::llround(v * 1000);  // (64 bits: a board's long has 32)
  const int digits = k % 1000 == 0 ? 0 : k % 100 == 0 ? 1 : k % 10 == 0 ? 2 : 3;
  int64_t mantissa = k;
  for (int d = digits; d < 3; ++d) mantissa /= 10;
  std::vector<uint8_t> table{static_cast<uint8_t>(digits)}, body;
  detail::varint(table, (static_cast<uint64_t>(mantissa) << 1) ^ static_cast<uint64_t>(mantissa >> 63));
  if (mantissa < 0) body.push_back(Op::Neg);
  const uint64_t n = static_cast<uint64_t>(std::llabs(mantissa));
  if (digits) body.push_back(static_cast<uint8_t>(Op::Decimal + digits - 1)), detail::varint(body, n);
  else if (n < static_cast<uint64_t>(Op::ShortName - Op::SmallInt)) body.push_back(static_cast<uint8_t>(Op::SmallInt + n));
  else body.push_back(Op::Int), detail::varint(body, n);

  std::vector<uint8_t> out(code, code + c.valueAt);
  out.reserve(size + 8);
  out.insert(out.end(), table.begin(), table.end());
  out.insert(out.end(), code + c.valueEnd, code + f.from);
  out.insert(out.end(), body.begin(), body.end());
  out.insert(out.end(), code + f.to, code + size);
  return out;
}

}  // namespace mc::cells::value
