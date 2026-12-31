#pragma once
#include <cstdint>

#include "../midi.h"

namespace mc::voice {

// ============================================================================
// Gear: how the instrument on a port is spelled. A voice's sound is set by meaning (cutoff, attack,
// a program) and the gear on its port says which bytes that is; a raw message passes its rules
// first. The default is General MIDI's: tone by the GM2 sound controllers, a program as Bank Select
// MSB + Program Change, every message passed. Gear that differs (a SAM2695's GS NRPNs and drum part)
// overrides what differs. Pure.
// ============================================================================

enum class Tone : uint8_t {
  Cutoff, Resonance, Attack, Decay, Release, VibRate, VibDepth, VibDelay, COUNT
};

// GM2 sound controllers (CC 71..78) and brightness (CC 74), in Tone's order.
constexpr uint8_t GM_TONE_CC[static_cast<uint8_t>(Tone::COUNT)] = {74, 71, 73, 75, 72, 76, 77, 78};

class Gear {
public:
  virtual ~Gear() = default;

  virtual void tone(MidiOut& out, uint8_t ch, Tone t, uint8_t v) {
    out.cc(ch, GM_TONE_CC[static_cast<uint8_t>(t)], v & 0x7F);
  }

  virtual void program(MidiOut& out, uint8_t ch, uint8_t bank, uint8_t prog) {
    out.bankProgram(ch, bank & 0x7F, prog & 0x7F);
  }

  // A raw message (a note, a CC, pressure, bend) may go out: false drops it on this port.
  virtual bool pass(const MidiMsg& m) const {
    (void)m;
    return true;
  }
};

// Gear whose sound no GM sound controller moves: a device's own cells instruments, whose knobs are CC 70 to 77 (which
// the GM controllers 71 to 78 would turn by accident).
class TonelessGear : public Gear {
public:
  void tone(MidiOut&, uint8_t, Tone, uint8_t) override {}
};
inline Gear& tonelessGear() {
  static TonelessGear g;
  return g;
}

// The default for a port that names no gear of its own.
inline Gear& gmGear() {
  static Gear g;
  return g;
}

}  // namespace mc::voice
