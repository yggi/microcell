#pragma once
// fifth's cells instruments heard: a part each (parts.h), mc::cells::Engine in the engine stage's slots on core 1
// (audio.h), joined in one group that shares the keys at once (KEYS) and the time for them. Their instruments are built on
// core 0 by a task of their own, one at a time, while the others play on: the part asked for a program fades what it
// plays, is silent while the next is built, and plays it once it is there.
// Where their memory goes: everything to PSRAM. On the Tab5 a note costs the same there as in internal RAM (the bench,
// 2026-12-31), and internal RAM is the face's and the USB's.
// When a block takes longer than LATE of its time, the group plays a key fewer, the oldest let go, until a second of
// blocks in time gives it back (mc::cells::Engine::shed): a note lost, never a gap.
// Lifted from devices/protocell/src/loader.h @ f291246 (the task, an instrument retired, built and offered) and
// devices/protocell/src/audio.h @ f291246 (the parts in a group, the shedding); without its slots, crash memory and warm
// tables, which fifth's next steps bring as they need them.
// Plan: https://claude.ai/artifact/MqCz6FCcKjcT17EAww9Ztj, step 2.
#include <Arduino.h>
#include <esp_heap_caps.h>
#include <esp_timer.h>
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>
#include <microcell/cells/engine.h>
#include <microcell/cells/loudness.h>
#include <microcell/log.h>
#include <microcell/rt/place.h>

#include <atomic>
#include <memory>
#include <new>
#include <string>
#include <vector>

#include "../audio.h"
#include "instruments.h"
#include "parts.h"

