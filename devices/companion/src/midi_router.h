#pragma once
#include <Arduino.h>
#include <Preferences.h>
#include <cstring>
#include "remote_log.h"
#include "sam2695.h"

enum class BusRoute : uint8_t {
  BusA_Sam   = 0, // Internal SAM2695 (UART2, TX=GPIO2, RX=GPIO1)
  BusB_Mixer = 1, // Zoom LiveTrak L6max (UART1, TX=GPIO5) - isolated
  BusC_Ext   = 2, // External synth/groovebox gear (UART0, TX=GPIO6)
  BusA_And_C = 3, // Layer SAM2695 + External gear
};

inline const char* busRouteShortName(BusRoute r) {
  switch (r) {
    case BusRoute::BusA_Sam:   return "SAM";
    case BusRoute::BusB_Mixer: return "L6M";
    case BusRoute::BusC_Ext:   return "EXT";
    case BusRoute::BusA_And_C: return "A+C";
  }
  return "SAM";
}

inline const char* busRouteLongName(BusRoute r) {
  switch (r) {
    case BusRoute::BusA_Sam:   return "Bus A (SAM)";
    case BusRoute::BusB_Mixer: return "Bus B (L6max)";
    case BusRoute::BusC_Ext:   return "Bus C (Ext)";
    case BusRoute::BusA_And_C: return "Bus A+C";
  }
  return "Bus A (SAM)";
}

class MidiRouter {
public:
  // AtomS3R UART MIDI Bus Pins (GPIO 38 & 39 reserved for future I2C Nunchuck)
  static constexpr int BUS_A_RX_PIN = 1;
  static constexpr int BUS_A_TX_PIN = 2;
  static constexpr int BUS_B_TX_PIN = 5;
  static constexpr int BUS_C_TX_PIN = 6;

  explicit MidiRouter(Sam2695& samRef) : sam(samRef) {
    for (uint8_t ch = 1; ch <= 16; ++ch) {
      routes[ch] = BusRoute::BusA_Sam;
    }
  }

  void begin() {
    loadRoutes();

    // Bus A: SAM2695 on Grove port (UART2)
    uartA.setTxBufferSize(512);
    uartA.begin(31250, SERIAL_8N1, BUS_A_RX_PIN, BUS_A_TX_PIN);

    // Bus B: Zoom LiveTrak L6max TRS MIDI Out (UART1, TX-only)
    uartB.setTxBufferSize(256);
    uartB.begin(31250, SERIAL_8N1, -1, BUS_B_TX_PIN);

    // Bus C: External Gear TRS MIDI Out (UART0, TX-only; no Serial debug prints!)
    uartC.setTxBufferSize(256);
    uartC.begin(31250, SERIAL_8N1, -1, BUS_C_TX_PIN);

    delay(600); // SAM2695 boot reset window

    // Initialize SAM2695 (Bus A only - never leak to L6max or External Gear)
    setMasterVolume(sam.globals().masterVol);
    for (uint8_t p = 0; p < 16; ++p) {
      uint8_t ch = p + 1;
      const auto& st = sam.channel(ch);
      sendBusACc(ch, 0, st.bank);
      sendBusA2(0xC0 | chNib(ch), st.program);
      sendBusACc(ch, 7, st.volume);
      // Map GS CC1 (CC 16) -> TVF Cutoff UP and CC2 (CC 17) -> TVF Cutoff DOWN
      // for real-time bipolar filter sweeps on already-held notes
      sendBusAGsSysex(0x40, uint8_t(0x10 | p), 0x1F, 16);
      sendBusAGsSysex(0x40, uint8_t(0x10 | p), 0x20, 17);
      sendBusAGsSysex(0x40, uint8_t(0x20 | p), 0x41, 0x7F);
      sendBusAGsSysex(0x40, uint8_t(0x20 | p), 0x51, 0x00);
      sendBusACc(ch, 16, 0);
      sendBusACc(ch, 17, 0);
    }
    logPrintf("MidiRouter ready: A=G2 B=G5 C=G6 (live TVF CC1/CC2)");
  }

  Sam2695& synth() { return sam; }
  const Sam2695& synth() const { return sam; }

  BusRoute route(uint8_t ch) const { return routes[constrain(ch, 1, 16)]; }

  void setRoute(uint8_t ch, BusRoute r, bool persist = false) {
    ch = constrain(ch, 1, 16);
    uint8_t raw = static_cast<uint8_t>(r);
    if (raw > static_cast<uint8_t>(BusRoute::BusA_And_C)) r = BusRoute::BusA_Sam;
    if (routes[ch] == r && !persist) return;
    routes[ch] = r;
    logPrintf("Route CH%02d -> %s", ch, busRouteShortName(r));
    if (persist) saveRoutes();
  }

