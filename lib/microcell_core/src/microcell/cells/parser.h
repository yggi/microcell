// The core grammar's parser on a bytecode's tokens (yggi/microcell#62, #63): each line of a core becomes a Cell, as
// cells' parser reads it (`parse(core).cells`). Profile 0's forms, an instrument played by hand: a voice's wave or
// noise, its rate (`loop=`), its envelope and pitch cells, its parameters (a number, a word, a range moved by cells, a
// time driven by a cell), an envelope's or a style's slots, a note= and oneshot=, unnamed cells `&( … )`, and braids of
// numbers, rests and mixes. Profile 1's stepped braids (#63): a step's `!n` and `@n` and `_`, accidentals and notes by
// name, chords of numbers, choices (`[0 2|&a]`), chances and counts read from a cell (`x?&p`, `x*&r`), cells spliced in (picked `&a[0:4]`, turned `&a[>>2]`, a hit's gain `&bd:0:.4`), mixes of sums and products,
// clocks driven by a cell or the meter's taps times their chain (`step=pulse*4`), `over=`, `laps=`, `map=midi(n)`, and
// two generators: meter("levels") and scale(even(k, n, p), tonic) with the key it declares. A form it doesn't read yet
// is refused, naming it and its line, never guessed.
//
// The tokens come decoded (bytecode.h): no number is parsed from text here. Each token's column is counted from its
// spelling only to name an unnamed cell as cells does (`λ<line>_<column>`).
//
// Written from yggi/cells src/engine/parser/ @ v0.37.2 (index.ts parse, cell.ts parseBody/readParam/readMoving,
// values.ts parseStep/rateChain, scanner.ts lambda, braid.ts), and @ v0.38.0 for profile 1 (braid.ts parseToken/
// pushStep/parseBracket, mix.ts parseExpr, level.ts parseFields, generators.ts meterBraid/parseScale); cells is MIT.
#pragma once

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <map>
#include <memory>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "bytecode.h"

namespace mc::cells {

// JavaScript's x.toFixed(d) for |x| < 1e21: a tie rounds up (away from zero), where printf's %.*f rounds it to even
// (1.8984375 is "1.898438" in cells, "1.898437" from printf); the keys cells draws on are written so.
// A voice's parameter that MIDI sends and its sound doesn't read (attributes.ts SENT_PARAMS, decision 125): program=,
// bank= and the controllers cc0= to cc119=. A note's own tracks leave them out.
inline bool sentParam(const std::string& k) {
  if (k == "program" || k == "bank") return true;
  if (k.size() < 3 || k.size() > 5 || k.compare(0, 2, "cc") != 0) return false;
  for (size_t i = 2; i < k.size(); i++)
    if (k[i] < '0' || k[i] > '9') return false;
  return std::atoi(k.c_str() + 2) <= 119;
}

inline std::string toFixed(double x, int d) {
  if (x == 0) x = 0;  // (-0).toFixed(d) has no sign; (-1e-9).toFixed(6) keeps it, "-0.000000"
  // (nearly every number: scaled, it is off by less than 2^-13, so away from a tie it rounds as the exact one does; the
  // rest is printed digit by digit, some thirty times slower)
  static constexpr double TEN[] = {1, 10, 100, 1e3, 1e4, 1e5, 1e6};
  if (d >= 0 && d <= 6) {
    const double p = std::fabs(x) * TEN[d], whole = std::floor(p);
    if (p < 0x1p40 && std::fabs(p - whole - .5) > 1e-3) {
      uint64_t n = static_cast<uint64_t>(whole) + (p - whole > .5);
      char t[32];
      size_t i = sizeof t;
      for (int k = 0; k <= d || n; k++) {
        if (k == d && d) t[--i] = '.';
        t[--i] = static_cast<char>('0' + n % 10), n /= 10;
      }
      if (x < 0) t[--i] = '-';
      return std::string(t + i, sizeof t - i);
    }
  }
  char s[400];
  std::snprintf(s, sizeof s, "%.*f", d + 330, x);  // every digit of the double: it is exact
  std::string t(s);
  const size_t dot = t.find('.');
  const bool up = t[dot + d + 1] >= '5';
  t.resize(dot + (d > 0 ? d + 1 : 0));
  if (up) {
    size_t i = t.size();
    for (;;) {
      if (i == 0 || t[i - 1] == '-') { t.insert(i, "1"); break; }
      char& c = t[--i];
      if (c == '.') continue;
      if (c < '9') { ++c; break; }
      c = '0';
    }
  }
  return t;
}

// A cell named where it is read: `&env`, `&style[bite]` (a slot of a style or an envelope).
// A pick from a cell spliced in (program.ts Pick): one unit, `&a[-1]`, or a slice, `&a[0:4]`, `&a[::-1]`, Python's
// way; relative to the cell as it is turned unless `$` (as written).
struct Pick {
  enum Kind : uint8_t { None, At, Slice };
  Kind kind = None;
  bool abs = false;
  bool hasFrom = false, hasTo = false;
  int i = 0, from = 0, to = 0, step = 1;
};

struct Ref {
  std::string name;
  std::string slot;
  int shift = 0;  // in a mix: `&a[<<]`, `&a[>>2]`, turned, or picked, `&a[0:4]` (an Atom's own, in a braid)
  Pick pick;
  std::string digit;  // a digit by name (decision 111): `&bar.beat`, `&line.step`
  bool moved() const { return shift || pick.kind != Pick::None; }
};

// A parameter moved by cells: `lpf=60..3000 * &cutoff`, or one cell, `lpf=&sweep`; `s=tri..square * &x` blends to `to`.
struct ParamCell {
  bool hasRange = false;
  double lo = 0, hi = 0;
  std::vector<Ref> factors;
  std::string to;
};

// A cell's clock: a rate (`loop=440`, `step=2`), a note named as an envelope (`loop=G1`), driven by a cell
// (`step=&bar/2`), or a tap of the meter's (`step=pulse*4`, `step=beat`: profile 1), each times its chain.
// A value left to the performer, free(default, lo..hi[, unit=u]) (cells' FreeSpec, free.ts): its default plays; the
// range and the unit (bpm, a rate's) are the control's, in the unit (the header carries it too, bytecode.h Control).
struct Free {
  std::string key;  // where it is written: "step", "loop"
  double value = 0, lo = 0, hi = 0;
  std::string unit;
  bool played = true;
  bool whole = false;    // a whole number's place (a count, an index, a choice): its value rounded
  bool byName = false;   // a pitch class by its name, free(C): the twelve names its choices
  std::vector<std::string> labels;  // its choices' names, spread evenly over lo..hi (free(0, 0..3, "a b c d"))
  std::string param;  // key "param": the parameter it is written on (`accents=free(0, 0..1)`)
  std::string braid;  // key "braid": the steps left free, as written (`free(0 2 4 ~)`)
  std::string text;   // key "text": the text left free (`spell(free("867 5309"), …)`)
};

// spell(text, &table, "names") (generators.ts parseSpell): each character that is one of the names plays that entry of
// the table, then a pause; anything else rests as long. Where its text or its names are a cell's text (`&names`), it is
// spelled once the piece is read (declare.ts deferred): the call as written, and where those references are in it.
struct Spell {
  std::string text, table, names;       // (names: as written, split on spaces)
  std::string textCell, namesCell;      // deferred: the cells holding them
  std::string call;                     // deferred: the call, as written
  int line = 0, col = 0, len = 0;
  std::vector<std::pair<std::string, std::pair<int, int>>> reads;  // each text cell read, and where in the call
};

struct Step {
  enum Kind : uint8_t { Rate, Env, Driven, Tap };
  bool whole = false;  // loop= (a lap), not step=
  Kind kind = Rate;
  double perSecond = 0;
  std::string name;  // Env; Tap: the tap, `pulse` or `beat`
  Ref driver;        // Driven
  bool cycle = false;  // Driven: a step a lap of the driver, step=cycle(&theme)
  double ratio = 1;  // Driven, Tap: the chain multiplied out
  std::vector<std::pair<char, double>> chain;  // Driven, Tap: each `*n` or `/n` as written
  bool hasFree = false;  // Rate: a slider's default (step=free(2.1, 1.5..2.5, unit=bpm))
  Free free;
  int restart = 0;            // Driven, Tap: `%n`, from its top every n of its steps (decision 113); 0: never
  bool restartBars = false;   // Tap: `%nm`, every n bars of the meter
  bool hasMeter = false;      // Tap: of another meter than the main one, `step=&clave:pulse` (time.md)
  Ref meter;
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

// A term of a mix as written (mix.ts parseExpr): a number, a cell, a product of factors, or a sum of terms each signed.
struct Expr {
  enum Kind : uint8_t { Num, Cellref, Prod, Sum, Cmp };
  Kind kind = Num;
  double value = 0;
  Ref ref;
  std::string op;  // Cmp: `>=`, `>`, `<=` or `<`, items[0] against items[1]: 1 where it holds, else 0 (#1258)
  bool hasLevel = false;  // Cellref: a hit's own gain, `[&bd, &hh:0:.3]`
  double level = 1;
  std::vector<Expr> items;
  std::vector<int> signs;  // Sum: each item's, 1 or -1
};

// A step of a braid: a number (with its accidentals; a note's name, pitched), a rest, a mix (`[&a * .5, &b * .2]`), a
// cell spliced in (`&a`, `&a[::-1]`, `&bd:0:.4`) or a chord of numbers (`[0,2,4]`), each with its `!n` and `@n`.
struct Atom {
  enum Kind : uint8_t { Note, Rest, Mix, Cellref, Chord, Choice, Seq };
  // A number that shapes the step, read from a cell (decisions 105, 156): one number, filled as the piece is built, or one
  // that moves at the line's lap, the line filled once a lap (Planner::shaped). Where it stands, and the cell; the number
  // holds its placeholder meanwhile.
  struct By {
    enum Place : uint8_t { Repeat, Elongate, Slow, Over, Hits, Parts, Turned, Right, Left, At, From, To, Every, Degree, Grid } place;
    std::string cell;
  };
  std::vector<By> by;
  Kind kind = Note;
  double value = 0;
  int alter = 0;
  bool pitched = false;
  std::vector<std::vector<Factor>> exprs;  // Mix: each term a product of factors, where it is one (profile 0's)
  std::vector<Expr> terms;                 // Mix: each term as written
  Ref ref;                                 // Cellref
  Pick pick;                               // Cellref: `&a[i]`, `&a[from:to:step]` (`$` as written), program.ts Pick
  int shift = 0;                           // Cellref: `&a[>>n]`, `&a[<<n]`: turned n units, those that wrap a lap up
  bool moved() const { return shift || pick.kind != Pick::None || degree || mul != 1 || transpose; }
  bool climbs = true;                      // Cellref turned: false where read as values (a planner's own, never parsed)
  bool hasLevel = false;  // Cellref: a hit's own gain, `&bd:0:.4`
  double level = 1;
  int degree = 0;     // Cellref: `&a^n`, its values n degrees up the table it is read through (degree(&a, n): the add)
  int mul = 1;        // Cellref: -1 under inverse(&a), its values mirrored round 0 before that (ast.ts ValueMap)
  int transpose = 0;  // Cellref: `&a^$n`, n steps of the grid after its tables (semitones on the 12)
  bool chancy = false;  // `x?`: dropped by chance, `x?p` with p (`chance`), a bare `?` the cell's chance= (NaN here)
  double chance = 0;
  double bare = 0.5;    // (what a bare `?` drops by: its cell's chance=, else .5)
  std::string bareBy;   // (or the cell it is read from at each step, `chance=&p`: decision 143)
  std::string chanceBy;  // `x?&p`: the cell its chance is read from where the step begins (decision 143); `chance` 0 then
  std::vector<double> notes;  // Chord; Choice: `[a|b|c]`, one drawn each lap
  std::vector<int> alters;
  std::vector<bool> pitchedNotes;
  int repeat = 1, elongate = 1;
  bool mode = false;  // Note: a mode's name (`ionian`), its value its phase of the diatonic (modes.ts MODE_WORDS)
  std::string countBy;  // `x*&r`: the cell its ratchet's count is read from where the step begins (decision 143); empty, `subdivide`
  int subdivide = 1;  // `x*n`: a ratchet, n laps of what it holds in its one step (Strudel's fast)
  // Seq (subseq.ts): `[a b]` its steps squeezed into its one, stacked with commas (`[0 2, 4]`), `<a b>` one a lap
  // (`alt`), `[a b|c]` one of them drawn a lap (`choose`), `x/n` slowed over n laps, `x(k,n,r)` struck by a euclid; a step under /n or (k,n,r) alone held in one
  // (`held`, lasting as long as it would)
  std::vector<std::vector<Atom>> layers;
  bool alt = false, choose = false, held = false;
  int slow = 1;
  int euclidK = 0, euclidN = 0, euclidR = 0;
  std::vector<int> hits;  // the euclid's parts that strike, of n
};

struct Cell {
  std::string name;
  bool oneshot = false;
  int drumNote = -1;
  bool off = false, edge = false, hold = false;
  bool mirror = false;  // its braid there and back, each end once a lap (#1030)
  bool gaps = false;    // a reader of a harmony that rests where it rests (decision 120)
  bool hasText = false;  // a cell of text, `&names "A B C"` (a spell's names or text, read where it is)
  std::string text;
  bool deferred = false;  // a spell(…) that reads a cell's text: spelled when the piece is laid (Planner)
  Spell spell;
  bool hasOn = false;  // on=&x: a chord built on each note &x holds (decision 120, #1245): `each` builds one on every one
  Ref on;
  bool lead = false, each = false;  // lead: each tone the octave nearest the chord before (#1243)
  // swing= by level (meter.ts SwingLevel, #18): each a note value as written and the share its pairs' second starts at
  struct SwingLevel {
    std::string level;
    double share = .5;
  };
  std::vector<SwingLevel> swing;
  // bend= on a meter (decision 080, 081): its level by note value, the table of its nodes' lengths and their depth
  bool hasBend = false, hasBendDepth = false;
  bool readHead = false;  // read=: a tape's read head (its tape is its play=)
  std::string bendLevel;
  Ref bendTable;
  double bendDepth = 1;
  bool hasSnap = false;  // snap=n: a mix's notes onto its table's grid, nearest, down, up or off (#1219)
  double snap = 0;
  std::string figure;   // a figure over the chord in force (decision 120): up, down, updown, played, pick; its braid one step
  int figureLaps = 1;
  bool hasStep = false;
  Step step;
  std::vector<Free> frees;  // its sliders, as written (cells' Cell.frees)
  bool hasEnv = false, hasPitch = false;
  Ref env, pitch;
  int playTranspose = 0, playDegree = 0;  // play=&tune^$n, ^n: a gate's part moved (decision 058)
  bool hasStyle = false;  // style=&x: a style cell (map=style) its slots read, held (styles.ts readStyles)
  Ref style;
  bool hasStyleRange = false;  // style=&a..&b * &curve: between two styles, where the curve is (styles.ts range)
  Ref styleTo, styleCurve;
  Ref curve;        // map=&curve: the table a value goes through (`map` "table", decision 156)
  std::string map;  // "" none, "adsr", "style", "lin", "amp", "sample", …
  bool hasSeed = false;
  long seed = 0;
  // A cell read where a number stands, as the piece is built (decisions 105, 107, 143): where its name is in the line,
  // the cell, and the form of the place; the place holds its placeholder (a ratchet's 1, a chance's 0) meanwhile.
  struct Hole {
    int from = 0, to = 0;
    Ref ref;
    std::string form;
    double placeholder = 0;
    bool shapes = false;  // (an Atom::By: no amount read at each step)
  };
  std::vector<Hole> holes;
  // A noise's n values from the seed (generators.ts parseNoise, decision 109): white(n), pink(n), brown(n, step), each
  // with a range and brown with its start; its values laid into the braid once the cell is read (noiseValues)
  std::string noise;
  int noiseN = 0;
  bool noiseHasStep = false, noiseHasRange = false, noiseHasFrom = false;
  double noiseStep = .06, noiseLo = -1, noiseHi = 1, noiseFrom = 0;
  // A generator whose numbers are read from cells as the piece is built (declare.ts meters, decision 143): its call as
  // written, where it stands, and each cell read in it; euclid(k, n, r)'s arguments, a cell's or a number
  struct Read {
    Ref ref;
    int from = 0, to = 0;
  };
  struct Deferred {
    std::string generator, call;
    int col = 0, len = 0;
    std::vector<Read> reads;
    std::vector<int> args;  // (a number, or -1 - i for the i-th read)
  };
  bool hasDeferred = false;
  Deferred deferredCall;
  std::vector<int> joined;  // its laps one after another, of differing length (compiler/laps.ts joined): the steps written in each
  int builtLine = 0;  // where it has holes: its line's number and text, as written (cells' `built`)
  std::string builtText;
  bool hasChance = false;  // chance=: what a bare `x?` drops by (cells: else .5)
  double chance = 0.5;
  std::string chanceBy;  // (chance=&p: the cell)
  std::vector<std::pair<std::string, Value>> params;
  std::vector<std::pair<std::string, ParamCell>> paramCells;
  std::vector<std::pair<std::string, Step>> paramClocks;  // a length given as a time, until its seconds are written (lengths.h)
  bool timed = false;  // (one was)
  bool blank = true;  // no braid
  std::vector<Atom> braid;
  // profile 1: a table read (`over=`), a cell's laps (`laps=`), a meter's steps a beat (meter(…)), a scale's
  // intervals (scale(…): its braid a scan), a key's shift and tonic (the unnamed key a scale declares), a MIDI card's
  // port and channel (`map=midi(10)`)
  bool hasOver = false;
  int chordShift = 0;  // (a braid of stacks read turned, `over=&harm[>>]`: the chord so many after the one in force; the planner's)
  Ref over;
  int laps = 0;
  double perBeat = 0;
  bool hasSignature = false;  // meter("7/8"), or levels with their step's note value: its pulses, their note value, its beats
  int sigPulses = 0;
  double sigUnit = 4;
  std::vector<int> sigBeats;
  bool scan = false;
  std::vector<double> scanSteps;
  bool hasScanMode = false;  // scale(&mode, …): the steps the mode the cell holds, the planner's (declare.ts modes)
  Ref scanMode;
  // scale(even(k, n, &p), …): even's phase the number a cell holds, the planner's (its steps at phase 0 until then)
  bool hasEvenPhase = false;
  int evenK = 0, evenN = 0;
  Ref evenPhase;
  // fill(fragment, name, &clock) (decision 085): a plugin-fragment's code writes its braid, lap by lap where the fill
  // has a lap; its braid as written is its first
  struct Fill {
    std::string fragment, name, clock;
  };
  bool hasFill = false;
  Fill fill;
  bool hasShift = false;
  double shift = 0;
  bool hasLegato = false;  // legato=: on a line, the share of its written length each note sounds (#94)
  double legato = 1;
  bool legatoMoves = false;  // (read from a cell, legato=&d: the planner's, which writes here what it holds)
  bool hasStride = false;  // stride=: how far each of its steps turns it (a turning table; cells: 1)
  double stride = 1;
  double helix = 0;  // helix=span (decision 113): its values span higher each lap of its braid (a waveform's: the saw)
  bool hasTonic = false;
  Ref tonic;
  int midiPort = 0, midiChannel = 0;
  bool isLambda = false;
  std::string lambda;  // an unnamed cell's body as written
  std::string tags;    // `tags="bass, x"`: its clusters in the graph, as written; it plays nothing

