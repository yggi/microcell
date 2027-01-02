#pragma once
// The steps of a sequencer written in cells, read from its bytecode and written back into it, so a device can change a
// pattern itself and play and keep it as the piece it was sent. cells' Sequencer holds each step's notes, velocity,
// gate, chance and strikes in a braid left free (cells decision 143); a device has its core, whose cells have lost their
// names, so each is known by what the piece does with it: the line whose length, chance or strikes other lines give is
// the notes. A piece written in a way steps don't show is refused, and why is said.
//
// Only the free braids are written anew, in the body and among the controls; every other byte stays. What comes out is
// byte for byte what cells' own encoder makes of the same text (the test holds it to that).
//
// The same reading as yggi/cell-universe src/core/cells/sequence.ts @ 7773acd, which draws these steps. Pure.
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>

#include "bytecode.h"
#include "parser.h"

namespace mc::cells::steps {

// steps a Sequence holds: 32 where a device says nothing (protocell's steps), more on one whose lanes carry arpeggios
// that take laps to come round (fifth: 96, a 16-step lane's over six notes)
#ifndef MC_CELLS_STEPS_MOST
#define MC_CELLS_STEPS_MOST 32
#endif
static constexpr int MOST = MC_CELLS_STEPS_MOST;
static constexpr int NOTES_MOST = 6;  // in a step
// A step's locks, in this order: the sound controls a piece's voice reads from lines on its steps' clock (the Sequencer's
// and Lanes' `cc74=&cutoff cc71=&resonance cc91=&send`), each 0 to 1
enum Lock : uint8_t { CUTOFF, RESONANCE, SEND, LOCKS };
inline constexpr const char* LOCK_CC[LOCKS] = {"cc74", "cc71", "cc91"};
static constexpr float UNLOCKED = -1;

struct Step {
  uint8_t count = 0;                // of its notes; 0, a rest
  int8_t notes[NOTES_MOST] = {};    // semitones over the key it is played over, the lowest first
  float velocity = 1;               // 0 to 1
  float gate = .5f;                 // a share of the step; over 1, held into the steps after
  float chance = 0;                 // how often it is left out, 0 never to 1 always
  uint8_t repeats = 1;              // strikes in the step, 1 to 8
  float locks[LOCKS] = {UNLOCKED, UNLOCKED, UNLOCKED};  // a value each, 0 to 1, or none (UNLOCKED)

