#pragma once
// Written from devices/soundpal/device.yaml by tools/declare (npm run write); never edit by hand.
// SoundPal's pins, controls, inputs, default routes and identity. Pure.
#include <microcell/controls.h>

// The first board's (s3-supermini); platformio.ini says each board's own.
#ifndef JOY_X_PIN
#define JOY_X_PIN 1
#endif
#ifndef JOY_Y_PIN
#define JOY_Y_PIN 2
#endif
#ifndef AUDIO_B_PIN
#define AUDIO_B_PIN 3  // the bridged piezo's second leg; a strapping pin: an output only after boot
#endif
#ifndef BATTERY_PIN
#define BATTERY_PIN 4  // the cell through 2 x 100 kOhm
#endif
#ifndef JOY_CLICK_PIN
#define JOY_CLICK_PIN 5
#endif
#ifndef ENC_A_PIN
#define ENC_A_PIN 6
#endif
#ifndef ENC_B_PIN
#define ENC_B_PIN 7
#endif
#ifndef ENC_PUSH_PIN
#define ENC_PUSH_PIN 8
#endif
#ifndef PAD_PINS
#define PAD_PINS 9, 10, 11, 12, 13
#endif
#ifndef AUDIO_A_PIN
#define AUDIO_A_PIN 43  // U0TXD: the boot ROM's log clicks here at power-on
#endif
#ifndef MATRIX_PIN
#define MATRIX_PIN 44  // U0RXD, which nothing sends to
#endif
#ifndef MATRIX_W
#define MATRIX_W 8
#endif
#ifndef MATRIX_H
#define MATRIX_H 8
#endif
#ifndef SOUNDPAL_VERSION
#define SOUNDPAL_VERSION "0.1.0"  // a release sets it (docs/releases.md)
#endif

namespace soundpal {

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
  N_PLAY_PANIC = 0x030,
  N_PLAY_LOCAL = 0x040,
  N_PLAY_PADS = 0x041,
  N_PLAY_ROOT = 0x042,
  N_PLAY_SCALE = 0x043,
  N_PLAY_OCTAVE = 0x044,
  N_PLAY_TRANSPOSE = 0x045,
  N_PLAY_LATCH = 0x046,
  N_PLAY_PRESSURE_TONE = 0x047,
  N_LIGHT_BRIGHTNESS = 0x050,
  N_LIGHT_GAMMA = 0x051,
  N_LIGHT_SCENE = 0x052,
  N_LIGHT_AUTO_SCENE = 0x053,
  N_LIGHT_MAX_MA = 0x054,
  N_LIGHT_COLOR_ORDER = 0x055,
  N_LIGHT_TEST = 0x056,
};

static const char* const OPT_OUT_MODE[] = {"Line out", "Piezo", "Piezo bridged"};
static const char* const OPT_CHIP_FRAME_CLOCK[] = {"60 Hz (NTSC)", "50 Hz (PAL)", "MIDI clock"};
static const char* const OPT_CHIP_STEAL[] = {"Own voices only", "Borrow last melody voice", "Borrow quietest"};
static const char* const OPT_MIDI_MANAGEMENT_CHANNEL[] = {"Off", "1", "2", "3", "4", "5", "6", "7", "8", "9", "10", "11", "12", "13", "14", "15", "16"};
static const char* const OPT_PLAY_PADS[] = {"Melody", "Rhythm"};
static const char* const OPT_PLAY_ROOT[] = {"C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B"};
static const char* const OPT_PLAY_SCALE[] = {"Major pentatonic", "Minor pentatonic", "Suspended", "Hirajoshi", "In"};
static const char* const OPT_LIGHT_SCENE[] = {"Scene 1", "Scene 2", "Scene 3", "Scene 4", "Scene 5", "Scene 6"};
static const char* const OPT_LIGHT_COLOR_ORDER[] = {"RGB", "GRB", "BRG", "GBR", "BGR", "RBG"};
static const char* const OPT_CHIP_MELODY_PLAY_MODE[] = {"Poly", "Mono", "Chord arp", "Echo", "Unison"};
static const char* const OPT_CHIP_MELODY_WAVE[] = {"Pulse", "Triangle", "Saw", "Wavetable", "Noise", "Metal noise"};
static const char* const OPT_CHIP_MELODY_WAVETABLE[] = {"Sine", "Soft bass", "Organ", "Buzz", "Hollow", "Vox", "Double pulse", "Bell"};
static const char* const OPT_CHIP_MELODY_MOD[] = {"Off", "Ring", "Sync", "XOR"};
static const char* const OPT_CHIP_MELODY_ARP[] = {"Off", "Octave", "Fifth", "Major", "Minor", "Sus4", "Maj7", "Min7"};
static const char* const OPT_CHIP_MELODY_FILTER[] = {"Off", "LED", "Low-pass", "Band-pass", "High-pass"};
static const char* const OPT_CHIP_RHYTHM_KIT[] = {"NES", "C64", "Arcade", "Sci-Fi", "Beeper", "Amiga crunch"};

