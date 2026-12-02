#pragma once
#include <Arduino.h>
#include <cstring>
#include <microcell/log.h>
#include <microcell/midi.h>
#include <microcell/storage.h>
#include "sam2695.h"

enum class BusRoute : uint8_t {
  BusA_Sam   = 0, // Internal SAM2695
  BusB_Mixer = 1, // Zoom LiveTrak L6max - isolated
  BusC_Ext   = 2, // External synth/groovebox gear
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
  MidiRouter(Sam2695& samRef, mc::MidiOut& busAPort, mc::MidiOut& busBPort,
             mc::MidiOut& busCPort, const mc::Storage& storeRef)
      : sam(samRef), busA(busAPort), busB(busBPort), busC(busCPort), store(storeRef) {}

  void begin() {
    loadL6Map();
    delay(600); // SAM2695 boot reset window

    // Initialize SAM2695 (Bus A only - never leak to L6max or External Gear)
    setMasterVolume(sam.globals().masterVol);
    for (uint8_t p = 0; p < 16; ++p) {
      uint8_t ch = p + 1;
      busA.bankProgram(ch, 0, 0);
      busA.cc(ch, 7, 105);
      // Map GS CC1 (CC 16) -> TVF Cutoff UP and CC2 (CC 17) -> TVF Cutoff DOWN
      // for real-time bipolar filter sweeps on already-held notes
      sendBusAGsSysex(0x40, uint8_t(0x10 | p), 0x1F, 16);
      sendBusAGsSysex(0x40, uint8_t(0x10 | p), 0x20, 17);
      sendBusAGsSysex(0x40, uint8_t(0x20 | p), 0x41, 0x7F);
      sendBusAGsSysex(0x40, uint8_t(0x20 | p), 0x51, 0x00);
      busA.cc(ch, 16, 0);
      busA.cc(ch, 17, 0);
    }
    mc::logPrintf("MidiRouter ready (live TVF + L6M)");
  }

  Sam2695& synth() { return sam; }
  const Sam2695& synth() const { return sam; }

  L6MaxStrip& l6Strip(uint8_t idx) { return l6Strips[idx & 0x07]; }
  const L6MaxStrip& l6Strip(uint8_t idx) const { return l6Strips[idx & 0x07]; }
  L6MaxCcMap& l6Map() { return l6Cc; }
  const L6MaxCcMap& l6Map() const { return l6Cc; }

  void loadL6Map() {
    if (store.getBytes("l6map", &l6Cc, sizeof(l6Cc))) {
      l6Cc.midiCh = constrain(l6Cc.midiCh, 1, 16);
    }
  }

  void saveL6Map() const {
    store.putBytes("l6map", &l6Cc, sizeof(l6Cc));
    mc::logPrintf("Saved L6max CC map (Ch %d)", l6Cc.midiCh);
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
    return busA.isActive(nowMs, winMs);
  }
  bool busBActive(uint32_t nowMs, uint32_t winMs = 120) const {
    return busB.isActive(nowMs, winMs);
  }
  bool busCActive(uint32_t nowMs, uint32_t winMs = 120) const {
    return busC.isActive(nowMs, winMs);
  }

  // --- MIDI Realtime Clock (Bus B L6max + Bus C External Gear) ---
  void sendClockTick() {
    busB.realtime(0xF8, false);
    busC.realtime(0xF8, false);
  }

  void sendClockStart() {
    busB.realtime(0xFA, true);
    busC.realtime(0xFA, true);
  }

  void sendClockStop() {
    busB.realtime(0xFC, true);
    busC.realtime(0xFC, true);
  }

  // --- Explicit Bus-Routed MIDI Voice & CC Methods ---
  void noteOn(BusRoute bus, uint8_t ch, uint8_t note, uint8_t vel) {
    sendRouted(bus, mc::MidiMsg::noteOn(ch, note, vel));
  }

  void noteOff(BusRoute bus, uint8_t ch, uint8_t note, uint8_t vel = 0) {
    sendRouted(bus, mc::MidiMsg::noteOff(ch, note, vel));
  }

  void pitchBend(BusRoute bus, uint8_t ch, uint8_t lsb, uint8_t msb) {
    sendRouted(bus, mc::MidiMsg::pitchBend(ch, lsb, msb));
  }

  void channelPressure(BusRoute bus, uint8_t ch, uint8_t pressure) {
    sendRouted(bus, mc::MidiMsg::channelPressure(ch, pressure));
  }

  void cc(BusRoute bus, uint8_t ch, uint8_t controller, uint8_t val) {
    sendRouted(bus, mc::MidiMsg::cc(ch, controller, val));
  }

  void setProgram(BusRoute bus, uint8_t ch, uint8_t bank, uint8_t prog) {
    cc(bus, ch, 0, bank & 0x7F);
    sendRouted(bus, mc::MidiMsg::programChange(ch, prog));
  }

  void setGlide(BusRoute bus, uint8_t ch, bool on, uint8_t glideTime) {
    if (on) cc(bus, ch, 5, glideTime & 0x7F);
    cc(bus, ch, 65, on ? 127 : 0);
  }