  bool has(int note) const { return std::find(notes, notes + count, note) != notes + count; }
  // False where it is there already, or the step is full
  bool add(int note) {
    if (count == NOTES_MOST || note < -48 || note > 48 || has(note)) return false;
    int at = count++;
    for (; at > 0 && notes[at - 1] > note; --at) notes[at] = notes[at - 1];
    notes[at] = static_cast<int8_t>(note);
    return true;
  }
  bool take(int note) {
    int8_t* const at = std::find(notes, notes + count, note);
    if (at == notes + count) return false;
    std::copy(at + 1, notes + count, at);
    return --count, true;
  }
};

struct Sequence {
  int size = 0;
  Step steps[MOST];
  double rate = 4;       // steps a beat
  double transpose = 0;  // semitones the whole is moved by at a control of its own
  double swing = .5;     // where the second of two eighths falls, .5 straight to 1 (its bar's `swing`)
  bool locked = false;               // whether its locks are written (a host that has them: fifth); else the piece keeps its own
  float sound[LOCKS] = {.5f, 0, 0};  // what a lock ends at (the track's own cutoff, resonance, send)
};

class Editor {
public:
  // The steps of a piece; false and `error()` where it has none to show. `code` stays the caller's, and is kept no longer
  bool read(const std::vector<uint8_t>& code, Sequence& out) {
    bytecode::Bytecode b;
    Parser p;
    Roles r;
    if (!find(code, b, p, r)) return false;
    size_t n = 1;
    for (const Cell* c : {r.notes, r.gate, r.chance, r.strikes, r.velocity}) n = std::max(n, c ? lengthOf(*c) : 1);
    for (const Cell* c : {r.notes, r.gate, r.chance, r.strikes, r.velocity})
      if (c && n % lengthOf(*c)) return no("its lanes come round at lengths of their own");
    if (n > MOST) return no("it has more steps than there is room for");
    out = Sequence{};
    out.size = static_cast<int>(n);
    std::vector<double> gate, chance, strikes, velocity;
    if (!lane(r.gate, 1, gate) || !lane(r.chance, 0, chance) || !lane(r.strikes, 1, strikes) || !lane(r.velocity, 1, velocity)) return false;
    std::vector<const Atom*> notes;
    std::vector<int> held;
    for (const Atom& a : r.notes->braid)
      for (int k = 0; k < a.repeat; ++k)
        for (int e = 0; e < a.elongate; ++e) notes.push_back(e ? nullptr : &a), held.push_back(e ? 1 : a.elongate);
    for (size_t i = 0; i < n; ++i) {
      Step& s = out.steps[i];
      const Atom* a = notes[i % notes.size()];
      const int at = held[i % held.size()];
      if (a && a->kind == Atom::Note && !s.add(static_cast<int>(std::lround(a->value)))) return no("a note too far from its key");
      if (a && a->kind == Atom::Chord)
        for (double v : a->notes)
          if (!s.has(static_cast<int>(std::lround(v))) && !s.add(static_cast<int>(std::lround(v)))) return no("a chord of more notes than a step holds, or too far from its key");
      s.velocity = static_cast<float>(velocity[i % velocity.size()]);
      s.gate = static_cast<float>(gate[i % gate.size()] * (s.count ? at : 1));
      s.chance = static_cast<float>(chance[i % chance.size()]);
      s.repeats = static_cast<uint8_t>(std::min(8L, std::max(1L, std::lround(strikes[i % strikes.size()]))));
    }
    if (const Cell* d = cell(p, r.notes->step.driver.name); d && d->hasStep && d->step.kind == Step_::Tap) out.rate = d->step.ratio * r.notes->step.ratio;
    for (const Cell& c : p.cells)
      for (const Free& f : c.frees)
        if (f.key == "param" && f.param == "value" && transposes(f.lo, f.hi)) out.transpose = f.value;
    for (const bytecode::Control& c : b.controls)
      if (ends(c.address.str(), "/param:swing")) out.swing = c.value;
    return true;
  }

  // The piece with its steps set, its other controls as they are; empty and `error()` where it can't be
  std::vector<uint8_t> write(const std::vector<uint8_t>& code, const Sequence& s) {
    bytecode::Bytecode b;
    Parser p;
    Roles r;
    if (s.size < 1 || s.size > MOST) return no("it has no steps, or too many"), std::vector<uint8_t>{};
    if (!find(code, b, p, r)) return {};
    std::vector<Splice> splices;
    if (!lane(code, b, r, s, splices) || !locks(code, b, p, {&r}, s, splices) || !numbers(code, b, {&r}, {&s}, s.swing, s.transpose, splices)) return {};
    return spliced(code, splices);
  }

  // A piece of several lines of notes, each its own lane on a clock of its own (cells' Lanes): each written from
  // `lanes` in the order the piece has them, one past them left with a rest, each at the swing its own steps have where
  // its clock takes one; `swing`, a bar's, and every lane's transposition one for all. Empty and `error()` where it can't be
  std::vector<uint8_t> writeLanes(const std::vector<uint8_t>& code, const std::vector<Sequence>& lanes, double swing, double transpose = 0) {
    bytecode::Bytecode b;
    Parser p;
    std::vector<Roles> all;
    if (!findAll(code, b, p, all)) return {};
    if (lanes.size() > all.size()) return no("it has fewer lanes than it is given"), std::vector<uint8_t>{};
    static Sequence rest;  // (a step, a rest)
    if (!rest.size) rest.size = 1;
    std::vector<Splice> splices;
    std::vector<const Roles*> roles;
    std::vector<const Sequence*> of;
    for (size_t k = 0; k < all.size(); ++k) {
      const Sequence& s = k < lanes.size() ? lanes[k] : rest;
      if (s.size < 1 || s.size > MOST) return no("a lane has no steps, or too many"), std::vector<uint8_t>{};
      if (!lane(code, b, all[k], s, splices)) return {};
      roles.push_back(&all[k]), of.push_back(&s);
    }
    if ((!lanes.empty() && !locks(code, b, p, roles, lanes[0], splices)) || !numbers(code, b, roles, of, swing, transpose, splices)) return {};
    return spliced(code, splices);
  }