static const mc::Control CONTROLS[] = {
  {"out.mode", "Output", "Output", DEVICE, mc::CtlType::Enum, 0, 2, 2, N_OUT_MODE, mc::CTL_NO_CC, mc::CTL_PERSIST, OPT_OUT_MODE, 3, ""},
  {"out.volume", "Volume", "Output", DEVICE, mc::CtlType::Float, 0, 1, 0.6f, N_OUT_VOLUME, 7, mc::CTL_PERSIST, nullptr, 0, ""},
  {"chip.frame_clock", "Frame clock", "Chip", DEVICE, mc::CtlType::Enum, 0, 2, 0, N_CHIP_FRAME_CLOCK, mc::CTL_NO_CC, mc::CTL_PERSIST, OPT_CHIP_FRAME_CLOCK, 3, ""},
  {"chip.crush_bits", "Crush bits", "Chip", DEVICE, mc::CtlType::Int, 1, 16, 16, N_CHIP_CRUSH_BITS, mc::CTL_NO_CC, mc::CTL_PERSIST, nullptr, 0, "bits"},
  {"chip.crush_hold", "Crush rate", "Chip", DEVICE, mc::CtlType::Int, 1, 8, 1, N_CHIP_CRUSH_HOLD, mc::CTL_NO_CC, mc::CTL_PERSIST, nullptr, 0, "x"},
  {"chip.melody_voices", "Melody voices", "Chip", DEVICE, mc::CtlType::Int, 1, 4, 3, N_CHIP_MELODY_VOICES, mc::CTL_NO_CC, mc::CTL_PERSIST, nullptr, 0, ""},
  {"chip.steal", "Rhythm steals", "Chip", DEVICE, mc::CtlType::Enum, 0, 2, 1, N_CHIP_STEAL, mc::CTL_NO_CC, mc::CTL_PERSIST, OPT_CHIP_STEAL, 3, ""},
  {"midi.management_channel", "Management channel", "MIDI", DEVICE, mc::CtlType::Enum, 0, 16, 0, N_MIDI_MANAGEMENT_CHANNEL, mc::CTL_NO_CC, mc::CTL_PERSIST, OPT_MIDI_MANAGEMENT_CHANNEL, 17, ""},
  {"midi.melody_channel", "Melody channel", "MIDI", DEVICE, mc::CtlType::Int, 1, 16, 1, N_MIDI_MELODY_CHANNEL, mc::CTL_NO_CC, mc::CTL_PERSIST, nullptr, 0, ""},
  {"midi.rhythm_channel", "Rhythm channel", "MIDI", DEVICE, mc::CtlType::Int, 1, 16, 10, N_MIDI_RHYTHM_CHANNEL, mc::CTL_NO_CC, mc::CTL_PERSIST, nullptr, 0, ""},
  {"play.panic", "All sound off", "Play", DEVICE, mc::CtlType::Trigger, 0, 1, 0, N_PLAY_PANIC, mc::CTL_NO_CC, 0, nullptr, 0, ""},
  {"play.local", "Local play", "Play", DEVICE, mc::CtlType::Bool, 0, 1, 1, N_PLAY_LOCAL, 122, mc::CTL_PERSIST, nullptr, 0, ""},
  {"play.pads", "Pads play", "Play", DEVICE, mc::CtlType::Enum, 0, 1, 0, N_PLAY_PADS, mc::CTL_NO_CC, mc::CTL_PERSIST, OPT_PLAY_PADS, 2, ""},
  {"play.root", "Root", "Play", DEVICE, mc::CtlType::Enum, 0, 11, 0, N_PLAY_ROOT, mc::CTL_NO_CC, mc::CTL_PERSIST, OPT_PLAY_ROOT, 12, ""},
  {"play.scale", "Scale", "Play", DEVICE, mc::CtlType::Enum, 0, 4, 0, N_PLAY_SCALE, mc::CTL_NO_CC, mc::CTL_PERSIST, OPT_PLAY_SCALE, 5, ""},
  {"play.octave", "Octave", "Play", DEVICE, mc::CtlType::Int, -3, 3, 0, N_PLAY_OCTAVE, mc::CTL_NO_CC, mc::CTL_PERSIST, nullptr, 0, ""},
  {"play.transpose", "Transpose", "Play", DEVICE, mc::CtlType::Int, -12, 12, 0, N_PLAY_TRANSPOSE, mc::CTL_NO_CC, mc::CTL_PERSIST, nullptr, 0, "st"},
  {"play.latch", "Latch", "Play", DEVICE, mc::CtlType::Bool, 0, 1, 0, N_PLAY_LATCH, mc::CTL_NO_CC, 0, nullptr, 0, ""},
  {"play.pressure_tone", "Pressure to Tone", "Play", DEVICE, mc::CtlType::Float, -1, 1, 0.5f, N_PLAY_PRESSURE_TONE, mc::CTL_NO_CC, mc::CTL_PERSIST, nullptr, 0, ""},
  {"light.brightness", "Brightness", "Light", DEVICE, mc::CtlType::Int, 0, 255, 40, N_LIGHT_BRIGHTNESS, mc::CTL_NO_CC, mc::CTL_PERSIST, nullptr, 0, ""},
  {"light.gamma", "Gamma", "Light", DEVICE, mc::CtlType::Float, 0.85f, 2.7f, 1.5f, N_LIGHT_GAMMA, mc::CTL_NO_CC, mc::CTL_PERSIST, nullptr, 0, ""},
  {"light.scene", "Scene", "Light", DEVICE, mc::CtlType::Enum, 0, 5, 0, N_LIGHT_SCENE, mc::CTL_NO_CC, mc::CTL_PERSIST, OPT_LIGHT_SCENE, 6, ""},
  {"light.auto_scene", "Scene follows the music", "Light", DEVICE, mc::CtlType::Bool, 0, 1, 1, N_LIGHT_AUTO_SCENE, mc::CTL_NO_CC, mc::CTL_PERSIST, nullptr, 0, ""},
  {"light.max_ma", "Current limit", "Light", DEVICE, mc::CtlType::Int, 100, 1500, 400, N_LIGHT_MAX_MA, mc::CTL_NO_CC, mc::CTL_PERSIST, nullptr, 0, "mA"},
  {"light.color_order", "Colour order", "Light", DEVICE, mc::CtlType::Enum, 0, 5, 1, N_LIGHT_COLOR_ORDER, mc::CTL_NO_CC, mc::CTL_PERSIST, OPT_LIGHT_COLOR_ORDER, 6, ""},
  {"light.test", "Test pattern", "Light", DEVICE, mc::CtlType::Trigger, 0, 1, 0, N_LIGHT_TEST, mc::CTL_NO_CC, 0, nullptr, 0, ""},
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

static const mc::route::InputDecl INPUTS[] = {
  {"pad.1", "Pad 1", mc::route::KIND_PAD},
  {"pad.2", "Pad 2", mc::route::KIND_PAD},
  {"pad.3", "Pad 3", mc::route::KIND_PAD},
  {"pad.4", "Pad 4", mc::route::KIND_PAD},
  {"pad.5", "Pad 5", mc::route::KIND_PAD},
  {"joy.x", "Joystick X", mc::route::KIND_BIPOLAR},
  {"joy.y", "Joystick Y", mc::route::KIND_BIPOLAR},
  {"joy.click", "Joystick click", mc::route::KIND_GATE},
  {"enc.turn", "Encoder", mc::route::KIND_RELATIVE},
  {"enc.push", "Encoder push", mc::route::KIND_GATE},
};
static constexpr uint8_t INPUT_DECL_COUNT = sizeof(INPUTS) / sizeof(INPUTS[0]);

static const mc::route::Route ROUTES[] = {
  {0, mc::route::T_NOTE, mc::route::NOTE_FROM_SIGNAL, 1, 0, 1},  // pad.1
  {0, mc::route::T_POLY_PRESSURE, mc::route::NOTE_FROM_SIGNAL, 1, 0, 1},  // pad.1
  {1, mc::route::T_NOTE, mc::route::NOTE_FROM_SIGNAL, 1, 0, 1},  // pad.2
  {1, mc::route::T_POLY_PRESSURE, mc::route::NOTE_FROM_SIGNAL, 1, 0, 1},  // pad.2
  {2, mc::route::T_NOTE, mc::route::NOTE_FROM_SIGNAL, 1, 0, 1},  // pad.3
  {2, mc::route::T_POLY_PRESSURE, mc::route::NOTE_FROM_SIGNAL, 1, 0, 1},  // pad.3
  {3, mc::route::T_NOTE, mc::route::NOTE_FROM_SIGNAL, 1, 0, 1},  // pad.4
  {3, mc::route::T_POLY_PRESSURE, mc::route::NOTE_FROM_SIGNAL, 1, 0, 1},  // pad.4
  {4, mc::route::T_NOTE, mc::route::NOTE_FROM_SIGNAL, 1, 0, 1},  // pad.5
  {4, mc::route::T_POLY_PRESSURE, mc::route::NOTE_FROM_SIGNAL, 1, 0, 1},  // pad.5
  {5, mc::route::T_BEND, 0, 1, 0, 1},  // joy.x
  {6, mc::route::T_CC, 1, 1, -1, 1},  // joy.y
  {8, mc::route::T_CC_RELATIVE, 16, 1, 0, 1},  // enc.turn
};
static constexpr uint8_t ROUTE_COUNT = sizeof(ROUTES) / sizeof(ROUTES[0]);

static constexpr uint8_t SNAPSHOTS = 8;

static const mc::DeviceDecl SOUNDPAL = {
  "soundpal", "SoundPal", SOUNDPAL_VERSION, 3,
  CONTROLS, CONTROL_COUNT, ENGINES, 2, {0, SNAPSHOTS, true},
  INPUTS, INPUT_DECL_COUNT, ROUTES, ROUTE_COUNT,
};

}  // namespace soundpal
