#pragma once
// protocell's controls, declared once (microcell control protocol v1): the manifest and the NRPN each answers to come
// from this table. NRPN numbers are pinned: never renumber or reuse one. The device's own are 0x000-0x0FF, the cells
// engine's 0x100-0x1FF. Pure.
#include <microcell/cells/dictionary.h>
#include <microcell/controls.h>

#include "instruments.h"
#include "output.h"

#ifndef PROTOCELL_VERSION
#define PROTOCELL_VERSION "0.1.0"  // a release sets it (docs/releases.md)
#endif

namespace protocell {

using mc::CTL_NO_CC;
using mc::CTL_PERSIST;
using mc::CtlType;

enum Nrpn : uint16_t {
  N_VOLUME = 0x001, N_GAIN = 0x002, N_ENGINE = 0x003, N_MGMT_CHANNEL = 0x020, N_PANIC = 0x030,
  N_INSTRUMENT = 0x100, N_KEYS = 0x101,
  N_KNOB = 0x110,  // the first of KNOBS
};

enum Scope : uint8_t { DEVICE = 0, CELLS = 1 };

// The two engine slots of the plan, as the `play.engine` control counts them (audio.h): the cells instruments, and the
// sine, until an engine of one's own replaces it.
enum Slot : uint8_t { SLOT_CELLS = 0, SLOT_OWN = 1, SLOTS = 2 };

static constexpr uint8_t CC_VOLUME = 7, CC_KNOB = 70;  // the knobs' are 70 to 77
static constexpr uint8_t KNOBS = 8;                    // an instrument's first eight, in the order it writes them
static constexpr uint8_t BANK_INSTRUMENTS = 1;
// The bank's programs: the instruments the firmware carries, then the slots a host fills (cells/library.h)
static constexpr uint8_t SLOT_FIRST = instruments::COUNT, PROGRAM_LAST = 127;

static const char* const GAINS[] = {"3 dB", "9 dB", "12 dB"};
static const char* const ENGINES[] = {"Cells", "Sine"};
static const char* const MGMT_CHANNELS[] = {"Off", "1", "2", "3", "4", "5", "6", "7", "8", "9", "10", "11", "12", "13", "14", "15", "16"};

static const mc::Control CONTROLS[] = {
  {"out.volume", "Volume", "Output", DEVICE, CtlType::Float, 0, 1, 0.7f, N_VOLUME, CC_VOLUME, CTL_PERSIST, nullptr, 0, ""},
  {"out.gain", "Amplifier gain", "Output", DEVICE, CtlType::Enum, 0, 2, GAIN_9DB, N_GAIN, CTL_NO_CC, CTL_PERSIST, GAINS, 3, ""},
  {"play.engine", "Engine", "Play", DEVICE, CtlType::Enum, 0, SLOTS - 1, SLOT_CELLS, N_ENGINE, CTL_NO_CC, CTL_PERSIST, ENGINES, SLOTS, ""},
  {"midi.management_channel", "Management channel", "MIDI", DEVICE, CtlType::Enum, 0, 16, 0, N_MGMT_CHANNEL, CTL_NO_CC, CTL_PERSIST, MGMT_CHANNELS, 17, ""},
  {"play.panic", "All sound off", "Play", DEVICE, CtlType::Trigger, 0, 1, 0, N_PANIC, CTL_NO_CC, 0, nullptr, 0, ""},
  {"cells.instrument", "Instrument", "Instrument", CELLS, CtlType::Int, 0, PROGRAM_LAST, 0, N_INSTRUMENT, CTL_NO_CC, CTL_PERSIST, nullptr, 0, ""},
  {"cells.keys", "Keys at once", "Instrument", CELLS, CtlType::Int, 1, 32, 12, N_KEYS, CTL_NO_CC, CTL_PERSIST, nullptr, 0, ""},
  {"cells.knob1", "Knob 1", "Knobs", CELLS, CtlType::Float, 0, 1, 0, N_KNOB + 0, CC_KNOB + 0, 0, nullptr, 0, ""},
  {"cells.knob2", "Knob 2", "Knobs", CELLS, CtlType::Float, 0, 1, 0, N_KNOB + 1, CC_KNOB + 1, 0, nullptr, 0, ""},
  {"cells.knob3", "Knob 3", "Knobs", CELLS, CtlType::Float, 0, 1, 0, N_KNOB + 2, CC_KNOB + 2, 0, nullptr, 0, ""},
  {"cells.knob4", "Knob 4", "Knobs", CELLS, CtlType::Float, 0, 1, 0, N_KNOB + 3, CC_KNOB + 3, 0, nullptr, 0, ""},
  {"cells.knob5", "Knob 5", "Knobs", CELLS, CtlType::Float, 0, 1, 0, N_KNOB + 4, CC_KNOB + 4, 0, nullptr, 0, ""},
  {"cells.knob6", "Knob 6", "Knobs", CELLS, CtlType::Float, 0, 1, 0, N_KNOB + 5, CC_KNOB + 5, 0, nullptr, 0, ""},
  {"cells.knob7", "Knob 7", "Knobs", CELLS, CtlType::Float, 0, 1, 0, N_KNOB + 6, CC_KNOB + 6, 0, nullptr, 0, ""},
  {"cells.knob8", "Knob 8", "Knobs", CELLS, CtlType::Float, 0, 1, 0, N_KNOB + 7, CC_KNOB + 7, 0, nullptr, 0, ""},
};

static constexpr uint16_t CONTROL_COUNT = sizeof(CONTROLS) / sizeof(CONTROLS[0]);

// Identity model 7 in the microcell family (ChromaField 1, ChipCell 2, SoundPal 3, 4 held by the touchscreen proposal,
// companion 5, fifth 6). The sine is a measure, not an instrument: it is no engine of the manifest's.
static const mc::EngineDecl ENGINE_DECLS[] = {
  {"cells", "Cells", BANK_INSTRUMENTS, instruments::COUNT, instruments::NAMES},
};

// What it takes from a host: instruments, of any profile an instrument of cells' own library needs
constexpr uint8_t INSTRUMENT_VOICES = 16;  // the cells library's (loader.h holds it to that; this file compiles without it, for the manifest)
static const mc::CellsDecl CELLS_DECL = {
  mc::cells::bytecode::VERSION, mc::cells::bytecode::DICTIONARY_HASH, 3, INSTRUMENT_VOICES, BANK_INSTRUMENTS, SLOT_FIRST, PROGRAM_LAST,
};

static const mc::DeviceDecl PROTOCELL = {
  "protocell", "protocell", PROTOCELL_VERSION, 0x07, CONTROLS, CONTROL_COUNT, ENGINE_DECLS, 1, {0, 0, false},
  nullptr, 0, nullptr, 0, nullptr, &CELLS_DECL,
};

}  // namespace protocell
