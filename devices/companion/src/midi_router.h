#pragma once
#include <Arduino.h>
#include <Preferences.h>
#include <cstring>
#include <freertos/FreeRTOS.h>
#include <freertos/semphr.h>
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

struct L6MaxStrip {
  uint8_t level  = 100;
  bool    muted  = false;
  bool    solo   = false;
  uint8_t pan    = 64;
  uint8_t eqHigh = 64;
  uint8_t eqMid  = 64;
  uint8_t eqLow  = 64;
  uint8_t aux1   = 0;  // MS-70CDR
  uint8_t aux2   = 0;  // NTS-1
  uint8_t trim   = 64; // Input Trim / Comp
};

struct L6MaxCcMap {
  uint8_t midiCh    = 16; // Bus B MIDI channel for L6max MIDI Learn template
  uint8_t levelBase = 10; // Ch 1..8 -> CC 10..17
  uint8_t muteBase  = 20; // Ch 1..8 -> CC 20..27
  uint8_t panBase   = 30; // Ch 1..8 -> CC 30..37
  uint8_t hiEqBase  = 40; // Ch 1..8 -> CC 40..47
  uint8_t midEqBase = 50; // Ch 1..8 -> CC 50..57
  uint8_t loEqBase  = 60; // Ch 1..8 -> CC 60..67
  uint8_t aux1Base  = 70; // Ch 1..8 -> CC 70..77
  uint8_t aux2Base  = 80; // Ch 1..8 -> CC 80..87
  uint8_t trimBase  = 90; // Ch 1..8 -> CC 90..97 (or CC 90 comp)
};

class MidiRouter {
public:
  // AtomS3R UART MIDI Bus Pins (GPIO 38 & 39 reserved for future I2C Nunchuck)
  static constexpr int BUS_A_RX_PIN = 1;
  static constexpr int BUS_A_TX_PIN = 2;
  static constexpr int BUS_B_TX_PIN = 5;
  static constexpr int BUS_C_TX_PIN = 6;

  explicit MidiRouter(Sam2695& samRef) : sam(samRef) {}

  void begin() {
    txMutex = xSemaphoreCreateRecursiveMutex();
    loadL6Map();

    // Bus A: SAM2695 on Grove port (UART2)
    uartA.setTxBufferSize(512);
    uartA.begin(31250, SERIAL_8N1, BUS_A_RX_PIN, BUS_A_TX_PIN);

    // Bus B: Zoom LiveTrak L6max TRS MIDI Out (UART1, TX-only)
    uartB.setTxBufferSize(256);
    uartB.begin(31250, SERIAL_8N1, -1, BUS_B_TX_PIN);

    // Bus C: External Gear TRS MIDI Out (UART0, TX-only; no Serial debug prints!)
    uartC.setTxBufferSize(512);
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
    logPrintf("MidiRouter ready: A=G2 B=G5 C=G6 (live TVF + L6M)");
  }

  Sam2695& synth() { return sam; }
  const Sam2695& synth() const { return sam; }

  L6MaxStrip& l6Strip(uint8_t idx) { return l6Strips[idx & 0x07]; }
  const L6MaxStrip& l6Strip(uint8_t idx) const { return l6Strips[idx & 0x07]; }
  L6MaxCcMap& l6Map() { return l6Cc; }
  const L6MaxCcMap& l6Map() const { return l6Cc; }

  void loadL6Map() {
    Preferences p;
    if (!p.begin("keycomp", true)) return;
    if (p.getBytes("l6map", &l6Cc, sizeof(l6Cc)) == sizeof(l6Cc)) {
      l6Cc.midiCh = constrain(l6Cc.midiCh, 1, 16);
    }
    p.end();
  }

  void saveL6Map() const {
    Preferences p;
    if (!p.begin("keycomp", false)) return;
    p.putBytes("l6map", &l6Cc, sizeof(l6Cc));
    p.end();
    logPrintf("Saved L6max CC map (Ch %d)", l6Cc.midiCh);
  }

  bool anyL6Solo() const {
    for (uint8_t i = 0; i < 8; ++i) {
      if (l6Strips[i].solo) return true;
    }
    return false;
  }

  bool l6EffectiveMuted(uint8_t idx) const {
    const auto& s = l6Strips[idx & 0x07];
    if (anyL6Solo()) return !s.solo;
    return s.muted;
  }

