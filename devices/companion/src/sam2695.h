#pragma once
#include <Arduino.h>

// Hardware-agnostic state model and protocol constants for the SAM2695 synth
// (actual UART transmission is performed by MidiRouter across Bus A/B/C).
class Sam2695 {
public:
  struct ChannelState {
    uint8_t program   = 0;
    uint8_t bank      = 0;
    uint8_t volume    = 105;
    bool    muted     = false;
    uint8_t pan       = 64;
    uint8_t reverb    = 40;
    uint8_t chorus    = 0;
    uint8_t cutoff    = 64;
    uint8_t resonance = 64;
    uint8_t attack    = 64;
    uint8_t decay     = 64;
    uint8_t release   = 64;
    uint8_t glideTime = 20;
    bool    glideOn   = false;
    uint8_t vibRate   = 64;
    uint8_t vibDepth  = 64;
    uint8_t vibDelay  = 64;
    uint8_t expr      = 127;
  };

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
  static constexpr uint8_t NRPN_MSB_GS       = 0x01;
  static constexpr uint8_t NRPN_VIB_RATE     = 0x08;
  static constexpr uint8_t NRPN_VIB_DEPTH    = 0x09;
  static constexpr uint8_t NRPN_VIB_DELAY    = 0x0A;
  static constexpr uint8_t NRPN_TVF_CUTOFF   = 0x20;
  static constexpr uint8_t NRPN_TVF_RES      = 0x21;
  static constexpr uint8_t NRPN_ENV_ATTACK   = 0x63;
  static constexpr uint8_t NRPN_ENV_DECAY    = 0x64;
  static constexpr uint8_t NRPN_ENV_RELEASE  = 0x66;

  ChannelState& channel(uint8_t ch) { return chState[constrain(ch, 1, 16)]; }
  const ChannelState& channel(uint8_t ch) const { return chState[constrain(ch, 1, 16)]; }
  GlobalState& globals() { return global; }
  const GlobalState& globals() const { return global; }

private:
  ChannelState chState[17];
  GlobalState global;
};
