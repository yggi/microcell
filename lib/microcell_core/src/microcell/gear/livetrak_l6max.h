#pragma once
#include <Arduino.h>

#include "../log.h"
#include "../midi.h"
#include "../mix/solo.h"
#include "../storage.h"

// The Zoom LiveTrak L6max mixer driven over its TRS MIDI IN: its factory CC map (editable, kept in
// NVS), and the strips a device sets (level, mute and solo as the mixer sees them, pan, EQ, sends).
// Moved here from companion (src/devices/l6max_device.h). The same CC map is a fact in cell-universe
// (src/core/devices/livetrak/, docs/devices.md); loading it from there: yggi/microcell#16.
namespace mc::gear {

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
  uint8_t efx    = 0;  // internal EFX send
};

// Mixer parameters the companion drives, one CC per L6max channel strip.
enum class L6Param : uint8_t { Level, Mute, Pan, EqHigh, EqMid, EqLow, Aux1, Aux2, Efx, COUNT };
constexpr uint8_t L6_PARAM_COUNT = static_cast<uint8_t>(L6Param::COUNT);
constexpr const char* L6_PARAM_NAMES[L6_PARAM_COUNT] = {"Level", "Mute", "Pan", "EQ Hi", "EQ Mid",
                                                        "EQ Lo", "AUX 1", "AUX 2", "EFX Send"};

// The L6max factory "MIDI CC# Mapping" (L6 Editor > Default settings). The mixer only listens on
// its TRS MIDI IN when Menu > Mixer > "Mixer Control via MIDI" is On; channel is set in L6 Editor.
constexpr uint8_t L6_FACTORY_CC[L6_PARAM_COUNT][8] = {
  {81, 82, 83, 84, 85, 86, 87, 88},        // Level (fader)
  {93, 94, 95, 102, 103, 104, 105, 106},   // Mute (CC 96..101 are not received)
  {73, 74, 75, 76, 77, 78, 79, 80},        // Pan
  {1, 2, 3, 4, 5, 6, 7, 8},                // EQ Hi level
  {21, 22, 23, 24, 25, 26, 27, 28},        // EQ Mid level
  {33, 34, 35, 36, 37, 38, 39, 40},        // EQ Lo level
  {49, 50, 51, 52, 53, 54, 55, 56},        // AUX 1 send
  {57, 58, 59, 60, 61, 62, 63, 64},        // AUX 2 send
  {65, 66, 67, 68, 69, 70, 71, 72},        // EFX send
};

struct L6MaxCcMap {
  uint8_t midiCh = 1; // L6max factory MIDI channel
  uint8_t cc[L6_PARAM_COUNT][8];

  L6MaxCcMap() { resetToFactory(); }
  void resetToFactory() {
    midiCh = 1;
    for (uint8_t p = 0; p < L6_PARAM_COUNT; ++p)
      for (uint8_t c = 0; c < 8; ++c) cc[p][c] = L6_FACTORY_CC[p][c];
  }
  uint8_t of(L6Param p, uint8_t ch) const { return cc[static_cast<uint8_t>(p)][ch & 0x07] & 0x7F; }
};

class LiveTrakL6max {
public:
  LiveTrakL6max(mc::MidiOut& midiOut, const mc::Storage& storeRef)
      : out(midiOut), store(storeRef) {}

  void begin() {
    loadMap();
  }

  void resetMap() {
    map.resetToFactory();
    saveMap();
  }

  L6MaxStrip& strip(uint8_t idx) { return strips[idx & 0x07]; }
  const L6MaxStrip& strip(uint8_t idx) const { return strips[idx & 0x07]; }
  L6MaxCcMap& ccMap() { return map; }
  const L6MaxCcMap& ccMap() const { return map; }

  void loadMap() {
    if (store.getBytes(MAP_KEY, &map, sizeof(map))) {
      map.midiCh = constrain(map.midiCh, 1, 16);
    }
  }

  void saveMap() const {
    store.putBytes(MAP_KEY, &map, sizeof(map));
    mc::logPrintf("Saved L6max CC map (Ch %d)", map.midiCh);
  }

  bool anySolo() const { return mc::mix::anySolo(strips); }
  bool effectiveMuted(uint8_t idx) const { return mc::mix::effectiveMuted(strips, idx & 0x07); }

  void syncMutes() {
    for (uint8_t i = 0; i < 8; ++i) {
      bool m = effectiveMuted(i);
      send(L6Param::Mute, i, m ? 127 : 0);
    }
  }

  void setLevel(uint8_t idx, uint8_t val) {
    idx &= 0x07;
    strips[idx].level = val & 0x7F;
    send(L6Param::Level, idx, strips[idx].level); // mute is its own CC on the L6max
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
    send(L6Param::Pan, idx, strips[idx].pan);
  }

  void setEqHigh(uint8_t idx, uint8_t val) {
    idx &= 0x07;
    strips[idx].eqHigh = val & 0x7F;
    send(L6Param::EqHigh, idx, strips[idx].eqHigh);
  }

  void setEqMid(uint8_t idx, uint8_t val) {
    idx &= 0x07;
    strips[idx].eqMid = val & 0x7F;
    send(L6Param::EqMid, idx, strips[idx].eqMid);
  }

  void setEqLow(uint8_t idx, uint8_t val) {
    idx &= 0x07;
    strips[idx].eqLow = val & 0x7F;
    send(L6Param::EqLow, idx, strips[idx].eqLow);
  }

  void setAux1(uint8_t idx, uint8_t val) {
    idx &= 0x07;
    strips[idx].aux1 = val & 0x7F;
    send(L6Param::Aux1, idx, strips[idx].aux1);
  }

  void setAux2(uint8_t idx, uint8_t val) {
    idx &= 0x07;
    strips[idx].aux2 = val & 0x7F;
    send(L6Param::Aux2, idx, strips[idx].aux2);
  }

  void setEfx(uint8_t idx, uint8_t val) {
    idx &= 0x07;
    strips[idx].efx = val & 0x7F;
    send(L6Param::Efx, idx, strips[idx].efx);
  }

  // Said to the mixer and not kept: laid over the value kept.
  void layAux1(uint8_t idx, uint8_t val) { send(L6Param::Aux1, idx & 0x07, val); }
  void layAux2(uint8_t idx, uint8_t val) { send(L6Param::Aux2, idx & 0x07, val); }

private:
  static constexpr const char* MAP_KEY = "l6map2"; // v2: per-channel CCs (v1 used invented bases)

  void send(L6Param p, uint8_t idx, uint8_t val) { out.cc(map.midiCh, map.of(p, idx), val & 0x7F); }

  mc::MidiOut& out;
  const mc::Storage& store;
  L6MaxStrip strips[8];
  L6MaxCcMap map;
};

}  // namespace mc::gear
