#pragma once
// ChipCell's controls, declared once (microcell control protocol v1). The manifest, the NRPN each
// control answers to, /api/params, the web page and what a snapshot holds all come from this table.
// NRPN numbers are pinned: never renumber or reuse one; add new ones at the end of their block
// (device 0x000-0x0FF, chip_melody 0x100-0x1FF, chip_rhythm 0x200-0x2FF). An engine's parameter
// n answers to its block's 0x10 + n, the order of mc::chip::MelodyParam and RhythmParam.
// Pure: the native tests and the demo renderer include it.
#include <microcell/chip/chip.h>
#include <microcell/controls.h>

#include "presets.h"

#ifndef AUDIO_PIN_A
#define AUDIO_PIN_A 4
#endif
#ifndef AUDIO_PIN_B
#define AUDIO_PIN_B 5
#endif
#ifndef MIDI_RX_PIN
#define MIDI_RX_PIN 11
#endif
#ifndef MIDI_TX_PIN
#define MIDI_TX_PIN 12
#endif

namespace chipcell {

using mc::CtlType;
using mc::CTL_NO_CC;
using mc::CTL_PERSIST;
using mc::CTL_PRESET;
using mc::CTL_REBOOT;

enum Scope : uint8_t { DEVICE = 0, MELODY = 1, RHYTHM = 2 };

static constexpr uint16_t MELODY_MACROS = 0x100, MELODY_PARAMS = 0x110;
static constexpr uint16_t RHYTHM_MACROS = 0x200, RHYTHM_PARAMS = 0x210;

enum DeviceNrpn : uint16_t {
  N_OUTPUT = 0x001, N_VOLUME = 0x002,
  N_FRAME_CLOCK = 0x010, N_CRUSH_BITS = 0x011, N_CRUSH_HOLD = 0x012, N_MELODY_VOICES = 0x013, N_STEAL = 0x014,
  N_MGMT_CHANNEL = 0x020, N_MELODY_CHANNEL = 0x021, N_RHYTHM_CHANNEL = 0x022, N_THRU = 0x023,
  N_PANIC = 0x030,
  N_PIN_A = 0x0F0, N_PIN_B = 0x0F1, N_RX_PIN = 0x0F2, N_TX_PIN = 0x0F3,
};

static const char* const OUTPUTS[] = {"Line out", "Piezo", "Piezo bridged"};
static const char* const FRAME_CLOCKS[] = {"60 Hz (NTSC)", "50 Hz (PAL)", "MIDI clock"};
static const char* const STEALS[] = {"Own voices only", "Borrow last melody voice", "Borrow quietest"};
static const char* const MGMT_CHANNELS[] = {"Off", "1", "2", "3", "4", "5", "6", "7", "8", "9", "10", "11", "12", "13", "14", "15", "16"};
static const char* const PLAY_MODES[] = {"Poly", "Mono", "Chord arp", "Echo", "Unison"};
static const char* const WAVES[] = {"Pulse", "Triangle", "Saw", "Wavetable", "Noise", "Metal noise"};
static const char* const WAVETABLES[] = {"Sine", "Soft bass", "Organ", "Buzz", "Hollow", "Vox", "Double pulse", "Bell"};
static const char* const MODS[] = {"Off", "Ring", "Sync", "XOR"};
static const char* const ARPS[] = {"Off", "Octave", "Fifth", "Major", "Minor", "Sus4", "Maj7", "Min7"};
static const char* const FILTERS[] = {"Off", "LED", "Low-pass", "Band-pass", "High-pass"};
static const char* const KITS[] = {"NES", "C64", "Arcade", "Sci-Fi", "Beeper", "Amiga crunch"};

#define MEL(name, label, group, type, lo, hi, def, idx, cc, opts, n, unit) \
  {"chip_melody." name, label, group, MELODY, CtlType::type, lo, hi, def, MELODY_PARAMS + (idx), cc, CTL_PRESET, opts, n, unit}
#define RHY(name, label, group, type, lo, hi, def, idx, cc, opts, n, unit) \
  {"chip_rhythm." name, label, group, RHYTHM, CtlType::type, lo, hi, def, RHYTHM_PARAMS + (idx), cc, CTL_PRESET, opts, n, unit}

static const mc::Control CONTROLS[] = {
  // output
  {"out.mode", "Output", "Output", DEVICE, CtlType::Enum, 0, 2, 0, N_OUTPUT, CTL_NO_CC, CTL_PERSIST, OUTPUTS, 3, ""},
  {"out.volume", "Volume", "Output", DEVICE, CtlType::Float, 0, 1, 0.7f, N_VOLUME, 7, CTL_PERSIST, nullptr, 0, ""},
  // the chip
  {"chip.frame_clock", "Frame clock", "Chip", DEVICE, CtlType::Enum, 0, 2, 0, N_FRAME_CLOCK, CTL_NO_CC, CTL_PERSIST, FRAME_CLOCKS, 3, ""},
  {"chip.crush_bits", "Crush bits", "Chip", DEVICE, CtlType::Int, 1, 16, 16, N_CRUSH_BITS, CTL_NO_CC, CTL_PERSIST, nullptr, 0, "bits"},
  {"chip.crush_hold", "Crush rate", "Chip", DEVICE, CtlType::Int, 1, 8, 1, N_CRUSH_HOLD, CTL_NO_CC, CTL_PERSIST, nullptr, 0, "x"},
  {"chip.melody_voices", "Melody voices", "Chip", DEVICE, CtlType::Int, 1, 4, 3, N_MELODY_VOICES, CTL_NO_CC, CTL_PERSIST, nullptr, 0, ""},
  {"chip.steal", "Rhythm steals", "Chip", DEVICE, CtlType::Enum, 0, 2, 1, N_STEAL, CTL_NO_CC, CTL_PERSIST, STEALS, 3, ""},
  // MIDI
  {"midi.management_channel", "Management channel", "MIDI", DEVICE, CtlType::Enum, 0, 16, 0, N_MGMT_CHANNEL, CTL_NO_CC, CTL_PERSIST, MGMT_CHANNELS, 17, ""},
  {"midi.melody_channel", "Melody channel", "MIDI", DEVICE, CtlType::Int, 1, 16, 1, N_MELODY_CHANNEL, CTL_NO_CC, CTL_PERSIST, nullptr, 0, ""},
  {"midi.rhythm_channel", "Rhythm channel", "MIDI", DEVICE, CtlType::Int, 1, 16, 10, N_RHYTHM_CHANNEL, CTL_NO_CC, CTL_PERSIST, nullptr, 0, ""},
  {"midi.thru", "DIN thru", "MIDI", DEVICE, CtlType::Bool, 0, 1, 1, N_THRU, CTL_NO_CC, CTL_PERSIST, nullptr, 0, ""},
  {"play.panic", "All sound off", "Play", DEVICE, CtlType::Trigger, 0, 1, 0, N_PANIC, CTL_NO_CC, 0, nullptr, 0, ""},
  // hardware: set from the web page only, applied after a restart
  {"hw.audio_pin_a", "Audio pin A", "Hardware", DEVICE, CtlType::Int, 0, 48, AUDIO_PIN_A, N_PIN_A, CTL_NO_CC, CTL_PERSIST | CTL_REBOOT, nullptr, 0, ""},
  {"hw.audio_pin_b", "Audio pin B (bridged)", "Hardware", DEVICE, CtlType::Int, 0, 48, AUDIO_PIN_B, N_PIN_B, CTL_NO_CC, CTL_PERSIST | CTL_REBOOT, nullptr, 0, ""},
  {"hw.midi_rx_pin", "MIDI RX pin", "Hardware", DEVICE, CtlType::Int, 0, 48, MIDI_RX_PIN, N_RX_PIN, CTL_NO_CC, CTL_PERSIST | CTL_REBOOT, nullptr, 0, ""},
  {"hw.midi_tx_pin", "MIDI TX pin", "Hardware", DEVICE, CtlType::Int, 0, 48, MIDI_TX_PIN, N_TX_PIN, CTL_NO_CC, CTL_PERSIST | CTL_REBOOT, nullptr, 0, ""},

  // chip_melody: the performance macros (not held by presets), then the sound
  {"chip_melody.tone", "Tone", "Macros", MELODY, CtlType::Float, -1, 1, 0, MELODY_MACROS + 0, 74, 0, nullptr, 0, ""},
  {"chip_melody.motion", "Motion", "Macros", MELODY, CtlType::Float, 0, 1, 0, MELODY_MACROS + 1, 1, 0, nullptr, 0, ""},
  MEL("play_mode", "Play mode", "Voice", Enum, 0, 4, 0, mc::chip::MP_PLAY_MODE, CTL_NO_CC, PLAY_MODES, 5, ""),
  MEL("wave", "Wave", "Tone", Enum, 0, 5, 0, mc::chip::MP_WAVE, CTL_NO_CC, WAVES, 6, ""),
  MEL("duty", "Pulse width", "Tone", Float, 0.03f, 0.5f, 0.25f, mc::chip::MP_DUTY, CTL_NO_CC, nullptr, 0, ""),
  MEL("wavetable", "Wavetable", "Tone", Enum, 0, 7, 0, mc::chip::MP_WAVETABLE, CTL_NO_CC, WAVETABLES, 8, ""),
  MEL("mod", "Ring / sync", "Tone", Enum, 0, 3, 0, mc::chip::MP_MOD, CTL_NO_CC, MODS, 4, ""),
  MEL("mod_pitch", "Mod pitch", "Tone", Float, -24, 24, 7, mc::chip::MP_MOD_PITCH, 70, nullptr, 0, "st"),
  MEL("attack", "Attack", "Envelope", Int, 0, 30, 0, mc::chip::MP_ATTACK, 73, nullptr, 0, "frames"),
  MEL("decay", "Decay", "Envelope", Int, 0, 60, 12, mc::chip::MP_DECAY, 75, nullptr, 0, "frames"),
  MEL("sustain", "Sustain", "Envelope", Int, 0, 15, 10, mc::chip::MP_SUSTAIN, CTL_NO_CC, nullptr, 0, ""),
  MEL("release", "Release", "Envelope", Int, 0, 60, 6, mc::chip::MP_RELEASE, 72, nullptr, 0, "frames"),
  MEL("arp", "Arp", "Motion", Enum, 0, 7, 0, mc::chip::MP_ARP, CTL_NO_CC, ARPS, 8, ""),
  MEL("arp_speed", "Arp speed", "Motion", Int, 1, 6, 2, mc::chip::MP_ARP_SPEED, CTL_NO_CC, nullptr, 0, "frames"),
  MEL("sweep", "Sweep", "Motion", Float, -24, 24, 0, mc::chip::MP_SWEEP, CTL_NO_CC, nullptr, 0, "st"),
  MEL("sweep_time", "Sweep time", "Motion", Int, 1, 60, 6, mc::chip::MP_SWEEP_TIME, CTL_NO_CC, nullptr, 0, "frames"),
  MEL("vibrato_depth", "Vibrato", "Motion", Float, 0, 2, 0, mc::chip::MP_VIB_DEPTH, CTL_NO_CC, nullptr, 0, "st"),
  MEL("vibrato_delay", "Vibrato delay", "Motion", Int, 0, 60, 15, mc::chip::MP_VIB_DELAY, CTL_NO_CC, nullptr, 0, "frames"),
  MEL("vibrato_rate", "Vibrato rate", "Motion", Float, 1, 12, 5.5f, mc::chip::MP_VIB_RATE, 76, nullptr, 0, "Hz"),
  MEL("pwm_depth", "PWM depth", "Motion", Float, 0, 0.45f, 0, mc::chip::MP_PWM_DEPTH, CTL_NO_CC, nullptr, 0, ""),
  MEL("pwm_rate", "PWM rate", "Motion", Float, 0.1f, 8, 1, mc::chip::MP_PWM_RATE, CTL_NO_CC, nullptr, 0, "Hz"),
  MEL("filter", "Filter", "Filter", Enum, 0, 4, 0, mc::chip::MP_FILTER, CTL_NO_CC, FILTERS, 5, ""),
  MEL("cutoff", "Cutoff", "Filter", Float, 0, 1, 0.75f, mc::chip::MP_CUTOFF, CTL_NO_CC, nullptr, 0, ""),
  MEL("resonance", "Resonance", "Filter", Float, 0, 1, 0.2f, mc::chip::MP_RESONANCE, 71, nullptr, 0, ""),
  MEL("glide", "Glide", "Performance", Float, 0, 0.5f, 0, mc::chip::MP_GLIDE, 5, nullptr, 0, "s"),
  MEL("bend_range", "Bend range", "Performance", Int, 1, 12, 2, mc::chip::MP_BEND_RANGE, CTL_NO_CC, nullptr, 0, "st"),
  MEL("bend_steps", "Stepped bend", "Performance", Bool, 0, 1, 0, mc::chip::MP_BEND_STEPS, CTL_NO_CC, nullptr, 0, ""),
  MEL("velocity", "Velocity", "Performance", Float, 0, 1, 0.5f, mc::chip::MP_VELOCITY, CTL_NO_CC, nullptr, 0, ""),
  MEL("echo_delay", "Echo delay", "Voice", Int, 1, 30, 9, mc::chip::MP_ECHO_DELAY, CTL_NO_CC, nullptr, 0, "frames"),
  MEL("detune", "Unison detune", "Voice", Float, 0, 50, 12, mc::chip::MP_DETUNE, CTL_NO_CC, nullptr, 0, "cents"),
  MEL("level", "Level", "Voice", Float, 0, 1, 0.8f, mc::chip::MP_LEVEL, CTL_NO_CC, nullptr, 0, ""),
  MEL("filter_env", "Filter envelope", "Filter", Float, -1, 1, 0, mc::chip::MP_FILTER_ENV, CTL_NO_CC, nullptr, 0, ""),
  MEL("crush", "Crush", "Tone", Float, 0, 1, 0, mc::chip::MP_CRUSH, CTL_NO_CC, nullptr, 0, ""),

  // chip_rhythm: the macros, then the kit
  {"chip_rhythm.punch", "Punch", "Macros", RHYTHM, CtlType::Float, -1, 1, 0, RHYTHM_MACROS + 0, 71, 0, nullptr, 0, ""},
  {"chip_rhythm.length", "Length", "Macros", RHYTHM, CtlType::Float, -1, 1, 0, RHYTHM_MACROS + 1, 72, 0, nullptr, 0, ""},
  RHY("kit", "Kit", "Kit", Enum, 0, 5, 0, mc::chip::RP_KIT, CTL_NO_CC, KITS, 6, ""),
  RHY("pitch", "Pitch", "Kit", Float, -24, 24, 0, mc::chip::RP_PITCH, 74, nullptr, 0, "st"),
  RHY("decay", "Decay", "Kit", Float, -1, 1, 0, mc::chip::RP_DECAY, CTL_NO_CC, nullptr, 0, ""),
  RHY("snap", "Snap", "Kit", Float, 0, 2, 1, mc::chip::RP_SNAP, CTL_NO_CC, nullptr, 0, ""),
  RHY("noise_color", "Noise colour", "Kit", Float, -1, 1, 0, mc::chip::RP_NOISE_COLOR, CTL_NO_CC, nullptr, 0, ""),
  RHY("tone_noise", "Tone vs noise", "Kit", Float, 0, 1, 0.5f, mc::chip::RP_TONE_NOISE, CTL_NO_CC, nullptr, 0, ""),
  RHY("crush", "Crush", "Kit", Float, 0, 1, 0, mc::chip::RP_CRUSH, CTL_NO_CC, nullptr, 0, ""),
  RHY("level", "Level", "Kit", Float, 0, 1, 0.9f, mc::chip::RP_LEVEL, CTL_NO_CC, nullptr, 0, ""),
};

#undef MEL
#undef RHY

static constexpr uint16_t CONTROL_COUNT = sizeof(CONTROLS) / sizeof(CONTROLS[0]);

static const mc::EngineDecl ENGINES[] = {
  {"chip_melody", "Melody", 1, MELODY_PRESET_COUNT, MELODY_PRESET_NAMES},
  {"chip_rhythm", "Rhythm", 2, RHYTHM_PRESET_COUNT, RHYTHM_PRESET_NAMES},
};

#ifndef CHIPCELL_VERSION
#define CHIPCELL_VERSION "0.1.0"
#endif

static constexpr uint8_t SNAPSHOTS = 8;

// Identity model 2 in the microcell family (ChromaField is 1). Bank 0: eight snapshots of both
// engines' preset controls.
static const mc::DeviceDecl CHIPCELL = {
  "chipcell", "ChipCell", CHIPCELL_VERSION, 0x02,
  CONTROLS, CONTROL_COUNT, ENGINES, 2, {0, SNAPSHOTS, true},
};

} // namespace chipcell
