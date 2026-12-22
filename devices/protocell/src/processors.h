#pragma once
// What a part's notes pass before its instrument: a processor of cells' own, its step sequencer (src/instruments.h, as
// cells writes it), played by the clock. This only holds the places, one a part, and says who does what when; what a
// processor does with keys and ticks is the library's (cells/processor.h).
//
// Three tasks, all on core 0:
//   the loop      begins and ends them (service()), the reading done on the loader's task between two instruments
//   the planner   lays the notes ahead, a part at a time; above the loop, so an instrument being built doesn't hold it
//   the midi task plays: keys in, ticks in, notes to the part's port (note(), tick(), play())
// A processor is some 200 KB of small blocks, all in PSRAM (rt/memory.h toPsram): internal RAM is the sound's.
#include <Arduino.h>
#include <esp_heap_caps.h>
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>
#include <microcell/cells/processor.h>
#include <microcell/engine/port.h>
#include <microcell/log.h>
#include <microcell/rt/memory.h>

#include <atomic>
#include <cmath>
#include <new>
#include <string>

#include "audio.h"
#include "controls.h"
#include "instruments.h"
#include "loader.h"

namespace protocell::processors {

struct Piece {
  const uint8_t* code;
  size_t size;
};
static constexpr Piece PIECES[PROCESSES] = {{nullptr, 0}, {instruments::SEQUENCER, sizeof(instruments::SEQUENCER)}};

// Whose turn it is with a part's processor
enum class State : uint8_t {
  Empty,     // the loop's: nothing there
  Building,  // the loader's task's
  Playing,   // the planner's and the midi task's
  Stopping,  // the midi task's: to let go what sounds
  Ending,    // the planner's: to give its memory back
};

struct Place {
  mc::cells::Processor* p = nullptr;  // in PSRAM, made at the start
  std::atomic<State> state{State::Empty};
  uint8_t which = PROCESS_OFF;  // what is there, or was refused; the loop's, the loader's while Building
  std::string error;            // why it isn't: the loader's while Building
  uint32_t buildMs = 0, worstUs = 0, windows = 0;
  uint64_t us = 0;  // the planner's time since the last look
  uint32_t late = 0;  // windows laid after they were due
};
inline Place places[PARTS];
inline TaskHandle_t task = nullptr;

inline bool on(int part) { return places[part].state.load(std::memory_order_acquire) == State::Playing; }

namespace detail {
inline int next = 0;  // the part the loader's task builds for

inline void build() {
  Place& at = places[next];
  const uint32_t t0 = millis();
  mc::rt::memory::toPsram(true);
  try {
    if (at.p->begin(PIECES[at.which].code, PIECES[at.which].size)) {
      if (heap_caps_get_free_size(MALLOC_CAP_SPIRAM) < loader::SPARE) at.p->end(), at.error = "it needs more memory than there is";
    } else {
      at.error = at.p->error();
    }
  } catch (const std::bad_alloc&) {
    at.error = "it needs more memory than there is";
  }
  mc::rt::memory::toPsram(false);
  at.buildMs = millis() - t0;
  if (!at.error.empty()) mc::logPrintf("processor: %s: %s", PROCESSORS[at.which], at.error.c_str());
  at.state.store(at.error.empty() ? State::Playing : State::Empty, std::memory_order_release);
}

// One piece of work, the most urgent first: a part about to run out of notes, then new keys, then the notes to come
inline bool plan() {
  using mc::cells::live::WINDOW;
  static int turn = 0;
  for (Place& at : places)
    if (at.state.load(std::memory_order_acquire) == State::Ending) {
      at.p->end();
      at.state.store(State::Empty, std::memory_order_release);
      return true;
    }
  for (int what = 0; what < 3; ++what)
    for (int k = 0; k < PARTS; ++k) {
      const int part = (turn + k) % PARTS;
      Place& at = places[part];
      if (!on(part)) continue;
      const long ahead = at.p->ahead();
      if (what == 0 ? ahead >= WINDOW : what == 1 ? !at.p->asked() : ahead >= 3 * WINDOW) continue;
      const uint64_t t0 = audio::nowUs();
      if (!(what == 1 ? at.p->take() : at.p->lay())) continue;
      const uint32_t us = static_cast<uint32_t>(audio::nowUs() - t0);
      at.us += us, ++at.windows, at.late += what == 0 && ahead < 0;
      if (us > at.worstUs) at.worstUs = us;
      turn = part + 1;
      return true;
    }
  return false;
}

inline void run(void*) {
  mc::rt::memory::toPsram(true);
  for (;;) {
    try {
      if (plan()) continue;
    } catch (const std::bad_alloc&) {
      static bool said = false;
      if (!said) said = true, mc::logPrintf("processor: no memory for the notes to come");
      vTaskDelay(20);
    }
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
  return xTaskCreatePinnedToCore(detail::run, "planner", 10 * 1024, nullptr, 2, &task, 0) == pdPASS;
}

// ---- the loop's: every part given the processor `wanted(part)` says, one at a time, once no instrument is being built

template <typename Wanted>
inline void service(Wanted&& wanted) {
  if (!task || loader::busy()) return;
  for (int part = 0; part < PARTS; ++part) {
    Place& at = places[part];
    const uint8_t want = wanted(part);
    if (want == at.which) continue;
    const State s = at.state.load(std::memory_order_acquire);
    if (s == State::Playing) at.which = PROCESS_OFF, at.state.store(State::Stopping, std::memory_order_release);  // (first what is there goes)
    if (s != State::Empty) continue;
    at.which = want, at.error.clear();
    if (want == PROCESS_OFF) continue;
    detail::next = part;
    at.state.store(State::Building, std::memory_order_release);
    if (!loader::lend(detail::build)) at.which = PROCESS_OFF, at.state.store(State::Empty, std::memory_order_release);  // (the next turn)
    return;
  }
}

// ---- the midi task's

namespace detail {
// A note for its part, at its frame; a frame before the start: at once
struct Put {
  mc::engine::Port& port;
  void operator()(const mc::MidiMsg& m, double frame) const {
    if (frame < 0) port.send(m);
    else port.put(m, static_cast<uint32_t>(std::llround(frame)));
  }
};
}  // namespace detail

// A message for a part's instrument: true where the processor takes it instead
inline bool note(int part, const mc::MidiMsg& m) {
  if (!on(part)) return false;
  mc::cells::Processor& p = *places[part].p;
  if (m.isNoteOn()) return p.noteOn(m.data1, m.data2), true;
  if (m.isNoteOff()) return p.noteOff(m.data1);  // (one struck before it was there: the instrument's)
  return m.type() == 0xA0;  // (a key's pressure: that key doesn't sound)
}
inline void letGo(int part) {
  if (on(part)) places[part].p->letGo();
}
inline void tick(uint32_t n, double frame, double every) {
  for (int part = 0; part < PARTS; ++part)
    if (on(part)) places[part].p->tick(n, frame, every);
}
// Every millisecond, after the clock: what is due before frame `until` played, `running` saying whether the clock is.
// True while keys are held that want the clock, all of whose first notes are there.
inline bool play(mc::engine::Port* ports, bool running, double until) {
  bool holding = false, set = true;
  for (int part = 0; part < PARTS; ++part) {
    Place& at = places[part];
    const State s = at.state.load(std::memory_order_acquire);
    if (s != State::Playing && s != State::Stopping) continue;
    const detail::Put put{ports[part]};
    if (s == State::Stopping) {
      at.p->letGo(), at.p->stop(put);
      at.state.store(State::Ending, std::memory_order_release);
      continue;
    }
    if (!running && at.p->ticking()) at.p->stop(put);
    at.p->play(until, put);
    if (at.p->holding()) holding = true, set = set && at.p->set();
  }
  return holding && (running || set);
}

}  // namespace protocell::processors