  // How many lanes a piece has (its lines of notes left free); 0 and `error()` where it has none to show
  int lanesOf(const std::vector<uint8_t>& code) {
    bytecode::Bytecode b;
    Parser p;
    std::vector<Roles> all;
    return findAll(code, b, p, all) ? static_cast<int>(all.size()) : 0;
  }

  const std::string& error() const { return error_; }

private:
  using Step_ = cells::Step;
  // What each of the piece's free braids is to its line of notes; none where the piece has no such lane
  struct Roles {
    const Cell *notes = nullptr, *gate = nullptr, *chance = nullptr, *strikes = nullptr, *velocity = nullptr;
  };
  struct Splice {
    size_t from, to;  // of the bytes as they were
    std::vector<uint8_t> bytes;
  };
  std::string error_;

  // One lane's braids written anew
  bool lane(const std::vector<uint8_t>& code, const bytecode::Bytecode& b, const Roles& r, const Sequence& s, std::vector<Splice>& splices) {
    const std::string hit = r.strikes ? "*&" + r.strikes->name + "?" : "?";
    std::string text;
    for (int i = 0; i < s.size; ++i) {
      const Step& x = s.steps[i];
      if (i) text += ' ';
      if (!x.count) {
        text += '~';
        continue;
      }
      if (x.count > 1) text += '[';
      for (int k = 0; k < x.count; ++k) text += (k ? "," : "") + number(x.notes[k]);
      if (x.count > 1) text += ']';
      text += hit;
    }
    const auto line = [&](const Cell* c, auto&& of) {
      if (!c) return true;
      std::string t;
      for (int i = 0; i < s.size; ++i) t += (i ? " " : "") + number(of(s.steps[i]));
      return put(code, b, c->name, t, s.size, splices);
    };
    return put(code, b, r.notes->name, text, s.size, splices) && line(r.gate, [](const Step& x) { return x.gate; }) && line(r.chance, [](const Step& x) { return x.chance; }) &&
           line(r.strikes, [](const Step& x) { return x.repeats; }) && line(r.velocity, [](const Step& x) { return x.velocity; });
  }

  // The locks' lines, where a voice reads them (`cc74=&cutoff`: a braid left free, its own length), written from `s` where
  // it is `locked`: a step's lock, and the sequence's own value on every other step (as fifth's sequencer puts it back
  // after one; a controller is sent where its value changes, so alike); a line with no lock rests throughout, which sends
  // nothing (cells#1252). A piece with none has nothing written
  bool locks(const std::vector<uint8_t>& code, const bytecode::Bytecode& b, const Parser& p, const std::vector<const Roles*>& lanes, const Sequence& s,
             std::vector<Splice>& splices) {
    const auto aLane = [&](const Cell* c) {
      for (const Roles* r : lanes)
        if (c == r->notes || c == r->gate || c == r->chance || c == r->strikes || c == r->velocity) return true;
      return false;
    };
    const Cell* written[LOCKS] = {};
    for (int k = 0; k < LOCKS && s.locked; ++k) {
      const Cell* at = nullptr;
      for (const Cell& c : p.cells)
        if (const ParamCell* pc = c.paramCell(LOCK_CC[k]); !at && pc && pc->factors.size() == 1) at = cell(p, pc->factors[0].name);
      // (one line two controllers read, or a lane's own, as a piece folded alike before cells v0.44.0 may have them:
      // written once, by the first, and never over a lane's)
      if (!isFree(at) || aLane(at) || std::find(written, written + k, at) != written + k) continue;
      written[k] = at;
      std::string t;
      bool any = false;
      for (int i = 0; i < s.size; ++i) any = any || s.steps[i].locks[k] >= 0;
      for (int i = 0; i < s.size; ++i) {
        const float v = s.steps[i].locks[k];
        t += i ? " " : "";
        if (v >= 0) t += number(std::clamp(v, 0.0f, 1.0f));
        else if (any) t += number(std::clamp(s.sound[k], 0.0f, 1.0f));
        else t += '~';
      }
      if (!put(code, b, at->name, t, s.size, splices)) return false;
    }
    return true;
  }

