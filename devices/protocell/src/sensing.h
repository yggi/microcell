#pragma once
// The free pins read, on a task of its own on core 0 (below MIDI, above the loop): the only one that touches them while
// it isn't held. Every PERIOD_MS each pin's reading goes through its touch signal to what it plays (pins.h), as messages
// for the midi task. learn() finds the way a pin is best read: at rest, then touched, each of the three ways in turns.
#include <Arduino.h>
#include <freertos/FreeRTOS.h>
#include <freertos/queue.h>
#include <freertos/task.h>
#include <microcell/in/sense_pin.h>
#include <microcell/rt/console.h>

#include <atomic>

#include "pins.h"

namespace protocell::sensing {

static constexpr uint32_t PERIOD_MS = 4;
static constexpr uint32_t HANDS_OFF_MS = 700, TOUCH_MS = 10000;  // learning: before it reads the rest; how long it waits for a touch
static constexpr int REST_ROUNDS = 2, TOUCH_ROUNDS = 3, READS = 10;  // rounds of the three ways, and a way's readings in one

// What a pin is asked to be. `way`, `full` and `falls` are the learned, or the way's own to start from.
struct Pin {
  std::atomic<uint8_t> way{0}, plays{PLAYS_OFF}, number{0}, drum{1};
  std::atomic<float> full{0};
  std::atomic<bool> falls{false};
  std::atomic<float> reading{0}, amount{0};  // as last read: counts, microseconds or ohms; 0 to 1

