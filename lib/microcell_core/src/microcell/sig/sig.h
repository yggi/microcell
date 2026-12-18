#pragma once
// microcell's signal layer: inputs' readings to clean, normalized signals and events. Pure (no
// Arduino, no heap, no timers): the drivers in ../in/ read the hardware and pass the time in.
#include "axis.h"
#include "calibrate.h"
#include "curve.h"
#include "encoder.h"
#include "gesture.h"
#include "quantize.h"
#include "smooth.h"
#include "proximity.h"
#include "touch.h"