  // Each lane's rate, where the cell that times its steps has one, the swing, where its bar has one, and the
  // transposition: their values as a host's controls read them and as the body plays them
  bool numbers(const std::vector<uint8_t>& code, const bytecode::Bytecode& b, const std::vector<const Roles*>& roles, const std::vector<const Sequence*>& lanes, double swing, double transpose,
               std::vector<Splice>& splices) {
    for (const bytecode::Control& c : b.controls) {
      const std::string at = c.address.str();
      const Sequence* by = nullptr;
      const Sequence* leans = nullptr;  // (the lane whose own clock swings, cells decision 156: as its steps say; a bar's, as they all do)
      for (size_t k = 0; k < roles.size() && !by; ++k)
        if (const std::string& d = roles[k]->notes->step.driver.name; !d.empty()) {
          if (at == d + "/param:by") by = lanes[k];
          if (at == d + "/param:swing") leans = lanes[k];
        }
      const bool swung = ends(at, "/param:swing");
      const bool moved = ends(at, "/param:value") && transposes(c.lo, c.hi);  // (its transposition, as read() finds it)
      if (!by && !swung && !moved) continue;
      const double v = by ? by->rate : leans ? leans->swing : swung ? swing : transpose;
      if (v < c.lo || v > c.hi) return no("a rate, swing or transposition past what the piece takes");
      if (!number(code, b, c, at.substr(0, at.find('/')), v, splices)) return false;
    }
    return true;
  }

  std::vector<uint8_t> spliced(const std::vector<uint8_t>& code, std::vector<Splice>& splices) {
    std::sort(splices.begin(), splices.end(), [](const Splice& x, const Splice& y) { return x.from < y.from; });
    std::vector<uint8_t> out;
    out.reserve(code.size() + 512);
    size_t at = 0;
    for (const Splice& x : splices) {
      out.insert(out.end(), code.begin() + static_cast<long>(at), code.begin() + static_cast<long>(x.from));
      out.insert(out.end(), x.bytes.begin(), x.bytes.end());
      at = x.to;
    }
    out.insert(out.end(), code.begin() + static_cast<long>(at), code.end());
    return out;
  }

  bool no(const char* why) { return error_ = why, false; }
  static bool ends(const std::string& s, const char* tail) {
    const size_t n = std::strlen(tail);
    return s.size() >= n && s.compare(s.size() - n, n, tail) == 0;
  }