  BusRoute cycleRoute(uint8_t ch) {
    ch = constrain(ch, 1, 16);
    uint8_t next = (static_cast<uint8_t>(routes[ch]) + 1) % 4;
    BusRoute r = static_cast<BusRoute>(next);
    setRoute(ch, r, true);
    return r;
  }

  void saveRoutes() {
    Preferences prefs;
    if (!prefs.begin("keycomp", false)) return;
    uint8_t buf[16];
    for (uint8_t i = 0; i < 16; ++i) {
      buf[i] = static_cast<uint8_t>(routes[i + 1]);
    }
    prefs.putBytes("routes", buf, sizeof(buf));
    prefs.end();
  }

  void loadRoutes() {
    Preferences prefs;
    if (!prefs.begin("keycomp", true)) return;
    uint8_t buf[16];
    if (prefs.getBytes("routes", buf, sizeof(buf)) == sizeof(buf)) {
      for (uint8_t i = 0; i < 16; ++i) {
        routes[i + 1] = (buf[i] <= 3) ? static_cast<BusRoute>(buf[i]) : BusRoute::BusA_Sam;
      }
    }
    prefs.end();
  }

  // Activity indicators for AtomDisplay
  void markUsbActivity(uint32_t nowMs) {
    lastUsbMs = nowMs;
    seenUsb = true;
  }

  bool usbActive(uint32_t nowMs, uint32_t winMs = 120) const {
    return seenUsb && (nowMs - lastUsbMs < winMs);
  }
  bool busAActive(uint32_t nowMs, uint32_t winMs = 120) const {
    return seenBusA && (nowMs - lastBusAMs < winMs);
  }
  bool busBActive(uint32_t nowMs, uint32_t winMs = 120) const {
    return seenBusB && (nowMs - lastBusBMs < winMs);
  }
  bool busCActive(uint32_t nowMs, uint32_t winMs = 120) const {
    return seenBusC && (nowMs - lastBusCMs < winMs);
  }

  // --- Routed real-time MIDI voice & CC methods ---
  void noteOn(uint8_t ch, uint8_t note, uint8_t vel) {
    sendRouted3(ch, 0x90 | chNib(ch), note, vel);
  }

  void noteOff(uint8_t ch, uint8_t note, uint8_t vel = 0) {
    sendRouted3(ch, 0x80 | chNib(ch), note, vel);
  }

  void pitchBend(uint8_t ch, uint8_t lsb, uint8_t msb) {
    sendRouted3(ch, 0xE0 | chNib(ch), lsb, msb);
  }

  void channelPressure(uint8_t ch, uint8_t pressure) {
    sendRouted2(ch, 0xD0 | chNib(ch), pressure);
  }

  void cc(uint8_t ch, uint8_t controller, uint8_t val) {
    sendRouted3(ch, 0xB0 | chNib(ch), controller, val);
  }

  void setProgram(uint8_t ch, uint8_t bank, uint8_t prog) {
    auto& st = sam.channel(ch);
    st.bank = bank & 0x7F;
    st.program = prog & 0x7F;
    cc(ch, 0, st.bank);
    sendRouted2(ch, 0xC0 | chNib(ch), st.program);
  }

  void setMute(uint8_t ch, bool mute) {
    auto& st = sam.channel(ch);
    st.muted = mute;
    cc(ch, 7, st.muted ? 0 : st.volume);
  }

  void setGlide(uint8_t ch, bool on) {
    auto& st = sam.channel(ch);
    st.glideOn = on;
    if (st.glideOn) {
      cc(ch, 5, st.glideTime);
    }
    cc(ch, 65, st.glideOn ? 127 : 0);
  }

  // --- SAM2695 Live TVF (Bus A CC1/CC2) & GS NRPN + Standard CC (Bus B/C) tone controls ---
  void setFilterCutoff(uint8_t ch, uint8_t val) {
    auto& st = sam.channel(ch);
    st.cutoff = val & 0x7F;
    if (sendsToA(ch)) {
      // Live bipolar TVF Cutoff sweep on SAM2695 via GS CC1 (CC 16 = open) & CC2 (CC 17 = close)
      if (st.cutoff >= 64) {
        uint8_t up = static_cast<uint8_t>(min<int>(127, (st.cutoff - 64) * 2));
        sendBusACc(ch, 17, 0);
        sendBusACc(ch, 16, up);
      } else {
        uint8_t dn = static_cast<uint8_t>(min<int>(127, (64 - st.cutoff) * 2));
        sendBusACc(ch, 16, 0);
        sendBusACc(ch, 17, dn);
      }
    }
    uint8_t buf[3] = {uint8_t(0xB0 | chNib(ch)), 74, st.cutoff};
    if (sendsToB(ch)) writeBusB(buf, 3);
    if (sendsToC(ch)) writeBusC(buf, 3);
  }

