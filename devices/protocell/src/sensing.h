#pragma once
// The free pins read, on a task of its own on core 0 (below MIDI, above the loop): the only one that touches them while
// it isn't held. Every PERIOD_MS each pin is read by touch, charge time and resistance in one round (lib
// microcell/in/sense_round.h), which its contact joins into one (lib microcell/sig/contact.h) and turns into what it
// plays (pins.h), as messages for the midi task. The contact finds rest, thresholds and ranges by itself; from the base
// learnBase() has measured, all pins untouched, where there is one. A pin set to one way is heard by that alone; learn()
// finds a pin's ranges beforehand. How near a hand is before it touches is listened for far closer than a touch may be
// (lib microcell/sig/approach.h), in the touch count alone, as long as no pin is touched. A round grows by some ms with every pin that is
// touched, as its count does: time is taken from the clock, never from the period.
//
// Should the chip refuse the rounds or one never end, the pins are read by touch alone, as Arduino does it.
#include <Arduino.h>
#include <freertos/FreeRTOS.h>
#include <freertos/queue.h>
#include <freertos/semphr.h>
#include <freertos/task.h>
#include <microcell/control_protocol.h>
#include <microcell/in/sense_pin.h>
#include <microcell/in/sense_round.h>
#include <microcell/rt/console.h>
#include <microcell/sig/approach.h>

#include <atomic>

#include "pins.h"

namespace protocell::sensing {

static constexpr uint32_t PERIOD_MS = 4;
static constexpr uint32_t HANDS_OFF_MS = 700, TOUCH_MS = 10000;  // learning: before it reads the rest; how long it waits for a touch
static constexpr uint32_t KEEP_MS = 60000;  // between two savings of a range that goes on moving
static constexpr uint32_t CHARGES = 100;    // a touch reading's length (runs/2026-12-22-ways.md: a round in 3.8 ms)
static constexpr int WARM_UP = 30;          // rounds thrown away at first: the scan's own filter settles
static constexpr int BASE_READS = 300, BASE_TRIES = 3;  // the base: rounds measured (1.2 s), and how often it is tried where something moves
static constexpr uint32_t BASE_HANDS_OFF_MS = 2000;
static constexpr int REST_READS = 50, READS = 10, TOUCH_BLOCKS = 6;  // learning: rounds at rest, in a block, and blocks once a touch is felt

// What a pin is asked to be, and what it has found (written by the task, but for restore())
struct Pin {
  std::atomic<uint8_t> way{WAY_AUTO}, plays{PLAYS_OFF}, number{0}, drum{1};
  std::atomic<uint8_t> foundWay{0}, touches[mc::sig::WAYS] = {};
  std::atomic<float> full[mc::sig::WAYS] = {}, hit{0};
  std::atomic<bool> falls{false};
  std::atomic<bool> renew{false};        // what was found is to be forgotten
  std::atomic<bool> open{false};         // touched now
  std::atomic<float> rest[mc::sig::WAYS] = {}, noise[mc::sig::WAYS] = {};  // its base, as logarithms
  std::atomic<bool> based{false};
  std::atomic<float> nearTop{0};         // what the pin reads just before a finger lands on it, and by how many touches
  std::atomic<uint8_t> nearTouches{0};
  std::atomic<float> nearFar{0};         // the least that counts as a hand there, and the touches that taught nothing, and why
  std::atomic<uint16_t> nearBeside{0}, nearUnseen{0};
  std::atomic<float> press{0};           // how firm while touched, else how near
  std::atomic<float> reading[mc::sig::WAYS] = {}, amount{0};  // as last read: counts, microseconds, ohms; 0 to 1

