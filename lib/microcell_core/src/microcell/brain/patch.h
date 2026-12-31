#pragma once
// A patch: one track's sound, kept apart from any set so it can be loaded into another track or another
// set (fifth keeps them on its card, /patches/<for>/<name>.json), and the default each of the SAM2695's
// built-in instruments and drum kits starts from (defaultPatch).
//
//   {"format":"microcell-patch","version":1,"name":"Dub bass","for":"sam2695",
//    "set":{"bank":0,"program":38,"reverb":12,"cutoff":44, ...}}
//
// `set` says values by their place in a track, a track's control id without the track ("t3.cutoff" is
// "cutoff"): a cell-universe layer's `set` (its decision 210) without the page and the track, so that
// `[[devices/fifth]].t3.` before each key makes the one the other. `for` says what plays it: the
// SAM2695's melodic parts, its drum part, external gear, or a device's own engines: a cells instrument
// (fifth's Cells route, its knobs "k1" to "k8" as the track's knob controls are) or the chip.
// A cells patch names its instrument too ("instrument":"electric_piano"): slots are filled anew, so a
// load finds the program that plays that instrument now, and refuses where none does (patch_io.h).
//
//   {"format":"microcell-patch","version":1,"name":"Glass keys","for":"cells","instrument":"electric_piano",
//    "set":{"program":14,"k1":80,"k2":40}}
// A patch holds the sound alone: level, pan and expression are the mix's and the hands', the route and
// the channel the rig's, gate, swing and the rest the pattern's. Written whole, so it sounds the same
// after a firmware whose defaults differ; read forgivingly: a value not said is the built-in's default.
//
// Pure: the native tests include it; the brain side is patch_io.h.
#include <cstdint>
#include <cstring>
#include <string>

#include <microcell/gear/gm.h>

#include "controls.h"
#include "set.h"

