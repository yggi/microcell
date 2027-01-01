#pragma once
// Written from pebble's declaration by tools/declare (npm run write); never edit by hand.
// Pebble's piece of cells, as yggi/cells v0.44.0 writes it in bytecode, and what its pins do with it. Pure.
#include <microcell/device/spec.h>

#include "declared.h"

namespace pebble {

// The instrument, by its core:
//   &voice s=saw loop=130.8127826502993 env=&env lpf=300..6000 * &knob room=0..1 * &voice_room
//   &env map=adsr .005 .3 .4 free(.4, .02..3)
//   &knob 0.5
//   &voice_room 0.2
static constexpr uint8_t INSTRUMENT[] = {
  67, 69, 76, 66, 2, 135, 210, 161, 150, 14, 2, 6, 48, 46, 52, 52, 46, 48, 4, 5, 118, 111, 105, 99,
  101, 3, 101, 110, 118, 4, 107, 110, 111, 98, 10, 118, 111, 105, 99, 101, 95, 114, 111, 111, 109, 0, 0, 0,
  0, 0, 1, 15, 101, 110, 118, 47, 112, 97, 114, 97, 109, 58, 118, 97, 108, 117, 101, 0, 1, 1, 8, 2,
  4, 0, 6, 0, 189, 88, 240, 90, 167, 86, 185, 194, 80, 2, 90, 96, 64, 89, 190, 102, 36, 172, 2, 3,
  164, 240, 46, 139, 191, 117, 45, 3, 174, 139, 64, 1, 190, 86, 215, 170, 5, 168, 3, 168, 4, 109, 8, 40,
  4, 138, 41, 2, 3, 48, 9, 1, 191, 39, 0, 0, 0, 0, 0, 0, 224, 63, 1, 192, 39, 154, 153, 153,
  153, 153, 153, 201, 63,
};

// What its keys pass before it:
//   &d from (&in, &inLevel, &a)
//   &a meter("*-+-") step=&b
//   &b step=2
//   &in step=pulse/4 [0,4,7] [-3,0,4]
//   &inLevel map=amp step=pulse/4 1 .6
//   &c loop=261.6255653005986
//   &d map=midi [&voice_arpeggiator * &inLevel * &c]
//   &voice_arpeggiator over=&in gaps=free(1, 0..1, "latch gaps") step=&voice_arpeggiator_clock legato=&voice_arpeggiator_gate figure(free(0, 0..4, "up down updown played pick"), free(2, 1..4))
//   &voice_arpeggiator_clock step=pulse*free(4, 1..8) 0
//   &voice_arpeggiator_gate free(.5, .1..1)
static constexpr uint8_t PROCESSOR[] = {
  67, 69, 76, 66, 2, 135, 210, 161, 150, 14, 2, 6, 48, 46, 52, 52, 46, 48, 9, 1, 100, 2, 105, 110,
  7, 105, 110, 76, 101, 118, 101, 108, 1, 97, 1, 98, 1, 99, 17, 118, 111, 105, 99, 101, 95, 97, 114, 112,
  101, 103, 103, 105, 97, 116, 111, 114, 23, 118, 111, 105, 99, 101, 95, 97, 114, 112, 101, 103, 103, 105, 97, 116,
  111, 114, 95, 99, 108, 111, 99, 107, 22, 118, 111, 105, 99, 101, 95, 97, 114, 112, 101, 103, 103, 105, 97, 116,
  111, 114, 95, 103, 97, 116, 101, 0, 0, 3, 4, 42, 45, 43, 45, 10, 108, 97, 116, 99, 104, 32, 103, 97,
  112, 115, 26, 117, 112, 32, 100, 111, 119, 110, 32, 117, 112, 100, 111, 119, 110, 32, 112, 108, 97, 121, 101, 100,
  32, 112, 105, 99, 107, 0, 3, 1, 3, 2, 1, 3, 0, 5, 24, 118, 111, 105, 99, 101, 95, 97, 114, 112,
  101, 103, 103, 105, 97, 116, 111, 114, 47, 99, 104, 111, 105, 99, 101, 1, 2, 0, 2, 0, 0, 0, 2, 0,
  2, 5, 108, 97, 116, 99, 104, 4, 103, 97, 112, 115, 26, 118, 111, 105, 99, 101, 95, 97, 114, 112, 101, 103,
  103, 105, 97, 116, 111, 114, 47, 99, 104, 111, 105, 99, 101, 35, 49, 1, 2, 0, 0, 0, 0, 0, 8, 0,
  5, 2, 117, 112, 4, 100, 111, 119, 110, 6, 117, 112, 100, 111, 119, 110, 6, 112, 108, 97, 121, 101, 100, 4,
  112, 105, 99, 107, 28, 118, 111, 105, 99, 101, 95, 97, 114, 112, 101, 103, 103, 105, 97, 116, 111, 114, 47, 112,
  97, 114, 97, 109, 58, 108, 97, 112, 115, 0, 2, 0, 4, 0, 2, 0, 8, 0, 32, 118, 111, 105, 99, 101,
  95, 97, 114, 112, 101, 103, 103, 105, 97, 116, 111, 114, 95, 99, 108, 111, 99, 107, 47, 112, 97, 114, 97, 109,
  58, 98, 121, 0, 0, 0, 8, 0, 2, 0, 16, 0, 34, 118, 111, 105, 99, 101, 95, 97, 114, 112, 101, 103,
  103, 105, 97, 116, 111, 114, 95, 103, 97, 116, 101, 47, 112, 97, 114, 97, 109, 58, 118, 97, 108, 117, 101, 0,
  1, 1, 10, 1, 2, 0, 2, 0, 189, 219, 8, 62, 138, 63, 138, 64, 9, 1, 192, 105, 8, 38, 0, 137,
  85, 65, 1, 193, 85, 47, 1, 190, 85, 93, 14, 177, 6, 45, 10, 49, 10, 52, 135, 6, 13, 48, 10, 45,
  10, 49, 7, 1, 191, 86, 247, 85, 93, 14, 177, 174, 40, 6, 1, 194, 90, 39, 86, 185, 194, 80, 2, 90,
  112, 64, 1, 189, 86, 161, 247, 1, 6, 195, 139, 191, 139, 66, 7, 1, 195, 92, 190, 34, 145, 2, 109, 8,
  46, 138, 45, 3, 46, 138, 38, 1, 137, 85, 196, 34, 39, 197, 33, 230, 1, 8, 109, 8, 45, 138, 45, 3,
  49, 138, 38, 2, 9, 138, 109, 8, 47, 138, 46, 3, 49, 9, 9, 1, 196, 85, 93, 11, 109, 8, 49, 138,
  46, 3, 53, 137, 45, 1, 197, 109, 8, 40, 5, 138, 40, 1, 3, 46, 9,
};

// What each control sets, in their order
static constexpr mc::device::Setting SETTINGS[] = {
  {mc::device::Sets::Tempo},  // tempo
  {mc::device::Sets::Volume},  // volume
  {mc::device::Sets::Knob, "knob"},  // knob
  {mc::device::Sets::Knob, "voice_room"},  // space
  {mc::device::Sets::Instrument, "", 0},  // release
  {mc::device::Sets::Processor, "", 0},  // latch
  {mc::device::Sets::Processor, "", 1},  // order
  {mc::device::Sets::Processor, "", 2},  // octaves
  {mc::device::Sets::Processor, "", 3},  // rate
  {mc::device::Sets::Processor, "", 4},  // gate
};
static_assert(sizeof(SETTINGS) / sizeof(SETTINGS[0]) == CONTROL_COUNT, "a setting for every control");

static constexpr uint8_t PADS[] = {PADS_PINS};
static constexpr mc::device::Step PLAYS[] = {{3, {0, 3, 7}}, {3, {-2, 2, 5}}, {3, {-4, 0, 3}}, {3, {-5, -1, 2}}, {3, {-7, -4, 0}}, {3, {3, 7, 10}}};

static constexpr mc::device::Pot POTS[] = {{KNOB_PIN, 6}};

static const char* const USB_PORTS[] = {"Pebble", "Pebble Config"};

static const mc::device::Spec SPEC = {
  PEBBLE, "pebble", "microcell", USB_PORTS, SETTINGS, 100, "voice",
  {INSTRUMENT, sizeof(INSTRUMENT)}, {PROCESSOR, sizeof(PROCESSOR)},
  {PADS, PLAYS, 6, 0, 48},
  POTS, 1,
  I2S_DATA_PIN, I2S_BIT_CLOCK_PIN, I2S_WORD_CLOCK_PIN, AMP_GAIN_PIN, LED_PIN,
};

}  // namespace pebble