  // The way it is set to, or the one that has felt its touches best
  uint8_t wayNow() const { return way == WAY_AUTO ? foundWay.load() : way.load(); }
  uint8_t ways() const { return way == WAY_AUTO ? mc::sig::Contact::ALL : static_cast<uint8_t>(1 << way); }
  mc::sig::Contact::Found found() const {
    mc::sig::Contact::Found f;
    for (int w = 0; w < mc::sig::WAYS; ++w) f.full[w] = full[w], f.touches[w] = touches[w];
    f.hit = hit, f.falls = falls, f.way = static_cast<mc::sig::Way>(wayNow());
    return f;
  }
  mc::sig::Contact::Base base() const {
    mc::sig::Contact::Base b;
    for (int w = 0; w < mc::sig::WAYS; ++w) b.rest[w] = rest[w], b.noise[w] = noise[w];
    b.known = based;
    return b;
  }
  void restAt(const mc::sig::Contact::Base& b) {
    based = false;
    for (int w = 0; w < mc::sig::WAYS; ++w) rest[w] = b.rest[w], noise[w] = b.noise[w];
    based = b.known;
  }
  mc::sig::Approach::Found nears() const { return {nearTop, nearTouches}; }
  void find(const mc::sig::Approach::Found& f) { nearTop = f.top, nearTouches = f.touches; }
  void find(const mc::sig::Contact::Found& f) {
    for (int w = 0; w < mc::sig::WAYS; ++w) full[w] = f.full[w], touches[w] = f.touches[w];
    hit = f.hit, falls = f.falls, foundWay = static_cast<uint8_t>(f.way);
  }
};
inline Pin pins[board::PAD_COUNT];

enum Mode : uint8_t { PLAYING, QUIET, HELD };  // QUIET: read and not played (what reading costs); HELD: left alone, for another task
inline std::atomic<uint8_t> wanted{HELD};
inline std::atomic<bool> held{true};
static constexpr int EVERY = board::PAD_COUNT;
inline std::atomic<int> learning{-1};                // a pin's index, EVERY: the base of all; -1: none
inline std::atomic<bool> learned{false};             // something was found: to be kept
enum Phase : uint8_t { NONE, HANDS_OFF, TOUCH_IT };  // what the LED asks for meanwhile
inline std::atomic<uint8_t> phase{NONE};
inline std::atomic<bool> stop{false};                // the learning is to end
inline std::atomic<uint8_t> outcome{0};              // the last learning's (lib control_protocol.h InputLearning::Result)
inline std::atomic<float> reach{0.8f};               // how far off a hand is felt, 0 (only about to touch) to 1
inline std::atomic<float> clear{0};                  // how clearly it feels a touch, 0 to 1

// What a host has routed the pins to. Edited on the loop, under the lock; read by the pins' task, which passes by while
// the lock is held (a touch waits on the bus meanwhile).
inline mc::route::RouteTable routes(INPUTS, INPUT_COUNT, nullptr, 0);
inline SemaphoreHandle_t routesLock = nullptr;
static constexpr uint8_t ROUTED = 0x40;              // in a message's `port`: a route's, on the channel it names

inline QueueHandle_t out = nullptr;  // MidiMsg, for the midi task: its `port` the pin's place
inline std::atomic<uint32_t> lost{0};
inline TaskHandle_t task = nullptr;

namespace detail {
inline mc::rt::Console* console = nullptr;
inline mc::in::SenseRound round;
inline mc::in::SensePin reader[board::PAD_COUNT];  // touch alone, where the rounds don't work
inline bool alone = false;
inline mc::sig::Contact signal[board::PAD_COUNT];
inline mc::sig::Approach approach[board::PAD_COUNT];
inline uint32_t readAtUs[board::PAD_COUNT] = {};
inline pins::Player player[board::PAD_COUNT];
inline pins::Routed routed(routes);
inline uint8_t used[board::PAD_COUNT];           // the way each was set to when it was begun
inline float keptFull[board::PAD_COUNT] = {};    // its range when it was last asked to be saved
inline uint32_t keptAtMs = 0;

// Pin i's messages
inline auto send(int i) {
  return [i](mc::MidiMsg m) {
    m.port = static_cast<uint8_t>(i);
    // (what ends something is waited for: lost, it would hang)
    if (xQueueSend(out, &m, m.isNoteOn() || m.isNoteOff() || !m.data2 ? pdMS_TO_TICKS(50) : 0) != pdTRUE) ++lost;
  };
}
// Where the routes go: messages, as the pins' own. Of the device's controls a pin may move those that glide.
struct Sink : mc::route::Sink {
  void setControl(uint16_t nrpn, float v) override {
    if (setGliding) setGliding(nrpn, v);
  }
  void stepControl(uint16_t, int) override {}
  void modulate(uint16_t, float) override {}
  void midi(const mc::MidiMsg& m) override { send(ROUTED)(m); }
  void (*setGliding)(uint16_t nrpn, float normalized) = nullptr;
};
inline Sink sink;

inline void letGo() {
  for (int i = 0; i < board::PAD_COUNT; ++i) player[i].letGo(send(i)), pins[i].open = false;
  routed.letGo();
}

// Every pin read once every way, into `pins`
inline void readPins() {
  if (!alone && !round.round()) {
    round.end();
    alone = true;
    for (int i = 0; i < board::PAD_COUNT; ++i) reader[i].begin(board::PADS[i], mc::sig::Way::Touch);
    delay(mc::in::SensePin::SETTLE_MS);
    console->printf("pins: they can't be read all three ways, so touch alone it is until the next start");
  }
  for (int i = 0; i < board::PAD_COUNT; ++i)
    for (int w = 0; w < mc::sig::WAYS; ++w) {
      const mc::sig::Way way = static_cast<mc::sig::Way>(w);
      pins[i].reading[w] = !alone ? round.read(i, way) : way == mc::sig::Way::Touch ? reader[i].read() : way == mc::sig::Way::Charge ? 1.0f : mc::sig::MOST_OHMS;
    }
}
// A pin's rest is measured anew, from what it has found so far
inline void start(int i) {
  if (pins[i].renew.exchange(false)) pins[i].find(mc::sig::Contact::Found{}), pins[i].find(mc::sig::Approach::Found{}), pins[i].restAt({});
  approach[i].begin(pins[i].nears());
  used[i] = pins[i].way;
  // (touch alone counts five times as many charges: no base of the rounds')
  if (alone) signal[i].begin(pins[i].found(), 1 << static_cast<int>(mc::sig::Way::Touch));
  else signal[i].begin(pins[i].found(), pins[i].ways(), pins[i].base());
  readAtUs[i] = micros();
}
inline void startAll() {
  letGo();
  for (int i = 0; i < board::PAD_COUNT; ++i) start(i);
}
// The pins taken, from Arduino or whoever had them
inline void takeAll() {
  letGo();
  if (!alone && !round.begin(board::PADS, board::PAD_COUNT, CHARGES)) round.end();  // (and the first round says so)
  if (alone) {
    for (int i = 0; i < board::PAD_COUNT; ++i) reader[i].begin(board::PADS[i], mc::sig::Way::Touch);
    delay(mc::in::SensePin::SETTLE_MS);
  }
  for (int r = 0; r < WARM_UP; ++r) readPins();
  startAll();
}
// A touch has ended: what it taught the pin, saved at once while it is new and later only as it moves
inline void taught(int i, uint32_t nowMs) {
  const mc::sig::Contact::Found& f = signal[i].found();
  pins[i].find(f), pins[i].find(approach[i].found());
  const bool moved = keptFull[i] <= 0 || std::fabs(std::log(f.range() / keptFull[i])) > 0.25f;
  if (f.times() != 3 && (!moved || nowMs - keptAtMs < KEEP_MS)) return;
  keptFull[i] = f.range(), keptAtMs = nowMs;
  learned = true;
}

inline void readAll(bool play) {
  readPins();
  const uint32_t now = millis();
  int touched = 0;
  for (const mc::sig::Contact& c : signal) touched += c.open();
  for (int i = 0; i < board::PAD_COUNT; ++i) {
    if (pins[i].way != used[i] || pins[i].renew) player[i].letGo(send(i)), routed.letGo(i), start(i);
    float z[mc::sig::WAYS];
    for (int w = 0; w < mc::sig::WAYS; ++w) z[w] = mc::sig::logOf(pins[i].reading[w]);
    const uint32_t us = micros();
    const float dt = static_cast<float>(us - readAtUs[i]) * 1e-6f;
    const bool others = touched > (signal[i].open() ? 1 : 0);
    const uint8_t events = signal[i].update(z, dt);
    const float zone = approach[i].update(z[static_cast<int>(mc::sig::Way::Touch)], signal[i].open(), signal[i].touched(), others, reach, dt);
    const float hand = pins::handBy(signal[i], zone, others, reach);
    readAtUs[i] = us;
    pins[i].nearFar = approach[i].far(), pins[i].nearBeside = approach[i].beside(), pins[i].nearUnseen = approach[i].unseen();
    pins[i].amount = signal[i].amount(), pins[i].press = signal[i].open() ? signal[i].pressure() : hand, pins[i].open = signal[i].open();
    if (events & mc::sig::TOUCH_OFF) taught(i, now);
    if (!play) continue;
    pins::Setup set;
    set.plays = pins[i].plays, set.number = pins[i].number;
    player[i].update(signal[i], hand, events, set, now, send(i));
    routed.update(static_cast<uint8_t>(i), signal[i], events, set);
  }
  if (xSemaphoreTake(routesLock, 0) != pdTRUE) return;
  routed.process(sink, now);
  xSemaphoreGive(routesLock);
}

static constexpr const char* UNITS[mc::sig::WAYS] = {"counts", "us", "ohms"};

// Where every pin rests and how much it wanders there, nothing touched: kept as the base each start begins from
inline void learnBase() {
  using namespace mc::sig;
  stop = false, clear = 0, outcome = mc::InputLearning::NONE;
  const auto cancelled = [] { return stop || wanted.load() == HELD; };
  static Contact::Base b[board::PAD_COUNT];
  static float last[board::PAD_COUNT][WAYS];
  letGo();
  phase = HANDS_OFF;
  console->printf("learn: hands off every pin and what is wired to them");
  int moved = -1;
  for (int t = 0; t < BASE_TRIES && !cancelled(); ++t) {
    delay(t ? HANDS_OFF_MS : BASE_HANDS_OFF_MS);
    moved = -1;
    for (int r = -WARM_UP; r < BASE_READS && !cancelled() && moved < 0; ++r, delay(1)) {
      readPins();
      clear = std::max(0.0f, static_cast<float>(r) / BASE_READS);
      for (int i = 0; i < board::PAD_COUNT; ++i) {
        if (r <= 0) b[i] = {};
        for (int w = 0; w < WAYS; ++w) {
          const float z = logOf(pins[i].reading[w]);
          if (r > 0) b[i].noise[w] += (std::fabs(z - last[i][w]) - b[i].noise[w]) / static_cast<float>(r);
          if (r >= 0) b[i].rest[w] += r ? (z - b[i].rest[w]) / static_cast<float>(r + 1) : z;
          // (by the count alone: an open pin's resistance is what hums on it)
          if (w == static_cast<int>(Way::Touch) && r > 20 && std::fabs(z - b[i].rest[w]) > 0.03f) moved = i;
          last[i][w] = z;
        }
      }
    }
    if (moved < 0) break;
  }
  phase = NONE;
  if (cancelled()) return outcome = mc::InputLearning::STOPPED, console->printf("learn: stopped, the pins stay as they were");
  if (moved >= 0) return outcome = mc::InputLearning::DISTURBED, console->printf("learn: pin %u moved meanwhile, the pins stay as they were", board::PADS[moved]);
  for (int i = 0; i < board::PAD_COUNT; ++i) {
    b[i].known = true, pins[i].restAt(b[i]);
    console->printf("  pin %-2u rests at %.0f counts (wandering %.2f %%), %.3f us, %.4g ohms", board::PADS[i], static_cast<double>(std::exp(b[i].rest[0])),
                    static_cast<double>(100 * b[i].noise[0]), static_cast<double>(std::exp(b[i].rest[1])), static_cast<double>(std::exp(b[i].rest[2])));
  }
  learned = true, outcome = mc::InputLearning::FOUND;
  console->printf("learn: that is where they rest from now on");
}

inline void learn(int i) {
  using namespace mc::sig;
  static Learner l;
  l.begin();
  stop = false, clear = 0, outcome = mc::InputLearning::NONE;
  const auto cancelled = [] { return stop || wanted.load() == HELD; };
  const auto of = [i](int w) { return logOf(pins[i].reading[w]); };
  // The mean of READS rounds, way by way
  const auto block = [&](float (&mean)[WAYS]) {
    for (float& m : mean) m = 0;
    for (int k = 0; k < READS; ++k, delay(1)) {
      readPins();
      for (int w = 0; w < WAYS; ++w) mean[w] += of(w) / READS;
    }
  };
  float mean[WAYS];
  letGo();
  phase = HANDS_OFF;
  console->printf("learn: hands off pin %u and what is wired to it", board::PADS[i]);
  delay(HANDS_OFF_MS);
  for (int r = 0; r < WARM_UP + REST_READS && !cancelled(); ++r, delay(1)) {  // (the scan stood still meanwhile)
    readPins();
    for (int w = 0; w < WAYS && r >= WARM_UP; ++w) l.rest(static_cast<Way>(w), of(w));
  }
  phase = TOUCH_IT;
  console->printf("learn: now touch it, as firmly as you will play it, and hold");
  int blocks = 0;  // since a touch was first felt
  for (const uint32_t t0 = millis(); blocks < TOUCH_BLOCKS && (blocks || millis() - t0 < TOUCH_MS) && !cancelled();) {
    block(mean);
    for (int w = 0; w < WAYS; ++w) l.touched(static_cast<Way>(w), mean[w]);
    for (int w = 0; w < WAYS; ++w) clear = std::max(clear.load(), l.score(static_cast<Way>(w)) / Learner::PLAIN);
    Sensing any;
    if (blocks || l.result(&any)) ++blocks;
  }
  phase = NONE;
  if (cancelled()) return outcome = mc::InputLearning::STOPPED, console->printf("learn: stopped, pin %u stays as it was", board::PADS[i]);
  Contact::Found f;
  for (int w = 0; w < WAYS; ++w) {
    const Way way = static_cast<Way>(w);
    console->printf("  %-10s at rest %.4g %s, touched %.4g; clear %.0f of %.0f", PIN_WAYS[w], static_cast<double>(std::exp(l.restOf(way))), UNITS[w],
                    static_cast<double>(std::exp(l.restOf(way) + l.shift(way))), static_cast<double>(l.score(way)), static_cast<double>(Learner::PLAIN));
    // (only a resistance falls, and the counter's end is no range)
    const bool falls = l.shift(way) < 0, ended = way == Way::Touch && l.restOf(way) + l.shift(way) >= std::log(Contact::FULL_COUNT);
    if (l.score(way) > 0 && !ended && (!falls || way == Way::Resistance)) f.full[w] = std::fabs(l.shift(way)), f.touches[w] = 1;
    if (way == Way::Resistance) f.falls = falls;
  }
  Sensing s;
  if (!l.result(&s)) return outcome = mc::InputLearning::NOTHING_FELT, console->printf("learn: no touch felt, pin %u stays as it was", board::PADS[i]);
  f.way = s.way;
  pins[i].find(f);
  if (pins[i].based) {  // (its place in the base is where it rested just now)
    Contact::Base b = pins[i].base();
    for (int w = 0; w < WAYS; ++w) b.rest[w] = l.restOf(static_cast<Way>(w));
    pins[i].restAt(b);
  }
  pins[i].way = WAY_AUTO;
  learned = true, outcome = mc::InputLearning::FOUND;
  console->printf("learn: pin %u feels that most by %s; let go of it", board::PADS[i], PIN_WAYS[static_cast<int>(s.way)]);
  // (its rest is measured anew next: not with the finger still there)
  const float half = l.restOf(s.way) + l.shift(s.way) / 2;
  for (const uint32_t t0 = millis(); millis() - t0 < 5000 && !cancelled();) {
    block(mean);
    if ((mean[static_cast<int>(s.way)] > half) == s.falls) break;
  }
}

inline void run(void*) {
  TickType_t at = xTaskGetTickCount();
  // (a round past its time is followed after a tick, which the loop below gets, and nothing is caught up with)
  const auto next = [&at] {
    if (xTaskDelayUntil(&at, pdMS_TO_TICKS(PERIOD_MS)) == pdFALSE) vTaskDelay(1), at = xTaskGetTickCount();
  };
  for (;; next()) {
    if (wanted == HELD) {
      if (!held) letGo(), round.end(), held = true;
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
      if (i == EVERY) learnBase();
      else learn(i);
      learning = -1;
      startAll();
      at = xTaskGetTickCount();
    }
    readAll(wanted == PLAYING);
    if (wanted != PLAYING) letGo();
  }
}
}  // namespace detail

inline bool begin(mc::rt::Console& console) {
  detail::console = &console;
  out = xQueueCreate(32, sizeof(mc::MidiMsg));
  routesLock = xSemaphoreCreateMutex();
  return out && routesLock && xTaskCreatePinnedToCore(detail::run, "pins", 6144, nullptr, 5, &task, 0) == pdPASS;
}

// The pins let go for another task to read; false where that took longer than a learning's step should
inline bool hold() {
  wanted = HELD;
  for (const uint32_t t0 = millis(); millis() - t0 < 2000; delay(2))
    if (held) return true;
  return false;
}

// How the pins stand, for a host's page (SysEx 36)
class Inputs : public mc::InputSource {
public:
  uint8_t count() const override { return board::PAD_COUNT; }
  mc::InputNow now(uint8_t i) const override {
    const Pin& p = pins[i];
    const mc::sig::Contact::Found f = p.found();
    mc::InputNow n;
    n.value = static_cast<uint8_t>(mc::sig::clamp01(p.press) * 127 + 0.5f);
    n.flags = static_cast<uint8_t>((p.open ? mc::InputNow::GATE : 0) | (f.times() ? mc::InputNow::KNOWN : 0) | (f.falls && f.way == mc::sig::Way::Resistance ? mc::InputNow::FALLS : 0));
    n.way = p.wayNow();
    n.range = pins::percentOf(f);
    return n;
  }
  mc::InputLearning learning() const override {
    mc::InputLearning l;
    const int i = sensing::learning;
    if (i >= 0) l.input = i == EVERY ? mc::InputLearning::EVERY : static_cast<uint8_t>(i);
    l.phase = phase, l.result = outcome, l.clear = static_cast<uint8_t>(mc::sig::clamp01(clear) * 127 + 0.5f);
    return l;
  }
};
inline Inputs inputs;

// What the pins have found, as it is kept (NVS "contact"), beside the controls; and their base (NVS "base")
struct Kept {
  float full[mc::sig::WAYS], hit;
  uint8_t touches[mc::sig::WAYS], way, falls, none[3];
};
inline void keep(Kept (&k)[board::PAD_COUNT]) {
  for (int i = 0; i < board::PAD_COUNT; ++i) {
    k[i] = {};
    for (int w = 0; w < mc::sig::WAYS; ++w) k[i].full[w] = pins[i].full[w], k[i].touches[w] = pins[i].touches[w];
    k[i].hit = pins[i].hit, k[i].way = pins[i].foundWay, k[i].falls = pins[i].falls;
  }
}
inline void restore(const Kept (&k)[board::PAD_COUNT]) {
  for (int i = 0; i < board::PAD_COUNT; ++i) {
    if (k[i].way >= mc::sig::WAYS) continue;
    mc::sig::Contact::Found f;
    for (int w = 0; w < mc::sig::WAYS; ++w) f.full[w] = k[i].full[w], f.touches[w] = k[i].touches[w];
    f.hit = k[i].hit, f.way = static_cast<mc::sig::Way>(k[i].way), f.falls = k[i].falls != 0;
    pins[i].find(f);
  }
}

// Where each pin's near zone ends (NVS "near")
struct KeptNear {
  float top;
  uint32_t touches;
};
inline void keep(KeptNear (&k)[board::PAD_COUNT]) {
  for (int i = 0; i < board::PAD_COUNT; ++i) k[i] = {pins[i].nearTop, pins[i].nearTouches};
}
inline void restore(const KeptNear (&k)[board::PAD_COUNT]) {
  for (int i = 0; i < board::PAD_COUNT; ++i)
    if (std::isfinite(k[i].top) && k[i].touches <= mc::sig::Approach::KNOWN) pins[i].find(mc::sig::Approach::Found{k[i].top, static_cast<uint8_t>(k[i].touches)});
}

struct KeptBase {
  float rest[mc::sig::WAYS], noise[mc::sig::WAYS];
  uint32_t known;
};
inline void keep(KeptBase (&k)[board::PAD_COUNT]) {
  for (int i = 0; i < board::PAD_COUNT; ++i) {
    const mc::sig::Contact::Base b = pins[i].base();
    k[i] = {};
    for (int w = 0; w < mc::sig::WAYS; ++w) k[i].rest[w] = b.rest[w], k[i].noise[w] = b.noise[w];
    k[i].known = b.known;
  }
}
inline void restore(const KeptBase (&k)[board::PAD_COUNT]) {
  for (int i = 0; i < board::PAD_COUNT; ++i) {
    mc::sig::Contact::Base b;
    b.known = k[i].known == 1;
    for (int w = 0; w < mc::sig::WAYS; ++w) b.rest[w] = k[i].rest[w], b.noise[w] = k[i].noise[w], b.known = b.known && std::isfinite(b.rest[w]) && std::isfinite(b.noise[w]);
    if (b.known) pins[i].restAt(b);
  }
}

}  // namespace protocell::sensing
