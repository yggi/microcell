#pragma once
// A device's kept settings as one blob for NVS: every control's value in table order, under a hash of the table's ids, so
// that a firmware with other controls starts from its defaults rather than read them askew. Pure: the device reads and
// writes the blob. Lifted from ChipCell's and SoundPal's main.cpp, which had it twice; the blob is the one they wrote.
#include <cstdint>

#include "control_protocol.h"
#include "controls.h"

namespace mc {

// FNV-1a over the controls' ids in order.
inline uint32_t controlIdsHash(const ControlTable& table) {
  uint32_t h = 2166136261u;
  for (uint16_t i = 0; i < table.size(); ++i) {
    for (const char* p = table.at(i).id; *p; ++p) { h ^= static_cast<uint8_t>(*p); h *= 16777619u; }
    h ^= 0xFF; h *= 16777619u;
  }
  return h;
}

template <uint16_t N>
struct KeptValues {
  uint32_t key;
  float v[N];

  void take(const ControlTable& table, ControlHost& host) {
    key = controlIdsHash(table);
    for (uint16_t i = 0; i < N; ++i) v[i] = host.get(i);
  }

  // Sets what is kept (CTL_PERSIST, CTL_PRESET) and says true; false, and nothing set, where it is another table's.
  bool give(const ControlTable& table, ControlHost& host) const {
    if (key != controlIdsHash(table)) return false;
    for (uint16_t i = 0; i < N; ++i)
      if (table.at(i).flags & (CTL_PERSIST | CTL_PRESET)) host.set(i, v[i]);
    return true;
  }
};

inline void setDefaults(const ControlTable& table, ControlHost& host) {
  for (uint16_t i = 0; i < table.size(); ++i) host.set(i, table.at(i).def);
}

// A performance CC: sets the first control of this scope, or the device's, that has it as its default CC.
inline bool performanceCc(const ControlTable& table, ControlHost& host, uint8_t scope, uint8_t cc, uint8_t value) {
  for (uint16_t i = 0; i < table.size(); ++i) {
    const Control& c = table.at(i);
    if (c.cc != cc || (c.scope != scope && c.scope != 0)) continue;
    host.set(i, c.lo + (c.hi - c.lo) * (value / 127.0f));
    return true;
  }
  return false;
}

}  // namespace mc