namespace mc {
namespace brain {

static constexpr int PATCH_FORMAT_VERSION = 1;

// What plays a patch; also the name of its folder on the card.
enum class PatchFor : uint8_t { Sam, SamDrums, External, Cells, Chip, COUNT };
inline constexpr const char* PATCH_FOR[] = {"sam2695", "sam2695-drums", "external", "cells", "chip"};

// The values a patch may hold, in the order they are given to a track.
static constexpr uint8_t PATCH_KNOB = 0x80;  // a PatchParam's `track` past it: the track's knob (track - PATCH_KNOB)
struct PatchParam {
  uint8_t track;      // its TrackParam, or PATCH_KNOB + its knob
  const char* id;     // its place: the track's control id without the track
  const char* label;
  uint8_t neutral;    // the value that leaves the instrument as it is
  bool sam, external; // whether a patch for one holds it
  bool cells = false, chip = false;
};
inline constexpr PatchParam PATCH_PARAMS[] = {
  {TP_BANK, "bank", "Bank", 0, true, true},
  {TP_PROGRAM, "program", "Program", 0, true, true, true, true},
  {TP_REVERB, "reverb", "Reverb", 40, true, true},
  {TP_CHORUS, "chorus", "Chorus", 0, true, true},
  // (the chip reads these as the SAM2695 does, about its preset's own: lib chip/engine.h)
  {TP_CUTOFF, "cutoff", "Cutoff", 64, true, true, false, true},
  {TP_RESONANCE, "resonance", "Resonance", 64, true, true, false, true},
  {TP_ATTACK, "attack", "Attack", 64, true, true, false, true},
  {TP_DECAY, "decay", "Decay", 64, true, true, false, true},
  {TP_RELEASE, "release", "Release", 64, true, true, false, true},
  {TP_GLIDE, "glide", "Glide", 0, true, true, false, true},
  {TP_VIB_RATE, "vib_rate", "Vibrato rate", 64, true, true, false, true},
  {TP_VIB_DEPTH, "vib_depth", "Vibrato depth", 64, true, true, false, true},
  {TP_VIB_DELAY, "vib_delay", "Vibrato delay", 64, true, true, false, true},
  // CC 80 and 81, which choose the reverb's and the chorus's type on the SAM2695: external gear's alone
  {TP_MACRO1, "macro1", "Macro 1", 64, false, true},
  {TP_MACRO2, "macro2", "Macro 2", 64, false, true},
  // a cells instrument's knobs, by their place (the instrument named beside them says what each turns);
  // unsaid, a knob stays where its instrument writes it
  {PATCH_KNOB + 0, "k1", "Knob 1", 64, false, false, true},
  {PATCH_KNOB + 1, "k2", "Knob 2", 64, false, false, true},
  {PATCH_KNOB + 2, "k3", "Knob 3", 64, false, false, true},
  {PATCH_KNOB + 3, "k4", "Knob 4", 64, false, false, true},
  {PATCH_KNOB + 4, "k5", "Knob 5", 64, false, false, true},
  {PATCH_KNOB + 5, "k6", "Knob 6", 64, false, false, true},
  {PATCH_KNOB + 6, "k7", "Knob 7", 64, false, false, true},
  {PATCH_KNOB + 7, "k8", "Knob 8", 64, false, false, true},
};
static constexpr uint8_t PATCH_PARAM_COUNT = sizeof(PATCH_PARAMS) / sizeof(PATCH_PARAMS[0]);
static constexpr uint8_t PATCH_BANK = 0, PATCH_PROGRAM = 1, PATCH_REVERB = 2, PATCH_CHORUS = 3;

// Whether a patch for `what` holds the value: the drum part has kits, never a bank.
inline bool patchHolds(PatchFor what, uint8_t param) {
  const PatchParam& p = PATCH_PARAMS[param];
  if (what == PatchFor::External) return p.external;
  if (what == PatchFor::Cells) return p.cells;
  if (what == PatchFor::Chip) return p.chip;
  return p.sam && !(what == PatchFor::SamDrums && p.track == TP_BANK);
}

struct Patch {
  static constexpr int16_t UNSAID = -1;
  std::string name;
  PatchFor what = PatchFor::Sam;
  std::string instrument;  // a cells patch's: the instrument its program played when it was taken
  int16_t values[PATCH_PARAM_COUNT];  // PATCH_PARAMS' order; UNSAID where the patch says nothing

