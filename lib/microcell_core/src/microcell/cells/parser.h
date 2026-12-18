// The core grammar's parser on a bytecode's tokens (yggi/microcell#62): each line of a core becomes a Cell, as cells'
// parser reads it (`parse(core).cells`). Profile 0's forms, an instrument played by hand: a voice's wave or noise, its
// rate (`loop=`), its envelope and pitch cells, its parameters (a number, a word, a range moved by cells, a time driven
// by a cell), an envelope's or a style's slots, a note= and oneshot=, unnamed cells `&( … )`, and braids of numbers,
// rests and mixes. A form it doesn't read yet is refused, naming it and its line, never guessed.
//
// The tokens come decoded (bytecode.h): no number is parsed from text here. Each token's column is counted from its
// spelling only to name an unnamed cell as cells does (`λ<line>_<column>`).
//
// Written from yggi/cells src/engine/parser/ @ v0.37.2 (index.ts parse, cell.ts parseBody/readParam/readMoving,
// values.ts parseStep/rateChain, scanner.ts lambda, braid.ts); cells is MIT.
#pragma once

#include <cmath>
#include <cstdint>
#include <string>
#include <utility>
#include <vector>

#include "bytecode.h"

namespace mc::cells {

// A cell named where it is read: `&env`, `&style[bite]` (a slot of a style or an envelope).
struct Ref {
  std::string name;
  std::string slot;
};

// A parameter moved by cells: `lpf=60..3000 * &cutoff`, or one cell, `lpf=&sweep`; `s=tri..square * &x` blends to `to`.
struct ParamCell {
  bool hasRange = false;
  double lo = 0, hi = 0;
  std::vector<Ref> factors;
  std::string to;
};

// A cell's clock: a rate (`loop=440`, `step=2`), a note named as an envelope (`loop=G1`), or driven by a cell.
struct Step {
  enum Kind : uint8_t { Rate, Env, Driven };
  bool whole = false;  // loop= (a lap), not step=
  Kind kind = Rate;
  double perSecond = 0;
  std::string name;  // Env
  Ref driver;        // Driven
  double ratio = 1;  // Driven
};

// A parameter's value as written: a number or a word (`s=saw`, `range=E1..G3`).
struct Value {
  bool isNumber = false;
  double number = 0;
  std::string text;
};

// A factor of a mix's product: a cell or a number.
struct Factor {
  bool isRef = false;
  Ref ref;
  double value = 0;
};

// A step of a braid: a number, a rest, or a mix of products (`[&a * .5, &b * .2]`).
struct Atom {
  enum Kind : uint8_t { Note, Rest, Mix };
  Kind kind = Note;
  double value = 0;
  std::vector<std::vector<Factor>> exprs;
};

struct Cell {
  std::string name;
  bool oneshot = false;
  int drumNote = -1;
  bool off = false, edge = false, hold = false;
  bool hasStep = false;
  Step step;
  bool hasEnv = false, hasPitch = false;
  Ref env, pitch;
  std::string map;  // "" none, "adsr", "style", "lin", "amp", "sample", …
  bool hasSeed = false;
  long seed = 0;
  std::vector<std::pair<std::string, Value>> params;
  std::vector<std::pair<std::string, ParamCell>> paramCells;
  std::vector<std::pair<std::string, Step>> paramClocks;
  bool blank = true;  // no braid
  std::vector<Atom> braid;
  bool isLambda = false;
  std::string lambda;  // an unnamed cell's body as written

  const Value* param(const std::string& key) const {
    for (const auto& [k, v] : params)
      if (k == key) return &v;
    return nullptr;
  }
  const ParamCell* paramCell(const std::string& key) const {
    for (const auto& [k, v] : paramCells)
      if (k == key) return &v;
    return nullptr;
  }
};

class Parser {
 public:
  // Parses every line of `b` into `cells` (each line's cell, then its unnamed cells). False and `error()` where a line
  // holds a form this parser doesn't read.
  bool parse(const bytecode::Bytecode& b) {
    b_ = &b;
    cells.clear();
    error_.clear();
    lines();
    for (const Line& l : lines_) {
      if (!ok()) break;
      line(l);
    }
    return ok();
  }

  const std::string& error() const { return error_; }
  std::vector<Cell> cells;

 private:
  using Token = bytecode::Token;

  // A token of a logical line, where it starts in the line's text, and its spelling.
  struct At {
    const Token* t;
    int col;
    std::string spelled;
  };
  struct Line {
    int number;  // the first physical line's, from 1
    std::string text;
    std::vector<At> tokens;
  };

