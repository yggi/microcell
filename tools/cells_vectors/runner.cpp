// Runs yggi/cells' native vectors (fixtures/native/ at the tag in pin.txt) against microcell's cells interpreter
// (yggi/microcell#61). Each vector's bytecode is read (version, dictionary, pools, tables, body) and its tokens written
// back are its core, byte for byte; then the core parser (parser.h) reads the tokens and its cells, written as cells'
// vectors write a tree (bare, keys sorted, 9 significant digits), are the vector's `tree`. Every instrument must parse;
// an example with a form past profile 0 is counted as refused. The events and the renders come with the next steps.
//   runner <fixtures/native> [-v]   (-v: name each refusal and why)
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <map>
#include <sstream>
#include <string>
#include <vector>

#include <microcell/cells/bytecode.h>
#include <microcell/cells/parser.h>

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

std::string num(double x) {
  char buf[40];
  std::snprintf(buf, sizeof buf, "%.9g", x);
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
  return num(std::strtod(word.c_str(), nullptr));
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
std::string ref(const mc::cells::Ref& r) {
  return "{\"name\":" + quote(r.name) + ",\"shift\":0" + (r.slot.empty() ? "" : ",\"slot\":" + quote(r.slot)) + "}";
}

std::string clock(const mc::cells::Step& st) {
  using mc::cells::Step;
  std::string out = "{";
  if (st.whole) out += "\"whole\":true,";
  if (st.kind == Step::Rate) out += "\"kind\":\"rate\",\"perSecond\":" + num(st.perSecond);
  else if (st.kind == Step::Env) out += "\"kind\":\"env\",\"name\":" + quote(st.name);
  else out += "\"kind\":\"driven\",\"driver\":" + ref(st.driver) + ",\"ratio\":" + num(st.ratio);
  return out + "}";
}

std::string tree(const std::vector<mc::cells::Cell>& cells) {
  using mc::cells::Atom;
  std::string out = "[";
  for (const auto& c : cells) {
    std::string o = "{\"name\":" + quote(c.name);
    if (c.oneshot) o += ",\"oneshot\":true";
    if (c.drumNote >= 0) o += ",\"drumNote\":" + std::to_string(c.drumNote);
    if (c.off) o += ",\"off\":true";
    if (c.edge) o += ",\"edge\":true";
    if (c.hold) o += ",\"hold\":true";
    if (c.hasStep) o += ",\"step\":" + clock(c.step);
    if (c.hasEnv) o += ",\"env\":" + ref(c.env);
    if (c.hasPitch) o += ",\"pitch\":" + ref(c.pitch);
    if (!c.map.empty()) o += ",\"map\":{\"kind\":" + quote(c.map) + "}";
    if (c.hasSeed) o += ",\"seed\":" + std::to_string(c.seed);
    if (!c.params.empty()) {
      std::string p;
      for (const auto& [k, v] : c.params) p += (p.empty() ? "" : ",") + quote(k) + ":" + (v.isNumber ? num(v.number) : quote(v.text));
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
    if (c.blank) o += ",\"braid\":{\"kind\":\"blank\"}";
    else {
      std::string t;
      for (const auto& a : c.braid) {
        std::string atom;
        if (a.kind == Atom::Note) atom = "{\"kind\":\"note\",\"value\":" + num(a.value) + ",\"alter\":0}";
        else if (a.kind == Atom::Rest) atom = "{\"kind\":\"rest\"}";
        else {
          std::string ex;
          for (const auto& e : a.exprs) {
            std::string fs;
            for (const auto& f : e) fs += (fs.empty() ? "" : ",") + (f.isRef ? "{\"k\":\"ref\",\"ref\":" + ref(f.ref) + "}" : "{\"k\":\"num\",\"value\":" + num(f.value) + "}");
            ex += std::string(ex.empty() ? "" : ",") + "{\"k\":\"prod\",\"factors\":[" + fs + "]}";
          }
          atom = "{\"kind\":\"mix\",\"exprs\":[" + ex + "]}";
        }
        t += std::string(t.empty() ? "" : ",") + "{\"atom\":" + atom + "}";
      }
      o += ",\"braid\":{\"kind\":\"list\",\"tokens\":[" + t + "]}";
    }
    if (c.isLambda) o += ",\"lambda\":" + quote(c.lambda);
    out += (out.size() > 1 ? "," : "") + o + "}";
  }
  return out + "]";
}

}  // namespace

int main(int argc, char** argv) {
  if (argc < 2) { std::fprintf(stderr, "usage: runner <fixtures/native>\n"); return 2; }
  const std::string dir = argv[1];
  const std::string index = slurp(dir + "/index.json");
  std::vector<std::pair<std::string, std::string>> vectors;
  for (size_t at = 0; (at = index.find("\"id\": \"", at)) != std::string::npos;) {
    at += 7;
    std::string id = index.substr(at, index.find('"', at) - at);
    size_t kind = index.find("\"kind\": \"", at) + 9;
    vectors.emplace_back(id, index.substr(kind, index.find('"', kind) - kind));
  }
  int failed = 0;
  const bool verbose = argc > 2 && std::string(argv[2]) == "-v";
  int trees[2] = {0, 0}, refused[2] = {0, 0};
  std::map<int, int> profiles[2];
  std::map<int, int> ops;
  size_t tokens = 0, bytes = 0;
  for (const auto& [id, kind] : vectors) {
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
    mc::cells::Parser parser;
    const bool instrument = kind == "instrument";
    if (!parser.parse(b)) {
      if (instrument) { std::printf("FAIL %s: %s\n", id.c_str(), parser.error().c_str()); failed++; }
      else refused[instrument]++;
      if (verbose) std::printf("  refused %s (profile %d): %s\n", id.c_str(), b.profile, parser.error().c_str());
    } else {
      const std::string want = canon(value(json, "tree")), got = canon(tree(parser.cells));
      if (want != got) {
        size_t i = 0;
        while (i < want.size() && i < got.size() && want[i] == got[i]) i++;
        size_t from = i > 60 ? i - 60 : 0;
        std::printf("FAIL %s: its tree differs from byte %zu:\n  got  ...%s\n  want ...%s\n", id.c_str(), i, got.substr(from, 160).c_str(), want.substr(from, 160).c_str());
        failed++;
      } else trees[instrument]++;
    }
    profiles[kind == "instrument"][b.profile]++;
    for (const auto& t : b.tokens) ops[t.op]++;
    tokens += b.tokens.size();
    bytes += code.size();
  }
  for (int k = 0; k < 2; k++) {
    std::printf("%s by profile:", k ? "instruments" : "examples");
    for (auto [p, n] : profiles[k]) std::printf(" %d:%d", p, n);
    std::printf("\n");
  }
  std::printf("trees as cells parses them: %d instruments, %d examples; refused (a form past profile 0): %d instruments, %d examples\n", trees[1], trees[0], refused[1], refused[0]);
  std::printf("%zu vectors, %d failed; %zu tokens from %zu bytes, %zu opcodes in use\n", vectors.size(), failed, tokens, bytes, ops.size());
  return failed ? 1 : 0;
}
