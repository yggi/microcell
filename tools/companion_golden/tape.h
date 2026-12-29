#pragma once
// The session's tape: every byte companion sends, by port, stamped with the session's time.
#include <Arduino.h>
#include <cstdio>
#include <string>
#include <vector>
#include <microcell/midi.h>

namespace golden {

class Tape {
public:
  void put(const char* port, uint8_t cable, const uint8_t* d, size_t n) {
    char head[48];
    std::snprintf(head, sizeof head, "%9.3f %s.%u", nowUs() / 1000.0, port, cable);
    std::string line = head;
    char b[4];
    for (size_t i = 0; i < n; ++i) { std::snprintf(b, sizeof b, " %02X", d[i]); line += b; }
    lines.push_back(line);
  }
  void note(const std::string& s) { lines.push_back("# " + s); }
  void print() const { for (auto& l : lines) std::puts(l.c_str()); }
  size_t size() const { return lines.size(); }
  const std::string& at(size_t i) const { return lines[i]; }
  const std::string& last() const { return lines.back(); }
private:
  std::vector<std::string> lines;
};

inline Tape& tape() { static Tape t; return t; }

// A UART bus on the tape.
class TapePort : public mc::MidiOut {
public:
  explicit TapePort(const char* id) : name(id) {}
  void writeRaw(const uint8_t* d, size_t n, bool mark = true) override {
    tape().put(name, 0, d, n);
    if (mark) last = millis(), seen = true;
  }
  bool isActive(uint32_t now, uint32_t win = 120) const override { return seen && now - last < win; }
private:
  const char* name;
  uint32_t last = 0;
  bool seen = false;
};

}  // namespace golden
