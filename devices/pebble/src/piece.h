#pragma once
// Written from pebble's declaration by tools/declare (npm run write); never edit by hand.
// Pebble's piece of cells, as yggi/cells v0.46.0 writes it in bytecode, and what its pins do with it. Pure.
#include <microcell/device/spec.h>

#include "declared.h"

namespace pebble {

// The instrument, by its core:
//   &voice s=saw loop=130.8127826502993 env=&env lpf=300..6000 * &knob room=0..1 * &voice_room
//   &env map=adsr .005 .3 .4 free(.4, .02..3)
//   &knob 0.5
//   &voice_room 0.2
static constexpr uint8_t INSTRUMENT[] = {
  67, 69, 76, 66, 3, 2, 6, 48, 46, 52, 54, 46, 48, 4, 5, 118, 111, 105, 99, 101, 3, 101, 110, 118,
  4, 107, 110, 111, 98, 10, 118, 111, 105, 99, 101, 95, 114, 111, 111, 109, 0, 0, 0, 0, 0, 1, 15, 101,
  110, 118, 47, 112, 97, 114, 97, 109, 58, 118, 97, 108, 117, 101, 0, 1, 1, 8, 2, 4, 0, 6, 0, 188,
  90, 232, 86, 166, 86, 185, 194, 80, 2, 90, 96, 64, 88, 189, 94, 35, 172, 2, 3, 163, 240, 46, 139, 190,
  107, 44, 3, 173, 139, 63, 1, 189, 84, 215, 169, 5, 167, 3, 167, 4, 95, 8, 39, 4, 138, 40, 2, 3,
  47, 9, 1, 190, 38, 0, 0, 0, 0, 0, 0, 224, 63, 1, 191, 38, 154, 153, 153, 153, 153, 153, 201, 63,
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
  67, 69, 76, 66, 3, 2, 6, 48, 46, 52, 54, 46, 48, 9, 1, 100, 2, 105, 110, 7, 105, 110, 76, 101,
  118, 101, 108, 1, 97, 1, 98, 1, 99, 17, 118, 111, 105, 99, 101, 95, 97, 114, 112, 101, 103, 103, 105, 97,
  116, 111, 114, 23, 118, 111, 105, 99, 101, 95, 97, 114, 112, 101, 103, 103, 105, 97, 116, 111, 114, 95, 99, 108,
  111, 99, 107, 22, 118, 111, 105, 99, 101, 95, 97, 114, 112, 101, 103, 103, 105, 97, 116, 111, 114, 95, 103, 97,
  116, 101, 4, 4, 109, 105, 100, 105, 4, 103, 97, 112, 115, 6, 108, 101, 103, 97, 116, 111, 6, 102, 105, 103,
  117, 114, 101, 0, 3, 4, 42, 45, 43, 45, 10, 108, 97, 116, 99, 104, 32, 103, 97, 112, 115, 26, 117, 112,
  32, 100, 111, 119, 110, 32, 117, 112, 100, 111, 119, 110, 32, 112, 108, 97, 121, 101, 100, 32, 112, 105, 99, 107,
  0, 3, 1, 3, 2, 1, 3, 0, 5, 24, 118, 111, 105, 99, 101, 95, 97, 114, 112, 101, 103, 103, 105, 97,
  116, 111, 114, 47, 99, 104, 111, 105, 99, 101, 1, 2, 0, 2, 0, 0, 0, 2, 0, 2, 5, 108, 97, 116,
  99, 104, 4, 103, 97, 112, 115, 26, 118, 111, 105, 99, 101, 95, 97, 114, 112, 101, 103, 103, 105, 97, 116, 111,
  114, 47, 99, 104, 111, 105, 99, 101, 35, 49, 1, 2, 0, 0, 0, 0, 0, 8, 0, 5, 2, 117, 112, 4,
  100, 111, 119, 110, 6, 117, 112, 100, 111, 119, 110, 6, 112, 108, 97, 121, 101, 100, 4, 112, 105, 99, 107, 28,
  118, 111, 105, 99, 101, 95, 97, 114, 112, 101, 103, 103, 105, 97, 116, 111, 114, 47, 112, 97, 114, 97, 109, 58,
  108, 97, 112, 115, 0, 2, 0, 4, 0, 2, 0, 8, 0, 32, 118, 111, 105, 99, 101, 95, 97, 114, 112, 101,
  103, 103, 105, 97, 116, 111, 114, 95, 99, 108, 111, 99, 107, 47, 112, 97, 114, 97, 109, 58, 98, 121, 0, 0,
  0, 8, 0, 2, 0, 16, 0, 34, 118, 111, 105, 99, 101, 95, 97, 114, 112, 101, 103, 103, 105, 97, 116, 111,
  114, 95, 103, 97, 116, 101, 47, 112, 97, 114, 97, 109, 58, 118, 97, 108, 117, 101, 0, 1, 1, 10, 1, 2,
  0, 2, 0, 188, 233, 8, 61, 138, 62, 138, 63, 9, 1, 191, 93, 8, 37, 0, 137, 85, 64, 1, 192, 85,
  46, 1, 189, 85, 89, 14, 176, 6, 44, 10, 48, 10, 51, 135, 6, 13, 47, 10, 44, 10, 48, 7, 1, 190,
  84, 248, 85, 89, 14, 176, 173, 39, 6, 1, 193, 86, 38, 86, 185, 194, 80, 2, 90, 112, 64, 1, 188, 84,
  161, 0, 6, 194, 139, 190, 139, 65, 7, 1, 194, 92, 189, 34, 1, 95, 8, 45, 138, 44, 3, 45, 138, 37,
  1, 137, 85, 195, 34, 2, 196, 33, 3, 8, 95, 8, 44, 138, 44, 3, 48, 138, 37, 2, 9, 138, 95, 8,
  46, 138, 45, 3, 48, 9, 9, 1, 195, 85, 89, 11, 95, 8, 48, 138, 45, 3, 52, 137, 44, 1, 196, 95,
  8, 39, 5, 138, 39, 1, 3, 45, 9,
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
