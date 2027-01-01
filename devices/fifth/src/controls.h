#pragma once
// fifth's controls: the brain's (microcell/brain/controls.h, where the NRPN blocks are named). Its own
// (bus D among a track's routes; the screen, the host, the card) come with its pages, in blocks no brain control uses. The
// manifest and what cell-universe's driver reads come from this table. Pure.
#include <microcell/brain/card_folders.h>
#include <microcell/brain/controls.h>
#include <microcell/brain/touch_rows.h>
#include <microcell/cells/dictionary.h>
#include <microcell/chip/presets.h>
#include <microcell/files/files.h>

#include "cells/instruments.h"
#include "cells/parts.h"
#include "face_json.h"

#ifndef FIFTH_VERSION
#define FIFTH_VERSION "0.0.0-dev"  // never bumped by hand: the build of a push or a tag sets it (docs/releases.md)
#endif

namespace fifth {

using namespace mc::brain;

static const mc::Control CONTROLS[] = {MC_BRAIN_CONTROL_ROWS_FOR(ROUTES_ABCDEF), MC_BRAIN_TOUCH_ROWS, MC_BRAIN_AUX_ROWS, MC_BRAIN_KNOB_ROWS, MC_BRAIN_CHAIN_ROWS, MC_BRAIN_ALSO_ROWS(ROUTES_ABCDEF)};

static constexpr uint16_t CONTROL_COUNT = sizeof(CONTROLS) / sizeof(CONTROLS[0]);

// Its own sound: the Cells route's instruments, the built-in ones bank 1's first programs (cells/instruments.h), and the
// Chip route's two engines, chip_melody's presets on any channel but 10 and chip_rhythm's kits on 10 (chip_sound.h). On
// fifth the route chooses the engine and no bank is read; the chip's banks are 2 and 3 here so that no two engines of
// one manifest share one (ChipCell's are 1 and 2).
static const mc::EngineDecl ENGINE_DECLS[] = {
  {"cells", "Cells", cells::BANK, cells::instruments::COUNT, cells::instruments::NAMES},
  {"chip_melody", "Chip melody", 2, mc::chip::MELODY_PRESET_COUNT, mc::chip::MELODY_PRESET_NAMES},
  {"chip_rhythm", "Chip rhythm", 3, mc::chip::RHYTHM_PRESET_COUNT, mc::chip::RHYTHM_PRESET_NAMES},
};
static_assert(cells::instruments::COUNT <= cells::SLOT_FIRST, "the built-in instruments before the slots");

// What it takes from a host (cells/slots.h): instruments and processors, of any profile cells' own library needs, into
// slots SLOT_FIRST to PROGRAM_LAST of the same bank; a processor plays in a track's chain (cells/chains.h), three links
// a track. No whole plays.
static const mc::CellsDecl CELLS_DECL = {
  mc::cells::bytecode::VERSION, mc::cells::bytecode::DICTIONARY_HASH, 4, cells::INSTRUMENT_VOICES, cells::BANK, cells::SLOT_FIRST, cells::PROGRAM_LAST,
  0, 0, 0, 0, 0, 0, 0, nullptr, mc::brain::TRACK_CHAIN, mc::brain::TRACK_CHAIN_STEPS,  // (no processors by channel, no patterns, no whole plays: chains)
};

// What a host reaches on its card by path (card_folders.h)
static const mc::FilesDecl FILES_DECL = {mc::brain::card::FOLDERS, mc::brain::card::KIND_COUNT, mc::files::LARGEST};

// Identity model 6 in the microcell family (ChromaField 1, ChipCell 2, SoundPal 3, 4 held by
// the touchscreen proposal, companion 5). No program banks, as companion.
static const mc::DeviceDecl FIFTH = {
  "fifth", "fifth", FIFTH_VERSION, 0x06,
  CONTROLS, CONTROL_COUNT, ENGINE_DECLS, sizeof(ENGINE_DECLS) / sizeof(ENGINE_DECLS[0]), {0, 0, false}, nullptr, 0, nullptr, 0,
  FACE_JSON,  // layouts/face.json: the manifest carries it as "layouts":{"face":...}
  &CELLS_DECL,
  nullptr,  // no stage
  &FILES_DECL,
};

}  // namespace fifth
