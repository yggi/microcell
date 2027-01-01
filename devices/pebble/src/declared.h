#pragma once
// Written from pebble's declaration by tools/declare (npm run write); never edit by hand.
// Pebble's pins, controls, inputs, default routes and identity. Pure.
#include <microcell/controls.h>

// The first board's (s3-zero); platformio.ini says each board's own.
#ifndef AMP_GAIN_PIN
#define AMP_GAIN_PIN 1
#endif
#ifndef I2S_DATA_PIN
#define I2S_DATA_PIN 2
#endif
#ifndef I2S_BIT_CLOCK_PIN
#define I2S_BIT_CLOCK_PIN 3  // read at boot only where an eFuse says so, and the amplifier listens, it drives nothing
#endif
#ifndef I2S_WORD_CLOCK_PIN
#define I2S_WORD_CLOCK_PIN 4
#endif
#ifndef LED_PIN
#define LED_PIN 21
#endif
#ifndef PADS_PINS
#define PADS_PINS 7, 8, 9, 11, 12, 13
#endif
#ifndef KNOB_PIN
#define KNOB_PIN 10
#endif
#ifndef PEBBLE_VERSION
#define PEBBLE_VERSION "0.1.0"  // a release sets it (docs/releases.md)
#endif

namespace pebble {

enum Scope : uint8_t { DEVICE = 0 };

// The device's own controls by their addresses, pinned: never renumbered or used again.
enum DeviceNrpn : uint16_t {
  N_TEMPO = 0x001,
  N_VOLUME = 0x002,
  N_KNOB = 0x003,
  N_SPACE = 0x004,
  N_RELEASE = 0x005,
  N_LATCH = 0x00A,
  N_ORDER = 0x008,
  N_OCTAVES = 0x009,
  N_RATE = 0x006,
  N_GATE = 0x007,
};

static const char* const OPT_LATCH[] = {"latch", "gaps"};
static const char* const OPT_ORDER[] = {"up", "down", "updown", "played", "pick"};

static const mc::Control CONTROLS[] = {
  {"tempo", "Tempo", "Clock", DEVICE, mc::CtlType::Float, 50, 180, 100, N_TEMPO, mc::CTL_NO_CC, mc::CTL_PERSIST, nullptr, 0, "bpm"},
  {"volume", "Volume", "Output", DEVICE, mc::CtlType::Float, 0, 1, 0.6f, N_VOLUME, 7, mc::CTL_PERSIST, nullptr, 0, ""},
  {"knob", "Knob", "Inputs", DEVICE, mc::CtlType::Float, 0, 1, 0.5f, N_KNOB, mc::CTL_NO_CC, 0, nullptr, 0, ""},
  {"space", "Space", "Sound", DEVICE, mc::CtlType::Float, 0, 1, 0.2f, N_SPACE, mc::CTL_NO_CC, mc::CTL_PERSIST, nullptr, 0, ""},
  {"release", "Release", "Sound", DEVICE, mc::CtlType::Float, 0.02f, 3, 0.4f, N_RELEASE, mc::CTL_NO_CC, mc::CTL_PERSIST, nullptr, 0, ""},
  {"latch", "Latch", "Notes", DEVICE, mc::CtlType::Enum, 0, 1, 1, N_LATCH, mc::CTL_NO_CC, mc::CTL_PERSIST, OPT_LATCH, 2, ""},
  {"order", "Order", "Notes", DEVICE, mc::CtlType::Enum, 0, 4, 0, N_ORDER, mc::CTL_NO_CC, mc::CTL_PERSIST, OPT_ORDER, 5, ""},
  {"octaves", "Octaves", "Notes", DEVICE, mc::CtlType::Int, 1, 4, 2, N_OCTAVES, mc::CTL_NO_CC, mc::CTL_PERSIST, nullptr, 0, ""},
  {"rate", "Rate", "Notes", DEVICE, mc::CtlType::Float, 1, 8, 4, N_RATE, mc::CTL_NO_CC, mc::CTL_PERSIST, nullptr, 0, ""},
  {"gate", "Gate", "Notes", DEVICE, mc::CtlType::Float, 0.1f, 1, 0.5f, N_GATE, mc::CTL_NO_CC, mc::CTL_PERSIST, nullptr, 0, ""},
};
static constexpr uint16_t CONTROL_COUNT = sizeof(CONTROLS) / sizeof(CONTROLS[0]);

static const mc::route::InputDecl INPUTS[] = {
  {"pads.1", "Pad 1", mc::route::KIND_PAD},
  {"pads.2", "Pad 2", mc::route::KIND_PAD},
  {"pads.3", "Pad 3", mc::route::KIND_PAD},
  {"pads.4", "Pad 4", mc::route::KIND_PAD},
  {"pads.5", "Pad 5", mc::route::KIND_PAD},
  {"pads.6", "Pad 6", mc::route::KIND_PAD},
  {"knob", "Knob", mc::route::KIND_UNIPOLAR},
};
static constexpr uint8_t INPUT_DECL_COUNT = sizeof(INPUTS) / sizeof(INPUTS[0]);

static const mc::route::Route ROUTES[] = {
  {6, mc::route::T_CONTROL, 0x003, 1, 0, 1},  // knob
};
static constexpr uint8_t ROUTE_COUNT = sizeof(ROUTES) / sizeof(ROUTES[0]);

static constexpr uint8_t SNAPSHOTS = 0;

static const mc::DeviceDecl PEBBLE = {
  "pebble", "Pebble", PEBBLE_VERSION, 8,
  CONTROLS, CONTROL_COUNT, nullptr, 0, {0, SNAPSHOTS, true},
  INPUTS, INPUT_DECL_COUNT, ROUTES, ROUTE_COUNT,
};

}  // namespace pebble