  // A number control's value written anew: in its table, and as the first argument of its `free(` on its cell's line, a
  // swing's the one its `swing=` takes and any other's the first that isn't (a clock of a lane's own has both)
  bool number(const std::vector<uint8_t>& code, const bytecode::Bytecode& b, const bytecode::Control& c, const std::string& name, double v, std::vector<Splice>& out) {
    const long k = std::lround(v * 1000);
    int digits = k % 1000 == 0 ? 0 : k % 100 == 0 ? 1 : k % 10 == 0 ? 2 : 3;
    long mantissa = k;
    for (int d = digits; d < 3; ++d) mantissa /= 10;
    Splice table{c.valueAt, c.valueEnd, {static_cast<uint8_t>(digits)}};
    varint(table.bytes, (static_cast<uint64_t>(mantissa) << 1) ^ static_cast<uint64_t>(mantissa >> 63));
    out.push_back(std::move(table));
    using bytecode::Token;
    const bool swing = ends(c.address.str(), "/param:swing");
    bool starts = true, here = false, swings = false;
    for (size_t t = 0; t + 2 < b.tokens.size(); ++t) {
      const Token& x = b.tokens[t];
      if (starts || x.kind == Token::Key || x.kind == Token::PoolKey) swings = !starts && b.spell(x) == "swing=";
      if (starts) here = x.kind == Token::Name && b.names[x.index] == name.c_str();
      starts = x.op == bytecode::Op::Line;
      if (!here || (x.kind != Token::Word && x.kind != Token::PoolWord) || b.spell(x) != "free" || b.tokens[t + 1].op != bytecode::Op::CallOpen || swings != swing) continue;
      // (a number, or a minus and a number)
      const size_t n = b.tokens[t + 2].op == bytecode::Op::Neg ? t + 3 : t + 2;
      if (n + 1 >= b.tokens.size() || b.tokens[n].kind != Token::Number) break;
      Splice body{b.tokens[t + 2].at, b.tokens[n + 1].at, {}};
      spell(b, number(v), body.bytes);
      out.push_back(std::move(body));
      return true;
    }
    (void)code;
    return no("a number left free isn't in the body");
  }

  static const Cell* cell(const Parser& p, const std::string& name) {
    for (const Cell& c : p.cells)
      if (c.name == name) return &c;
    return nullptr;
  }
  static bool isFree(const Cell* c) {
    return c && c->hasStep && std::any_of(c->frees.begin(), c->frees.end(), [](const Free& f) { return f.key == "braid"; });
  }
  static const std::string* strikesOf(const Cell& c) {
    for (const Atom& a : c.braid)
      if (!a.countBy.empty()) return &a.countBy;
    return nullptr;
  }
  static size_t lengthOf(const Cell& c) {
    size_t n = 0;
    for (const Atom& a : c.braid) n += static_cast<size_t>(a.repeat) * static_cast<size_t>(a.elongate);
    return std::max<size_t>(n, 1);
  }

  bool find(const std::vector<uint8_t>& code, bytecode::Bytecode& b, Parser& p, Roles& r) {
    std::vector<Roles> all;
    if (!findAll(code, b, p, all)) return false;
    if (all.size() > 1) return no("it has more than one line of notes");
    return r = all[0], true;
  }
  // Every line of notes the piece leaves free, in its order, each with its lanes
  bool findAll(const std::vector<uint8_t>& code, bytecode::Bytecode& b, Parser& p, std::vector<Roles>& all) {
    error_.clear();
    if (!b.read(code.data(), code.size()) || !p.parse(b)) return no("it can't be read");
    for (const Cell& c : p.cells)
      if (isFree(&c) && (!c.chanceBy.empty() || c.paramCell("legato") || strikesOf(c))) {
        Roles r;
        r.notes = &c;
        if (!roles(p, r)) return false;
        all.push_back(r);
      }
    return !all.empty() || no("it has no steps left free");
  }
  bool roles(const Parser& p, Roles& r) {
    const Cell& line = *r.notes;
    const std::string* by = strikesOf(line);
    for (const Atom& a : line.braid) {
      const bool plain = a.kind == Atom::Rest || a.kind == Atom::Note || a.kind == Atom::Chord;
      if (!plain || a.subdivide != 1 || !a.chanceBy.empty() || a.alter || a.pitched || a.moved() || std::any_of(a.alters.begin(), a.alters.end(), [](int x) { return x != 0; }) ||
          std::any_of(a.pitchedNotes.begin(), a.pitchedNotes.end(), [](bool x) { return x; }))
        return no("its notes are written in a way steps don't show");
      if (by && !a.countBy.empty() && a.countBy != *by) return no("its steps are struck by more than one count");
    }
    const auto free = [&](const Cell* c) { return isFree(c) ? c : nullptr; };
    if (const ParamCell* g = line.paramCell("legato"); g && g->factors.size() == 1) r.gate = free(cell(p, g->factors[0].name));
    if (!line.chanceBy.empty()) r.chance = stepped(p, cell(p, line.chanceBy));
    if (by) r.strikes = free(cell(p, *by));
    for (const Cell& c : p.cells)
      if (&c != &line && !r.velocity && isFree(&c) && !c.map.empty() && c.step.kind == Step_::Driven && line.step.kind == Step_::Driven && c.step.driver.name == line.step.driver.name) r.velocity = &c;
    return true;
  }