  // The logical lines: a line ending in + * , or [ goes on in the next (index.ts), joined by a space.
  void lines() {
    lines_.clear();
    Line cur{1, "", {}};
    int physical = 1;
    bool carry = false;
    auto ends = [&]() {
      size_t e = cur.text.find_last_not_of(' ');
      if (e == std::string::npos) return false;
      char c = cur.text[e];
      return c == '+' || c == '*' || c == ',' || c == '[';
    };
    auto close = [&]() {
      if (ends()) {
        carry = true;
        cur.text += ' ';
        return;
      }
      lines_.push_back(cur);
      cur = Line{physical, "", {}};
      carry = false;
    };
    for (const Token& t : b_->tokens) {
      if (t.kind == Token::Layout && t.op == bytecode::Op::Line) {
        physical++;
        close();
        if (!carry) cur.number = physical;
        continue;
      }
      std::string sp = b_->spell(t);
      if (t.kind != Token::Layout) cur.tokens.push_back({&t, static_cast<int>(cur.text.size()), sp});
      cur.text += sp;
      if (t.spaced) cur.text += ' ';
    }
    lines_.push_back(cur);
  }

  bool ok() const { return error_.empty(); }
  void fail(const std::string& why) {
    if (error_.empty()) error_ = "line " + std::to_string(line_ ? line_->number : 0) + ": " + why;
  }

  // ---- the cursor over a line's tokens

  const At* peek(size_t k = 0) const { return i_ + k < end_ ? &line_->tokens[i_ + k] : nullptr; }
  bool done() const { return i_ >= end_; }
  bool isMark(const At* a, const char* m) const { return a && a->t->kind == Token::Mark && a->spelled == m; }
  bool isWord(const At* a, const char* w) const { return a && (a->t->kind == Token::Word || a->t->kind == Token::PoolWord) && a->spelled == w; }
  bool isNumber(const At* a) const { return a && a->t->kind == Token::Number; }
  // Two tokens written together, no space between (`60..3000`, `&style[bite]`).
  bool touching(const At* a, const At* b) const { return a && b && a->col + static_cast<int>(a->spelled.size()) == b->col; }

  // `key=`: a key the dictionary holds, or a word written against an `=` (`attack=`, which the dictionary lacks).
  bool key(std::string* k) {
    const At* a = peek();
    if (a && a->t->kind == Token::Key) {
      *k = bytecode::WORD[a->t->index];
      i_++;
      return true;
    }
    if (a && (a->t->kind == Token::Word || a->t->kind == Token::PoolWord) && isMark(peek(1), "=") && touching(a, peek(1))) {
      *k = a->spelled;
      i_ += 2;
      return true;
    }
    return false;
  }

  // A number, with a `-` before it.
  bool number(double* v) {
    const At* a = peek();
    if (isMark(a, "-") && isNumber(peek(1)) && touching(a, peek(1))) {
      *v = -peek(1)->t->value;
      i_ += 2;
      return true;
    }
    if (isNumber(a)) {
      *v = a->t->value;
      i_++;
      return true;
    }
    return false;
  }

  // `&name` or `&name[slot]`, or an unnamed cell `&( … )`.
  bool ref(Ref* r) {
    const At* a = peek();
    if (a && a->t->kind == Token::Char && a->spelled == "&" && isMark(peek(1), "(")) {
      r->name = lambda();
      return ok();
    }
    if (!a || a->t->kind != Token::Name) return false;
    r->name = a->spelled.substr(1);
    i_++;
    if (isMark(peek(), "[") && touching(a, peek())) {
      const At* slot = peek(1);
      if (!slot || !isMark(peek(2), "]")) { fail("a pick of a cell, &" + r->name + "[…], is profile 2"); return false; }
      if (slot->t->kind != Token::Word && slot->t->kind != Token::PoolWord) { fail("a pick of a cell, &" + r->name + "[…], is profile 2"); return false; }
      r->slot = slot->spelled;
      i_ += 3;
    }
    return true;
  }

  // `&( … )`: an unnamed cell, its body read as a line's, named λ<line>_<column of its '('> (scanner.ts lambda).
  std::string lambda() {
    const At* open = peek(1);
    size_t start = i_ + 2;
    int depth = 0;
    size_t close = 0;
    for (size_t k = i_ + 1; k < end_; k++) {
      const At& a = line_->tokens[k];
      if (a.t->kind == Token::Mark && a.spelled == "(") depth++;
      else if (a.t->kind == Token::Mark && a.spelled == ")" && --depth == 0) { close = k; break; }
    }
    if (!close) { fail("')' to close &( … )"); return ""; }
    std::string name = "\xCE\xBB" + std::to_string(line_->number) + "_" + std::to_string(open->col);
    // its body as written, trimmed
    int from = open->col + 1, to = line_->tokens[close].col;
    std::string body = line_->text.substr(from, to - from);
    size_t a = body.find_first_not_of(' '), z = body.find_last_not_of(' ');
    body = a == std::string::npos ? "" : body.substr(a, z - a + 1);
    size_t saveEnd = end_;
    i_ = start;
    end_ = close;
    Cell c;
    c.name = name;
    c.isLambda = true;
    c.lambda = body;
    bodyOf(c);
    i_ = close + 1;
    end_ = saveEnd;
    if (ok()) lambdas_.push_back(c);
    return name;
  }