  mc::sig::Sensing sensing() const { return {static_cast<mc::sig::Way>(way.load()), falls, full}; }
  void set(const mc::sig::Sensing& s) { full = s.full, falls = s.falls, way = static_cast<uint8_t>(s.way); }
  // A way chosen by hand: what was learned for another says nothing about it
  void setWay(uint8_t w) {
    if (w != way) set(mc::sig::sensingOf(static_cast<mc::sig::Way>(w)));
  }
};
inline Pin pins[board::PAD_COUNT];

enum Mode : uint8_t { PLAYING, QUIET, HELD };  // QUIET: read and not played (what reading costs); HELD: left alone, for another task
inline std::atomic<uint8_t> wanted{HELD};
inline std::atomic<bool> held{true};
inline std::atomic<int> learning{-1};                // a pin's index; -1: none
inline std::atomic<bool> learned{false};             // something was: to be kept
enum Phase : uint8_t { NONE, HANDS_OFF, TOUCH_IT };  // what the LED asks for meanwhile
inline std::atomic<uint8_t> phase{NONE};

inline QueueHandle_t out = nullptr;  // MidiMsg, for the midi task: its `port` the pin's place
inline std::atomic<uint32_t> lost{0};
inline TaskHandle_t task = nullptr;

namespace detail {
inline mc::rt::Console* console = nullptr;
inline mc::in::SensePin reader[board::PAD_COUNT];
inline mc::sig::TouchSignal signal[board::PAD_COUNT];
inline pins::Player player[board::PAD_COUNT];
inline mc::sig::Sensing used[board::PAD_COUNT];

// Pin i's messages
inline auto send(int i) {
  return [i](mc::MidiMsg m) {
    m.port = static_cast<uint8_t>(i);
    if (xQueueSend(out, &m, 0) != pdTRUE) ++lost;
  };
}
inline void letGo() {
  for (int i = 0; i < board::PAD_COUNT; ++i) player[i].letGo(send(i));
}

// Pin i read the way it is set to, its rest measured anew
inline void take(int i) {
  used[i] = pins[i].sensing();
  reader[i].begin(board::PADS[i], used[i].way);
  signal[i].cfg = mc::sig::sense(used[i]);
  signal[i].recalibrate();
}
// Every pin: one changed way stops the touch scan for them all
inline void takeAll() {
  letGo();
  for (int i = 0; i < board::PAD_COUNT; ++i) take(i);
  delay(mc::in::SensePin::SETTLE_MS);
}
inline bool changed() {
  for (int i = 0; i < board::PAD_COUNT; ++i) {
    const mc::sig::Sensing s = pins[i].sensing();
    if (s.way != used[i].way || s.falls != used[i].falls || s.full != used[i].full) return true;
  }
  return false;
}

inline void readAll(bool play) {
  const uint32_t now = millis();
  for (int i = 0; i < board::PAD_COUNT; ++i) {
    const float v = reader[i].read();
    pins[i].reading = v;
    const uint8_t events = signal[i].update(mc::sig::logOf(v), now);
    pins[i].amount = signal[i].amount();
    if (!play) continue;
    pins::Setup set;
    set.plays = pins[i].plays, set.number = pins[i].number;
    player[i].update(signal[i], events, set, now, send(i));
  }
}

static constexpr const char* UNITS[mc::sig::WAYS] = {"counts", "us", "ohms"};

inline void learn(int i) {
  using namespace mc::sig;
  mc::in::SensePin& pin = reader[i];
  static Learner l;
  l.begin();
  const auto cancelled = [] { return wanted.load() == HELD; };
  // One way's readings in a row: each to `each`, their mean back
  const auto some = [&](Way w, auto&& each) {
    pin.use(w);
    delay(mc::in::SensePin::SETTLE_MS);
    float sum = 0;
    for (int k = 0; k < READS; ++k, delay(2)) {
      const float v = logOf(pin.read());
      each(v), sum += v;
    }
    return sum / READS;
  };
  letGo();
  phase = HANDS_OFF;
  console->printf("learn: hands off pin %u and what is wired to it", board::PADS[i]);
  delay(HANDS_OFF_MS);
  for (int r = 0; r < REST_ROUNDS && !cancelled(); ++r)
    for (int w = 0; w < WAYS; ++w) some(static_cast<Way>(w), [&](float v) { l.rest(static_cast<Way>(w), v); });
  phase = TOUCH_IT;
  console->printf("learn: now touch it, as firmly as you will play it, and hold");
  int rounds = 0;  // since a touch was first felt
  for (const uint32_t t0 = millis(); rounds < TOUCH_ROUNDS && (rounds || millis() - t0 < TOUCH_MS) && !cancelled();) {
    for (int w = 0; w < WAYS; ++w) l.touched(static_cast<Way>(w), some(static_cast<Way>(w), [](float) {}));
    Sensing any;
    if (rounds || l.result(&any)) ++rounds;
  }
  phase = NONE;
  if (cancelled()) return console->printf("learn: stopped, pin %u stays as it was", board::PADS[i]);
  for (int w = 0; w < WAYS; ++w) {
    const Way way = static_cast<Way>(w);
    console->printf("  %-10s at rest %.4g %s, touched %.4g; clear %.0f of %.0f", PIN_WAYS[w], static_cast<double>(std::exp(l.restOf(way))), UNITS[w],
                    static_cast<double>(std::exp(l.restOf(way) + l.shift(way))), static_cast<double>(l.score(way)), static_cast<double>(Learner::PLAIN));
  }
  Sensing s;
  if (!l.result(&s)) return console->printf("learn: no touch felt, pin %u stays as it was", board::PADS[i]);
  pins[i].set(s);
  learned = true;
  console->printf("learn: pin %u is read by %s; let go of it", board::PADS[i], PIN_WAYS[static_cast<int>(s.way)]);
  // (its rest is measured anew next: not with the finger still there)
  const float half = l.restOf(s.way) + l.shift(s.way) / 2;
  for (const uint32_t t0 = millis(); millis() - t0 < 5000 && !cancelled();)
    if ((some(s.way, [](float) {}) > half) == s.falls) break;
}

inline void run(void*) {
  TickType_t at = xTaskGetTickCount();
  for (;; xTaskDelayUntil(&at, pdMS_TO_TICKS(PERIOD_MS))) {
    if (wanted == HELD) {
      if (!held) letGo(), held = true;
      learning = -1;
      at = xTaskGetTickCount();
      continue;
    }
    if (held) {
      held = false;
      takeAll();
      at = xTaskGetTickCount();
    }
    if (const int i = learning; i >= 0) {
      learn(i);
      learning = -1;
      takeAll();
      at = xTaskGetTickCount();
    }
    if (changed()) takeAll(), at = xTaskGetTickCount();
    readAll(wanted == PLAYING);
    if (wanted != PLAYING) letGo();
  }
}
}  // namespace detail

inline bool begin(mc::rt::Console& console) {
  detail::console = &console;
  out = xQueueCreate(32, sizeof(mc::MidiMsg));
  return out && xTaskCreatePinnedToCore(detail::run, "pins", 6144, nullptr, 5, &task, 0) == pdPASS;
}

// The pins let go for another task to read; false where that took longer than a learning's step should
inline bool hold() {
  wanted = HELD;
  for (const uint32_t t0 = millis(); millis() - t0 < 2000; delay(2))
    if (held) return true;
  return false;
}

// What was learned, as it is kept (NVS "pins"): beside the controls, which hold each pin's way
struct Kept {
  uint8_t way, falls;
  float full;
};
inline void keep(Kept (&k)[board::PAD_COUNT]) {
  for (int i = 0; i < board::PAD_COUNT; ++i) k[i] = {pins[i].way, pins[i].falls, pins[i].full};
}
inline void restore(const Kept (&k)[board::PAD_COUNT]) {
  for (int i = 0; i < board::PAD_COUNT; ++i)
    if (k[i].way == pins[i].way && k[i].full > 0) pins[i].falls = k[i].falls, pins[i].full = k[i].full;
}

}  // namespace protocell::sensing
