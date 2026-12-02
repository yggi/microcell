#pragma once
#include <Arduino.h>
#include <microcell/log.h>
#include <microcell/midi.h>
#include <microcell/storage.h>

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
  uint8_t midiCh    = 16; // Dedicated MIDI channel for L6max MIDI Learn template
  uint8_t levelBase = 10; // Ch 1..8 -> CC 10..17
  uint8_t muteBase  = 20; // Ch 1..8 -> CC 20..27
  uint8_t panBase   = 30; // Ch 1..8 -> CC 30..37
  uint8_t hiEqBase  = 40; // Ch 1..8 -> CC 40..47
  uint8_t midEqBase = 50; // Ch 1..8 -> CC 50..57
  uint8_t loEqBase  = 60; // Ch 1..8 -> CC 60..67
  uint8_t aux1Base  = 70; // Ch 1..8 -> CC 70..77
  uint8_t aux2Base  = 80; // Ch 1..8 -> CC 80..87
  uint8_t trimBase  = 90; // Ch 1..8 -> CC 90..97
};

// Reusable microcell device card for the Zoom LiveTrak L6max digital mixer.
// Wraps an isolated mc::MidiOut port and persists its customizable CC map in mc::Storage.
class L6MaxDevice {
public:
  L6MaxDevice(mc::MidiOut& midiOut, const mc::Storage& storeRef)
      : out(midiOut), store(storeRef) {}

  void begin() {
    loadMap();
  }

  L6MaxStrip& strip(uint8_t idx) { return strips[idx & 0x07]; }
  const L6MaxStrip& strip(uint8_t idx) const { return strips[idx & 0x07]; }
  L6MaxCcMap& ccMap() { return map; }
  const L6MaxCcMap& ccMap() const { return map; }

  void loadMap() {
    if (store.getBytes("l6map", &map, sizeof(map))) {
      map.midiCh = constrain(map.midiCh, 1, 16);
    }
  }

  void saveMap() const {
    store.putBytes("l6map", &map, sizeof(map));
    mc::logPrintf("Saved L6max CC map (Ch %d)", map.midiCh);
  }

  bool anySolo() const {
    for (uint8_t i = 0; i < 8; ++i) {
      if (strips[i].solo) return true;
    }
    return false;
  }

  bool effectiveMuted(uint8_t idx) const {
    const auto& s = strips[idx & 0x07];
    if (anySolo()) return !s.solo;
    return s.muted;
  }

  void syncMutes() {
    for (uint8_t i = 0; i < 8; ++i) {
      bool m = effectiveMuted(i);
      out.cc(map.midiCh, static_cast<uint8_t>((map.muteBase + i) & 0x7F), m ? 127 : 0);
      out.cc(map.midiCh, static_cast<uint8_t>((map.levelBase + i) & 0x7F), m ? 0 : strips[i].level);
    }
  }

  void setLevel(uint8_t idx, uint8_t val) {
    idx &= 0x07;
    strips[idx].level = val & 0x7F;
    if (!effectiveMuted(idx)) {
      out.cc(map.midiCh, static_cast<uint8_t>((map.levelBase + idx) & 0x7F), strips[idx].level);
    }
  }

  void toggleMute(uint8_t idx) {
    idx &= 0x07;
    strips[idx].muted = !strips[idx].muted;
    syncMutes();
  }

  void toggleSolo(uint8_t idx) {
    idx &= 0x07;
    strips[idx].solo = !strips[idx].solo;
    syncMutes();
  }

  void setPan(uint8_t idx, uint8_t val) {
    idx &= 0x07;
    strips[idx].pan = val & 0x7F;
    out.cc(map.midiCh, static_cast<uint8_t>((map.panBase + idx) & 0x7F), strips[idx].pan);
  }

  void setEqHigh(uint8_t idx, uint8_t val) {
    idx &= 0x07;
    strips[idx].eqHigh = val & 0x7F;
    out.cc(map.midiCh, static_cast<uint8_t>((map.hiEqBase + idx) & 0x7F), strips[idx].eqHigh);
  }

  void setEqMid(uint8_t idx, uint8_t val) {
    idx &= 0x07;
    strips[idx].eqMid = val & 0x7F;
    out.cc(map.midiCh, static_cast<uint8_t>((map.midEqBase + idx) & 0x7F), strips[idx].eqMid);
  }

  void setEqLow(uint8_t idx, uint8_t val) {
    idx &= 0x07;
    strips[idx].eqLow = val & 0x7F;
    out.cc(map.midiCh, static_cast<uint8_t>((map.loEqBase + idx) & 0x7F), strips[idx].eqLow);
  }

  void setAux1(uint8_t idx, uint8_t val) {
    idx &= 0x07;
    strips[idx].aux1 = val & 0x7F;
    out.cc(map.midiCh, static_cast<uint8_t>((map.aux1Base + idx) & 0x7F), strips[idx].aux1);
  }

  void setAux2(uint8_t idx, uint8_t val) {
    idx &= 0x07;
    strips[idx].aux2 = val & 0x7F;
    out.cc(map.midiCh, static_cast<uint8_t>((map.aux2Base + idx) & 0x7F), strips[idx].aux2);
  }

  void setTrim(uint8_t idx, uint8_t val) {
    idx &= 0x07;
    strips[idx].trim = val & 0x7F;
    out.cc(map.midiCh, static_cast<uint8_t>((map.trimBase + idx) & 0x7F), strips[idx].trim);
  }

private:
  mc::MidiOut& out;
  const mc::Storage& store;
  L6MaxStrip strips[8];
  L6MaxCcMap map;
};
