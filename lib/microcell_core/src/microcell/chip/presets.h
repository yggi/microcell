#pragma once
// The chip engines' factory programs: chip_melody's twelve patches and chip_rhythm's six kits. Each is
// the engine's defaults with a few parameters changed, so a patch reads as what makes it itself.
// Shared by every device that carries the chip (ChipCell, SoundPal Color); moved here from
// devices/chipcell/src/presets.h unchanged. Pure.
#include "chip.h"

namespace mc::chip {

// A parameter a preset sets; unused entries keep the 0xFF that marks them so.
struct PresetSet { uint8_t param = 0xFF; float value = 0; };
struct Preset { const char* name; PresetSet sets[16]; };

#define P(name, ...) {name, {__VA_ARGS__}}

static const Preset MELODY_PRESETS[] = {
  P("NES Lead", {MP_DUTY, 0.25f}, {MP_DECAY, 20}, {MP_SUSTAIN, 9}, {MP_RELEASE, 8},
    {MP_VIB_DEPTH, 0.35f}, {MP_VIB_DELAY, 18}),
  P("Square Echo", {MP_PLAY_MODE, PLAY_ECHO}, {MP_DUTY, 0.5f}, {MP_DECAY, 10}, {MP_SUSTAIN, 8}, {MP_RELEASE, 10},
    {MP_ECHO_DELAY, 9}),
  P("Triangle Bass", {MP_PLAY_MODE, PLAY_MONO}, {MP_WAVE, TRIANGLE}, {MP_DECAY, 0}, {MP_SUSTAIN, 15}, {MP_RELEASE, 2},
    {MP_LEVEL, 0.95f}),
  P("Periodic Bass", {MP_PLAY_MODE, PLAY_MONO}, {MP_WAVE, NOISE_SHORT}, {MP_DECAY, 24}, {MP_SUSTAIN, 11}, {MP_RELEASE, 3},
    {MP_SWEEP, 5}, {MP_SWEEP_TIME, 2}),
  P("C64 Chord Arp", {MP_PLAY_MODE, PLAY_CHORD_ARP}, {MP_DUTY, 0.35f}, {MP_ARP_SPEED, 1}, {MP_SUSTAIN, 12}, {MP_RELEASE, 8},
    {MP_PWM_DEPTH, 0.2f}, {MP_PWM_RATE, 1.5f}, {MP_FILTER, FILTER_LP}, {MP_CUTOFF, 0.7f}, {MP_RESONANCE, 0.3f}),
  P("SID Sync Lead", {MP_PLAY_MODE, PLAY_MONO}, {MP_WAVE, SAW}, {MP_MOD, MOD_SYNC}, {MP_MOD_PITCH, 12}, {MP_SUSTAIN, 12},
    {MP_RELEASE, 10}, {MP_GLIDE, 0.06f}, {MP_VIB_DEPTH, 0.3f}, {MP_VIB_DELAY, 20}, {MP_FILTER, FILTER_LP}, {MP_CUTOFF, 0.8f},
    {MP_RESONANCE, 0.4f}, {MP_SWEEP, 7}, {MP_SWEEP_TIME, 8}),
  P("SID Filter Bass", {MP_PLAY_MODE, PLAY_MONO}, {MP_WAVE, SAW}, {MP_DECAY, 18}, {MP_SUSTAIN, 7}, {MP_RELEASE, 4},
    {MP_FILTER, FILTER_LP}, {MP_CUTOFF, 0.3f}, {MP_RESONANCE, 0.65f}, {MP_FILTER_ENV, 0.45f}),
  P("PWM Strings", {MP_DUTY, 0.3f}, {MP_PWM_DEPTH, 0.35f}, {MP_PWM_RATE, 0.8f}, {MP_ATTACK, 8}, {MP_DECAY, 20},
    {MP_SUSTAIN, 12}, {MP_RELEASE, 20}, {MP_FILTER, FILTER_LED}, {MP_VIB_DEPTH, 0.15f}, {MP_VIB_DELAY, 30}),
  P("Game Boy Wave", {MP_WAVE, WAVETABLE}, {MP_WAVETABLE, 1}, {MP_DECAY, 16}, {MP_SUSTAIN, 10}, {MP_RELEASE, 6},
    {MP_VIB_DEPTH, 0.2f}, {MP_VIB_DELAY, 20}, {MP_CRUSH, 0.2f}),
  P("Ring Bell", {MP_DUTY, 0.5f}, {MP_MOD, MOD_RING}, {MP_MOD_PITCH, 6}, {MP_DECAY, 40}, {MP_SUSTAIN, 0}, {MP_RELEASE, 30},
    {MP_VELOCITY, 0.8f}),
  P("Power Fifths", {MP_PLAY_MODE, PLAY_UNISON}, {MP_DUTY, 0.5f}, {MP_ARP, 2}, {MP_ARP_SPEED, 2}, {MP_DETUNE, 15},
    {MP_SUSTAIN, 12}, {MP_RELEASE, 8}),
  P("1-bit Beeper", {MP_PLAY_MODE, PLAY_MONO}, {MP_DUTY, 0.5f}, {MP_SUSTAIN, 15}, {MP_RELEASE, 0}, {MP_BEND_STEPS, 1},
    {MP_CRUSH, 1}, {MP_VELOCITY, 0}),
};

static const Preset RHYTHM_PRESETS[] = {
  P("NES Kit", {RP_KIT, 0}),
  P("C64 Kit", {RP_KIT, 1}, {RP_SNAP, 1.1f}),
  P("Arcade SFX", {RP_KIT, 2}, {RP_CRUSH, 0.2f}, {RP_DECAY, 0.1f}),
  P("Sci-Fi", {RP_KIT, 3}, {RP_SNAP, 1.4f}, {RP_DECAY, 0.2f}),
  P("Beeper Kit", {RP_KIT, 4}, {RP_CRUSH, 1}),
  P("Amiga Crunch", {RP_KIT, 5}, {RP_CRUSH, 0.45f}, {RP_DECAY, 0.15f}),
};

#undef P

static constexpr uint8_t MELODY_PRESET_COUNT = sizeof(MELODY_PRESETS) / sizeof(MELODY_PRESETS[0]);
static constexpr uint8_t RHYTHM_PRESET_COUNT = sizeof(RHYTHM_PRESETS) / sizeof(RHYTHM_PRESETS[0]);

static const char* const MELODY_PRESET_NAMES[] = {
  MELODY_PRESETS[0].name, MELODY_PRESETS[1].name, MELODY_PRESETS[2].name, MELODY_PRESETS[3].name,
  MELODY_PRESETS[4].name, MELODY_PRESETS[5].name, MELODY_PRESETS[6].name, MELODY_PRESETS[7].name,
  MELODY_PRESETS[8].name, MELODY_PRESETS[9].name, MELODY_PRESETS[10].name, MELODY_PRESETS[11].name,
};
static const char* const RHYTHM_PRESET_NAMES[] = {
  RHYTHM_PRESETS[0].name, RHYTHM_PRESETS[1].name, RHYTHM_PRESETS[2].name,
  RHYTHM_PRESETS[3].name, RHYTHM_PRESETS[4].name, RHYTHM_PRESETS[5].name,
};

// A parameter's value in a preset: the default unless the preset sets it.
inline float melodyPresetValue(uint8_t slot, uint8_t param) {
  float v = MELODY_RANGES[param].def;
  if (slot >= MELODY_PRESET_COUNT) return v;
  const Preset& p = MELODY_PRESETS[slot];
  for (const PresetSet& s : p.sets) if (s.param == param) v = s.value;
  return v;
}
inline float rhythmPresetValue(uint8_t slot, uint8_t param) {
  float v = RHYTHM_RANGES[param].def;
  if (slot >= RHYTHM_PRESET_COUNT) return v;
  const Preset& p = RHYTHM_PRESETS[slot];
  for (const PresetSet& s : p.sets) if (s.param == param) v = s.value;
  return v;
}

inline void applyMelodyPreset(Chip& c, uint8_t slot) {
  for (uint8_t i = 0; i < MP_COUNT; ++i) c.setMelodyParam(i, melodyPresetValue(slot, i));
}
inline void applyRhythmPreset(Chip& c, uint8_t slot) {
  for (uint8_t i = 0; i < RP_COUNT; ++i) c.setRhythmParam(i, rhythmPresetValue(slot, i));
}

} // namespace mc::chip
