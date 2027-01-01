#pragma once
// ChipCell's controls (microcell control protocol v1), declared in device.microcell and written as tables in declared.h: the
// manifest, the NRPN each control answers to, the web page and what a snapshot holds all come from them. The chip's
// blocks of addresses and its presets are the library's, shared with SoundPal. Pure: the native tests and the demo
// renderer include it.
#include <microcell/chip/controls.h>

#include "declared.h"

namespace chipcell {
using namespace mc::chip;
}  // namespace chipcell