  // ---- a line

  void line(const Line& l) {
    line_ = &l;
    i_ = 0;
    end_ = l.tokens.size();
    lambdas_.clear();
    if (done()) return;
    // a from line (decision 065): a signature, or the cells of a fragment the library holds (cells#1201)
    for (const At& a : l.tokens)
      if (a.t->kind == Token::Word && a.spelled == "from") return;
    const At* head = peek();
    if (!head || head->t->kind != Token::Name) { fail("a line declares a cell: &name …"); return; }
    Cell c;
    c.name = head->spelled.substr(1);
    i_++;
    bodyOf(c);
    if (!ok()) return;
    cells.push_back(c);
    for (const Cell& x : lambdas_) cells.push_back(x);
  }

  static bool among(const std::string& w, std::initializer_list<const char*> ws) {
    for (const char* x : ws)
      if (w == x) return true;
    return false;
  }

  // parseBody: a cell's attributes and its braid.
  void bodyOf(Cell& c) {
    std::vector<std::pair<std::string, double>> adsr;  // an envelope's slots by name, as their values
    std::vector<std::pair<std::string, double>> axes;  // a style's axes by name
    bool ramp = false;
    while (ok() && !done()) {
      const At* a = peek();
      std::string key;
      if (this->key(&key)) {
        if (among(key, {"attack", "decay", "sustain", "release"})) {
          param(c, key);
          // (in the slots' order once read: a number as written, a moving one at its range's first end)
          const ParamCell* pc = c.paramCell(key);
          const Value* v = c.param(key);
          adsr.emplace_back(key, pc ? (pc->hasRange ? pc->lo : 0) : v && v->isNumber ? v->number : 0);
          continue;
        }
        if (among(key, {"sync", "harm", "bite", "mood"})) {
          double v;
          if (!number(&v)) { fail(key + "= a moving axis is profile 2"); return; }
          axes.emplace_back(key, v);
          continue;
        }
        attribute(c, key);
        continue;
      }
      if (a->t->kind == Token::Word && (a->spelled == "ramp" || a->spelled == "hold" || a->spelled == "edge" || a->spelled == "off")) {
        if (a->spelled == "ramp") ramp = true;
        else if (a->spelled == "hold") c.hold = true;
        else if (a->spelled == "edge") c.edge = true;
        else c.off = true;
        i_++;
        continue;
      }
      step(c);
    }
    if (!ok()) return;
    if (!axes.empty()) {
      static const char* AXES[] = {"sync", "harm", "bite", "mood"};
      for (const char* name : AXES)
        for (const auto& [k, v] : axes)
          if (k == name) { Atom at; at.value = v; c.braid.push_back(at); c.blank = false; }
    }
    if (!adsr.empty()) {
      static const char* SLOTS[] = {"attack", "decay", "sustain", "release"};
      for (const char* name : SLOTS)
        for (const auto& [k, v] : adsr)
          if (k == name) {
            Atom at;
            at.value = v;
            c.braid.push_back(at);
            c.blank = false;
            for (size_t p = 0; p < c.params.size(); p++)
              if (c.params[p].first == name) { c.params.erase(c.params.begin() + p); break; }
          }
    }
    // oneshot=1 and note=36: read off the parameters
    for (size_t p = 0; p < c.params.size();) {
      const auto& [k, v] = c.params[p];
      if (k == "oneshot" && v.isNumber) { c.oneshot = v.number == 1; c.params.erase(c.params.begin() + p); }
      else if (k == "note" && v.isNumber) { c.drumNote = static_cast<int>(v.number); c.params.erase(c.params.begin() + p); }
      else p++;
    }
    if (ramp) {
      if (!c.map.empty() && c.map != "amp") { fail("ramp with map=" + c.map); return; }
      c.map = "lin";
    }
  }

