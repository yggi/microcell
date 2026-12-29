#pragma once
// What a part's notes pass before its instrument: a processor of cells', the piece a host sent for its channel, or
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
#include <microcell/cells/processor.h>
#include <microcell/engine/port.h>
#include <microcell/log.h>
#include <microcell/rt/memory.h>

#include <atomic>
#include <cmath>
#include <new>
#include <string>
#include <vector>

#include "audio.h"
#include "controls.h"
#include "loader.h"

namespace protocell::processors {

// Whose turn it is with a part's piece
enum class State : uint8_t {
  Empty,     // the loop's: nothing there
  Building,  // the loader's task's
  Ready,     // the planner's
  Renewing,  // the planner's: more laid ahead, then the piece given up for the next, while the player plays on
  Waiting,   // the loop's: the player plays what is laid, the next piece is to be built
  Stopping,  // the midi task's: to let go what sounds
  Ending,    // the planner's: to give its memory back
};

// How many windows are laid ahead before a piece is given up for the next, no room being there for both: some 250 ms,
// and silence for as long as the build takes longer
static constexpr int COVER = 6;

// The piece built beside the one that plays
enum class Beside : uint8_t {
  None,
  Built,   // the loop's: to be handed over, or not wanted any more
  Refused, // the loop's: it can't be played, `error` says why
  Tight,   // the loop's: no room for both
  Handed,  // the planner's: to take the other's place
};

struct Place {
  mc::cells::Processor* p = nullptr;  // in PSRAM, made at the start
  std::atomic<State> state{State::Empty};
  std::atomic<Beside> beside{Beside::None};
  std::atomic<bool> on{false};  // the midi task gives it keys and ticks
  uint16_t slot = 0;            // what is there, or was refused (controls.h processorSlot); the loop's
  bool renew = false;           // and it was written anew
  uint16_t next = 0;            // what is built beside it
  bool tight = false;           // no room for that: this one is given up first
  bool waits = false, goes = false;  // another is wanted, once this comes round; and that is near
  std::string name, error;      // why it isn't there: the loader's while Building
  uint32_t buildMs = 0, worstUs = 0, windows = 0;
  uint64_t us = 0;    // the planner's time since the last look
  uint32_t late = 0;  // windows laid after they were due
};
inline Place places[PARTS];
inline TaskHandle_t task = nullptr;

inline bool on(int part) { return places[part].on.load(std::memory_order_acquire); }

namespace detail {
inline int next = 0;  // the part the loader's task builds for, and the piece
inline std::vector<uint8_t> code;

// The pieces a host sent that were there, kept over a crash's restart
struct Kept {
  uint32_t magic;
  uint16_t slot[PARTS];
};
static constexpr uint32_t MAGIC = 0x50524f43;
RTC_NOINIT_ATTR inline Kept kept;

inline void build() {
  Place& at = places[next];
  const uint32_t t0 = millis();
  mc::rt::memory::toPsram(true);
  try {
    if (at.p->begin(code.data(), code.size())) {
      if (heap_caps_get_free_size(MALLOC_CAP_SPIRAM) < loader::SPARE) at.p->end(), at.error = "it needs more memory than there is";
    } else {
      at.error = at.p->error();
    }
  } catch (const std::bad_alloc&) {
    at.error = "it needs more memory than there is";
  }
  mc::rt::memory::toPsram(false);
  at.buildMs = millis() - t0;
  if (!at.error.empty()) mc::logPrintf("processor: %s: %s", at.name.c_str(), at.error.c_str());
  const bool fine = at.error.empty();
  if (fine) at.on.store(true, std::memory_order_release);
  at.state.store(fine ? State::Ready : on(next) ? State::Stopping : State::Empty, std::memory_order_release);
}

// The next piece built while the one there plays on
inline void buildBeside() {
  Place& at = places[next];
  const uint32_t t0 = millis();
  Beside got = Beside::Tight;
  std::string why;
  mc::rt::memory::toPsram(true);
  try {
    if (!at.p->prepare(code.data(), code.size(), why)) got = Beside::Refused;
    else if (heap_caps_get_free_size(MALLOC_CAP_SPIRAM) >= loader::SPARE) got = Beside::Built;
  } catch (const std::bad_alloc&) {
  }
  if (got == Beside::Tight) at.p->discard();
  mc::rt::memory::toPsram(false);
  at.buildMs = millis() - t0;
  if (got == Beside::Refused) at.error = why, mc::logPrintf("processor: %s: %s", at.name.c_str(), why.c_str());
  at.beside.store(got, std::memory_order_release);
}

// The piece another took the place of, given back
inline void clear() { places[next].p->clear(); }

// One piece of work, the most urgent first: a part about to run out of notes, then new keys, then the notes to come
inline bool plan() {
  using mc::cells::live::WINDOW;
  static int turn = 0;
  for (Place& at : places) {
    const State s = at.state.load(std::memory_order_acquire);
    const bool handed = s == State::Ready && at.beside.load(std::memory_order_acquire) == Beside::Handed;
    if (s != State::Ending && s != State::Renewing && !handed) continue;
    const long covers = at.p->covers();
    if (handed) {
      // (what is laid plays until the new one's first notes are there, or up to where that starts)
      if (at.p->ahead() < (covers < 0 ? 2 * WINDOW : covers) && at.p->lay()) return true;
      at.p->adopt();
      at.beside.store(Beside::None, std::memory_order_release);
      return true;
    }
    if (s == State::Renewing && at.p->ahead() < (covers < 0 ? COVER * WINDOW : covers) && at.p->lay()) return true;
    at.p->end();
    at.state.store(s == State::Ending ? State::Empty : State::Waiting, std::memory_order_release);
    return true;
  }
  for (int what = 0; what < 3; ++what)
    for (int k = 0; k < PARTS; ++k) {
      const int part = (turn + k) % PARTS;
      Place& at = places[part];
      if (at.state.load(std::memory_order_acquire) != State::Ready) continue;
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

// ---- the loop's: every part given the piece at the slot `wanted(part)` says (0: none), `find(slot, code)` its name and
// its bytecode; one at a time, once no instrument is being built

// A slot was written anew: taken up again wherever it plays
inline void renew(uint16_t slot) {
  for (Place& at : places) at.renew = at.renew || at.slot == slot || (at.beside.load(std::memory_order_acquire) != Beside::None && at.next == slot);
}

// The slot a part plays while another waits for its turn; else 0
inline uint16_t before(int part) {
  const Place& at = places[part];
  return at.waits || (at.beside.load(std::memory_order_acquire) != Beside::None && at.next != at.slot) ? at.slot : 0;
}

// A part that plays, and wants another piece or its own as it was written anew: built beside it, handed over once it is
// there, another one only as the one there comes round. False: nothing here for it, or no room, the piece given up first.
template <typename Find>
inline bool exchange(int part, uint16_t want, Find&& find) {
  Place& at = places[part];
  const Beside b = at.beside.load(std::memory_order_acquire);
  if (b == Beside::Handed) return true;
  const bool wants = want && (want != at.slot || at.renew);
  const auto drop = [&] {
    if (b == Beside::Built) at.p->discard();
    if (b == Beside::Refused) at.error.clear();
    at.beside.store(Beside::None, std::memory_order_release);
    if (at.waits) at.waits = false, at.p->turnNext(false);
    at.renew = at.next == at.slot;
    detail::kept.slot[part] = at.slot > PROCESSOR_OF ? at.slot : 0;
  };
  if (b != Beside::None && (!wants || want != at.next || (at.renew && want != at.slot))) {
    drop();  // (wanted no more, or written anew while it waited)
    return want != 0;
  }
  if (!wants) return false;
  if (b == Beside::Tight) return at.tight = true, drop(), false;
  if (b == Beside::Refused) {
    at.slot = want, at.beside.store(Beside::None, std::memory_order_release);
    if (at.waits) at.waits = false, at.p->turnNext(false);
    at.state.store(State::Stopping, std::memory_order_release);
    return true;
  }
  if (b == Beside::None) {
    if (at.tight) return false;
    at.name = find(want, detail::code);
    if (detail::code.empty()) return false;
    detail::next = part, at.next = want, at.error.clear();
    detail::kept.slot[part] = want > PROCESSOR_OF ? want : 0;
    if (want == at.slot) at.renew = false;
    if (!loader::lend(detail::buildBeside)) at.renew = at.renew || want == at.slot;  // (the next turn)
    return true;
  }
  if (want != at.slot) {
    if (!at.waits) at.waits = true, at.p->turnNext(true);
    if (!at.p->turnsNow()) return true;
    at.p->turns(true), at.waits = false, at.slot = want;
  }
  at.beside.store(Beside::Handed, std::memory_order_release);
  return true;
}

template <typename Wanted, typename Find>
inline void service(Wanted&& wanted, Find&& find) {
  if (!task || loader::busy()) return;
  for (Place& at : places) {
    if (at.state.load(std::memory_order_acquire) != State::Ready || at.beside.load(std::memory_order_acquire) != Beside::None || !at.p->spent()) continue;
    detail::next = static_cast<int>(&at - places);
    if (loader::lend(detail::clear)) return;
  }
  for (int part = 0; part < PARTS; ++part) {
    Place& at = places[part];
    uint16_t want = wanted(part);
    const State s = at.state.load(std::memory_order_acquire);
    if (s == State::Ready && exchange(part, want, find)) {
      if (loader::busy()) return;
      continue;
    }
    if (want && at.slot && want != at.slot && on(part) && !at.goes) {
      if (!at.waits) at.waits = true, at.p->turnNext(true);
      if (s == State::Ready && at.p->turnsNow()) at.goes = true, at.p->turns(true);
      else want = at.slot;
    } else if (at.waits && !at.goes) {  // (wanted no more, or nothing plays there now)
      at.waits = false, at.p->turnNext(false);
    }
    // (its piece given up for another, and then wanted again after all: built again)
    if (want == at.slot && !at.renew && s != State::Renewing && s != State::Waiting) continue;
    if (!want && (s == State::Empty || s == State::Ready || s == State::Waiting)) {
      at.slot = 0, at.renew = at.waits = at.goes = at.tight = false, at.error.clear();
      at.p->turnNext(false), at.p->turns(false);
      detail::kept.slot[part] = 0;
      if (s != State::Empty) at.state.store(State::Stopping, std::memory_order_release);
      continue;
    }
    if (s == State::Ready) at.state.store(State::Renewing, std::memory_order_release);
    if (s != State::Empty && s != State::Waiting) continue;
    at.name = find(want, detail::code);
    at.slot = want, at.renew = false, at.error.clear();
    if (detail::code.empty()) {
      at.error = "nothing was sent for it";
      if (s == State::Waiting) at.state.store(State::Stopping, std::memory_order_release);
      continue;
    }
    detail::next = part;
    detail::kept.slot[part] = want > PROCESSOR_OF ? want : 0;
    at.state.store(State::Building, std::memory_order_release);
    if (!loader::lend(detail::build)) at.renew = true, at.state.store(s, std::memory_order_release);  // (the next turn)
    else at.waits = at.goes = at.tight = false;
    return;
  }
}

// Of each part, the slot of a sent piece that was there when the device last crashed, or 0. Once, at the start.
inline void blamed(int (&slot)[PARTS]) {
  const bool known = loader::afterCrash() && detail::kept.magic == detail::MAGIC;
  for (int p = 0; p < PARTS; ++p) slot[p] = known ? detail::kept.slot[p] : 0, detail::kept.slot[p] = 0;
  detail::kept.magic = detail::MAGIC;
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
// How a part's processor is handed its keys from now on (controls.h RunBy, Transposes)
inline void follow(int part, uint8_t run, uint8_t transpose) {
  if (on(part)) places[part].p->follow(static_cast<mc::cells::Processor::Run>(run), static_cast<mc::cells::Processor::Transpose>(transpose));
}
// Where a part's pattern is, in ticks since its top; -1 while it stands
inline int32_t place(int part) { return on(part) ? places[part].p->heard() : -1; }
// A key struck on the instrument itself, left to the hand for so many ticks
inline void leave(int part, uint8_t key, double ticks) {
  if (on(part)) places[part].p->leave(key, ticks);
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
    if (!on(part)) continue;
    const detail::Put put{ports[part]};
    if (at.state.load(std::memory_order_acquire) == State::Stopping) {
      at.p->letGo(), at.p->stop(put);
      at.on.store(false, std::memory_order_release);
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
