#pragma once
#include <cstdint>
#include <cstdlib>
#include <string>
#include <vector>

// A small JSON reader for what a device reads at boot (a face's layout, ui/face.h): objects, arrays,
// strings (with \" \\ \/ \n \t \uXXXX below 0x80), numbers, true, false, null, into a tree of values.
// Not for the real-time path: it allocates. Pure.
namespace mc::ui::json {

struct Value {
  enum class Kind : uint8_t { Null, Bool, Number, String, Array, Object };
  Kind kind = Kind::Null;
  bool b = false;
  double n = 0;
  std::string s;
  std::vector<Value> items;
  std::vector<std::pair<std::string, Value>> members;  // in their order

  bool isNull() const { return kind == Kind::Null; }
  bool isString() const { return kind == Kind::String; }
  bool isNumber() const { return kind == Kind::Number; }
  bool isArray() const { return kind == Kind::Array; }
  bool isObject() const { return kind == Kind::Object; }

  // A member by key, or a null value.
  const Value& operator[](const char* key) const {
    for (const auto& m : members)
      if (m.first == key) return m.second;
    return none();
  }
  const Value& operator[](size_t i) const { return i < items.size() ? items[i] : none(); }
  size_t size() const { return kind == Kind::Array ? items.size() : members.size(); }

  const std::string& str(const std::string& fallback = empty()) const { return kind == Kind::String ? s : fallback; }
  double num(double fallback = 0) const { return kind == Kind::Number ? n : fallback; }
  bool flag(bool fallback = false) const { return kind == Kind::Bool ? b : fallback; }

  static const Value& none() {
    static const Value v;
    return v;
  }
  static const std::string& empty() {
    static const std::string e;
    return e;
  }
};

class Reader {
public:
  // The value `text` holds; false with `error` and its offset when it holds none.
  bool parse(const char* text, size_t len, Value& out) {
    p = text;
    end = text + len;
    start = text;
    error.clear();
    ws();
    if (!value(out, 0)) return false;
    ws();
    if (p != end) return fail("text after the value");
    return true;
  }
  bool parse(const std::string& text, Value& out) { return parse(text.data(), text.size(), out); }

  std::string error;
  size_t errorAt = 0;

private:
  static constexpr int MAX_DEPTH = 32;
  const char* p = nullptr;
  const char* end = nullptr;
  const char* start = nullptr;

  bool fail(const char* why) {
    error = why;
    errorAt = static_cast<size_t>(p - start);
    return false;
  }
  void ws() {
    while (p < end && (*p == ' ' || *p == '\n' || *p == '\r' || *p == '\t')) ++p;
  }
  bool lit(const char* word) {
    const char* q = p;
    for (; *word; ++word, ++q)
      if (q >= end || *q != *word) return false;
    p = q;
    return true;
  }

  bool value(Value& out, int depth) {
    if (depth > MAX_DEPTH) return fail("nested too deep");
    if (p >= end) return fail("a value was expected");
    switch (*p) {
      case '{': return object(out, depth);
      case '[': return array(out, depth);
      case '"': out.kind = Value::Kind::String; return string(out.s);
      case 't': if (lit("true")) { out.kind = Value::Kind::Bool; out.b = true; return true; } break;
      case 'f': if (lit("false")) { out.kind = Value::Kind::Bool; out.b = false; return true; } break;
      case 'n': if (lit("null")) { out.kind = Value::Kind::Null; return true; } break;
      default:
        if (*p == '-' || (*p >= '0' && *p <= '9')) return number(out);
    }
    return fail("not a value");
  }

  bool number(Value& out) {
    const char* q = p;
    if (q < end && *q == '-') ++q;
    while (q < end && ((*q >= '0' && *q <= '9') || *q == '.' || *q == 'e' || *q == 'E' || *q == '+' || *q == '-')) ++q;
    const std::string digits(p, q);
    char* stop = nullptr;
    out.n = std::strtod(digits.c_str(), &stop);
    if (!stop || *stop != '\0' || digits.empty() || digits == "-") return fail("not a number");
    out.kind = Value::Kind::Number;
    p = q;
    return true;
  }

  bool string(std::string& out) {
    ++p;  // the opening quote
    out.clear();
    while (p < end && *p != '"') {
      char c = *p++;
      if (c == '\\') {
        if (p >= end) break;
        const char e = *p++;
        switch (e) {
          case '"': case '\\': case '/': out += e; break;
          case 'n': out += '\n'; break;
          case 't': out += '\t'; break;
          case 'r': out += '\r'; break;
          case 'b': out += '\b'; break;
          case 'f': out += '\f'; break;
          case 'u': {
            if (end - p < 4) return fail("a short \\u escape");
            const std::string hex(p, p + 4);
            p += 4;
            const long cp = std::strtol(hex.c_str(), nullptr, 16);
            if (cp >= 0x80) return fail("\\u above 0x7F is not read here");
            out += static_cast<char>(cp);
            break;
          }
          default: return fail("an unknown escape");
        }
      } else {
        out += c;
      }
    }
    if (p >= end) return fail("a string without its end");
    ++p;  // the closing quote
    return true;
  }

  bool array(Value& out, int depth) {
    out.kind = Value::Kind::Array;
    ++p;
    ws();
    if (p < end && *p == ']') { ++p; return true; }
    for (;;) {
      out.items.emplace_back();
      ws();
      if (!value(out.items.back(), depth + 1)) return false;
      ws();
      if (p < end && *p == ',') { ++p; continue; }
      if (p < end && *p == ']') { ++p; return true; }
      return fail("an array without ',' or ']'");
    }
  }

  bool object(Value& out, int depth) {
    out.kind = Value::Kind::Object;
    ++p;
    ws();
    if (p < end && *p == '}') { ++p; return true; }
    for (;;) {
      ws();
      if (p >= end || *p != '"') return fail("a key was expected");
      std::string key;
      if (!string(key)) return false;
      ws();
      if (p >= end || *p != ':') return fail("':' was expected");
      ++p;
      ws();
      out.members.emplace_back(std::move(key), Value{});
      if (!value(out.members.back().second, depth + 1)) return false;
      ws();
      if (p < end && *p == ',') { ++p; continue; }
      if (p < end && *p == '}') { ++p; return true; }
      return fail("an object without ',' or '}'");
    }
  }
};

}  // namespace mc::ui::json
