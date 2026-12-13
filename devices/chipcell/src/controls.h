#pragma once
// ChipCell's controls, declared once (microcell control protocol v1). The manifest, the NRPN each
// control answers to, /api/params, the web page and what a snapshot holds all come from this table.
// NRPN numbers are pinned: never renumber or reuse one; add new ones at the end of their block
// (device 0x000-0x0FF here; chip_melody 0x100-0x1FF and chip_rhythm 0x200-0x2FF, with the factory
// presets, in the library's microcell/chip/controls.h and presets.h, shared with SoundPal Color).
// Pure: the native tests and the demo renderer include it.
#include <microcell/chip/controls.h>
#include <microcell/controls.h>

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

using namespace mc::chip;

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

  // chip_melody and chip_rhythm: the macros, then the sound (microcell/chip/controls.h)
  MC_CHIP_ENGINE_CONTROLS(MELODY, RHYTHM),
};

static constexpr uint16_t CONTROL_COUNT = sizeof(CONTROLS) / sizeof(CONTROLS[0]);

static const mc::EngineDecl ENGINES[] = {
  MC_CHIP_ENGINE_DECLS,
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
