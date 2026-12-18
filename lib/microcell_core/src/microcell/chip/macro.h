#pragma once
// Macros over the chip: one control turning several of a sound's parameters at once, each by its
// own depth, from where the sound's preset has it. A device keeps a Patch a chip: a base preset
// and the macros on it (an app's knobs, a slider, an antenna, a crack in a screen), each with its
// amount; the patch works the parameters out from all of them together, so two macros on one
// parameter add up rather than fight, and every value stays in its range. Pure: no heap.
//
// A turn's target is one of
//   a melody parameter       MelodyParam (0 .. MP_COUNT - 1)
//   a rhythm parameter       RHYTHM_TARGET + RhythmParam
//   the chip's own           T_TONE, T_MOTION (the melody's performance macros), T_PUNCH,
//                            T_LENGTH (the rhythm's), T_BEND (semitones of pitch bend)
// and its depth is in the target's units at a full turn. A centred macro (a knob, 0.5 as built)
// turns from -depth to +depth; a one-sided one (an antenna, a crack: 0 nothing) from 0 to depth.
// Stepped parameters (wave, play mode, filter mode, kit...) are rounded.
#include <cmath>
#include <cstdint>

#include "chip.h"
#include "presets.h"

namespace mc::chip {

static constexpr uint8_t RHYTHM_TARGET = 0x40, CHIP_TARGET = 0x80, NO_TARGET = 0xFF;
enum ChipTarget : uint8_t { T_TONE = CHIP_TARGET, T_MOTION, T_PUNCH, T_LENGTH, T_BEND, CHIP_TARGET_END };

struct Turn {
  uint8_t target = NO_TARGET;
  float depth = 0;
};
struct Macro {
  static constexpr int TURNS = 6;
  const char* name = nullptr;
  bool centred = true;
  Turn turns[TURNS] = {};
};

inline bool steppedMelody(uint8_t p) {
  return p == MP_PLAY_MODE || p == MP_WAVE || p == MP_WAVETABLE || p == MP_MOD || p == MP_ARP || p == MP_FILTER;
}
inline bool steppedRhythm(uint8_t p) { return p == RP_KIT; }

// A preset's value of a parameter: the default unless it sets it.
inline float presetValue(const Preset& p, const ParamRange* ranges, uint8_t param) {
  float v = ranges[param].def;
  for (const PresetSet& s : p.sets)
    if (s.param == param) v = s.value;
  return v;
}

class Patch {
public:
  static constexpr int MACROS = 8;

  // The sound: a preset, melody or rhythm. Every macro stays where it is.
  void setPreset(const Preset* p, bool rhythm) {
    if (p != preset_ || rhythm != rhythm_) preset_ = p, rhythm_ = rhythm, dirty_ = true;
  }
  const Preset* preset() const { return preset_; }
  // Macro slot `i`: what it turns (nullptr: nothing), and how far, 0..1.
  void setMacro(int i, const Macro* m) {
    if (i < 0 || i >= MACROS || macro_[i] == m) return;
    if (m && !macro_[i]) amount_[i] = m->centred ? CENTRE : 0;  // a new macro starts as built
    macro_[i] = m, dirty_ = true;
  }
  void setAmount(int i, float a) {
    a = a < 0 ? 0 : (a > 1 ? 1 : a);
    if (i >= 0 && i < MACROS && std::fabs(amount_[i] - a) > 1e-4f) amount_[i] = a, dirty_ = true;
  }
  float amount(int i) const { return i >= 0 && i < MACROS ? amount_[i] : 0; }
  // A centred macro's amount, as built.
  static constexpr float CENTRE = 0.5f;

  // How far every macro together turns `target` (in its units), as applied.
  float offset(uint8_t target) const {
    float o = 0;
    for (int i = 0; i < MACROS; ++i) {
      const Macro* m = macro_[i];
      if (!m) continue;
      const float a = m->centred ? (amount_[i] - CENTRE) * 2.0f : amount_[i];
      for (const Turn& t : m->turns)
        if (t.target == target) o += t.depth * a;
    }
    return o;
  }
  // The value `target` gets: the preset's, turned.
  float value(uint8_t target) const {
    if (!preset_) return 0;
    if (target < MP_COUNT && !rhythm_) return clamp(MELODY_RANGES[target], presetValue(*preset_, MELODY_RANGES, target) + offset(target), steppedMelody(target));
    if (target >= RHYTHM_TARGET && target < RHYTHM_TARGET + RP_COUNT && rhythm_) {
      const uint8_t p = uint8_t(target - RHYTHM_TARGET);
      return clamp(RHYTHM_RANGES[p], presetValue(*preset_, RHYTHM_RANGES, p) + offset(target), steppedRhythm(p));
    }
    return offset(target);
  }

  bool dirty() const { return dirty_; }
  void touch() { dirty_ = true; }
  // Onto the chip, if anything changed (or `force`): every parameter of the engine, the chip's
  // own macros and the bend. True if it wrote.
  bool apply(Chip& c, bool force = false) {
    if (!preset_ || (!dirty_ && !force)) return false;
    dirty_ = false;
    if (rhythm_) {
      for (uint8_t p = 0; p < RP_COUNT; ++p) c.setRhythmParam(p, value(uint8_t(RHYTHM_TARGET + p)));
      c.setPunch(offset(T_PUNCH));
      c.setLength(offset(T_LENGTH));
      return true;
    }
    for (uint8_t p = 0; p < MP_COUNT; ++p) c.setMelodyParam(p, value(p));
    c.setTone(offset(T_TONE));
    c.setMotion(offset(T_MOTION));
    const float bend = offset(T_BEND);
    if (bend != 0) c.setMelodyParam(MP_BEND_RANGE, 12), c.setMelodyParam(MP_BEND_STEPS, 0);
    float b = bend / 12.0f * 8191.0f;
    b = b > 8191 ? 8191 : (b < -8192 ? -8192 : b);
    c.bend(int16_t(b));
    return true;
  }

private:
  static float clamp(const ParamRange& r, float v, bool stepped) {
    if (stepped) v = std::round(v);
    return v < r.lo ? r.lo : (v > r.hi ? r.hi : v);
  }
  const Preset* preset_ = nullptr;
  bool rhythm_ = false, dirty_ = true;
  const Macro* macro_[MACROS] = {};
  float amount_[MACROS] = {0.5f, 0.5f, 0.5f, 0.5f, 0.5f, 0.5f, 0.5f, 0.5f};
};

}  // namespace mc::chip
