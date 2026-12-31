#pragma once
// A screen's gentle chromatic theme, on the colour wheel (microcell/color/wheel.h): the ground and
// what stands on it are greys, low dark and high bright (a dark ground, bright things); a colour
// says where a thing belongs, as an angle on a ring; how much colour says how specific it is.
//   note      fully saturated, its pitch's angle, its octave's height
//   category  a route, a port, a lane: clearly coloured, but less than a note
//   page      a wash: a page's own angle, its pages spread round the ring in their order
//   choice    a binary choice (a switch, a mute): grey, with a tint of its page or category
// Pure.
#include <cstdint>

#include "../color/wheel.h"

namespace mc::ui::theme {

using mc::color::grey;
using mc::color::tone;

// ---- the greys, by height
inline uint32_t ground() { return grey(0.035f); }  // the screen behind everything
inline uint32_t well() { return grey(0.07f); }     // sunk into it: a helper, an overlay's ground
inline uint32_t key() { return grey(0.14f); }      // a control at rest
inline uint32_t line() { return grey(0.25f); }     // its edges, an empty track
inline uint32_t quiet() { return grey(0.55f); }    // words that explain
inline uint32_t ink() { return grey(0.93f); }      // words that matter

// ---- how specific: saturation and height for each kind of thing
static constexpr float NOTE_SAT = 1.0f, CATEGORY_SAT = 0.62f, PAGE_SAT = 0.42f, CHOICE_SAT = 0.16f;

// A page's angle: the `i`th of `count` round the ring.
inline float pageAngle(int i, int count) { return mc::color::angleOf(static_cast<float>(i), static_cast<float>(count)); }
// A page's colour, a wash at its angle (lit: its key chosen).
inline uint32_t page(float angle) { return tone(angle, PAGE_SAT, 0.66f); }
// A category's colour (a route, a port).
inline uint32_t category(float angle) { return tone(angle, CATEGORY_SAT, 0.56f); }
// A binary choice: grey tinted by what it belongs to, light when on, sunk when off.
inline uint32_t choice(float angle, bool on) { return on ? tone(angle, CHOICE_SAT * 2, 0.74f) : tone(angle, CHOICE_SAT, 0.17f); }
// A thing that warns (cannot be undone, muted): the ring's red, a little washed.
inline uint32_t warn() { return tone(0, 0.78f, 0.52f); }
// A colour sunk towards the ground by `k` (0 itself, 1 the ground), for what is on but not lit.
inline uint32_t sunk(uint32_t c, float k) { return mc::color::mix(c, ground(), k); }

// A note's colour (fully saturated, by pitch and octave), and as an idle key's stripe shows it.
inline uint32_t note(int n) { return mc::color::note(n); }
inline uint32_t noteHint(int n) { return mc::color::tone(mc::color::pitchAngle(n), 0.55f, 0.42f); }

// The routes' angles (mc::brain::routes: SAM, L6M, EXT, A+C, D, CEL), and the ports' that carry them (the
// controller, Bus A, Bus B, Bus C, Bus D): Bus A carries the SAM, Bus B the L6max, Bus C and D the outside;
// CEL, the device's own cells instruments, is heard on no bus.
static constexpr float ROUTE_ANGLES[7] = {210, 300, 60, 150, 100, 20, 340};
static constexpr float PORT_ANGLES[5] = {150, 210, 300, 60, 100};

}  // namespace mc::ui::theme