  void syncL6Mutes() {
    for (uint8_t i = 0; i < 8; ++i) {
      bool m = l6EffectiveMuted(i);
      sendBusBCc(l6Cc.midiCh, uint8_t((l6Cc.muteBase + i) & 0x7F), m ? 127 : 0);
      sendBusBCc(l6Cc.midiCh, uint8_t((l6Cc.levelBase + i) & 0x7F), m ? 0 : l6Strips[i].level);
    }
  }

  void setL6Level(uint8_t idx, uint8_t val) {
    idx &= 0x07;
    l6Strips[idx].level = val & 0x7F;
    if (!l6EffectiveMuted(idx)) {
      sendBusBCc(l6Cc.midiCh, uint8_t((l6Cc.levelBase + idx) & 0x7F), l6Strips[idx].level);
    }
  }

  void toggleL6Mute(uint8_t idx) {
    idx &= 0x07;
    l6Strips[idx].muted = !l6Strips[idx].muted;
    syncL6Mutes();
  }

  void toggleL6Solo(uint8_t idx) {
    idx &= 0x07;
    l6Strips[idx].solo = !l6Strips[idx].solo;
    syncL6Mutes();
  }

  void setL6Pan(uint8_t idx, uint8_t val) {
    idx &= 0x07;
    l6Strips[idx].pan = val & 0x7F;
    sendBusBCc(l6Cc.midiCh, uint8_t((l6Cc.panBase + idx) & 0x7F), l6Strips[idx].pan);
  }

  void setL6EqHigh(uint8_t idx, uint8_t val) {
    idx &= 0x07;
    l6Strips[idx].eqHigh = val & 0x7F;
    sendBusBCc(l6Cc.midiCh, uint8_t((l6Cc.hiEqBase + idx) & 0x7F), l6Strips[idx].eqHigh);
  }

  void setL6EqMid(uint8_t idx, uint8_t val) {
    idx &= 0x07;
    l6Strips[idx].eqMid = val & 0x7F;
    sendBusBCc(l6Cc.midiCh, uint8_t((l6Cc.midEqBase + idx) & 0x7F), l6Strips[idx].eqMid);
  }

  void setL6EqLow(uint8_t idx, uint8_t val) {
    idx &= 0x07;
    l6Strips[idx].eqLow = val & 0x7F;
    sendBusBCc(l6Cc.midiCh, uint8_t((l6Cc.loEqBase + idx) & 0x7F), l6Strips[idx].eqLow);
  }

  void setL6Aux1(uint8_t idx, uint8_t val) {
    idx &= 0x07;
    l6Strips[idx].aux1 = val & 0x7F;
    sendBusBCc(l6Cc.midiCh, uint8_t((l6Cc.aux1Base + idx) & 0x7F), l6Strips[idx].aux1);
  }

  void setL6Aux2(uint8_t idx, uint8_t val) {
    idx &= 0x07;
    l6Strips[idx].aux2 = val & 0x7F;
    sendBusBCc(l6Cc.midiCh, uint8_t((l6Cc.aux2Base + idx) & 0x7F), l6Strips[idx].aux2);
  }

