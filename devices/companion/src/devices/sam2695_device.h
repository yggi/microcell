#pragma once
#include <Arduino.h>
#include <microcell/log.h>
#include <microcell/midi.h>

// Reusable microcell device card for the M5Stack Unit MIDI (Dream SAM2695 GM/GS ROMpler).
// Wraps any mc::MidiOut port and handles GS NRPNs, live bipolar CC1/CC2 TVF sweeps, and Master FX.
class Sam2695Device {
public:
  struct GlobalState {
    uint8_t masterVol   = 115;
    uint8_t reverbType  = 4;   // Hall 2
    uint8_t reverbLevel = 64;
    uint8_t reverbTime  = 64;
    uint8_t chorusType  = 2;   // Chorus 3
    uint8_t chorusLevel = 48;
    uint8_t chorusDepth = 64;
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

  explicit Sam2695Device(mc::MidiOut& midiOut) : out(midiOut) {}

  void begin() {
    delay(600); // SAM2695 boot reset window
    setMasterVolume(global.masterVol);
    for (uint8_t p = 0; p < 16; ++p) {
      uint8_t ch = p + 1;
      out.bankProgram(ch, 0, 0);
      out.cc(ch, 7, 105);
      // Map GS CC1 (CC 16) -> TVF Cutoff UP and CC2 (CC 17) -> TVF Cutoff DOWN
      // so filter sweeps work live on already-held notes
      sendGsSysex(0x40, static_cast<uint8_t>(0x10 | p), 0x1F, 16);
      sendGsSysex(0x40, static_cast<uint8_t>(0x10 | p), 0x20, 17);
      sendGsSysex(0x40, static_cast<uint8_t>(0x20 | p), 0x41, 0x7F);
      sendGsSysex(0x40, static_cast<uint8_t>(0x20 | p), 0x51, 0x00);
      out.cc(ch, 16, 0);
      out.cc(ch, 17, 0);
    }
    mc::logPrintf("Sam2695Device ready (live bipolar TVF sweeps)");
  }

  GlobalState& globals() { return global; }
  const GlobalState& globals() const { return global; }
  mc::MidiOut& port() { return out; }

  // Live bipolar TVF Cutoff sweep on held notes (0..63 = close via CC17, 64..127 = open via CC16)
  void setFilterCutoff(uint8_t ch, uint8_t val) {
    uint8_t v = val & 0x7F;
    if (v >= 64) {
      uint8_t up = static_cast<uint8_t>(min<int>(127, (v - 64) * 2));
      out.cc(ch, 17, 0);
      out.cc(ch, 16, up);
    } else {
      uint8_t dn = static_cast<uint8_t>(min<int>(127, (64 - v) * 2));
      out.cc(ch, 16, 0);
      out.cc(ch, 17, dn);
    }
  }

  void setNrpnParam(uint8_t ch, uint8_t nrpnLsb, uint8_t val) {
    out.nrpn(ch, NRPN_MSB_GS, nrpnLsb, val & 0x7F);
  }

  void setFilterResonance(uint8_t ch, uint8_t val) { setNrpnParam(ch, NRPN_TVF_RES, val); }
  void setAttack(uint8_t ch, uint8_t val)          { setNrpnParam(ch, NRPN_ENV_ATTACK, val); }
  void setDecay(uint8_t ch, uint8_t val)           { setNrpnParam(ch, NRPN_ENV_DECAY, val); }
  void setRelease(uint8_t ch, uint8_t val)         { setNrpnParam(ch, NRPN_ENV_RELEASE, val); }
  void setVibRate(uint8_t ch, uint8_t val)         { setNrpnParam(ch, NRPN_VIB_RATE, val); }
  void setVibDepth(uint8_t ch, uint8_t val)        { setNrpnParam(ch, NRPN_VIB_DEPTH, val); }
  void setVibDelay(uint8_t ch, uint8_t val)        { setNrpnParam(ch, NRPN_VIB_DELAY, val); }

  // --- Global Master DSP FX ---
  void setMasterVolume(uint8_t vol) {
    global.masterVol = vol & 0x7F;
    const uint8_t msg[] = {0xF0, 0x7F, 0x7F, 0x04, 0x01, 0x00, global.masterVol, 0xF7};
    out.sysex(msg, sizeof(msg));
  }

  void setReverbType(uint8_t type) {
    global.reverbType = type & 0x07;
    out.cc(1, 0x50, global.reverbType);
    sendGsParam(0x30, global.reverbType);
  }

  void setReverbLevel(uint8_t val) {
    global.reverbLevel = val & 0x7F;
    sendGsParam(0x33, global.reverbLevel);
  }

  void setReverbTime(uint8_t val) {
    global.reverbTime = val & 0x7F;
    sendGsParam(0x34, global.reverbTime);
  }

  void setChorusType(uint8_t type) {
    global.chorusType = type & 0x07;
    out.cc(1, 0x51, global.chorusType);
    sendGsParam(0x38, global.chorusType);
  }

  void setChorusLevel(uint8_t val) {
    global.chorusLevel = val & 0x7F;
    sendGsParam(0x3A, global.chorusLevel);
  }

  void setChorusDepth(uint8_t val) {
    global.chorusDepth = val & 0x7F;
    sendGsParam(0x3C, global.chorusDepth);
  }

private:
  mc::MidiOut& out;
  GlobalState global;

  void sendGsSysex(uint8_t a1, uint8_t a2, uint8_t a3, uint8_t val) {
    uint8_t v = val & 0x7F;
    uint8_t sum = (a1 + a2 + a3 + v) & 0x7F;
    uint8_t chk = (128 - sum) & 0x7F;
    const uint8_t msg[] = {0xF0, 0x41, 0x00, 0x42, 0x12, a1, a2, a3, v, chk, 0xF7};
    out.sysex(msg, sizeof(msg));
  }

  void sendGsParam(uint8_t addrLo, uint8_t val) {
    sendGsSysex(0x40, 0x01, addrLo, val);
  }
};
