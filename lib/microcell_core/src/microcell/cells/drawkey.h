// What a draw is keyed on (cells' decision 031, amended by yggi/cells#481): what its cell plays, not its name. microcell
// needs this where no seed= is written: for the steps of a line left to chance or a choice (plan.h drawSeed), and for the
// place in the noise a noise voice's grain is thrown from (`noisePlaces`). A cell's key hashes its seed, its steps flattened, its sound's
// parameters, and its envelope's key in turn. A text renamed or respelled keeps its noise where it was.
//
// Read here by itself for the cells a noise voice is made of: a voice with no braid (it holds its grid, 0 to 11), or a
// braid of plain numbers (an adsr cell); any other form returns false, and the voice stays refused. Over a piece being
// laid, every cell's steps come from the planner that flattens them (plan.h keyRows).
//
// Written from yggi/cells src/engine/drawkey.ts (hashOf, drawKeyOf) and noise.ts (noisePlaces) @ v0.38.0; cells is MIT.
#pragma once

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <functional>
#include <map>
#include <set>
#include <string>
#include <utility>
#include <vector>

#include "parser.h"

namespace mc::cells::drawkey {

// cyrb53, written in base 36 (drawkey.ts hashOf). Each byte is one UTF-16 unit, which holds for ASCII text.
inline std::string hashOf(const std::string& text) {
  uint32_t h1 = 0xdeadbeef, h2 = 0x41c6ce57;
  for (unsigned char ch : text) {
    h1 = (h1 ^ ch) * 2654435761u;
    h2 = (h2 ^ ch) * 1597334677u;
  }
  h1 = ((h1 ^ (h1 >> 16)) * 2246822507u) ^ ((h2 ^ (h2 >> 13)) * 3266489909u);
  h2 = ((h2 ^ (h2 >> 16)) * 2246822507u) ^ ((h1 ^ (h1 >> 13)) * 3266489909u);
  uint64_t n = static_cast<uint64_t>(h2) * (1ull << 21) + (h1 >> 11);
  if (!n) return "0";
  std::string out;
  while (n) {
    const int d = static_cast<int>(n % 36);
    out.insert(out.begin(), static_cast<char>(d < 10 ? '0' + d : 'a' + d - 10));
    n /= 36;
  }
  return out;
}

// A number in [0, 1) from a text, the same text the same number (realize.ts chanceOf: cyrb53 over 2^53).
inline double chanceOf(const std::string& text) {
  uint32_t h1 = 0xdeadbeef, h2 = 0x41c6ce57;
  for (unsigned char ch : text) {
    h1 = (h1 ^ ch) * 2654435761u;
    h2 = (h2 ^ ch) * 1597334677u;
  }
  h1 = ((h1 ^ (h1 >> 16)) * 2246822507u) ^ ((h2 ^ (h2 >> 13)) * 3266489909u);
  h2 = ((h2 ^ (h2 >> 16)) * 2246822507u) ^ ((h1 ^ (h1 >> 13)) * 3266489909u);
  return static_cast<double>(static_cast<uint64_t>(h2) * (1ull << 21) + (h1 >> 11)) / 9007199254740992.0;
}

// A whole number as JavaScript writes it in base 36 (Number.prototype.toString(36)).
inline std::string base36(uint64_t n) {
  if (!n) return "0";
  std::string out;
  for (; n; n /= 36) {
    const int d = static_cast<int>(n % 36);
    out.insert(out.begin(), static_cast<char>(d < 10 ? '0' + d : 'a' + d - 10));
  }
  return out;
}

// A number a text writes with few digits, as nearly all are: `digits` over 10^`places`, the fewest places it has. False for
// any other. (Two decimals of up to 15 digits are never the same double, so what is found is its shortest writing.)
// printf and strtod take some 0.1 ms each for a double on an S3, and a pattern's key holds hundreds.
inline bool plain(double x, uint32_t* digits, int* places) {
  static constexpr double TENS[] = {1, 10, 100, 1000, 10000};
  x = std::fabs(x);
  if (!(x < 100000)) return false;
  for (int k = 0; k < 5; k++) {
    const double scaled = x * TENS[k];
    const uint32_t m = static_cast<uint32_t>(scaled + .5);
    if (k ? m / TENS[k] == x : m == x) return *digits = m, *places = k, true;
  }
  return false;
}

// A number as JavaScript writes it (Number.prototype.toString): the shortest digits that read back as it.
inline std::string jsNumber(double x) {
  if (x == 0) return "0";
  uint32_t whole;
  int places;
  if (plain(x, &whole, &places)) {
    char text[16];
    char* at = text + sizeof text;
    for (int k = 0; whole || k <= places; whole /= 10) {
      *--at = static_cast<char>('0' + whole % 10);
      if (++k == places) *--at = '.';
    }
    if (x < 0) *--at = '-';
    return std::string(at, text + sizeof text);
  }
  if (std::isnan(x)) return "null";
  std::string sign = x < 0 ? "-" : "";
  x = std::fabs(x);
  char buf[40];
  int p = 1;
  for (; p <= 17; p++) {
    std::snprintf(buf, sizeof buf, "%.*e", p - 1, x);
    if (std::strtod(buf, nullptr) == x) break;
  }
  // digits and exponent from d.ddde±x
  std::string digits;
  const char* s = buf;
  for (; *s && *s != 'e'; s++)
    if (*s != '.') digits += *s;
  const int e = std::atoi(s + 1);
  while (digits.size() > 1 && digits.back() == '0') digits.pop_back();
  const int k = static_cast<int>(digits.size()), n = e + 1;
  if (k <= n && n <= 21) return sign + digits + std::string(static_cast<size_t>(n - k), '0');
  if (0 < n && n <= 21) return sign + digits.substr(0, static_cast<size_t>(n)) + "." + digits.substr(static_cast<size_t>(n));
  if (-6 < n && n <= 0) return sign + "0." + std::string(static_cast<size_t>(-n), '0') + digits;
  std::string m = digits.substr(0, 1) + (k > 1 ? "." + digits.substr(1) : "");
  return sign + m + "e" + (n - 1 >= 0 ? "+" : "-") + std::to_string(std::abs(n - 1));
}

// A number to 9 significant digits, as the key reads it (so a sum in another order keys alike).
inline double nine(double x) {
  uint32_t digits;
  int places;
  if (plain(x, &digits, &places) && digits < 1000000000u) return x;
  char buf[40];
  std::snprintf(buf, sizeof buf, "%.8e", x);
  return std::strtod(buf, nullptr);
}

inline std::string jsString(const std::string& s) {
  std::string out = "\"";
  for (char c : s) {
    if (c == '"' || c == '\\') out += '\\';
    out += c;
  }
  return out + "\"";
}

class Keys {
 public:
  explicit Keys(const std::vector<Cell>& cells) {
    for (const Cell& c : cells) cells_[c.name] = &c;
  }
  // The same over a piece being laid, its steps as `lines` flattens them (plan.h keyRows): the rows of a cell's key and its
  // length, each cell a step reads an amount from asked of `of`; false where it holds a form not read.
  using Of = std::function<bool(const std::string& cell, std::string* key)>;
  using Lines = std::function<bool(const Cell& cell, const Of& of, std::string* rows, double* length)>;
  Keys(const std::map<std::string, const Cell*>& cells, Lines lines) : cells_(cells), lines_(std::move(lines)) {}

