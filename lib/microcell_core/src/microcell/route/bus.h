#pragma once
#include <cstdint>

#include "decl.h"

namespace mc::route {

// ============================================================================
// The bus: one slot per declared input, written by the device's input code (and later by
// engines that publish), read by the router. A write marks what happened (changed, gate on,
// gate off, steps) until the router has processed it. Pure; one task writes and routes.
// ============================================================================

enum Pending : uint8_t { P_CHANGED = 1 << 0, P_ON = 1 << 1, P_OFF = 1 << 2 };

struct Signal {
  float value = 0.0f;     // 0..1 or -1..1 (bipolar); pressure for a pad
  float velocity = 0.0f;  // 0..1, at gate on
  uint8_t note = 60;      // the note a pad or key plays (the device's play model decides)
  bool gate = false;
  int16_t steps = 0;      // relative steps since the last routing
  uint8_t pending = 0;
};

class Bus {
public:
  static constexpr uint8_t MAX_SIGNALS = 48;

  Bus(const InputDecl* d, uint8_t n) : decls(d), count(n > MAX_SIGNALS ? MAX_SIGNALS : n) {}

  uint8_t size() const { return count; }
  const InputDecl& decl(uint8_t i) const { return decls[i]; }
  const Signal& at(uint8_t i) const { return s[i]; }
  bool bipolar(uint8_t i) const { return i < count && decls[i].kind == KIND_BIPOLAR; }

  int indexOf(const char* id) const {
    for (uint8_t i = 0; i < count; ++i) if (std::strcmp(decls[i].id, id) == 0) return i;
    return -1;
  }

  void set(uint8_t i, float v) {
    if (i >= count || s[i].value == v) return;
    s[i].value = v;
    s[i].pending |= P_CHANGED;
  }
  void gateOn(uint8_t i, float velocity, uint8_t note) {
    if (i >= count) return;
    if (s[i].gate) gateOff(i);  // retrigger: the router sees the off, then the on
    s[i].gate = true;
    s[i].velocity = velocity;
    s[i].note = note;
    s[i].pending |= P_ON;
    if (decls[i].kind == KIND_GATE) set(i, 1.0f);
  }
  void gateOff(uint8_t i) {
    if (i >= count || !s[i].gate) return;
    s[i].gate = false;
    s[i].pending |= P_OFF;
    if (decls[i].kind == KIND_GATE || decls[i].kind == KIND_PAD) set(i, 0.0f);
  }
  void step(uint8_t i, int n) {
    if (i >= count || n == 0) return;
    s[i].steps = static_cast<int16_t>(s[i].steps + n);
    s[i].pending |= P_CHANGED;
  }

  // The router's side: what is pending, then cleared.
  Signal& slot(uint8_t i) { return s[i]; }

private:
  const InputDecl* decls;
  uint8_t count;
  Signal s[MAX_SIGNALS];
};

}  // namespace mc::route
