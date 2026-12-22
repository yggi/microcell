#pragma once
// The free pins read, on a task of its own on core 0 (below MIDI, above the loop): the only one that touches them while
// it isn't held. Every PERIOD_MS each pin's reading goes through its touch signal to what it plays (pins.h), as messages
// for the midi task. The signal finds its rest, its threshold and its range by itself (lib microcell/sig/self_touch.h).
//
// A pin left to find its own way (Auto) is read by touch, but where something on it conducts: at the start, a thing to
// GND that conducts at rest; later, a touch that drives the count to its end. Then its resistance is read, once no pin
// is touched: a way changed stops the touch scan of them all. learn() compares the three ways, for what neither shows.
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
static constexpr uint32_t KEEP_MS = 60000;  // between two savings of a range that goes on moving
static constexpr float CONDUCTS = 0.8f * mc::sig::MOST_OHMS;
static constexpr int REST_ROUNDS = 2, TOUCH_ROUNDS = 3, READS = 10;  // rounds of the three ways, and a way's readings in one

// What a pin is asked to be, and what it has found (written by the task, but for restore())
struct Pin {
  std::atomic<uint8_t> way{WAY_AUTO}, plays{PLAYS_OFF}, number{0}, drum{1};
  std::atomic<uint8_t> foundWay{0}, touches{0};
  std::atomic<float> full{0}, hit{0};
  std::atomic<bool> falls{false};
  std::atomic<bool> look{true}, renew{false};  // whether it conducts at rest is to be looked at; what was found forgotten first
  std::atomic<float> reading{0}, amount{0};  // as last read: counts, microseconds or ohms; 0 to 1

  uint8_t wayNow() const { return way == WAY_AUTO ? foundWay.load() : way.load(); }
  // (what was found for another way says nothing about this one)
  mc::sig::SelfTouch::Found found() const {
    const mc::sig::Way w = static_cast<mc::sig::Way>(wayNow());
    if (foundWay != wayNow()) return {w, false, 0, 0, 0};
    return {w, falls, full, hit, touches};
  }
  void find(const mc::sig::SelfTouch::Found& f) { full = f.full, hit = f.hit, falls = f.falls, touches = f.touches, foundWay = static_cast<uint8_t>(f.way); }
};
inline Pin pins[board::PAD_COUNT];

enum Mode : uint8_t { PLAYING, QUIET, HELD };  // QUIET: read and not played (what reading costs); HELD: left alone, for another task
inline std::atomic<uint8_t> wanted{HELD};
inline std::atomic<bool> held{true};
inline std::atomic<int> learning{-1};                // a pin's index; -1: none
inline std::atomic<bool> learned{false};             // something was found: to be kept
enum Phase : uint8_t { NONE, HANDS_OFF, TOUCH_IT };  // what the LED asks for meanwhile
inline std::atomic<uint8_t> phase{NONE};

inline QueueHandle_t out = nullptr;  // MidiMsg, for the midi task: its `port` the pin's place
inline std::atomic<uint32_t> lost{0};
inline TaskHandle_t task = nullptr;

