#pragma once
// The chip on a device's control host: its parameters by their addresses, and its programs: bank 0 the device's snapshots
// of both engines, bank 1 the melody's factory patches, bank 2 the kits. Pure. Lifted from ChipCell's and SoundPal's
// main.cpp, which had it twice; the snapshots' bytes in NVS are the ones they wrote.
#include <cstdint>
#include <cstdio>

#include "controls.h"

namespace mc::chip {

template <uint8_t SNAPS>
class Programs {
public:
  struct Snapshot {
    uint8_t valid;
    float mp[MP_COUNT];
    float rp[RP_COUNT];
  };
  Snapshot snaps[SNAPS] = {};

  explicit Programs(Chip& c) : chip(c) {
    for (uint8_t i = 0; i < SNAPS; ++i) std::snprintf(names[i], sizeof(names[i]), "Snapshot %u", static_cast<unsigned>(i + 1));
  }

  static bool isMelody(uint16_t nrpn) { return nrpn >= MELODY_PARAMS && nrpn < MELODY_PARAMS + MP_COUNT; }
  static bool isRhythm(uint16_t nrpn) { return nrpn >= RHYTHM_PARAMS && nrpn < RHYTHM_PARAMS + RP_COUNT; }

  // An engine's parameter or macro by its address; false where it is neither.
  bool get(uint16_t nrpn, float& out) const {
    if (isMelody(nrpn)) out = chip.melodyParam(nrpn - MELODY_PARAMS);
    else if (isRhythm(nrpn)) out = chip.rhythmParam(nrpn - RHYTHM_PARAMS);
    else switch (nrpn) {
      case MELODY_MACROS + 0: out = chip.toneMacro(); break;
      case MELODY_MACROS + 1: out = chip.motionMacro(); break;
      case RHYTHM_MACROS + 0: out = chip.punchMacro(); break;
      case RHYTHM_MACROS + 1: out = chip.lengthMacro(); break;
      default: return false;
    }
    return true;
  }
  bool set(uint16_t nrpn, float v) {
    if (isMelody(nrpn)) chip.setMelodyParam(nrpn - MELODY_PARAMS, v);
    else if (isRhythm(nrpn)) chip.setRhythmParam(nrpn - RHYTHM_PARAMS, v);
    else switch (nrpn) {
      case MELODY_MACROS + 0: chip.setTone(v); break;
      case MELODY_MACROS + 1: chip.setMotion(v); break;
      case RHYTHM_MACROS + 0: chip.setPunch(v); break;
      case RHYTHM_MACROS + 1: chip.setLength(v); break;
      default: return false;
    }
    return true;
  }

  bool recall(uint8_t bank, uint8_t slot) {
    if (bank == 0 && slot < SNAPS && snaps[slot].valid) {
      for (uint8_t k = 0; k < MP_COUNT; ++k) chip.setMelodyParam(k, snaps[slot].mp[k]);
      for (uint8_t k = 0; k < RP_COUNT; ++k) chip.setRhythmParam(k, snaps[slot].rp[k]);
    } else if (bank == 1 && slot < MELODY_PRESET_COUNT) {
      applyMelodyPreset(chip, slot);
    } else if (bank == 2 && slot < RHYTHM_PRESET_COUNT) {
      applyRhythmPreset(chip, slot);
    } else {
      return false;
    }
    return true;
  }

  // Any core: a copy of the engines' parameters (floats, read whole). The factory's are read-only.
  bool store(uint8_t bank, uint8_t slot) {
    if (bank != 0 || slot >= SNAPS) return false;
    Snapshot& s = snaps[slot];
    for (uint8_t k = 0; k < MP_COUNT; ++k) s.mp[k] = chip.melodyParam(k);
    for (uint8_t k = 0; k < RP_COUNT; ++k) s.rp[k] = chip.rhythmParam(k);
    s.valid = 1;
    return true;
  }

  uint8_t count(uint8_t bank) const {
    return bank == 0 ? SNAPS : bank == 1 ? MELODY_PRESET_COUNT : bank == 2 ? RHYTHM_PRESET_COUNT : 0;
  }
  const char* name(uint8_t bank, uint8_t slot) const {
    if (slot >= count(bank)) return "";
    return bank == 0 ? names[slot] : bank == 1 ? MELODY_PRESET_NAMES[slot] : RHYTHM_PRESET_NAMES[slot];
  }

  // A parameter's value in a program; false where the program doesn't hold it.
  bool value(uint8_t bank, uint8_t slot, uint16_t nrpn, float& out) const {
    const bool mel = isMelody(nrpn), rhy = isRhythm(nrpn);
    if (bank == 0 && slot < SNAPS && snaps[slot].valid && (mel || rhy)) {
      out = mel ? snaps[slot].mp[nrpn - MELODY_PARAMS] : snaps[slot].rp[nrpn - RHYTHM_PARAMS];
      return true;
    }
    if (bank == 1 && slot < MELODY_PRESET_COUNT && mel) { out = melodyPresetValue(slot, nrpn - MELODY_PARAMS); return true; }
    if (bank == 2 && slot < RHYTHM_PRESET_COUNT && rhy) { out = rhythmPresetValue(slot, nrpn - RHYTHM_PARAMS); return true; }
    return false;
  }

private:
  Chip& chip;
  char names[SNAPS][14];
};

}  // namespace mc::chip
