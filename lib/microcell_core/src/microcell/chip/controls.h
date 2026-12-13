#pragma once
// The chip engines' controls (microcell control protocol v1), shared by every device that carries
// the chip. A device's table takes them whole with MC_CHIP_ENGINE_CONTROLS(melodyScope, rhythmScope),
// so chip_melody answers to NRPN 0x100-0x1FF and chip_rhythm to 0x200-0x2FF on every device: an
// engine's parameter n at its block's 0x10 + n, the order of MelodyParam and RhythmParam. Pinned:
// never renumber or reuse one; add new ones at the end of their block. Moved here from
// devices/chipcell/src/controls.h with its rows unchanged (ChipCell's manifest hash stays a41b57c8).
// Pure.
#include "../controls.h"
#include "chip.h"
#include "presets.h"

namespace mc::chip {

static constexpr uint16_t MELODY_MACROS = 0x100, MELODY_PARAMS = 0x110;
static constexpr uint16_t RHYTHM_MACROS = 0x200, RHYTHM_PARAMS = 0x210;

static const char* const PLAY_MODE_LABELS[] = {"Poly", "Mono", "Chord arp", "Echo", "Unison"};
static const char* const WAVE_LABELS[] = {"Pulse", "Triangle", "Saw", "Wavetable", "Noise", "Metal noise"};
static const char* const WAVETABLE_LABELS[] = {"Sine", "Soft bass", "Organ", "Buzz", "Hollow", "Vox", "Double pulse", "Bell"};
static const char* const MOD_LABELS[] = {"Off", "Ring", "Sync", "XOR"};
static const char* const ARP_LABELS[] = {"Off", "Octave", "Fifth", "Major", "Minor", "Sus4", "Maj7", "Min7"};
static const char* const FILTER_LABELS[] = {"Off", "LED", "Low-pass", "Band-pass", "High-pass"};
static const char* const KIT_LABELS[] = {"NES", "C64", "Arcade", "Sci-Fi", "Beeper", "Amiga crunch"};

// The two engines as a device declares them: chip_melody in bank 1, chip_rhythm in bank 2.
#define MC_CHIP_ENGINE_DECLS \
  {"chip_melody", "Melody", 1, ::mc::chip::MELODY_PRESET_COUNT, ::mc::chip::MELODY_PRESET_NAMES}, \
  {"chip_rhythm", "Rhythm", 2, ::mc::chip::RHYTHM_PRESET_COUNT, ::mc::chip::RHYTHM_PRESET_NAMES}

} // namespace mc::chip

// The rows, each scope a parameter: the macros (performance, not held by presets), then the sound.
#define MC_CHIP_MEL_(MS, name, label, group, type, lo, hi, def, idx, cc, opts, n, unit) \
  {"chip_melody." name, label, group, MS, ::mc::CtlType::type, lo, hi, def, ::mc::chip::MELODY_PARAMS + (idx), cc, ::mc::CTL_PRESET, opts, n, unit}
#define MC_CHIP_RHY_(RS, name, label, group, type, lo, hi, def, idx, cc, opts, n, unit) \
  {"chip_rhythm." name, label, group, RS, ::mc::CtlType::type, lo, hi, def, ::mc::chip::RHYTHM_PARAMS + (idx), cc, ::mc::CTL_PRESET, opts, n, unit}

