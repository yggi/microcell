#pragma once
// fifth's engines heard: mc::engine's stage on an audio task on core 1, its blocks streamed to the
// ES8388 through M5Unified's speaker (which brings up the codec and the amplifier, and writes the I2S
// from its own task). Three buffers in turn: M5's speaker holds two queued on our channel, and the
// third is rendered while they play. A gap is a block that found both played out.
// Plan: https://claude.ai/artifact/D5VUxiGTG6FwKNf6GAPoGX, step 2 (approved 2026-12-20).
#include <Arduino.h>
#include <M5Unified.h>
#include <esp_timer.h>
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>

#include <microcell/engine/stage.h>

#include "board_tab5.h"
#include "jack.h"

namespace fifth {
namespace audio {

static constexpr uint32_t RATE = 48000;
static constexpr size_t BLOCK = 128;  // 2.7 ms
static constexpr uint8_t CHANNEL = 0;  // M5's speaker channel the stage plays on
static constexpr uint8_t CORE = 1;     // beside the face, above it
static constexpr UBaseType_t PRIORITY = 5;

static constexpr size_t SLOTS = 9;  // the cells parts' (cells/sound.h) and the chip last (chip_sound.h), or the hardware test's engine in the first

inline mc::engine::Stage<SLOTS, BLOCK> stage;
// Told each block's render time on the audio task, where an engine sheds load (cells/sound.h); null: nobody
inline void (*onBlock)(uint32_t us) = nullptr;

struct Load {
  uint32_t gaps = 0;
  uint32_t blocks = 0;
  uint32_t meanPermille = 0;  // of a block's 2.7 ms spent rendering it
  uint32_t worstPermille = 0;
};

namespace detail {
inline int16_t buffers[3][2 * BLOCK];
inline TaskHandle_t task = nullptr;
inline volatile bool running = false;
inline volatile uint32_t gaps = 0, worstUs = 0;
inline volatile uint64_t totalUs = 0;
inline volatile uint32_t timed = 0;
inline JackSwitch jack;

// One look at the jack; a read that fails leaves the sound where it is.
inline void readJack() {
  auto& io = M5.getIOExpander(0);
  bool plugged = false;
  if (!io.getInputLevel(board::IOE1_HP_DETECT, &plugged)) return;
  jack.read(plugged, [&io](bool on) { return io.digitalWrite(board::IOE1_SPK_EN, on); });
}

inline void run(void*) {
  uint8_t i = 0;
  bool first = true;
  while (running) {
    const int64_t t0 = esp_timer_get_time();
    stage.render(buffers[i], BLOCK);
    const uint32_t us = static_cast<uint32_t>(esp_timer_get_time() - t0);
    totalUs = totalUs + us;
    timed = timed + 1;
    if (us > worstUs) worstUs = us;
    if (onBlock) onBlock(us);
    if (!first && M5.Speaker.isPlaying(CHANNEL) == 0) gaps = gaps + 1;
    first = false;
    // waits for a free slot on the channel: what paces this task
    M5.Speaker.playRaw(buffers[i], 2 * BLOCK, RATE, true, 1, CHANNEL);
    i = (i + 1) % 3;
  }
  task = nullptr;
  vTaskDelete(nullptr);
}
}  // namespace detail

inline bool isRunning() { return detail::running; }

// The speaker up at the stage's rate and the task started; the engines are added before.
inline bool start() {
  if (detail::running) return true;
  auto cfg = M5.Speaker.config();
  cfg.sample_rate = RATE;
  cfg.stereo = true;
  cfg.task_pinned_core = CORE;
  cfg.task_priority = PRIORITY + 1;
  cfg.dma_buf_len = BLOCK;
  cfg.dma_buf_count = 4;
  M5.Speaker.config(cfg);
  if (!M5.Speaker.begin()) return false;
  detail::jack.speakerBegan();
  for (uint8_t k = 0; k < JackSwitch::STEADY; ++k) detail::readJack();  // before the first sound
  stage.setSoft(true);  // (its parts mixed at the chip's level, a kit's hits above it: cells/sound.h's TARGET)
  M5.Speaker.setVolume(160);
  M5.Speaker.setChannelVolume(CHANNEL, 255);
  detail::running = true;
  xTaskCreatePinnedToCore(detail::run, "audio", 4096, nullptr, PRIORITY, &detail::task, CORE);
  return true;
}

// The sound goes to the headphones alone while they are plugged in, else to the speaker. From loop(), whose
// M5.update() uses the same I2C bus.
inline void followJack() {
  static constexpr uint32_t EVERY_MS = 50;
  static uint32_t readMs = 0;
  if (!detail::running || millis() - readMs < EVERY_MS) return;
  readMs = millis();
  detail::readJack();
}

inline void stop() {
  if (!detail::running) return;
  detail::running = false;
  for (int k = 0; k < 50 && detail::task; ++k) delay(2);
  M5.Speaker.stop();
  M5.Speaker.end();
}

inline void resetLoad() {
  detail::gaps = 0;
  detail::worstUs = 0;
  detail::totalUs = 0;
  detail::timed = 0;
  stage.resetStats();
}

inline Load load() {
  static constexpr uint32_t BLOCK_US = BLOCK * 1000000ULL / RATE;
  Load l;
  l.gaps = detail::gaps;
  l.blocks = detail::timed;
  l.meanPermille = l.blocks ? static_cast<uint32_t>(detail::totalUs / l.blocks * 1000 / BLOCK_US) : 0;
  l.worstPermille = detail::worstUs * 1000 / BLOCK_US;
  return l;
}

}  // namespace audio
}  // namespace fifth
