#pragma once
#include <cstdint>
#include <microcell/gear/circuit_tracks.h>
#include <microcell/gear/gm.h>
#include <microcell/gear/livetrak_l6max.h>
#include <microcell/gear/sam2695.h>
#include <microcell/voice/voices.h>

namespace mc {
namespace brain {

// The brain's outputs, declared: three UART ports, a fourth where the device has one (fifth), the gear on them, and the routes a track, a Cells
// loop's bus or the keys play on. Nothing here sends; mc::voice::Voices does, as each port's gear spells it.

// Ports, in the order they are added (and sent to): A the Unit MIDI's SAM2695 on the Grove port,
// B the Zoom LiveTrak L6max (TRS), C external gear (TRS), D more external gear (TRS, fifth's alone),
// E the device's own engines (fifth's cells instruments, played on its speaker and jack), F its chip (fifth's too).
namespace ports {
enum : uint8_t { A = 0, B = 1, C = 2, D = 3, E = 4, F = 5 };
}

// Routes. Their numbers are kept in NVS (a track's bus) and sent in pushed Cells loops (bus 0..4).
// COUNT is what every brain has; ExtD, last so that no number moved, only one with a port D; Cells after it,
// only one with engines of its own (and a port D); Chip after that, the same device's chip (ports E and F).
namespace routes {
enum : uint8_t { Sam = 0, Mixer = 1, Ext = 2, SamAndExt = 3, COUNT = 4, ExtD = 4, COUNT_WITH_D = 5, Cells = 5, COUNT_WITH_CELLS = 6, Chip = 6, COUNT_WITH_CHIP = 7, ALL = 7 };
}

inline constexpr mc::voice::Route ROUTES[routes::ALL] = {
  {"SAM", "Bus A (SAM)",   1u << ports::A},
  {"L6M", "Bus B (L6max)", 1u << ports::B},
  {"EXT", "Bus C (Ext)",   1u << ports::C},
  {"A+C", "Bus A+C",       (1u << ports::A) | (1u << ports::C)},
  {"D",   "Bus D (Ext)",   1u << ports::D},
  {"CEL", "Cells",         1u << ports::E},
  {"CHP", "Chip",          1u << ports::F},
};

inline const char* routeShortName(uint8_t r) { return ROUTES[r < routes::ALL ? r : 0].shortName; }
inline const char* routeName(uint8_t r) { return ROUTES[r < routes::ALL ? r : 0].name; }

// External gear, by its channel's own program and bank numbers and macros: on bus C or bus D.
inline constexpr bool isExtRoute(uint8_t r) { return r == routes::Ext || r == routes::ExtD; }

// What companion plays on, handed to the parts that need more than notes (the surface, the web page,
// the screen): the voices, and the gear with settings of its own.
struct Outputs {
  mc::voice::Voices& voices;
  mc::gear::Sam2695& sam;
  mc::gear::LiveTrakL6max& l6;
  mc::gear::CircuitTracks& circuit;
};

}  // namespace brain
}  // namespace mc
