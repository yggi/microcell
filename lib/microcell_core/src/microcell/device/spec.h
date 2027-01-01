#pragma once
// A device declared with a piece of cells, as tools/declare writes it (src/piece.h) and run.h runs it: the piece in two
// halves of bytecode, what each of its controls sets in them, what its pads play, and its pins. Pure.
#include <cstddef>
#include <cstdint>

#include "../controls.h"

namespace mc::device {

// What a control sets, one for each of the device's controls in their order
enum class Sets : uint8_t {
  Tempo,       // the clock, in beats a minute
  Volume,      // the output, 0 to 1
  Knob,        // a knob of the instrument (`cell`), heard as it turns
  Instrument,  // a slider of the instrument (`at`, among its bytecode's controls): built again with it
  Processor,   // one of the processor's, likewise
};
struct Setting {
  Sets what;
  const char* cell = "";
  uint8_t at = 0;
};

struct Code {
  const uint8_t* data = nullptr;
  size_t size = 0;
};

// What a pad plays: a note or a chord, in semitones from the key the voice is written at
struct Step {
  static constexpr int MOST = 8;
  uint8_t count;
  int8_t notes[MOST];
};

struct Pads {
  const uint8_t* pins = nullptr;
  const Step* plays = nullptr;
  uint8_t count = 0;
  uint8_t input = 0;  // the first one's place among the device's inputs
  uint8_t key = 60;   // the MIDI note that is 0 semitones
};
struct Pot {
  uint8_t pin;
  uint8_t input;
};

struct Spec {
  const DeviceDecl& decl;
  const char* id;     // in NVS, and how its console answers
  const char* maker;  // on USB, and its two ports there
  const char* const* ports;
  const Setting* settings;
  float bpm;          // the piece's tempo, where no control sets it
  const char* voice;  // the instrument's head
  Code instrument, processor;  // (no processor: the keys go to the instrument as they are)
  Pads pads;
  const Pot* pots;
  uint8_t potCount;
  int i2sData, i2sBitClock, i2sWordClock;
  int ampGain = -1, led = -1;
};

}  // namespace mc::device