  // The braid left free that gives a line's chances: the cell it reads, or the one in a sum it reads, beside the number that
  // shifts them all (`chance=&n`, `&n [&m - &o]`, cells v0.46.0's Sequencer and Lanes)
  static const Cell* stepped(const Parser& p, const Cell* c) {
    if (!c || isFree(c)) return c;
    for (const Atom& a : c->braid)
      for (const Expr& e : a.terms)
        if (const Cell* x = stepped(p, e)) return x;
    return nullptr;
  }
  static const Cell* stepped(const Parser& p, const Expr& e) {
    if (const Cell* c = e.kind == Expr::Cellref ? cell(p, e.ref.name) : nullptr; isFree(c)) return c;
    for (const Expr& x : e.items)
      if (const Cell* c = stepped(p, x)) return c;
    return nullptr;
  }
  // A piece's transposition by its range: semitones each way. What shifts its chances goes half of 1 each way at most.
  static bool transposes(double lo, double hi) { return lo <= -1 && hi >= 1; }

  bool lane(const Cell* c, double rest, std::vector<double>& out) {
    if (!c) return out.assign(1, rest), true;
    for (const Atom& a : c->braid) {
      if ((a.kind != Atom::Note && a.kind != Atom::Rest) || a.alter || a.elongate != 1 || a.subdivide != 1) return no("a lane is written in a way steps don't show");
      out.insert(out.end(), static_cast<size_t>(a.repeat), a.kind == Atom::Note ? a.value : rest);
    }
    return !out.empty() || no("a lane is empty");
  }

  // A number as a braid holds it: three decimals at most, no zero before the point
  static std::string number(double x) {
    const long k = std::lround(std::fabs(x) * 1000);
    std::string out = x < 0 && k ? "-" : "";
    if (k / 1000 || !(k % 1000)) out += std::to_string(k / 1000);
    if (k % 1000) {
      std::string d = std::to_string(1000 + k % 1000).substr(1);
      while (d.back() == '0') d.pop_back();
      out += "." + d;
    }
    return out;
  }

  static void varint(std::vector<uint8_t>& to, uint64_t n) {
    for (; n >= 0x80; n >>= 7) to.push_back(static_cast<uint8_t>(n | 0x80));
    to.push_back(static_cast<uint8_t>(n));
  }

