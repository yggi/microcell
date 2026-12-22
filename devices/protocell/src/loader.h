#pragma once
// The cells instrument in the first slot, built on core 0 while the sound goes on. One task, made at the start and asleep
// between loads: one a load found no 16 KB in a row for its stack once an instrument's tables had filled internal RAM,
// and the old one played on (the run of 2026-12-22). The loop asks for what is wanted (service()); the engine fades the
// old one first and is silent until the new one is there.
//
// Where its memory goes (lib microcell/rt/place.h): the wave tables to PSRAM, then the delay lines to internal RAM, then
// the tables its notes read most beside them. The tables are the library's, kept for good, so an instrument's leave
// internal RAM with it: what one costs doesn't depend on what was played before.
//
// A piece from a host (slots.h) may ask for more than the board has. One whose tables don't fit is refused, the noises
// kept from others let go first; one that was playing when the device crashed isn't taken up again at the next start
// (blamed()), so no slot can keep the device from starting.
#include <Arduino.h>
#include <esp_attr.h>
#include <esp_heap_caps.h>
#include <esp_system.h>
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>
#include <microcell/log.h>
#include <microcell/rt/place.h>

#include <atomic>
#include <memory>
#include <new>
#include <string>
#include <vector>

#include "audio.h"
#include "controls.h"

namespace protocell::loader {

static_assert(INSTRUMENT_VOICES == mc::cells::Instrument::VOICES, "the manifest says how many voices an instrument may have");

static constexpr size_t KEEP = 16 * 1024;        // internal RAM left for everything else
static constexpr int WARM_LO = 36, WARM_HI = 84;  // the notes whose tables go to internal RAM
static constexpr size_t SPARE = 96 * 1024;       // PSRAM left for the notes it will play

// A program: its number, its name and its bytecode
struct Piece {
  int program = -1;
  std::string name;
  std::vector<uint8_t> code;
};

// What plays, as the console and the button need it: written by the loader while `busy`, read by the loop after.
struct Loaded {
  int index = -1;     // its program
  std::string name;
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
inline TaskHandle_t task = nullptr;

namespace detail {
inline Piece next;
inline int stale = -1;  // a program whose slot was written anew

// What plays, kept over a crash's restart (not over a power cut): a slot's program, or -1
struct Kept {
  uint32_t magic;
  int32_t program;
};
static constexpr uint32_t MAGIC = 0x50524f54;
RTC_NOINIT_ATTR inline Kept kept;
inline uint32_t waves = 0;  // the playing one's (Instrument::waves)

// The next one built, or null and why
inline std::unique_ptr<mc::cells::Instrument> build() {
  using namespace mc::rt;
  for (int attempt = 0; attempt < 2; ++attempt) {
    try {
      auto in = std::make_unique<mc::cells::Instrument>();
      place::keep = SIZE_MAX;
      bool ok = in->begin(next.code.data(), next.code.size(), audio::RATE);  // its tables and noises, made or found
      place::keep = KEEP;
      ok = ok && in->begin(next.code.data(), next.code.size(), audio::RATE);  // its delay lines
      if (!ok) return loaded.error = in->why(), nullptr;
      if (heap_caps_get_free_size(MALLOC_CAP_SPIRAM) >= SPARE) return in;
    } catch (const std::bad_alloc&) {
    }
    mc::cells::render::noises().clear();  // (nothing plays: room for its own)
  }
  loaded.error = "it needs more memory than there is";
  return nullptr;
}

inline void load() {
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
  loaded = Loaded{};
  loaded.index = next.program, loaded.name = next.name;
  std::unique_ptr<mc::cells::Instrument> in = build();
  if (in) {
    in->warm(WARM_LO, WARM_HI, place::isFast);
    waves = in->waves();
    loaded.kit = in->kit();
    for (int k = 0; k < in->voices() && in->kit(); ++k) loaded.notes[loaded.noteCount++] = static_cast<uint8_t>(in->kitNote(k));
    for (int k = 0; k < in->knobs(); ++k) loaded.knobs[loaded.knobCount++] = in->knobName(k);
    engine.offer(in.release());
  } else {
    waves = 0;
    mc::logPrintf("cells: %s: %s", next.name.c_str(), loaded.error.c_str());
  }
  loaded.buildMs = millis() - t0;
  loaded.fast = place::stats.fast, loaded.slow = place::stats.slow;
  enableCore0WDT();
}

inline void run(void*) {
  for (;;) {
    ulTaskNotifyTake(pdTRUE, portMAX_DELAY);
    load();
    busy.store(false, std::memory_order_release);
  }
}
}  // namespace detail

// Once, at the start, before an instrument can take the memory
inline bool begin() { return xTaskCreatePinnedToCore(detail::run, "loader", 16 * 1024, nullptr, 1, &task, 0) == pdPASS; }

// The slot that was playing when the device last crashed, or -1. Once, at the start.
inline int blamed() {
  const esp_reset_reason_t why = esp_reset_reason();
  const bool crashed = why == ESP_RST_PANIC || why == ESP_RST_INT_WDT || why == ESP_RST_TASK_WDT || why == ESP_RST_WDT;
  const int program = crashed && detail::kept.magic == detail::MAGIC ? static_cast<int>(detail::kept.program) : -1;
  detail::kept = {detail::MAGIC, -1};
  return program;
}

// A program's slot was written: loaded again if it is the one that plays. From the loop, as service() is.
inline void renew(int program) { detail::stale = program; }

// Each turn of the loop: program `wanted` loaded if it isn't, `find` giving its bytecode. True while a load runs.
template <typename Find>
inline bool service(int wanted, Find&& find) {
  if (busy.load(std::memory_order_acquire)) return true;
  if (detail::stale >= 0 && detail::stale == loaded.index) loaded.index = -1;
  detail::stale = -1;
  if (wanted == loaded.index || !task || !audio::i2s.running()) return false;
  detail::next = Piece{};
  detail::next.program = wanted;
  find(detail::next);  // (one it can't find is empty, which the reader refuses, saying so)
  detail::kept = {detail::MAGIC, wanted >= SLOT_FIRST ? wanted : -1};
  busy = true;
  xTaskNotifyGive(task);
  return true;
}

}  // namespace protocell::loader