  void setFilterResonance(uint8_t ch, uint8_t val) {
    auto& st = sam.channel(ch);
    st.resonance = val & 0x7F;
    sendToneParam(ch, Sam2695::NRPN_TVF_RES, 71, st.resonance);
  }

  void setAttack(uint8_t ch, uint8_t val) {
    auto& st = sam.channel(ch);
    st.attack = val & 0x7F;
    sendToneParam(ch, Sam2695::NRPN_ENV_ATTACK, 73, st.attack);
  }

  void setDecay(uint8_t ch, uint8_t val) {
    auto& st = sam.channel(ch);
    st.decay = val & 0x7F;
    sendToneParam(ch, Sam2695::NRPN_ENV_DECAY, 75, st.decay);
  }

  void setRelease(uint8_t ch, uint8_t val) {
    auto& st = sam.channel(ch);
    st.release = val & 0x7F;
    sendToneParam(ch, Sam2695::NRPN_ENV_RELEASE, 72, st.release);
  }

  void setVibRate(uint8_t ch, uint8_t val) {
    auto& st = sam.channel(ch);
    st.vibRate = val & 0x7F;
    sendToneParam(ch, Sam2695::NRPN_VIB_RATE, 76, st.vibRate);
  }

  void setVibDepth(uint8_t ch, uint8_t val) {
    auto& st = sam.channel(ch);
    st.vibDepth = val & 0x7F;
    sendToneParam(ch, Sam2695::NRPN_VIB_DEPTH, 77, st.vibDepth);
  }

  void setVibDelay(uint8_t ch, uint8_t val) {
    auto& st = sam.channel(ch);
    st.vibDelay = val & 0x7F;
    sendToneParam(ch, Sam2695::NRPN_VIB_DELAY, 78, st.vibDelay);
  }

  void panic() {
    // Silence Bus A (SAM2695) and Bus C (External gear); leave Bus B (L6max mixer) untouched
    for (uint8_t ch = 1; ch <= 16; ++ch) {
      uint8_t st = 0xB0 | chNib(ch);
      const uint8_t msg[9] = {st, 64, 0, st, 123, 0, st, 120, 0};
      writeBusA(msg, sizeof(msg));
      writeBusC(msg, sizeof(msg));
    }
  }

  // --- SAM2695 Global Master FX (strictly Bus A) ---
  void setMasterVolume(uint8_t vol) {
    auto& gl = sam.globals();
    gl.masterVol = vol & 0x7F;
    const uint8_t msg[] = {0xF0, 0x7F, 0x7F, 0x04, 0x01, 0x00, gl.masterVol, 0xF7};
    writeBusA(msg, sizeof(msg));
  }

  void setReverbType(uint8_t type) {
    auto& gl = sam.globals();
    gl.reverbType = type & 0x07;
    sendBusACc(1, 0x50, gl.reverbType);
    sendBusAGsParam(0x30, gl.reverbType);
  }

  void setReverbLevel(uint8_t val) {
    auto& gl = sam.globals();
    gl.reverbLevel = val & 0x7F;
    sendBusAGsParam(0x33, gl.reverbLevel);
  }

  void setReverbTime(uint8_t val) {
    auto& gl = sam.globals();
    gl.reverbTime = val & 0x7F;
    sendBusAGsParam(0x34, gl.reverbTime);
  }

  void setChorusType(uint8_t type) {
    auto& gl = sam.globals();
    gl.chorusType = type & 0x07;
    sendBusACc(1, 0x51, gl.chorusType);
    sendBusAGsParam(0x38, gl.chorusType);
  }

  void setChorusLevel(uint8_t val) {
    auto& gl = sam.globals();
    gl.chorusLevel = val & 0x7F;
    sendBusAGsParam(0x3A, gl.chorusLevel);
  }

  void setChorusDepth(uint8_t val) {
    auto& gl = sam.globals();
    gl.chorusDepth = val & 0x7F;
    sendBusAGsParam(0x3C, gl.chorusDepth);
  }

private:
  Sam2695& sam;
  HardwareSerial& uartA = Serial2;
  HardwareSerial& uartB = Serial1;
  HardwareSerial& uartC = Serial;

