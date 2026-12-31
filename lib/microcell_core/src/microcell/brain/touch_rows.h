#pragma once
// The settings of a touch surface (touch.h), as controls: a device that has one lists MC_BRAIN_TOUCH_ROWS
// after the brain's rows. NRPN numbers are pinned, as controls.h says, and an axis keeps its place in the
// list. The presets' defaults, and what lies where on the surface, which the screen draws and the brain
// plays from. Pure.
#include "../gear/gm.h"
#include "../keys/chords.h"
#include "../keys/columns.h"
#include "controls.h"

namespace mc {
namespace brain {

inline constexpr const char* TOUCH_BEATS[] = {"Off", "1/4", "1/8", "1/16", "1/32", "1/8T", "1/16T"};
// What a way across the surface sets: the note, the chord over it, or a value of a track's sound or of
// what its gear and the mixer do with it.
inline constexpr const char* TOUCH_AXES[] = {"Off", "Cutoff", "Resonance", "Reverb", "Reverb time", "Chorus", "Chorus depth", "Vib rate", "Vib depth", "Attack", "Decay",
                                             "Release", "Pan", "Expression", "Volume", "Roll", "Macro 1", "Macro 2", "Aux 1", "Aux 2", "Notes", "Chords"};
enum class TouchAxis : uint8_t { Off, Cutoff, Resonance, Reverb, ReverbTime, Chorus, ChorusDepth, VibRate, VibDepth, Attack, Decay,
                                 Release, Pan, Expression, Volume, Roll, Macro1, Macro2, Aux1, Aux2, Notes, Chords, COUNT };
static_assert(sizeof(TOUCH_AXES) / sizeof(TOUCH_AXES[0]) == static_cast<size_t>(TouchAxis::COUNT), "an axis without its name");
constexpr bool sings(TouchAxis a) { return a == TouchAxis::Notes || a == TouchAxis::Chords; }
constexpr bool isValue(TouchAxis a) { return a != TouchAxis::Off && !sings(a); }

inline constexpr const char* TOUCH_BARS[] = {"1 bar", "2 bars", "4 bars"};
inline constexpr const char* TOUCH_REACHES[] = {"This track", "FX tracks", "All"};
inline constexpr const char* TOUCH_CHORDS[] = {"Thirds", "Rich", "Open"};
static_assert(sizeof(TOUCH_CHORDS) / sizeof(TOUCH_CHORDS[0]) == static_cast<size_t>(mc::keys::ChordKind::COUNT), "a kind of chord without its name");

// The roll at a value: none, 1/4, 1/8, 1/16, a quarter of the way each; the steps it repeats.
inline constexpr const char* TOUCH_ROLLS[] = {"none", "1/4", "1/8", "1/16"};
inline constexpr uint8_t TOUCH_ROLL_STEPS[] = {0, 4, 2, 1};
constexpr uint8_t touchRoll(uint8_t v) { return static_cast<uint8_t>((v & 0x7F) / 32); }

// The block 0x050, on a device with a touch surface. 0x052, 0x057, 0x058 and 0x05C were the notes' height,
// the two modes, the pairs and the shape's own hold (fifth 0.0.0-next.9 to 11), and stay unused.
enum TouchNrpn : uint16_t {
  N_TOUCH_OCTAVE = 0x050, N_TOUCH_RANGE = 0x051, N_TOUCH_BEAT = 0x053, N_TOUCH_HITS = 0x054, N_TOUCH_LENGTH = 0x055, N_TOUCH_HOLD = 0x056,
  N_TOUCH_X = 0x059, N_TOUCH_Y = 0x05A, N_TOUCH_REACH_X = 0x05B, N_TOUCH_MOTION = 0x05D, N_TOUCH_BARS = 0x05E, N_TOUCH_CHORDS = 0x05F,
  N_TOUCH_REACH_Y = 0x060, N_TOUCH_PRESET = 0x061, N_TOUCH_END
};

// A preset: the axes and their settings, under a name; Hold and Motion are the moment's and not in it.
static constexpr uint8_t TOUCH_PRESET_COUNT = 12, TOUCH_PRESET_NAME = 12;
inline constexpr uint16_t TOUCH_PRESET_FIELDS[] = {N_TOUCH_X, N_TOUCH_Y, N_TOUCH_REACH_X, N_TOUCH_REACH_Y, N_TOUCH_OCTAVE, N_TOUCH_RANGE,
                                                   N_TOUCH_CHORDS, N_TOUCH_BEAT, N_TOUCH_HITS, N_TOUCH_LENGTH, N_TOUCH_BARS};
static constexpr uint8_t TOUCH_FIELD_COUNT = sizeof(TOUCH_PRESET_FIELDS) / sizeof(TOUCH_PRESET_FIELDS[0]);
struct TouchPreset {
  char name[TOUCH_PRESET_NAME + 1] = "";
  uint8_t values[TOUCH_FIELD_COUNT] = {};
  TouchAxis axis(uint8_t k) const { return static_cast<TouchAxis>(values[k & 1]); }
};
constexpr TouchPreset touchPreset(const char* name, TouchAxis x, TouchAxis y) {
  TouchPreset p;
  for (uint8_t i = 0; name[i] && i < TOUCH_PRESET_NAME; ++i) p.name[i] = name[i];
  const uint8_t v[TOUCH_FIELD_COUNT] = {static_cast<uint8_t>(x), static_cast<uint8_t>(y), 0, 0, 3, 2, 0, 0, 16, 50, 0};
  for (uint8_t i = 0; i < TOUCH_FIELD_COUNT; ++i) p.values[i] = v[i];
  return p;
}
inline constexpr TouchPreset TOUCH_DEFAULTS[TOUCH_PRESET_COUNT] = {
  touchPreset("Notes", TouchAxis::Notes, TouchAxis::Cutoff),        touchPreset("Chords", TouchAxis::Notes, TouchAxis::Chords),
  touchPreset("Filter", TouchAxis::Cutoff, TouchAxis::Resonance),   touchPreset("Space", TouchAxis::Reverb, TouchAxis::ReverbTime),
  touchPreset("Chorus", TouchAxis::Chorus, TouchAxis::ChorusDepth), touchPreset("Vibrato", TouchAxis::VibRate, TouchAxis::VibDepth),
  touchPreset("Envelope", TouchAxis::Attack, TouchAxis::Release),   touchPreset("Roll", TouchAxis::Roll, TouchAxis::Cutoff),
  touchPreset("Macros", TouchAxis::Macro1, TouchAxis::Macro2),      touchPreset("Sends", TouchAxis::Aux1, TouchAxis::Aux2),
  touchPreset("Own 1", TouchAxis::Notes, TouchAxis::Reverb),        touchPreset("Own 2", TouchAxis::Chords, TouchAxis::Cutoff)};

// What lies where: the notes side by side on one way (up at most eight, so each can still be met), the
// chords in zones on the other. Chords without notes lie over the octave's root. Drums have no chords.
struct TouchMap {
  TouchAxis x = TouchAxis::Notes, y = TouchAxis::Cutoff;
  bool drums = false;
  uint8_t root = 48;
  mc::ScaleType scale = mc::ScaleType::Major;
  mc::keys::ChordKind kind = mc::keys::ChordKind::Thirds;
  mc::keys::Columns notes;
  static constexpr uint8_t ROWS_MAX = 8;

