#pragma once
// protocell's sound: the engine stage, the output stage and the I2S on one task, alone on core 1. Blocks of 64 frames
// at 48 kHz (1.3 ms), four of them queued in DMA (5.3 ms), each timed by the realtime meter.
#include <Arduino.h>
#include <esp_timer.h>
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>
#include <microcell/engine/sine.h>
#include <microcell/engine/stage.h>
#include <microcell/out/audio_i2s.h>
#include <microcell/rt/governor.h>
#include <microcell/rt/memory.h>
#include <microcell/rt/meter.h>

#include "board.h"
#include "output.h"

namespace protocell::audio {

static constexpr uint32_t RATE = 48000;
static constexpr size_t BLOCK = 64;
static constexpr uint8_t BUFFERS = 4;
static constexpr uint32_t BLOCK_US = BLOCK * 1000000ULL / RATE;
static constexpr UBaseType_t PRIORITY = 20;

// The two engine slots of the plan. The cells instruments take the first (step 2); the sine sits in the second until
// an engine of one's own replaces it.
enum Slot : uint8_t { SLOT_CELLS = 0, SLOT_OWN = 1, SLOTS = 2 };

inline uint64_t nowUs() { return static_cast<uint64_t>(esp_timer_get_time()); }

inline mc::engine::Stage<SLOTS, BLOCK> stage;
inline mc::engine::Sine sine;
inline Output output;
inline mc::out::AudioI2s i2s;
inline mc::rt::Meter<4> sound{"sound", BLOCK_US, nowUs};
inline mc::rt::Governor health;  // no steps to shed yet: its health is the LED's colour
inline TaskHandle_t task = nullptr;

namespace detail {
enum class State : uint8_t { Starting, Running, Failed };
inline std::atomic<State> state{State::Starting};
inline int engines = -1, out = -1;

// (the I2S is begun here, so its interrupt is core 1's too)
inline void run(void*) {
  stage.add(SLOT_OWN, sine, RATE);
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
  stage.clock().lead = BLOCK;
  if (xTaskCreatePinnedToCore(detail::run, "audio", 6144, nullptr, PRIORITY, &task, 1) != pdPASS) return false;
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

inline bool take(mc::rt::Report& r) {
  return sound.take(r, [] { vTaskDelay(1); });
}

}  // namespace protocell::audio
