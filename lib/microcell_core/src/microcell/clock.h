#pragma once
#include <Arduino.h>
#include <cstdint>
#include <esp_timer.h>
#include <freertos/FreeRTOS.h>
#include <freertos/semphr.h>
#include "log.h"
#include "midi.h"

namespace mc {

// Subscriber interface for the 24 PPQN MasterClock bus.
class ClockListener {
public:
  virtual ~ClockListener() = default;
  virtual void onClockStart() {}
  virtual void onClockTick(uint32_t tick) = 0;
  virtual void onClockStop() {}
};

// Reusable 24 PPQN hardware-timed master clock with static listener fan-out (zero heap).
class MasterClock {
public:
  static constexpr size_t MAX_LISTENERS = 8;

  void begin() {
    if (!clockMutex) clockMutex = xSemaphoreCreateRecursiveMutex();
    if (!clockTimer) {
      esp_timer_create_args_t args = {};
      args.callback = &MasterClock::onTimerStatic;
      args.arg = this;
      args.dispatch_method = ESP_TIMER_TASK;
      args.name = "mc_clk_24ppqn";
      esp_timer_create(&args, &clockTimer);
    }
  }

  bool addListener(ClockListener* l) {
    if (!l || listenerCount >= MAX_LISTENERS) return false;
    listeners[listenerCount++] = l;
    return true;
  }

  uint16_t bpm() const { return curBpm; }
  bool isPlaying() const { return playing; }
  uint32_t tickCount() const { return totalTicks; }

  void setBpm(uint16_t newBpm) {
    newBpm = static_cast<uint16_t>(constrain(static_cast<int>(newBpm), 40, 240));
    curBpm = newBpm;
    if (playing && clockTimer) {
      esp_timer_restart(clockTimer, usPerTick());
    }
  }

  void togglePlay() {
    if (playing) stop();
    else start();
  }

  void start() {
    Lock lk(clockMutex);
    if (playing) return;
    totalTicks = 0;
    playing = true;
    for (size_t i = 0; i < listenerCount; ++i) {
      listeners[i]->onClockStart();
    }
    if (clockTimer) {
      esp_timer_start_periodic(clockTimer, usPerTick());
    }
    logPrintf("Clock START (%u BPM)", curBpm);
  }

  void stop() {
    Lock lk(clockMutex);
    if (!playing) return;
    if (clockTimer) {
      esp_timer_stop(clockTimer);
    }
    playing = false;
    for (size_t i = 0; i < listenerCount; ++i) {
      listeners[i]->onClockStop();
    }
    logPrintf("Clock STOP");
  }

private:
  struct Lock {
    SemaphoreHandle_t m;
    explicit Lock(SemaphoreHandle_t mtx) : m(mtx) {
      if (m) xSemaphoreTakeRecursive(m, portMAX_DELAY);
    }
    ~Lock() {
      if (m) xSemaphoreGiveRecursive(m);
    }
  };

  SemaphoreHandle_t clockMutex = nullptr;
  esp_timer_handle_t clockTimer = nullptr;
  ClockListener* listeners[MAX_LISTENERS] = {};
  size_t listenerCount = 0;

  uint16_t curBpm = 120;
  volatile bool playing = false;
  volatile uint32_t totalTicks = 0;

  uint64_t usPerTick() const {
    return 60000000ULL / (static_cast<uint64_t>(curBpm) * 24ULL);
  }

  static void onTimerStatic(void* arg) {
    static_cast<MasterClock*>(arg)->handleTick();
  }

  void handleTick() {
    if (!playing) return;
    Lock lk(clockMutex);
    if (!playing) return;
    uint32_t tick = totalTicks;
    for (size_t i = 0; i < listenerCount; ++i) {
      listeners[i]->onClockTick(tick);
    }
    totalTicks = tick + 1;
  }
};

// Reusable ClockListener that broadcasts MIDI Realtime Clock (0xF8/0xFA/0xFC) to configured MidiOut ports.
class MidiClockOut : public ClockListener {
public:
  static constexpr size_t MAX_OUTS = 4;

  bool addOutput(MidiOut& out) {
    if (outCount >= MAX_OUTS) return false;
    outs[outCount++] = &out;
    return true;
  }

  void onClockStart() override {
    for (size_t i = 0; i < outCount; ++i) outs[i]->realtime(0xFA, true);
  }

  void onClockTick(uint32_t) override {
    for (size_t i = 0; i < outCount; ++i) outs[i]->realtime(0xF8, false);
  }

  void onClockStop() override {
    for (size_t i = 0; i < outCount; ++i) outs[i]->realtime(0xFC, true);
  }

private:
  MidiOut* outs[MAX_OUTS] = {};
  size_t outCount = 0;
};

} // namespace mc
