#pragma once
#include <cstdint>
#include <microcell/surface/pads.h>

namespace mc {
namespace brain {

// Companion's pad colours: instrument groups by GM family, drum lanes by kind. The gestures and
// colour arithmetic are the library's (microcell/surface/pads.h), reached here as ux::.
namespace ux {
using namespace mc::surface;

// Instrument-group colors: GM family for SAM melodic voices, fixed colors for drums & external.
inline Rgb instrumentColor(bool drums, bool external, uint8_t program) {
  if (drums) return {0x7F, 0x30, 0x00};    // Drums: amber-orange
  if (external) return {0x00, 0x60, 0x58}; // External gear: teal
  static constexpr Rgb FAMILY[16] = {
    {0x00, 0x30, 0x7F}, // Piano        blue
    {0x30, 0x50, 0x7F}, // Chrom Perc   ice
    {0x7F, 0x20, 0x10}, // Organ        brick
    {0x6A, 0x50, 0x00}, // Guitar       gold
    {0x7F, 0x00, 0x20}, // Bass         red
    {0x60, 0x18, 0x60}, // Strings      plum
    {0x50, 0x00, 0x7F}, // Ensemble     violet
    {0x7F, 0x60, 0x00}, // Brass        yellow
    {0x60, 0x7F, 0x00}, // Reed         lime
    {0x00, 0x7F, 0x30}, // Pipe         green
    {0x00, 0x7F, 0x7F}, // Synth Lead   cyan
    {0x20, 0x40, 0x7F}, // Synth Pad    sky
    {0x7F, 0x00, 0x7F}, // Synth FX     magenta
    {0x40, 0x60, 0x20}, // Ethnic       olive
    {0x7F, 0x40, 0x20}, // Percussive   peach
    {0x40, 0x40, 0x50}, // SFX          slate
  };
  return FAMILY[(program >> 3) & 0x0F];
}

// Drum lanes are shaded by kind so lanes and steps stay recognisable. Index = drum pad index
// (mc::gm::DRUM_PAD_NOTES order: top row 0..7 aux percussion, bottom row 8..15 core kit).
enum class DrumKind : uint8_t { Kick, Snare, Tom, HiHat, Cymbal, Perc };

constexpr DrumKind DRUM_PAD_KIND[16] = {
  DrumKind::Tom,    DrumKind::Tom,   DrumKind::Cymbal, DrumKind::Perc,  // Hi-Mid Tom, High Tom, Ride, Tambourine
  DrumKind::Perc,   DrumKind::Perc,  DrumKind::Perc,   DrumKind::Perc,  // Cowbell, Hi Bongo, Low Conga, Claves
  DrumKind::Kick,   DrumKind::Snare, DrumKind::Snare,  DrumKind::Snare, // Kick, Snare, Clap, Rimshot
  DrumKind::HiHat,  DrumKind::HiHat, DrumKind::Tom,    DrumKind::Cymbal // Closed HH, Open HH, Low Tom, Crash
};

inline Rgb drumLaneColor(uint8_t drumPadIdx) {
  switch (DRUM_PAD_KIND[drumPadIdx & 0x0F]) {
    case DrumKind::Kick:   return {0x7F, 0x08, 0x00}; // red
    case DrumKind::Snare:  return {0x7F, 0x50, 0x00}; // yellow-orange
    case DrumKind::Tom:    return {0x7F, 0x20, 0x30}; // rose
    case DrumKind::HiHat:  return {0x00, 0x60, 0x7F}; // cyan
    case DrumKind::Cymbal: return {0x40, 0x30, 0x7F}; // lavender
    case DrumKind::Perc:   return {0x30, 0x7F, 0x00}; // lime
  }
  return {0x7F, 0x30, 0x00};
}

} // namespace ux

}  // namespace brain
}  // namespace mc
