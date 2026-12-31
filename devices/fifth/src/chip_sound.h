#pragma once
// fifth's chip heard: one mc::chip::Engine (lib chip/engine.h) in the engine stage's last slot (audio.h), at the stage's
// 48 kHz (MC_CHIP_RATE, platformio.ini), beside the cells parts. The Chip route's port (mc::brain::ports::F) sends to it:
// a track's program is chip_melody's preset, a track on channel 10 plays chip_rhythm's kit, its program the kit's preset.
// Its four voices are shared by every track on the route, as ChipCell's are by its channels.
// Plan: https://claude.ai/artifact/MqCz6FCcKjcT17EAww9Ztj, step 3.
#include <microcell/chip/engine.h>
#include <microcell/engine/port.h>

#include "audio.h"

namespace fifth::chipsound {

static constexpr size_t SLOT = audio::SLOTS - 1;
static_assert(mc::chip::SAMPLE_RATE == audio::RATE, "the chip built for the stage's rate (MC_CHIP_RATE)");

inline mc::chip::Engine engine;

// What program `program` is on channel `channel`: a kit's preset on 10, else a melody preset; "" past the presets.
inline const char* presetName(uint8_t channel, uint8_t program) {
  if (channel == mc::chip::Engine::RHYTHM_CHANNEL) return program < mc::chip::RHYTHM_PRESET_COUNT ? mc::chip::RHYTHM_PRESET_NAMES[program] : "";
  return program < mc::chip::MELODY_PRESET_COUNT ? mc::chip::MELODY_PRESET_NAMES[program] : "";
}

// Once, before audio::start(): the chip on the stage, and the port the Chip route sends on.
inline mc::engine::Port* begin() {
  audio::stage.add(SLOT, engine, audio::RATE);
  static mc::engine::Port port(audio::stage.events(SLOT), audio::stage.clock());
  return &port;
}

}  // namespace fifth::chipsound
