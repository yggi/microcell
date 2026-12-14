#pragma once
#include <cstdint>

#include "../midi.h"

namespace mc::gear {

// Novation Circuit Tracks: what a device sends it beyond a voice's notes and sound. Its master
// filter is CC 74 on channel 16, the project channel. Moved here from companion's router.
class CircuitTracks {
public:
  static constexpr uint8_t PROJECT_CH = 16;
  static constexpr uint8_t MASTER_FILTER_CC = 74;

  explicit CircuitTracks(MidiOut& port) : out(port) {}

  void setMasterFilter(uint8_t v) {
    masterFilterValue = v & 0x7F;
    out.cc(PROJECT_CH, MASTER_FILTER_CC, masterFilterValue);
  }
  uint8_t masterFilter() const { return masterFilterValue; }

private:
  MidiOut& out;
  uint8_t masterFilterValue = 64;
};

}  // namespace mc::gear
