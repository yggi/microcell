#pragma once
// Companion's controls: the brain's (microcell/brain/controls.h, where the NRPN blocks are named) and
// nothing of its own. The manifest, the NRPN each control answers to on the configuration port, and
// what cell-universe's driver reads all come from this table. Pure: the native tests include it.
#include <microcell/brain/controls.h>

namespace companion {

using namespace mc::brain;

static const mc::Control CONTROLS[] = {MC_BRAIN_CONTROL_ROWS};

static constexpr uint16_t CONTROL_COUNT = sizeof(CONTROLS) / sizeof(CONTROLS[0]);

#ifndef COMPANION_VERSION
#define COMPANION_VERSION "3.2.0"
#endif

// Identity model 5 in the microcell family (ChromaField 1, ChipCell 2, SoundPal Color 3; 4 is held by
// the touchscreen proposal). No engines, no program banks: its state is its tracks and its gear's.
static const mc::DeviceDecl COMPANION = {
  "companion", "KeyCompanion", COMPANION_VERSION, 0x05,
  CONTROLS, CONTROL_COUNT, nullptr, 0, {0, 0, false},
};

}  // namespace companion
