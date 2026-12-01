#pragma once
#include <Arduino.h>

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

  void begin(int rxPin, int txPin) {
    uart.setTxBufferSize(512);
    uart.begin(31250, SERIAL_8N1, rxPin, txPin);
    delay(600); // SAM2695 boot reset window
    sendMasterVolume(global.masterVol);
    for (uint8_t ch = 1; ch <= 16; ++ch) {
      setProgram(ch, chState[ch].bank, chState[ch].program);
      cc(ch, 7, chState[ch].volume);
    }
  }

  ChannelState& channel(uint8_t ch) { return chState[constrain(ch, 1, 16)]; }
  const ChannelState& channel(uint8_t ch) const { return chState[constrain(ch, 1, 16)]; }
  GlobalState& globals() { return global; }
  const GlobalState& globals() const { return global; }

  // Real-time MIDI voice methods
  void noteOn(uint8_t ch, uint8_t note, uint8_t vel) {
    send3(0x90 | chNib(ch), note, vel);
  }

  void noteOff(uint8_t ch, uint8_t note, uint8_t vel = 0) {
    send3(0x80 | chNib(ch), note, vel);
  }

  void pitchBend(uint8_t ch, uint8_t lsb, uint8_t msb) {
    send3(0xE0 | chNib(ch), lsb, msb);
  }

  void channelPressure(uint8_t ch, uint8_t pressure) {
    send2(0xD0 | chNib(ch), pressure);
  }

  void cc(uint8_t ch, uint8_t controller, uint8_t val) {
    send3(0xB0 | chNib(ch), controller, val);
  }

  void setProgram(uint8_t ch, uint8_t bank, uint8_t prog) {
    auto& st = channel(ch);
    st.bank = bank & 0x7F;
    st.program = prog & 0x7F;
    cc(ch, 0, st.bank);
    send2(0xC0 | chNib(ch), st.program);
  }

  void setMute(uint8_t ch, bool mute) {
    auto& st = channel(ch);
    st.muted = mute;
    cc(ch, 7, st.muted ? 0 : st.volume);
  }

  void setGlide(uint8_t ch, bool on) {
    auto& st = channel(ch);
    st.glideOn = on;
    if (st.glideOn) {
      cc(ch, 5, st.glideTime);
    }
    cc(ch, 65, st.glideOn ? 127 : 0);
  }

  void panic() {
    for (uint8_t ch = 1; ch <= 16; ++ch) {
      cc(ch, 64, 0);   // Sustain off
      cc(ch, 123, 0);  // All notes off
      cc(ch, 120, 0);  // All sound off
    }
  }

  // Global SAM2695 SysEx helpers
  void sendMasterVolume(uint8_t vol) {
    global.masterVol = vol & 0x7F;
    const uint8_t msg[] = {0xF0, 0x7F, 0x7F, 0x04, 0x01, 0x00, global.masterVol, 0xF7};
    uart.write(msg, sizeof(msg));
  }

  void sendGsParam(uint8_t addrLo, uint8_t val) {
    uint8_t v = val & 0x7F;
    uint8_t sum = (0x40 + 0x01 + addrLo + v) & 0x7F;
    uint8_t chk = (128 - sum) & 0x7F;
    const uint8_t msg[] = {0xF0, 0x41, 0x10, 0x42, 0x12, 0x40, 0x01, addrLo, v, chk, 0xF7};
    uart.write(msg, sizeof(msg));
  }

private:
  HardwareSerial& uart = Serial2;
  ChannelState chState[17];
  GlobalState global;

  static uint8_t chNib(uint8_t ch) { return (ch - 1) & 0x0F; }

  void send2(uint8_t status, uint8_t d1) {
    uint8_t buf[2] = {status, uint8_t(d1 & 0x7F)};
    uart.write(buf, 2);
  }

  void send3(uint8_t status, uint8_t d1, uint8_t d2) {
    uint8_t buf[3] = {status, uint8_t(d1 & 0x7F), uint8_t(d2 & 0x7F)};
    uart.write(buf, 3);
  }
};
