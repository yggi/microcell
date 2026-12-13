#pragma once
// SoundPal Color's controls, inputs and default routes, declared once (microcell control protocol
// v1). The manifest, the NRPN each control answers to, the web page, what NVS keeps and what a
// snapshot holds come from these tables. NRPN numbers are pinned: never renumber or reuse one; add
// new ones at the end of their block. The device block (0x000-0x0FF) shares ChipCell's numbers
// where the control is the same; chip_melody (0x100-0x1FF) and chip_rhythm (0x200-0x2FF) are the
// library's (microcell/chip/controls.h), the same rows as ChipCell's. Pure: the native tests
// include it.
#include <microcell/chip/controls.h>
#include <microcell/controls.h>
#include <microcell/out/light.h>
#include <microcell/route/decl.h>

#include "play.h"

namespace soundpal {

using mc::CtlType;
using mc::CTL_NO_CC;
using mc::CTL_PERSIST;
using namespace mc::chip;

enum Scope : uint8_t { DEVICE = 0, MELODY = 1, RHYTHM = 2 };

enum DeviceNrpn : uint16_t {
  N_OUTPUT = 0x001, N_VOLUME = 0x002,
  N_FRAME_CLOCK = 0x010, N_CRUSH_BITS = 0x011, N_CRUSH_HOLD = 0x012, N_MELODY_VOICES = 0x013, N_STEAL = 0x014,
  N_MGMT_CHANNEL = 0x020, N_MELODY_CHANNEL = 0x021, N_RHYTHM_CHANNEL = 0x022,
  N_PANIC = 0x030,
  N_LOCAL = 0x040, N_PADS = 0x041, N_ROOT = 0x042, N_SCALE = 0x043, N_OCTAVE = 0x044, N_TRANSPOSE = 0x045,
  N_LATCH = 0x046, N_PRESSURE_TONE = 0x047,
  N_BRIGHTNESS = 0x050, N_GAMMA = 0x051, N_SCENE = 0x052, N_AUTO_SCENE = 0x053, N_MAX_MA = 0x054,
  N_COLOR_ORDER = 0x055, N_TEST = 0x056,
};

static const char* const OUTPUTS[] = {"Line out", "Piezo", "Piezo bridged"};
static const char* const FRAME_CLOCKS[] = {"60 Hz (NTSC)", "50 Hz (PAL)", "MIDI clock"};
static const char* const STEALS[] = {"Own voices only", "Borrow last melody voice", "Borrow quietest"};
static const char* const MGMT_CHANNELS[] = {"Off", "1", "2", "3", "4", "5", "6", "7", "8", "9", "10", "11", "12", "13", "14", "15", "16"};
static const char* const PAD_MODES[] = {"Melody", "Rhythm"};
static const char* const SCENES[] = {"Scene 1", "Scene 2", "Scene 3", "Scene 4", "Scene 5", "Scene 6"};

static const mc::Control CONTROLS[] = {
  // output
  {"out.mode", "Output", "Output", DEVICE, CtlType::Enum, 0, 2, 2, N_OUTPUT, CTL_NO_CC, CTL_PERSIST, OUTPUTS, 3, ""},
  {"out.volume", "Volume", "Output", DEVICE, CtlType::Float, 0, 1, 0.6f, N_VOLUME, 7, CTL_PERSIST, nullptr, 0, ""},
  // the chip
  {"chip.frame_clock", "Frame clock", "Chip", DEVICE, CtlType::Enum, 0, 2, 0, N_FRAME_CLOCK, CTL_NO_CC, CTL_PERSIST, FRAME_CLOCKS, 3, ""},
  {"chip.crush_bits", "Crush bits", "Chip", DEVICE, CtlType::Int, 1, 16, 16, N_CRUSH_BITS, CTL_NO_CC, CTL_PERSIST, nullptr, 0, "bits"},
  {"chip.crush_hold", "Crush rate", "Chip", DEVICE, CtlType::Int, 1, 8, 1, N_CRUSH_HOLD, CTL_NO_CC, CTL_PERSIST, nullptr, 0, "x"},
  {"chip.melody_voices", "Melody voices", "Chip", DEVICE, CtlType::Int, 1, 4, 3, N_MELODY_VOICES, CTL_NO_CC, CTL_PERSIST, nullptr, 0, ""},
  {"chip.steal", "Rhythm steals", "Chip", DEVICE, CtlType::Enum, 0, 2, 1, N_STEAL, CTL_NO_CC, CTL_PERSIST, STEALS, 3, ""},
  // MIDI
  {"midi.management_channel", "Management channel", "MIDI", DEVICE, CtlType::Enum, 0, 16, 0, N_MGMT_CHANNEL, CTL_NO_CC, CTL_PERSIST, MGMT_CHANNELS, 17, ""},
  {"midi.melody_channel", "Melody channel", "MIDI", DEVICE, CtlType::Int, 1, 16, 1, N_MELODY_CHANNEL, CTL_NO_CC, CTL_PERSIST, nullptr, 0, ""},
  {"midi.rhythm_channel", "Rhythm channel", "MIDI", DEVICE, CtlType::Int, 1, 16, 10, N_RHYTHM_CHANNEL, CTL_NO_CC, CTL_PERSIST, nullptr, 0, ""},
  // play: what the hands do
  {"play.panic", "All sound off", "Play", DEVICE, CtlType::Trigger, 0, 1, 0, N_PANIC, CTL_NO_CC, 0, nullptr, 0, ""},
  {"play.local", "Local play", "Play", DEVICE, CtlType::Bool, 0, 1, 1, N_LOCAL, 122, CTL_PERSIST, nullptr, 0, ""},
  {"play.pads", "Pads play", "Play", DEVICE, CtlType::Enum, 0, 1, 0, N_PADS, CTL_NO_CC, CTL_PERSIST, PAD_MODES, 2, ""},
  {"play.root", "Root", "Play", DEVICE, CtlType::Enum, 0, 11, 0, N_ROOT, CTL_NO_CC, CTL_PERSIST, NOTE_NAMES, 12, ""},
  {"play.scale", "Scale", "Play", DEVICE, CtlType::Enum, 0, SCALE_COUNT - 1, 0, N_SCALE, CTL_NO_CC, CTL_PERSIST, SCALE_LABELS, SCALE_COUNT, ""},
  {"play.octave", "Octave", "Play", DEVICE, CtlType::Int, -3, 3, 0, N_OCTAVE, CTL_NO_CC, CTL_PERSIST, nullptr, 0, ""},
  {"play.transpose", "Transpose", "Play", DEVICE, CtlType::Int, -12, 12, 0, N_TRANSPOSE, CTL_NO_CC, CTL_PERSIST, nullptr, 0, "st"},
  {"play.latch", "Latch", "Play", DEVICE, CtlType::Bool, 0, 1, 0, N_LATCH, CTL_NO_CC, 0, nullptr, 0, ""},
  {"play.pressure_tone", "Pressure to Tone", "Play", DEVICE, CtlType::Float, -1, 1, 0.5f, N_PRESSURE_TONE, CTL_NO_CC, CTL_PERSIST, nullptr, 0, ""},
  // the light output and its layers
  {"light.brightness", "Brightness", "Light", DEVICE, CtlType::Int, 0, 255, 40, N_BRIGHTNESS, CTL_NO_CC, CTL_PERSIST, nullptr, 0, ""},
  {"light.gamma", "Gamma", "Light", DEVICE, CtlType::Float, 0.85f, 2.7f, 1.5f, N_GAMMA, CTL_NO_CC, CTL_PERSIST, nullptr, 0, ""},
  {"light.scene", "Scene", "Light", DEVICE, CtlType::Enum, 0, 5, 0, N_SCENE, CTL_NO_CC, CTL_PERSIST, SCENES, 6, ""},
  {"light.auto_scene", "Scene follows the music", "Light", DEVICE, CtlType::Bool, 0, 1, 1, N_AUTO_SCENE, CTL_NO_CC, CTL_PERSIST, nullptr, 0, ""},
  {"light.max_ma", "Current limit", "Light", DEVICE, CtlType::Int, 100, 1500, 400, N_MAX_MA, CTL_NO_CC, CTL_PERSIST, nullptr, 0, "mA"},
  {"light.color_order", "Colour order", "Light", DEVICE, CtlType::Enum, 0, 5, 1, N_COLOR_ORDER, CTL_NO_CC, CTL_PERSIST, mc::out::COLOR_ORDERS, 6, ""},
  {"light.test", "Test pattern", "Light", DEVICE, CtlType::Trigger, 0, 1, 0, N_TEST, CTL_NO_CC, 0, nullptr, 0, ""},

  // chip_melody and chip_rhythm: the macros, then the sound (microcell/chip/controls.h)
  MC_CHIP_ENGINE_CONTROLS(MELODY, RHYTHM),
};

static constexpr uint16_t CONTROL_COUNT = sizeof(CONTROLS) / sizeof(CONTROLS[0]);

static const mc::EngineDecl ENGINES[] = {
  MC_CHIP_ENGINE_DECLS,
};

// The signals the hands make, in a fixed order (play.h's InputIndex): new ones go at the end.
static const mc::route::InputDecl INPUTS[] = {
  {"pad.1", "Pad 1", mc::route::KIND_PAD},
  {"pad.2", "Pad 2", mc::route::KIND_PAD},
  {"pad.3", "Pad 3", mc::route::KIND_PAD},
  {"pad.4", "Pad 4", mc::route::KIND_PAD},
  {"pad.5", "Pad 5", mc::route::KIND_PAD},
  {"joy.x", "Joystick X", mc::route::KIND_BIPOLAR},
  {"joy.y", "Joystick Y", mc::route::KIND_BIPOLAR},
  {"joy.click", "Joystick click", mc::route::KIND_GATE},
  {"enc.turn", "Encoder", mc::route::KIND_RELATIVE},
  {"enc.push", "Encoder push", mc::route::KIND_GATE},
};
static constexpr uint8_t INPUT_DECL_COUNT = sizeof(INPUTS) / sizeof(INPUTS[0]);
static_assert(INPUT_DECL_COUNT == INPUT_COUNT, "INPUTS and play.h's InputIndex disagree");

// The default routes: what SoundPal sends as a controller (and, with local play on, plays itself).
// Pads: notes with poly pressure; the stick: pitch bend and CC 1 (Motion, pushed up); the encoder:
// relative CC 16. A host edits the live table (SysEx 30..35); NVS keeps it.
#define PAD_ROUTES(i) \
  {i, mc::route::T_NOTE, mc::route::NOTE_FROM_SIGNAL, 1}, \
  {i, mc::route::T_POLY_PRESSURE, mc::route::NOTE_FROM_SIGNAL, 1}
static const mc::route::Route ROUTES[] = {
  PAD_ROUTES(0), PAD_ROUTES(1), PAD_ROUTES(2), PAD_ROUTES(3), PAD_ROUTES(4),
  {IN_JOY_X, mc::route::T_BEND, 0, 1, 0.0f, 1.0f},
  {IN_JOY_Y, mc::route::T_CC, 1, 1, -1.0f, 1.0f},
  {IN_ENC_TURN, mc::route::T_CC_RELATIVE, 16, 1},
};
#undef PAD_ROUTES
static constexpr uint8_t ROUTE_COUNT = sizeof(ROUTES) / sizeof(ROUTES[0]);

#ifndef SOUNDPAL_VERSION
#define SOUNDPAL_VERSION "0.1.0"
#endif

static constexpr uint8_t SNAPSHOTS = 8;

// Identity model 3 in the microcell family (ChromaField 1, ChipCell 2). Bank 0: eight snapshots
// of both engines' preset controls; banks 1 and 2 the chip's factory patches and kits.
static const mc::DeviceDecl SOUNDPAL = {
  "soundpal_color", "SoundPal Color", SOUNDPAL_VERSION, 0x03,
  CONTROLS, CONTROL_COUNT, ENGINES, 2, {0, SNAPSHOTS, true},
  INPUTS, INPUT_DECL_COUNT, ROUTES, ROUTE_COUNT,
};

}  // namespace soundpal