  // One attribute after its `key=`.
  void attribute(Cell& c, const std::string& key) {
    if (key == "loop" || key == "step") {
      c.hasStep = true;
      timing(c.step, key == "loop");
      return;
    }
    if (key == "env") {
      if (!ref(&c.env)) { if (ok()) fail("env= takes a cell"); return; }
      c.hasEnv = true;
      return;
    }
    if (key == "pitch") {
      // (a range first is a shape in semitones, a moving parameter; else the pitch stream's cell)
      const At* a = peek();
      if (a && a->t->kind == Token::Name) {
        ref(&c.pitch);
        c.hasPitch = true;
        return;
      }
      if (a && a->t->kind == Token::Char && a->spelled == "&") {
        ref(&c.pitch);
        c.hasPitch = true;
        return;
      }
      param(c, key);
      return;
    }
    if (key == "map") {
      const At* a = peek();
      if (!a || a->t->kind != Token::Word || !among(a->spelled, {"adsr", "style", "lin", "amp", "sample"})) {
        fail("map=" + (a ? a->spelled : std::string()) + " is not profile 0");
        return;
      }
      c.map = a->spelled;
      i_++;
      return;
    }
    if (key == "fm") {
      // the modulator, by name (a word of the cell's parameters, as cells keeps it)
      Ref r;
      if (!ref(&r) || !r.slot.empty()) {
        if (ok()) fail("fm= takes a cell");
        return;
      }
      c.params.emplace_back("fm", Value{false, 0, r.name});
      return;
    }
    if (key == "seed") {
      double v;
      if (!number(&v)) { fail("seed= takes a whole number"); return; }
      c.hasSeed = true;
      c.seed = static_cast<long>(v);
      return;
    }
    if (among(key, {"over", "shift", "stride", "base", "show", "label", "tags", "laps", "helix", "chance", "size", "style", "about",
                    "swing", "bend", "legato", "level", "play", "read", "write", "couple", "excite", "trigger", "velocity", "gate"})) {
      fail(key + "= is not profile 0 yet");
      return;
    }
    param(c, key);
  }

  // parseStep and rateChain, for profile 0's clocks: a rate, a note named as an envelope, a cell.
  void timing(Step& st, bool whole) {
    st.whole = whole;
    const At* a = peek();
    double v;
    if (isNumber(a) && !(peek(1) && touching(a, peek(1)) && (peek(1)->t->kind == Token::PoolWord || peek(1)->t->kind == Token::Word))) {
      number(&v);
      st.kind = Step::Rate;
      st.perSecond = v;
      return;
    }
    if (a && (a->t->kind == Token::PoolWord || a->t->kind == Token::Word) && !a->spelled.empty() && a->spelled[0] >= 'A' && a->spelled[0] <= 'Z') {
      // a note's name, or a constant (`G1`, `C#4`, `SAMPLE_RATE`): its tokens written together
      std::string name = a->spelled;
      i_++;
      while (peek() && touching(&line_->tokens[i_ - 1], peek()) && peek()->t->kind != Token::Mark) { name += peek()->spelled; i_++; }
      if (isMark(peek(), "#") && touching(&line_->tokens[i_ - 1], peek())) {
        name += '#';
        i_++;
        if (peek() && touching(&line_->tokens[i_ - 1], peek())) { name += peek()->spelled; i_++; }
      }
      st.kind = Step::Env;
      st.name = name;
      return;
    }
    if (a && a->t->kind == Token::Name) {
      st.kind = Step::Driven;
      ref(&st.driver);
      while (isMark(peek(), "*") || isMark(peek(), "/")) {
        bool mul = peek()->spelled == "*";
        i_++;
        if (!number(&v) || !(v > 0)) { fail("a positive number after * or /"); return; }
        st.ratio = mul ? st.ratio * v : st.ratio / v;
      }
      if (st.ratio != 1) { fail("a clock's ratio is profile 1"); return; }
      return;
    }
    fail(std::string(whole ? "loop=" : "step=") + (a ? a->spelled : "") + " is not profile 0");
  }