  BusRoute routes[17];

  uint32_t lastUsbMs  = 0;
  uint32_t lastBusAMs = 0;
  uint32_t lastBusBMs = 0;
  uint32_t lastBusCMs = 0;
  bool seenUsb  = false;
  bool seenBusA = false;
  bool seenBusB = false;
  bool seenBusC = false;

  static uint8_t chNib(uint8_t ch) { return (ch - 1) & 0x0F; }

  bool sendsToA(uint8_t ch) const {
    BusRoute r = route(ch);
    return r == BusRoute::BusA_Sam || r == BusRoute::BusA_And_C;
  }
  bool sendsToB(uint8_t ch) const {
    return route(ch) == BusRoute::BusB_Mixer;
  }
  bool sendsToC(uint8_t ch) const {
    BusRoute r = route(ch);
    return r == BusRoute::BusC_Ext || r == BusRoute::BusA_And_C;
  }

  void writeBusA(const uint8_t* data, size_t len) {
    uartA.write(data, len);
    lastBusAMs = millis();
    seenBusA = true;
  }

  void writeBusB(const uint8_t* data, size_t len) {
    uartB.write(data, len);
    lastBusBMs = millis();
    seenBusB = true;
  }

  void writeBusC(const uint8_t* data, size_t len) {
    uartC.write(data, len);
    lastBusCMs = millis();
    seenBusC = true;
  }

  void sendRouted2(uint8_t ch, uint8_t status, uint8_t d1) {
    uint8_t buf[2] = {status, uint8_t(d1 & 0x7F)};
    if (sendsToA(ch)) writeBusA(buf, 2);
    if (sendsToB(ch)) writeBusB(buf, 2);
    if (sendsToC(ch)) writeBusC(buf, 2);
  }

  void sendRouted3(uint8_t ch, uint8_t status, uint8_t d1, uint8_t d2) {
    uint8_t buf[3] = {status, uint8_t(d1 & 0x7F), uint8_t(d2 & 0x7F)};
    if (sendsToA(ch)) writeBusA(buf, 3);
    if (sendsToB(ch)) writeBusB(buf, 3);
    if (sendsToC(ch)) writeBusC(buf, 3);
  }

  void sendBusA2(uint8_t status, uint8_t d1) {
    uint8_t buf[2] = {status, uint8_t(d1 & 0x7F)};
    writeBusA(buf, 2);
  }

  void sendBusACc(uint8_t ch, uint8_t controller, uint8_t val) {
    uint8_t buf[3] = {uint8_t(0xB0 | chNib(ch)), uint8_t(controller & 0x7F), uint8_t(val & 0x7F)};
    writeBusA(buf, 3);
  }

  void sendBusANrpn(uint8_t ch, uint8_t msb, uint8_t lsb, uint8_t val) {
    uint8_t st = 0xB0 | chNib(ch);
    const uint8_t msg[9] = {
      st, 0x63, uint8_t(msb & 0x7F),
      st, 0x62, uint8_t(lsb & 0x7F),
      st, 0x06, uint8_t(val & 0x7F)
    };
    writeBusA(msg, sizeof(msg));
  }

  void sendToneParam(uint8_t ch, uint8_t samNrpnLsb, uint8_t stdCc, uint8_t val) {
    if (sendsToA(ch)) {
      // SAM2695 ignores GM2 CC 71..78; GS NRPN 01:<lsb> controls TVF, Env & Vibrato
      sendBusANrpn(ch, Sam2695::NRPN_MSB_GS, samNrpnLsb, val);
    }
    uint8_t buf[3] = {uint8_t(0xB0 | chNib(ch)), uint8_t(stdCc & 0x7F), uint8_t(val & 0x7F)};
    if (sendsToB(ch)) writeBusB(buf, 3);
    if (sendsToC(ch)) writeBusC(buf, 3);
  }

  void sendBusAGsSysex(uint8_t a1, uint8_t a2, uint8_t a3, uint8_t val) {
    uint8_t v = val & 0x7F;
    uint8_t sum = (a1 + a2 + a3 + v) & 0x7F;
    uint8_t chk = (128 - sum) & 0x7F;
    const uint8_t msg[] = {0xF0, 0x41, 0x00, 0x42, 0x12, a1, a2, a3, v, chk, 0xF7};
    writeBusA(msg, sizeof(msg));
  }

  void sendBusAGsParam(uint8_t addrLo, uint8_t val) {
    sendBusAGsSysex(0x40, 0x01, addrLo, val);
  }
};
