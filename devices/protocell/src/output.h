#pragma once
// protocell's output stage: the library's before a MAX98357A (out/max98357.h), by protocell's own names. Pure.
#include <microcell/out/max98357.h>

namespace protocell {

using mc::out::max98357::Gain;
using mc::out::max98357::GAIN_3DB;
using mc::out::max98357::GAIN_9DB;
using mc::out::max98357::GAIN_12DB;
using mc::out::max98357::GAIN_DB;
using mc::out::max98357::CEILING_DBV;
using mc::out::max98357::AMP_DBV_AT_FULL_SCALE;
using mc::out::max98357::ceilingFor;
using mc::out::max98357::Output;

}  // namespace protocell
