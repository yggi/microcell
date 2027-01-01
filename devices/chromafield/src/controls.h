#pragma once
// ChromaField's controls (microcell control protocol v1), declared in device.microcell and written as tables in declared.h:
// the manifest served at /api/manifest and over SysEx, the NRPN each control answers to, /api/params, the web page's
// engine sliders, and what a snapshot or an engine preset holds.
#include <microcell/chroma/field.h>

#include "declared.h"

namespace chroma {
// Each engine's block of addresses: its morph pad, then its parameters in field.h's order.
static constexpr uint16_t MELODY_MORPH = 0x100, MELODY_PARAMS = 0x110;
static constexpr uint16_t RHYTHM_MORPH = 0x200, RHYTHM_PARAMS = 0x210;
}  // namespace chroma