  // readParam: a parameter's value.
  void param(Cell& c, const std::string& key) {
    const At* a = peek();
    if (!a) { fail("Expected a value after " + key + "="); return; }
    // a time driven by a cell: delaytime=&time
    if (a->t->kind == Token::Name && key == "delaytime") {
      Step st;
      st.kind = Step::Driven;
      ref(&st.driver);
      c.paramClocks.emplace_back(key, st);
      return;
    }
    // a blend of two waves: s=tri..square * &x
    if (key == "s" && (a->t->kind == Token::Word || a->t->kind == Token::PoolWord) && isMark(peek(1), "..") && peek(2) &&
        (peek(2)->t->kind == Token::Word || peek(2)->t->kind == Token::PoolWord) && touching(a, peek(1))) {
      ParamCell pc;
      pc.hasRange = true;
      pc.lo = 0;
      pc.hi = 1;
      pc.to = peek(2)->spelled;
      std::string from = a->spelled;
      i_ += 3;
      factors(pc);
      if (pc.factors.empty()) { fail("s=" + from + "..: a blend is moved by cells"); return; }
      c.params.emplace_back("s", Value{false, 0, from});
      c.paramCells.emplace_back("s", pc);
      return;
    }
    // moving: lpf=&sweep, lpf=60..3000 * &a * &b
    {
      size_t save = i_;
      double lo, hi;
      if (number(&lo) && isMark(peek(), "..") && touching(&line_->tokens[i_ - 1], peek())) {
        i_++;
        if (number(&hi)) {
          // (a range alone, no cell, is a word: `range=` takes notes, below; numbers alone, a ranged value, aren't profile 0)
          ParamCell pc;
          pc.hasRange = true;
          pc.lo = lo;
          pc.hi = hi;
          factors(pc);
          if (!pc.factors.empty()) {
            c.paramCells.emplace_back(key, pc);
            return;
          }
        }
      }
      i_ = save;
      if (a->t->kind == Token::Name || (a->t->kind == Token::Char && a->spelled == "&")) {
        ParamCell pc;
        Ref r;
        ref(&r);
        pc.factors.push_back(r);
        c.paramCells.emplace_back(key, pc);
        return;
      }
    }
    // a number, or a word as written (`saw`, `E1..G3`): its tokens written together
    double v;
    size_t save = i_;
    if (number(&v) && (done() || !touching(&line_->tokens[i_ - 1], peek()))) {
      c.params.emplace_back(key, Value{true, v, ""});
      return;
    }
    i_ = save;
    std::string word = peek()->spelled;
    i_++;
    while (peek() && touching(&line_->tokens[i_ - 1], peek()) && (peek()->t->kind != Token::Mark || peek()->spelled == ".." || peek()->spelled == "." || peek()->spelled == "-")) {
      word += peek()->spelled;
      i_++;
    }
    c.params.emplace_back(key, Value{false, 0, word});
  }

  // `* &a * &b` after a range
  void factors(ParamCell& pc) {
    while (isMark(peek(), "*")) {
      i_++;
      Ref r;
      if (!ref(&r)) { if (ok()) fail("a cell after *"); return; }
      pc.factors.push_back(r);
    }
  }

  // A step of the braid: a number, a rest, a mix.
  void step(Cell& c) {
    const At* a = peek();
    double v;
    if (number(&v)) {
      if (peek() && touching(&line_->tokens[i_ - 1], peek()) && peek()->t->kind == Token::Mark) {
        fail("a step's modifier " + peek()->spelled + " is not profile 0");
        return;
      }
      Atom at;
      at.value = v;
      c.braid.push_back(at);
      c.blank = false;
      return;
    }
    if (isMark(a, "~")) {
      i_++;
      Atom at;
      at.kind = Atom::Rest;
      c.braid.push_back(at);
      c.blank = false;
      return;
    }
    if (isMark(a, "[")) {
      // a mix: [&a * .5, &b * .2]
      i_++;
      Atom at;
      at.kind = Atom::Mix;
      std::vector<Factor> expr;
      while (ok() && !done() && !isMark(peek(), "]")) {
        if (isMark(peek(), ",")) { at.exprs.push_back(expr); expr.clear(); i_++; continue; }
        if (isMark(peek(), "*")) { i_++; continue; }
        Factor f;
        if (peek()->t->kind == Token::Name || (peek()->t->kind == Token::Char && peek()->spelled == "&")) {
          f.isRef = true;
          ref(&f.ref);
        } else if (number(&f.value)) {
        } else { fail("a chord or a subsequence, [" + peek()->spelled + " …], is profile 1"); return; }
        expr.push_back(f);
      }
      if (!isMark(peek(), "]")) { fail("']' to close a mix"); return; }
      i_++;
      at.exprs.push_back(expr);
      bool refs = false;
      for (const auto& e : at.exprs)
        for (const auto& f : e) refs = refs || f.isRef;
      if (!refs) { fail("a chord, […] of numbers, is profile 1"); return; }
      c.braid.push_back(at);
      c.blank = false;
      return;
    }
    fail("'" + (a ? a->spelled : std::string()) + "' in a braid is not profile 0");
  }

  const bytecode::Bytecode* b_ = nullptr;
  std::vector<Line> lines_;
  const Line* line_ = nullptr;
  size_t i_ = 0, end_ = 0;
  std::vector<Cell> lambdas_;
  std::string error_;
};

}  // namespace mc::cells
