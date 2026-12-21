#pragma once
// protocell's controls, declared once (microcell control protocol v1): the manifest and the NRPN each answers to come
// from this table. NRPN numbers are pinned: never renumber or reuse one. The device's own are 0x000-0x0FF; the engine
// slots' come with the cells instruments (step 2). Pure.
#include <microcell/controls.h>

#include "output.h"

#ifndef PROTOCELL_VERSION
#define PROTOCELL_VERSION "0.1.0"  // a release sets it (docs/releases.md)
#endif

namespace protocell {

using mc::CTL_NO_CC;
using mc::CTL_PERSIST;
using mc::CtlType;

enum Nrpn : uint16_t { N_VOLUME = 0x001, N_GAIN = 0x002, N_MGMT_CHANNEL = 0x020, N_PANIC = 0x030 };

static constexpr uint8_t CC_VOLUME = 7;

static const char* const GAINS[] = {"3 dB", "9 dB", "12 dB"};
static const char* const MGMT_CHANNELS[] = {"Off", "1", "2", "3", "4", "5", "6", "7", "8", "9", "10", "11", "12", "13", "14", "15", "16"};

static const mc::Control CONTROLS[] = {
  {"out.volume", "Volume", "Output", 0, CtlType::Float, 0, 1, 0.7f, N_VOLUME, CC_VOLUME, CTL_PERSIST, nullptr, 0, ""},
  {"out.gain", "Amplifier gain", "Output", 0, CtlType::Enum, 0, 2, GAIN_9DB, N_GAIN, CTL_NO_CC, CTL_PERSIST, GAINS, 3, ""},
  {"midi.management_channel", "Management channel", "MIDI", 0, CtlType::Enum, 0, 16, 0, N_MGMT_CHANNEL, CTL_NO_CC, CTL_PERSIST, MGMT_CHANNELS, 17, ""},
  {"play.panic", "All sound off", "Play", 0, CtlType::Trigger, 0, 1, 0, N_PANIC, CTL_NO_CC, 0, nullptr, 0, ""},
};

static constexpr uint16_t CONTROL_COUNT = sizeof(CONTROLS) / sizeof(CONTROLS[0]);

// Identity model 7 in the microcell family (ChromaField 1, ChipCell 2, SoundPal 3, 4 held by the touchscreen proposal,
// companion 5, fifth 6). No engine is declared yet: the sine is the hardware test's.
static const mc::DeviceDecl PROTOCELL = {
  "protocell", "protocell", PROTOCELL_VERSION, 0x07, CONTROLS, CONTROL_COUNT, nullptr, 0, {0, 0, false},
};

}  // namespace protocell
