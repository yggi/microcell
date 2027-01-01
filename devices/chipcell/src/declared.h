#pragma once
// Written from devices/chipcell/device.yaml by tools/declare (npm run write); never edit by hand.
// ChipCell's pins, controls and identity. Pure.
#include <microcell/controls.h>

// The first board's (s3-devkitc); platformio.ini says each board's own.
#ifndef AUDIO_A_PIN
#define AUDIO_A_PIN 4
#endif
#ifndef AUDIO_B_PIN
#define AUDIO_B_PIN 5
#endif
#ifndef MIDI_RX_PIN
#define MIDI_RX_PIN 11
#endif
#ifndef MIDI_TX_PIN
#define MIDI_TX_PIN 12
#endif
#ifndef CHIPCELL_VERSION
#define CHIPCELL_VERSION "0.1.0"  // a release sets it (docs/releases.md)
#endif

namespace chipcell {

enum Scope : uint8_t { DEVICE = 0, MELODY = 1, RHYTHM = 2 };

// The device's own controls by their addresses, pinned: never renumbered or used again.
enum DeviceNrpn : uint16_t {
  N_OUT_MODE = 0x001,
  N_OUT_VOLUME = 0x002,
  N_CHIP_FRAME_CLOCK = 0x010,
  N_CHIP_CRUSH_BITS = 0x011,
  N_CHIP_CRUSH_HOLD = 0x012,
  N_CHIP_MELODY_VOICES = 0x013,
  N_CHIP_STEAL = 0x014,
  N_MIDI_MANAGEMENT_CHANNEL = 0x020,
  N_MIDI_MELODY_CHANNEL = 0x021,
  N_MIDI_RHYTHM_CHANNEL = 0x022,
  N_MIDI_THRU = 0x023,
  N_PLAY_PANIC = 0x030,
  N_HW_AUDIO_PIN_A = 0x0F0,
  N_HW_AUDIO_PIN_B = 0x0F1,
  N_HW_MIDI_RX_PIN = 0x0F2,
  N_HW_MIDI_TX_PIN = 0x0F3,
};

static const char* const OPT_OUT_MODE[] = {"Line out", "Piezo", "Piezo bridged"};
static const char* const OPT_CHIP_FRAME_CLOCK[] = {"60 Hz (NTSC)", "50 Hz (PAL)", "MIDI clock"};
static const char* const OPT_CHIP_STEAL[] = {"Own voices only", "Borrow last melody voice", "Borrow quietest"};
static const char* const OPT_MIDI_MANAGEMENT_CHANNEL[] = {"Off", "1", "2", "3", "4", "5", "6", "7", "8", "9", "10", "11", "12", "13", "14", "15", "16"};
static const char* const OPT_CHIP_MELODY_PLAY_MODE[] = {"Poly", "Mono", "Chord arp", "Echo", "Unison"};
static const char* const OPT_CHIP_MELODY_WAVE[] = {"Pulse", "Triangle", "Saw", "Wavetable", "Noise", "Metal noise"};
static const char* const OPT_CHIP_MELODY_WAVETABLE[] = {"Sine", "Soft bass", "Organ", "Buzz", "Hollow", "Vox", "Double pulse", "Bell"};
static const char* const OPT_CHIP_MELODY_MOD[] = {"Off", "Ring", "Sync", "XOR"};
static const char* const OPT_CHIP_MELODY_ARP[] = {"Off", "Octave", "Fifth", "Major", "Minor", "Sus4", "Maj7", "Min7"};
static const char* const OPT_CHIP_MELODY_FILTER[] = {"Off", "LED", "Low-pass", "Band-pass", "High-pass"};
static const char* const OPT_CHIP_RHYTHM_KIT[] = {"NES", "C64", "Arcade", "Sci-Fi", "Beeper", "Amiga crunch"};

static const mc::Control CONTROLS[] = {
  {"out.mode", "Output", "Output", DEVICE, mc::CtlType::Enum, 0, 2, 0, N_OUT_MODE, mc::CTL_NO_CC, mc::CTL_PERSIST, OPT_OUT_MODE, 3, ""},
  {"out.volume", "Volume", "Output", DEVICE, mc::CtlType::Float, 0, 1, 0.7f, N_OUT_VOLUME, 7, mc::CTL_PERSIST, nullptr, 0, ""},
  {"chip.frame_clock", "Frame clock", "Chip", DEVICE, mc::CtlType::Enum, 0, 2, 0, N_CHIP_FRAME_CLOCK, mc::CTL_NO_CC, mc::CTL_PERSIST, OPT_CHIP_FRAME_CLOCK, 3, ""},
  {"chip.crush_bits", "Crush bits", "Chip", DEVICE, mc::CtlType::Int, 1, 16, 16, N_CHIP_CRUSH_BITS, mc::CTL_NO_CC, mc::CTL_PERSIST, nullptr, 0, "bits"},
  {"chip.crush_hold", "Crush rate", "Chip", DEVICE, mc::CtlType::Int, 1, 8, 1, N_CHIP_CRUSH_HOLD, mc::CTL_NO_CC, mc::CTL_PERSIST, nullptr, 0, "x"},
  {"chip.melody_voices", "Melody voices", "Chip", DEVICE, mc::CtlType::Int, 1, 4, 3, N_CHIP_MELODY_VOICES, mc::CTL_NO_CC, mc::CTL_PERSIST, nullptr, 0, ""},
  {"chip.steal", "Rhythm steals", "Chip", DEVICE, mc::CtlType::Enum, 0, 2, 1, N_CHIP_STEAL, mc::CTL_NO_CC, mc::CTL_PERSIST, OPT_CHIP_STEAL, 3, ""},
  {"midi.management_channel", "Management channel", "MIDI", DEVICE, mc::CtlType::Enum, 0, 16, 0, N_MIDI_MANAGEMENT_CHANNEL, mc::CTL_NO_CC, mc::CTL_PERSIST, OPT_MIDI_MANAGEMENT_CHANNEL, 17, ""},
  {"midi.melody_channel", "Melody channel", "MIDI", DEVICE, mc::CtlType::Int, 1, 16, 1, N_MIDI_MELODY_CHANNEL, mc::CTL_NO_CC, mc::CTL_PERSIST, nullptr, 0, ""},
  {"midi.rhythm_channel", "Rhythm channel", "MIDI", DEVICE, mc::CtlType::Int, 1, 16, 10, N_MIDI_RHYTHM_CHANNEL, mc::CTL_NO_CC, mc::CTL_PERSIST, nullptr, 0, ""},
  {"midi.thru", "DIN thru", "MIDI", DEVICE, mc::CtlType::Bool, 0, 1, 1, N_MIDI_THRU, mc::CTL_NO_CC, mc::CTL_PERSIST, nullptr, 0, ""},
  {"play.panic", "All sound off", "Play", DEVICE, mc::CtlType::Trigger, 0, 1, 0, N_PLAY_PANIC, mc::CTL_NO_CC, 0, nullptr, 0, ""},
  {"hw.audio_pin_a", "Audio pin A", "Hardware", DEVICE, mc::CtlType::Int, 0, 48, AUDIO_A_PIN, N_HW_AUDIO_PIN_A, mc::CTL_NO_CC, mc::CTL_PERSIST | mc::CTL_REBOOT, nullptr, 0, ""},
  {"hw.audio_pin_b", "Audio pin B (bridged)", "Hardware", DEVICE, mc::CtlType::Int, 0, 48, AUDIO_B_PIN, N_HW_AUDIO_PIN_B, mc::CTL_NO_CC, mc::CTL_PERSIST | mc::CTL_REBOOT, nullptr, 0, ""},
  {"hw.midi_rx_pin", "MIDI RX pin", "Hardware", DEVICE, mc::CtlType::Int, 0, 48, MIDI_RX_PIN, N_HW_MIDI_RX_PIN, mc::CTL_NO_CC, mc::CTL_PERSIST | mc::CTL_REBOOT, nullptr, 0, ""},
  {"hw.midi_tx_pin", "MIDI TX pin", "Hardware", DEVICE, mc::CtlType::Int, 0, 48, MIDI_TX_PIN, N_HW_MIDI_TX_PIN, mc::CTL_NO_CC, mc::CTL_PERSIST | mc::CTL_REBOOT, nullptr, 0, ""},
  {"chip_melody.tone", "Tone", "Macros", MELODY, mc::CtlType::Float, -1, 1, 0, 0x100, 74, 0, nullptr, 0, ""},
  {"chip_melody.motion", "Motion", "Macros", MELODY, mc::CtlType::Float, 0, 1, 0, 0x101, 1, 0, nullptr, 0, ""},
  {"chip_melody.play_mode", "Play mode", "Voice", MELODY, mc::CtlType::Enum, 0, 4, 0, 0x110, mc::CTL_NO_CC, mc::CTL_PRESET, OPT_CHIP_MELODY_PLAY_MODE, 5, ""},
  {"chip_melody.wave", "Wave", "Tone", MELODY, mc::CtlType::Enum, 0, 5, 0, 0x111, mc::CTL_NO_CC, mc::CTL_PRESET, OPT_CHIP_MELODY_WAVE, 6, ""},
  {"chip_melody.duty", "Pulse width", "Tone", MELODY, mc::CtlType::Float, 0.03f, 0.5f, 0.25f, 0x112, mc::CTL_NO_CC, mc::CTL_PRESET, nullptr, 0, ""},
  {"chip_melody.wavetable", "Wavetable", "Tone", MELODY, mc::CtlType::Enum, 0, 7, 0, 0x113, mc::CTL_NO_CC, mc::CTL_PRESET, OPT_CHIP_MELODY_WAVETABLE, 8, ""},
  {"chip_melody.mod", "Ring / sync", "Tone", MELODY, mc::CtlType::Enum, 0, 3, 0, 0x114, mc::CTL_NO_CC, mc::CTL_PRESET, OPT_CHIP_MELODY_MOD, 4, ""},
  {"chip_melody.mod_pitch", "Mod pitch", "Tone", MELODY, mc::CtlType::Float, -24, 24, 7, 0x115, 70, mc::CTL_PRESET, nullptr, 0, "st"},
  {"chip_melody.attack", "Attack", "Envelope", MELODY, mc::CtlType::Int, 0, 30, 0, 0x116, 73, mc::CTL_PRESET, nullptr, 0, "frames"},
  {"chip_melody.decay", "Decay", "Envelope", MELODY, mc::CtlType::Int, 0, 60, 12, 0x117, 75, mc::CTL_PRESET, nullptr, 0, "frames"},
  {"chip_melody.sustain", "Sustain", "Envelope", MELODY, mc::CtlType::Int, 0, 15, 10, 0x118, mc::CTL_NO_CC, mc::CTL_PRESET, nullptr, 0, ""},
  {"chip_melody.release", "Release", "Envelope", MELODY, mc::CtlType::Int, 0, 60, 6, 0x119, 72, mc::CTL_PRESET, nullptr, 0, "frames"},
  {"chip_melody.arp", "Arp", "Motion", MELODY, mc::CtlType::Enum, 0, 7, 0, 0x11A, mc::CTL_NO_CC, mc::CTL_PRESET, OPT_CHIP_MELODY_ARP, 8, ""},
  {"chip_melody.arp_speed", "Arp speed", "Motion", MELODY, mc::CtlType::Int, 1, 6, 2, 0x11B, mc::CTL_NO_CC, mc::CTL_PRESET, nullptr, 0, "frames"},
  {"chip_melody.sweep", "Sweep", "Motion", MELODY, mc::CtlType::Float, -24, 24, 0, 0x11C, mc::CTL_NO_CC, mc::CTL_PRESET, nullptr, 0, "st"},
  {"chip_melody.sweep_time", "Sweep time", "Motion", MELODY, mc::CtlType::Int, 1, 60, 6, 0x11D, mc::CTL_NO_CC, mc::CTL_PRESET, nullptr, 0, "frames"},
  {"chip_melody.vibrato_depth", "Vibrato", "Motion", MELODY, mc::CtlType::Float, 0, 2, 0, 0x11E, mc::CTL_NO_CC, mc::CTL_PRESET, nullptr, 0, "st"},
  {"chip_melody.vibrato_delay", "Vibrato delay", "Motion", MELODY, mc::CtlType::Int, 0, 60, 15, 0x11F, mc::CTL_NO_CC, mc::CTL_PRESET, nullptr, 0, "frames"},
  {"chip_melody.vibrato_rate", "Vibrato rate", "Motion", MELODY, mc::CtlType::Float, 1, 12, 5.5f, 0x120, 76, mc::CTL_PRESET, nullptr, 0, "Hz"},
  {"chip_melody.pwm_depth", "PWM depth", "Motion", MELODY, mc::CtlType::Float, 0, 0.45f, 0, 0x121, mc::CTL_NO_CC, mc::CTL_PRESET, nullptr, 0, ""},
  {"chip_melody.pwm_rate", "PWM rate", "Motion", MELODY, mc::CtlType::Float, 0.1f, 8, 1, 0x122, mc::CTL_NO_CC, mc::CTL_PRESET, nullptr, 0, "Hz"},
  {"chip_melody.filter", "Filter", "Filter", MELODY, mc::CtlType::Enum, 0, 4, 0, 0x123, mc::CTL_NO_CC, mc::CTL_PRESET, OPT_CHIP_MELODY_FILTER, 5, ""},
  {"chip_melody.cutoff", "Cutoff", "Filter", MELODY, mc::CtlType::Float, 0, 1, 0.75f, 0x124, mc::CTL_NO_CC, mc::CTL_PRESET, nullptr, 0, ""},
  {"chip_melody.resonance", "Resonance", "Filter", MELODY, mc::CtlType::Float, 0, 1, 0.2f, 0x125, 71, mc::CTL_PRESET, nullptr, 0, ""},
  {"chip_melody.glide", "Glide", "Performance", MELODY, mc::CtlType::Float, 0, 0.5f, 0, 0x126, 5, mc::CTL_PRESET, nullptr, 0, "s"},
  {"chip_melody.bend_range", "Bend range", "Performance", MELODY, mc::CtlType::Int, 1, 12, 2, 0x127, mc::CTL_NO_CC, mc::CTL_PRESET, nullptr, 0, "st"},
  {"chip_melody.bend_steps", "Stepped bend", "Performance", MELODY, mc::CtlType::Bool, 0, 1, 0, 0x128, mc::CTL_NO_CC, mc::CTL_PRESET, nullptr, 0, ""},
  {"chip_melody.velocity", "Velocity", "Performance", MELODY, mc::CtlType::Float, 0, 1, 0.5f, 0x129, mc::CTL_NO_CC, mc::CTL_PRESET, nullptr, 0, ""},
  {"chip_melody.echo_delay", "Echo delay", "Voice", MELODY, mc::CtlType::Int, 1, 30, 9, 0x12A, mc::CTL_NO_CC, mc::CTL_PRESET, nullptr, 0, "frames"},
  {"chip_melody.detune", "Unison detune", "Voice", MELODY, mc::CtlType::Float, 0, 50, 12, 0x12B, mc::CTL_NO_CC, mc::CTL_PRESET, nullptr, 0, "cents"},
  {"chip_melody.level", "Level", "Voice", MELODY, mc::CtlType::Float, 0, 1, 0.8f, 0x12C, mc::CTL_NO_CC, mc::CTL_PRESET, nullptr, 0, ""},
  {"chip_melody.filter_env", "Filter envelope", "Filter", MELODY, mc::CtlType::Float, -1, 1, 0, 0x12D, mc::CTL_NO_CC, mc::CTL_PRESET, nullptr, 0, ""},
  {"chip_melody.crush", "Crush", "Tone", MELODY, mc::CtlType::Float, 0, 1, 0, 0x12E, mc::CTL_NO_CC, mc::CTL_PRESET, nullptr, 0, ""},
  {"chip_rhythm.punch", "Punch", "Macros", RHYTHM, mc::CtlType::Float, -1, 1, 0, 0x200, 71, 0, nullptr, 0, ""},
  {"chip_rhythm.length", "Length", "Macros", RHYTHM, mc::CtlType::Float, -1, 1, 0, 0x201, 72, 0, nullptr, 0, ""},
  {"chip_rhythm.kit", "Kit", "Kit", RHYTHM, mc::CtlType::Enum, 0, 5, 0, 0x210, mc::CTL_NO_CC, mc::CTL_PRESET, OPT_CHIP_RHYTHM_KIT, 6, ""},
  {"chip_rhythm.pitch", "Pitch", "Kit", RHYTHM, mc::CtlType::Float, -24, 24, 0, 0x211, 74, mc::CTL_PRESET, nullptr, 0, "st"},
  {"chip_rhythm.decay", "Decay", "Kit", RHYTHM, mc::CtlType::Float, -1, 1, 0, 0x212, mc::CTL_NO_CC, mc::CTL_PRESET, nullptr, 0, ""},
  {"chip_rhythm.snap", "Snap", "Kit", RHYTHM, mc::CtlType::Float, 0, 2, 1, 0x213, mc::CTL_NO_CC, mc::CTL_PRESET, nullptr, 0, ""},
  {"chip_rhythm.noise_color", "Noise colour", "Kit", RHYTHM, mc::CtlType::Float, -1, 1, 0, 0x214, mc::CTL_NO_CC, mc::CTL_PRESET, nullptr, 0, ""},
  {"chip_rhythm.tone_noise", "Tone vs noise", "Kit", RHYTHM, mc::CtlType::Float, 0, 1, 0.5f, 0x215, mc::CTL_NO_CC, mc::CTL_PRESET, nullptr, 0, ""},
  {"chip_rhythm.crush", "Crush", "Kit", RHYTHM, mc::CtlType::Float, 0, 1, 0, 0x216, mc::CTL_NO_CC, mc::CTL_PRESET, nullptr, 0, ""},
  {"chip_rhythm.level", "Level", "Kit", RHYTHM, mc::CtlType::Float, 0, 1, 0.9f, 0x217, mc::CTL_NO_CC, mc::CTL_PRESET, nullptr, 0, ""},
};
static constexpr uint16_t CONTROL_COUNT = sizeof(CONTROLS) / sizeof(CONTROLS[0]);

static const char* const FACTORY_CHIP_MELODY[] = {"NES Lead", "Square Echo", "Triangle Bass", "Periodic Bass", "C64 Chord Arp", "SID Sync Lead", "SID Filter Bass", "PWM Strings", "Game Boy Wave", "Ring Bell", "Power Fifths", "1-bit Beeper"};
static const char* const FACTORY_CHIP_RHYTHM[] = {"NES Kit", "C64 Kit", "Arcade SFX", "Sci-Fi", "Beeper Kit", "Amiga Crunch"};
static const mc::EngineDecl ENGINES[] = {
  {"chip_melody", "Melody", 1, 12, FACTORY_CHIP_MELODY},
  {"chip_rhythm", "Rhythm", 2, 6, FACTORY_CHIP_RHYTHM},
};

static constexpr uint8_t SNAPSHOTS = 8;

static const mc::DeviceDecl CHIPCELL = {
  "chipcell", "ChipCell", CHIPCELL_VERSION, 2,
  CONTROLS, CONTROL_COUNT, ENGINES, 2, {0, SNAPSHOTS, true},
};

}  // namespace chipcell