  // The cell's draw key (drawKeyOf). False where it holds a form read nowhere here.
  bool key(const std::string& name, std::string* out) {
    std::set<std::string> seen;
    return keyOf(name, seen, out);
  }

 private:
  bool keyOf(const std::string& name, const std::set<std::string>& seen, std::string* out) {
    if (auto m = memo_.find(name); m != memo_.end()) return *out = m->second, true;
    auto it = cells_.find(name);
    if (it == cells_.end()) return *out = name, true;
    const Cell& c = *it->second;
    if (c.hasSeed) return *out = base36(c.seed), true;
    if (seen.count(name)) return *out = "\xe2\x86\xba", false;  // (a cycle: '↺', two UTF-16 units apart in cells; not read)
    std::set<std::string> inner = seen;
    inner.insert(name);
    if (c.timed || (c.hasOver && !lines_)) return false;
    if (c.hasStep && (c.blank || c.scan)) return false;
    std::string steps = "[";
    double length = 0;
    if (lines_ && !c.blank) {
      if (!lines_(c, [&](const std::string& n, std::string* k) { return keyOf(n, inner, k); }, &steps, &length)) return false;
    } else if (c.hasOver || !plainRows(c, inner, &steps, &length)) return false;
    // its sound's parameters, sorted as localeCompare sorts plain keys, a cell named by one read as its key
    static const std::set<std::string> CELL_PARAMS = {"fm", "couple", "excite", "bend", "write", "play", "read"};
    static const std::set<std::string> NOT_HEARD = {"label", "show", "size", "about", "tags", "range", "part", "role", "chance"};
    std::vector<std::pair<std::string, std::string>> params;
    for (const auto& [k, v] : c.params) {
      if (NOT_HEARD.count(k)) continue;
      std::string w;
      if (v.isNumber) w = jsNumber(v.number);
      else if (CELL_PARAMS.count(k)) {
        std::string inner_key;
        if (!keyOf(v.text, inner, &inner_key)) return false;
        w = jsString(inner_key);
      } else w = jsString(v.text);
      params.emplace_back(k, w);
    }
    // (a line's share, kept apart from its parameters here; one read from a cell is no number of its own)
    if (c.hasLegato && !c.legatoMoves) params.emplace_back("legato", jsNumber(c.legato));
    std::sort(params.begin(), params.end(), [](const auto& a, const auto& b) { return locale(a.first, b.first); });
    std::string ps = "[";
    for (size_t k = 0; k < params.size(); k++) ps += (k ? ",[" : "[") + jsString(params[k].first) + "," + params[k].second + "]";
    ps += "]";
    std::string env = "null";
    if (c.hasEnv) {
      std::string e;
      if (!keyOf(c.env.name, inner, &e)) return false;
      env = jsString(e);
    }
    *out = hashOf("[" + jsNumber(static_cast<double>(c.seed)) + "," + jsNumber(length) + "," + steps + "," + ps + "," + env + "]");
    memo_[name] = *out;  // (whatever led here: a cell that comes round to itself has no key, nor has any on the way)
    return true;
  }

