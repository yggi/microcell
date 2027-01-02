// Runs yggi/cells' native vectors (fixtures/native/ at the tag in pin.txt) against microcell's cells interpreter
// (yggi/microcell#61). Each vector's bytecode is read (version, pools, tables, body) and its tokens written
// back are its core, byte for byte; then the core parser (parser.h) reads the tokens and its cells, written as cells'
// vectors write a tree (bare, keys sorted, 9 significant digits), are the vector's `tree`. Every instrument must parse;
// an example with a form the parser doesn't read yet is counted as refused, and every example of
// profile 1 or less must parse, and its notes laid by the planner (plan.h) over 40 s, whole and a window of 2,048
// frames at a time, must be its vector's `events` (#63), and played live (live.h) must sound as it does pressed whole.
// Each instrument's key is rendered against its render (sound).
//   runner <fixtures/native> [-v]   (-v: name each refusal and why)
//   runner <folder> --notes <least> <known> [-v]   (altered.ts's pieces: read and laid, not played live. A form refused is
//                                fine, but at least <least> of them must be laid, each as cells lays it, but for those the
//                                file <known> lists, an id and its issue a line, which must still be laid another way)
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <cctype>
#include <cmath>
#include <algorithm>
#include <fstream>
#include <iterator>
#include <functional>
#include <map>
#include <sstream>
#include <string>
#include <vector>

#include <microcell/cells/bytecode.h>
#include <microcell/cells/live.h>
#include <microcell/cells/parser.h>
#include <microcell/cells/plan.h>
#include <microcell/cells/render.h>

