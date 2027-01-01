#pragma once
// A declared device's two halves of its piece (run.h), built on core 0 while the sound goes on: the instrument, and what
// its keys pass before it. Each from its bytecode, and again with a slider's new value written into it (cells/value.h):
// an instrument fades, is built (some 40 ms on an S3) and is back; a processor is built beside the one that plays and
// takes its place at the beat it is at (cells/places.h).
// Lifted from devices/protocell/src/loader.h and processors.h @ b158c77, for one part whose piece is its own.
#ifdef ESP_PLATFORM
#include <Arduino.h>
#include <esp_heap_caps.h>
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>

#include <atomic>
#include <cstdarg>
#include <cstring>
#include <memory>
#include <new>
#include <string>
#include <vector>

#include "../cells/places.h"
#include "../cells/value.h"
#include "../log.h"
#include "../rt/memory.h"
#include "../rt/place.h"
#include "sound.h"
#include "spec.h"

namespace mc::device::pieces {

static constexpr size_t KEEP = 16 * 1024;         // internal RAM left for everything else
static constexpr int WARM_LO = 36, WARM_HI = 84;  // the notes whose tables go to internal RAM
static constexpr size_t SPARE = 96 * 1024;        // PSRAM left for the notes it will play

inline TaskHandle_t task = nullptr, planner = nullptr;
inline std::atomic<bool> working{false};
inline bool busy() { return working.load(std::memory_order_acquire); }

namespace detail {
inline void (*job)() = nullptr;
inline void run(void*) {
  for (;;) {
    ulTaskNotifyTake(pdTRUE, portMAX_DELAY);
    disableCore0WDT();  // (long work without a pause)
    job();
    enableCore0WDT();
    working.store(false, std::memory_order_release);
  }
}
}  // namespace detail

// `work` on the builder's task; false while it works. From the loop.
inline bool lend(void (*work)()) {
  if (!task || busy()) return false;
  detail::job = work;
  working.store(true, std::memory_order_release);
  xTaskNotifyGive(task);
  return true;
}

// ---- the instrument
inline std::vector<uint8_t> instrument, processor;  // as they are to play: the loop's, and the builder's while it works
inline std::atomic<bool> instrumentStale{false}, processorStale{false};
inline std::string why;       // the instrument's trouble, "" for none: the loop's while nothing is built
inline uint32_t buildMs = 0;  // what the last one took
inline const char* head = nullptr;
// What the knobs are set to, given again to each instrument as it comes: run.h's
inline float (*knobAt)(const char* cell) = nullptr;
inline char knobs[cells::Instrument::KNOBS][32] = {};  // its knobs' cells, in its order

// A knob by its cell, turned at once; where its instrument isn't there yet, taken up with it
inline void turn(const char* cell, float v) {
  for (int k = 0; k < cells::Instrument::KNOBS && !busy(); ++k)
    if (std::strcmp(knobs[k], cell) == 0) sound::voice.turn(k, v);
}

namespace detail {
inline std::unique_ptr<cells::Instrument> made() {
  using namespace rt;
  for (int attempt = 0; attempt < 2; ++attempt) {
    try {
      auto in = std::make_unique<cells::Instrument>();
      place::keep = SIZE_MAX;
      bool ok = in->begin(instrument.data(), instrument.size(), sound::RATE, head);  // its tables and noises
      place::keep = KEEP;
      ok = ok && in->begin(instrument.data(), instrument.size(), sound::RATE, head);  // its delay lines
      if (!ok) return why = in->why(), nullptr;
      if (heap_caps_get_free_size(MALLOC_CAP_SPIRAM) >= SPARE) return in;
    } catch (const std::bad_alloc&) {
    }
    cells::render::noises().clear();
  }
  return why = "it needs more memory than there is", nullptr;
}
inline void build() {
  using namespace rt;
  static uint32_t waves = 0;
  cells::Instrument* old = nullptr;
  sound::voice.retire();
  while (!sound::voice.take(&old)) vTaskDelay(1);
  delete old;
  const uint32_t t0 = millis();
  place::keep = SIZE_MAX;
  cells::cool(waves, place::isFast);
  waves = 0, why.clear();
  if (auto in = made()) {
    in->warm(WARM_LO, WARM_HI, place::isFast, 0);
    waves = in->waves();
    for (int k = 0; k < cells::Instrument::KNOBS; ++k) std::strncpy(knobs[k], in->knobName(k), sizeof knobs[k] - 1);
    sound::voice.offer(in.release());
    for (int k = 0; k < cells::Instrument::KNOBS; ++k)
      if (knobs[k][0] && knobAt) sound::voice.turn(k, knobAt(knobs[k]));
  } else {
    logPrintf("cells: the instrument: %s", why.c_str());
  }
  buildMs = millis() - t0;
}

// ---- the processor
struct Host {
  static uint64_t nowUs() { return sound::nowUs(); }
  static uint32_t millis() { return ::millis(); }
  static void log(const char* fmt, ...) {
    char b[160];
    va_list a;
    va_start(a, fmt);
    vsnprintf(b, sizeof b, fmt, a);
    va_end(a);
    logPrintf("%s", b);
  }
  static void toPsram(bool on) { rt::memory::toPsram(on); }
  static bool roomLeft() { return heap_caps_get_free_size(MALLOC_CAP_SPIRAM) >= SPARE; }
  static bool lend(void (*work)()) { return pieces::lend(work); }
  static bool busy() { return pieces::busy(); }
  static void keep(int, uint16_t) {}
};
}  // namespace detail

using Before = cells::places::Places<1, detail::Host>;

// Once, before the sound starts and an instrument can take the memory; false where there is none for it
inline bool begin(const Spec& s) {
  instrument.assign(s.instrument.data, s.instrument.data + s.instrument.size);
  processor.assign(s.processor.data, s.processor.data + s.processor.size);
  head = s.voice, instrumentStale = true;
  if (xTaskCreatePinnedToCore(detail::run, "builder", 16 * 1024, nullptr, 1, &task, 0) != pdPASS) return false;
  if (processor.empty()) return true;
  void* m = heap_caps_aligned_alloc(alignof(cells::Processor), sizeof(cells::Processor), MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
  if (!m) return false;
  Before::places[0].p = new (m) cells::Processor();
  const auto plan = [](void*) {
    rt::memory::toPsram(true);
    for (;;)
      if (!Before::step()) vTaskDelay(1);
  };
  if (xTaskCreatePinnedToCore(plan, "planner", 10 * 1024, nullptr, 2, &planner, 0) != pdPASS) return false;
  return Before::running = true;
}

// A slider of a half set; false where it can't be written. From the loop, while nothing is built.
inline bool set(bool ofProcessor, uint8_t at, float v) {
  std::vector<uint8_t>& code = ofProcessor ? processor : instrument;
  std::vector<uint8_t> now = cells::value::set(code.data(), code.size(), at, v);
  if (now.empty()) return false;
  if (now == code) return true;
  code.swap(now);
  (ofProcessor ? processorStale : instrumentStale) = true;
  return true;
}

// Each turn of the loop: what is stale built
inline void service() {
  if (busy()) return;
  if (instrumentStale.exchange(false) && !lend(detail::build)) instrumentStale = true;
  if (busy() || !Before::running) return;
  if (processorStale.exchange(false)) Before::renew(1);
  Before::service([](int) -> uint16_t { return 1; }, [](uint16_t, std::vector<uint8_t>& code) { return code = processor, std::string("the processor"); });
}

}  // namespace mc::device::pieces
#endif  // ESP_PLATFORM
