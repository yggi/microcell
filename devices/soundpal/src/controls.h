#pragma once
// SoundPal's controls, inputs and default routes (microcell control protocol v1), declared in device.microcell and written as
// tables in declared.h: the manifest, the NRPN each control answers to, the web page, what NVS keeps and what a snapshot
// holds come from them. The chip's blocks of addresses and its presets are the library's. Pure: the native tests
// include it.
#include <microcell/chip/controls.h>

#include "declared.h"
#include "play.h"

namespace soundpal {
using namespace mc::chip;
static_assert(INPUT_DECL_COUNT == INPUT_COUNT, "device.microcell's inputs and play.h's InputIndex disagree");
static_assert(sizeof(OPT_PLAY_SCALE) / sizeof(OPT_PLAY_SCALE[0]) == SCALE_COUNT, "device.microcell's scales and play.h's disagree");
}  // namespace soundpal
