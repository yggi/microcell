#pragma once
// A declared device's sound (run.h): one cells engine, the output stage before its amplifier and the I2S on one task,
// alone on core 1. Blocks of 64 frames at 48 kHz (1.3 ms), four of them queued in DMA (5.3 ms), each timed by the
// realtime meter; a key let go where they come late.
// Lifted from devices/protocell/src/audio.h @ b158c77, for one part; what is said there of why holds here.
#ifdef ESP_PLATFORM
#include <Arduino.h>
#include <esp_timer.h>
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>

#include <atomic>

#include "../cells/engine.h"
#include "../engine/port.h"
#include "../engine/stage.h"
#include "../out/audio_i2s.h"
#include "../out/max98357.h"
#include "../rt/arena.h"
#include "../rt/governor.h"
#include "../rt/memory.h"
#include "../rt/meter.h"
#include "spec.h"

namespace mc::device::sound {

static constexpr uint32_t RATE = 48000;
static constexpr size_t BLOCK = 64;
static constexpr uint8_t BUFFERS = 4;
static constexpr uint32_t BLOCK_US = BLOCK * 1000000ULL / RATE;
static constexpr int KEYS = 8;  // held at once; past it the oldest is let go

inline uint64_t nowUs() { return static_cast<uint64_t>(esp_timer_get_time()); }

inline engine::Stage<1, BLOCK> stage;
inline cells::Engine voice;  // its instrument comes from the loader (pieces.h)
inline cells::EngineGroup group;
inline engine::Port port{stage.events(0), stage.clock()};  // the midi task's
inline out::max98357::Output output;
inline out::AudioI2s i2s;
inline rt::Meter<4> meter{"sound", BLOCK_US, nowUs};
inline rt::Governor health;
inline TaskHandle_t task = nullptr;

namespace detail {
inline constexpr size_t ARENA_BYTES = 20 * 1024;  // what the audio task allocates, kept from core 0's heap (rt/arena.h)
alignas(8) inline uint8_t arenaBytes[ARENA_BYTES];
inline rt::Arena arena;
inline const Spec* spec = nullptr;
enum class State : uint8_t { Starting, Running, Failed };
inline std::atomic<State> state{State::Starting};
inline int engines = -1, out = -1;

inline void run(void*) {
  arena.begin(arenaBytes, ARENA_BYTES);
  rt::memory::install(arena, xTaskGetCurrentTaskHandle());
  stage.add(0, voice, RATE);
  output.begin(RATE);
  if (!i2s.begin(RATE, spec->i2sBitClock, spec->i2sWordClock, spec->i2sData, BLOCK, BUFFERS)) {
    state = State::Failed;
    vTaskDelete(nullptr);
    return;
  }
  state = State::Running;
  static int16_t buffer[2 * BLOCK];
  for (;;) {
    meter.blockStart();
    {
      decltype(meter)::Scope t(meter, engines);
      stage.mix(BLOCK);
    }
    {
      decltype(meter)::Scope t(meter, out);
      output.run(stage.left(), stage.right(), buffer, BLOCK);
    }
    if (meter.blockEnd(i2s.underruns())) health.window(meter.window());
    i2s.write(buffer, BLOCK);  // waits for a free buffer: what paces this task
  }
}
}  // namespace detail

// Starts the task and waits for the I2S; false when it wouldn't (i2s.error() says why).
inline bool start(const Spec& s) {
  using namespace out::max98357;
  detail::spec = &s;
  if (s.ampGain >= 0) pinMode(s.ampGain, INPUT);  // (left open: 9 dB)
  output.setCeiling(ceilingFor(GAIN_9DB));
  detail::engines = meter.add("engines");
  detail::out = meter.add("output");
  meter.setStall(BLOCK_US);
  meter.setCounter("allocations", rt::memory::core1Events);
  meter.setWindow(64);
  health.add("a key", [](bool shed) {
    if (!shed) return cells::Engine::giveBack(group);
    return health.load() > 0.6f && cells::Engine::shed(group);
  });
  stage.clock().lead = BLOCK;
  voice.clock = nowUs, voice.most = KEYS, voice.join(group);
  if (xTaskCreatePinnedToCore(detail::run, "audio", 12 * 1024, nullptr, 20, &task, 1) != pdPASS) return false;
  while (detail::state == detail::State::Starting) delay(1);
  if (detail::state == detail::State::Running) return true;
  task = nullptr;
  return false;
}

}  // namespace mc::device::sound
#endif  // ESP_PLATFORM