#define MC_CHIP_ENGINE_CONTROLS(MS, RS) \
  {"chip_melody.tone", "Tone", "Macros", MS, ::mc::CtlType::Float, -1, 1, 0, ::mc::chip::MELODY_MACROS + 0, 74, 0, nullptr, 0, ""}, \
  {"chip_melody.motion", "Motion", "Macros", MS, ::mc::CtlType::Float, 0, 1, 0, ::mc::chip::MELODY_MACROS + 1, 1, 0, nullptr, 0, ""}, \
  MC_CHIP_MEL_(MS, "play_mode", "Play mode", "Voice", Enum, 0, 4, 0, ::mc::chip::MP_PLAY_MODE, ::mc::CTL_NO_CC, ::mc::chip::PLAY_MODE_LABELS, 5, ""), \
  MC_CHIP_MEL_(MS, "wave", "Wave", "Tone", Enum, 0, 5, 0, ::mc::chip::MP_WAVE, ::mc::CTL_NO_CC, ::mc::chip::WAVE_LABELS, 6, ""), \
  MC_CHIP_MEL_(MS, "duty", "Pulse width", "Tone", Float, 0.03f, 0.5f, 0.25f, ::mc::chip::MP_DUTY, ::mc::CTL_NO_CC, nullptr, 0, ""), \
  MC_CHIP_MEL_(MS, "wavetable", "Wavetable", "Tone", Enum, 0, 7, 0, ::mc::chip::MP_WAVETABLE, ::mc::CTL_NO_CC, ::mc::chip::WAVETABLE_LABELS, 8, ""), \
  MC_CHIP_MEL_(MS, "mod", "Ring / sync", "Tone", Enum, 0, 3, 0, ::mc::chip::MP_MOD, ::mc::CTL_NO_CC, ::mc::chip::MOD_LABELS, 4, ""), \
  MC_CHIP_MEL_(MS, "mod_pitch", "Mod pitch", "Tone", Float, -24, 24, 7, ::mc::chip::MP_MOD_PITCH, 70, nullptr, 0, "st"), \
  MC_CHIP_MEL_(MS, "attack", "Attack", "Envelope", Int, 0, 30, 0, ::mc::chip::MP_ATTACK, 73, nullptr, 0, "frames"), \
  MC_CHIP_MEL_(MS, "decay", "Decay", "Envelope", Int, 0, 60, 12, ::mc::chip::MP_DECAY, 75, nullptr, 0, "frames"), \
  MC_CHIP_MEL_(MS, "sustain", "Sustain", "Envelope", Int, 0, 15, 10, ::mc::chip::MP_SUSTAIN, ::mc::CTL_NO_CC, nullptr, 0, ""), \
  MC_CHIP_MEL_(MS, "release", "Release", "Envelope", Int, 0, 60, 6, ::mc::chip::MP_RELEASE, 72, nullptr, 0, "frames"), \
  MC_CHIP_MEL_(MS, "arp", "Arp", "Motion", Enum, 0, 7, 0, ::mc::chip::MP_ARP, ::mc::CTL_NO_CC, ::mc::chip::ARP_LABELS, 8, ""), \
  MC_CHIP_MEL_(MS, "arp_speed", "Arp speed", "Motion", Int, 1, 6, 2, ::mc::chip::MP_ARP_SPEED, ::mc::CTL_NO_CC, nullptr, 0, "frames"), \
  MC_CHIP_MEL_(MS, "sweep", "Sweep", "Motion", Float, -24, 24, 0, ::mc::chip::MP_SWEEP, ::mc::CTL_NO_CC, nullptr, 0, "st"), \
  MC_CHIP_MEL_(MS, "sweep_time", "Sweep time", "Motion", Int, 1, 60, 6, ::mc::chip::MP_SWEEP_TIME, ::mc::CTL_NO_CC, nullptr, 0, "frames"), \
  MC_CHIP_MEL_(MS, "vibrato_depth", "Vibrato", "Motion", Float, 0, 2, 0, ::mc::chip::MP_VIB_DEPTH, ::mc::CTL_NO_CC, nullptr, 0, "st"), \
  MC_CHIP_MEL_(MS, "vibrato_delay", "Vibrato delay", "Motion", Int, 0, 60, 15, ::mc::chip::MP_VIB_DELAY, ::mc::CTL_NO_CC, nullptr, 0, "frames"), \
  MC_CHIP_MEL_(MS, "vibrato_rate", "Vibrato rate", "Motion", Float, 1, 12, 5.5f, ::mc::chip::MP_VIB_RATE, 76, nullptr, 0, "Hz"), \
  MC_CHIP_MEL_(MS, "pwm_depth", "PWM depth", "Motion", Float, 0, 0.45f, 0, ::mc::chip::MP_PWM_DEPTH, ::mc::CTL_NO_CC, nullptr, 0, ""), \
  MC_CHIP_MEL_(MS, "pwm_rate", "PWM rate", "Motion", Float, 0.1f, 8, 1, ::mc::chip::MP_PWM_RATE, ::mc::CTL_NO_CC, nullptr, 0, "Hz"), \
  MC_CHIP_MEL_(MS, "filter", "Filter", "Filter", Enum, 0, 4, 0, ::mc::chip::MP_FILTER, ::mc::CTL_NO_CC, ::mc::chip::FILTER_LABELS, 5, ""), \
  MC_CHIP_MEL_(MS, "cutoff", "Cutoff", "Filter", Float, 0, 1, 0.75f, ::mc::chip::MP_CUTOFF, ::mc::CTL_NO_CC, nullptr, 0, ""), \
  MC_CHIP_MEL_(MS, "resonance", "Resonance", "Filter", Float, 0, 1, 0.2f, ::mc::chip::MP_RESONANCE, 71, nullptr, 0, ""), \
  MC_CHIP_MEL_(MS, "glide", "Glide", "Performance", Float, 0, 0.5f, 0, ::mc::chip::MP_GLIDE, 5, nullptr, 0, "s"), \
  MC_CHIP_MEL_(MS, "bend_range", "Bend range", "Performance", Int, 1, 12, 2, ::mc::chip::MP_BEND_RANGE, ::mc::CTL_NO_CC, nullptr, 0, "st"), \
  MC_CHIP_MEL_(MS, "bend_steps", "Stepped bend", "Performance", Bool, 0, 1, 0, ::mc::chip::MP_BEND_STEPS, ::mc::CTL_NO_CC, nullptr, 0, ""), \
  MC_CHIP_MEL_(MS, "velocity", "Velocity", "Performance", Float, 0, 1, 0.5f, ::mc::chip::MP_VELOCITY, ::mc::CTL_NO_CC, nullptr, 0, ""), \
  MC_CHIP_MEL_(MS, "echo_delay", "Echo delay", "Voice", Int, 1, 30, 9, ::mc::chip::MP_ECHO_DELAY, ::mc::CTL_NO_CC, nullptr, 0, "frames"), \
  MC_CHIP_MEL_(MS, "detune", "Unison detune", "Voice", Float, 0, 50, 12, ::mc::chip::MP_DETUNE, ::mc::CTL_NO_CC, nullptr, 0, "cents"), \
  MC_CHIP_MEL_(MS, "level", "Level", "Voice", Float, 0, 1, 0.8f, ::mc::chip::MP_LEVEL, ::mc::CTL_NO_CC, nullptr, 0, ""), \
  MC_CHIP_MEL_(MS, "filter_env", "Filter envelope", "Filter", Float, -1, 1, 0, ::mc::chip::MP_FILTER_ENV, ::mc::CTL_NO_CC, nullptr, 0, ""), \
  MC_CHIP_MEL_(MS, "crush", "Crush", "Tone", Float, 0, 1, 0, ::mc::chip::MP_CRUSH, ::mc::CTL_NO_CC, nullptr, 0, ""), \
  {"chip_rhythm.punch", "Punch", "Macros", RS, ::mc::CtlType::Float, -1, 1, 0, ::mc::chip::RHYTHM_MACROS + 0, 71, 0, nullptr, 0, ""}, \
  {"chip_rhythm.length", "Length", "Macros", RS, ::mc::CtlType::Float, -1, 1, 0, ::mc::chip::RHYTHM_MACROS + 1, 72, 0, nullptr, 0, ""}, \
  MC_CHIP_RHY_(RS, "kit", "Kit", "Kit", Enum, 0, 5, 0, ::mc::chip::RP_KIT, ::mc::CTL_NO_CC, ::mc::chip::KIT_LABELS, 6, ""), \
  MC_CHIP_RHY_(RS, "pitch", "Pitch", "Kit", Float, -24, 24, 0, ::mc::chip::RP_PITCH, 74, nullptr, 0, "st"), \
  MC_CHIP_RHY_(RS, "decay", "Decay", "Kit", Float, -1, 1, 0, ::mc::chip::RP_DECAY, ::mc::CTL_NO_CC, nullptr, 0, ""), \
  MC_CHIP_RHY_(RS, "snap", "Snap", "Kit", Float, 0, 2, 1, ::mc::chip::RP_SNAP, ::mc::CTL_NO_CC, nullptr, 0, ""), \
  MC_CHIP_RHY_(RS, "noise_color", "Noise colour", "Kit", Float, -1, 1, 0, ::mc::chip::RP_NOISE_COLOR, ::mc::CTL_NO_CC, nullptr, 0, ""), \
  MC_CHIP_RHY_(RS, "tone_noise", "Tone vs noise", "Kit", Float, 0, 1, 0.5f, ::mc::chip::RP_TONE_NOISE, ::mc::CTL_NO_CC, nullptr, 0, ""), \
  MC_CHIP_RHY_(RS, "crush", "Crush", "Kit", Float, 0, 1, 0, ::mc::chip::RP_CRUSH, ::mc::CTL_NO_CC, nullptr, 0, ""), \
  MC_CHIP_RHY_(RS, "level", "Level", "Kit", Float, 0, 1, 0.9f, ::mc::chip::RP_LEVEL, ::mc::CTL_NO_CC, nullptr, 0, "")