namespace {

std::string slurp(const std::string& path) {
  std::ifstream f(path, std::ios::binary);
  std::stringstream s;
  s << f.rdbuf();
  return s.str();
}

void utf8(std::string& out, unsigned c) {
  if (c < 0x80) out += char(c);
  else if (c < 0x800) { out += char(0xC0 | (c >> 6)); out += char(0x80 | (c & 0x3F)); }
  else { out += char(0xE0 | (c >> 12)); out += char(0x80 | ((c >> 6) & 0x3F)); out += char(0x80 | (c & 0x3F)); }
}

// The JSON string after `"key":` in `json` (the vectors are written by JSON.stringify: no spaces, the first match is the field).
std::string field(const std::string& json, const std::string& key, size_t from = 0) {
  size_t at = json.find("\"" + key + "\":\"", from);
  if (at == std::string::npos) return "";
  std::string out;
  for (size_t i = at + key.size() + 4; i < json.size() && json[i] != '"'; i++) {
    if (json[i] != '\\') { out += json[i]; continue; }
    char e = json[++i];
    switch (e) {
      case 'n': out += '\n'; break;
      case 't': out += '\t'; break;
      case 'r': out += '\r'; break;
      case 'b': out += '\b'; break;
      case 'f': out += '\f'; break;
      case 'u': {
        unsigned c = std::stoul(json.substr(i + 1, 4), nullptr, 16);
        i += 4;
        if (c >= 0xD800 && c < 0xDC00 && json.compare(i + 1, 2, "\\u") == 0) {
          unsigned lo = std::stoul(json.substr(i + 3, 4), nullptr, 16);
          i += 6;
          c = 0x10000 + ((c - 0xD800) << 10) + (lo - 0xDC00);
          out += char(0xF0 | (c >> 18)); out += char(0x80 | ((c >> 12) & 0x3F)); out += char(0x80 | ((c >> 6) & 0x3F)); out += char(0x80 | (c & 0x3F));
        } else utf8(out, c);
        break;
      }
      default: out += e;
    }
  }
  return out;
}

std::vector<uint8_t> base64(const std::string& s) {
  std::vector<uint8_t> out;
  unsigned buf = 0;
  int bits = 0;
  for (char c : s) {
    int v = c >= 'A' && c <= 'Z' ? c - 'A' : c >= 'a' && c <= 'z' ? c - 'a' + 26 : c >= '0' && c <= '9' ? c - '0' + 52 : c == '+' ? 62 : c == '/' ? 63 : -1;
    if (v < 0) continue;
    buf = (buf << 6) | unsigned(v);
    bits += 6;
    if (bits >= 8) { bits -= 8; out.push_back(uint8_t(buf >> bits)); }
  }
  return out;
}


// ---- trees as canonical JSON: keys sorted, numbers to 9 significant digits as JavaScript writes them

// (as Number.prototype.toPrecision(9) rounds: to the nearest, a tie away from zero, where printf's ties go to even)
std::string num(double x) {
  if (!std::isfinite(x) || x == 0) return mc::cells::bytecode::Bytecode::jsNumber(x);
  char exact[80];
  std::snprintf(exact, sizeof exact, "%.40e", std::fabs(x));  // (glibc writes a double's decimal expansion exactly)
  std::string digits;
  const char* p = exact;
  for (; *p && *p != 'e'; p++)
    if (std::isdigit(static_cast<unsigned char>(*p))) digits += *p;
  int e = std::atoi(p + 1);
  std::string head = digits.substr(0, 9);
  if (digits[9] >= '5') {
    int k = 8;
    for (; k >= 0 && head[k] == '9'; k--) head[k] = '0';
    if (k < 0) head = "1" + head.substr(0, 8), e++;
    else head[k]++;
  }
  char buf[64];
  std::snprintf(buf, sizeof buf, "%s%c.%se%d", x < 0 ? "-" : "", head[0], head.substr(1).c_str(), e);
  return mc::cells::bytecode::Bytecode::jsNumber(std::strtod(buf, nullptr));
}

std::string quote(const std::string& s) {
  std::string out = "\"";
  for (char c : s) {
    if (c == '"' || c == '\\') out += '\\';
    out += c;
  }
  return out + "\"";
}

// Reads one JSON value at `s[i]` and writes it canonically.
std::string canon(const std::string& s, size_t& i) {
  auto ws = [&]() { while (i < s.size() && (s[i] == ' ' || s[i] == '\n' || s[i] == '\t' || s[i] == '\r')) i++; };
  ws();
  char c = s[i];
  if (c == '{') {
    i++;
    std::map<std::string, std::string> fields;
    ws();
    if (s[i] == '}') { i++; return "{}"; }
    for (;;) {
      ws();
      size_t at = i;
      std::string key = field("\"k\":" + s.substr(at, s.find('"', at + 1) - at + 1), "k");
      i = s.find('"', at + 1) + 1;
      ws();
      i++;  // :
      fields[key] = canon(s, i);
      ws();
      if (s[i++] == '}') break;
    }
    std::string out = "{";
    for (const auto& [k, v] : fields) out += (out.size() > 1 ? "," : "") + quote(k) + ":" + v;
    return out + "}";
  }
  if (c == '[') {
    i++;
    std::string out = "[";
    ws();
    if (s[i] == ']') { i++; return "[]"; }
    for (;;) {
      out += (out.size() > 1 ? "," : "") + canon(s, i);
      ws();
      if (s[i++] == ']') break;
    }
    return out + "]";
  }
  if (c == '"') {
    size_t at = i;
    size_t j = i + 1;
    while (s[j] != '"') j += s[j] == '\\' ? 2 : 1;
    i = j + 1;
    return quote(field("\"k\":" + s.substr(at, j - at + 1), "k"));
  }
  size_t j = i;
  while (j < s.size() && std::strchr("-+.eE0123456789truefalsn", s[j])) j++;
  std::string word = s.substr(i, j - i);
  i = j;
  if (word == "true" || word == "false" || word == "null") return word;
  // (9 digits, and below 1e-9 a 0: cells' sums land a rounding away from 0 where its clocks' arithmetic differs, 1e-12 cents)
  const double x = std::strtod(word.c_str(), nullptr);
  return num(std::fabs(x) < 1e-9 ? 0 : x);
}

std::string canon(const std::string& s) {
  size_t i = 0;
  return canon(s, i);
}

// The JSON value after `"key":` in `json`, as written.
std::string value(const std::string& json, const std::string& key) {
  size_t at = json.find("\"" + key + "\":");
  if (at == std::string::npos) return "";
  size_t i = at + key.size() + 3, j = i;
  int depth = 0;
  bool str = false;
  for (; j < json.size(); j++) {
    char c = json[j];
    if (str) { if (c == '\\') j++; else if (c == '"') str = false; continue; }
    if (c == '"') str = true;
    else if (c == '[' || c == '{') depth++;
    else if (c == ']' || c == '}') { if (--depth == 0) { j++; break; } }
    else if (depth == 0 && c == ',') break;
  }
  return json.substr(i, j - i);
}

// A parsed cell as cells' vectors write it: bare (no field at its default).

// a pick as cells' tree has it (program.ts Pick; a slice's absent ends and step left out)
std::string pickJson(const mc::cells::Pick& p) {
  if (p.kind == mc::cells::Pick::None) return "";
  std::string o = ",\"pick\":{\"kind\":";
  if (p.kind == mc::cells::Pick::At) o += "\"at\",\"i\":" + std::to_string(p.i);
  else {
    o += "\"slice\"";
    if (p.hasFrom) o += ",\"from\":" + std::to_string(p.from);
    if (p.hasTo) o += ",\"to\":" + std::to_string(p.to);
    if (p.step != 1) o += ",\"step\":" + std::to_string(p.step);
  }
  return o + (p.abs ? ",\"abs\":true}" : "}");
}

std::string ref(const mc::cells::Ref& r) {
  return "{\"name\":" + quote(r.name) + ",\"shift\":" + std::to_string(r.shift) + (r.slot.empty() ? "" : ",\"slot\":" + quote(r.slot)) +
         (r.digit.empty() ? "" : ",\"digit\":" + quote(r.digit)) + pickJson(r.pick) + "}";
}

std::string labelsJson(const std::vector<std::string>& labels) {
  if (labels.empty()) return "";
  std::string o;
  for (const auto& l : labels) o += std::string(o.empty() ? "" : ",") + quote(l);
  return ",\"labels\":[" + o + "]";
}
std::string freeJson(const mc::cells::Free& f) {
  return "{\"key\":" + quote(f.key) + ",\"value\":" + num(f.value) + ",\"unit\":" + quote(f.unit) + ",\"lo\":" + num(f.lo) + ",\"hi\":" + num(f.hi) +
         (f.braid.empty() && f.key != "braid" ? "" : ",\"braid\":" + quote(f.braid)) + (f.param.empty() ? "" : ",\"param\":" + quote(f.param)) + (f.key == "text" ? ",\"text\":" + quote(f.text) : "") + (f.played ? ",\"played\":true" : "") +
         (f.whole ? ",\"whole\":true" : "") + labelsJson(f.labels) + (f.byName ? ",\"byName\":true" : "") + "}";
}

std::string clock(const mc::cells::Step& st) {
  using mc::cells::Step;
  std::string out = "{";
  if (st.whole) out += "\"whole\":true,";
  if (st.kind == Step::Rate) out += "\"kind\":\"rate\",\"perSecond\":" + num(st.perSecond) + (st.hasFree ? ",\"free\":" + freeJson(st.free) : "");
  else if (st.kind == Step::Env) out += "\"kind\":\"env\",\"name\":" + quote(st.name);
  else {
    if (st.kind == Step::Driven) out += "\"kind\":\"driven\",\"driver\":" + ref(st.driver) + (st.cycle ? ",\"cycle\":true" : "");
    else {
      // (a note value as a tap, `8n.`: its kind note and its length in wholes; `1m` the bar)
      const double w = mc::cells::Parser::noteWhole(st.name);
      const std::string kind = w > 0 ? "\"note\",\"whole\":" + num(w) : st.name == "1m" ? std::string("\"bar\"") : quote(st.name);
      out += "\"kind\":\"tap\"" + (st.hasMeter ? ",\"meter\":" + ref(st.meter) : std::string()) + ",\"tap\":{\"written\":" + quote(st.name) + ",\"kind\":" + kind + "}";
    }
    out += ",\"ratio\":" + num(st.ratio);
    if (!st.chain.empty()) {
      std::string c;
      for (const auto& [op, n] : st.chain) c += std::string(c.empty() ? "" : ",") + "{\"op\":\"" + (op == '*' ? "\u00d7" : "\u00f7") + "\",\"n\":" + num(n) + "}";
      out += ",\"chain\":[" + c + "]";
    }
    if (st.restart) out += ",\"restart\":{\"n\":" + std::to_string(st.restart) + (st.restartBars ? ",\"bars\":true}" : "}");
  }
  return out + "}";
}

std::string signature(const mc::cells::Cell& c) {
  if (!c.hasSignature) return "";
  std::string b;
  for (int x : c.sigBeats) b += (b.empty() ? "" : ",") + std::to_string(x);
  return ",\"signature\":{\"pulses\":" + std::to_string(c.sigPulses) + ",\"unit\":" + num(c.sigUnit) + ",\"beats\":[" + b + "]}";
}

std::string expr(const mc::cells::Expr& e) {
  using mc::cells::Expr;
  if (e.kind == Expr::Num) return "{\"k\":\"num\",\"value\":" + num(e.value) + "}";
  if (e.kind == Expr::Cellref) return "{\"k\":\"ref\",\"ref\":" + ref(e.ref) + (e.hasLevel ? ",\"level\":" + num(e.level) : std::string()) + "}";
  if (e.kind == Expr::Cmp) return "{\"k\":\"cmp\",\"op\":" + quote(e.op) + ",\"a\":" + expr(e.items[0]) + ",\"b\":" + expr(e.items[1]) + "}";
  std::string items;
  for (size_t i = 0; i < e.items.size(); i++) {
    const std::string x = expr(e.items[i]);
    items += std::string(items.empty() ? "" : ",") + (e.kind == Expr::Prod ? x : "{\"e\":" + x + ",\"sign\":" + std::to_string(e.signs[i]) + "}");
  }
  return e.kind == Expr::Prod ? "{\"k\":\"prod\",\"factors\":[" + items + "]}" : "{\"k\":\"sum\",\"items\":[" + items + "]}";
}

// Whether a bracket is single notes one a layer, a count of one of them read from a cell (`[7*&r]`, `[7*&r|4]`).
bool asNotes(const mc::cells::Atom& a) {
  using mc::cells::Atom;
  if (a.kind != Atom::Seq || a.alt || a.held || a.euclidN || a.slow != 1) return false;
  bool counted = false;
  for (const auto& l : a.layers) {
    if (l.size() != 1 || l[0].kind != Atom::Note || l[0].pitched || l[0].chancy || l[0].repeat * l[0].elongate * l[0].subdivide != 1) return false;
    counted = counted || !l[0].countBy.empty();
  }
  return counted;
}

std::string tree(const std::vector<mc::cells::Cell>& cells) {
  using mc::cells::Atom;
  std::string out = "[";
  for (const auto& c : cells) {
    std::string o = "{\"name\":" + quote(c.name);
    if (!c.tags.empty()) o += ",\"tags\":" + quote(c.tags);
    if (c.oneshot) o += ",\"oneshot\":true";
    if (c.drumNote >= 0) o += ",\"drumNote\":" + std::to_string(c.drumNote);
    if (c.off) o += ",\"off\":true";
    if (c.edge) o += ",\"edge\":true";
    if (c.gaps) o += ",\"gaps\":true";
    if (c.hold) o += ",\"hold\":true";
    if (c.mirror) o += ",\"mirror\":true";
    if (c.hasStep) o += ",\"step\":" + clock(c.step);
    if (c.hasEnv) o += ",\"env\":" + ref(c.env);
    if (c.hasPitch) o += ",\"pitch\":" + ref(c.pitch);
    if (c.playTranspose || c.playDegree)
      o += ",\"playMove\":{" + (c.playDegree ? "\"degree\":" + std::to_string(c.playDegree) : "") + (c.playDegree && c.playTranspose ? "," : "") +
           (c.playTranspose ? "\"transpose\":" + std::to_string(c.playTranspose) : "") + "}";
    if (c.hasStyle) o += ",\"style\":{\"from\":{\"kind\":\"cell\",\"ref\":" + ref(c.style) + "}" + (c.hasStyleRange ? ",\"to\":{\"kind\":\"cell\",\"ref\":" + ref(c.styleTo) + "},\"curve\":" + ref(c.styleCurve) : std::string()) + "}";
    if (!c.map.empty())
      o += ",\"map\":{\"kind\":" + quote(c.map) + (c.midiPort ? ",\"port\":" + std::to_string(c.midiPort) : "") +
           (c.midiChannel ? ",\"channel\":" + std::to_string(c.midiChannel) : "") + (c.map == "table" ? ",\"table\":" + ref(c.curve) : "") + "}";
    if (c.hasOver) o += ",\"over\":" + ref(c.over);
    if (c.hasOn) o += ",\"on\":" + ref(c.on);
    if (c.each) o += ",\"each\":true";
    if (c.hasSnap) o += ",\"snap\":" + num(c.snap);
    if (!c.holes.empty()) {
      o += ",\"built\":{\"text\":" + quote(c.builtText) + ",\"line\":" + std::to_string(c.builtLine) + ",\"parts\":[{\"line\":" + std::to_string(c.builtLine) +
           ",\"start\":0}],\"holes\":[";
      for (size_t k = 0; k < c.holes.size(); k++)
        o += std::string(k ? "," : "") + "{\"from\":" + std::to_string(c.holes[k].from) + ",\"to\":" + std::to_string(c.holes[k].to) + ",\"ref\":" + ref(c.holes[k].ref) +
             ",\"form\":" + quote(c.holes[k].form) + "}";
      o += "]}";
    }
    if (c.hasBend)
      o += ",\"bend\":{\"level\":" + quote(c.bendLevel) + ",\"table\":" + ref(c.bendTable) + (c.hasBendDepth ? ",\"depth\":" + num(c.bendDepth) : "") + "}";
    if (!c.swing.empty()) {
      o += ",\"swing\":[";
      for (size_t k = 0; k < c.swing.size(); k++) o += std::string(k ? "," : "") + "{\"level\":" + quote(c.swing[k].level) + ",\"share\":" + num(c.swing[k].share) + "}";
      o += "]";
    }
    if (c.readHead) o += ",\"readHead\":true";
    if (c.laps) o += ",\"laps\":" + std::to_string(c.laps);
    if (c.hasShift) o += ",\"shift\":" + num(c.shift);
    if (c.hasStride) o += ",\"stride\":" + num(c.stride);
    if (c.helix != 0) o += ",\"helix\":" + num(c.helix);
    if (c.hasTonic) o += ",\"tonic\":" + ref(c.tonic);
    if (c.hasFill)
      o += ",\"fill\":{\"fragment\":" + quote(c.fill.fragment) + ",\"name\":" + quote(c.fill.name) + (c.fill.clock.empty() ? "" : ",\"clock\":" + quote(c.fill.clock)) + "}";
    if (c.hasSeed) o += ",\"seed\":" + std::to_string(c.seed);
    if (c.hasChance) o += ",\"chance\":" + num(c.chance);
    if (!c.params.empty() || c.hasLegato) {
      std::string p;
      for (const auto& [k, v] : c.params) p += (p.empty() ? "" : ",") + quote(k) + ":" + (v.isNumber ? num(v.number) : quote(v.text));
      if (c.hasLegato) p += (p.empty() ? "" : ",") + std::string("\"legato\":") + num(c.legato);
      o += ",\"params\":{" + p + "}";
    }
    if (!c.paramCells.empty()) {
      std::string p;
      for (const auto& [k, v] : c.paramCells) {
        std::string f;
        for (const auto& r : v.factors) f += (f.empty() ? "" : ",") + ref(r);
        p += (p.empty() ? "" : ",") + quote(k) + ":{" + (v.hasRange ? "\"range\":[" + num(v.lo) + "," + num(v.hi) + "]," : "") + "\"factors\":[" + f + "]" +
             (v.to.empty() ? "" : ",\"to\":" + quote(v.to)) + "}";
      }
      o += ",\"paramCells\":{" + p + "}";
    }
    if (!c.paramClocks.empty()) {
      std::string p;
      for (const auto& [k, v] : c.paramClocks) p += (p.empty() ? "" : ",") + quote(k) + ":" + clock(v);
      o += ",\"paramClocks\":{" + p + "}";
    }
    if (c.hasText) o += ",\"text\":" + quote(c.text);
    if (c.blank) o += ",\"braid\":{\"kind\":\"blank\"}";
    else {
      std::function<std::string(const Atom&)> token = [&](const Atom& a) -> std::string {
        std::string atom;
        if (a.kind == Atom::Note) atom = "{\"kind\":\"note\",\"value\":" + num(a.value) + ",\"alter\":" + std::to_string(a.alter) + (a.pitched ? ",\"pitched\":true" : "") + (a.mode ? ",\"mode\":true" : "") + "}";
        else if (a.kind == Atom::Rest) atom = "{\"kind\":\"rest\"}";
        else if (asNotes(a)) {
          // (notes one a layer, a count of one read from a cell: cells' tree holds the line as its built text reads it, each
          // count 1, `[7*&r]` a chord of one)
          std::string ns, as;
          for (const auto& l : a.layers) ns += (ns.empty() ? "" : ",") + num(l[0].value), as += (as.empty() ? "" : ",") + std::to_string(l[0].alter);
          atom = a.choose ? "{\"kind\":\"choice\",\"values\":[" + ns + "],\"alters\":[" + as + "]}" : "{\"kind\":\"chord\",\"notes\":[" + ns + "],\"alters\":[" + as + "]}";
        } else if (a.kind == Atom::Seq) {
          std::string ls;
          for (const auto& l : a.layers) {
            std::string ts;
            for (const Atom& x : l) ts += (ts.empty() ? "" : ",") + token(x);
            ls += (ls.empty() ? "" : ",") + ("[" + ts + "]");
          }
          atom = "{\"kind\":\"seq\",\"layers\":[" + ls + "]" + (a.alt ? ",\"mode\":\"alt\"" : a.choose ? ",\"mode\":\"choose\"" : "") + (a.slow != 1 || (a.held && !a.euclidN) ? ",\"slow\":" + std::to_string(a.slow) : "");
          if (a.euclidN) {
            std::string h;
            for (int x : a.hits) h += (h.empty() ? "" : ",") + std::to_string(x);
            atom += ",\"euclid\":{\"k\":" + std::to_string(a.euclidK) + ",\"n\":" + std::to_string(a.euclidN) + ",\"r\":" + std::to_string(a.euclidR) + ",\"hits\":[" + h + "]}";
          }
          atom += std::string(a.held ? ",\"bare\":true" : "") + "}";
        }
        else if (a.kind == Atom::Cellref)
          atom = "{\"kind\":\"ref\",\"name\":" + quote(a.ref.name) + ",\"shift\":" + std::to_string(a.shift) + (a.ref.slot.empty() ? "" : ",\"slot\":" + quote(a.ref.slot)) +
                 (a.ref.digit.empty() ? "" : ",\"digit\":" + quote(a.ref.digit)) +
                 pickJson(a.pick) +
                 (a.transpose ? ",\"transpose\":" + std::to_string(a.transpose) : "") +
                 (a.degree || a.mul != 1 ? ",\"values\":{\"mul\":" + std::to_string(a.mul) + ",\"add\":" + std::to_string(a.degree) + "}" : "") + "}";
        else if (a.kind == Atom::Chord || a.kind == Atom::Choice) {
          std::string n, al, p;
          bool pitched = false;
          for (size_t i = 0; i < a.notes.size(); i++) {
            n += (i ? "," : "") + num(a.notes[i]);
            al += (i ? "," : "") + std::to_string(a.alters[i]);
            p += std::string(i ? "," : "") + (a.pitchedNotes[i] ? "true" : "false");
            pitched = pitched || a.pitchedNotes[i];
          }
          atom = a.kind == Atom::Choice ? "{\"kind\":\"choice\",\"values\":[" + n + "],\"alters\":[" + al + "]}"
                                        : "{\"kind\":\"chord\",\"notes\":[" + n + "],\"alters\":[" + al + "]" + (pitched ? ",\"pitched\":[" + p + "]" : "") + "}";
        } else {
          std::string ex;
          for (const auto& e : a.terms) ex += std::string(ex.empty() ? "" : ",") + expr(e);
          atom = "{\"kind\":\"mix\",\"exprs\":[" + ex + "]}";
        }
        std::string tok = "{\"atom\":" + atom;
        if (a.repeat != 1) tok += ",\"repeat\":" + std::to_string(a.repeat);
        if (a.elongate != 1) tok += ",\"elongate\":" + std::to_string(a.elongate);
        if (a.hasLevel) tok += ",\"level\":" + num(a.level);
        if (a.subdivide != 1) tok += ",\"subdivide\":" + std::to_string(a.subdivide);
        if (a.chancy && !std::isnan(a.chance)) tok += ",\"chance\":" + num(a.chance);
        return tok + "}";
      };
      std::string t;
      for (const auto& a : c.braid) t += std::string(t.empty() ? "" : ",") + token(a);
      if (c.deferred) {
        const auto& sp = c.spell;
        std::string reads;
        for (const auto& [n, at] : sp.reads)
          reads += std::string(reads.empty() ? "" : ",") + "{\"ref\":{\"name\":" + quote(n) + "},\"kind\":\"text\",\"from\":" + std::to_string(at.first) + ",\"to\":" + std::to_string(at.second) + "}";
        o += ",\"braid\":{\"kind\":\"list\",\"deferred\":{\"generator\":\"spell\",\"call\":" + quote(sp.call) + ",\"at\":{\"line\":" + std::to_string(sp.line) +
             ",\"col\":" + std::to_string(sp.col) + ",\"len\":" + std::to_string(sp.len) + "},\"reads\":[" + reads + "]}}";
      } else if (c.hasDeferred) {
        const auto& d = c.deferredCall;
        std::string reads;
        for (const auto& r : d.reads)
          reads += std::string(reads.empty() ? "" : ",") + "{\"ref\":{\"name\":" + quote(r.ref.name) + "},\"kind\":\"number\",\"from\":" + std::to_string(r.from) + ",\"to\":" + std::to_string(r.to) + "}";
        o += ",\"braid\":{\"kind\":\"list\",\"deferred\":{\"generator\":" + quote(d.generator) + ",\"call\":" + quote(d.call) + ",\"at\":{\"line\":" + std::to_string(c.builtLine) +
             ",\"col\":" + std::to_string(d.col + 1) + ",\"len\":" + std::to_string(d.len) + "},\"reads\":[" + reads + "]}}";
      } else if (!c.noise.empty()) {
        o += ",\"braid\":{\"kind\":\"noise\",\"color\":" + quote(c.noise) + ",\"n\":" + std::to_string(c.noiseN) + (c.noiseHasStep ? ",\"step\":" + num(c.noiseStep) : "") +
             (c.noiseHasRange ? ",\"range\":[" + num(c.noiseLo) + "," + num(c.noiseHi) + "]" : "") + (c.noiseHasFrom ? ",\"from\":" + num(c.noiseFrom) : "") + "}";
      } else if (c.scan) {
        std::string st;
        for (double x : c.scanSteps) st += (st.empty() ? "" : ",") + num(x);
        o += ",\"braid\":{\"kind\":\"scan\",\"steps\":[" + st + "]" + (c.hasScanMode ? ",\"mode\":" + ref(c.scanMode) : std::string()) +
             (c.hasEvenPhase ? ",\"even\":{\"k\":" + std::to_string(c.evenK) + ",\"n\":" + std::to_string(c.evenN) + ",\"phase\":" + ref(c.evenPhase) + "}" : std::string()) + "}";
      } else o += ",\"braid\":{\"kind\":\"list\",\"tokens\":[" + t + "]" + (c.perBeat ? ",\"perBeat\":" + num(c.perBeat) : "") + signature(c) +
                 (c.figure.empty() ? "" : ",\"figure\":{\"kind\":" + quote(c.figure) + ",\"laps\":" + std::to_string(c.figureLaps) + "}") + "}";
    }
    if (c.isLambda) o += ",\"lambda\":" + quote(c.lambda);
    if (!c.frees.empty()) {
      std::string f;
      for (const auto& x : c.frees) f += (f.empty() ? "" : ",") + freeJson(x);
      o += ",\"frees\":[" + f + "]";
    }
    out += (out.size() > 1 ? "," : "") + o + "}";
  }
  return out + "]";
}

// ---- events: the planner's notes over the vector's 40 s, against cells' (each canonical, compared as a set)

constexpr double EVENT_SECONDS = 40;

// Each element of a JSON array, canonical.
std::vector<std::string> elements(const std::string& arr) {
  std::vector<std::string> out;
  size_t i = 0;
  while (i < arr.size() && arr[i] != '[') i++;
  i++;
  for (;;) {
    while (i < arr.size() && (arr[i] == ' ' || arr[i] == '\n' || arr[i] == ',')) i++;
    if (i >= arr.size() || arr[i] == ']') break;
    out.push_back(canon(arr, i));
  }
  return out;
}

std::string adsr(const mc::cells::plan::Adsr& e) {
  return "\"attack\":" + num(e.attack) + ",\"decay\":" + num(e.decay) + ",\"sustain\":" + num(e.sustain) + ",\"release\":" + num(e.release);
}

std::string event(const mc::cells::plan::Note& n) {
  std::string bends;
  for (const auto& b : n.bends) bends += std::string(bends.empty() ? "" : ",") + "{\"at\":" + num(b.at) + ",\"cents\":" + num(b.cents) + (b.ramp ? ",\"ramp\":true" : "") + "}";
  std::string o = "{\"at\":" + num(n.at) + ",\"dur\":" + num(n.dur) + ",\"voice\":" + quote(n.voice) + ",\"freq\":" + num(n.freq) + ",\"bends\":[" + bends + "]";
  if (n.hasValue) o += ",\"value\":" + num(n.value);
  o += ",\"gains\":[" + num(n.gains[0]) + "," + num(n.gains[1]) + "],\"levels\":[{\"at\":" + num(n.at) + ",\"level\":" + num(n.level) + "}";
  for (const auto& l : n.levels) o += ",{\"at\":" + num(l.at) + ",\"level\":" + num(l.level) + (l.ramp ? ",\"ramp\":true" : "") + "}";
  o += "]";
  if (n.hasEnv) o += ",\"env\":{" + adsr(n.env) + "}";
  if (!n.instrument.empty()) o += ",\"instrument\":" + quote(n.instrument);
  if (n.lasting) o += ",\"lasting\":true";
  if (n.ties) o += ",\"ties\":true";
  if (!n.run.empty()) {
    std::string r;
    for (const auto& x : n.run) {
      std::string b;
      for (const auto& y : x.bends) b += std::string(b.empty() ? "" : ",") + "{\"at\":" + num(y.at) + ",\"cents\":" + num(y.cents) + (y.ramp ? ",\"ramp\":true" : "") + "}";
      r += std::string(r.empty() ? "" : ",") + "{\"at\":" + num(x.at) + ",\"dur\":" + num(x.dur) + ",\"freq\":" + num(x.freq) + ",\"bends\":[" + b + "]}";
    }
    o += ",\"legato\":{\"glide\":" + num(n.glide) + ",\"notes\":[" + r + "]}";
  }
  // (a note's moving parameters, and each instrument's it plays through)
  auto paramsOf = [&](const std::vector<mc::cells::plan::EnvParam>& params, const std::vector<mc::cells::plan::PointParam>& moves) {
    std::string p;
    for (const auto& e : params)
      p += (p.empty() ? "" : ",") + quote(e.key) + ":{\"kind\":\"env\",\"from\":" + num(e.from) + ",\"peak\":" + num(e.peak) + "," + adsr(e.env) +
           (e.hasUnit ? ",\"unit\":{\"kind\":\"env\",\"from\":" + num(e.from) + ",\"peak\":" + num(e.unitPeak) + "," + adsr(e.env) + "}" : "") + "}";
    auto points = [&](const std::vector<mc::cells::plan::PointParam::Point>& ps) {
      std::string pts;
      for (const auto& x : ps)
        pts += std::string(pts.empty() ? "" : ",") + "{\"at\":" + num(x.at) + ",\"value\":" + num(x.value) + (x.ramp ? ",\"ramp\":true" : "") + "}";
      return "{\"kind\":\"points\",\"points\":[" + pts + "]";
    };
    for (const auto& m : moves)
      p += (p.empty() ? "" : ",") + quote(m.key) + ":" + points(m.points) + (m.unit.empty() ? "" : ",\"unit\":" + points(m.unit) + "}") + "}";
    return "{" + p + "}";
  };
  // (a voice plays its instruments' parameters as its own here, instruments.h; cells lists each in its instrument alone)
  std::vector<mc::cells::plan::EnvParam> params;
  std::vector<mc::cells::plan::PointParam> moves;
  auto taken = [&](const std::string& key) {
    for (const auto& x : n.through) {
      for (const auto& e : x.params) if (e.key == key) return true;
      for (const auto& m : x.moves) if (m.key == key) return true;
    }
    return false;
  };
  for (const auto& e : n.params) if (!taken(e.key)) params.push_back(e);
  for (const auto& m : n.moves) if (!taken(m.key)) moves.push_back(m);
  if (!params.empty() || !moves.empty()) o += ",\"params\":" + paramsOf(params, moves);
  if (!n.through.empty()) {
    std::string t;
    for (const auto& x : n.through)
      t += std::string(t.empty() ? "" : ",") + "{\"instrument\":" + quote(x.instrument) +
           (x.params.empty() && x.moves.empty() ? "" : ",\"params\":" + paramsOf(x.params, x.moves)) + "}";
    o += ",\"through\":[" + t + "]";
  }
  if (!n.ring.empty()) o += ",\"ring\":{\"voice\":" + quote(n.ring) + ",\"ratio\":" + num(n.ratio) + "}";
  if (!n.midi.empty()) {
    std::string m;
    for (const auto& x : n.midi)
      m += std::string(m.empty() ? "" : ",") + "{\"card\":" + quote(x.card) + ",\"mix\":" + (x.mix.empty() ? std::string("null") : quote(x.mix)) + ",\"channel\":" + std::to_string(x.channel) + ",\"port\":" +
           std::to_string(x.port) + ",\"gain\":" + num(x.gain) + "}";
    o += ",\"midi\":[" + m + "]";
  }
  if (n.held) o += ",\"held\":true";
  return canon(o + "}");
}

// Two canonical texts alike but for numbers a rounding apart (relative 1e-8: one unit in the 9th digit, at a tie; or
// within 1e-9 of each other, where a value that is 0 in exact arithmetic is a float's residue, a vibrato's 1e-5 cents).
bool sameWithin(const std::string& a, const std::string& b) {
  size_t i = 0, j = 0;
  auto isNum = [](char c) { return std::isdigit(static_cast<unsigned char>(c)) || c == '-' || c == '.' || c == 'e' || c == '+'; };
  while (i < a.size() && j < b.size()) {
    if (isNum(a[i]) && isNum(b[j]) && (std::isdigit(static_cast<unsigned char>(a[i])) || a[i] == '-')) {
      char* ea;
      char* eb;
      const double x = std::strtod(a.c_str() + i, &ea), y = std::strtod(b.c_str() + j, &eb);
      if (std::fabs(x - y) > 1e-8 * std::max(std::fabs(x), std::fabs(y)) && std::fabs(x - y) > 1e-9) return false;
      i = static_cast<size_t>(ea - a.c_str()), j = static_cast<size_t>(eb - b.c_str());
      continue;
    }
    if (a[i] != b[j]) return false;
    i++, j++;
  }
  return i == a.size() && j == b.size();
}

struct Events {
  int equal = 0, refused = 0, differ = 0;
};

// What a piece laid another way is called: a fault, or one an issue already holds (--notes' <known>).
const char* verdict = "FAIL";

// An example's notes laid by the planner against the vector's events. Returns false where they differ.
bool events(const std::string& id, const std::string& json, const std::vector<mc::cells::Cell>& cells, Events& tally, bool verbose) {
  mc::cells::plan::Planner p;
  if (!p.lay(cells)) {
    tally.refused++;
    if (verbose) std::printf("  events refused %s: %s\n", id.c_str(), p.error().c_str());
    return true;
  }
  std::vector<std::string> want = elements(value(json, "events")), got;
  for (const auto& n : p.between(0, EVENT_SECONDS)) got.push_back(event(n));
  if (!p.unlaid().empty()) {
    tally.refused++;
    if (verbose) std::printf("  events refused %s: %s\n", id.c_str(), p.unlaid().c_str());
    return true;
  }
  std::sort(want.begin(), want.end());
  std::sort(got.begin(), got.end());
  // (and laid a window at a time, as a board lays them: 2,048 frames at 48 kHz, the same notes)
  std::vector<std::string> windowed;
  constexpr double WINDOW = 2048.0 / 48000;
  for (double w = 0; w < EVENT_SECONDS; w += WINDOW)
    for (const auto& n : p.between(w, std::min(EVENT_SECONDS, w + WINDOW))) windowed.push_back(event(n));
  std::sort(windowed.begin(), windowed.end());
  if (windowed != got) {
    tally.differ++;
    std::printf("%s %s: laid in windows of 2,048 frames, %zu notes, %zu whole\n", verdict, id.c_str(), windowed.size(), got.size());
    return false;
  }
  if (want == got) return tally.equal++, true;
  std::vector<std::string> missing, extra;
  std::set_difference(want.begin(), want.end(), got.begin(), got.end(), std::back_inserter(missing));
  std::set_difference(got.begin(), got.end(), want.begin(), want.end(), std::back_inserter(extra));
  // (a number a rounding apart, written on either side of a 9-digit tie, is the same number)
  if (missing.size() == extra.size()) {
    std::vector<bool> used(extra.size());
    size_t matched = 0;
    for (const auto& m : missing)
      for (size_t k = 0; k < extra.size(); k++)
        if (!used[k] && sameWithin(m, extra[k])) {
          used[k] = true, matched++;
          break;
        }
    if (matched == missing.size()) return tally.equal++, true;
  }
  tally.differ++;
  std::printf("%s %s: events differ: %zu of cells' missing, %zu extra (of %zu)\n", verdict, id.c_str(), missing.size(), extra.size(), want.size());
  if (verbose) for (size_t k = 0; k < std::min<size_t>(4, missing.size()); k++) std::printf("    want %s\n    got  %s\n", missing[k].c_str(), k < extra.size() ? extra[k].c_str() : "");
  for (size_t i = 0; i < std::min<size_t>(2, missing.size()); i++) std::printf("  want %s\n", missing[i].substr(0, 400).c_str());
  for (size_t i = 0; i < std::min<size_t>(2, extra.size()); i++) std::printf("  got  %s\n", extra[i].substr(0, 400).c_str());
  return false;
}

// dB: the difference's RMS under the reference's; a board's build (MC_CELLS_FAST, in float) is held to -70
#if MC_CELLS_FAST
constexpr double WITHIN = -70;
#else
constexpr double WITHIN = -80;
#endif

// ---- live: a piece played as a board plays it (live.h), the planner laying each window of 2,048 frames before the
// renderer reaches it, through the queue, against the same piece with every note pressed before the first block, and
// against cells' own player

struct Played {
  int equal = 0, refused = 0, differ = 0, heard = 0, off = 0;
  int midiPieces = 0, midiNotes = 0, midiOff = 0, midiCollided = 0;
};

// The MIDI a stage sent, as the notes it struck (each port, channel, key, velocity, its channel's bend, its frames on
// and off; -1: still held), sorted: what pieces.ts writes of cells' own.
struct Wire {
  std::vector<std::vector<long>> notes;
  std::map<long, size_t> open;  // port|channel|key: its note
  std::map<long, long> bend;    // port|channel
  void operator()(const mc::cells::live::Message& m) {
    const long ch = (m.port << 4) | (m.data[0] & 15), key = (ch << 7) | m.data[1];
    const int kind = m.data[0] & 0xf0;
    if (kind == 0xe0) {
      bend[ch] = m.data[1] | (m.data[2] << 7);
      // (a bend while a note of its channel sounds: that note's)
      for (const auto& [k, i] : open)
        if ((k >> 7) == ch) notes[i].push_back(m.frame), notes[i].push_back(bend[ch]);
    }
    else if (kind == 0x90) {
      open[key] = notes.size();
      notes.push_back({m.port, (m.data[0] & 15) + 1, m.data[1], m.data[2], bend.count(ch) ? bend[ch] : 8192, m.frame, -1});
    } else if (kind == 0x80 && open.count(key)) {
      notes[open[key]][6] = m.frame;
      open.erase(key);
    }
  }
};

std::string midiText(std::vector<std::vector<long>> notes) {
  std::sort(notes.begin(), notes.end());
  std::string o = "[";
  for (size_t i = 0; i < notes.size(); i++) {
    o += i ? ",[" : "[";
    for (size_t k = 0; k < notes[i].size(); k++) o += (k ? "," : "") + std::to_string(notes[i][k]);
    o += "]";
  }
  return o + "]";
}

// A list of notes as midiText writes it, read back.
std::vector<std::vector<long>> midiNotes(const std::string& t) {
  std::vector<std::vector<long>> out;
  for (size_t i = 1; i < t.size(); i++) {
    if (t[i] != '[') continue;
    std::vector<long> n;
    size_t j = i + 1;
    while (j < t.size() && t[j] != ']') {
      char* e = nullptr;
      n.push_back(std::strtol(t.c_str() + j, &e, 10));
      j = static_cast<size_t>(e - t.c_str());
      if (t[j] == ',') j++;
    }
    out.push_back(n);
    i = j;
  }
  return out;
}

// Notes of one key on one channel that overlap in cells' list (two parts struck on one key at once, as a stab over a
// pad): cells lists each note whole, which no wire can send (a key sounds once), so they are left out of both lists
// and counted. Returns how many of cells' notes were.
int dropCollisions(std::vector<std::vector<long>>& want, std::vector<std::vector<long>>& got) {
  std::sort(want.begin(), want.end());
  std::vector<bool> hit(want.size(), false);
  for (size_t a = 0; a < want.size(); a++)
    for (size_t b = a + 1; b < want.size(); b++) {
      if (want[b][0] != want[a][0] || want[b][1] != want[a][1] || want[b][2] != want[a][2]) continue;
      if (want[a][6] < 0 || want[b][5] < want[a][6]) hit[a] = hit[b] = true;
    }
  std::vector<std::vector<long>> keep, ons;
  for (size_t a = 0; a < want.size(); a++)
    if (hit[a]) ons.push_back({want[a][0], want[a][1], want[a][2], want[a][5]});
    else keep.push_back(want[a]);
  const int dropped = static_cast<int>(want.size() - keep.size());
  want = keep;
  std::vector<std::vector<long>> left;
  for (auto& n : got) {
    bool gone = false;
    for (auto& o : ons) gone = gone || (n[0] == o[0] && n[1] == o[1] && n[2] == o[2] && n[5] == o[3]);
    if (!gone) left.push_back(n);
  }
  got = left;
  return dropped;
}

constexpr double LIVE_SECONDS = 10;  // pieces.ts renders as long

bool live(const std::string& id, const std::vector<mc::cells::Cell>& cells, Played& tally, bool verbose) {
  using namespace mc::cells::live;
  Score score, whole;
  Stage stage, all;
  if (!score.begin(cells) || !whole.begin(cells)) {
    tally.refused++;
    std::printf("FAIL %s: the score refuses it: %s\n", id.c_str(), score.error().c_str());
    return false;
  }
  // (both channels: the left is what a mono stage plays, sample for sample)
  if (!stage.begin(cells, score.voices(), &score.keys(), 48000, true, &score.tapes(), &score.bodies()) || !all.begin(cells, whole.voices(), &whole.keys(), 48000, true, &whole.tapes(), &whole.bodies())) {
    // (every example of profile 1 or less plays: one the stage refuses fails the run)
    tally.refused++;
    std::printf("FAIL %s: the live stage refuses it: %s\n", id.c_str(), stage.error().c_str());
    return false;
  }
  static Cues q, qa;
  // (what the piece before left on the queues, laid ahead past its end, is no cue of this one)
  for (Cue stale; q.pop(&stale) || qa.pop(&stale);) {
  }
  const long frames = static_cast<long>(LIVE_SECONDS * 48000), BLOCK = 64;
  while (whole.ahead() < frames + WINDOW) {
    whole.fill(qa, whole.ahead());
    Cue c;
    while (qa.pop(&c)) all.take(c);
  }
  std::vector<float> a(frames), ar(frames), b(BLOCK), br(BLOCK);
  long first = -1;
  Wire wire;
  for (long f = 0; f < frames; f += BLOCK) {
    score.fill(q, stage.position());
    stage.render(q, a.data() + f, ar.data() + f, BLOCK, wire);
    all.render(qa, b.data(), br.data(), BLOCK, [](const Message&) {});
    for (long k = 0; k < BLOCK && first < 0; k++)
      if (a[f + k] != b[k] || ar[f + k] != br[k]) first = f + k;
  }
  // (a note dropped for a parameter the score had no key for is played wrong, never meant)
  if (score.unkeyed() || whole.unkeyed()) {
    tally.differ++;
    std::printf("FAIL %s: %zu notes dropped live for a moving parameter the score had no key for\n", id.c_str(), std::max(score.unkeyed(), whole.unkeyed()));
    return false;
  }
  // (and as cells' own player plays it, where run.sh had cells render the pieces: tools/cells_vectors/pieces.ts)
  if (const char* folder = std::getenv("CELLS_PIECES")) {
    const std::string raw = slurp(std::string(folder) + "/" + id + ".f32");
    if (raw.size() != static_cast<size_t>(frames) * 4) {
      std::printf("FAIL %s: cells' render of the piece is %zu bytes, not %ld seconds\n", id.c_str(), raw.size(), static_cast<long>(LIVE_SECONDS));
      return tally.off++, false;
    }
    // each channel, the difference's energy under the reference's
    double db = -300;
    for (int side = 0; side < 2; side++) {
      const std::string data = side ? slurp(std::string(folder) + "/" + id + ".right.f32") : raw;
      if (data.size() != raw.size()) {
        std::printf("FAIL %s: cells' right channel is %zu bytes\n", id.c_str(), data.size());
        return tally.off++, false;
      }
      std::vector<float> want(static_cast<size_t>(frames));
      std::memcpy(want.data(), data.data(), data.size());
      const std::vector<float>& got = side ? ar : a;
      double e = 0, r = 0;
      for (long k = 0; k < frames; k++) {
        const double d = static_cast<double>(got[k]) - want[k];
        e += d * d;
        r += static_cast<double>(want[k]) * want[k];
      }
      db = std::max(db, r > 0 ? 10 * std::log10(std::max(e, 1e-300) / r) : (e > 0 ? 0 : -300));
    }
    if (verbose || db > WITHIN) std::printf("  %s %s: played live, %.1f dB of cells' player (the further of its two channels)\n", db <= WITHIN ? "live" : "LIVE OFF", id.c_str(), db);
    if (db > WITHIN) return tally.off++, false;
    tally.heard++;
    // its MIDI, as cells sends it (a note on at 10 s still sounding: held, as cells' list has it)
    std::string want_midi = slurp(std::string(folder) + "/" + id + ".midi.json");
    while (!want_midi.empty() && (want_midi.back() == '\n')) want_midi.pop_back();
    for (auto& n : wire.notes)
      if (n[6] >= frames) n[6] = -1;
    std::string got_midi = midiText(wire.notes);
    if (got_midi != want_midi) {
      // (where they differ, cells' notes on a key another holds then left out of both: no wire sends those whole)
      std::vector<std::vector<long>> wantNotes = midiNotes(want_midi), gotNotes = wire.notes;
      const int collided = dropCollisions(wantNotes, gotNotes);
      tally.midiCollided += collided;
      if (collided && verbose) std::printf("  midi %s: %d of cells' notes on a key another note holds then, not compared\n", id.c_str(), collided);
      want_midi = midiText(wantNotes);
      got_midi = midiText(gotNotes);
    }
    if (!wire.notes.empty() || want_midi != "[]") tally.midiPieces++, tally.midiNotes += static_cast<int>(wire.notes.size());
    if (got_midi != want_midi) {
      size_t i = 0;
      while (i < got_midi.size() && i < want_midi.size() && got_midi[i] == want_midi[i]) i++;
      const size_t from = i > 60 ? i - 60 : 0;
      std::printf("FAIL %s: its MIDI differs from cells' from byte %zu:\n  got  ...%s\n  want ...%s\n", id.c_str(), i, got_midi.substr(from, 160).c_str(), want_midi.substr(from, 160).c_str());
      return tally.midiOff++, false;
    }
  }
  if (first < 0 && stage.late() == 0 && stage.pressed() == all.pressed()) return tally.equal++, true;
  tally.differ++;
  std::printf("FAIL %s: played live, %zu notes (%zu late) for %zu; first frame that differs %ld\n", id.c_str(), stage.pressed(), stage.late(), all.pressed(), first);
  return false;
}

// ---- renders: one key pressed at 0 and let go at the vector's release, the left channel against cells' own

struct Renders {
  int tried = 0, within = 0, refused = 0, off = 0, unchecked = 0;
};

void sound(const std::string& dir, const std::string& id, const std::string& json, const std::string& voice, const std::vector<mc::cells::Cell>& cells, bool carded, Renders& r, bool verbose) {
  const char* renders = std::getenv("CELLS_RENDERS");  // another folder of references (one key alone, while working)
  const std::string raw = slurp((renders ? std::string(renders) : dir) + "/" + id + ".f32");
  const size_t frames = raw.size() / 4;
  std::vector<float> want(frames);
  std::memcpy(want.data(), raw.data(), frames * 4);
  r.tried++;
  mc::cells::Press press;
  mc::cells::Pressed note;
  mc::cells::VoiceSpec spec;
  double velocity = 1;
  if (const std::string v = value(value(json, "press"), "velocity"); !v.empty() && v != "null") velocity = std::strtod(v.c_str(), nullptr);
  if (!press.press(cells, voice, 0, &note, &spec, carded, velocity)) {
    r.refused++;
    if (verbose) std::printf("  render refused %s (&%s): %s\n", id.c_str(), voice.c_str(), press.error().c_str());
    return;
  }
  const double RATE = 48000, RELEASE = 0.25;
  const long CHUNK = 2048;
  // its knobs turned, each [cell, value, at] (decision 123): before the chunk its time falls in, as a host turns one
  struct Turn {
    std::string cell;
    double value, at;
  };
  std::vector<Turn> turns;
  {
    const std::string t = value(value(json, "press"), "turns");
    for (size_t i = t.find("[\""); i != std::string::npos; i = t.find("[\"", i + 1)) {
      const size_t q = t.find('"', i + 2);
      char* end;
      const double v = std::strtod(t.c_str() + q + 2, &end);
      const double at = std::strtod(end + 1, nullptr);
      turns.push_back({t.substr(i + 2, q - i - 2), v, at});
    }
  }
  size_t turned = 0;
  mc::cells::render::Synth synth;
  // (pressed into a piece with a card of its own, which writes postgain=.4, the card's master is .4 at the card's scale of
  // 2.5: 1; into the core alone, the built-in card's)
  synth.begin(spec, RATE, carded ? 1 : mc::cells::render::BUILTIN_POSTGAIN);
  synth.press(note);
  std::vector<float> got(frames);
  bool released = false;
  // (in chunks of the live player's window; the key let go on its frame, as the player lays a hand: a chunk split there)
  const long gate = static_cast<long>(std::ceil(RELEASE * RATE));
  for (long at = 0; at < static_cast<long>(frames);) {
    long n = std::min(CHUNK - at % CHUNK, static_cast<long>(frames) - at);
    if (carded && !released && at < gate && at + n > gate) n = gate - at;
    if (!released && (carded ? at >= gate : (at + n) / RATE > RELEASE)) {
      synth.release(RELEASE);
      released = true;
    }
    for (; turned < turns.size() && turns[turned].at < (at + n) / RATE; turned++)
      if (!synth.knob(turns[turned].cell, turns[turned].value, turns[turned].at)) {
        r.off++;
        std::printf("  RENDER OFF %s: no knob %s\n", id.c_str(), turns[turned].cell.c_str());
        return;
      }
    synth.render(got.data() + at, n);
    at += n;
  }
  if (const char* dump = std::getenv("CELLS_DUMP"); dump && id == dump) {
    std::FILE* f = std::fopen("/tmp/got.f32", "wb");
    std::fwrite(got.data(), 4, frames, f);
    std::fclose(f);
  }
  double diff = 0, ref = 0, worst = 0;
  size_t worstAt = 0;
  for (size_t i = 0; i < frames; i++) {
    const double d = static_cast<double>(got[i]) - want[i];
    diff += d * d;
    ref += static_cast<double>(want[i]) * want[i];
    if (std::fabs(d) > worst) worst = std::fabs(d), worstAt = i;
  }
  const double db = 10 * std::log10((diff + 1e-30) / (ref + 1e-30));
  // (vectors that pressed the key into the core alone, before cells' PR #1198, hold every voice's drone under it, which
  // no key plays: rendered, not checked)
  if (!carded && !std::getenv("CELLS_RENDERS")) {
    r.unchecked++;
    if (verbose) std::printf("  render %s (&%s): %.1f dB (not checked: the vector holds the core's drones too)\n", id.c_str(), voice.c_str(), db);
    return;
  }
  if (db <= WITHIN) r.within++;
  else r.off++;
  if (verbose || db > WITHIN)
    std::printf("  %s %s (&%s): %.1f dB, worst %.3g at frame %zu\n", db <= WITHIN ? "render" : "RENDER OFF", id.c_str(), voice.c_str(), db, worst, worstAt);
}

// A vector's header, its parameters and controls, as one line in headers.ts's spelling: what cells' `coreHeader` reads.
std::string headerLine(const mc::cells::bytecode::Bytecode& b) {
  using mc::cells::bytecode::Bytecode;
  using mc::cells::bytecode::Control;
  std::string out;
  for (size_t k = 0; k < b.parameters.size(); k++)
    out += (k ? "," : "") + b.names[b.parameters[k].name].str() + ":" + std::to_string(b.parameters[k].kind);
  for (const Control& c : b.controls) {
    const int flags = (c.played ? 1 : 0) | (c.whole ? 2 : 0) | (c.log ? 4 : 0);
    std::string tail;
    if (c.kind == Control::Choice || c.kind == Control::Note)
      for (size_t k = 0; k < c.choices.size(); k++) tail += (k ? "," : "") + c.choices[k].str();
    else if (c.kind == Control::Braid) tail = c.braid.str();
    else if (c.kind == Control::Text) tail = c.text.str();
    out += " ; " + c.address.str() + "|" + std::to_string(c.kind) + "|" + std::to_string(flags) + "|" + Bytecode::jsNumber(c.value) + "|" +
           Bytecode::jsNumber(c.lo) + "|" + Bytecode::jsNumber(c.hi) + "|" + c.unit.str() + "|" + tail;
  }
  return out;
}

}  // namespace