  void setL6Trim(uint8_t idx, uint8_t val) {
    idx &= 0x07;
    l6Strips[idx].trim = val & 0x7F;
    sendBusBCc(l6Cc.midiCh, uint8_t((l6Cc.trimBase + idx) & 0x7F), l6Strips[idx].trim);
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

  // --- MIDI Realtime Clock (Bus B L6max + Bus C External Gear) ---
  void sendClockTick() {
    const uint8_t b = 0xF8;
    writeBusB(&b, 1, false);
    writeBusC(&b, 1, false);
  }

  void sendClockStart() {
    const uint8_t b = 0xFA;
    writeBusB(&b, 1, true);
    writeBusC(&b, 1, true);
  }

  void sendClockStop() {
    const uint8_t b = 0xFC;
    writeBusB(&b, 1, true);
    writeBusC(&b, 1, true);
  }

  // --- Explicit Bus-Routed MIDI Voice & CC Methods ---
  void noteOn(BusRoute bus, uint8_t ch, uint8_t note, uint8_t vel) {
    sendRouted3(bus, 0x90 | chNib(ch), note, vel);
  }

  void noteOff(BusRoute bus, uint8_t ch, uint8_t note, uint8_t vel = 0) {
    sendRouted3(bus, 0x80 | chNib(ch), note, vel);
  }

  void pitchBend(BusRoute bus, uint8_t ch, uint8_t lsb, uint8_t msb) {
    sendRouted3(bus, 0xE0 | chNib(ch), lsb, msb);
  }

  void channelPressure(BusRoute bus, uint8_t ch, uint8_t pressure) {
    sendRouted2(bus, 0xD0 | chNib(ch), pressure);
  }

  void cc(BusRoute bus, uint8_t ch, uint8_t controller, uint8_t val) {
    sendRouted3(bus, 0xB0 | chNib(ch), controller, val);
  }

  void setProgram(BusRoute bus, uint8_t ch, uint8_t bank, uint8_t prog) {
    if (sendsToA(bus)) {
      auto& st = sam.channel(ch);
      st.bank = bank & 0x7F;
      st.program = prog & 0x7F;
    }
    cc(bus, ch, 0, bank & 0x7F);
    sendRouted2(bus, 0xC0 | chNib(ch), prog & 0x7F);
  }

  void setGlide(BusRoute bus, uint8_t ch, bool on, uint8_t glideTime) {
    if (sendsToA(bus)) {
      auto& st = sam.channel(ch);
      st.glideOn = on;
      st.glideTime = glideTime & 0x7F;
    }
    if (on) cc(bus, ch, 5, glideTime & 0x7F);
    cc(bus, ch, 65, on ? 127 : 0);
  }

  void setFilterCutoff(BusRoute bus, uint8_t ch, uint8_t val) {
    uint8_t v = val & 0x7F;
    if (sendsToA(bus)) {
      sam.channel(ch).cutoff = v;
      // Live bipolar TVF Cutoff sweep on SAM2695 via GS CC1 (CC 16 = open) & CC2 (CC 17 = close)
      if (v >= 64) {
        uint8_t up = static_cast<uint8_t>(min<int>(127, (v - 64) * 2));
        sendBusACc(ch, 17, 0);
        sendBusACc(ch, 16, up);
      } else {
        uint8_t dn = static_cast<uint8_t>(min<int>(127, (64 - v) * 2));
        sendBusACc(ch, 16, 0);
        sendBusACc(ch, 17, dn);
      }
    }
    uint8_t buf[3] = {uint8_t(0xB0 | chNib(ch)), 74, v};
    if (sendsToB(bus)) writeBusB(buf, 3);
    if (sendsToC(bus)) writeBusC(buf, 3);
  }

  void setFilterResonance(BusRoute bus, uint8_t ch, uint8_t val) {
    uint8_t v = val & 0x7F;
    if (sendsToA(bus)) sam.channel(ch).resonance = v;
    sendToneParam(bus, ch, Sam2695::NRPN_TVF_RES, 71, v);
  }

  void setAttack(BusRoute bus, uint8_t ch, uint8_t val) {
    uint8_t v = val & 0x7F;
    if (sendsToA(bus)) sam.channel(ch).attack = v;
    sendToneParam(bus, ch, Sam2695::NRPN_ENV_ATTACK, 73, v);
  }

  void setDecay(BusRoute bus, uint8_t ch, uint8_t val) {
    uint8_t v = val & 0x7F;
    if (sendsToA(bus)) sam.channel(ch).decay = v;
    sendToneParam(bus, ch, Sam2695::NRPN_ENV_DECAY, 75, v);
  }

  void setRelease(BusRoute bus, uint8_t ch, uint8_t val) {
    uint8_t v = val & 0x7F;
    if (sendsToA(bus)) sam.channel(ch).release = v;
    sendToneParam(bus, ch, Sam2695::NRPN_ENV_RELEASE, 72, v);
  }

  void setVibRate(BusRoute bus, uint8_t ch, uint8_t val) {
    uint8_t v = val & 0x7F;
    if (sendsToA(bus)) sam.channel(ch).vibRate = v;
    sendToneParam(bus, ch, Sam2695::NRPN_VIB_RATE, 76, v);
  }

  void setVibDepth(BusRoute bus, uint8_t ch, uint8_t val) {
    uint8_t v = val & 0x7F;
    if (sendsToA(bus)) sam.channel(ch).vibDepth = v;
    sendToneParam(bus, ch, Sam2695::NRPN_VIB_DEPTH, 77, v);
  }

  void setVibDelay(BusRoute bus, uint8_t ch, uint8_t val) {
    uint8_t v = val & 0x7F;
    if (sendsToA(bus)) sam.channel(ch).vibDelay = v;
    sendToneParam(bus, ch, Sam2695::NRPN_VIB_DELAY, 78, v);
  }

  void sendCircuitMasterFilter(uint8_t val) {
    circuitMasterFilter = val & 0x7F;
    uint8_t buf[3] = {0xBF, 74, circuitMasterFilter}; // Ch 16 CC 74 on Bus C
    writeBusC(buf, 3);
  }
  uint8_t getCircuitMasterFilter() const { return circuitMasterFilter; }

  void panic() {
    for (uint8_t ch = 1; ch <= 16; ++ch) {
      uint8_t st = 0xB0 | chNib(ch);
      const uint8_t msg[9] = {st, 64, 0, st, 123, 0, st, 120, 0};
      writeBusA(msg, sizeof(msg));
      writeBusB(msg, sizeof(msg));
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
  SemaphoreHandle_t txMutex = nullptr;

  L6MaxStrip l6Strips[8];
  L6MaxCcMap l6Cc;
  uint8_t circuitMasterFilter = 64;

  volatile uint32_t lastUsbMs  = 0;
  volatile uint32_t lastBusAMs = 0;
  volatile uint32_t lastBusBMs = 0;
  volatile uint32_t lastBusCMs = 0;
  volatile bool seenUsb  = false;
  volatile bool seenBusA = false;
  volatile bool seenBusB = false;
  volatile bool seenBusC = false;

  struct Lock {
    SemaphoreHandle_t m;
    explicit Lock(SemaphoreHandle_t mtx) : m(mtx) {
      if (m) xSemaphoreTakeRecursive(m, portMAX_DELAY);
    }
    ~Lock() {
      if (m) xSemaphoreGiveRecursive(m);
    }
  };

  static uint8_t chNib(uint8_t ch) { return (ch - 1) & 0x0F; }
  static bool sendsToA(BusRoute r) { return r == BusRoute::BusA_Sam || r == BusRoute::BusA_And_C; }
  static bool sendsToB(BusRoute r) { return r == BusRoute::BusB_Mixer; }
  static bool sendsToC(BusRoute r) { return r == BusRoute::BusC_Ext || r == BusRoute::BusA_And_C; }

  void writeBusA(const uint8_t* data, size_t len, bool markActivity = true) {
    Lock lk(txMutex);
    uartA.write(data, len);
    if (markActivity) {
      lastBusAMs = millis();
      seenBusA = true;
    }
  }

  void writeBusB(const uint8_t* data, size_t len, bool markActivity = true) {
    Lock lk(txMutex);
    uartB.write(data, len);
    if (markActivity) {
      lastBusBMs = millis();
      seenBusB = true;
    }
  }

  void writeBusC(const uint8_t* data, size_t len, bool markActivity = true) {
    Lock lk(txMutex);
    uartC.write(data, len);
    if (markActivity) {
      lastBusCMs = millis();
      seenBusC = true;
    }
  }

  void sendRouted2(BusRoute bus, uint8_t status, uint8_t d1) {
    uint8_t buf[2] = {status, uint8_t(d1 & 0x7F)};
    if (sendsToA(bus)) writeBusA(buf, 2);
    if (sendsToB(bus)) writeBusB(buf, 2);
    if (sendsToC(bus)) writeBusC(buf, 2);
  }

  void sendRouted3(BusRoute bus, uint8_t status, uint8_t d1, uint8_t d2) {
    uint8_t buf[3] = {status, uint8_t(d1 & 0x7F), uint8_t(d2 & 0x7F)};
    if (sendsToA(bus)) writeBusA(buf, 3);
    if (sendsToB(bus)) writeBusB(buf, 3);
    if (sendsToC(bus)) writeBusC(buf, 3);
  }

  void sendBusA2(uint8_t status, uint8_t d1) {
    uint8_t buf[2] = {status, uint8_t(d1 & 0x7F)};
    writeBusA(buf, 2);
  }

  void sendBusACc(uint8_t ch, uint8_t controller, uint8_t val) {
    uint8_t buf[3] = {uint8_t(0xB0 | chNib(ch)), uint8_t(controller & 0x7F), uint8_t(val & 0x7F)};
    writeBusA(buf, 3);
  }

  void sendBusBCc(uint8_t ch, uint8_t controller, uint8_t val) {
    uint8_t buf[3] = {uint8_t(0xB0 | chNib(ch)), uint8_t(controller & 0x7F), uint8_t(val & 0x7F)};
    writeBusB(buf, 3);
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

  void sendToneParam(BusRoute bus, uint8_t ch, uint8_t samNrpnLsb, uint8_t stdCc, uint8_t val) {
    if (sendsToA(bus)) {
      sendBusANrpn(ch, Sam2695::NRPN_MSB_GS, samNrpnLsb, val);
    }
    uint8_t buf[3] = {uint8_t(0xB0 | chNib(ch)), uint8_t(stdCc & 0x7F), uint8_t(val & 0x7F)};
    if (sendsToB(bus)) writeBusB(buf, 3);
    if (sendsToC(bus)) writeBusC(buf, 3);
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
