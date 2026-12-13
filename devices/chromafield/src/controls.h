#pragma once
// ChromaField's controls, declared once (microcell control protocol v1). Everything else is
// derived from this table: the manifest served at /api/manifest and over SysEx, the NRPN each
// control answers to, /api/params, the web UI's engine sliders, and what a snapshot or an engine
// preset holds. NRPN numbers are pinned: never renumber or reuse one; add new ones at the end of
// their block (device 0x000-0x0FF, chroma_melody 0x100-0x1FF, chroma_rhythm 0x200-0x2FF).
#include <microcell/controls.h>
#include <microcell/chroma/field.h>
#include "pins.h"

namespace chroma {

static const char* const COLOR_ORDERS[] = {"GRB", "RGB", "BRG", "RBG", "GBR", "BGR"};
static const char* const ORIGINS[] = {"Top-Left", "Bottom-Left", "Top-Right", "Bottom-Right"};
static const char* const PERC_SOURCES[] = {"Ch 10 + low notes", "Ch 10 only", "All notes", "Off"};
static const char* const BEAT_PATTERNS[] = {"House 4/4", "Breakbeat", "Driving Techno", "Ambient"};
static const char* const MGMT_CHANNELS[] = {"Off", "1", "2", "3", "4", "5", "6", "7", "8", "9", "10", "11", "12", "13", "14", "15", "16"};

enum Scope : uint8_t { DEVICE = 0, MELODY = 1, RHYTHM = 2 };

// Engine parameter blocks: index = first + engine param index.
static constexpr uint16_t MELODY_MORPH = 0x100, MELODY_PARAMS = 0x110;
static constexpr uint16_t RHYTHM_MORPH = 0x200, RHYTHM_PARAMS = 0x210;

// Device NRPNs, by name, for the host's switch.
enum DeviceNrpn : uint16_t {
  N_BRIGHTNESS = 0x001, N_GAMMA = 0x002, N_COLOR_ORDER = 0x003, N_ORIGIN = 0x004, N_VERTICAL = 0x005, N_SERPENTINE = 0x006,
  N_AUTO = 0x010, N_DEMO_ARP = 0x011, N_BEAT = 0x012, N_TEST = 0x013, N_BPM = 0x014, N_BEAT_PATTERN = 0x015,
  N_PERC_SOURCE = 0x016, N_BASE_OCTAVE = 0x017, N_KEY_LOW = 0x018, N_KEY_HIGH = 0x019, N_CLEAR = 0x01A,
  N_MGMT_CHANNEL = 0x020, N_PC_ANY = 0x021,
  N_LED_PIN = 0x0F0, N_RX_PIN = 0x0F1, N_TX_PIN = 0x0F2,
};

static const mc::Control CONTROLS[] = {
  // the LEDs
  {"led.brightness", "Brightness", "LEDs", DEVICE, mc::CtlType::Int, 10.0f, 255.0f, 160.0f, N_BRIGHTNESS, mc::CTL_NO_CC, mc::CTL_PERSIST, nullptr, 0, ""},
  {"led.gamma", "Gamma", "LEDs", DEVICE, mc::CtlType::Float, 0.5f, 3.0f, 1.5f, N_GAMMA, mc::CTL_NO_CC, mc::CTL_PERSIST, nullptr, 0, ""},
  {"led.color_order", "Color order", "LEDs", DEVICE, mc::CtlType::Enum, 0.0f, 5.0f, 0.0f, N_COLOR_ORDER, mc::CTL_NO_CC, mc::CTL_PERSIST, COLOR_ORDERS, 6, ""},
  {"led.origin", "Origin corner", "LEDs", DEVICE, mc::CtlType::Enum, 0.0f, 3.0f, 0.0f, N_ORIGIN, mc::CTL_NO_CC, mc::CTL_PERSIST, ORIGINS, 4, ""},
  {"led.vertical", "Vertical scan", "LEDs", DEVICE, mc::CtlType::Bool, 0.0f, 1.0f, 0.0f, N_VERTICAL, mc::CTL_NO_CC, mc::CTL_PERSIST, nullptr, 0, ""},
  {"led.serpentine", "Serpentine", "LEDs", DEVICE, mc::CtlType::Bool, 0.0f, 1.0f, 1.0f, N_SERPENTINE, mc::CTL_NO_CC, mc::CTL_PERSIST, nullptr, 0, ""},
  // playing
  {"play.auto", "Auto channels", "Play", DEVICE, mc::CtlType::Bool, 0.0f, 1.0f, 1.0f, N_AUTO, mc::CTL_NO_CC, mc::CTL_PERSIST, nullptr, 0, ""},
  {"play.demo_arp", "Demo arp", "Play", DEVICE, mc::CtlType::Bool, 0.0f, 1.0f, 0.0f, N_DEMO_ARP, mc::CTL_NO_CC, 0, nullptr, 0, ""},
  {"play.beat", "Internal beat", "Play", DEVICE, mc::CtlType::Bool, 0.0f, 1.0f, 0.0f, N_BEAT, mc::CTL_NO_CC, 0, nullptr, 0, ""},
  {"play.test_pattern", "Test pattern", "Play", DEVICE, mc::CtlType::Bool, 0.0f, 1.0f, 0.0f, N_TEST, mc::CTL_NO_CC, 0, nullptr, 0, ""},
  {"play.bpm", "Beat tempo", "Play", DEVICE, mc::CtlType::Int, 40.0f, 220.0f, 118.0f, N_BPM, mc::CTL_NO_CC, mc::CTL_PERSIST, nullptr, 0, "bpm"},
  {"play.beat_pattern", "Groove pattern", "Play", DEVICE, mc::CtlType::Enum, 0.0f, 3.0f, 0.0f, N_BEAT_PATTERN, mc::CTL_NO_CC, mc::CTL_PERSIST, BEAT_PATTERNS, 4, ""},
  {"play.perc_source", "Percussion source", "Play", DEVICE, mc::CtlType::Enum, 0.0f, 3.0f, 0.0f, N_PERC_SOURCE, mc::CTL_NO_CC, mc::CTL_PERSIST, PERC_SOURCES, 4, ""},
  {"play.base_octave", "Base octave", "Play", DEVICE, mc::CtlType::Int, 2.0f, 5.0f, 4.0f, N_BASE_OCTAVE, mc::CTL_NO_CC, mc::CTL_PERSIST, nullptr, 0, ""},
  {"play.key_low", "Lowest key", "Play", DEVICE, mc::CtlType::Int, 0.0f, 127.0f, 36.0f, N_KEY_LOW, mc::CTL_NO_CC, mc::CTL_PERSIST, nullptr, 0, ""},
  {"play.key_high", "Highest key", "Play", DEVICE, mc::CtlType::Int, 0.0f, 127.0f, 96.0f, N_KEY_HIGH, mc::CTL_NO_CC, mc::CTL_PERSIST, nullptr, 0, ""},
  {"play.clear", "Clear field", "Play", DEVICE, mc::CtlType::Trigger, 0.0f, 1.0f, 0.0f, N_CLEAR, mc::CTL_NO_CC, 0, nullptr, 0, ""},
  // MIDI
  {"midi.management_channel", "Management channel", "MIDI", DEVICE, mc::CtlType::Enum, 0.0f, 16.0f, 0.0f, N_MGMT_CHANNEL, mc::CTL_NO_CC, mc::CTL_PERSIST, MGMT_CHANNELS, 17, ""},
  {"midi.pc_any_channel", "Program change on any channel", "MIDI", DEVICE, mc::CtlType::Bool, 0.0f, 1.0f, 1.0f, N_PC_ANY, mc::CTL_NO_CC, mc::CTL_PERSIST, nullptr, 0, ""},
  // hardware: set from the web UI only, applied after a restart
  {"hw.led_pin", "LED data pin", "Hardware", DEVICE, mc::CtlType::Int, 0.0f, 48.0f, (float)LED_DATA_PIN, N_LED_PIN, mc::CTL_NO_CC, mc::CTL_PERSIST | mc::CTL_REBOOT, nullptr, 0, ""},
  {"hw.midi_rx_pin", "MIDI RX pin", "Hardware", DEVICE, mc::CtlType::Int, 0.0f, 48.0f, (float)MIDI_RX_PIN, N_RX_PIN, mc::CTL_NO_CC, mc::CTL_PERSIST | mc::CTL_REBOOT, nullptr, 0, ""},
  {"hw.midi_tx_pin", "MIDI TX pin", "Hardware", DEVICE, mc::CtlType::Int, 0.0f, 48.0f, (float)MIDI_TX_PIN, N_TX_PIN, mc::CTL_NO_CC, mc::CTL_PERSIST | mc::CTL_REBOOT, nullptr, 0, ""},
  // chroma_melody: the melodic foreground
  {"chroma_melody.morph_x", "Morph X", "Morph", MELODY, mc::CtlType::Float, 0.0f, 1.0f, 0.5f, 0x100, 1, mc::CTL_PRESET, nullptr, 0, ""},
  {"chroma_melody.morph_y", "Morph Y", "Morph", MELODY, mc::CtlType::Float, 0.0f, 1.0f, 0.5f, 0x101, 74, mc::CTL_PRESET, nullptr, 0, ""},
  {"chroma_melody.orbit", "Orbit", "Morph", MELODY, mc::CtlType::Bool, 0.0f, 1.0f, 0.0f, 0x102, mc::CTL_NO_CC, 0, nullptr, 0, ""},
  {"chroma_melody.wave_extent", "Wave Extent", "Physics", MELODY, mc::CtlType::Float, 0.0f, 1.0f, 0.0f, 0x110, mc::CTL_NO_CC, mc::CTL_PRESET, nullptr, 0, ""},
  {"chroma_melody.harm_amount", "Harm Amount", "Physics", MELODY, mc::CtlType::Float, 0.0f, 1.0f, 0.0f, 0x111, mc::CTL_NO_CC, mc::CTL_PRESET, nullptr, 0, ""},
  {"chroma_melody.harm_ratio", "Harm Ratio", "Physics", MELODY, mc::CtlType::Float, 0.5f, 3.0f, 1.5f, 0x112, mc::CTL_NO_CC, mc::CTL_PRESET, nullptr, 0, ""},
  {"chroma_melody.harmonic_glow", "Harmonic Glow", "Physics", MELODY, mc::CtlType::Float, 0.0f, 1.0f, 0.0f, 0x113, 77, mc::CTL_PRESET, nullptr, 0, ""},
  {"chroma_melody.emit_y", "Emit Y", "Physics", MELODY, mc::CtlType::Float, 0.0f, 1.0f, 0.5f, 0x114, mc::CTL_NO_CC, mc::CTL_PRESET, nullptr, 0, ""},
  {"chroma_melody.sustain_drive", "Sustain Drive", "Physics", MELODY, mc::CtlType::Float, 0.0f, 1.0f, 0.5f, 0x115, mc::CTL_NO_CC, mc::CTL_PRESET, nullptr, 0, ""},
  {"chroma_melody.fuse_delay", "Fuse Delay", "Physics", MELODY, mc::CtlType::Float, 0.0f, 1.2f, 0.0f, 0x116, mc::CTL_NO_CC, mc::CTL_PRESET, nullptr, 0, ""},
  {"chroma_melody.burst_sparks", "Burst Sparks", "Physics", MELODY, mc::CtlType::Float, 0.0f, 1.0f, 0.0f, 0x117, mc::CTL_NO_CC, mc::CTL_PRESET, nullptr, 0, ""},
  {"chroma_melody.xy_jitter", "Xy Jitter", "Physics", MELODY, mc::CtlType::Float, 0.0f, 1.0f, 0.0f, 0x118, mc::CTL_NO_CC, mc::CTL_PRESET, nullptr, 0, ""},
  {"chroma_melody.gravity", "Gravity", "Physics", MELODY, mc::CtlType::Float, -0.6f, 1.0f, 0.0f, 0x119, mc::CTL_NO_CC, mc::CTL_PRESET, nullptr, 0, ""},
  {"chroma_melody.flow_x", "Flow X", "Physics", MELODY, mc::CtlType::Float, -1.0f, 1.0f, 0.0f, 0x11A, mc::CTL_NO_CC, mc::CTL_PRESET, nullptr, 0, ""},
  {"chroma_melody.flow_y", "Flow Y", "Physics", MELODY, mc::CtlType::Float, -1.0f, 1.0f, 0.0f, 0x11B, mc::CTL_NO_CC, mc::CTL_PRESET, nullptr, 0, ""},
  {"chroma_melody.radial_flow", "Radial Flow", "Physics", MELODY, mc::CtlType::Float, -1.0f, 1.0f, 0.0f, 0x11C, mc::CTL_NO_CC, mc::CTL_PRESET, nullptr, 0, ""},
  {"chroma_melody.swirl", "Swirl", "Physics", MELODY, mc::CtlType::Float, -1.0f, 1.0f, 0.0f, 0x11D, mc::CTL_NO_CC, mc::CTL_PRESET, nullptr, 0, ""},
  {"chroma_melody.trigger_origin", "Trigger Origin", "Physics", MELODY, mc::CtlType::Float, 0.0f, 1.0f, 0.0f, 0x11E, mc::CTL_NO_CC, mc::CTL_PRESET, nullptr, 0, ""},
  {"chroma_melody.ripple", "Ripple", "Physics", MELODY, mc::CtlType::Float, 0.0f, 1.0f, 0.0f, 0x11F, mc::CTL_NO_CC, mc::CTL_PRESET, nullptr, 0, ""},
  {"chroma_melody.diffusion", "Diffusion", "Physics", MELODY, mc::CtlType::Float, 0.0f, 1.0f, 0.1f, 0x120, mc::CTL_NO_CC, mc::CTL_PRESET, nullptr, 0, ""},
  {"chroma_melody.turbulence", "Turbulence", "Physics", MELODY, mc::CtlType::Float, 0.0f, 1.0f, 0.0f, 0x121, mc::CTL_NO_CC, mc::CTL_PRESET, nullptr, 0, ""},
  {"chroma_melody.decay", "Decay", "Physics", MELODY, mc::CtlType::Float, 0.55f, 0.985f, 0.88f, 0x122, mc::CTL_NO_CC, mc::CTL_PRESET, nullptr, 0, ""},
  {"chroma_melody.heat_shift", "Heat Shift", "Physics", MELODY, mc::CtlType::Float, 0.0f, 1.0f, 0.18f, 0x123, mc::CTL_NO_CC, mc::CTL_PRESET, nullptr, 0, ""},
  {"chroma_melody.symmetry", "Symmetry", "Physics", MELODY, mc::CtlType::Float, 0.0f, 1.0f, 0.0f, 0x124, mc::CTL_NO_CC, mc::CTL_PRESET, nullptr, 0, ""},
  // chroma_rhythm: the percussive background
  {"chroma_rhythm.morph_x", "Morph X", "Morph", RHYTHM, mc::CtlType::Float, 0.0f, 1.0f, 0.5f, 0x200, 71, mc::CTL_PRESET, nullptr, 0, ""},
  {"chroma_rhythm.morph_y", "Morph Y", "Morph", RHYTHM, mc::CtlType::Float, 0.0f, 1.0f, 0.5f, 0x201, 72, mc::CTL_PRESET, nullptr, 0, ""},
  {"chroma_rhythm.orbit", "Orbit", "Morph", RHYTHM, mc::CtlType::Bool, 0.0f, 1.0f, 0.0f, 0x202, mc::CTL_NO_CC, 0, nullptr, 0, ""},
  {"chroma_rhythm.bg_level", "Bg Level", "Physics", RHYTHM, mc::CtlType::Float, 0.0f, 1.0f, 0.68f, 0x210, 73, mc::CTL_PRESET, nullptr, 0, ""},
  {"chroma_rhythm.spatial_sharp", "Spatial Sharp", "Physics", RHYTHM, mc::CtlType::Float, 0.0f, 1.0f, 0.25f, 0x211, mc::CTL_NO_CC, mc::CTL_PRESET, nullptr, 0, ""},
  {"chroma_rhythm.geo_axis", "Geo Axis", "Physics", RHYTHM, mc::CtlType::Float, 0.0f, 1.0f, 0.25f, 0x212, mc::CTL_NO_CC, mc::CTL_PRESET, nullptr, 0, ""},
  {"chroma_rhythm.ring_wave", "Ring Wave", "Physics", RHYTHM, mc::CtlType::Float, 0.0f, 1.0f, 0.35f, 0x213, mc::CTL_NO_CC, mc::CTL_PRESET, nullptr, 0, ""},
  {"chroma_rhythm.hat_shimmer", "Hat Shimmer", "Physics", RHYTHM, mc::CtlType::Float, 0.0f, 1.0f, 0.55f, 0x214, mc::CTL_NO_CC, mc::CTL_PRESET, nullptr, 0, ""},
  {"chroma_rhythm.bg_drift", "Bg Drift", "Physics", RHYTHM, mc::CtlType::Float, -1.0f, 1.0f, 0.20f, 0x215, mc::CTL_NO_CC, mc::CTL_PRESET, nullptr, 0, ""},
  {"chroma_rhythm.bg_decay", "Bg Decay", "Physics", RHYTHM, mc::CtlType::Float, 0.55f, 0.97f, 0.86f, 0x216, mc::CTL_NO_CC, mc::CTL_PRESET, nullptr, 0, ""},
  {"chroma_rhythm.color_harm", "Color Harm", "Physics", RHYTHM, mc::CtlType::Float, 0.0f, 1.0f, 0.45f, 0x217, mc::CTL_NO_CC, mc::CTL_PRESET, nullptr, 0, ""},
  {"chroma_rhythm.bg_sat", "Bg Sat", "Physics", RHYTHM, mc::CtlType::Float, 0.0f, 1.0f, 0.65f, 0x218, mc::CTL_NO_CC, mc::CTL_PRESET, nullptr, 0, ""},
  {"chroma_rhythm.fg_masking", "Fg Masking", "Physics", RHYTHM, mc::CtlType::Float, 0.0f, 1.0f, 0.58f, 0x219, mc::CTL_NO_CC, mc::CTL_PRESET, nullptr, 0, ""},
  {"chroma_rhythm.fg_gamma_pump", "Fg Gamma Pump", "Physics", RHYTHM, mc::CtlType::Float, -0.6f, 0.8f, 0.35f, 0x21A, 75, mc::CTL_PRESET, nullptr, 0, ""},
  {"chroma_rhythm.fg_hue_kick", "Fg Hue Kick", "Physics", RHYTHM, mc::CtlType::Float, -1.0f, 1.0f, 0.00f, 0x21B, mc::CTL_NO_CC, mc::CTL_PRESET, nullptr, 0, ""},
  {"chroma_rhythm.fg_shock_push", "Fg Shock Push", "Physics", RHYTHM, mc::CtlType::Float, 0.0f, 1.0f, 0.45f, 0x21C, 76, mc::CTL_PRESET, nullptr, 0, ""},
  {"chroma_rhythm.fg_sidechain", "Fg Sidechain", "Physics", RHYTHM, mc::CtlType::Float, -0.5f, 0.5f, 0.16f, 0x21D, mc::CTL_NO_CC, mc::CTL_PRESET, nullptr, 0, ""},
};

static constexpr uint16_t CONTROL_COUNT = sizeof(CONTROLS) / sizeof(CONTROLS[0]);

static const char* const MELODY_PRESETS[] = {"Oscilloscope", "Spectrogram", "Waterfall Lin", "Harmonograph", "Circular Halo", "Raindrops", "Fireworks", "Flames"};
static const char* const RHYTHM_PRESETS[] = {"Velvet Breath", "Horizon Bars", "Liquid Pulse", "Strobe Matrix", "Aurora Drift", "Heartbeat", "Shockwave", "Prism Scatter"};

static const mc::EngineDecl ENGINES[] = {
  {"chroma_melody", "Melody", 1, 8, MELODY_PRESETS},
  {"chroma_rhythm", "Rhythm", 2, 8, RHYTHM_PRESETS},
};

#ifndef CHROMAFIELD_VERSION
#define CHROMAFIELD_VERSION "0.2.0"
#endif

// Bank 0: the six snapshots, each both engines' preset controls.
static const mc::DeviceDecl CHROMAFIELD = {
  "chromafield", "ChromaField", CHROMAFIELD_VERSION, 0x01,
  CONTROLS, CONTROL_COUNT, ENGINES, 2, {0, 6, true},
};

} // namespace chroma
