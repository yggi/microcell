#pragma once
#include <cstddef>
#include <cstdint>
#include <cstdio>
#ifdef ARDUINO
  #include <Arduino.h>
  #include "storage.h"
#endif
#include "clock.h"

namespace mc {

enum class ScaleType : uint8_t {
  Chromatic = 0,
  Major,
  NatMinor,
  Dorian,
  Mixolydian,
  Pentatonic,
  Count
};

enum class QuantizeMode : uint8_t {
  Immediate = 0,
  Beat,
  Bar,
  Count
};

namespace music {

inline constexpr int clampInt(int v, int lo, int hi) {
  return (v < lo) ? lo : ((v > hi) ? hi : v);
}

// 12-bit scale pitch-class bitmasks (bit 0 = root, bit 11 = maj7)
constexpr uint16_t SCALE_MASKS[6] = {
  0b111111111111, // Chromatic
  0b101010110101, // Major      (0,2,4,5,7,9,11)
  0b010110101101, // Nat Minor  (0,2,3,5,7,8,10)
  0b011010101101, // Dorian     (0,2,3,5,7,9,10)
  0b011010110101, // Mixolydian (0,2,4,5,7,9,10)
  0b001010010101  // Pentatonic (0,2,4,7,9)
};

constexpr const char* SCALE_NAMES[6] = {
  "Chrom", "Major", "Minor", "Dorian", "Mixol", "Penta"
};

constexpr const char* QUANT_NAMES[3] = {
  "Immed", "Beat", "Bar"
};

constexpr const char* NOTE_NAMES[12] = {
  "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B"
};

constexpr const char* ROMAN_NAMES[12] = {
  "I", "bII", "II", "bIII", "III", "IV", "bV", "V", "bVI", "VI", "bVII", "VII"
};

inline void formatNote(uint8_t note, char* out, size_t len) {
  int oct = static_cast<int>(note / 12) - 1;
  std::snprintf(out, len, "%s%d", NOTE_NAMES[note % 12], oct);
}

inline const char* romanForSemis(int8_t semis) {
  int pc = ((static_cast<int>(semis) % 12) + 12) % 12;
  return ROMAN_NAMES[pc];
}

inline uint8_t quantizeNote(int note, uint8_t rootPc, ScaleType scale) {
  note = clampInt(note, 0, 127);
  uint8_t idx = static_cast<uint8_t>(scale);
  if (idx == 0 || idx >= static_cast<uint8_t>(ScaleType::Count)) {
    return static_cast<uint8_t>(note);
  }
  uint16_t mask = SCALE_MASKS[idx];
  int rel = ((note - static_cast<int>(rootPc)) % 12 + 12) % 12;
  if (mask & (1U << rel)) return static_cast<uint8_t>(note);

  // Search nearest in-scale note (+/-1, +/-2, ...)
  for (int d = 1; d <= 6; ++d) {
    int down = note - d;
    if (down >= 0) {
      int r = ((down - static_cast<int>(rootPc)) % 12 + 12) % 12;
      if (mask & (1U << r)) return static_cast<uint8_t>(down);
    }
    int up = note + d;
    if (up <= 127) {
      int r = ((up - static_cast<int>(rootPc)) % 12 + 12) % 12;
      if (mask & (1U << r)) return static_cast<uint8_t>(up);
    }
  }
  return static_cast<uint8_t>(note);
}

} // namespace music

// Clock-synchronized live transposition & scale-quantization engine.
// Subscribe to MasterClock *before* Sequencer so beat/bar boundaries apply before step notes fire.
class TransposeEngine : public ClockListener {
public:
#ifdef ARDUINO
  explicit TransposeEngine(const Storage& storeRef) : store(&storeRef) {}
#else
  TransposeEngine() = default;
#endif

  uint8_t      rootNote        = 48; // C3
  ScaleType    scale           = ScaleType::Major;
  bool         scaleLocked     = true;
  QuantizeMode quantize        = QuantizeMode::Beat;
  bool         bassFollowSplit = false;
  bool         armed           = false;

