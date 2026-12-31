#pragma once
// The settings of a touch surface, its notes (touch_notes.h) and its shape (touch_shape.h), as controls: a device that has one lists
// MC_BRAIN_TOUCH_ROWS after the brain's rows. NRPN numbers are pinned, as controls.h says. Pure.
#include "controls.h"

namespace mc {
namespace brain {

inline constexpr const char* TOUCH_SOUNDS[] = {"Off", "Cutoff", "Resonance", "Reverb", "Chorus", "Vibrato", "Expression", "Volume", "Macro 1", "Macro 2"};
inline constexpr const char* TOUCH_BEATS[] = {"Off", "1/4", "1/8", "1/16", "1/32", "1/8T", "1/16T"};
enum class TouchSound : uint8_t { Off, Cutoff, Resonance, Reverb, Chorus, Vibrato, Expression, Volume, Macro1, Macro2, COUNT };

// What a finger sets by where it lies: a track's sound, or what its gear or the mixer does with it.
inline constexpr const char* TOUCH_AXES[] = {"Off", "Cutoff", "Resonance", "Reverb", "Reverb time", "Chorus", "Chorus depth", "Vib rate", "Vib depth", "Attack", "Decay",
                                             "Release", "Pan", "Expression", "Volume", "Roll", "Macro 1", "Macro 2", "Aux 1", "Aux 2"};
enum class TouchAxis : uint8_t { Off, Cutoff, Resonance, Reverb, ReverbTime, Chorus, ChorusDepth, VibRate, VibDepth, Attack, Decay,
                                 Release, Pan, Expression, Volume, Roll, Macro1, Macro2, Aux1, Aux2, COUNT };
static_assert(sizeof(TOUCH_AXES) / sizeof(TOUCH_AXES[0]) == static_cast<size_t>(TouchAxis::COUNT), "an axis without its name");
// A height's sound (TOUCH_SOUNDS) is one of them.
constexpr TouchAxis axisOf(TouchSound s) {
  constexpr TouchAxis AXES[] = {TouchAxis::Off, TouchAxis::Cutoff, TouchAxis::Resonance, TouchAxis::Reverb, TouchAxis::Chorus,
                                TouchAxis::VibDepth, TouchAxis::Expression, TouchAxis::Volume, TouchAxis::Macro1, TouchAxis::Macro2};
  return AXES[static_cast<uint8_t>(s)];
}

// Pairs that belong together, a key each: left and right, up and down.
struct TouchPair {
  const char* name;
  const char* legend;
  TouchAxis x, y;
};
inline constexpr TouchPair TOUCH_PAIRS[] = {
  {"Filter", "Cutoff, Reso", TouchAxis::Cutoff, TouchAxis::Resonance}, {"Space", "Reverb, Time", TouchAxis::Reverb, TouchAxis::ReverbTime},
  {"Chorus", "Chorus, Depth", TouchAxis::Chorus, TouchAxis::ChorusDepth}, {"Vibrato", "Rate, Depth", TouchAxis::VibRate, TouchAxis::VibDepth},
  {"Envelope", "Attack, Release", TouchAxis::Attack, TouchAxis::Release}, {"Roll", "Roll, Cutoff", TouchAxis::Roll, TouchAxis::Cutoff},
  {"Macros", "Macro 1, 2", TouchAxis::Macro1, TouchAxis::Macro2}, {"Sends", "Aux 1, Aux 2", TouchAxis::Aux1, TouchAxis::Aux2}};
static constexpr uint8_t TOUCH_PAIR_COUNT = sizeof(TOUCH_PAIRS) / sizeof(TOUCH_PAIRS[0]);
inline constexpr const char* TOUCH_PAIR_NAMES[] = {"Filter", "Space", "Chorus", "Vibrato", "Envelope", "Roll", "Macros", "Sends", "Own"};
static_assert(sizeof(TOUCH_PAIR_NAMES) / sizeof(TOUCH_PAIR_NAMES[0]) == TOUCH_PAIR_COUNT + 1, "pairs differ");
inline constexpr const char* TOUCH_MODES[] = {"Notes", "Shape"};
inline constexpr const char* TOUCH_BARS[] = {"1 bar", "2 bars", "4 bars"};
inline constexpr const char* TOUCH_REACHES[] = {"This track", "FX tracks", "All"};

// The roll at a value: none, 1/4, 1/8, 1/16, a quarter of the way each; the steps it repeats.
inline constexpr const char* TOUCH_ROLLS[] = {"none", "1/4", "1/8", "1/16"};
inline constexpr uint8_t TOUCH_ROLL_STEPS[] = {0, 4, 2, 1};
constexpr uint8_t touchRoll(uint8_t v) { return static_cast<uint8_t>((v & 0x7F) / 32); }

// The block 0x050, on a device with a touch surface (its table lists MC_BRAIN_TOUCH_ROWS).
enum TouchNrpn : uint16_t { N_TOUCH_OCTAVE = 0x050, N_TOUCH_RANGE, N_TOUCH_SOUND, N_TOUCH_BEAT, N_TOUCH_HITS, N_TOUCH_LENGTH, N_TOUCH_HOLD, N_TOUCH_MODE, N_TOUCH_PAIR, N_TOUCH_X, N_TOUCH_Y, N_TOUCH_REACH, N_TOUCH_SHAPE_HOLD, N_TOUCH_MOTION, N_TOUCH_BARS, N_TOUCH_END };

#define MC_BRAIN_TOUCH_ROWS \
  {"touch.octave", "Octave", "Touch", 0, CtlType::Int, 0, 7, 3, N_TOUCH_OCTAVE, CTL_NO_CC, 0, nullptr, 0, ""}, \
  {"touch.range", "Range", "Touch", 0, CtlType::Int, 1, 3, 2, N_TOUCH_RANGE, CTL_NO_CC, 0, nullptr, 0, "oct"}, \
  {"touch.sound", "Height sets", "Touch", 0, CtlType::Enum, 0, 9, 1, N_TOUCH_SOUND, CTL_NO_CC, 0, TOUCH_SOUNDS, 10, ""}, \
  {"touch.beat", "Beat", "Touch", 0, CtlType::Enum, 0, 6, 0, N_TOUCH_BEAT, CTL_NO_CC, 0, TOUCH_BEATS, 7, ""}, \
  {"touch.hits", "Hits of 16", "Touch", 0, CtlType::Int, 1, 16, 16, N_TOUCH_HITS, CTL_NO_CC, 0, nullptr, 0, ""}, \
  {"touch.length", "Length", "Touch", 0, CtlType::Int, 5, 100, 50, N_TOUCH_LENGTH, CTL_NO_CC, 0, nullptr, 0, "%"}, \
  {"touch.hold", "Hold", "Touch", 0, CtlType::Bool, 0, 1, 0, N_TOUCH_HOLD, CTL_NO_CC, 0, nullptr, 0, ""}, \
  {"touch.mode", "Touch plays", "Touch", 0, CtlType::Enum, 0, 1, 0, N_TOUCH_MODE, CTL_NO_CC, 0, TOUCH_MODES, 2, ""}, \
  {"touch.pair", "Pair", "Touch", 0, CtlType::Enum, 0, 8, 0, N_TOUCH_PAIR, CTL_NO_CC, 0, TOUCH_PAIR_NAMES, 9, ""}, \
  {"touch.x", "Left and right", "Touch", 0, CtlType::Enum, 0, 19, 1, N_TOUCH_X, CTL_NO_CC, 0, TOUCH_AXES, 20, ""}, \
  {"touch.y", "Up and down", "Touch", 0, CtlType::Enum, 0, 19, 2, N_TOUCH_Y, CTL_NO_CC, 0, TOUCH_AXES, 20, ""}, \
  {"touch.reach", "Shape reaches", "Touch", 0, CtlType::Enum, 0, 2, 0, N_TOUCH_REACH, CTL_NO_CC, 0, TOUCH_REACHES, 3, ""}, \
  {"touch.shape_hold", "Hold the shape", "Touch", 0, CtlType::Bool, 0, 1, 0, N_TOUCH_SHAPE_HOLD, CTL_NO_CC, 0, nullptr, 0, ""}, \
  {"touch.motion", "Motion", "Touch", 0, CtlType::Bool, 0, 1, 0, N_TOUCH_MOTION, CTL_NO_CC, 0, nullptr, 0, ""}, \
  {"touch.bars", "Motion length", "Touch", 0, CtlType::Enum, 0, 2, 0, N_TOUCH_BARS, CTL_NO_CC, 0, TOUCH_BARS, 3, ""}

}  // namespace brain
}  // namespace mc
