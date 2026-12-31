// The lengths a piece gives as times (yggi/cells decision 154, compiler/clocks.ts: `glide=8n`, `attack=&bar/4`,
// `length=cycle(&line)`, `decay=&tempo`), each made the seconds it lasts, once the piece is read: the planner and the
// renderer read numbers alone. A clock whose tempo cells move isn't read by the parser, so each lasts as long throughout.
// Included by parser.h.
#pragma once

#include "parser.h"

namespace mc::cells {

class Lengths {
 public:
  explicit Lengths(std::vector<Cell>& cells) : cells_(cells) {}

  // Every length written in seconds. False, and `why`, where one's clock isn't read.
  bool settle(std::string* why) {
    // (each worked out before any is written: a cell's own step isn't touched, only its parameters and an envelope's slots)
    for (Cell& c : cells_) {
      for (size_t k = 0; k < c.paramCells.size();) {
        const auto& [key, pc] = c.paramCells[k];
        const bool alone = isLength(key, c.map == "adsr") && !pc.hasRange && pc.factors.size() == 1 && !pc.factors[0].moved() && pc.factors[0].slot.empty() && !c.param(key);
        const Cell* f = alone ? find(pc.factors[0].name) : nullptr;
        // (a cell alone that holds no values, a rate or a meter, is its step: compiler/moves.ts timesOf)
        if (!f || !f->hasStep || !(f->blank || f->scan || f->perBeat > 0)) {
          k++;
          continue;
        }
        Step st;
        st.kind = Step::Driven;
        st.driver = pc.factors[0];
        c.paramClocks.emplace_back(key, st);
        c.paramCells.erase(c.paramCells.begin() + static_cast<long>(k));
      }
      for (const auto& [key, st] : c.paramClocks) {
        const double s = secondsOf(st);
        if (!(s > 0) || !std::isfinite(s)) return *why = "&" + c.name + ": " + key + "= a time of a clock that isn't a steady rate is not read yet", false;
        const double seconds = std::strtod(toFixed(s, 6).c_str(), nullptr);
        const int slot = c.map == "adsr" ? slotOf(key) : -1;
        if (slot >= 0 && static_cast<size_t>(slot) < c.braid.size()) c.braid[static_cast<size_t>(slot)].value = seconds;
        else c.params.emplace_back(key, Value{true, seconds, ""});
      }
      c.timed = !c.paramClocks.empty();
      c.paramClocks.clear();
    }
    return true;
  }

  // The parameters that are lengths, and an envelope's slots that are (attributes.ts TIME_PARAMS, TIME_SLOTS).
  static bool isLength(const std::string& key, bool envelope) {
    static const char* const KEYS[] = {"delaytime", "length", "at", "glide", "compressorAttack", "compressorRelease", "ring"};
    for (const char* k : KEYS)
      if (key == k) return true;
    return envelope && slotOf(key) >= 0 && key != "sustain";
  }
  // Those a cell alone is the clock of, whatever it holds (CLOCKED_PARAMS): on any other it is its values.
  static bool isClocked(const std::string& key) { return key == "delaytime" || key == "length" || key == "at"; }
  static int slotOf(const std::string& key) {
    static const char* const SLOTS[4] = {"attack", "decay", "sustain", "release"};
    for (int i = 0; i < 4; i++)
      if (key == SLOTS[i]) return i;
    return -1;
  }

 private:
  static constexpr int DEEP = 16;

  const Cell* find(const std::string& name) const {
    for (const Cell& c : cells_)
      if (c.name == name) return &c;
    return nullptr;
  }