  // Its steps, read here: a voice of no braid holds its grid, 0 to 11; a braid of plain numbers, a step each (of a line, a
  // chord a row a note, a rest none; a chance and a count read from a cell by that cell's key, decision 143).
  bool plainRows(const Cell& c, const std::set<std::string>& inner, std::string* out, double* total) {
    std::string& steps = *out;
    size_t length = 0;
    const auto row = [&](double value, int len, const std::string& chance, const std::string& reads) {
      steps += std::string(steps.size() > 1 ? "," : "") + "[" + std::to_string(length) + "," + std::to_string(len) + "," + jsNumber(nine(value)) + "," + chance + ",null,null,null" + reads + "]";
    };
    if (c.blank)
      for (; length < 12; length++) row(static_cast<double>(length), 1, "null", "");
    else
      for (const Atom& a : c.braid) {
        if ((a.kind != Atom::Note && a.kind != Atom::Chord && a.kind != Atom::Rest) || a.subdivide != 1 || a.hasLevel) return false;
        std::string chance = "null", reads;
        if (a.chancy) {
          const bool by = std::isnan(a.chance) && !a.bareBy.empty();
          chance = by ? "0" : jsNumber(std::isnan(a.chance) ? a.bare : a.chance);
          std::string k;
          if (by && !keyOf(a.bareBy, inner, &k)) return false;
          if (by) reads += ",[[[" + jsString(k) + "],0.5]]";
        }
        if (!a.countBy.empty()) {
          std::string k;
          if (!keyOf(a.countBy, inner, &k)) return false;
          reads += ",[[" + jsString(k) + ",0,1]]";
        }
        for (int r = 0; r < a.repeat; r++) {
          if (a.kind == Atom::Note) {
            if (a.pitched) return false;
            row(a.value + a.alter, a.elongate, chance, reads);
          } else if (a.kind == Atom::Chord)
            for (size_t j = 0; j < a.notes.size(); j++) {
              if (a.pitchedNotes[j]) return false;
              row(a.notes[j] + a.alters[j], a.elongate, chance, reads);
            }
          length += static_cast<size_t>(a.elongate);
        }
      }
    steps += "]";
    *total = static_cast<double>(length);
    return true;
  }

  // localeCompare on plain ASCII keys: letters alike whatever their case, then the lower case first
  static bool locale(const std::string& a, const std::string& b) {
    for (size_t i = 0; i < a.size() && i < b.size(); i++) {
      const char x = static_cast<char>(std::tolower(static_cast<unsigned char>(a[i]))), y = static_cast<char>(std::tolower(static_cast<unsigned char>(b[i])));
      if (x != y) return x < y;
    }
    if (a.size() != b.size()) return a.size() < b.size();
    for (size_t i = 0; i < a.size(); i++)
      if (a[i] != b[i]) return std::islower(static_cast<unsigned char>(a[i])) != 0;
    return false;
  }

  static std::string base36(long n) {
    if (n == 0) return "0";
    const bool neg = n < 0;
    unsigned long u = neg ? static_cast<unsigned long>(-n) : static_cast<unsigned long>(n);
    std::string s;
    while (u) {
      const int d = static_cast<int>(u % 36);
      s.insert(s.begin(), static_cast<char>(d < 10 ? '0' + d : 'a' + d - 10));
      u /= 36;
    }
    return neg ? "-" + s : s;
  }

  std::map<std::string, const Cell*> cells_;
  std::map<std::string, std::string> memo_;
  Lines lines_;
};

// Each noise voice that writes no seed=, and the place its grains are thrown from: `noise#<its key>`, or where an
// earlier one keys alike, `noise#<hash of key|k>` (noise.ts noisePlaces). A voice whose key isn't read here is left out.
inline std::map<std::string, std::string> noisePlaces(const std::vector<Cell>& cells) {
  Keys keys(cells);
  std::map<std::string, int> taken;
  std::map<std::string, std::string> out;
  for (const Cell& c : cells) {
    const Value* s = c.param("s");
    if (!s || s->isNumber || (s->text != "white" && s->text != "pink" && s->text != "brown") || c.hasSeed) continue;
    std::string h;
    const bool read = keys.key(c.name, &h);
    const int k = taken[h]++;
    if (read) out[c.name] = "noise#" + (k ? hashOf(h + "|" + std::to_string(k)) : h);
  }
  return out;
}

}  // namespace mc::cells::drawkey
