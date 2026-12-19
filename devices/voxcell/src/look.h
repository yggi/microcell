#pragma once
#include <cstdint>

#include <microcell/color/wheel.h>

#include "instrument.h"

// How vox-cell's field looks: a cell in its note's colour on the family's wheel (its pitch class the
// hue, its band's octave the lightness, as mc::color::note has it), at 16 glow levels over the
// night-blue ground; an old cell (8 generations or more) settles a little darker. Pure: RGB888.
namespace voxcell::look {

static constexpr uint32_t GROUND = 0x0B0D12;
static constexpr int LEVELS = 16;

template <class I> struct Palette {
  uint32_t colour[instrument::MAX_DEGREES][instrument::BANDS][LEVELS];
  void build(const I& in) {
    for (int d = 0; d < instrument::MAX_DEGREES; ++d)
      for (int b = 0; b < instrument::BANDS; ++b) {
        const uint32_t c = mc::color::note(static_cast<int>(in.pitchOf(d * instrument::BANDS + b)));
        for (int k = 0; k < LEVELS; ++k) colour[d][b][k] = mc::color::mix(GROUND, c, static_cast<float>(k) / (LEVELS - 1));
      }
  }
  // cell i's colour now, from its glow, its colour and its age
  uint32_t at(const I& in, int i) const {
    const int glow = in.life.glow[i];
    const int k = (glow * (in.age[i] >= 8 ? 13 : 16)) >> 8;
    return colour[in.life.hue[i] % instrument::MAX_DEGREES][I::bandOf(i / instrument::COLS)][k > LEVELS - 1 ? LEVELS - 1 : k];
  }
};

}  // namespace voxcell::look
