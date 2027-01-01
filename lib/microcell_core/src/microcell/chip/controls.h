#pragma once
// The chip engines' addresses (microcell control protocol v1), on every device that carries the chip: chip_melody
// answers to NRPN 0x100-0x1FF and chip_rhythm to 0x200-0x2FF, an engine's parameter n at its block's 0x10 + n, the order
// of MelodyParam and RhythmParam. Their rows (names, ranges, CCs, factory programs) are lib/microcell_core/engines/chip.yaml,
// which tools/declare writes into each device's tables. Pinned: never renumber or reuse one. Pure.
#include "../controls.h"
#include "chip.h"
#include "presets.h"

namespace mc::chip {

static constexpr uint16_t MELODY_MACROS = 0x100, MELODY_PARAMS = 0x110;
static constexpr uint16_t RHYTHM_MACROS = 0x200, RHYTHM_PARAMS = 0x210;

}  // namespace mc::chip
