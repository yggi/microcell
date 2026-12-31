#pragma once
// fifth's controls: the brain's (microcell/brain/controls.h, where the NRPN blocks are named). Its own
// (bus D among a track's routes; the screen, the host, the card) come with its pages, in blocks no brain control uses. The
// manifest and what cell-universe's driver reads come from this table. Pure.
#include <microcell/brain/controls.h>
#include <microcell/brain/touch_rows.h>
#include <microcell/cells/dictionary.h>

#include "cells/instruments.h"
#include "cells/parts.h"
#include "face_json.h"

#ifndef FIFTH_VERSION
#define FIFTH_VERSION "0.0.0-next.13"  // a release sets it (docs/releases.md)
#endif

namespace fifth {

using namespace mc::brain;

static const mc::Control CONTROLS[] = {MC_BRAIN_CONTROL_ROWS_FOR(ROUTES_ABCDE), MC_BRAIN_TOUCH_ROWS, MC_BRAIN_AUX_ROWS};

static constexpr uint16_t CONTROL_COUNT = sizeof(CONTROLS) / sizeof(CONTROLS[0]);

// Its own sound: the Cells route's instruments, the built-in ones bank 1's first programs (cells/instruments.h)
static const mc::EngineDecl ENGINE_DECLS[] = {
  {"cells", "Cells", cells::BANK, cells::instruments::COUNT, cells::instruments::NAMES},
};
static_assert(cells::instruments::COUNT <= cells::SLOT_FIRST, "the built-in instruments before the slots");

// What it takes from a host (cells/slots.h): instruments, of any profile cells' own library needs, into slots
// SLOT_FIRST to PROGRAM_LAST of the same bank. No processors and no whole plays yet (the plan's steps 5 and 6).
static const mc::CellsDecl CELLS_DECL = {
  mc::cells::bytecode::VERSION, mc::cells::bytecode::DICTIONARY_HASH, 4, cells::INSTRUMENT_VOICES, cells::BANK, cells::SLOT_FIRST, cells::PROGRAM_LAST,
};

// Identity model 6 in the microcell family (ChromaField 1, ChipCell 2, SoundPal 3, 4 held by
// the touchscreen proposal, companion 5). No program banks, as companion.
static const mc::DeviceDecl FIFTH = {
  "fifth", "fifth", FIFTH_VERSION, 0x06,
  CONTROLS, CONTROL_COUNT, ENGINE_DECLS, 1, {0, 0, false}, nullptr, 0, nullptr, 0,
  FACE_JSON,  // layouts/face.json: the manifest carries it as "layouts":{"face":...}
  &CELLS_DECL,
};

}  // namespace fifth