  TouchMap() = default;
  TouchMap(TouchAxis ax, TouchAxis ay, bool onDrums, uint8_t octave, uint8_t range, uint8_t chords, uint8_t keyRoot, mc::ScaleType s)
      : x(ax), y(ay == ax ? TouchAxis::Off : ay), drums(onDrums), root(keyRoot), scale(s), kind(static_cast<mc::keys::ChordKind>(chords)) {
    if (drums) {
      for (uint8_t l = 0; l < 16; ++l) notes.notes[notes.count++] = mc::gm::DRUM_PAD_NOTES[(l + 8) % 16];  // from the kick, as the lanes lie
    } else {
      notes = mc::keys::scaleColumns(octave, root, scale, range);
    }
    if (y == TouchAxis::Notes && notes.count > ROWS_MAX) notes.count = ROWS_MAX;
  }
  bool plays() const { return sings(x) || sings(y); }
  // The steps of a way (0 across, 1 up), 0 where it is a value's or nothing's.
  uint8_t steps(uint8_t way) const {
    const TouchAxis a = way ? y : x;
    return a == TouchAxis::Notes ? notes.count : a == TouchAxis::Chords ? mc::keys::CHORD_ZONES : 0;
  }
  static uint8_t stepAt(uint8_t v, uint8_t steps) { return static_cast<uint8_t>((v & 0x7F) * steps / 128); }
  static uint8_t middle(uint8_t step, uint8_t steps) { return static_cast<uint8_t>((step * 128 + 64) / steps); }
  uint8_t noteAt(uint8_t vx, uint8_t vy) const {
    const int way = x == TouchAxis::Notes ? 0 : y == TouchAxis::Notes ? 1 : -1;
    return !notes.count ? 0 : way < 0 ? notes.notes[0] : notes.notes[stepAt(way ? vy : vx, notes.count)];
  }
  // The chord's zone there, -1 for the note alone.
  int zoneAt(uint8_t vx, uint8_t vy) const {
    const int way = x == TouchAxis::Chords ? 0 : y == TouchAxis::Chords ? 1 : -1;
    return way < 0 || drums ? -1 : stepAt(way ? vy : vx, mc::keys::CHORD_ZONES);
  }
  // The notes a finger there plays; how many.
  uint8_t at(uint8_t vx, uint8_t vy, uint8_t out[mc::keys::CHORD_NOTES]) const {
    if (!plays() || !notes.count) return 0;
    const int zone = zoneAt(vx, vy);
    out[0] = noteAt(vx, vy);
    return zone < 0 ? 1 : mc::keys::chordOn(out[0], root, scale, kind, static_cast<uint8_t>(zone), out);
  }
};

#define MC_BRAIN_TOUCH_ROWS \
  {"touch.preset", "Touch preset", "Touch", 0, CtlType::Int, 1, 12, 1, N_TOUCH_PRESET, CTL_NO_CC, 0, nullptr, 0, ""}, \
  {"touch.x", "Across", "Touch", 0, CtlType::Enum, 0, 21, 20, N_TOUCH_X, CTL_NO_CC, 0, TOUCH_AXES, 22, ""}, \
  {"touch.y", "Up", "Touch", 0, CtlType::Enum, 0, 21, 1, N_TOUCH_Y, CTL_NO_CC, 0, TOUCH_AXES, 22, ""}, \
  {"touch.reach", "Across reaches", "Touch", 0, CtlType::Enum, 0, 2, 0, N_TOUCH_REACH_X, CTL_NO_CC, 0, TOUCH_REACHES, 3, ""}, \
  {"touch.reach_y", "Up reaches", "Touch", 0, CtlType::Enum, 0, 2, 0, N_TOUCH_REACH_Y, CTL_NO_CC, 0, TOUCH_REACHES, 3, ""}, \
  {"touch.octave", "Octave", "Touch", 0, CtlType::Int, 0, 7, 3, N_TOUCH_OCTAVE, CTL_NO_CC, 0, nullptr, 0, ""}, \
  {"touch.range", "Range", "Touch", 0, CtlType::Int, 1, 3, 2, N_TOUCH_RANGE, CTL_NO_CC, 0, nullptr, 0, "oct"}, \
  {"touch.chords", "Chords", "Touch", 0, CtlType::Enum, 0, 2, 0, N_TOUCH_CHORDS, CTL_NO_CC, 0, TOUCH_CHORDS, 3, ""}, \
  {"touch.beat", "Beat", "Touch", 0, CtlType::Enum, 0, 6, 0, N_TOUCH_BEAT, CTL_NO_CC, 0, TOUCH_BEATS, 7, ""}, \
  {"touch.hits", "Hits of 16", "Touch", 0, CtlType::Int, 1, 16, 16, N_TOUCH_HITS, CTL_NO_CC, 0, nullptr, 0, ""}, \
  {"touch.length", "Length", "Touch", 0, CtlType::Int, 5, 100, 50, N_TOUCH_LENGTH, CTL_NO_CC, 0, nullptr, 0, "%"}, \
  {"touch.bars", "Motion length", "Touch", 0, CtlType::Enum, 0, 2, 0, N_TOUCH_BARS, CTL_NO_CC, 0, TOUCH_BARS, 3, ""}, \
  {"touch.motion", "Motion", "Touch", 0, CtlType::Bool, 0, 1, 0, N_TOUCH_MOTION, CTL_NO_CC, 0, nullptr, 0, ""}, \
  {"touch.hold", "Hold", "Touch", 0, CtlType::Bool, 0, 1, 0, N_TOUCH_HOLD, CTL_NO_CC, 0, nullptr, 0, ""}

}  // namespace brain
}  // namespace mc
