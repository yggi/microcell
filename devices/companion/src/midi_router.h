#pragma once
#include <Arduino.h>
#include <microcell/log.h>
#include <microcell/midi.h>
#include "devices/l6max_device.h"
#include "devices/sam2695_device.h"
#include "gm_names.h"
#include "ux/gestures.h"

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

// Thin suitcase bus router composing Bus A (SAM2695), Bus B (L6max), and Bus C (External Gear).
class MidiRouter {
public:
  MidiRouter(Sam2695Device& samRef, L6MaxDevice& l6Ref,
             mc::MidiOut& busAPort, mc::MidiOut& busBPort, mc::MidiOut& busCPort)
      : samDev(samRef), l6Dev(l6Ref), busA(busAPort), busB(busBPort), busC(busCPort) {}

  Sam2695Device& sam() { return samDev; }
  const Sam2695Device& sam() const { return samDev; }
  L6MaxDevice& l6() { return l6Dev; }
  const L6MaxDevice& l6() const { return l6Dev; }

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

  // Decaying note-on activity (0..127) of a bus route + channel, for pad flashes and meters.
  uint8_t noteActivity(BusRoute bus, uint8_t ch, uint32_t nowMs) const {
    uint8_t b = static_cast<uint8_t>(bus) & 0x03;
    uint8_t c = static_cast<uint8_t>((ch - 1) & 0x0F);
    return ux::activityLevel(lastNoteVel[b][c], nowMs - lastNoteMs[b][c]);
  }

  // --- Explicit Bus-Routed MIDI Voice & Tone Methods ---
  void noteOn(BusRoute bus, uint8_t ch, uint8_t note, uint8_t vel) {
    if (vel > 0) markNoteActivity(bus, ch, vel);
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
    if (sendsToA(bus)) {
      if (ch == 10) {
        // SAM2695 Ch 10 is dedicated Rhythm: never send CC 0 Bank Select; snap to valid ROM kit
        busA.programChange(10, gm::sanitizeDrumKit(prog));
      } else {
        busA.bankProgram(ch, bank & 0x7F, prog & 0x7F);
      }
    }
    if (sendsToB(bus)) {
      busB.bankProgram(ch, bank & 0x7F, prog & 0x7F);
    }
    if (sendsToC(bus)) {
      busC.bankProgram(ch, bank & 0x7F, prog & 0x7F);
    }
  }
  void setGlide(BusRoute bus, uint8_t ch, bool on, uint8_t glideTime) {
    if (on) cc(bus, ch, 5, glideTime & 0x7F);
    cc(bus, ch, 65, on ? 127 : 0);
  }

  void setFilterCutoff(BusRoute bus, uint8_t ch, uint8_t val) {
    uint8_t v = val & 0x7F;
    if (sendsToA(bus)) samDev.setFilterCutoff(ch, v);
    if (sendsToB(bus)) busB.cc(ch, 74, v);
    if (sendsToC(bus)) busC.cc(ch, 74, v);
  }
  void setFilterResonance(BusRoute bus, uint8_t ch, uint8_t val) {
    sendToneParam(bus, ch, Sam2695Device::NRPN_TVF_RES, 71, val);
  }
  void setAttack(BusRoute bus, uint8_t ch, uint8_t val) {
    sendToneParam(bus, ch, Sam2695Device::NRPN_ENV_ATTACK, 73, val);
  }
  void setDecay(BusRoute bus, uint8_t ch, uint8_t val) {
    sendToneParam(bus, ch, Sam2695Device::NRPN_ENV_DECAY, 75, val);
  }
  void setRelease(BusRoute bus, uint8_t ch, uint8_t val) {
    sendToneParam(bus, ch, Sam2695Device::NRPN_ENV_RELEASE, 72, val);
  }
  void setVibRate(BusRoute bus, uint8_t ch, uint8_t val) {
    sendToneParam(bus, ch, Sam2695Device::NRPN_VIB_RATE, 76, val);
  }
  void setVibDepth(BusRoute bus, uint8_t ch, uint8_t val) {
    sendToneParam(bus, ch, Sam2695Device::NRPN_VIB_DEPTH, 77, val);
  }
  void setVibDelay(BusRoute bus, uint8_t ch, uint8_t val) {
    sendToneParam(bus, ch, Sam2695Device::NRPN_VIB_DELAY, 78, val);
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

private:
  Sam2695Device& samDev;
  L6MaxDevice& l6Dev;
  mc::MidiOut& busA;
  mc::MidiOut& busB;
  mc::MidiOut& busC;

  uint8_t circuitMasterFilter = 64;
  volatile uint32_t lastUsbMs = 0;
  volatile bool seenUsb = false;
  volatile uint8_t  lastNoteVel[4][16] = {};
  volatile uint32_t lastNoteMs[4][16]  = {};

  void markNoteActivity(BusRoute bus, uint8_t ch, uint8_t vel) {
    uint8_t b = static_cast<uint8_t>(bus) & 0x03;
    uint8_t c = static_cast<uint8_t>((ch - 1) & 0x0F);
    lastNoteVel[b][c] = vel;
    lastNoteMs[b][c] = millis();
  }

  static bool sendsToA(BusRoute r) { return r == BusRoute::BusA_Sam || r == BusRoute::BusA_And_C; }
  static bool sendsToB(BusRoute r) { return r == BusRoute::BusB_Mixer; }
  static bool sendsToC(BusRoute r) { return r == BusRoute::BusC_Ext || r == BusRoute::BusA_And_C; }

  void sendRouted(BusRoute bus, const mc::MidiMsg& msg) {
    if (sendsToA(bus)) busA.send(msg);
    if (sendsToB(bus)) busB.send(msg);
    if (sendsToC(bus)) busC.send(msg);
  }

  void sendToneParam(BusRoute bus, uint8_t ch, uint8_t samNrpnLsb, uint8_t stdCc, uint8_t val) {
    uint8_t v = val & 0x7F;
    if (sendsToA(bus)) samDev.setNrpnParam(ch, samNrpnLsb, v);
    if (sendsToB(bus)) busB.cc(ch, stdCc, v);
    if (sendsToC(bus)) busC.cc(ch, stdCc, v);
  }
};