  Patch() { for (auto& v : values) v = UNSAID; }
  uint8_t program() const { return values[PATCH_PROGRAM] < 0 ? 0 : static_cast<uint8_t>(values[PATCH_PROGRAM]); }
};

// The default of a built-in instrument (or, `drums`, of a kit): the ROM's sound untouched, sent to the
// reverb and the chorus as much as its family usually is. Chosen by convention, not yet by ear on a SAM2695.
inline Patch defaultPatch(uint8_t program, bool drums) {
  struct Sends { uint8_t reverb, chorus; };
  static constexpr Sends FAMILY[16] = {
    {40, 0},  {56, 0},  {32, 24}, {40, 16},  // Piano, ChromPerc, Organ, Guitar
    {12, 0},  {56, 16}, {64, 24}, {48, 0},   // Bass, Strings, Ensemble, Brass
    {48, 0},  {56, 0},  {40, 24}, {72, 40},  // Reed, Pipe, SynthLead, SynthPad
    {80, 40}, {40, 0},  {32, 0},  {40, 0},   // SynthFX, Ethnic, Percuss, SoundFX
  };
  Patch p;
  p.what = drums ? PatchFor::SamDrums : PatchFor::Sam;
  program = drums ? mc::gm::sanitizeDrumKit(program) : static_cast<uint8_t>(program & 127);
  p.name = drums ? mc::gm::drumKitName(program) : mc::gm::PATCH_NAMES[program];
  for (uint8_t i = 0; i < PATCH_PARAM_COUNT; ++i)
    if (patchHolds(p.what, i)) p.values[i] = PATCH_PARAMS[i].neutral;
  Sends s = drums ? Sends{24, 0} : FAMILY[program / 8];
  if (drums) {
    if (program == 48) s.reverb = 56;                  // the orchestra's kit, in its hall
  } else if (program == 4 || program == 5) {
    s.chorus = 48;                                     // the electric pianos
  } else if (program == 19) {
    s = {80, 0};                                       // the church organ
  }
  p.values[PATCH_PROGRAM] = program;
  p.values[PATCH_REVERB] = s.reverb;
  p.values[PATCH_CHORUS] = s.chorus;
  return p;
}

// What the patch leaves unsaid filled in from its built-in's default. External gear, a cells instrument and
// the chip have none: unsaid stays (as the instrument has it).
inline void completePatch(Patch& p) {
  if (p.what != PatchFor::Sam && p.what != PatchFor::SamDrums) return;
  const Patch d = defaultPatch(p.program(), p.what == PatchFor::SamDrums);
  if (p.what == PatchFor::SamDrums) p.values[PATCH_PROGRAM] = d.values[PATCH_PROGRAM];  // a kit the ROM has
  for (uint8_t i = 0; i < PATCH_PARAM_COUNT; ++i)
    if (p.values[i] < 0) p.values[i] = d.values[i];
}

inline std::string writePatch(const Patch& p) {
  using namespace setdetail;
  std::string out = "{\"format\":\"microcell-patch\",\"version\":" + std::to_string(PATCH_FORMAT_VERSION) + ",\"name\":";
  esc(out, p.name);
  out += ",\"for\":\"";
  out += PATCH_FOR[static_cast<uint8_t>(p.what)];
  out += '"';
  if (!p.instrument.empty()) {
    out += ",\"instrument\":";
    esc(out, p.instrument);
  }
  out += ",\n\"set\":{";
  bool first = true;
  for (uint8_t i = 0; i < PATCH_PARAM_COUNT; ++i) {
    if (p.values[i] < 0 || !patchHolds(p.what, i)) continue;
    if (!first) out += ',';
    first = false;
    esc(out, PATCH_PARAMS[i].id);
    out += ':' + std::to_string(p.values[i]);
  }
  out += "}}\n";
  return out;
}

// A patch from its file, whole (completePatch); a value it may not hold is passed by.
inline bool readPatch(const std::string& text, Patch& p, std::string& err) {
  namespace json = mc::ui::json;
  json::Value v;
  json::Reader r;
  if (!r.parse(text, v)) {
    err = r.error;
    return false;
  }
  if (!v.isObject() || v["format"].str() != "microcell-patch") {
    err = "not a microcell patch";
    return false;
  }
  if (v["version"].num(0) > PATCH_FORMAT_VERSION) {
    err = "a patch from a newer firmware";
    return false;
  }
  p = Patch{};
  p.name = v["name"].str();
  uint8_t what = 0;
  while (what < static_cast<uint8_t>(PatchFor::COUNT) && v["for"].str() != PATCH_FOR[what]) ++what;
  if (what == static_cast<uint8_t>(PatchFor::COUNT)) {
    err = "a patch for something else";
    return false;
  }
  p.what = static_cast<PatchFor>(what);
  if (p.what == PatchFor::Cells) p.instrument = v["instrument"].str();
  const auto& set = v["set"];
  for (uint8_t i = 0; i < PATCH_PARAM_COUNT; ++i)
    if (patchHolds(p.what, i) && set[PATCH_PARAMS[i].id].isNumber()) p.values[i] = setdetail::u8(set[PATCH_PARAMS[i].id], 0, 0, 127);
  if (p.what != PatchFor::External && p.values[PATCH_PROGRAM] < 0) {
    err = "a patch without its program";
    return false;
  }
  completePatch(p);
  return true;
}

}  // namespace brain
}  // namespace mc
