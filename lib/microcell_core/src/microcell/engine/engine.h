#pragma once
#include <cstddef>
#include <cstdint>

#include "../midi.h"

// ============================================================================
// An engine: a sound a device makes inside itself, played by MIDI like the gear on its cables.
// The device runs its engines on one audio task (Stage, stage.h) and reaches each through a port
// (Port, port.h) that the voices send to by route, as they send to a UART. chip and the cells
// interpreter are the engines meant for it; a test engine (sine.h) proves the path.
// Plan: https://claude.ai/artifact/D5VUxiGTG6FwKNf6GAPoGX (approved 2026-12-20). Pure: no Arduino.
// ============================================================================

namespace mc::engine {

class Engine {
public:
  virtual ~Engine() = default;
  // As the device's manifest names it ("chip_melody", "cells", "test").
  virtual const char* id() const = 0;
  // Once, before any other call, on the audio task.
  virtual void begin(uint32_t rate) = 0;
  // A channel message, at the frame the stage has rendered to.
  virtual void midi(const MidiMsg& m) = 0;
  // `frames` frames into `left` and `right`, written (not added), full scale -1..1.
  virtual void render(float* left, float* right, size_t frames) = 0;
  // Whether what it rendered last was silence and nothing else: the stage mixes nothing of it then.
  virtual bool silent() const { return false; }
};

}  // namespace mc::engine
