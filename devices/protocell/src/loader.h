#pragma once
// The cells instrument in the first slot, built on core 0 while the sound goes on: a saw's wave tables take over a
// second the first time, a noise four (cells bench, 2026-12-22). A task per load, gone after it, so its 16 KB of stack
// are free while something plays. The loop asks for what is wanted (service()); the engine fades the old one first and
// is silent until the new one is there.
//
// Where its memory goes (lib microcell/rt/place.h): the wave tables to PSRAM, then the delay lines to internal RAM, then
// the tables its notes read most beside them. The tables are the library's, kept for good, so an instrument's leave
// internal RAM with it: what one costs doesn't depend on what was played before.
#include <Arduino.h>
#include <esp_heap_caps.h>
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>
#include <microcell/log.h>
#include <microcell/rt/place.h>

#include <atomic>
#include <memory>
#include <string>

#include "audio.h"
#include "instruments.h"

namespace protocell::loader {

static constexpr size_t KEEP = 24 * 1024;        // internal RAM left for everything else
static constexpr int WARM_LO = 36, WARM_HI = 84;  // the notes whose tables go to internal RAM

// What plays, as the console and the button need it: written by the loader while `busy`, read by the loop after.
struct Loaded {
  int index = -1;
  bool kit = false;
  std::string error;  // why it can't be played
  uint8_t notes[mc::cells::Instrument::VOICES] = {};
  int noteCount = 0;
  std::string knobs[mc::cells::Instrument::KNOBS];
  int knobCount = 0;
  uint32_t buildMs = 0;
  size_t fast = 0, slow = 0;  // its tables and delay lines, and every table kept so far, in internal RAM and in PSRAM
};
inline Loaded loaded;
inline std::atomic<bool> busy{false};

namespace detail {
inline int next = 0;
inline uint32_t waves = 0;  // the playing one's (Instrument::waves)

inline void run(void*) {
  using namespace mc::rt;
  mc::cells::Engine& engine = audio::cells;
  mc::cells::Instrument* old = nullptr;
  engine.retire();
  while (!engine.take(&old)) vTaskDelay(1);
  delete old;

  // (seconds of work without a pause: the idle task, which the watchdog asks after, doesn't run meanwhile)
  disableCore0WDT();
  place::keep = SIZE_MAX;
  mc::cells::cool(waves, place::isFast);
  const uint32_t t0 = millis();
  auto in = std::make_unique<mc::cells::Instrument>();
  const instruments::Bytes& code = instruments::BYTECODE[next];
  loaded = Loaded{};
  loaded.index = next;
  bool ok = in->begin(code.data, code.size, audio::RATE);  // its tables and noises, made or found
  if (ok) {
    place::keep = KEEP;
    ok = in->begin(code.data, code.size, audio::RATE);  // its delay lines
  }
  if (ok) {
    in->warm(WARM_LO, WARM_HI, place::isFast);
    waves = in->waves();
    loaded.kit = in->kit();
    for (int k = 0; k < in->voices() && in->kit(); ++k) loaded.notes[loaded.noteCount++] = static_cast<uint8_t>(in->kitNote(k));
    for (int k = 0; k < in->knobs(); ++k) loaded.knobs[loaded.knobCount++] = in->knobName(k);
    engine.offer(in.release());
  } else {
    waves = 0;
    loaded.error = in->why();
    mc::logPrintf("cells: %s: %s", instruments::NAMES[next], loaded.error.c_str());
  }
  loaded.buildMs = millis() - t0;
  loaded.fast = place::stats.fast, loaded.slow = place::stats.slow;
  enableCore0WDT();
  busy.store(false, std::memory_order_release);
  vTaskDelete(nullptr);
}
}  // namespace detail

// Each turn of the loop: instrument `wanted` loaded if it isn't. True while a load runs.
inline bool service(int wanted) {
  if (busy.load(std::memory_order_acquire)) return true;
  if (wanted == loaded.index || !audio::i2s.running()) return false;
  detail::next = wanted;
  busy = true;
  if (xTaskCreatePinnedToCore(detail::run, "loader", 16 * 1024, nullptr, 1, nullptr, 0) != pdPASS) {
    busy = false;
    return false;  // (no room for its stack now: the next turn asks again)
  }
  return true;
}

}  // namespace protocell::loader
