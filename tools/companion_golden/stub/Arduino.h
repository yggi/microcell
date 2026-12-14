#pragma once
// Host stand-ins for the parts of Arduino.h companion uses, for tools/companion_golden. Time is the
// session's: millis() reads it, delay() moves it on.
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
using std::max;
using std::min;

namespace golden {
inline uint64_t& nowUs() { static uint64_t t = 0; return t; }
}
inline uint32_t millis() { return static_cast<uint32_t>(golden::nowUs() / 1000); }
inline uint32_t micros() { return static_cast<uint32_t>(golden::nowUs()); }
inline void delay(uint32_t ms) { golden::nowUs() += static_cast<uint64_t>(ms) * 1000; }
inline void yield() {}
template <typename T, typename L, typename H>
inline T constrain(T v, L lo, H hi) { return v < lo ? static_cast<T>(lo) : (v > hi ? static_cast<T>(hi) : v); }

class String {
public:
  String() = default;
  String(const char* s) : s_(s ? s : "") {}
  String(const std::string& s) : s_(s) {}
  String(int v) : s_(std::to_string(v)) {}
  String(unsigned v) : s_(std::to_string(v)) {}
  String(long v) : s_(std::to_string(v)) {}
  String(unsigned long v) : s_(std::to_string(v)) {}
  void reserve(size_t n) { s_.reserve(n); }
  String& operator+=(const String& o) { s_ += o.s_; return *this; }
  String& operator+=(const char* o) { s_ += o ? o : ""; return *this; }
  String& operator+=(char c) { s_ += c; return *this; }
  const char* c_str() const { return s_.c_str(); }
  size_t length() const { return s_.size(); }
private:
  std::string s_;
};

class HardwareSerial {
public:
  void begin(unsigned long, int = 0, int = -1, int = -1) {}
  size_t write(const uint8_t*, size_t n) { return n; }
  int available() { return 0; }
  int read() { return -1; }
};
inline HardwareSerial Serial, Serial1, Serial2;

struct IPAddress {
  IPAddress(uint8_t, uint8_t, uint8_t, uint8_t) {}
};