// The numbers of a JSON array of numbers.
std::vector<double> numbers(const std::string& arr) {
  std::vector<double> out;
  for (const std::string& e : elements(arr)) out.push_back(std::strtod(e.c_str(), nullptr));
  return out;
}

// A processor (cells #1238) played over the vector's keys as cells' heldOf plays it: each change held at its time
// (Score::hold, into its cell), the windows laid as the live player lays them, its notes (each start, end, voice,
// pitch and level) against the vector's. A lasting note's end is where a load let it go. Returns false where they differ.
bool held(const std::string& id, const std::string& json, const std::vector<mc::cells::Cell>& cells, Events& tally, bool verbose) {
  using namespace mc::cells::live;
  const std::string h = value(json, "held");
  const double seconds = std::strtod(value(h, "seconds").c_str(), nullptr), rate = std::strtod(value(h, "rate").c_str(), nullptr);
  std::string into = value(h, "into");
  into = into.size() >= 2 ? into.substr(1, into.size() - 2) : "in";
  Score score;
  auto refuse = [&](const std::string& why) {
    tally.refused++;
    if (verbose) std::printf("  held refused %s: %s\n", id.c_str(), why.c_str());
    return true;
  };
  const std::vector<std::string> changes = elements(value(h, "timeline"));
  auto keysOf = [&](const std::string& c, std::vector<int>* keys, std::vector<int>* velocities) {
    for (double k : numbers(value(c, "keys"))) keys->push_back(static_cast<int>(k));
    for (double v : numbers(value(c, "velocities"))) velocities->push_back(static_cast<int>(v));
  };
  // (begun over the keys held first, as a host loads a processor; a later change held at its time)
  size_t next = 0;
  {
    std::vector<int> keys, velocities;
    if (!changes.empty() && std::strtod(value(changes[0], "at").c_str(), nullptr) == 0) keysOf(changes[next++], &keys, &velocities);
    if (!score.begin(cells, keys, velocities, into, rate)) return refuse(score.error());
  }
  struct Onset {
    double at, end;
    uint16_t voice;
    double freq, level;
    bool open;
    double over = INFINITY;  // where a load let it go
  };
  std::vector<Onset> got;
  const long total = static_cast<long>(std::llround(seconds * rate));
  static Cues q;
  for (Cue stale; q.pop(&stale);) {
  }
  for (long frame = 0; frame < total; frame += WINDOW) {
    // (each change held in the window it falls in, as a host's keys are)
    while (next < changes.size() && std::llround(std::strtod(value(changes[next], "at").c_str(), nullptr) * rate) < frame + WINDOW) {
      const std::string& c = changes[next++];
      std::vector<int> keys, velocities;
      keysOf(c, &keys, &velocities);
      if (!score.hold(keys, velocities, std::strtod(value(c, "at").c_str(), nullptr), into)) return refuse(score.error());
    }
    score.fill(q, frame);
    for (Cue c; q.pop(&c);) {
      if (c.isBend || c.isPoint || c.isLevel) continue;
      if (c.isRelease) {
        for (Onset& o : got)
          if (o.open && o.voice == c.voice && std::fabs(1200 * std::log2(o.freq / c.freq)) < 1) {
            o.over = c.at, o.open = false;
            break;
          }
        continue;
      }
      // (its end as the renderer gates it: render.ts, a note's length articulated, a drone's held)
      const double gate = c.held ? c.dur : std::max(0.02, c.dur * mc::cells::render::ARTICULATION);
      got.push_back({c.at, c.at + gate, c.voice, c.freq, c.level, c.lasting});
    }
  }
  // (the vector's own notes, its last field: a chord's notes in its tree come before them)
  const size_t at = json.rfind("\"notes\":");
  std::vector<std::string> want = elements(at == std::string::npos ? "" : value(json.substr(at), "notes")), mine;
  if (!score.unlaid().empty()) return refuse(score.unlaid());
  for (const Onset& o : got) {
    if (o.at * rate >= total - 1e-6) continue;  // (struck after the vector's last frame)
    const std::string voice = o.voice < score.voices().size() ? score.voices()[o.voice] : "";
    const double end = o.end > seconds ? std::min(o.end, o.over) : o.end;
    // (a note's end as the vector has it: past its seconds, where a load let it go, else where it ends)
    mine.push_back("{\"at\":" + num(o.at) + ",\"end\":" + num(end) + ",\"voice\":" + quote(voice) + ",\"freq\":" + num(o.freq) + ",\"level\":" + num(o.level) + "}");
  }
  for (auto& w : want) w = canon(w);
  for (auto& m : mine) m = canon(m);
  std::sort(want.begin(), want.end());
  std::sort(mine.begin(), mine.end());
  if (want == mine) return tally.equal++, true;
  tally.differ++;
  std::printf("FAIL %s: its notes over the keys held differ (%zu of cells', %zu here)\n", id.c_str(), want.size(), mine.size());
  if (verbose) {
    std::vector<std::string> missing, extra;
    std::set_difference(want.begin(), want.end(), mine.begin(), mine.end(), std::back_inserter(missing));
    std::set_difference(mine.begin(), mine.end(), want.begin(), want.end(), std::back_inserter(extra));
    for (size_t i = 0; i < missing.size() && i < 6; i++) std::printf("    want %s\n", missing[i].c_str());
    for (size_t i = 0; i < extra.size() && i < 6; i++) std::printf("    got  %s\n", extra[i].c_str());
  }
  return false;
}

