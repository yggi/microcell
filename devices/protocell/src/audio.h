#pragma once
// protocell's sound: the engine stage, the output stage and the I2S on one task, alone on core 1. Blocks of 64 frames
// at 48 kHz (1.3 ms), four of them queued in DMA (5.3 ms), each timed by the realtime meter.
#include <Arduino.h>
#include <esp_timer.h>
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>
#include <microcell/cells/engine.h>
#include <microcell/engine/sine.h>
#include <microcell/engine/stage.h>
#include <microcell/out/audio_i2s.h>
#include <microcell/rt/arena.h>
#include <microcell/rt/governor.h>
#include <microcell/rt/memory.h>
#include <microcell/rt/meter.h>

#include "board.h"
#include "controls.h"
#include "output.h"

namespace protocell::audio {

static constexpr uint32_t RATE = 48000;
static constexpr size_t BLOCK = 64;
static constexpr uint8_t BUFFERS = 4;
static constexpr uint32_t BLOCK_US = BLOCK * 1000000ULL / RATE;
static constexpr UBaseType_t PRIORITY = 20;

inline uint64_t nowUs() { return static_cast<uint64_t>(esp_timer_get_time()); }

inline constexpr size_t STAGE_OWN = PARTS;  // the sine's place, after the parts'
inline mc::engine::Stage<PARTS + 1, BLOCK> stage;
inline mc::cells::Engine parts[PARTS];  // their instruments come from the loader (loader.h), which channel plays which from channels.h
inline mc::cells::EngineGroup together;  // the keys at once and the time for them, shared
inline mc::engine::Sine sine;
inline Output output;
inline mc::out::AudioI2s i2s;
inline mc::rt::Meter<4> sound{"sound", BLOCK_US, nowUs};
inline mc::rt::Governor health;  // its health is the LED's colour; what it sheds is keys, the oldest first
inline TaskHandle_t task = nullptr;

// What the audio task allocates (a cells key's note, 45 to 60 pieces of it) comes from here, not from the heap core 0
// may hold: internal RAM of its own (rt/arena.h). What it can't hold goes to the heap (`mem` counts it).
inline constexpr size_t ARENA_BYTES = 20 * 1024;
alignas(8) inline uint8_t arenaBytes[ARENA_BYTES];
inline mc::rt::Arena arena;

namespace detail {
enum class State : uint8_t { Starting, Running, Failed };
inline std::atomic<State> state{State::Starting};
inline int engines = -1, out = -1;

// (the I2S is begun here, so its interrupt is core 1's too)
inline void run(void*) {
  arena.begin(arenaBytes, ARENA_BYTES);
  mc::rt::memory::install(arena, xTaskGetCurrentTaskHandle());
  for (size_t p = 0; p < PARTS; ++p) stage.add(p, parts[p], RATE);
  stage.add(STAGE_OWN, sine, RATE);
  output.begin(RATE);
  if (!i2s.begin(RATE, board::I2S_BIT_CLOCK, board::I2S_WORD_CLOCK, board::I2S_DATA, BLOCK, BUFFERS)) {
    state = State::Failed;
    vTaskDelete(nullptr);
    return;
  }
  state = State::Running;
  static int16_t buffer[2 * BLOCK];
  for (;;) {
    sound.blockStart();
    {
      decltype(sound)::Scope t(sound, engines);
      stage.mix(BLOCK);
    }
    {
      decltype(sound)::Scope t(sound, out);
      output.run(stage.left(), stage.right(), buffer, BLOCK);
    }
    if (sound.blockEnd(i2s.underruns())) health.window(sound.window());
    i2s.write(buffer, BLOCK);  // waits for a free buffer: what paces this task
  }
}
}  // namespace detail

// Starts the task and waits for the I2S; false when it wouldn't (i2s.error() says why).
inline bool start() {
  detail::engines = sound.add("engines");
  detail::out = sound.add("output");
  sound.setStall(BLOCK_US);
  sound.setCounter("allocations", mc::rt::memory::core1Events);
  sound.setWindow(64);  // 85 ms: how soon it sheds
  health.add("a key", [](bool shed) {
    if (!shed) return mc::cells::Engine::giveBack(together);
    return health.load() > 0.6f && mc::cells::Engine::shed(together);  // (late for another reason, a flash write say: no key's fault)
  });
  stage.clock().lead = BLOCK;
  for (mc::cells::Engine& e : parts) e.clock = nowUs, e.join(together);
  if (xTaskCreatePinnedToCore(detail::run, "audio", 12 * 1024, nullptr, PRIORITY, &task, 1) != pdPASS) return false;
  while (detail::state == detail::State::Starting) delay(1);
  if (detail::state == detail::State::Running) return true;
  task = nullptr;
  return false;
}

// The amplifier's gain, by GPIO 1: high about 3 dB (3.3 V on a 5 V supply is at the edge of that band), open 9, low 12.
// The output's ceiling follows it, the lower of the two in force while it changes.
inline void setGain(Gain g) {
  const float next = ceilingFor(g);
  output.setCeiling(next < output.ceiling() ? next : output.ceiling());
  if (g == GAIN_9DB) {
    pinMode(board::AMP_GAIN, INPUT);
  } else {
    pinMode(board::AMP_GAIN, OUTPUT);
    digitalWrite(board::AMP_GAIN, g == GAIN_3DB ? HIGH : LOW);
  }
  delay(5);
  output.setCeiling(next);
}

// Over all the parts: keys held, notes sounding, voices rendered, and what they did since the last look
inline int held() {
  int n = 0;
  for (const mc::cells::Engine& e : parts) n += e.held();
  return n;
}
inline int sounding() {
  int n = 0;
  for (const mc::cells::Engine& e : parts) n += e.sounding();
  return n;
}
inline int awake() {
  int n = 0;
  for (const mc::cells::Engine& e : parts) n += e.awake();
  return n;
}
inline mc::cells::Engine::Stats takeStats() {
  mc::cells::Engine::Stats all;
  const auto raise = [](uint32_t& a, uint32_t v) { a = v > a ? v : a; };
  uint32_t us = 0;
  for (mc::cells::Engine& e : parts) {
    const mc::cells::Engine::Stats s = e.takeStats();
    all.presses += s.presses, us += s.presses * s.pressMeanUs, all.stolen += s.stolen, all.lost += s.lost;
    raise(all.pressWorstUs, s.pressWorstUs), raise(all.releaseWorstUs, s.releaseWorstUs), raise(all.waitedMs, s.waitedMs);
  }
  all.pressMeanUs = all.presses ? us / all.presses : 0;
  return all;
}

inline bool take(mc::rt::Report& r) {
  return sound.take(r, [] { vTaskDelay(1); });
}

}  // namespace protocell::audio
