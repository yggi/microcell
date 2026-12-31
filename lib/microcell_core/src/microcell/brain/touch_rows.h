#pragma once
// The settings of a touch surface's notes (touch_notes.h), as controls: a device that has one lists
// MC_BRAIN_TOUCH_ROWS after the brain's rows. NRPN numbers are pinned, as controls.h says. Pure.
#include "controls.h"

namespace mc {
namespace brain {

inline constexpr const char* TOUCH_SOUNDS[] = {"Off", "Cutoff", "Resonance", "Reverb", "Chorus", "Vibrato", "Expression", "Volume", "Macro 1", "Macro 2"};
inline constexpr const char* TOUCH_BEATS[] = {"Off", "1/4", "1/8", "1/16", "1/32", "1/8T", "1/16T"};
enum class TouchSound : uint8_t { Off, Cutoff, Resonance, Reverb, Chorus, Vibrato, Expression, Volume, Macro1, Macro2, COUNT };

// The block 0x050, on a device with a touch surface (its table lists MC_BRAIN_TOUCH_ROWS).
enum TouchNrpn : uint16_t { N_TOUCH_OCTAVE = 0x050, N_TOUCH_RANGE, N_TOUCH_SOUND, N_TOUCH_BEAT, N_TOUCH_HITS, N_TOUCH_LENGTH, N_TOUCH_HOLD, N_TOUCH_END };

#define MC_BRAIN_TOUCH_ROWS \
  {"touch.octave", "Octave", "Touch", 0, CtlType::Int, 0, 7, 3, N_TOUCH_OCTAVE, CTL_NO_CC, 0, nullptr, 0, ""}, \
  {"touch.range", "Range", "Touch", 0, CtlType::Int, 1, 3, 2, N_TOUCH_RANGE, CTL_NO_CC, 0, nullptr, 0, "oct"}, \
  {"touch.sound", "Height sets", "Touch", 0, CtlType::Enum, 0, 9, 1, N_TOUCH_SOUND, CTL_NO_CC, 0, TOUCH_SOUNDS, 10, ""}, \
  {"touch.beat", "Beat", "Touch", 0, CtlType::Enum, 0, 6, 0, N_TOUCH_BEAT, CTL_NO_CC, 0, TOUCH_BEATS, 7, ""}, \
  {"touch.hits", "Hits of 16", "Touch", 0, CtlType::Int, 1, 16, 16, N_TOUCH_HITS, CTL_NO_CC, 0, nullptr, 0, ""}, \
  {"touch.length", "Length", "Touch", 0, CtlType::Int, 5, 100, 50, N_TOUCH_LENGTH, CTL_NO_CC, 0, nullptr, 0, "%"}, \
  {"touch.hold", "Hold", "Touch", 0, CtlType::Bool, 0, 1, 0, N_TOUCH_HOLD, CTL_NO_CC, 0, nullptr, 0, ""}

}  // namespace brain
}  // namespace mc