// A processor's keys changed 600 times at random, each change written anew in place (Score::hold) and each by laying the
// piece again: the same cues, whatever was held before. Up to 7 keys, often none, some changed again before they sound.
bool rekeyed(const std::string& id, const std::vector<mc::cells::Cell>& cells, int* inPlace) {
  using namespace mc::cells::live;
  Score a, b;
  b.relays = true;
  static Cues qa, qb;
  for (Cue c; qa.pop(&c) || qb.pop(&c);) {
  }
  if (!a.begin(cells, {60, 64, 67}, {100, 90, 80}) || !b.begin(cells, {60, 64, 67}, {100, 90, 80})) return true;  // (refused: told by `held`)
  if (a.rekeys()) ++*inPlace;
  uint32_t seed = 1;
  auto draw = [&](uint32_t n) { return seed = seed * 1664525 + 1013904223, (seed >> 8) % n; };
  auto told = [](const Cue& c) {
    std::string s;
    auto add = [&](double x) { char t[40]; std::snprintf(t, sizeof t, "%.17g ", x); s += t; };
    for (double x : {c.at, c.dur, c.freq, c.gains[0], c.gains[1], c.level, c.env.attack, c.env.decay, c.env.sustain, c.env.release}) add(x);
    for (int x : {int(c.voice), int(c.held), int(c.lasting), int(c.hasEnv), int(c.params), int(c.sends), int(c.isBend), int(c.isPoint), int(c.isLevel), int(c.isRelease), int(c.marks), int(c.ramps), int(c.bends), int(c.points), int(c.levels)}) add(x);
    for (int k = 0; k < c.marks; k++) add(c.body.mark[k].at), add(c.body.mark[k].value);
    if (!c.marks)
      for (int k = 0; k < c.params; k++) add(c.body.param[k].key), add(c.body.param[k].from), add(c.body.param[k].peak);
    return s;
  };
  int changes = 0;
  long cues = 0;
  for (long w = 0; changes < 600; w++) {
    for (uint32_t n = draw(4) == 0 ? 1 + draw(2) : 0; n; n--, changes++) {
      std::vector<int> keys, velocities;
      for (uint32_t k = draw(4) ? draw(8) : 0; k; k--) keys.push_back(36 + static_cast<int>(draw(60))), velocities.push_back(static_cast<int>(draw(128)));
      const double at = static_cast<double>((w + static_cast<long>(draw(2))) * WINDOW) / 48000;
      if (a.hold(keys, velocities, at) != b.hold(keys, velocities, at)) return std::printf("FAIL %s: keys held anew are refused one way alone: %s%s\n", id.c_str(), a.error().c_str(), b.error().c_str()), false;
    }
    a.fill(qa, w * WINDOW), b.fill(qb, w * WINDOW);
    for (Cue x, y;; cues++) {
      const bool ga = qa.pop(&x), gb = qb.pop(&y);
      if (!ga && !gb) break;
      if (ga != gb || told(x) != told(y)) return std::printf("FAIL %s: keys held anew differ from the piece laid again, at window %ld after %d changes\n", id.c_str(), w, changes), false;
    }
  }
  if (cues < 100 || a.error() != b.error()) return std::printf("FAIL %s: %ld cues in 600 changes of keys; %s\n", id.c_str(), cues, a.error().c_str()), false;
  return true;
}