  // How long a time lasts: a tap its own length at its meter's tempo (a note value's; a pulse's, a beat's or the bar's the
  // mean over the bar), a cell its step, or its lap (clocks.ts tapLength, turnLength).
  double secondsOf(const Step& st) const {
    if (st.kind == Step::Tap) {
      const Cell* m = meterOf(st);
      if (!m) return 0;
      const double bar = barOf(*m, 0), whole = Parser::noteWhole(st.name);
      return (whole > 0 ? whole * unitOf(*m) * bar / pulsesOf(*m) : bar / tapsOf(*m, st.name)) / st.ratio;
    }
    const Cell* d = st.kind == Step::Driven ? find(st.driver.name) : nullptr;
    if (!d) return 0;
    return (st.cycle ? stepsOf(*d) : 1) / (perSecond(*d, 0) * st.ratio);
  }

  // A cell's steps a second, 0 where its clock isn't steady or isn't read. A meter's rate counts its beats (decision 040).
  double perSecond(const Cell& c, int depth) const {
    if (!c.hasStep || depth > DEEP) return 0;
    const Step& st = c.step;
    const double by = st.whole ? stepsOf(c) : c.perBeat > 0 ? c.perBeat : 1;
    if (st.kind == Step::Rate) return st.perSecond * by;
    if (st.kind == Step::Driven) {
      const Cell* d = find(st.driver.name);
      const double lap = d ? (st.cycle ? stepsOf(*d) : 1) : 0;
      return lap > 0 ? perSecond(*d, depth + 1) / lap * st.ratio * by : 0;
    }
    const Cell* m = st.kind == Step::Tap ? meterOf(st) : nullptr;
    const double bar = m && m != &c ? barOf(*m, depth + 1) : 0;
    return bar > 0 ? tapsOf(*m, st.name) / bar * st.ratio * by : 0;
  }

  // The meter a tap is of: the one it names, else the piece's main one, with a tempo of its own (decision 095).
  const Cell* meterOf(const Step& tap) const {
    if (tap.hasMeter) {
      const Cell* m = find(tap.meter.name);
      return m && m->perBeat > 0 ? m : nullptr;
    }
    const Cell* any = nullptr;
    for (const Cell& x : cells_) {
      if (!(x.perBeat > 0) || !x.hasStep) continue;
      if (!any) any = &x;
      if (x.step.kind != Step::Tap) return &x;
    }
    return any;
  }
  double barOf(const Cell& m, int depth) const {
    const double rate = perSecond(m, depth);
    return rate > 0 ? static_cast<double>(m.braid.size()) / rate : 0;
  }
  static double pulsesOf(const Cell& m) { return m.hasSignature ? m.sigPulses : static_cast<double>(m.braid.size()); }
  static double unitOf(const Cell& m) {
    const double lg = std::log2(m.perBeat);
    return m.hasSignature ? m.sigUnit : std::fabs(lg - std::round(lg)) < 1e-12 ? 4 * m.perBeat : 8;
  }
  // How many of a tap there are in a bar: a note value's only where they fill it.
  static double tapsOf(const Cell& m, const std::string& tap) {
    if (tap == "pulse") return pulsesOf(m);
    if (tap == "beat") return static_cast<double>(m.braid.size()) / m.perBeat;
    if (tap == "1m") return 1;
    const double whole = Parser::noteWhole(tap), n = whole > 0 ? pulsesOf(m) / unitOf(m) / whole : 0;
    return std::fabs(n - std::round(n)) < 1e-9 ? std::round(n) : 0;
  }
  // A braid's steps, 0 where one is a cell's (its own steps aren't counted here).
  static double stepsOf(const Cell& c) {
    if (c.perBeat > 0) return static_cast<double>(c.braid.size());
    double n = 0;
    for (const Atom& a : c.braid) {
      if (a.kind == Atom::Cellref) return 0;
      n += static_cast<double>(a.repeat) * a.elongate;
    }
    return n;
  }

  std::vector<Cell>& cells_;
};

inline bool settleLengths(std::vector<Cell>& cells, std::string* why) { return Lengths(cells).settle(why); }
inline bool isLength(const std::string& key, bool envelope) { return Lengths::isLength(key, envelope); }
inline bool isClocked(const std::string& key) { return Lengths::isClocked(key); }

}  // namespace mc::cells
