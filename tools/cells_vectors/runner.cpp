// Runs yggi/cells' native vectors (fixtures/native/ at the tag in pin.txt) against microcell's cells interpreter
// (yggi/microcell#61). Today: each vector's bytecode is read (version, dictionary, pools, tables, body) and its tokens
// written back are its core, byte for byte. The later profiles add the tree, the events and the renders here.
//   runner <fixtures/native>
#include <cstdio>
#include <fstream>
#include <map>
#include <sstream>
#include <string>
#include <vector>

#include <microcell/cells/bytecode.h>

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
  std::printf("%zu vectors, %d failed; %zu tokens from %zu bytes, %zu opcodes in use\n", vectors.size(), failed, tokens, bytes, ops.size());
  return failed ? 1 : 0;
}
