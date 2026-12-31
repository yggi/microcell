#pragma once
// What a part's notes pass before its instrument (the library's cells/places.h, which this gives protocell's own): a processor of cells', the piece a host sent for its channel, or
// until then its step sequencer with nothing on its steps (slots.h), played by the clock. This only holds the places, one a part, and says who does what when; what a
// processor does with keys and ticks is the library's (cells/processor.h).
//
// Three tasks, all on core 0:
//   the loop      begins and ends them (service()), the reading done on the loader's task between two instruments
//   the planner   lays the notes ahead, a part at a time; above the loop, so an instrument being built doesn't hold it
//   the midi task plays: keys in, ticks in, notes to the part's port (note(), tick(), play())
// A piece changed for another while it plays: the next is built beside it, however long that takes, and then takes its
// place at the beat it is at. Another piece chosen while one runs waits for that to come round, and starts there from its
// own top.
// A processor is some 200 KB of small blocks, all in PSRAM (rt/memory.h toPsram): internal RAM is the sound's. Where there
// is no room for two, the one that plays is given up first, and what is laid ahead of it plays on meanwhile.
#include <Arduino.h>
#include <esp_heap_caps.h>
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>
#include <microcell/cells/places.h>
#include <microcell/log.h>
#include <microcell/rt/memory.h>

#include <cstdarg>
#include <new>

#include "audio.h"
#include "controls.h"
#include "loader.h"

namespace protocell::processors {

using mc::cells::places::Beside;
using mc::cells::places::Place;
using mc::cells::places::State;

namespace detail {
// The pieces a host sent that were there, kept over a crash's restart
struct Kept {
  uint32_t magic;
  uint16_t slot[PARTS];
};
static constexpr uint32_t MAGIC = 0x50524f43;
RTC_NOINIT_ATTR inline Kept kept;

// What the library's places run on here
struct Host {
  static uint64_t nowUs() { return audio::nowUs(); }
  static uint32_t millis() { return ::millis(); }
  static void log(const char* fmt, ...) {
    char b[160];
    va_list a;
    va_start(a, fmt);
    vsnprintf(b, sizeof b, fmt, a);
    va_end(a);
    mc::logPrintf("%s", b);
  }
  static void toPsram(bool on) { mc::rt::memory::toPsram(on); }
  static bool roomLeft() { return heap_caps_get_free_size(MALLOC_CAP_SPIRAM) >= loader::SPARE; }
  static bool lend(void (*work)()) { return loader::lend(work); }
  static bool busy() { return loader::busy(); }
  static void keep(int part, uint16_t slot) { kept.slot[part] = slot > PROCESSOR_OF ? slot : 0; }
};
}  // namespace detail

using Run = mc::cells::places::Places<PARTS, detail::Host>;
inline auto& places = Run::places;
inline TaskHandle_t task = nullptr;

inline bool on(int part) { return Run::on(part); }

namespace detail {
inline void run(void*) {
  mc::rt::memory::toPsram(true);
  for (;;) {
    if (Run::step()) continue;
    vTaskDelay(1);
  }
}
}  // namespace detail

// Once, at the start, before the instruments take the memory
inline bool begin() {
  for (Place& at : places) {
    void* m = heap_caps_aligned_alloc(alignof(mc::cells::Processor), sizeof(mc::cells::Processor), MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (!m) return false;
    at.p = new (m) mc::cells::Processor();
  }
  if (xTaskCreatePinnedToCore(detail::run, "planner", 10 * 1024, nullptr, 2, &task, 0) != pdPASS) return false;
  return Run::running = true;
}

// ---- the loop's
inline void renew(uint16_t slot) { Run::renew(slot); }
inline uint16_t before(int part) { return Run::before(part); }
template <typename Wanted, typename Find>
inline void service(Wanted&& wanted, Find&& find) {
  Run::service(wanted, find);
}

// Of each part, the slot of a sent piece that was there when the device last crashed, or 0. Once, at the start.
inline void blamed(int (&slot)[PARTS]) {
  const bool known = loader::afterCrash() && detail::kept.magic == detail::MAGIC;
  for (int p = 0; p < PARTS; ++p) slot[p] = known ? detail::kept.slot[p] : 0, detail::kept.slot[p] = 0;
  detail::kept.magic = detail::MAGIC;
}

// ---- the midi task's
inline bool note(int part, const mc::MidiMsg& m) { return Run::note(part, m); }
inline void follow(int part, uint8_t run, uint8_t transpose) { Run::follow(part, run, transpose); }
inline int32_t place(int part) { return Run::place(part); }
inline void leave(int part, uint8_t key, double ticks) { Run::leave(part, key, ticks); }
inline void letGo(int part) { Run::letGo(part); }
inline void tick(uint32_t n, double frame, double every) { Run::tick(n, frame, every); }
inline bool play(mc::engine::Port* ports, bool running, double until) { return Run::play(ports, running, until); }

}  // namespace protocell::processors