  void setFilterCutoff(BusRoute bus, uint8_t ch, uint8_t val) {
    uint8_t v = val & 0x7F;
    if (sendsToA(bus)) {
      // Live bipolar TVF Cutoff sweep on SAM2695 via GS CC1 (CC 16 = open) & CC2 (CC 17 = close)
      if (v >= 64) {
        uint8_t up = static_cast<uint8_t>(min<int>(127, (v - 64) * 2));
        busA.cc(ch, 17, 0);
        busA.cc(ch, 16, up);
      } else {
        uint8_t dn = static_cast<uint8_t>(min<int>(127, (64 - v) * 2));
        busA.cc(ch, 16, 0);
        busA.cc(ch, 17, dn);
      }
    }
    if (sendsToB(bus)) busB.cc(ch, 74, v);
    if (sendsToC(bus)) busC.cc(ch, 74, v);
  }

  void setFilterResonance(BusRoute bus, uint8_t ch, uint8_t val) {
    sendToneParam(bus, ch, Sam2695::NRPN_TVF_RES, 71, val & 0x7F);
  }

  void setAttack(BusRoute bus, uint8_t ch, uint8_t val) {
    sendToneParam(bus, ch, Sam2695::NRPN_ENV_ATTACK, 73, val & 0x7F);
  }

  void setDecay(BusRoute bus, uint8_t ch, uint8_t val) {
    sendToneParam(bus, ch, Sam2695::NRPN_ENV_DECAY, 75, val & 0x7F);
  }

  void setRelease(BusRoute bus, uint8_t ch, uint8_t val) {
    sendToneParam(bus, ch, Sam2695::NRPN_ENV_RELEASE, 72, val & 0x7F);
  }

  void setVibRate(BusRoute bus, uint8_t ch, uint8_t val) {
    sendToneParam(bus, ch, Sam2695::NRPN_VIB_RATE, 76, val & 0x7F);
  }

  void setVibDepth(BusRoute bus, uint8_t ch, uint8_t val) {
    sendToneParam(bus, ch, Sam2695::NRPN_VIB_DEPTH, 77, val & 0x7F);
  }

  void setVibDelay(BusRoute bus, uint8_t ch, uint8_t val) {
    sendToneParam(bus, ch, Sam2695::NRPN_VIB_DELAY, 78, val & 0x7F);
  }

  void sendCircuitMasterFilter(uint8_t val) {
    circuitMasterFilter = val & 0x7F;
    busC.cc(16, 74, circuitMasterFilter); // Ch 16 CC 74 on Bus C
  }
  uint8_t getCircuitMasterFilter() const { return circuitMasterFilter; }

  void panic() {
    busA.panic();
    busB.panic();
    busC.panic();
  }

  // --- SAM2695 Global Master FX (strictly Bus A) ---
  void setMasterVolume(uint8_t vol) {
    auto& gl = sam.globals();
    gl.masterVol = vol & 0x7F;
    const uint8_t msg[] = {0xF0, 0x7F, 0x7F, 0x04, 0x01, 0x00, gl.masterVol, 0xF7};
    busA.sysex(msg, sizeof(msg));
  }

  void setReverbType(uint8_t type) {
    auto& gl = sam.globals();
    gl.reverbType = type & 0x07;
    busA.cc(1, 0x50, gl.reverbType);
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
    busA.cc(1, 0x51, gl.chorusType);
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
  mc::MidiOut& busA;
  mc::MidiOut& busB;
  mc::MidiOut& busC;
  const mc::Storage& store;

  L6MaxStrip l6Strips[8];
  L6MaxCcMap l6Cc;
  uint8_t circuitMasterFilter = 64;

  volatile uint32_t lastUsbMs = 0;
  volatile bool seenUsb = false;

  static bool sendsToA(BusRoute r) { return r == BusRoute::BusA_Sam || r == BusRoute::BusA_And_C; }
  static bool sendsToB(BusRoute r) { return r == BusRoute::BusB_Mixer; }
  static bool sendsToC(BusRoute r) { return r == BusRoute::BusC_Ext || r == BusRoute::BusA_And_C; }

  void sendRouted(BusRoute bus, const mc::MidiMsg& msg) {
    if (sendsToA(bus)) busA.send(msg);
    if (sendsToB(bus)) busB.send(msg);
    if (sendsToC(bus)) busC.send(msg);
  }

  void sendBusBCc(uint8_t ch, uint8_t controller, uint8_t val) {
    busB.cc(ch, controller, val);
  }

  void sendToneParam(BusRoute bus, uint8_t ch, uint8_t samNrpnLsb, uint8_t stdCc, uint8_t val) {
    if (sendsToA(bus)) {
      busA.nrpn(ch, Sam2695::NRPN_MSB_GS, samNrpnLsb, val);
    }
    if (sendsToB(bus)) busB.cc(ch, stdCc, val);
    if (sendsToC(bus)) busC.cc(ch, stdCc, val);
  }

  void sendBusAGsSysex(uint8_t a1, uint8_t a2, uint8_t a3, uint8_t val) {
    uint8_t v = val & 0x7F;
    uint8_t sum = (a1 + a2 + a3 + v) & 0x7F;
    uint8_t chk = (128 - sum) & 0x7F;
    const uint8_t msg[] = {0xF0, 0x41, 0x00, 0x42, 0x12, a1, a2, a3, v, chk, 0xF7};
    busA.sysex(msg, sizeof(msg));
  }

  void sendBusAGsParam(uint8_t addrLo, uint8_t val) {
    sendBusAGsSysex(0x40, 0x01, addrLo, val);
  }
};