namespace detail {
inline mc::rt::Console* console = nullptr;
inline mc::in::SensePin reader[board::PAD_COUNT];
inline mc::sig::SelfTouch signal[board::PAD_COUNT];
inline pins::Player player[board::PAD_COUNT];
inline uint8_t used[board::PAD_COUNT];           // the way each is read now
inline float keptFull[board::PAD_COUNT] = {};    // its range when it was last asked to be saved
inline uint32_t keptAtMs = 0;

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

// Of the pins left to themselves, at the start and once forgotten, those with something on them that conducts at rest
inline void lookForWhatConducts() {
  bool look[board::PAD_COUNT] = {}, any = false;
  for (int i = 0; i < board::PAD_COUNT; ++i)
    if (const bool anew = pins[i].renew.exchange(false); pins[i].look.exchange(false) || anew) {
      if (anew) pins[i].find({});
      if (pins[i].way == WAY_AUTO && pins[i].wayNow() != static_cast<uint8_t>(mc::sig::Way::Resistance)) look[i] = any = true;
    }
  if (!any) return;
  for (int i = 0; i < board::PAD_COUNT; ++i)
    if (look[i]) reader[i].begin(board::PADS[i], mc::sig::Way::Resistance);
  delay(mc::in::SensePin::SETTLE_MS);
  for (int i = 0; i < board::PAD_COUNT; ++i) {
    float sum = 0;
    for (int k = 0; k < READS && look[i]; ++k) sum += reader[i].read();
    if (look[i] && sum / READS < CONDUCTS) pins[i].find({mc::sig::Way::Resistance, false, 0, 0, 0});
  }
}
// Every pin read the way it is set to or has found, its rest measured anew: one changed way stops the touch scan for
// them all
inline void takeAll() {
  letGo();
  lookForWhatConducts();
  for (int i = 0; i < board::PAD_COUNT; ++i) {
    used[i] = pins[i].wayNow();
    reader[i].begin(board::PADS[i], static_cast<mc::sig::Way>(used[i]));
    signal[i].begin(pins[i].found());
  }
  delay(mc::in::SensePin::SETTLE_MS);
}
// A pin's way was set, or it has found that it wants another. The second waits for every pin to be let go.
inline bool changed() {
  bool open = false;
  int conducts = -1;
  for (int i = 0; i < board::PAD_COUNT; ++i) {
    if (pins[i].wayNow() != used[i] || pins[i].renew) return true;
    open = open || signal[i].open();
    if (signal[i].conducts() && pins[i].way == WAY_AUTO) conducts = i;
  }
  if (open || conducts < 0) return false;
  pins[conducts].find({mc::sig::Way::Resistance, false, 0, 0, 0});
  learned = true;
  console->printf("pin %u: what is wired to it conducts, so its resistance is read from now on", board::PADS[conducts]);
  return true;
}
// A touch has ended: what it taught the pin, saved at once while it is new and later only as it moves
inline void taught(int i, uint32_t nowMs) {
  const mc::sig::SelfTouch::Found& f = signal[i].found();
  pins[i].find(f);
  const bool moved = keptFull[i] <= 0 || std::fabs(std::log(f.full / keptFull[i])) > 0.25f;
  if (f.touches != 3 && (!moved || nowMs - keptAtMs < KEEP_MS)) return;
  keptFull[i] = f.full, keptAtMs = nowMs;
  learned = true;
}

inline void readAll(bool play) {
  const uint32_t now = millis();
  for (int i = 0; i < board::PAD_COUNT; ++i) {
    const float v = reader[i].read();
    pins[i].reading = v;
    const uint8_t events = signal[i].update(mc::sig::logOf(v), now);
    pins[i].amount = signal[i].amount();
    if (events & mc::sig::TOUCH_OFF) taught(i, now);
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
  pins[i].find({s.way, s.falls, s.full, 0, 1});
  pins[i].way = WAY_AUTO;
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

// What the pins have found, as it is kept (NVS "found"), beside the controls
struct Kept {
  uint8_t way, falls, touches, none;
  float full, hit;
};
inline void keep(Kept (&k)[board::PAD_COUNT]) {
  for (int i = 0; i < board::PAD_COUNT; ++i) k[i] = {pins[i].foundWay, pins[i].falls, pins[i].touches, 0, pins[i].full, pins[i].hit};
}
inline void restore(const Kept (&k)[board::PAD_COUNT]) {
  for (int i = 0; i < board::PAD_COUNT; ++i)
    if (k[i].way < mc::sig::WAYS) pins[i].find({static_cast<mc::sig::Way>(k[i].way), k[i].falls != 0, k[i].full, k[i].hit, k[i].touches});
}

}  // namespace protocell::sensing