  const Value* param(std::string_view key) const {
    for (const auto& [k, v] : params)
      if (k == key) return &v;
    return nullptr;
  }
  const ParamCell* paramCell(std::string_view key) const {
    for (const auto& [k, v] : paramCells)
      if (k == key) return &v;
    return nullptr;
  }
};

// A spell's braid: each character a name picks the table's entry and a rest, any other two rests.
inline void spelled(const Spell& s, std::vector<Atom>* out) {
  std::vector<std::string> names;
  std::string w;
  for (char ch : s.names + " ")
    if (ch == ' ' || ch == '\t' || ch == '\n') {
      if (!w.empty()) names.push_back(w), w.clear();
    } else w += ch;
  Atom rest;
  rest.kind = Atom::Rest;
  for (char ch : s.text) {
    const auto it = std::find(names.begin(), names.end(), std::string(1, ch));
    if (it == names.end()) {
      out->push_back(rest), out->push_back(rest);
      continue;
    }
    Atom a;
    a.kind = Atom::Cellref;
    a.ref.name = s.table;
    a.pick.kind = Pick::At;
    a.pick.i = static_cast<int>(it - names.begin());
    a.pick.abs = true;
    out->push_back(a);
    out->push_back(rest);
  }
  if (out->empty()) out->push_back(rest);
}

// (lengths.h)
bool settleLengths(std::vector<Cell>& cells, std::string* why);
bool isLength(const std::string& key, bool envelope);
bool isClocked(const std::string& key);

class Parser {
 public:
  // euclid(k, n, r)'s steps, for a call the planner fills (declare.ts meters)
  static void euclid(int k, int n, int r, std::vector<Atom>* out) { euclidSteps(k, n, r, out); }
  static void euclidOn(Atom* at, int k, int n, int r) { strikes(at, k, n, r); }
  // even(k, n, p)'s intervals, for a mode the planner reads from a cell (declare.ts modes)
  static void evenOf(int k, int n, int phase, std::vector<double>* steps) { evenSteps(k, n, phase, steps); }
  // Parses every line of `b` into `cells` (each line's cell, then its unnamed cells). False and `error()` where a line
  // holds a form this parser doesn't read.
  // The lengths it gives as times are then their seconds (lengths.h).
  bool parse(const bytecode::Bytecode& b) { return read(b) && settleLengths(cells, &error_); }
  // As written: each time still its clock (`Cell::paramClocks`), as cells' own parser gives it.
  bool read(const bytecode::Bytecode& b) {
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

  // A note value's length in wholes (meter.ts noteValue): 16n, 8n., 8t; 0 where it is none.
  static double noteWhole(const std::string& v) {
    size_t k = 0;
    while (k < v.size() && v[k] >= '0' && v[k] <= '9') k++;
    if (k == 0 || v[0] == '0') return 0;
    const double n = std::atof(v.substr(0, k).c_str());
    const std::string rest = v.substr(k);
    return rest == "n." ? 3 / (2 * n) : rest == "t" ? 2 / (3 * n) : rest == "n" ? 1 / n : 0;
  }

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
      lines_.push_back(std::move(cur));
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
    lines_.push_back(std::move(cur));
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
  bool isKey(const At* a, const char* k) const { return a && a->t->kind == Token::Key && std::strcmp(bytecode::WORD[a->t->index], k) == 0; }
  // Two tokens written together, no space between (`60..3000`, `&style[bite]`).
  bool touching(const At* a, const At* b) const { return a && b && a->col + static_cast<int>(a->spelled.size()) == b->col; }

  // `key=`: an attribute, one the dictionary holds or one of the piece's own it lacks (`attack=`), or a word written against an `=`.
  bool key(std::string* k) {
    const At* a = peek();
    if (a && a->t->kind == Token::Key) {
      *k = bytecode::WORD[a->t->index];
      i_++;
      return true;
    }
    if (a && a->t->kind == Token::PoolKey) {
      *k = a->spelled.substr(0, a->spelled.size() - 1);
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

  // At `free(`: a number left to the performer (scanner.ts free, free.ts parseFree), its default read where it
  // stands: free(v, lo..hi[, "names"]), or a pitch class by name, free(C), where `key` is a tonic. False, reading
  // nothing, where there is none; a free(…) of another form fails.
  bool freeNumber(const std::string& key, const std::string& param, bool whole, bool played, double* v) {
    if (!isWord(peek(), "free") || !isMark(peek(1), "(")) return false;
    i_ += 2;
    Free f;
    f.key = key;
    if (key == "param") f.param = param;
    f.whole = whole, f.played = played;
    double pitch;
    if ((key == "tonic" || key == "shift") && noteName(&pitch)) {
      f.value = std::fmod(std::fmod(pitch, 12) + 12, 12), f.lo = 0, f.hi = 11, f.byName = true;
      f.labels = {"C", "C#", "D", "Eb", "E", "F", "F#", "G", "Ab", "A", "Bb", "B"};
    } else {
      // (a share's numbers may be fractions, free(2/3, 1/2..3/4): free.ts NUMBER_PLACES.share)
      auto num = [&](double* x) {
        if (!number(x)) return false;
        if (fractions_ && isMark(peek(), "/") && touching(&line_->tokens[i_ - 1], peek()) && isNumber(peek(1)) && touching(peek(), peek(1))) {
          *x /= peek(1)->t->value;
          i_ += 2;
        }
        return true;
      };
      if (!num(&f.value) || !isMark(peek(), ",")) { fail("free(default, lo..hi)"); return false; }
      i_++;
      if (!num(&f.lo) || !isMark(peek(), "..")) { fail("free(…): a range lo..hi"); return false; }
      i_++;
      if (!num(&f.hi)) { fail("free(…): a range lo..hi"); return false; }
      if (isMark(peek(), ",") && peek(1) && peek(1)->t->kind == Token::Text) {
        std::string t = peek(1)->spelled;
        if (t.size() >= 2 && t.front() == '"') t = t.substr(1, t.size() - 2);
        std::string w;
        for (char ch : t + " ")
          if (ch == ' ') {
            if (!w.empty()) f.labels.push_back(w), w.clear();
          } else w += ch;
        i_ += 2;
      }
    }
    if (!isMark(peek(), ")")) { fail("')' to close free(…): a unit is not read here yet"); return false; }
    i_++;
    if (frees_) frees_->push_back(f);
    *v = f.value;
    return true;
  }

  // The length of a note value written at `col` before a ':' (`8n:`, `16t:`, `4n.:`), or 0 (meter.ts noteValue).
  static size_t levelAt(const std::string& t, size_t col) {
    size_t k = col;
    if (k >= t.size() || t[k] < '1' || t[k] > '9') return 0;
    while (k < t.size() && t[k] >= '0' && t[k] <= '9') k++;
    if (k < t.size() && t[k] == 't') k++;
    else if (k < t.size() && t[k] == 'n') {
      k++;
      if (k < t.size() && t[k] == '.') k++;
    } else return 0;
    return k < t.size() && t[k] == ':' ? k - col : 0;
  }
  // Past the tokens before column `col`; false where none starts there.
  bool skipTo(size_t col) {
    while (peek() && static_cast<size_t>(peek()->col) < col) i_++;
    return peek() && static_cast<size_t>(peek()->col) == col;
  }
  // swing= by level (parser/cell.ts readLevels): `8n:.67`, `8n:2/3`, coarse to fine `8n:.6,16n:.55`, or one level left
  // free, `8n:free(.5, .5..75)`; its first share the parameter. False where it isn't written by level (a number, a cell).
  bool swingLevels(Cell& c) {
    const std::string& t = line_->text;
    if (!peek() || !levelAt(t, peek()->col)) return false;
    for (;;) {
      const size_t col = peek() ? peek()->col : t.size();
      const size_t n = levelAt(t, col);
      if (!n) return fail("a level after the comma, a note value and a share: swing=8n:.6,16n:.55"), false;
      Cell::SwingLevel l;
      l.level = t.substr(col, n);
      if (!skipTo(col + n + 1)) return fail("a share after " + l.level + ":"), false;
      if (isMark(peek(), "&")  || (peek() && peek()->t->kind == Token::Name)) return fail("swing= moved by cells (decision 081) is not read yet"), false;
      double v;
      size_t at = peek()->col, k = at, num = 0, den = 0;
      while (k < t.size() && t[k] >= '0' && t[k] <= '9') num = num * 10 + (t[k++] - '0');
      const bool frac = k > at && k < t.size() && t[k] == '/';
      if (frac) {
        const size_t d0 = ++k;
        while (k < t.size() && t[k] >= '0' && t[k] <= '9') den = den * 10 + (t[k++] - '0');
        if (k == d0 || den == 0 || num > den) return fail("a share's fraction, from 0 to 1: swing=" + l.level + ":2/3"), false;
        l.share = static_cast<double>(num) / static_cast<double>(den);
        while (peek() && static_cast<size_t>(peek()->col) < k) i_++;
      } else if ([&] {
                   const bool was = fractions_;
                   fractions_ = true;  // (a share's range in fractions, free(2/3, 1/2..3/4): free.ts NUMBER_PLACES.share)
                   const bool got = freeNumber("param", "swing", false, true, &v);
                   fractions_ = was;
                   return got;
                 }()) {
        l.share = v;
        if (!c.swing.empty() || isMark(peek(), ",")) return fail("a share left free(…) is one level alone: swing=8n:free(.5, .5..75)"), false;
      } else if (ok() && number(&v)) l.share = v;
      else return ok() ? (fail("a share after " + l.level + ":, from 0 to 1: swing=" + l.level + ":2/3"), false) : false;
      c.swing.push_back(l);
      if (!isMark(peek(), ",")) break;
      i_++;
    }
    c.params.emplace_back("swing", Value{true, c.swing[0].share, ""});
    return true;
  }

  // After `&name[`: a turn, `>>n` or `<<n`, or a pick, `i` or `from:to:step` (`$` first: as written), through its `]`.
  bool pickOrTurn(const std::string& name, Pick* pick, int* shift, std::vector<Atom::By>* by = nullptr) {
    const std::string what = "&" + name + "[…]";
      if (isMark(peek(), "<<") || isMark(peek(), ">>")) {
        const int dir = peek()->spelled == "<<" ? -1 : 1;
        i_++;
        double n = 1;
        if (by && isCell(peek())) {
          if (!shape("&x[<<n] \u00b7 &x[>>n]", 0, dir < 0 ? Atom::By::Left : Atom::By::Right, by)) return false;
          n = 0;
        } else if (!isMark(peek(), "]") && (!number(&n) || n != std::floor(n) || n < 0)) { fail(what + ": a turn by a whole number written there"); return false; }
        *shift = dir * static_cast<int>(n);
      } else {
        Pick& p = *pick;
        if (isMark(peek(), "$")) p.abs = true, i_++;
        auto index = [&](bool* has, int* v, Atom::By::Place place) {
          double n;
          if (isMark(peek(), ":") || isMark(peek(), "]")) return true;
          if (by && isCell(peek())) {
            *has = true, *v = place == Atom::By::Every ? 1 : 0;
            return shape("&x[i] \u00b7 &x[a:b:s] \u00b7 &x[$i]", 0, place, by);
          }
          if (!number(&n) || n != std::floor(n)) return false;
          *has = true, *v = static_cast<int>(n);
          return true;
        };
        bool hasA = false;
        int a0 = 0;
        if (!index(&hasA, &a0, Atom::By::At)) { fail(what + ": an index or a slice written as whole numbers; one left free is not read yet"); return false; }
        if (isMark(peek(), ":")) {
          i_++;
          p.kind = Pick::Slice, p.hasFrom = hasA, p.from = a0;
          if (by && !by->empty() && by->back().place == Atom::By::At) by->back().place = Atom::By::From;
          if (!index(&p.hasTo, &p.to, Atom::By::To)) { fail(what + ": a slice of whole numbers"); return false; }
          if (isMark(peek(), ":")) {
            i_++;
            bool hasStep = false;
            if (!index(&hasStep, &p.step, Atom::By::Every) || (hasStep && p.step == 0)) { fail(what + ": a slice's step, a whole number but 0"); return false; }
            if (!hasStep) p.step = 1;
          }
        } else {
          if (!hasA) { fail(what + ": an index like [0] or a slice like [1:]"); return false; }
          p.kind = Pick::At, p.i = a0;
        }
      }
      if (!isMark(peek(), "]")) { fail("']' to close " + what); return false; }
      i_++;
    return true;
  }

  // `&name` or `&name[slot]`, or an unnamed cell `&( … )`; where `turned`, also `&name[<<]` or a pick `&name[0:4]`.
  bool ref(Ref* r, bool turned = false) {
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
      if (turned && !(slot && (slot->t->kind == Token::Word || slot->t->kind == Token::PoolWord) && isMark(peek(2), "]"))) {
        i_++;
        return pickOrTurn(r->name, &r->pick, &r->shift);
      }
      if (!slot || !isMark(peek(2), "]")) { fail("a pick of a cell, &" + r->name + "[…], is profile 2"); return false; }
      if (slot->t->kind != Token::Word && slot->t->kind != Token::PoolWord) { fail("a pick of a cell, &" + r->name + "[…], is profile 2"); return false; }
      r->slot = slot->spelled;
      i_ += 3;
    }
    // (a digit by name, `&bar.beat`: the parser reads its name, digits.ts makes the cell that counts it)
    if (r->slot.empty() && isMark(peek(), ".") && touching(a, peek())) {
      const At* w = peek(1);
      if (w && (w->t->kind == Token::Word || w->t->kind == Token::PoolWord) && touching(peek(), w)) {
        r->digit = w->spelled;
        i_ += 2;
      }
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
    groups_ = 0;
    inside_ = 0;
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
    if (!c.holes.empty() || c.hasDeferred) c.builtLine = l.number, c.builtText = l.text;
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
    struct Restore {
      bool& f;
      bool was;
      ~Restore() { f = was; }
    } restore{fractions_, fractions_};
    fractions_ = false;
    struct Frees {
      std::vector<Free>*& f;
      std::vector<Free>* was;
      ~Frees() { f = was; }
    } frees{frees_, frees_};
    frees_ = &c.frees;
    struct Current {
      Cell*& c;
      Cell* was;
      ~Current() { c = was; }
    } current{cell_, cell_};
    cell_ = &c;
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
          // (an axis left to the performer, free(.3, 0..1); moved round it by cells, `± free(.35, 0..0.5) * &walk`: the
          // range its reach either side, read where it is used, styles.ts)
          const size_t had = c.frees.size();
          if (!freeNumber("param", key, false, true, &v) && !number(&v)) { if (ok()) fail(key + "= a number or free(…)"); return; }
          if (!ok()) return;
          if (isMark(peek(), "±")) {
            if (c.frees.size() > had) c.frees.back().played = false;
            i_++;
            double r;
            if (!freeNumber("param", key + " reach", false, false, &r) && !number(&r)) { if (ok()) fail(key + "=… ± a reach"); return; }
            ParamCell pc;
            pc.hasRange = true, pc.lo = v - r, pc.hi = v + r;
            factors(pc);
            if (!ok() || pc.factors.empty()) { if (ok()) fail(key + "=… ± reach * &cell: moved by cells"); return; }
            c.paramCells.emplace_back(key, pc);
            v = pc.lo;
          }
          axes.emplace_back(key, v);
          continue;
        }
        // (a word of the piece's own that is no slot of an envelope's and no axis: a parameter cells has had since)
        if (a->t->kind == Token::PoolKey) { fail(key + "= is no parameter this reader knows"); return; }
        attribute(c, key);
        continue;
      }
      // (an envelope's lengths in their order, given as times: `map=adsr .01 8n 0 4n`, decision 154)
      if (c.map == "adsr" && adsr.empty() && c.braid.size() < 4 && c.braid.size() != 2) {
        static const char* SLOTS[] = {"attack", "decay", "sustain", "release"};
        const std::string slot = SLOTS[c.braid.size()];
        const size_t had = c.params.size();
        if (length(c, slot)) {
          Atom at;
          if (c.params.size() > had) at.value = c.params.back().second.number, c.params.pop_back();
          c.braid.push_back(at);
          c.blank = false;
          continue;
        }
        if (!ok()) return;
      }
      if ((a->t->kind == Token::Word || a->t->kind == Token::PoolWord) && (a->spelled == "ramp" || a->spelled == "hold" || a->spelled == "edge" || a->spelled == "off" ||
                                           a->spelled == "mirror" || a->spelled == "gaps" || a->spelled == "lead" || a->spelled == "each")) {
        if (a->spelled == "ramp") ramp = true;
        else if (a->spelled == "gaps") c.gaps = true;
        else if (a->spelled == "lead") c.lead = true;
        else if (a->spelled == "each") c.each = true;
        else if (a->spelled == "mirror") c.mirror = true;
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
    // (a noise's values, on the cell's seed: generators.ts noiseValues)
    if (!c.noise.empty())
      for (double v : noiseValues(c.noise, c.noiseN, c.hasSeed ? c.seed : 0, c.noiseStep, c.noiseHasRange, c.noiseLo, c.noiseHi, c.noiseHasFrom, c.noiseFrom)) {
        Atom at;
        at.value = v;
        c.braid.push_back(at);
      }
    if (c.paramCell("loop") && !c.param("body")) { fail("loop= a range moved by cells is a resonator's (body=)"); return; }
    if (ramp) {
      if (!c.map.empty() && c.map != "amp") { fail("ramp with map=" + c.map); return; }
      c.map = "lin";
    }
    bareChance(c.braid, c.chance, c.chanceBy);
    // mirror: the braid read out and back (cell.ts, #1030): held steps reflect at its end, each end twice; ramped values
    // reflect at the last one, each end once
    if (c.mirror) {
      if (c.blank || c.braid.empty()) { fail("mirror reflects a list of steps"); return; }
      if (ramp && c.edge) { fail("mirror ramps back to where it began, so it has no edge"); return; }
      const size_t n = c.braid.size();
      for (size_t k = ramp ? n - 1 : n; k-- > (ramp ? 1 : 0);) c.braid.push_back(c.braid[k]);
    }
  }

  // What a bare `?` drops by, on each step of a braid and on those its brackets hold: the cell's chance=.
  static void bareChance(std::vector<Atom>& atoms, double chance, const std::string& by) {
    for (Atom& a : atoms) {
      a.bare = chance, a.bareBy = by;
      for (auto& layer : a.layers) bareChance(layer, chance, by);
    }
  }

  // One attribute after its `key=`.
  void attribute(Cell& c, const std::string& key) {
    if (key == "loop" || key == "step") {
      c.hasStep = true;
      if (key == "loop" && tuned(c)) return;
      timing(c.step, key == "loop");
      if (c.step.hasFree) c.frees.push_back(c.step.free);
      return;
    }
    if (key == "env") {
      if (!ref(&c.env)) { if (ok()) fail("env= takes a cell"); return; }
      c.hasEnv = true;
      return;
    }
    if (key == "style") {
      // (one style cell; a range of them, a mix by weight or a set is not read yet)
      if (!ref(&c.style)) { if (ok()) fail("style= takes a cell"); return; }
      const At* n = peek();
      if (n && n->spelled == ".." && touching(&line_->tokens[i_ - 1], n)) {
        // (a range of two styles, moved by a curve: `&a..&b * &g`)
        i_++;
        if (!ref(&c.styleTo) || !isMark(peek(), "*")) { if (ok()) fail("style=&a..&b * &curve"); return; }
        i_++;
        if (!ref(&c.styleCurve)) { if (ok()) fail("style=&a..&b * &curve"); return; }
        c.hasStyleRange = true;
        n = peek();
      }
      if (n && (n->spelled == "*" || n->spelled == "+" || n->spelled == "..")) { fail("style= a mix of styles is not read yet"); return; }
      c.hasStyle = true;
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
      if (a && (a->t->kind == Token::Name || (a->t->kind == Token::Char && a->spelled == "&"))) {
        if (!ref(&c.curve) || !c.curve.slot.empty() || c.curve.moved()) { if (ok()) fail("map=&curve: a table's name alone"); return; }
        c.map = "table";
        return;
      }
      if (!a || a->t->kind != Token::Word || !among(a->spelled, {"adsr", "style", "lin", "amp", "sample", "midi", "ratios", "role"})) {
        fail("map=" + (a ? a->spelled : std::string()) + " is not profile 1");
        return;
      }
      c.map = a->spelled;
      i_++;
      if (c.map == "ratios") fractions_ = true;
      if (c.map == "midi") {
        // map=midi, map=midi(10): a channel, port 1; map=midi(10, 2): channel 10 on output slot 2
        c.midiPort = 1;
        if (isMark(peek(), "(") && touching(a, peek())) {
          i_++;
          double ch, port = 1;
          if (!number(&ch)) { fail("map=midi(channel): a channel, 1 to 16"); return; }
          if (isMark(peek(), ",")) {
            i_++;
            if (!number(&port)) { fail("map=midi(channel, slot): an output slot, 1 to 16"); return; }
          }
          if (!isMark(peek(), ")")) { fail("map=midi(channel, slot): a channel and an output slot, 1 to 16"); return; }
          i_++;
          c.midiChannel = static_cast<int>(ch);
          c.midiPort = static_cast<int>(port);
        }
      }
      return;
    }
    if (key == "over") {
      if (!ref(&c.over, true) || !c.over.slot.empty()) { if (ok()) fail("over= takes a cell (over=scale(…) isn't read yet)"); return; }
      if (c.over.pick.kind != Pick::None) { fail("over=&" + c.over.name + "[…]: a table picked is not read yet; turned, [>>], is"); return; }
      c.hasOver = true;
      return;
    }
    if (key == "on") {
      if (!ref(&c.on) || !c.on.slot.empty()) { if (ok()) fail("on= takes a cell"); return; }
      c.hasOn = true;
      return;
    }
    // a line's word as a choice (decision 143, point 6): word=1 the word, word=0 the line without it
    if (among(key, {"gaps", "each", "lead", "mirror", "off", "edge", "hold"})) {
      double v;
      if (!freeNumber("choice", "", true, false, &v) && !number(&v)) { if (ok()) fail(key + "= takes 0 or 1, or free(…) of them"); return; }
      if (v != 0 && v != 1) { fail(key + "= takes 0 or 1"); return; }
      const bool on = v == 1;
      if (key == "gaps") c.gaps = on;
      else if (key == "each") c.each = on;
      else if (key == "lead") c.lead = on;
      else if (key == "mirror") c.mirror = on;
      else if (key == "off") c.off = on;
      else if (key == "edge") c.edge = on;
      else c.hold = on;
      return;
    }
    if (key == "snap") {
      double v;
      if (!freeNumber("choice", "", true, false, &v) && !number(&v)) { if (ok()) fail("snap= takes 0 to 3 (nearest, down, up, off)"); return; }
      c.hasSnap = true, c.snap = v;
      return;
    }
    if (key == "legato") {
      double v;
      // (a line's legato moved by a cell, legato=&d: a parameter cell, read by the planner where it holds one value)
      if (peek() && peek()->t->kind == Token::Name) return param(c, key);
      if (!freeNumber("param", "legato", false, true, &v) && !number(&v)) { if (ok()) fail("legato= takes a number (a cell or a range isn't read yet)"); return; }
      c.hasLegato = true, c.legato = v;
      return;
    }
    if (key == "shift") {
      double v;
      if (!number(&v)) { if (ok()) fail("shift= takes a number (a cell or free(…) isn't read yet)"); return; }
      c.hasShift = true, c.shift = v;
      return;
    }
    if (key == "stride") {
      double v;
      // (a stride left to the performer, free(0, 0..7): a whole number of steps)
      if (!freeNumber("stride", "", true, false, &v) && !number(&v)) { if (ok()) fail("stride= takes a number or free(…) (a cell isn't read yet)"); return; }
      if (!ok()) return;
      c.hasStride = true, c.stride = v;
      return;
    }
    if (key == "laps") {
      double v;
      if (!number(&v) || v != std::floor(v) || v < 1) { fail("laps= takes a whole number"); return; }
      c.laps = static_cast<int>(v);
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
    if (key == "couple" || key == "excite" || key == "compressorkey") {
      // a resonator's links (resonator.ts): the resonator it rings and is rung by, the mix whose sound drives it, by name
      Ref r;
      if (!ref(&r) || !r.slot.empty() || r.moved()) {
        if (ok()) fail(key + "= takes a cell, " + key + "=&x");
        return;
      }
      c.params.emplace_back(key, Value{false, 0, r.name});
      return;
    }
    if (key == "write" || key == "read") {
      // a tape (tape.md): what its write head records, by name; a read head plays it back, read= kept as cells keeps
      // it, play= of a read head
      Ref r;
      if (!ref(&r) || !r.slot.empty() || r.moved()) {
        if (ok()) fail(key + "= takes a cell, " + key + "=&tape");
        return;
      }
      c.params.emplace_back(key == "read" ? "play" : "write", Value{false, 0, r.name});
      if (key == "read") c.readHead = true;
      return;
    }
    if (key == "play") {
      // a gate (mix.md): the line its voices play, by name (its level=, licence= and accents= are parameters)
      Ref r;
      if (!ref(&r) || !r.slot.empty() || r.moved()) {
        if (ok()) fail("play= takes a line, play=&tune");
        return;
      }
      c.params.emplace_back("play", Value{false, 0, r.name});
      // (play=&tune^$n, ^n: what it plays moved, n grid steps or degrees, decision 058)
      if ((isMark(peek(), "^") || isMark(peek(), "^$")) && touching(&line_->tokens[i_ - 1], peek())) {
        const bool grid = peek()->spelled == "^$";
        i_++;
        double n;
        if (!number(&n) || n != std::floor(n)) { fail("play=&" + r.name + "^n moves it by a whole number written there"); return; }
        (grid ? c.playTranspose : c.playDegree) = static_cast<int>(n);
      }
      return;
    }
    if (key == "chance") {
      double v;
      if (peek() && peek()->t->kind == Token::Name) {
        // (a line's chance read from a cell at each step, decision 143: 0 as the piece is built)
        Cell::Hole h;
        h.from = peek()->col, h.to = peek()->col + static_cast<int>(peek()->spelled.size());
        if (!ref(&h.ref) || !h.ref.slot.empty() || h.ref.moved()) { if (ok()) fail("chance=&p: a cell's name alone"); return; }
        h.form = "chance=p", h.placeholder = 0;
        c.holes.push_back(h);
        c.hasChance = true, c.chance = 0, c.chanceBy = h.ref.name;
        return;
      }
      // (a chance left to the performer, free(.82, .4..1): its default drawn on)
      if (!freeNumber("chance", "", false, false, &v) && !number(&v)) { if (ok()) fail("chance= a number written there or free(…); one moved is not read yet"); return; }
      if (!ok()) return;
      c.hasChance = true;
      c.chance = v;
      return;
    }
    if (key == "seed") {
      double v;
      if (peek() && peek()->t->kind == Token::Name) {
        // (a seed read from a cell, decision 105: its constant where the piece is built, 0 as it is written)
        Cell::Hole h;
        h.from = peek()->col, h.to = peek()->col + static_cast<int>(peek()->spelled.size());
        if (!ref(&h.ref) || !h.ref.slot.empty() || h.ref.moved()) { if (ok()) fail("seed=&n: a cell's name alone"); return; }
        h.form = "seed=n", h.placeholder = 0;
        c.holes.push_back(h);
        c.hasSeed = true, c.seed = 0;
        return;
      }
      if (!freeNumber("param", "seed", true, false, &v) && !number(&v)) { if (ok()) fail("seed= takes a whole number"); return; }
      c.hasSeed = true;
      c.seed = static_cast<long>(v);
      return;
    }
    if (key == "tags") {
      const At* t = peek();
      if (!t || t->t->kind != Token::Text) { fail("tags= takes a text, tags=\"bass\""); return; }
      c.tags = t->spelled;
      if (c.tags.size() >= 2 && c.tags.front() == '"') c.tags = c.tags.substr(1, c.tags.size() - 2);
      i_++;
      return;
    }
    if (key == "swing" && swingLevels(c)) return;
    if (!ok()) return;
    if (key == "bend") {
      // bend=4n:&rubato, bend=8n:&lean:.5, bend=8n:&lean:free(1, 0..2) (parser/cell.ts readBend); a depth moved by cells
      // is not read yet
      const std::string& t = line_->text;
      const size_t col = peek() ? peek()->col : t.size(), n = levelAt(t, col);
      if (!n) { fail("a level and a table after bend=, the lengths of its nodes: bend=4n:&rubato"); return; }
      c.bendLevel = t.substr(col, n);
      if (!skipTo(col + n + 1) || !ref(&c.bendTable) || !c.bendTable.slot.empty() || c.bendTable.moved()) {
        if (ok()) fail("a table after bend=" + c.bendLevel + ":, the lengths of its nodes: bend=4n:&rubato");
        return;
      }
      if (isMark(peek(), ":") && touching(&line_->tokens[i_ - 1], peek())) {
        i_++;
        double v;
        if (!freeNumber("param", "depth", false, true, &v) && !number(&v)) { if (ok()) fail("bend=…: a depth written there or free(…); one moved by cells is not read yet"); return; }
        c.hasBendDepth = true, c.bendDepth = v;
      }
      c.hasBend = true;
      return;
    }
    if (key == "helix") {
      double v;
      if (!number(&v) || v == 0) { if (ok()) fail("helix= takes a number (a cell or free(…) isn't read yet)"); return; }
      c.helix = v;
      return;
    }
    if (among(key, {"base", "show", "label", "chance", "size", "about",
                    "bend", "trigger", "velocity", "gate"})) {
      fail(key + "= is not profile 1 yet");
      return;
    }
    param(c, key);
  }

  // A resonator's fundamental between two pitches, `loop=146..164 * &bend` (decision 130): its bottom the cell's rate, the
  // range and its cells a moved parameter, as `ring=`'s. False, nothing read, where it is written otherwise; anything but a
  // resonator with one is refused once the cell is read.
  bool tuned(Cell& c) {
    const size_t save = i_;
    ParamCell pc;
    if (isNumber(peek()) && number(&pc.lo) && isMark(peek(), "..") && touching(&line_->tokens[i_ - 1], peek())) {
      i_++;
      if (number(&pc.hi) && pc.lo > 0 && pc.hi > 0) {
        pc.hasRange = true;
        factors(pc);
        if (!ok()) return true;
        if (!pc.factors.empty()) {
          c.step.whole = true, c.step.kind = Step::Rate, c.step.perSecond = pc.lo;
          c.paramCells.emplace_back("loop", pc);
          return true;
        }
      }
    }
    i_ = save;
    return false;
  }

  // parseStep and rateChain, for profile 0's clocks: a rate, a note named as an envelope, a cell.
  void timing(Step& st, bool whole) {
    st.whole = whole;
    const At* a = peek();
    double v;
    // (a rate in its unit, step=120bpm: units.ts perSecond)
    size_t n = 0;
    std::string unit;
    if (isNumber(a) && numberIn(together(0, &n), &v, &unit) && (unit == "bpm" || unit == "hz") && v > 0) {
      i_ += n;
      st.kind = Step::Rate;
      st.perSecond = unit == "hz" ? v : v / 60;
      return;
    }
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
    const bool cycle = isWord(a, "cycle") && isMark(peek(1), "(") && touching(a, peek(1));
    if (cycle || (a && (a->t->kind == Token::Name || (a->t->kind == Token::Word && (a->spelled == "pulse" || a->spelled == "beat"))))) {
      // a cell, its laps, or the meter's pulse or beat (profile 1), times its chain: step=&bar/2, step=pulse*4,
      // loop=cycle(&bar)/4
      if (cycle) {
        i_ += 2;
        st.kind = Step::Driven;
        st.cycle = true;
        if (!ref(&st.driver) || !isMark(peek(), ")")) { if (ok()) fail("cycle(&x): a step each time &x comes round"); return; }
        i_++;
      } else if (a->t->kind == Token::Name) {
        st.kind = Step::Driven;
        ref(&st.driver);
        // (a tap of another meter, `&clave:pulse`: its level after a colon)
        if (isMark(peek(), ":") && touching(&line_->tokens[i_ - 1], peek())) {
          const At* w = peek(1);
          if (!w || !(isWord(w, "pulse") || isWord(w, "beat")) || !touching(peek(), w)) { fail("a tap of another meter: &" + st.driver.name + ":pulse or :beat (a note value isn't read yet)"); return; }
          st.kind = Step::Tap;
          st.hasMeter = true;
          st.meter = st.driver;
          st.driver = Ref();
          st.name = w->spelled;
          i_ += 2;
        }
      } else {
        st.kind = Step::Tap;
        st.name = a->spelled;
        i_++;
      }
      if (!chain(st)) return;
      // %n: from its top every n steps; a tap's %nm, every n bars
      if (isMark(peek(), "%") && touching(&line_->tokens[i_ - 1], peek())) {
        i_++;
        // (its count and its m written together, however the tokens split them: `%12m`)
        std::string w = peek() ? peek()->spelled : "";
        i_++;
        while (peek() && touching(&line_->tokens[i_ - 1], peek()) && peek()->t->kind != Token::Mark) w += peek()->spelled, i_++;
        const bool bars = !w.empty() && w.back() == 'm';
        if (bars) w.pop_back();
        char* end = nullptr;
        const long k = std::strtol(w.c_str(), &end, 10);
        if (w.empty() || *end || k < 1 || (bars && st.kind != Step::Tap)) { fail("%n restarts a clock every n of its steps (a tap's %nm, every n bars)"); return; }
        st.restart = static_cast<int>(k);
        st.restartBars = bars;
      }
      return;
    }
    if (isWord(a, "free") && isMark(peek(1), "(")) {
      // free(default, lo..hi[, unit=u]): a rate left to the performer, its default playing (free.ts parseFree)
      i_ += 2;
      double lo = 0, hi = 0;
      if (!number(&v) || !isMark(peek(), ",")) { fail("free(default, lo..hi) on a rate"); return; }
      i_++;
      if (!number(&lo) || !isMark(peek(), "..")) { fail("free(…): a range lo..hi"); return; }
      i_++;
      if (!number(&hi)) { fail("free(…): a range lo..hi"); return; }
      Free f;
      f.key = whole ? "loop" : "step";
      f.value = v, f.lo = lo, f.hi = hi;
      if (isMark(peek(), ",") && isKey(peek(1), "unit")) {
        i_ += 2;
        const At* u = peek();
        // (a rate's unit: its numbers a second, the slider's in the unit, rounded to 12 digits as cells does)
        static const struct { const char* name; double times, per; } UNITS[] = {{"bpm", 1, 60}, {"hz", 1, 1}, {"min", 1, 60}, {"h", 1, 3600}, {"d", 1, 86400}, {"wk", 1, 604800}, {"k", 1000, 1}};
        const char* name = u ? u->spelled.c_str() : "";
        bool known = false;
        for (const auto& k : UNITS)
          if (std::strcmp(k.name, name) == 0) {
            auto back = [&](double n) {
              char buf[40];
              std::snprintf(buf, sizeof buf, "%.12g", n * k.per / k.times);
              return std::strtod(buf, nullptr);
            };
            f.value = back(f.value), f.lo = back(f.lo), f.hi = back(f.hi), f.unit = k.name;
            known = true;
          }
        if (!known) { fail(std::string("unit=") + name + ": a rate's unit"); return; }
        i_++;
      }
      if (!isMark(peek(), ")")) { fail("free(…) on a rate: its default, a range and a unit are read; names or more are not yet"); return; }
      i_++;
      st.kind = Step::Rate;
      st.perSecond = v;
      st.hasFree = true;
      st.free = f;
      return;
    }
    fail(std::string(whole ? "loop=" : "step=") + (a ? a->spelled : "") + " is not profile 0");
  }

  // A time's chain, `*2`, `/4*3`: each written against what is before it.
  bool chain(Step& st) {
    while ((isMark(peek(), "*") || isMark(peek(), "/")) && touching(&line_->tokens[i_ - 1], peek())) {
      const char op = peek()->spelled[0];
      i_++;
      double v;
      if ((!freeNumber("param", "by", false, false, &v) && !number(&v)) || !(v > 0)) { fail("a positive number after * or /"); return false; }
      st.chain.emplace_back(op, v);
      st.ratio = op == '*' ? st.ratio * v : st.ratio / v;
    }
    return true;
  }

  // The tokens written together from the k-th on, but for the marks of a chain, as one word (`8n.`, `120bpm`); `n`, how many.
  std::string together(size_t k, size_t* n) const {
    std::string w;
    *n = 0;
    for (const At* a = peek(k); a && (!*n || touching(peek(k + *n - 1), a)) && (a->t->kind != Token::Mark || a->spelled == "."); a = peek(k + *n)) w += a->spelled, ++*n;
    return w;
  }
  // A word that is a number and the unit after it.
  static bool numberIn(const std::string& w, double* v, std::string* unit) {
    size_t k = 0;
    while (k < w.size() && (std::isdigit(static_cast<unsigned char>(w[k])) || w[k] == '.')) k++;
    if (!k || k == w.size()) return false;
    *v = std::strtod(w.substr(0, k).c_str(), nullptr);
    *unit = w.substr(k);
    return true;
  }
  static bool isTap(const std::string& w) { return w == "pulse" || w == "beat" || w == "1m" || noteWhole(w) > 0; }

  // A length given as a time (cell.ts readLength, decision 154): a tap (8n, &bar:4n), a cell's step (&bar*2) or its lap
  // (cycle(&bar)), kept as its clock, or a number with its unit, its seconds. False, reading nothing, for a plain number
  // or what moves it.
  bool length(Cell& c, const std::string& key) {
    const At* a = peek();
    Step st;
    size_t n = 0;
    const std::string w = together(0, &n);
    if (isTap(w)) {
      st.kind = Step::Tap;
      st.name = w;
      i_ += n;
    } else if (isWord(a, "cycle") && isMark(peek(1), "(") && touching(a, peek(1))) {
      i_ += 2;
      st.kind = Step::Driven;
      st.cycle = true;
      if (!ref(&st.driver) || !isMark(peek(), ")")) { if (ok()) fail("cycle(&x): as long as &x takes to come round"); return false; }
      i_++;
    } else if (a->t->kind == Token::Name && isMark(peek(1), ":") && touching(a, peek(1))) {
      const std::string tap = together(2, &n);
      if (!isTap(tap)) { fail(key + "=" + a->spelled + ":" + tap + ": a meter's pulse, beat or note value"); return false; }
      st.kind = Step::Tap;
      st.name = tap;
      st.hasMeter = true;
      ref(&st.meter);
      i_ += 1 + n;
    } else if (a->t->kind == Token::Name && (isClocked(key) || ((isMark(peek(1), "*") || isMark(peek(1), "/")) && touching(a, peek(1)) && (isNumber(peek(2)) || isWord(peek(2), "free"))))) {
      st.kind = Step::Driven;
      ref(&st.driver);
    } else {
      double v;
      std::string unit;
      if (!numberIn(w, &v, &unit) || (unit != "s" && unit != "hz" && unit != "bpm")) return false;
      if (unit != "s" && !(v > 0)) { fail(key + "=" + w + ": a rate is above 0"); return false; }
      i_ += n;
      c.params.emplace_back(key, Value{true, unit == "s" ? v : unit == "hz" ? 1 / v : 1 / (v / 60), ""});
      return true;
    }
    if (!ok() || !chain(st)) return false;
    c.paramClocks.emplace_back(key, st);
    return true;
  }

  // readParam: a parameter's value.
  void param(Cell& c, const std::string& key) {
    const At* a = peek();
    if (!a) { fail("Expected a value after " + key + "="); return; }
    // a length given as a time (decision 154): glide=8n, attack=120bpm, delaytime=&bar*2
    if (isLength(key, c.map == "adsr")) {
      const bool taken = length(c, key);
      if (taken || !ok()) return;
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
        // (more cells, and numbers, multiplied: `level=&accent*&solo*.5`, the numbers its value, the cells its factors)
        bool scaled = false;
        double by = 1;
        while (isMark(peek(), "*")) {
          i_++;
          double v;
          if (isNumber(peek()) && number(&v)) { scaled = true, by *= v; continue; }
          Ref more;
          if (!ref(&more)) { if (ok()) fail("a cell or a number after *"); return; }
          pc.factors.push_back(more);
        }
        if (scaled) c.params.emplace_back(key, Value{true, by, ""});
        c.paramCells.emplace_back(key, pc);
        return;
      }
    }
    // left free, a slider: licence=free(.5, 0..1), a tapped line's swing=free(.5, .5...75), its default playing (free.ts
    // parseFree)
    if (isWord(a, "free") && isMark(peek(1), "(") && among(key, {"licence", "accents", "swing"})) {
      i_ += 2;
      Free f;
      f.key = "param", f.param = key;
      if (!number(&f.value) || !isMark(peek(), ",")) { fail("free(default, lo..hi)"); return; }
      i_++;
      if (!number(&f.lo) || !isMark(peek(), "..")) { fail("free(…): a range lo..hi"); return; }
      i_++;
      if (!number(&f.hi)) { fail("free(…): a range lo..hi"); return; }
      if (!isMark(peek(), ")")) { fail(key + "=free(…): its default and a range are read; a unit or names are not yet"); return; }
      i_++;
      c.params.emplace_back(key, Value{true, f.value, ""});
      c.frees.push_back(f);
      return;
    }
    // compressor=threshold:ratio:knee:attack:release (Strudel's): its parts as the compressor's parameters
    if (key == "compressor") {
      static const char* const PARTS[5] = {"compressor", "compressorRatio", "compressorKnee", "compressorAttack", "compressorRelease"};
      size_t save = i_;
      double v;
      int k = 0;
      while (k < 5 && number(&v)) {
        c.params.emplace_back(PARTS[k++], Value{true, v, ""});
        if (!(isMark(peek(), ":") && touching(&line_->tokens[i_ - 1], peek()))) break;
        i_++;
      }
      if (k > 1 || (k == 1 && (done() || !touching(&line_->tokens[i_ - 1], peek())))) return;
      c.params.resize(c.params.size() - k);
      i_ = save;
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
    // (a time as the meter's tap, `delaytime=8n.`, `=1m`, `=beat`: where it is no length)
    {
      size_t k = 0;
      while (k < word.size() && std::isdigit(static_cast<unsigned char>(word[k]))) k++;
      const std::string unit = word.substr(k);
      if (key != "s" && (word == "pulse" || word == "beat" || (k && (unit == "n" || unit == "n." || unit == "t" || unit == "m")))) {
        fail(key + "=" + word + ", a time read from the meter, is not read yet");
        return;
      }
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

  // A step of the braid (braid.ts parseToken): its atom, then its `!n` and `@n`; a `_` lengthens the step before it.
  // white(n), pink(n), brown(n, step), with a range lo..hi and brown its start after it (generators.ts parseNoise): its
  // values are laid in when the cell is read whole, on its seed= (bodyOf).
  void noise(Cell& c) {
    if (!c.blank) { fail("a noise is a whole braid: more beside it is not read yet"); return; }
    c.noise = peek()->spelled;
    i_ += 2;
    double v;
    if (!number(&v) || v != std::floor(v) || v < 2 || v > 100000) { fail(c.noise + "(n, …): n values, 2 or more"); return; }
    c.noiseN = static_cast<int>(v);
    if (c.noise == "brown") {
      if (!isMark(peek(), ",")) { fail("brown(n, step): a walk's step after its values"); return; }
      i_++;
      if (!freeNumber("param", "step", false, false, &c.noiseStep) && !number(&c.noiseStep)) { if (ok()) fail("brown(n, step): a walk's step, a share of its range"); return; }
      c.noiseHasStep = true;
    }
    if (isMark(peek(), ",")) {
      i_++;
      if (!number(&c.noiseLo) || !isMark(peek(), "..")) { fail(c.noise + "(…): a range lo..hi"); return; }
      i_++;
      if (!number(&c.noiseHi)) { fail(c.noise + "(…): a range lo..hi"); return; }
      c.noiseHasRange = true;
      if (c.noise == "brown" && isMark(peek(), ",")) {
        i_++;
        if (!number(&c.noiseFrom)) { fail("brown(n, step, lo..hi, start): where the walk starts"); return; }
        c.noiseHasFrom = true;
      }
    }
    if (!isMark(peek(), ")")) { fail("')' to close " + c.noise + "(…)"); return; }
    i_++;
    c.blank = false;
  }

  // euclid(k, n, r) (generators.ts parseEuclid): k hits spread over n steps, turned right by r; a number of it read
  // from a cell is filled as the piece is built (declare.ts meters), its call kept as written. Its numbers written, or
  // free(…) beside a cell read.
  void euclidOf(Cell& c) {
    if (!c.blank) { fail("euclid(…) is a whole braid: more beside it is not read yet"); return; }
    const At* head = peek();
    const int col = head->col;
    i_ += 2;
    Cell::Deferred d;
    d.generator = "euclid";
    std::vector<Free>* kept = frees_;
    std::vector<Free> dropped;
    frees_ = &dropped;  // (a deferred call's sliders are compile's to place: none on the cell as it is read)
    bool freed = false;
    for (;;) {
      double v;
      if (peek() && peek()->t->kind == Token::Name) {
        Cell::Read r;
        r.from = peek()->col - col;
        r.to = r.from + static_cast<int>(peek()->spelled.size());
        if (!ref(&r.ref) || !r.ref.slot.empty() || r.ref.moved()) { frees_ = kept; if (ok()) fail("euclid(…): a cell's name alone"); return; }
        d.args.push_back(-1 - static_cast<int>(d.reads.size()));
        d.reads.push_back(r);
      } else if (freeNumber("param", "args", true, false, &v)) {
        freed = true;
        d.args.push_back(static_cast<int>(std::round(v)));
      } else if (number(&v) && v == std::floor(v)) d.args.push_back(static_cast<int>(v));
      else { frees_ = kept; if (ok()) fail("a number in euclid(…)"); return; }
      if (!isMark(peek(), ",")) break;
      i_++;
    }
    frees_ = kept;
    if (!isMark(peek(), ")")) { fail("')' to close euclid(…)"); return; }
    const At* close = peek();
    i_++;
    if (d.args.size() < 2 || d.args.size() > 3) { fail("euclid(k, n): k hits spread evenly over n steps, euclid(k, n, shift) turned"); return; }
    d.col = col;
    d.len = close->col + 1 - col;
    d.call = line_->text.substr(static_cast<size_t>(col), static_cast<size_t>(d.len));
    if (d.reads.empty()) {
      if (freed) { fail("euclid(free(…), …) with no cell read is not read yet"); return; }
      const int k = d.args[0], n = d.args[1], r = d.args.size() > 2 ? d.args[2] : 0;
      if (!(n >= 1 && k >= 0)) { fail("euclid(k, n): k hits spread evenly over n steps (n or more: every step)"); return; }
      euclidSteps(k, n, r, &c.braid);
    } else {
      c.hasDeferred = true;
      c.deferredCall = d;
    }
    c.blank = false;
  }
  // euclid(k, n, r)'s n steps: a hit (0) or a rest each, turned right by r (generators.ts parseEuclid).
  static void euclidSteps(int k, int n, int r, std::vector<Atom>* out) {
    const std::vector<bool> p = bjorklund(std::min(k, n), n);
    for (int j = 0; j < n; j++) {
      Atom a;
      a.kind = p[static_cast<size_t>((((j - r) % n) + n) % n)] ? Atom::Note : Atom::Rest;
      out->push_back(a);
    }
  }

  // A braid left free (free.ts parseFree): `free(n, lo..hi)`, a value its slider plays; `free(0 2 4 ~)`, steps a
  // performer may rewrite, played as written. Its steps, and a slider of the cell's (Cell.frees).
  void freeBraid(Cell& c) {
    const size_t open = i_ + 1;
    size_t close = 0;
    int depth = 0;
    for (size_t k = open; k < end_; k++) {
      const At& t = line_->tokens[k];
      if (t.t->kind == Token::Mark && t.spelled == "(") depth++;
      else if (t.t->kind == Token::Mark && t.spelled == ")" && --depth == 0) { close = k; break; }
    }
    if (!close) { fail("')' to close free(…)"); return; }
    i_ = open + 1;
    // a value, a step among others or alone: free(default, lo..hi)
    if ((isNumber(peek()) && isMark(peek(1), ",")) || (isMark(peek(), "-") && isNumber(peek(1)) && touching(peek(), peek(1)) && isMark(peek(2), ","))) {
      Free f;
      f.key = "param", f.param = "value";
      number(&f.value);
      i_++;
      if (!number(&f.lo) || !isMark(peek(), "..")) { fail("free(…): a range lo..hi"); return; }
      i_++;
      if (!number(&f.hi)) { fail("free(…): a range lo..hi"); return; }
      if (i_ != close) { fail("free(default, lo..hi): a unit or names are not read yet"); return; }
      i_ = close + 1;
      Atom at;
      at.value = f.value;
      c.braid.push_back(at);
      c.blank = false;
      c.frees.push_back(f);
      return;
    }
    // steps, as written
    if (!c.blank) { fail("a braid left free, free(0 2 4 ~), is a whole braid: nothing beside it"); return; }
    const size_t saveEnd = end_;
    end_ = close;
    while (ok() && i_ < end_) step(c);
    end_ = saveEnd;
    if (!ok()) return;
    i_ = close + 1;
    Free f;
    f.key = "braid", f.played = false;
    for (const Atom& x : c.braid) f.hi += x.repeat * x.elongate;
    const int from = line_->tokens[open].col + 1, to = line_->tokens[close].col;
    std::string body = line_->text.substr(from, to - from);
    const size_t a = body.find_first_not_of(' '), z = body.find_last_not_of(' ');
    f.braid = a == std::string::npos ? "" : body.substr(a, z - a + 1);
    c.frees.push_back(f);
  }

  // fill(fragment, name, &clock) at the head of a braid (decision 085, plugin-wire.md): a marker, the braid after it its
  // first answer as written
  void fillOf(Cell& c) {
    if (!c.blank || c.hasFill) { fail("fill(…) heads its braid"); return; }
    i_ += 2;
    auto written = [&](std::string* out) {  // (not `word`: Arduino's macro of that name)
      const At* a = peek();
      if (!a || !(a->t->kind == Token::Word || a->t->kind == Token::PoolWord || a->t->kind == Token::Name)) return false;
      // (a name of several tokens written together, `five_to_twelve`)
      *out = a->spelled;
      i_++;
      while (peek() && touching(&line_->tokens[i_ - 1], peek()) && !isMark(peek(), ",") && !isMark(peek(), ")")) out->append(peek()->spelled), i_++;
      return true;
    };
    if (!written(&c.fill.fragment) || !isMark(peek(), ",")) { fail("fill(fragment, name, &clock)"); return; }
    i_++;
    if (!written(&c.fill.name)) { fail("fill(fragment, name, &clock)"); return; }
    if (isMark(peek(), ",")) {
      i_++;
      Ref r;
      if (!ref(&r)) return;
      c.fill.clock = r.name;
    }
    if (!isMark(peek(), ")")) { fail("')' to close fill(…)"); return; }
    i_++;
    c.hasFill = true;
  }

  void step(Cell& c) {
    const At* a = peek();
    if (c.scan) { fail("more in a braid after its scale(…) or even(…) is not read yet"); return; }
    // generators (generators.ts): a meter's levels, a scale over its key
    if (a && a->t->kind == Token::Word && isMark(peek(1), "(") && touching(a, peek(1))) {
      if (a->spelled == "meter") return meter(c);
      if (a->spelled == "scale") return scale(c);
      if (a->spelled == "even") {
        // a braid of even's places as intervals (a scan, as scale(…)'s): the whole braid
        if (!c.blank) { fail("even(…) with more in its braid is not read yet"); return; }
        int k, n, phase;
        if (!even(&k, &n, &phase)) return;
        evenSteps(k, n, phase, &c.scanSteps);
        c.scan = true;
        c.blank = false;
        return;
      }
      if (a->spelled == "scan") {
        // scan(2 1 2 2 1 2 2): a necklace of intervals written out (generators.ts scan), each `!n` repeated; the whole braid
        if (!c.blank) { fail("scan(…) with more in its braid is not read yet"); return; }
        i_ += 2;
        while (ok() && i_ < end_ && !isMark(peek(), ")")) {
          double v;
          if (!number(&v) || !(v > 0)) { fail("scan(…): positive numbers, each !n repeated"); return; }
          int times = 1;
          if (isMark(peek(), "!") && isNumber(peek(1))) {
            times = static_cast<int>(peek(1)->t->value);
            i_ += 2;
          }
          for (int r = 0; r < std::max(1, times); r++) c.scanSteps.push_back(v);
        }
        if (!isMark(peek(), ")") || c.scanSteps.empty()) { fail("')' to close scan(…)"); return; }
        i_++;
        c.scan = true;
        c.blank = false;
        return;
      }
      if (a->spelled == "free") return freeBraid(c);
      if (a->spelled == "fill") return fillOf(c);
      if (among(a->spelled, {"white", "pink", "brown"})) return noise(c);
      if (a->spelled == "euclid") return euclidOf(c);
      if (among(a->spelled, {"up", "down", "updown", "played", "pick", "figure"})) return figure(c);
      if (a->spelled == "spell") return spell(c);
      if (a->spelled == "inverse" || a->spelled == "degree") {
        Atom at;
        if (!operation(&at)) return;
        modifiers(&at);
        if (!ok()) return;
        c.braid.push_back(at);
        c.blank = false;
        return;
      }
      fail(a->spelled + "(…) is not profile 1 yet");
      return;
    }
    if (isMark(a, "_") || ((a->t->kind == Token::Word || a->t->kind == Token::PoolWord) && a->spelled == "_")) {
      i_++;
      if (c.braid.empty()) { fail("_ lengthens the step before it: 0 _ _ is 0@3"); return; }
      if (c.braid.back().repeat != 1) { fail("_ after x!n would lengthen only the last copy: write the copies out, or x@n"); return; }
      c.braid.back().elongate++;
      return;
    }
    // (a text, `&names "A B C"`: a cell of text, the whole of its braid, read by a spell)
    if (a && a->t->kind == Token::Text && c.blank && !c.hasText && i_ + 1 == end_) {
      c.hasText = true;
      c.text = a->spelled.size() >= 2 ? a->spelled.substr(1, a->spelled.size() - 2) : a->spelled;
      i_++;
      return;
    }
    Atom at;
    if (!atom(&at)) {
      if (ok()) fail("'" + (a ? a->spelled : std::string()) + "' in a braid is not profile 1");
      return;
    }
    modifiers(&at);
    if (!ok()) return;
    c.braid.push_back(at);
    c.blank = false;
  }

  // A step's modifiers (braid.ts parseToken): its euclid `(k,n,r)` straight after it, then `!n`, `@n`, `*n`, `/n` and
  // `?`, each at most once. A euclid or a /n holds the step in a subsequence of its own (one already is one: on it).
  void modifiers(Atom* at) {
    int euclid[3] = {0, 0, 0};
    bool struck = false;
    int slow = 0;
    std::vector<Atom::By> shaped;  // (what shapes the step as a whole)
    if (isMark(peek(), "(") && touching(&line_->tokens[i_ - 1], peek())) {
      i_++;
      if (isWord(peek(), "even")) { fail("x(even(k, n, p)) is not read yet"); return; }
      int count = 0;
      for (;;) {
        double v;
        if (count < 3 && isCell(peek())) {
          if (!shape("x(k, n, r)", 1, static_cast<Atom::By::Place>(Atom::By::Hits + count), &shaped)) return;
          euclid[count++] = 1;
          if (isMark(peek(), ",")) { i_++; continue; }
          break;
        }
        if (count == 3 || !number(&v) || v != std::floor(v)) { fail("x(k, n, r): whole numbers"); return; }
        euclid[count++] = static_cast<int>(v);
        if (isMark(peek(), ",")) { i_++; continue; }
        break;
      }
      if (!isMark(peek(), ")") || count < 2) { fail("')' to close x(k, n, r)"); return; }
      i_++;
      if (!(euclid[1] >= 1 && euclid[1] <= 1024 && euclid[0] >= 0)) { fail("x(k, n, r): k hits spread evenly over n parts of the step (n or more: every part)"); return; }
      euclid[0] = std::min(euclid[0], euclid[1]);
      struck = true;
    }
    if (!modifiersAfter(at, &slow, &shaped)) return;
    if (!struck && !slow) return void(at->by.insert(at->by.end(), shaped.begin(), shaped.end()));
    if (at->kind != Atom::Seq || at->held) {
      // (held bare in a subsequence of its own: the step's own counts and gain stay on it, outside)
      Atom inner = *at;
      inner.repeat = inner.elongate = inner.subdivide = 1;
      inner.chancy = false;
      inner.chanceBy.clear(), inner.countBy.clear();
      inner.hasLevel = false, inner.level = 1;
      Atom outer;
      outer.kind = Atom::Seq;
      outer.held = true;
      outer.layers.push_back({inner});
      outer.repeat = at->repeat, outer.elongate = at->elongate, outer.subdivide = at->subdivide;
      outer.chancy = at->chancy, outer.chance = at->chance, outer.chanceBy = at->chanceBy;
      outer.countBy = at->countBy;
      outer.hasLevel = at->hasLevel, outer.level = at->level;
      *at = outer;
    }
    at->by.insert(at->by.end(), shaped.begin(), shaped.end());
    if (slow) at->slow = slow;
    if (struck) strikes(at, euclid[0], euclid[1], euclid[2]);
  }
  // A step's euclid (braid.ts parseEuclidOn): Bjorklund's pattern turned right by r (generators.ts bjorklund).
  static void strikes(Atom* at, int k, int n, int r) {
    at->euclidK = k, at->euclidN = n, at->euclidR = r;
    at->hits.clear();
    const std::vector<bool> p = bjorklund(k, n);
    for (int j = 0; j < n; j++)
      if (p[static_cast<size_t>((((j - r) % n) + n) % n)]) at->hits.push_back(j);
  }

  // A noise's n values from a seed (generators.ts noiseValues, seeded.ts mulberry32 over a 32-bit FNV-1a of
  // `colour|seed`), each to six places, laid on −1 … 1 or the range.
  static std::vector<double> noiseValues(const std::string& color, int n, long seed, double step, bool hasRange, double lo, double hi, bool hasFrom, double from) {
    uint32_t h = 0x811c9dc5u;
    for (char ch : color + "|" + std::to_string(seed)) h = (h ^ static_cast<uint8_t>(ch)) * 0x01000193u;
    uint32_t a = h;
    auto draw = [&]() {
      a = a + 0x6d2b79f5u;
      uint32_t t = (a ^ (a >> 15)) * (1u | a);
      t = (t + ((t ^ (t >> 7)) * (61u | t))) ^ t;
      return static_cast<double>(t ^ (t >> 14)) / 4294967296.0;
    };
    std::vector<double> unit;
    if (color == "white")
      for (int i = 0; i < n; i++) unit.push_back(draw());
    else if (color == "pink") {
      const int rows = std::max(1, static_cast<int>(std::ceil(std::log2(n))));
      std::vector<double> held;
      for (int j = 0; j < rows; j++) held.push_back(draw());
      for (int i = 0; i < n; i++) {
        for (int j = 0; j < rows; j++)
          if (i > 0 && i % (1 << j) == 0) held[static_cast<size_t>(j)] = draw();
        double sum = 0;
        for (double x : held) sum += x;
        unit.push_back(sum / rows);
      }
    } else {
      const double l = hasRange ? lo : -1, hh = hasRange ? hi : 1;
      std::vector<double> walk{!hasFrom || hh == l ? .5 : (from - l) / (hh - l)};
      for (int i = 1; i <= n; i++) walk.push_back(walk[static_cast<size_t>(i - 1)] + (2 * draw() - 1) * step);
      const double drift = walk[static_cast<size_t>(n)] - walk[0];
      auto fold = [](double x) {
        const double m = std::fmod(std::fmod(x, 2) + 2, 2);
        return m <= 1 ? m : 2 - m;
      };
      for (int i = 0; i < n; i++) unit.push_back(fold(walk[static_cast<size_t>(i)] - (drift * i) / n));
    }
    const double L = hasRange ? lo : -1, H = hasRange ? hi : 1;
    std::vector<double> out;
    for (double x : unit) out.push_back(std::stod(toFixed(L + (H - L) * x, 6)) + 0.0);
    return out;
  }

  // generators.ts bjorklund: k hits and n − k rests, the leftovers paired again and again until one group is left.
  static std::vector<bool> bjorklund(int k, int n) {
    if (k <= 0) return std::vector<bool>(static_cast<size_t>(n), false);
    std::vector<std::vector<bool>> a(static_cast<size_t>(k), std::vector<bool>{true}), b(static_cast<size_t>(n - k), std::vector<bool>{false});
    while (b.size() > 1) {
      const size_t m = std::min(a.size(), b.size());
      std::vector<std::vector<bool>> paired(m), rest;
      for (size_t i = 0; i < m; i++) {
        paired[i] = a[i];
        paired[i].insert(paired[i].end(), b[i].begin(), b[i].end());
      }
      rest = a.size() > m ? std::vector<std::vector<bool>>(a.begin() + static_cast<long>(m), a.end()) : std::vector<std::vector<bool>>(b.begin() + static_cast<long>(m), b.end());
      a = paired;
      b = rest;
    }
    std::vector<bool> out;
    for (const auto& g : a) out.insert(out.end(), g.begin(), g.end());
    for (const auto& g : b) out.insert(out.end(), g.begin(), g.end());
    return out;
  }

  static bool isCell(const At* a) { return a && a->t->kind == Token::Name; }
  // A cell's name where a number that shapes a step would be (`x!&n`, `&x[&a:&b]`): noted as a hole, and on the step.
  bool shape(const char* form, double placeholder, Atom::By::Place place, std::vector<Atom::By>* by) {
    Atom::By b;
    b.place = place;
    if (!hole(form, placeholder, &b.cell)) return false;
    cell_->holes.back().shapes = true;
    by->push_back(b);
    return true;
  }

  // A cell's name where a step's number would be (`x*&r`, `x?&p`), noted as a hole of the cell being read: the cell.
  bool hole(const char* form, double placeholder, std::string* by) {
    if (!cell_) { fail(std::string(form) + " read from a cell here is not read yet"); return false; }
    Cell::Hole h;
    h.from = peek()->col, h.to = peek()->col + static_cast<int>(peek()->spelled.size());
    if (!ref(&h.ref) || !h.ref.slot.empty() || h.ref.moved()) { if (ok()) fail(std::string(form) + " read from a cell: its name alone"); return false; }
    h.form = form, h.placeholder = placeholder;
    cell_->holes.push_back(h);
    *by = h.ref.name;
    return true;
  }

  bool modifiersAfter(Atom* at, int* slow, std::vector<Atom::By>* by) {
    bool seen[4] = {false, false, false, false};
    while (peek() && touching(&line_->tokens[i_ - 1], peek()) && peek()->t->kind == Token::Mark) {
      const std::string m = peek()->spelled;
      if (m == "?") {
        // x?: dropped by chance (the cell's chance=), x?p: with p
        if (at->chancy) { fail("'?' can only appear once per step"); return false; }
        i_++;
        at->chancy = true;
        at->chance = NAN;
        if (peek() && touching(&line_->tokens[i_ - 1], peek()) && isNumber(peek())) number(&at->chance);
        else if (peek() && peek()->t->kind == Token::Name && touching(&line_->tokens[i_ - 1], peek())) {
          // (x?&p: a chance read from a cell at each step, decision 143; its place holds 0 as the piece is built)
          if (!hole("x?p", 0, &at->chanceBy)) return false;
          at->chance = 0;
        }
        continue;
      }
      if (m == "(") { fail("a euclid goes straight after its step, before its other modifiers: 0(3,8)*2"); return false; }
      if (m != "!" && m != "@" && m != "*" && m != "/") return true;
      const int which = m == "!" ? 0 : m == "@" ? 1 : m == "*" ? 2 : 3;
      if (seen[which]) { fail("'" + m + "' can only appear once per step"); return false; }
      seen[which] = true;
      i_++;
      if (which == 2 && peek() && peek()->t->kind == Token::Name && touching(&line_->tokens[i_ - 1], peek())) {
        // (a ratchet read from a cell at each step, decision 143: its place holds 1 as the piece is built)
        if (!hole("x!n \u00b7 x@n \u00b7 x*n \u00b7 x/n", 1, &at->countBy)) return false;
        at->subdivide = 1;
        continue;
      }
      if (isCell(peek()) && touching(&line_->tokens[i_ - 1], peek())) {
        // (straight after a number, `4/&f`, it is filled as the number's own fraction, 4/2)
        const At& before = line_->tokens[i_ - 2];
        const bool own = which == 3 && at->kind == Atom::Note && isNumber(&before) && !by->size() && at->repeat * at->elongate * at->subdivide == 1 && !at->chancy && at->countBy.empty();
        if (own) {
          if (!shape("x!n \u00b7 x@n \u00b7 x*n \u00b7 x/n", 1, Atom::By::Over, by)) return false;
        } else if (!shape("x!n \u00b7 x@n \u00b7 x*n \u00b7 x/n", 1, which == 0 ? Atom::By::Repeat : which == 1 ? Atom::By::Elongate : Atom::By::Slow, by)) return false;
        if (which == 3) *slow = 1;
        continue;
      }
      double n;
      if (!number(&n) || n != std::floor(n) || n < 1 || n > 1024) { fail("a count after " + m); return false; }
      const int k = static_cast<int>(n);
      if (which == 0) at->repeat = k;
      else if (which == 1) at->elongate = k;
      else if (which == 2) at->subdivide = k;
      else *slow = k;
    }
    return true;
  }

  // A step's atom: a number and its accidentals, a note's name, a rest, a cell, a chord or a mix.
  bool atom(Atom* at) {
    const At* a = peek();
    if (!a) return false;
    double v;
    if (number(&v)) {
      at->kind = Atom::Note;
      // (`9/8`, a number's own n/d: a fraction, its value 1.125, scanner.ts num; `[0]/2` slows)
      double d;
      if (isMark(peek(), "/") && touching(&line_->tokens[i_ - 1], peek()) && isNumber(peek(1)) && touching(peek(), peek(1))) {
        i_++;
        number(&d);
        if (d == 0) { fail("a fraction n/d: d not 0"); return false; }
        v /= d;
      }
      at->value = v;
      // its accidentals, written against it: # or s up, b or f down (`4####`, `6s`)
      while (peek() && touching(&line_->tokens[i_ - 1], peek())) {
        const At* x = peek();
        if (isMark(x, "#")) { at->alter++; i_++; continue; }
        if ((x->t->kind == Token::Word || x->t->kind == Token::PoolWord) && x->spelled.find_first_not_of("#bsf") == std::string::npos) {
          for (char ch : x->spelled) at->alter += ch == '#' || ch == 's' ? 1 : -1;
          i_++;
          continue;
        }
        break;
      }
      return true;
    }
    if (isMark(a, "~")) {
      i_++;
      at->kind = Atom::Rest;
      return true;
    }
    if (a->t->kind == Token::Name || (a->t->kind == Token::Char && a->spelled == "&")) return cellStep(at);
    if (isMark(a, "[")) return bracket(at);
    if (isMark(a, "<") || isMark(a, "<<")) return sequence(at, ">");
    // a mode's name, its phase of the diatonic (braid.ts MODE_WORD, modes.ts MODE_WORDS)
    if (a->t->kind == Token::Word || a->t->kind == Token::PoolWord) {
      static const std::pair<const char*, int> MODE_WORDS[] = {{"locrian", 0}, {"phrygian", 1}, {"aeolian", 2}, {"minor", 2}, {"dorian", 3},
                                                              {"mixolydian", 4}, {"ionian", 5}, {"major", 5}, {"lydian", 6}};
      for (const auto& [w, v] : MODE_WORDS)
        if (a->spelled == w) {
          i_++;
          at->kind = Atom::Note;
          at->value = v;
          at->mode = true;
          return true;
        }
    }
    // a note by name, a pitch: C, F#, Bb3 (its octave 4 left out)
    double pitch;
    if (noteName(&pitch)) {
      at->kind = Atom::Note;
      at->value = pitch;
      at->pitched = true;
      return true;
    }
    return false;
  }

  // A note's name as one token or several written together (`D`, `F#`, `Bb3`): its pitch, C4 at 0 (pitchOfName).
  bool noteName(double* pitch) {
    const At* a = peek();
    if (!a || (a->t->kind != Token::Word && a->t->kind != Token::PoolWord)) return false;
    size_t k = i_;
    std::string name = a->spelled;
    k++;
    while (k < end_ && touching(&line_->tokens[k - 1], &line_->tokens[k]) &&
           (isMark(&line_->tokens[k], "#") || isMark(&line_->tokens[k], "-") || isNumber(&line_->tokens[k]) || line_->tokens[k].t->kind == Token::Word ||
            line_->tokens[k].t->kind == Token::PoolWord))
      name += line_->tokens[k++].spelled;
    static const int LETTER[7] = {9, 11, 0, 2, 4, 5, 7};  // A to G
    if (name.empty() || name[0] < 'A' || name[0] > 'G') return false;
    size_t j = 1;
    int p = LETTER[name[0] - 'A'];
    if (j < name.size() && (name[j] == '#' || name[j] == 'b')) p += name[j++] == '#' ? 1 : -1;
    int octave = 4;
    if (j < name.size()) {
      const std::string rest = name.substr(j);
      char* e = nullptr;
      const long o = std::strtol(rest.c_str(), &e, 10);
      if (rest.empty() || *e) return false;
      octave = static_cast<int>(o);
    }
    *pitch = p + 12 * (octave - 4);
    i_ = k;
    return true;
  }

  // inverse(&a), degree(&a, n), nested (braid.ts parseRefOrOperation): the values of a cell spliced in, v -> mul·v + add,
  // the outer after the inner.
  bool operation(Atom* at) {
    const At* a = peek();
    if (!a || a->t->kind != Token::Word || !isMark(peek(1), "(") || !touching(a, peek(1))) return cellStep(at);
    const bool inverse = a->spelled == "inverse";
    if (!inverse && a->spelled != "degree") { fail(a->spelled + "(…) of a cell is not read yet"); return false; }
    i_ += 2;
    if (!operation(at)) return false;
    if (inverse) at->mul = -at->mul, at->degree = -at->degree;
    else {
      double n;
      if (!isMark(peek(), ",")) { fail("degree(&cell, n): a cell, then how many steps of its table up"); return false; }
      i_++;
      if (!number(&n) || n != std::floor(n)) { fail("degree(&" + at->ref.name + ", n) moves it n whole steps; one left free is not read yet"); return false; }
      at->degree += static_cast<int>(n);
    }
    if (!isMark(peek(), ")")) { fail("')' to close " + a->spelled + "(…)"); return false; }
    i_++;
    return true;
  }

  // A cell spliced in: `&a`, a pick `&a[::-1]` or turn `&a[<<]`, moved `&a^1` or `&a^$-2`, a hit's gain `&bd:0:.4`.
  bool cellStep(Atom* at) {
    at->kind = Atom::Cellref;
    const At* a = peek();
    const At* slot = peek(2);
    const bool named = slot && (slot->t->kind == Token::Word || slot->t->kind == Token::PoolWord) && isMark(peek(3), "]");
    if (a->t->kind == Token::Name && isMark(peek(1), "[") && touching(a, peek(1)) && !named) {
      // &a[>>n], &a[<<n]: turned; &a[i], &a[from:to:step], `$` before them as written (scanner.ts ref)
      at->ref.name = a->spelled.substr(1);
      i_ += 2;
      if (!pickOrTurn(at->ref.name, &at->pick, &at->shift, &at->by)) return false;
    } else if (!ref(&at->ref)) return false;
    // moved: `^n` degrees, `^$n` grid steps (scanner.ts transposition), one per reference
    if ((isMark(peek(), "^") || isMark(peek(), "^$")) && touching(&line_->tokens[i_ - 1], peek())) {
      const bool grid = peek()->spelled == "^$";
      i_++;
      double n = 0;
      if (isCell(peek())) {
        if (!shape("&x^n \u00b7 &x^$n \u00b7 degree(&x, n)", 0, grid ? Atom::By::Grid : Atom::By::Degree, &at->by)) return false;
      } else if (!number(&n) || n != std::floor(n)) {
        fail("&" + at->ref.name + (grid ? "^$n" : "^n") + " moves it by a whole number written there; another is profile 3");
        return false;
      }
      (grid ? at->transpose : at->degree) = static_cast<int>(n);
    }
    // its fields: :0, then its gain (level.ts parseFields)
    if (isMark(peek(), ":") && touching(&line_->tokens[i_ - 1], peek())) {
      i_++;
      double n;
      if (!number(&n) || n != 0) { fail("a hit is &" + at->ref.name + ":0:gain, its number 0"); return false; }
      if (isMark(peek(), ":") && touching(&line_->tokens[i_ - 1], peek())) {
        i_++;
        if (!number(&at->level)) { fail("a hit's gain: a number, &" + at->ref.name + ":0:.3"); return false; }
        at->hasLevel = true;
      }
    }
    return true;
  }

  // Whether `[…]` up to `close` is a subsequence: two of its steps side by side, apart, with no operator between them
  // (`[0 2]`, `[&sd &sd]`); a chord (`[0,2,4]`) or a mix (`[&a * .5, &b]`) has none.
  bool subsequence(size_t close) const {
    auto op = [&](const At& x) {
      return isMark(&x, ",") || isMark(&x, "|") || isMark(&x, "*") || isMark(&x, "+") || isMark(&x, "-") || isMark(&x, "/") || isMark(&x, "(") ||
             isMark(&x, ")");
    };
    int depth = 0, parens = 0;
    const At* last = nullptr;  // (the last token at the bracket's own depth, a nested bracket's close standing for it)
    for (size_t k = i_ + 1; k < close; k++) {
      const At& x = line_->tokens[k];
      // (inside parentheses < and > compare, `(&x >= .25)`: no alternation there)
      if (isMark(&x, "(")) parens++;
      if (isMark(&x, ")")) parens--;
      const bool opens = isMark(&x, "[") || (!parens && isMark(&x, "<")) || isMark(&x, "(");
      const bool closes = isMark(&x, "]") || ((!parens || isMark(&x, ")")) && isMark(&x, ">")) || isMark(&x, ")");
      if (depth == 0 && last && !touching(last, &x) && !op(*last) && !op(x)) return true;
      if (opens) depth++;
      if (closes) depth--;
      if (depth == 0) last = &x;
      else if (opens && depth == 1) last = nullptr;
    }
    return false;
  }

  // Whether `[…]` up to `close`, holding cells, is steps and no mix (mix.ts isMixChord, cells decision 155): one of its parts
  // several steps side by side, or a part no mix holds (a name with a chance, a repeat or a hold, an operation on a cell, a
  // number or a rest beside the cells); inside another bracket of steps, each but one of bare names, which the planner
  // reads once it knows what they are (`brackets`).
  bool cellSteps(size_t close) const {
    std::vector<std::vector<std::string>> parts(1);  // (its parts between commas, each as its items, apart from each other)
    int depth = 0;
    const At* last = nullptr;
    for (size_t k = i_ + 1; k < close; k++) {
      const At& x = line_->tokens[k];
      if (depth == 0 && isMark(&x, ",")) {
        parts.emplace_back();
        last = nullptr;
        continue;
      }
      if (!last || (depth == 0 && !touching(last, &x))) parts.back().emplace_back();
      parts.back().back() += x.spelled;
      if (isMark(&x, "[") || isMark(&x, "(")) depth++;
      else if (isMark(&x, "]") || isMark(&x, ")")) depth--;
      last = &x;
    }
    const auto at = [](const std::string& s, const char* set) { return s.find_first_of(set); };
    const auto op = [](const std::string& s) { return std::string("*+(-").find(s.front()) != std::string::npos || std::string("*+-").find(s.back()) != std::string::npos; };
    const auto named = [](const std::string& s) { return s.front() == '&'; };
    bool bare = true, loose = false;
    for (const auto& p : parts) {
      bare = bare && p.size() == 1 && named(p[0]) && at(p[0], "!*@?/") == std::string::npos;
      for (const std::string& s : p) loose = loose || op(s) || (at(s, "[*") != std::string::npos && s[at(s, "[*")] == '*');
    }
    if (inside_ && !bare) return true;
    for (const auto& p : parts) {
      if (p.size() > 1 && std::none_of(p.begin(), p.end(), op)) return true;
      if (p.size() != 1) continue;
      const std::string& s = p[0];
      const size_t m = at(s, "*!@?");
      // (a number a cell counts, with a chance, a repeat or a hold: `[0*&r?]`)
      const size_t n = at(s, "!@?(");
      if (n != std::string::npos && s[n] != '(' && std::string("-.0123456789").find(s.front()) != std::string::npos) return true;
      if (s.front() == '[' || (named(s) && m != std::string::npos && s[m] != '*') || (!loose && !named(s) && s.front() != '(')) return true;
    }
    return false;
  }

  // Past an alternation's bracket: one of two written together, `<<0 1> 2>`, `<2 <3 0>>`, is half of its token.
  void passHalf(const char* two) {
    if (isMark(peek(), two) && !half_) half_ = true;
    else half_ = false, i_++;
  }

  // `[a b, c]`, `[a b|c]` or `<a b>` (braid.ts parseBracket, parseAngle): its steps, read as a braid's, layer by layer.
  bool sequence(Atom* at, const char* closing) {
    at->kind = Atom::Seq;
    at->alt = closing[0] == '>';
    passHalf("<<");
    inside_++;
    const std::unique_ptr<int, void (*)(int*)> out(&inside_, [](int* n) { --*n; });
    at->layers.emplace_back();
    Cell layer;
    for (;;) {
      if (!ok()) return false;
      const At* x = peek();
      if (!x) { fail(std::string("'") + closing + "' to close the " + (at->alt ? "alternation" : "subsequence")); return false; }
      if (isMark(x, closing) || (at->alt && isMark(x, ">>"))) { passHalf(">>"); break; }
      if (isMark(x, "|") || isMark(x, ",")) {
        const bool bar = isMark(x, "|");
        if (bar && at->alt) { fail("a choice is written in brackets: [0 2|4]"); return false; }
        if (at->layers.size() > 1 && at->choose != bar) { fail("a bracket is a chord or a stack (commas) or a choice (bars), not both"); return false; }
        if (layer.braid.empty()) { fail(bar ? "a step before the bar: [0 2|4]" : "a step before the comma: [0 2, 4]"); return false; }
        at->choose = bar;
        at->layers.back() = layer.braid;
        at->layers.emplace_back();
        layer = Cell();
        i_++;
        continue;
      }
      step(layer);
      if (layer.scan) { fail("a generator in a subsequence is not read yet"); return false; }
    }
    if (layer.braid.empty()) { fail(at->alt ? "an empty alternation" : "an empty subsequence"); return false; }
    at->layers.back() = layer.braid;
    return ok();
  }

  // `[…]` (braid.ts parseBracket): a mix of cells (`[&a * .5, &b]`), else steps: of single plain numbers a chord
  // (`[0,2,4]`) or a choice of them (`[0|2|4]`), of anything else a subsequence, a stack or a choice of sequences.
  bool bracket(Atom* at) {
    size_t close = 0;
    bool cells = false, choice = false;
    int depth = 0;
    for (size_t k = i_; k < end_; k++) {
      const At& x = line_->tokens[k];
      if (isMark(&x, "[") || isMark(&x, "(")) depth++;
      else if (isMark(&x, "]") || isMark(&x, ")")) {
        if (--depth == 0) { close = k; break; }
      } else if (depth == 1 && isMark(&x, "|")) choice = true;
      if (x.t->kind == Token::Name || (x.t->kind == Token::Char && x.spelled == "&")) cells = true;
    }
    if (!close) { fail("']' to close the bracket"); return false; }
    if (cells && !choice && !subsequence(close) && !cellSteps(close)) return mix(at, close);
    if (!sequence(at, "]")) return false;
    // (numbers alone, one a layer: a chord, or a choice of notes)
    bool named = false;
    for (const auto& l : at->layers) {
      const Atom& n = l[0];
      if (l.size() != 1 || n.kind != Atom::Note || n.chancy || n.repeat * n.elongate * n.subdivide != 1 || !n.countBy.empty()) return true;
      named = named || n.pitched;
    }
    if (choice && named) return true;
    Atom one;
    one.kind = choice ? Atom::Choice : Atom::Chord;
    for (const auto& l : at->layers) {
      one.notes.push_back(l[0].value);
      one.alters.push_back(l[0].alter);
      one.pitchedNotes.push_back(l[0].pitched);
    }
    *at = std::move(one);
    return true;
  }

  // A mix (mix.ts parseMixChord): its terms between commas, each a sum of products of cells and numbers.
  bool mix(Atom* at, size_t close) {
    at->kind = Atom::Mix;
    i_++;
    for (;;) {
      Expr e;
      if (!sum(&e)) return false;
      at->terms.push_back(e);
      if (isMark(peek(), ",")) { i_++; continue; }
      if (i_ == close) { i_++; break; }
      fail("',' or ']' in the mix");
      return false;
    }
    // each term a product of factors, flat, where it is one (what profile 0 reads)
    for (const Expr& e : at->terms) {
      std::vector<Factor> fs;
      auto factor = [&](const Expr& x) {
        Factor f;
        if (x.kind == Expr::Cellref) f.isRef = true, f.ref = x.ref;
        else f.value = x.value;
        fs.push_back(f);
      };
      if (e.kind == Expr::Prod) {
        for (const Expr& x : e.items)
          if (x.kind == Expr::Num || x.kind == Expr::Cellref) factor(x);
      } else if (e.kind != Expr::Sum) factor(e);
      at->exprs.push_back(fs);
    }
    return true;
  }

  bool sum(Expr* e) {
    Expr first;
    if (!product(&first)) return false;
    if (!isMark(peek(), "+") && !isMark(peek(), "-")) return *e = first, true;
    e->kind = Expr::Sum;
    e->items.push_back(first);
    e->signs.push_back(1);
    while (isMark(peek(), "+") || isMark(peek(), "-")) {
      const int sign = peek()->spelled == "-" ? -1 : 1;
      i_++;
      Expr x;
      if (!product(&x)) return false;
      e->items.push_back(x);
      e->signs.push_back(sign);
    }
    return true;
  }

  bool product(Expr* e) {
    Expr first;
    if (!factor(&first)) return false;
    if (!isMark(peek(), "*")) return *e = first, true;
    e->kind = Expr::Prod;
    e->items.push_back(first);
    while (isMark(peek(), "*")) {
      i_++;
      Expr x;
      if (!factor(&x)) return false;
      e->items.push_back(x);
    }
    return true;
  }

  bool factor(Expr* e) {
    const At* a = peek();
    if (a && (a->t->kind == Token::Name || (a->t->kind == Token::Char && a->spelled == "&"))) {
      e->kind = Expr::Cellref;
      if (!ref(&e->ref, true)) return false;
      // (a hit's fields, `&hh:0:.3`: its gain, as in a braid; mix.ts parseExpr reads them on a term's cell)
      if (isMark(peek(), ":") && touching(&line_->tokens[i_ - 1], peek())) {
        i_++;
        double n;
        if (!number(&n) || n != 0) { fail("a hit is &" + e->ref.name + ":0:gain, its number 0"); return false; }
        if (isMark(peek(), ":") && touching(&line_->tokens[i_ - 1], peek())) {
          i_++;
          if (!number(&e->level)) { fail("a hit's gain: a number, &" + e->ref.name + ":0:.3"); return false; }
          e->hasLevel = true;
        }
      }
      return true;
    }
    if (number(&e->value)) {
      e->kind = Expr::Num;
      return true;
    }
    // (a gain left to the performer, `&i * free(.4, 0..1)`: its default a number here, its slider the piece's)
    if (isWord(a, "free") && isMark(peek(1), "(")) {
      if (!freeNumber("gain", "", false, true, &e->value)) { if (ok()) fail("free(…) in a mix: a gain, free(.4, 0..1)"); return false; }
      e->kind = Expr::Num;
      return true;
    }
    if (isMark(a, "(")) {
      // a group: a pitch sum, `(&tune + &bass - 12)`, 32 deep at most (mix.md)
      if (++groups_ > 32) { fail("groups nest 32 deep at most"); return false; }
      i_++;
      Expr inner;
      bool good = sum(&inner);
      // (a comparison, inside its parentheses alone, `(&x >= .25)`: mix.ts parseFactor)
      if (good && (isMark(peek(), ">") || isMark(peek(), "<"))) {
        std::string op = peek()->spelled;
        i_++;
        if (isMark(peek(), "=") && touching(&line_->tokens[i_ - 1], peek())) op += "=", i_++;
        Expr b;
        good = sum(&b);
        if (good) {
          Expr cmp;
          cmp.kind = Expr::Cmp;
          cmp.op = op;
          cmp.items.push_back(inner);
          cmp.items.push_back(b);
          inner = cmp;
        }
      }
      groups_--;
      if (!good) return false;
      if (!isMark(peek(), ")")) { fail("a group in a mix ends with )"); return false; }
      i_++;
      *e = inner;
      return true;
    }
    fail("a cell or a number in the mix");
    return false;
  }

  // meter("levels"): a bar as levels written out, one a step (generators.ts meterBraid; a signature or sizes, and a
  // step, aren't read yet): its numbers, and how many steps a beat (every mark but . and , starts one).
  // A signature's or sizes' grouping by rule (generators.ts groupingOf, contracts/meter v2): its pulses, their note
  // value and its groups in pulses; false where the text is neither.
  static bool groupingOf(const std::string& sig, int* pulses, int* unit, std::vector<int>* groups) {
    groups->clear();
    auto whole = [](const std::string& t, int* v) {
      if (t.empty() || t.size() > 3) return false;
      for (char ch : t)
        if (ch < '0' || ch > '9') return false;
      if (t[0] == '0') return false;
      return *v = std::atoi(t.c_str()), true;
    };
    auto unitOk = [](int u) { return u == 2 || u == 4 || u == 8 || u == 16 || u == 32; };
    const size_t slash = sig.find('/');
    const std::string head = sig.substr(0, slash);
    const std::string tail = slash == std::string::npos ? "" : sig.substr(slash + 1);
    if (head.find('+') != std::string::npos) {
      // sizes, `2+2+3`, of eighths, or of the denominator after a slash: each 2, 3, 4 or 6
      size_t a = 0;
      int sum = 0;
      for (;;) {
        const size_t b = head.find('+', a);
        int g;
        if (!whole(head.substr(a, b == std::string::npos ? std::string::npos : b - a), &g) || !(g == 2 || g == 3 || g == 4 || g == 6)) return false;
        groups->push_back(g);
        sum += g;
        if (b == std::string::npos) break;
        a = b + 1;
      }
      int u = 8;
      if (slash != std::string::npos && (!whole(tail, &u) || !unitOk(u))) return false;
      return *pulses = sum, *unit = u, true;
    }
    int x, u;
    if (slash == std::string::npos || !whole(head, &x) || !whole(tail, &u) || !unitOk(u) || x < 2 || x > 32) return false;
    *pulses = x, *unit = u;
    if (u >= 8) {
      const int k = (x + 2) / 3;
      std::vector<int> at;
      for (int j = 0; j < k; j++) at.push_back((j * x + k - 1) / k);
      for (int j = 0; j < k; j++) groups->push_back((j + 1 < k ? at[j + 1] : x) - at[j]);
    } else if (x % 3 == 0 && x >= 6) groups->assign(static_cast<size_t>(x / 3), 3);
    else groups->assign(static_cast<size_t>(x), 1);
    return true;
  }
  // The tier each group's start is on (generators.ts groupTiers): 0 the bar's, two or three groups flat under it, four or
  // more halved by even(2, count), each half again.
  static void groupTiers(int from, int to, int depth, std::vector<int>* tier) {
    (*tier)[static_cast<size_t>(from)] = std::min((*tier)[static_cast<size_t>(from)], depth);
    if (to - from <= 3) {
      for (int i = from + 1; i < to; i++) (*tier)[static_cast<size_t>(i)] = std::min((*tier)[static_cast<size_t>(i)], depth + 1);
      return;
    }
    const int cut = from + (to - from + 1) / 2;
    groupTiers(from, cut, depth + 1, tier);
    groupTiers(cut, to, depth + 1, tier);
  }
  // A meter's numbers, one a step (generators.ts meterTiers, numberOf): its tiers from the ends into five.
  static void meterNumbers(int pulses, int unit, const std::vector<int>& groups, int sub, std::vector<int>* out) {
    const double scale = unit >= 8 ? 1 : 8.0 / unit;
    std::vector<double> eighths;
    for (int g : groups) eighths.push_back(g * scale);
    std::vector<int> tree(eighths.size(), 1 << 20);
    groupTiers(0, static_cast<int>(eighths.size()), 0, &tree);
    int deepest = 0;
    for (int t : tree) deepest = std::max(deepest, t);
    bool pairs = false;
    for (double e : eighths) pairs = pairs || e >= 4;
    const int inner = pairs ? deepest + 1 : -1;
    const int eighth = (pairs ? inner : deepest) + 1, step = eighth + 1;
    std::map<long, int> starts;
    double at = 0;
    for (size_t i = 0; i < eighths.size(); i++) {
      starts[std::lround(at)] = tree[i];
      if (inner >= 0 && eighths[i] >= 4)
        for (double q = 2; q < eighths[i]; q += 2) starts[std::lround(at + q)] = inner;
      at += eighths[i];
    }
    const double perEighth = unit >= 8 ? sub : static_cast<double>(sub) * unit / 8;
    const int total = pulses * sub;
    auto near = [](double x) { return std::fabs(x - std::round(x)) < 1e-9; };
    for (int k = 0; k < total; k++) {
      const double p = k / perEighth;
      int t;
      if (near(p)) {
        auto it = starts.find(std::lround(p));
        t = it == starts.end() ? eighth : it->second;
      } else if (near(2 * p)) t = step;
      else t = unit <= 4 && sub == 3 ? eighth : step;
      out->push_back(t == 0 ? 0 : t == step ? 4 : t == eighth ? 3 : std::min(t, 2));
    }
  }
  // meter(signature or levels[, step]) (generators.ts parseMeter, meterBraid): a bar as levels, one a step, its numbers
  // its tiers from the ends: 0 the bar, 1 a beat, 2 a half's beat, 3 the eighth, 4 finer; the step a number of steps a
  // pulse or a note value. Counted "in n" or left free is not read yet.
  void meter(Cell& c) {
    i_ += 2;
    // (one left to the performer, free(2, 0..7, "2/4 3/4 4/4"): a choice, its default the name it picks)
    auto chosen = [&](std::string* out) {
      const size_t at = frees_ ? frees_->size() : 0;
      double v = 0;
      if (!freeNumber("choice", "", false, false, &v)) return false;
      const std::vector<std::string>* names = nullptr;
      if (frees_ && frees_->size() > at) names = &frees_->back().labels;
      const long k = std::lround(v);
      if (!names || k < 0 || k >= static_cast<long>(names->size())) { if (ok()) fail("meter(free(…)): a choice of names, free(2, 0..7, \"2/4 3/4 4/4\")"); return false; }
      *out = (*names)[static_cast<size_t>(k)];
      return true;
    };
    std::string sig;
    if (isWord(peek(), "free")) {
      if (!chosen(&sig)) { if (ok()) fail("meter(free(…)): a choice of names"); return; }
    } else {
      const At* t = peek();
      if (!t || t->t->kind != Token::Text) { fail("meter(…): a signature or levels written there"); return; }
      sig = t->spelled;
      if (sig.size() >= 2 && sig.front() == '"') sig = sig.substr(1, sig.size() - 2);
      i_++;
    }
    std::string stepText;
    if (isMark(peek(), ",") && isWord(peek(1), "free")) {
      i_++;
      if (!chosen(&stepText)) { if (ok()) fail("meter(…, free(…)): a choice of names"); return; }
    } else if (isMark(peek(), ",")) {
      i_++;
      const size_t from = i_;
      while (i_ < end_ && !isMark(peek(), ")")) i_++;
      if (i_ == from || i_ >= end_) { fail("meter(…, step): the steps a pulse, or its note value"); return; }
      const int a = line_->tokens[from].col, z = line_->tokens[i_ - 1].col + static_cast<int>(line_->tokens[i_ - 1].spelled.size());
      stepText = line_->text.substr(static_cast<size_t>(a), static_cast<size_t>(z - a));
    }
    if (!isMark(peek(), ")")) { fail("')' to close meter(…)"); return; }
    i_++;
    if (sig.find(" in ") != std::string::npos) { fail("meter(\"" + sig + "\"): a meter counted in n beats is not read yet"); return; }
    bool written = !sig.empty();
    for (char ch : sig) written = written && std::strchr("*+-:;.,", ch);
    int pulses = 0, unit = 4;
    std::vector<int> groups;
    const bool grouped = !written && groupingOf(sig, &pulses, &unit, &groups);
    if (!written && !grouped) { fail("meter(\"" + sig + "\"): a time signature, sizes or levels"); return; }
    int sub = 1;
    double stepWhole = 0;
    if (!stepText.empty()) {
      const double w = noteWhole(stepText);
      if (w > 0) {
        if (grouped) {
          const double per = 1.0 / unit / w;
          if (!(std::fabs(per - std::round(per)) < 1e-9 && std::round(per) >= 1 && std::round(per) <= 8)) { fail("meter(\"" + sig + "\", " + stepText + "): the step divides the pulse into 1 to 8 steps"); return; }
          sub = static_cast<int>(std::round(per));
        } else stepWhole = w;
      } else sub = std::max(1, std::min(8, std::atoi(stepText.c_str()) > 0 ? std::atoi(stepText.c_str()) : 1));
    }
    std::vector<int> numbers;
    if (written) {
      for (char ch : sig) numbers.push_back(ch == '*' ? 0 : ch == '+' ? 1 : (ch == '-' || ch == ':' || ch == ';') ? 2 : ch == '.' ? 3 : 4);
    } else meterNumbers(pulses, unit, groups, sub, &numbers);
    int beats = 0;
    std::vector<int> writtenBeats;
    for (size_t k = 0; k < sig.size() && written; k++)
      if (k == 0 || (sig[k] != '.' && sig[k] != ',')) writtenBeats.push_back(static_cast<int>(k));
    for (size_t k = 0; k < writtenBeats.size(); k++) writtenBeats[k] = (k + 1 < writtenBeats.size() ? writtenBeats[k + 1] : static_cast<int>(sig.size())) - writtenBeats[k];
    if (grouped) {
      c.hasSignature = true, c.sigPulses = pulses, c.sigUnit = unit, c.sigBeats = groups;
    } else if (stepWhole > 0) {
      c.hasSignature = true, c.sigPulses = static_cast<int>(sig.size()), c.sigUnit = 1 / stepWhole, c.sigBeats = writtenBeats;
    }
    beats = static_cast<int>(c.hasSignature ? c.sigBeats.size() : writtenBeats.size());
    for (int n : numbers) {
      Atom at;
      at.value = n;
      c.braid.push_back(at);
    }
    c.blank = false;
    c.perBeat = static_cast<double>(numbers.size()) / std::max(1, beats);
  }

  // spell(text, &table, names) (generators.ts parseSpell): spelled here where its text and names are written, else
  // deferred to the planner (spellOut) with the call as written.
  void spell(Cell& c) {
    if (!c.blank) { fail("spell(…) with more in its braid is not read yet"); return; }
    const At* word = peek();
    i_ += 2;
    Spell& s = c.spell;
    auto unquote = [](std::string t) { return t.size() >= 2 && t.front() == '"' ? t.substr(1, t.size() - 2) : t; };
    auto text = [&](std::string* out, std::string* cell, bool* freed) {
      const At* t = peek();
      if (t && t->t->kind == Token::Text) return *out = unquote(t->spelled), i_++, true;
      if (isWord(t, "free") && isMark(peek(1), "(") && peek(2) && peek(2)->t->kind == Token::Text && isMark(peek(3), ")")) {
        *out = unquote(peek(2)->spelled);
        *freed = true;
        i_ += 4;
        return true;
      }
      Ref r;
      if (ref(&r) && r.slot.empty() && !r.moved() && r.digit.empty()) return *cell = r.name, true;
      return false;
    };
    bool freed = false, ignored = false;
    if (!text(&s.text, &s.textCell, &freed)) { fail("spell(text, &table, \"names\"): the text first"); return; }
    if (!isMark(peek(), ",")) { fail("spell(…): ',' then the table"); return; }
    i_++;
    Ref table;
    if (!ref(&table) || table.moved()) { fail("spell(…): the table its characters pick from, &keys"); return; }
    s.table = table.name;
    if (!isMark(peek(), ",")) { fail("spell(…): ',' then the names of the table's entries"); return; }
    i_++;
    const size_t namesAt = i_;
    if (!text(&s.names, &s.namesCell, &ignored) || ignored) { fail("spell(…): the names of the table's entries, in quotes"); return; }
    if (!isMark(peek(), ")")) { fail("')' to close spell(…)"); return; }
    const At* close = peek();
    i_++;
    c.blank = false;
    if (s.textCell.empty() && s.namesCell.empty()) {
      if (freed) {
        Free f;
        f.key = "text";
        f.text = s.text;
        f.played = false;
        c.frees.push_back(f);
      }
      spelled(s, &c.braid);
      return;
    }
    // (deferred: the call as written, and where the text cells it reads are in it)
    c.deferred = true;
    const int from = word->col;
    s.call = line_->text.substr(static_cast<size_t>(from), static_cast<size_t>(close->col + 1 - from));
    s.line = line_->number;
    s.col = from + 1;
    s.len = static_cast<int>(s.call.size());
    for (size_t k = 0; k < end_; k++) {
      const At& t = line_->tokens[k];
      if (t.t->kind != Token::Name || t.col < from || t.col > close->col) continue;
      const std::string n = t.spelled.substr(1);
      if ((n == s.textCell && k < namesAt) || (n == s.namesCell && k >= namesAt))
        s.reads.push_back({n, {t.col - from, t.col - from + static_cast<int>(t.spelled.size())}});
    }
  }
  // A figure (generators.ts parseFigure, parseFigureOf): `up(n)` and its siblings, n laps (1 where left out, at most 8),
  // or `figure(kind, n)`, its kind a word or its number among them; its braid the one step it reads anew at each step.
  void figure(Cell& c) {
    static const char* const KINDS[5] = {"up", "down", "updown", "played", "pick"};
    if (!c.blank) { fail(peek()->spelled + "(…) with more in its braid is not read yet"); return; }
    std::string kind = peek()->spelled;
    i_ += 2;
    int laps = 1;
    if (kind == "figure") {
      const At* k = peek();
      double n;
      if (k && (k->t->kind == Token::Word || k->t->kind == Token::PoolWord) && among(k->spelled, {"up", "down", "updown", "played", "pick"})) {
        kind = k->spelled;
        i_++;
      } else if ((freeNumber("choice", "", true, false, &n) || number(&n)) && n == std::floor(n) && n >= 0 && n <= 4) kind = KINDS[static_cast<int>(n)];
      else { fail("figure(kind, n): a figure by name or its number, 0 to 4; one left free is not read yet"); return; }
      if (!isMark(peek(), ",")) { fail("figure(kind, n): its laps after a comma"); return; }
      i_++;
    }
    if (!isMark(peek(), ")")) {
      double n;
      if ((!freeNumber("param", "laps", true, false, &n) && !number(&n)) || n != std::floor(n) || n < 1 || n > 8) { if (ok()) fail(kind + "(n): n laps of the chord in force, 1 to 8"); return; }
      laps = static_cast<int>(n);
    }
    if (!isMark(peek(), ")")) { fail("')' to close " + kind + "(…)"); return; }
    i_++;
    c.figure = kind;
    c.figureLaps = laps;
    Atom at;
    at.kind = Atom::Note;
    c.braid.push_back(at);
    c.blank = false;
  }

  // `even(k, n, p)` from its word through its `)`: k places spread evenly round n, turned by p (generators.ts).
  bool even(int* k, int* n, int* phase) {
    i_ += 2;
    double args[3] = {0, 0, 0};
    int count = 0;
    for (;;) {
      if (count == 3 || (!freeNumber("param", "even", true, true, &args[count]) && !number(&args[count]))) { if (ok()) fail("even(k, n, p): whole numbers"); return false; }
      count++;
      if (isMark(peek(), ",")) { i_++; continue; }
      break;
    }
    if (!isMark(peek(), ")") || count < 2) { fail("')' to close even(k, n, p)"); return false; }
    i_++;
    for (double x : args)
      if (x != std::floor(x)) { fail("even(k, n, p): whole numbers"); return false; }
    *k = static_cast<int>(args[0]), *n = static_cast<int>(args[1]), *phase = static_cast<int>(args[2]);
    if (!(*k >= 1 && *k <= *n && *phase >= 0 && *phase < std::max(1, *k))) { fail("even(k, n, p): 1 ≤ k ≤ n, 0 ≤ p < k"); return false; }
    return true;
  }
  // even's places, floor((j·n + p) / k), as intervals round the n
  static void evenSteps(int k, int n, int phase, std::vector<double>* steps) {
    std::vector<int> at;
    for (int j = 0; j < k; j++) at.push_back((j * n + phase) / k);
    for (int j = 0; j < k; j++) steps->push_back(j + 1 < k ? at[j + 1] - at[j] : n - at[j] + at[0]);
  }

  // scale(even(k, n, p), tonic): a necklace's intervals over the key it declares (generators.ts parseScale): the key an
  // unnamed cell, `key:λ<line>_<column>`, its shift the tonic (a note's name, a number or a cell holding one).
  void scale(Cell& c) {
    const At* open = peek();
    const int column = open->col;
    i_ += 2;
    // (a mode read from a cell, scale(&mode, &tonic): major's steps until the planner reads the cell, declare.ts modes)
    const bool byCell = peek() && peek()->t->kind == Token::Name;
    if (!byCell && (!isWord(peek(), "even") || !isMark(peek(1), "("))) { fail("scale(even(k, n, p), tonic) and scale(&mode, tonic) are read; a scale by name or scan(…) is not yet"); return; }
    int k = 7, n = 12, phase = 5;
    if (byCell) {
      if (!ref(&c.scanMode)) return;
      c.hasScanMode = true;
    } else if (isWord(peek(), "even") && peek(2) && isNumber(peek(2)) && isMark(peek(3), ",") && peek(4) && isNumber(peek(4)) && isMark(peek(5), ",") &&
               peek(6) && peek(6)->t->kind == Token::Name) {
      // (even(k, n, &p): its phase a cell's number, read where the piece is laid)
      k = static_cast<int>(peek(2)->t->value), n = static_cast<int>(peek(4)->t->value), phase = 0;
      i_ += 6;
      if (!ref(&c.evenPhase)) return;
      if (!isMark(peek(), ")") || !(k >= 1 && k <= n)) { fail("even(k, n, &p): 1 ≤ k ≤ n, then ')'"); return; }
      i_++;
      c.hasEvenPhase = true, c.evenK = k, c.evenN = n;
    } else if (!even(&k, &n, &phase)) return;
    Cell key;
    key.name = "key:\xCE\xBB" + std::to_string(line_->number) + "_" + std::to_string(column);
    key.isLambda = true;
    key.hasShift = true;
    std::string tonicText = "0";
    if (isMark(peek(), ",")) {
      i_++;
      double pitch;
      const At* t = peek();
      const size_t from = i_;
      if (freeNumber("tonic", "", true, true, &pitch)) {
        key.shift = pitch;
        const int a = line_->tokens[from].col, z = line_->tokens[i_ - 1].col + 1;
        tonicText = line_->text.substr(a, z - a);
      } else if (!ok()) return;
      else if (t && t->t->kind == Token::Name) {
        ref(&key.tonic);
        key.hasTonic = true;
        tonicText = t->spelled;
      } else if (noteName(&pitch)) {
        key.shift = ((static_cast<int>(pitch) % 12) + 12) % 12;
        tonicText = bytecode::Bytecode::jsNumber(key.shift);
      } else if (number(&key.shift)) {
        tonicText = bytecode::Bytecode::jsNumber(key.shift);
      } else { fail("the tonic: a note name, a number or a cell"); return; }
    }
    if (!isMark(peek(), ")")) { fail("')' to close scale(…)"); return; }
    i_++;
    key.lambda = "shift=" + tonicText;
    evenSteps(k, n, phase, &c.scanSteps);
    c.scan = true;
    c.blank = false;
    c.hasOver = true;
    c.over.name = key.name;
    lambdas_.push_back(key);
  }

  const bytecode::Bytecode* b_ = nullptr;
  std::vector<Line> lines_;
  const Line* line_ = nullptr;
  size_t i_ = 0, end_ = 0;
  int groups_ = 0;  // (groups open in the term being read)
  int inside_ = 0;  // (brackets of steps open round the step being read)
  bool half_ = false;  // (`<<` or `>>` read as far as its first: passHalf)
  bool fractions_ = false;
  Cell* cell_ = nullptr;  // (the cell whose body is being read: its holes)  // (the braid being read is a grid of ratios: `9/8` a fraction there)
  std::vector<Cell> lambdas_;
  std::vector<Free>* frees_ = nullptr;  // (the cell being read's sliders, where a free(…) number goes)
  std::string error_;
};

}  // namespace mc::cells

#include "lengths.h"
