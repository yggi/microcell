#pragma once
#include <Arduino.h>

// Hardware-agnostic Global DSP state and Dream SAM2695 GS NRPN constants.
// Per-track voice state lives in Sequencer::Track (single source of truth).
class Sam2695 {
public:
  struct GlobalState {
    uint8_t masterVol   = 115;
    uint8_t reverbType  = 4;   // Hall 2
    uint8_t reverbLevel = 64;
    uint8_t reverbTime  = 64;
    uint8_t chorusType  = 2;   // Chorus 3
    uint8_t chorusLevel = 64;
    uint8_t chorusDepth = 32;
  };

  // Dream SAM2695 GS NRPN LSB addresses (NRPN MSB = 0x01)
  static constexpr uint8_t NRPN_MSB_GS      = 0x01;
  static constexpr uint8_t NRPN_VIB_RATE    = 0x08;
  static constexpr uint8_t NRPN_VIB_DEPTH   = 0x09;
  static constexpr uint8_t NRPN_VIB_DELAY   = 0x0A;
  static constexpr uint8_t NRPN_TVF_CUTOFF  = 0x20;
  static constexpr uint8_t NRPN_TVF_RES     = 0x21;
  static constexpr uint8_t NRPN_ENV_ATTACK  = 0x63;
  static constexpr uint8_t NRPN_ENV_DECAY   = 0x64;
  static constexpr uint8_t NRPN_ENV_RELEASE = 0x66;

  GlobalState& globals() { return global; }
  const GlobalState& globals() const { return global; }

private:
  GlobalState global;
};