  // A cell's braid written anew: its control's text and length, and its steps in the body
  bool put(const std::vector<uint8_t>& code, const bytecode::Bytecode& b, const std::string& name, const std::string& text, int size, std::vector<Splice>& out) {
    const auto offset = [&](const char* p) { return static_cast<size_t>(reinterpret_cast<const uint8_t*>(p) - code.data()); };
    const bytecode::Control* control = nullptr;
    for (const bytecode::Control& c : b.controls)
      if (c.kind == bytecode::Control::Braid && c.address == (name + "/braid").c_str()) control = &c;
    if (!control) return no("a braid left free is no control");
    const auto textAt = [&](const bytecode::View& v) {
      std::vector<uint8_t> length;
      varint(length, v.size);
      return offset(v.data) - length.size();
    };
    Splice high{control->highAt, control->highEnd, {0}};
    varint(high.bytes, static_cast<uint64_t>(size) * 2);  // (its highest: how many steps it has, zigzag)
    out.push_back(high);
    Splice says{textAt(control->braid), offset(control->braid.data) + control->braid.size, {}};
    varint(says.bytes, text.size());
    says.bytes.insert(says.bytes.end(), text.begin(), text.end());
    out.push_back(says);
    // its line in the body: `&name … free(` to the bracket that closes it
    using bytecode::Token;
    bool starts = true, here = false;
    for (size_t k = 0; k + 1 < b.tokens.size(); ++k) {
      const Token& t = b.tokens[k];
      if (starts) here = t.kind == Token::Name && b.names[t.index] == name.c_str();
      starts = t.op == bytecode::Op::Line;
      if (!here || (t.kind != Token::Word && t.kind != Token::PoolWord) || b.spell(t) != "free" || b.tokens[k + 1].op != bytecode::Op::CallOpen) continue;
      // (the braid's is the last on its line: another before it is an attribute's)
      size_t close = k + 2;
      for (int depth = 1; close < b.tokens.size(); ++close) {
        depth += (b.tokens[close].op == bytecode::Op::CallOpen) - (b.tokens[close].op == bytecode::Op::CallClose);
        if (!depth) break;
      }
      if (close == b.tokens.size()) break;
      if (close + 1 < b.tokens.size() && b.tokens[close + 1].op != bytecode::Op::Line) continue;
      Splice body{b.tokens[k + 2].at, b.tokens[close].at, {}};
      if (!spell(b, text, body.bytes)) return no("a name its steps read isn't among the piece's");
      out.push_back(std::move(body));
      return true;
    }
    return no("a braid left free isn't in the body");
  }

  // Steps as the body's tokens: numbers, rests, chords and `*&name?`, all a braid of steps is written with
  static bool spell(const bytecode::Bytecode& b, const std::string& text, std::vector<uint8_t>& out) {
    using bytecode::Op;
    size_t last = 0;
    for (size_t i = 0; i < text.size();) {
      const char c = text[i];
      if (c == ' ') {
        out[last] |= 0x80, ++i;
        continue;
      }
      last = out.size();
      if (c == '&') {
        size_t end = i + 1;
        while (end < text.size() && (std::isalnum(static_cast<unsigned char>(text[end])) || text[end] == '_')) ++end;
        const std::string name = text.substr(i + 1, end - i - 1);
        size_t k = 0;
        while (k < b.names.size() && !(b.names[k] == name.c_str())) ++k;
        if (k == b.names.size()) return false;
        if (k < static_cast<size_t>(Op::ShortWord - Op::ShortName)) out.push_back(static_cast<uint8_t>(Op::ShortName + k));
        else out.push_back(Op::Name), varint(out, k);
        i = end;
      } else if (c == '.' || (c >= '0' && c <= '9')) {
        size_t end = i, point = std::string::npos;
        uint64_t digits = 0;
        for (; end < text.size() && (text[end] == '.' || (text[end] >= '0' && text[end] <= '9')); ++end) {
          if (text[end] == '.') point = end;
          else digits = digits * 10 + static_cast<uint64_t>(text[end] - '0');
        }
        if (point != std::string::npos) out.push_back(static_cast<uint8_t>(Op::Decimal + (end - point - 1) - 1)), varint(out, digits);
        else if (digits < static_cast<uint64_t>(Op::ShortName - Op::SmallInt)) out.push_back(static_cast<uint8_t>(Op::SmallInt + digits));
        else out.push_back(Op::Int), varint(out, digits);
        i = end;
      } else {
        const char* const marks = "[],*-?~";
        static constexpr uint8_t ops[] = {Op::Open, Op::Close, Op::And, Op::Mul, Op::Neg, Op::Maybe, Op::Rest};
        out.push_back(ops[std::string(marks).find(c)]);
        ++i;
      }
    }
    return true;
  }
};

}  // namespace mc::cells::steps