  int8_t       activeSemi      = 0;
  int8_t       pendingSemi     = 0;
  bool         hasPending      = false;
  uint8_t      lastKeyNote     = 48;

#ifdef ARDUINO
  void load() {
    if (!store) return;
    store->readSession([this](Preferences& p) {
      rootNote = static_cast<uint8_t>(music::clampInt(p.getUChar("tr_root", 48), 24, 72));
      uint8_t sc = p.getUChar("tr_scale", static_cast<uint8_t>(ScaleType::Major));
      scale = (sc < static_cast<uint8_t>(ScaleType::Count)) ? static_cast<ScaleType>(sc) : ScaleType::Major;
      scaleLocked = p.getBool("tr_lock", true);
      uint8_t q = p.getUChar("tr_quant", static_cast<uint8_t>(QuantizeMode::Beat));
      quantize = (q < static_cast<uint8_t>(QuantizeMode::Count)) ? static_cast<QuantizeMode>(q) : QuantizeMode::Beat;
      bassFollowSplit = p.getBool("tr_bass", false);
    });
  }

  void save() const {
    if (!store) return;
    store->writeSession([this](Preferences& p) {
      p.putUChar("tr_root", rootNote);
      p.putUChar("tr_scale", static_cast<uint8_t>(scale));
      p.putBool("tr_lock", scaleLocked);
      p.putUChar("tr_quant", static_cast<uint8_t>(quantize));
      p.putBool("tr_bass", bassFollowSplit);
    });
  }
#endif

  void requestFromKey(uint8_t keyNote, bool clockRunning) {
    lastKeyNote = keyNote & 0x7F;
    int8_t semi = static_cast<int8_t>(music::clampInt(static_cast<int>(lastKeyNote) - static_cast<int>(rootNote), -24, 24));
    if (!clockRunning || quantize == QuantizeMode::Immediate) {
      activeSemi = semi;
      pendingSemi = semi;
      hasPending = false;
      changedFlag = true;
    } else {
      pendingSemi = semi;
      hasPending = true;
    }
  }

  void reset() {
    activeSemi = 0;
    pendingSemi = 0;
    hasPending = false;
    lastKeyNote = rootNote;
    changedFlag = true;
  }

  void onClockTick(uint32_t tick) override {
    if (!hasPending) return;
    bool boundary = (quantize == QuantizeMode::Immediate) ||
                    (quantize == QuantizeMode::Beat && (tick % 24U) == 0) ||
                    (quantize == QuantizeMode::Bar  && (tick % 96U) == 0);
    if (!boundary) return;
    if (activeSemi != pendingSemi) changedFlag = true;
    activeSemi = pendingSemi;
    hasPending = false;
  }

  bool consumeChanged() {
    bool c = changedFlag;
    changedFlag = false;
    return c;
  }

  uint8_t transform(uint8_t note, bool trackFollows, bool trackScaleLock) const {
    if (!trackFollows || activeSemi == 0) return note;
    int shifted = music::clampInt(static_cast<int>(note) + static_cast<int>(activeSemi), 0, 127);
    if (scaleLocked && trackScaleLock) {
      return music::quantizeNote(shifted, rootNote % 12, scale);
    }
    return static_cast<uint8_t>(shifted);
  }

  void formatShort(char* out, size_t len) const {
    int8_t s = hasPending ? pendingSemi : activeSemi;
    if (s == 0 && !hasPending) {
      std::snprintf(out, len, "I");
      return;
    }
    std::snprintf(out, len, "%s%+d%s", hasPending ? ">" : "", static_cast<int>(s), music::romanForSemis(s));
  }

  void formatBanner(char* out, size_t len) const {
    char rBuf[6], kBuf[6];
    music::formatNote(rootNote, rBuf, sizeof(rBuf));
    int8_t s = hasPending ? pendingSemi : activeSemi;
    uint8_t target = static_cast<uint8_t>(music::clampInt(static_cast<int>(rootNote) + s, 0, 127));
    music::formatNote(target, kBuf, sizeof(kBuf));
    std::snprintf(out, len, "%s->%s [%+d %s]%s",
                  rBuf, kBuf, static_cast<int>(s), music::romanForSemis(s),
                  hasPending ? "*" : "");
  }

private:
#ifdef ARDUINO
  const Storage* store = nullptr;
#endif
  volatile bool changedFlag = false;
};

} // namespace mc