namespace fifth::cells {

static_assert(PARTS <= mc::cells::EngineGroup::MOST, "every part in the group");
static_assert(KNOBS == mc::cells::Instrument::KNOBS, "a part's knobs, its instrument's");
static constexpr float LATE = 0.85f;               // of a block's time: past it, a key fewer
static constexpr uint32_t CALM_BLOCKS = 375;        // a second of blocks in time gives one back
static constexpr size_t SPARE = 2 * 1024 * 1024;    // PSRAM left for the notes an instrument plays and the rest of fifth

inline mc::cells::Engine engines[PARTS];
inline float trims[PARTS] = {};                                   // each part's instrument's gain, as last heard
inline float faders[PARTS] = {};                                  // each part's fader, as heard (its volume squared)
inline void level(int p) { audio::stage.setLevel(static_cast<size_t>(p), trims[p] * faders[p]); }
inline mc::cells::EngineGroup together;

// What part `p` plays, for the screen: written by the loader while it builds that part, read after
struct Loaded {
  int program = NONE;
  std::string name;
  std::string error;  // why it can't be played
  uint32_t buildMs = 0;
  float trim = 1;  // the gain that set it at the others' level
  std::vector<std::string> knobs;  // its knobs' names, in order
  uint32_t built = 0;              // counts its builds, so the brain sees one finished
};
inline Loaded loaded[PARTS];
inline std::atomic<int> building{NONE};  // the part being exchanged
inline bool busy() { return building.load(std::memory_order_acquire) != NONE; }

namespace detail {
inline TaskHandle_t task = nullptr;
inline int next = NONE;
inline std::vector<uint8_t> code;  // its bytecode, read on the loop (service()), built on the task
inline std::string name;
inline int stale = NONE;  // a program whose slot was written anew
inline uint32_t calm = 0;
inline const Router* router = nullptr;

inline uint64_t nowUs() { return static_cast<uint64_t>(esp_timer_get_time()); }

inline void load() {
  const int part = building.load(std::memory_order_acquire);
  Loaded& l = loaded[part];
  mc::cells::Engine& engine = engines[part];
  mc::cells::Instrument* old = nullptr;
  engine.retire();
  while (!engine.take(&old)) vTaskDelay(1);
  delete old;
  const uint32_t t0 = millis();
  const uint32_t builds = l.built;
  l = Loaded{};
  l.built = builds + 1;
  l.program = next, l.name = name;
  if (next >= 0 && code.empty()) {
    l.error = "no instrument at this program";
  } else if (next >= 0) {
    try {
      mc::rt::place::keep = SIZE_MAX;  // (all of it to PSRAM)
      auto in = std::make_unique<mc::cells::Instrument>();
      if (!in->begin(code.data(), code.size(), audio::RATE)) l.error = in->why();
      else if (heap_caps_get_free_size(MALLOC_CAP_SPIRAM) < SPARE) l.error = "it needs more memory than there is";
      else {
        for (int k = 0; k < in->knobs(); ++k) l.knobs.emplace_back(in->knobName(k));
        const float heard = mc::cells::Loudness::of(code.data(), code.size(), audio::RATE) * mc::cells::Engine::LEVEL;
        trims[part] = mc::cells::Loudness::trim(heard, TARGET), level(part);
        l.trim = trims[part];
        engine.offer(in.release());
        // (the knobs turned since its program was asked, over what it writes)
        for (int k = 0; k < KNOBS && router; ++k)
          if (const int v = router->knobAsked(part, k); v != NONE) engine.turn(k, static_cast<float>(v) / 127.0f);
      }
    } catch (const std::bad_alloc&) {
      l.error = "it needs more memory than there is";
    }
  }
  if (next >= 0 && !l.error.empty()) mc::logPrintf("cells: part %d, program %d %s: %s", part + 1, next, l.name.c_str(), l.error.c_str());
  l.buildMs = millis() - t0;
}

inline void (*job)() = nullptr;  // a job of someone else's, lent the task (lend())
inline void run(void*) {
  for (;;) {
    ulTaskNotifyTake(pdTRUE, portMAX_DELAY);
    if (job) job(), job = nullptr;
    else load();
    building.store(NONE, std::memory_order_release);
  }
}

// The audio task's, after each block: a key fewer while blocks run late, given back once they are in time
inline void onBlock(uint32_t us) {
  static constexpr uint32_t BLOCK_US = audio::BLOCK * 1000000ULL / audio::RATE;
  if (us > static_cast<uint32_t>(LATE * BLOCK_US)) {
    calm = 0;
    mc::cells::Engine::shed(together);
  } else if (together.sheds && ++calm >= CALM_BLOCKS) {
    calm = 0;
    mc::cells::Engine::giveBack(together);
  }
}
}  // namespace detail

// Once, before audio::start(): the parts on the stage in slots 0 to PARTS - 1, the port the Cells route sends on,
// and the loader's task on core 0. Null where the task couldn't be made.
inline Router* begin() {
  static mc::engine::Events* queues[PARTS];
  for (int p = 0; p < PARTS; ++p) {
    queues[p] = &audio::stage.events(static_cast<size_t>(p));
    audio::stage.add(static_cast<size_t>(p), engines[p], audio::RATE);
    trims[p] = 1, faders[p] = (100.0f / 127) * (100.0f / 127), level(p);  // (GM's volume before a CC 7)
    engines[p].clock = detail::nowUs;
    engines[p].most = KEYS;
    engines[p].join(together);
  }
  audio::stage.clock().lead = audio::BLOCK;
  audio::onBlock = detail::onBlock;
  Mix mix;
  mix.level = [](void*, int p, float v) { faders[p] = v * v, level(p); };  // (as a fader is heard)
  mix.pan = [](void*, int p, float v) { audio::stage.setPan(static_cast<size_t>(p), v); };
  mix.knob = [](void*, int p, int k, float v) { engines[p].turn(k, v); };
  static Router router(queues, audio::stage.clock(), mix);
  detail::router = &router;
  if (xTaskCreatePinnedToCore(detail::run, "cells", 16 * 1024, nullptr, 1, &detail::task, 0) != pdPASS) return nullptr;
  return &router;
}

// The task and its stack lent to a job of someone else's (a chain's processor, chains.h), no instrument built meanwhile;
// false while one is
inline bool lend(void (*work)()) {
  int idle = NONE;
  if (!detail::task || !building.compare_exchange_strong(idle, PARTS)) return false;
  detail::job = work;
  xTaskNotifyGive(detail::task);
  return true;
}

// A program's slot was written anew: built again wherever it plays. From the loop, as service() is.
inline void renew(int program) { detail::stale = program; }

// Each turn of the loop: a part whose program isn't the one it plays gets it, one part at a time, `find(n, code, name)`
// giving program n's bytecode (false: there is none)
template <typename Find>
inline void service(const Router& router, Find&& find) {
  if (!detail::task || busy()) return;
  for (Loaded& l : loaded)
    if (detail::stale != NONE && l.program == detail::stale) l.program = NONE - 1;  // (built again)
  detail::stale = NONE;
  for (int p = 0; p < PARTS; ++p) {
    const int want = router.wanted(p);
    if (want == loaded[p].program) continue;
    detail::next = want;
    detail::code.clear(), detail::name.clear();
    if (want >= 0 && !find(want, detail::code, detail::name)) detail::code.clear();
    building.store(p, std::memory_order_release);
    xTaskNotifyGive(detail::task);
    return;
  }
}

// Over all the parts: keys held and notes sounding
inline int held() {
  int n = 0;
  for (const auto& e : engines) n += e.held();
  return n;
}
inline int sounding() {
  int n = 0;
  for (const auto& e : engines) n += e.sounding();
  return n;
}

}  // namespace fifth::cells