int main(int argc, char** argv) {
  if (argc < 2) { std::fprintf(stderr, "usage: runner <fixtures/native>\n"); return 2; }
  const std::string dir = argv[1];
  const std::string index = slurp(dir + "/index.json");
  std::vector<std::pair<std::string, std::string>> vectors;
  std::map<std::string, std::string> voices;
  for (size_t at = 0; (at = index.find("\"id\": \"", at)) != std::string::npos;) {
    at += 7;
    std::string id = index.substr(at, index.find('"', at) - at);
    size_t kind = index.find("\"kind\": \"", at) + 9;
    vectors.emplace_back(id, index.substr(kind, index.find('"', kind) - kind));
    size_t close = index.find('}', at), voice = index.find("\"voice\": \"", at);
    if (voice < close) voices[id] = index.substr(voice + 10, index.find('"', voice + 10) - voice - 10);
  }
  int failed = 0;
  const bool verbose = std::string(argv[argc - 1]) == "-v";
  const bool notesOnly = argc > 4 && std::string(argv[2]) == "--notes";
  const int least = notesOnly ? std::atoi(argv[3]) : 0;
  std::map<std::string, std::string> known;  // (the pieces of this folder's seed the list names, each with its issue)
  if (notesOnly) {
    std::istringstream in(slurp(argv[4]));
    const std::string seed = vectors.empty() ? "" : vectors[0].first.substr(0, vectors[0].first.find('.') + 1);
    for (std::string row, id, issue; std::getline(in, row);)
      if (std::istringstream(row) >> id >> issue && id[0] != '#' && id.compare(0, seed.size(), seed) == 0) known[id] = issue;
  }
  const size_t listed = known.size();
  int trees[2] = {0, 0}, refused[2] = {0, 0}, steppedTrees = 0;
  Events plays, beyond, processors;
  int inPlace = 0;
  Played played, playedBeyond;
  int beyondTrees = 0;
  Renders renders;
  std::map<int, int> profiles[2];
  std::map<int, int> ops;
  size_t tokens = 0, bytes = 0;
  // the headers as cells reads them (headers.ts), where given: each vector's parameters and controls held to them
  std::map<std::string, std::string> headers;
  if (const char* file = std::getenv("CELLS_HEADERS")) {
    std::istringstream in(slurp(file));
    for (std::string row; std::getline(in, row);)
      if (size_t tab = row.find('\t'); tab != std::string::npos) headers[row.substr(0, tab)] = row.substr(tab + 1);
  }
  int headersEqual = 0, parametersRead = 0, controlsRead = 0;
  for (const auto& [id, kind] : vectors) {
    const int laidOff = plays.differ + beyond.differ, failedBefore = failed;
    const auto issue = known.find(id);
    verdict = issue == known.end() ? "FAIL" : "known";
    const std::string json = slurp(dir + "/" + id + ".json");
    const std::string core = field(json, "core");
    const std::vector<uint8_t> code = base64(field(json, "bytecode"));
    mc::cells::bytecode::Bytecode b;
    if (!b.read(code.data(), code.size())) {
      std::printf("FAIL %s: %s\n", id.c_str(), b.error().c_str());
      failed++;
      continue;
    }
    const std::string back = b.text();
    if (back != core) {
      size_t i = 0;
      while (i < back.size() && i < core.size() && back[i] == core[i]) i++;
      std::printf("FAIL %s: its tokens write another text from byte %zu: \"%s\" for \"%s\"\n", id.c_str(), i, back.substr(i, 24).c_str(), core.substr(i, 24).c_str());
      failed++;
      continue;
    }
    if (auto h = headers.find(id); h != headers.end()) {
      const std::string got = headerLine(b);
      if (got != h->second) {
        std::printf("FAIL %s: its header reads another interface: \"%s\" for cells' \"%s\"\n", id.c_str(), got.substr(0, 120).c_str(), h->second.substr(0, 120).c_str());
        failed++;
        continue;
      }
      headersEqual++;
      parametersRead += static_cast<int>(b.parameters.size());
      controlsRead += static_cast<int>(b.controls.size());
    }
    mc::cells::Parser parser;
    const bool instrument = kind == "instrument";
    // (its tree as written, each time still a clock; then its lengths in seconds, as `parse` leaves them)
    const bool parsed = parser.read(b);
    const std::string written = parsed ? tree(parser.cells) : "";
    std::string unread;
    if (!parsed || !mc::cells::settleLengths(parser.cells, &unread)) {
      if (!notesOnly && (instrument || b.profile <= 1)) { std::printf("FAIL %s: %s\n", id.c_str(), (parsed ? unread : parser.error()).c_str()); failed++; }
      else refused[instrument]++;
      if (verbose) std::printf("  refused %s (profile %d): %s\n", id.c_str(), b.profile, (parsed ? unread : parser.error()).c_str());
    } else {
      const std::string want = canon(value(json, "tree")), got = canon(written);
      if (want != got) {
        size_t i = 0;
        while (i < want.size() && i < got.size() && want[i] == got[i]) i++;
        size_t from = i > 60 ? i - 60 : 0;
        std::printf("FAIL %s: its tree differs from byte %zu:\n  got  ...%s\n  want ...%s\n", id.c_str(), i, got.substr(from, 160).c_str(), want.substr(from, 160).c_str());
        failed++;
      } else {
        trees[instrument]++;
        if (kind == "processor") {
          if (!held(id, json, parser.cells, processors, verbose)) failed++;
          if (!rekeyed(id, parser.cells, &inPlace)) failed++;
        } else if (!instrument && b.profile <= 1) {
          steppedTrees++;
          if (!events(id, json, parser.cells, plays, verbose)) failed++;
          else if (!notesOnly && !live(id, parser.cells, played, verbose)) failed++;
        } else if (!instrument) {
          // (past profile 1, #64: what parses is laid, and played live where it is laid as cells lays it, or refused)
          beyondTrees++;
          const int before = beyond.equal;
          if (!events(id, json, parser.cells, beyond, verbose)) failed++;
          else if (!notesOnly && beyond.equal > before && !live(id, parser.cells, playedBeyond, verbose)) failed++;
        }
      }
      if (instrument) sound(dir, id, json, voices[id], parser.cells, !value(json, "load").empty(), renders, verbose);
    }
    if (issue != known.end() && plays.differ + beyond.differ > laidOff) {
      failed = failedBefore;
      known.erase(issue);
    }
    profiles[kind == "instrument"][b.profile]++;
    for (const auto& t : b.tokens) ops[t.op]++;
    tokens += b.tokens.size();
    bytes += code.size();
  }
  if (notesOnly) {
    const int equal = plays.equal + beyond.equal, unlaid = plays.refused + beyond.refused;
    for (const auto& [id, issue] : known) {
      std::printf("FAIL %s: listed with %s, and no longer laid another way: take it off the list\n", id.c_str(), issue.c_str());
      failed++;
    }
    std::printf("altered pieces: %zu, %d laid as cells lays them (at least %d), %d refused by the parser, %d by the planner, %zu listed with an issue, %d failed\n",
                vectors.size(), equal, least, refused[0], unlaid, listed - known.size(), failed);
    return failed || equal < least ? 1 : 0;
  }
  for (int k = 0; k < 2; k++) {
    std::printf("%s by profile:", k ? "instruments" : "examples");
    for (auto [p, n] : profiles[k]) std::printf(" %d:%d", p, n);
    std::printf("\n");
  }
  std::printf("trees as cells parses them: %d instruments, %d examples; refused (a form the parser does not read yet): %d instruments, %d examples\n", trees[1], trees[0], refused[1], refused[0]);
  std::printf("examples of profile 1 or less (#63): %d of %d parsed as cells parses them; their events over %g s: %d as cells', %d refused, %d differ\n",
              steppedTrees, profiles[0][0] + profiles[0][1], EVENT_SECONDS, plays.equal, plays.refused, plays.differ);
  std::printf("examples past profile 1 (#64): %d parsed as cells parses them; their events over %g s: %d as cells', %d refused, %d differ; played live: %d as pressed whole, %d refused, %d differ, %d within %.0f dB of cells' player, %d further off\n",
              beyondTrees, EVENT_SECONDS, beyond.equal, beyond.refused, beyond.differ, playedBeyond.equal, playedBeyond.refused, playedBeyond.differ, playedBeyond.heard, WITHIN, playedBeyond.off);
  std::printf("processors over the keys held (cells #1238): %d as cells plays them, %d refused, %d differ; the keys of %d changed in place, as the piece laid again\n", processors.equal, processors.refused, processors.differ, inPlace);
  std::printf("played live (#63), the planner a window ahead of the renderer, over %g s: %d sample for sample as pressed whole, %d refused, %d differ; %d within %.0f dB of cells' player, %d further off%s\n",
              LIVE_SECONDS, played.equal, played.refused, played.differ, played.heard, WITHIN, played.off, std::getenv("CELLS_PIECES") ? "" : " (not rendered: CELLS_PIECES)");
  std::printf("their MIDI (map=midi), as cells sends it, profiles 0 to 4: %d pieces, %d notes; %d differ; %d of cells' notes on a key another holds then, not compared\n", played.midiPieces + playedBeyond.midiPieces, played.midiNotes + playedBeyond.midiNotes, played.midiOff + playedBeyond.midiOff, played.midiCollided + playedBeyond.midiCollided);
  std::printf("renders within %.0f dB of cells': %d of %d instruments; %d refused (a form the renderer doesn't play yet), %d further off, %d not checked (vectors from before cells' PR #1198)\n", WITHIN, renders.within, renders.tried, renders.refused, renders.off, renders.unchecked);
  if (!headers.empty())
    std::printf("headers as cells reads them: %d of %zu; %d parameters, %d controls\n", headersEqual, vectors.size(), parametersRead, controlsRead);
  std::printf("%zu vectors, %d failed; %zu tokens from %zu bytes, %zu opcodes in use\n", vectors.size(), failed, tokens, bytes, ops.size());
  return failed || renders.off ? 1 : 0;
}
