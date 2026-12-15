#pragma once
#include <cstddef>
#include <cstdint>
#ifdef ARDUINO
  #include <Arduino.h>
  #include <esp_timer.h>
  #include <freertos/FreeRTOS.h>
  #include <freertos/semphr.h>
  #include "log.h"
#endif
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
#ifdef ARDUINO
    if (!clockMutex) clockMutex = xSemaphoreCreateRecursiveMutex();
    if (!clockTimer) {
      esp_timer_create_args_t args = {};
      args.callback = &MasterClock::onTimerStatic;
      args.arg = this;
      args.dispatch_method = ESP_TIMER_TASK;
      args.name = "mc_clk_24ppqn";
      esp_timer_create(&args, &clockTimer);
    }
#endif
  }

  bool addListener(ClockListener* l) {
    if (!l || listenerCount >= MAX_LISTENERS) return false;
    listeners[listenerCount++] = l;
    return true;
  }

  uint16_t bpm() const { return curBpm; }
  bool isPlaying() const { return playing; }
  uint32_t tickCount() const { return totalTicks; }

  uint64_t usPerTick() const {
    return 60000000ULL / (static_cast<uint64_t>(curBpm) * 24ULL);
  }

  void setBpm(uint16_t newBpm) {
    if (newBpm < 40) newBpm = 40;
    if (newBpm > 240) newBpm = 240;
    if (newBpm == curBpm) return;
    curBpm = newBpm;
#ifdef ARDUINO
    // The new period starts at the next tick, not now: restarting the timer here would push that tick
    // a whole period away, and a tempo swept by hand (a knob, one change every few ms) would stall
    // the clock (fifth, 2026-12-15).
    if (playing && clockTimer) periodChanged = true;
#endif
  }

  void togglePlay() {
    if (playing) stop();
    else start();
  }

  void start() {
#ifdef ARDUINO
    Lock lk(clockMutex);
#endif
    if (playing) return;
    totalTicks = 0;
    playing = true;
    for (size_t i = 0; i < listenerCount; ++i) {
      listeners[i]->onClockStart();
    }
#ifdef ARDUINO
    if (clockTimer) {
      periodChanged = false;
      esp_timer_start_periodic(clockTimer, usPerTick());
    }
    logPrintf("Clock START (%u BPM)", curBpm);
#endif
  }

  void stop() {
#ifdef ARDUINO
    Lock lk(clockMutex);
#endif
    if (!playing) return;
#ifdef ARDUINO
    if (clockTimer) {
      esp_timer_stop(clockTimer);
    }
#endif
    playing = false;
    for (size_t i = 0; i < listenerCount; ++i) {
      listeners[i]->onClockStop();
    }
#ifdef ARDUINO
    logPrintf("Clock STOP");
#endif
  }

  // Deterministic manual tick trigger (used by hardware timer callback and native host tests).
  void dispatchTick() { handleTick(); }

private:
#ifdef ARDUINO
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
  volatile bool periodChanged = false;
#endif
  ClockListener* listeners[MAX_LISTENERS] = {};
  size_t listenerCount = 0;

  uint16_t curBpm = 120;
  volatile bool playing = false;
  volatile uint32_t totalTicks = 0;

#ifdef ARDUINO
  static void onTimerStatic(void* arg) {
    auto* c = static_cast<MasterClock*>(arg);
    if (c->periodChanged) {
      // from this tick on, the new tempo's period
      c->periodChanged = false;
      esp_timer_restart(c->clockTimer, c->usPerTick());
    }
    c->handleTick();
  }
#endif

  void handleTick() {
    if (!playing) return;
#ifdef ARDUINO
    Lock lk(clockMutex);
    if (!playing) return;
#endif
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
