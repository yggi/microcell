#pragma once
// Written from devices/chromafield/device.yaml by tools/declare (npm run write); never edit by hand.
// ChromaField's pins, controls and identity. Pure.
#include <microcell/controls.h>

// The first board's (s3-devkitc); platformio.ini says each board's own.
#ifndef LED_DATA_PIN
#define LED_DATA_PIN 13
#endif
#ifndef MIDI_RX_PIN
#define MIDI_RX_PIN 11
#endif
#ifndef MIDI_TX_PIN
#define MIDI_TX_PIN 12
#endif
#ifndef MATRIX_W
#define MATRIX_W 20
#endif
#ifndef MATRIX_H
#define MATRIX_H 20
#endif
#ifndef CHROMAFIELD_VERSION
#define CHROMAFIELD_VERSION "0.2.0"  // a release sets it (docs/releases.md)
#endif

namespace chroma {

enum Scope : uint8_t { DEVICE = 0, MELODY = 1, RHYTHM = 2 };

// The device's own controls by their addresses, pinned: never renumbered or used again.
enum DeviceNrpn : uint16_t {
  N_LED_BRIGHTNESS = 0x001,
  N_LED_GAMMA = 0x002,
  N_LED_COLOR_ORDER = 0x003,
  N_LED_ORIGIN = 0x004,
  N_LED_VERTICAL = 0x005,
  N_LED_SERPENTINE = 0x006,
  N_PLAY_AUTO = 0x010,
  N_PLAY_DEMO_ARP = 0x011,
  N_PLAY_BEAT = 0x012,
  N_PLAY_TEST_PATTERN = 0x013,
  N_PLAY_BPM = 0x014,
  N_PLAY_BEAT_PATTERN = 0x015,
  N_PLAY_PERC_SOURCE = 0x016,
  N_PLAY_BASE_OCTAVE = 0x017,
  N_PLAY_KEY_LOW = 0x018,
  N_PLAY_KEY_HIGH = 0x019,
  N_PLAY_CLEAR = 0x01A,
  N_MIDI_MANAGEMENT_CHANNEL = 0x020,
  N_MIDI_PC_ANY_CHANNEL = 0x021,
  N_HW_LED_PIN = 0x0F0,
  N_HW_MIDI_RX_PIN = 0x0F1,
  N_HW_MIDI_TX_PIN = 0x0F2,
};

static const char* const OPT_LED_COLOR_ORDER[] = {"GRB", "RGB", "BRG", "RBG", "GBR", "BGR"};
static const char* const OPT_LED_ORIGIN[] = {"Top-Left", "Bottom-Left", "Top-Right", "Bottom-Right"};
static const char* const OPT_PLAY_BEAT_PATTERN[] = {"House 4/4", "Breakbeat", "Driving Techno", "Ambient"};
static const char* const OPT_PLAY_PERC_SOURCE[] = {"Ch 10 + low notes", "Ch 10 only", "All notes", "Off"};
static const char* const OPT_MIDI_MANAGEMENT_CHANNEL[] = {"Off", "1", "2", "3", "4", "5", "6", "7", "8", "9", "10", "11", "12", "13", "14", "15", "16"};

static const mc::Control CONTROLS[] = {
  {"led.brightness", "Brightness", "LEDs", DEVICE, mc::CtlType::Int, 10, 255, 160, N_LED_BRIGHTNESS, mc::CTL_NO_CC, mc::CTL_PERSIST, nullptr, 0, ""},
  {"led.gamma", "Gamma", "LEDs", DEVICE, mc::CtlType::Float, 0.5f, 3, 1.5f, N_LED_GAMMA, mc::CTL_NO_CC, mc::CTL_PERSIST, nullptr, 0, ""},
  {"led.color_order", "Color order", "LEDs", DEVICE, mc::CtlType::Enum, 0, 5, 0, N_LED_COLOR_ORDER, mc::CTL_NO_CC, mc::CTL_PERSIST, OPT_LED_COLOR_ORDER, 6, ""},
  {"led.origin", "Origin corner", "LEDs", DEVICE, mc::CtlType::Enum, 0, 3, 0, N_LED_ORIGIN, mc::CTL_NO_CC, mc::CTL_PERSIST, OPT_LED_ORIGIN, 4, ""},
  {"led.vertical", "Vertical scan", "LEDs", DEVICE, mc::CtlType::Bool, 0, 1, 0, N_LED_VERTICAL, mc::CTL_NO_CC, mc::CTL_PERSIST, nullptr, 0, ""},
  {"led.serpentine", "Serpentine", "LEDs", DEVICE, mc::CtlType::Bool, 0, 1, 1, N_LED_SERPENTINE, mc::CTL_NO_CC, mc::CTL_PERSIST, nullptr, 0, ""},
  {"play.auto", "Auto channels", "Play", DEVICE, mc::CtlType::Bool, 0, 1, 1, N_PLAY_AUTO, mc::CTL_NO_CC, mc::CTL_PERSIST, nullptr, 0, ""},
  {"play.demo_arp", "Demo arp", "Play", DEVICE, mc::CtlType::Bool, 0, 1, 0, N_PLAY_DEMO_ARP, mc::CTL_NO_CC, 0, nullptr, 0, ""},
  {"play.beat", "Internal beat", "Play", DEVICE, mc::CtlType::Bool, 0, 1, 0, N_PLAY_BEAT, mc::CTL_NO_CC, 0, nullptr, 0, ""},
  {"play.test_pattern", "Test pattern", "Play", DEVICE, mc::CtlType::Bool, 0, 1, 0, N_PLAY_TEST_PATTERN, mc::CTL_NO_CC, 0, nullptr, 0, ""},
  {"play.bpm", "Beat tempo", "Play", DEVICE, mc::CtlType::Int, 40, 220, 118, N_PLAY_BPM, mc::CTL_NO_CC, mc::CTL_PERSIST, nullptr, 0, "bpm"},
  {"play.beat_pattern", "Groove pattern", "Play", DEVICE, mc::CtlType::Enum, 0, 3, 0, N_PLAY_BEAT_PATTERN, mc::CTL_NO_CC, mc::CTL_PERSIST, OPT_PLAY_BEAT_PATTERN, 4, ""},
  {"play.perc_source", "Percussion source", "Play", DEVICE, mc::CtlType::Enum, 0, 3, 0, N_PLAY_PERC_SOURCE, mc::CTL_NO_CC, mc::CTL_PERSIST, OPT_PLAY_PERC_SOURCE, 4, ""},
  {"play.base_octave", "Base octave", "Play", DEVICE, mc::CtlType::Int, 2, 5, 4, N_PLAY_BASE_OCTAVE, mc::CTL_NO_CC, mc::CTL_PERSIST, nullptr, 0, ""},
  {"play.key_low", "Lowest key", "Play", DEVICE, mc::CtlType::Int, 0, 127, 36, N_PLAY_KEY_LOW, mc::CTL_NO_CC, mc::CTL_PERSIST, nullptr, 0, ""},
  {"play.key_high", "Highest key", "Play", DEVICE, mc::CtlType::Int, 0, 127, 96, N_PLAY_KEY_HIGH, mc::CTL_NO_CC, mc::CTL_PERSIST, nullptr, 0, ""},
  {"play.clear", "Clear field", "Play", DEVICE, mc::CtlType::Trigger, 0, 1, 0, N_PLAY_CLEAR, mc::CTL_NO_CC, 0, nullptr, 0, ""},
  {"midi.management_channel", "Management channel", "MIDI", DEVICE, mc::CtlType::Enum, 0, 16, 0, N_MIDI_MANAGEMENT_CHANNEL, mc::CTL_NO_CC, mc::CTL_PERSIST, OPT_MIDI_MANAGEMENT_CHANNEL, 17, ""},
  {"midi.pc_any_channel", "Program change on any channel", "MIDI", DEVICE, mc::CtlType::Bool, 0, 1, 1, N_MIDI_PC_ANY_CHANNEL, mc::CTL_NO_CC, mc::CTL_PERSIST, nullptr, 0, ""},
  {"hw.led_pin", "LED data pin", "Hardware", DEVICE, mc::CtlType::Int, 0, 48, LED_DATA_PIN, N_HW_LED_PIN, mc::CTL_NO_CC, mc::CTL_PERSIST | mc::CTL_REBOOT, nullptr, 0, ""},
  {"hw.midi_rx_pin", "MIDI RX pin", "Hardware", DEVICE, mc::CtlType::Int, 0, 48, MIDI_RX_PIN, N_HW_MIDI_RX_PIN, mc::CTL_NO_CC, mc::CTL_PERSIST | mc::CTL_REBOOT, nullptr, 0, ""},
  {"hw.midi_tx_pin", "MIDI TX pin", "Hardware", DEVICE, mc::CtlType::Int, 0, 48, MIDI_TX_PIN, N_HW_MIDI_TX_PIN, mc::CTL_NO_CC, mc::CTL_PERSIST | mc::CTL_REBOOT, nullptr, 0, ""},
  {"chroma_melody.morph_x", "Morph X", "Morph", MELODY, mc::CtlType::Float, 0, 1, 0.5f, 0x100, 1, mc::CTL_PRESET, nullptr, 0, ""},
  {"chroma_melody.morph_y", "Morph Y", "Morph", MELODY, mc::CtlType::Float, 0, 1, 0.5f, 0x101, 74, mc::CTL_PRESET, nullptr, 0, ""},
  {"chroma_melody.orbit", "Orbit", "Morph", MELODY, mc::CtlType::Bool, 0, 1, 0, 0x102, mc::CTL_NO_CC, 0, nullptr, 0, ""},
  {"chroma_melody.wave_extent", "Wave Extent", "Physics", MELODY, mc::CtlType::Float, 0, 1, 0, 0x110, mc::CTL_NO_CC, mc::CTL_PRESET, nullptr, 0, ""},
  {"chroma_melody.harm_amount", "Harm Amount", "Physics", MELODY, mc::CtlType::Float, 0, 1, 0, 0x111, mc::CTL_NO_CC, mc::CTL_PRESET, nullptr, 0, ""},
  {"chroma_melody.harm_ratio", "Harm Ratio", "Physics", MELODY, mc::CtlType::Float, 0.5f, 3, 1.5f, 0x112, mc::CTL_NO_CC, mc::CTL_PRESET, nullptr, 0, ""},
  {"chroma_melody.harmonic_glow", "Harmonic Glow", "Physics", MELODY, mc::CtlType::Float, 0, 1, 0, 0x113, 77, mc::CTL_PRESET, nullptr, 0, ""},
  {"chroma_melody.emit_y", "Emit Y", "Physics", MELODY, mc::CtlType::Float, 0, 1, 0.5f, 0x114, mc::CTL_NO_CC, mc::CTL_PRESET, nullptr, 0, ""},
  {"chroma_melody.sustain_drive", "Sustain Drive", "Physics", MELODY, mc::CtlType::Float, 0, 1, 0.5f, 0x115, mc::CTL_NO_CC, mc::CTL_PRESET, nullptr, 0, ""},
  {"chroma_melody.fuse_delay", "Fuse Delay", "Physics", MELODY, mc::CtlType::Float, 0, 1.2f, 0, 0x116, mc::CTL_NO_CC, mc::CTL_PRESET, nullptr, 0, ""},
  {"chroma_melody.burst_sparks", "Burst Sparks", "Physics", MELODY, mc::CtlType::Float, 0, 1, 0, 0x117, mc::CTL_NO_CC, mc::CTL_PRESET, nullptr, 0, ""},
  {"chroma_melody.xy_jitter", "Xy Jitter", "Physics", MELODY, mc::CtlType::Float, 0, 1, 0, 0x118, mc::CTL_NO_CC, mc::CTL_PRESET, nullptr, 0, ""},
  {"chroma_melody.gravity", "Gravity", "Physics", MELODY, mc::CtlType::Float, -0.6f, 1, 0, 0x119, mc::CTL_NO_CC, mc::CTL_PRESET, nullptr, 0, ""},
  {"chroma_melody.flow_x", "Flow X", "Physics", MELODY, mc::CtlType::Float, -1, 1, 0, 0x11A, mc::CTL_NO_CC, mc::CTL_PRESET, nullptr, 0, ""},
  {"chroma_melody.flow_y", "Flow Y", "Physics", MELODY, mc::CtlType::Float, -1, 1, 0, 0x11B, mc::CTL_NO_CC, mc::CTL_PRESET, nullptr, 0, ""},
  {"chroma_melody.radial_flow", "Radial Flow", "Physics", MELODY, mc::CtlType::Float, -1, 1, 0, 0x11C, mc::CTL_NO_CC, mc::CTL_PRESET, nullptr, 0, ""},
  {"chroma_melody.swirl", "Swirl", "Physics", MELODY, mc::CtlType::Float, -1, 1, 0, 0x11D, mc::CTL_NO_CC, mc::CTL_PRESET, nullptr, 0, ""},
  {"chroma_melody.trigger_origin", "Trigger Origin", "Physics", MELODY, mc::CtlType::Float, 0, 1, 0, 0x11E, mc::CTL_NO_CC, mc::CTL_PRESET, nullptr, 0, ""},
  {"chroma_melody.ripple", "Ripple", "Physics", MELODY, mc::CtlType::Float, 0, 1, 0, 0x11F, mc::CTL_NO_CC, mc::CTL_PRESET, nullptr, 0, ""},
  {"chroma_melody.diffusion", "Diffusion", "Physics", MELODY, mc::CtlType::Float, 0, 1, 0.1f, 0x120, mc::CTL_NO_CC, mc::CTL_PRESET, nullptr, 0, ""},
  {"chroma_melody.turbulence", "Turbulence", "Physics", MELODY, mc::CtlType::Float, 0, 1, 0, 0x121, mc::CTL_NO_CC, mc::CTL_PRESET, nullptr, 0, ""},
  {"chroma_melody.decay", "Decay", "Physics", MELODY, mc::CtlType::Float, 0.55f, 0.985f, 0.88f, 0x122, mc::CTL_NO_CC, mc::CTL_PRESET, nullptr, 0, ""},
  {"chroma_melody.heat_shift", "Heat Shift", "Physics", MELODY, mc::CtlType::Float, 0, 1, 0.18f, 0x123, mc::CTL_NO_CC, mc::CTL_PRESET, nullptr, 0, ""},
  {"chroma_melody.symmetry", "Symmetry", "Physics", MELODY, mc::CtlType::Float, 0, 1, 0, 0x124, mc::CTL_NO_CC, mc::CTL_PRESET, nullptr, 0, ""},
  {"chroma_rhythm.morph_x", "Morph X", "Morph", RHYTHM, mc::CtlType::Float, 0, 1, 0.5f, 0x200, 71, mc::CTL_PRESET, nullptr, 0, ""},
  {"chroma_rhythm.morph_y", "Morph Y", "Morph", RHYTHM, mc::CtlType::Float, 0, 1, 0.5f, 0x201, 72, mc::CTL_PRESET, nullptr, 0, ""},
  {"chroma_rhythm.orbit", "Orbit", "Morph", RHYTHM, mc::CtlType::Bool, 0, 1, 0, 0x202, mc::CTL_NO_CC, 0, nullptr, 0, ""},
  {"chroma_rhythm.bg_level", "Bg Level", "Physics", RHYTHM, mc::CtlType::Float, 0, 1, 0.68f, 0x210, 73, mc::CTL_PRESET, nullptr, 0, ""},
  {"chroma_rhythm.spatial_sharp", "Spatial Sharp", "Physics", RHYTHM, mc::CtlType::Float, 0, 1, 0.25f, 0x211, mc::CTL_NO_CC, mc::CTL_PRESET, nullptr, 0, ""},
  {"chroma_rhythm.geo_axis", "Geo Axis", "Physics", RHYTHM, mc::CtlType::Float, 0, 1, 0.25f, 0x212, mc::CTL_NO_CC, mc::CTL_PRESET, nullptr, 0, ""},
  {"chroma_rhythm.ring_wave", "Ring Wave", "Physics", RHYTHM, mc::CtlType::Float, 0, 1, 0.35f, 0x213, mc::CTL_NO_CC, mc::CTL_PRESET, nullptr, 0, ""},
  {"chroma_rhythm.hat_shimmer", "Hat Shimmer", "Physics", RHYTHM, mc::CtlType::Float, 0, 1, 0.55f, 0x214, mc::CTL_NO_CC, mc::CTL_PRESET, nullptr, 0, ""},
  {"chroma_rhythm.bg_drift", "Bg Drift", "Physics", RHYTHM, mc::CtlType::Float, -1, 1, 0.2f, 0x215, mc::CTL_NO_CC, mc::CTL_PRESET, nullptr, 0, ""},
  {"chroma_rhythm.bg_decay", "Bg Decay", "Physics", RHYTHM, mc::CtlType::Float, 0.55f, 0.97f, 0.86f, 0x216, mc::CTL_NO_CC, mc::CTL_PRESET, nullptr, 0, ""},
  {"chroma_rhythm.color_harm", "Color Harm", "Physics", RHYTHM, mc::CtlType::Float, 0, 1, 0.45f, 0x217, mc::CTL_NO_CC, mc::CTL_PRESET, nullptr, 0, ""},
  {"chroma_rhythm.bg_sat", "Bg Sat", "Physics", RHYTHM, mc::CtlType::Float, 0, 1, 0.65f, 0x218, mc::CTL_NO_CC, mc::CTL_PRESET, nullptr, 0, ""},
  {"chroma_rhythm.fg_masking", "Fg Masking", "Physics", RHYTHM, mc::CtlType::Float, 0, 1, 0.58f, 0x219, mc::CTL_NO_CC, mc::CTL_PRESET, nullptr, 0, ""},
  {"chroma_rhythm.fg_gamma_pump", "Fg Gamma Pump", "Physics", RHYTHM, mc::CtlType::Float, -0.6f, 0.8f, 0.35f, 0x21A, 75, mc::CTL_PRESET, nullptr, 0, ""},
  {"chroma_rhythm.fg_hue_kick", "Fg Hue Kick", "Physics", RHYTHM, mc::CtlType::Float, -1, 1, 0, 0x21B, mc::CTL_NO_CC, mc::CTL_PRESET, nullptr, 0, ""},
  {"chroma_rhythm.fg_shock_push", "Fg Shock Push", "Physics", RHYTHM, mc::CtlType::Float, 0, 1, 0.45f, 0x21C, 76, mc::CTL_PRESET, nullptr, 0, ""},
  {"chroma_rhythm.fg_sidechain", "Fg Sidechain", "Physics", RHYTHM, mc::CtlType::Float, -0.5f, 0.5f, 0.16f, 0x21D, mc::CTL_NO_CC, mc::CTL_PRESET, nullptr, 0, ""},
};
static constexpr uint16_t CONTROL_COUNT = sizeof(CONTROLS) / sizeof(CONTROLS[0]);

static const char* const FACTORY_CHROMA_MELODY[] = {"Oscilloscope", "Spectrogram", "Waterfall Lin", "Harmonograph", "Circular Halo", "Raindrops", "Fireworks", "Flames"};
static const char* const FACTORY_CHROMA_RHYTHM[] = {"Velvet Breath", "Horizon Bars", "Liquid Pulse", "Strobe Matrix", "Aurora Drift", "Heartbeat", "Shockwave", "Prism Scatter"};
static const mc::EngineDecl ENGINES[] = {
  {"chroma_melody", "Melody", 1, 8, FACTORY_CHROMA_MELODY},
  {"chroma_rhythm", "Rhythm", 2, 8, FACTORY_CHROMA_RHYTHM},
};

static constexpr uint8_t SNAPSHOTS = 6;

static const mc::DeviceDecl CHROMAFIELD = {
  "chromafield", "ChromaField", CHROMAFIELD_VERSION, 1,
  CONTROLS, CONTROL_COUNT, ENGINES, 2, {0, SNAPSHOTS, true},
};

}  // namespace chroma
