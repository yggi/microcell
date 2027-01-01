#pragma once
// What a track's notes pass before its route's gear, whatever that is (the SAM2695, the L6max, external gear, fifth's
// own engines): a chain of up to three cells processors, each one's notes the next one's keys (lib cells/places.h). The
// track's controls t<n>.p1 to p3 choose each as the slot of a piece a host sent (cells/slots.h, 0: none); a track whose
// chain is empty sends as it did. The brain's voices hand a chain its track's notes (Voices::before), the sequencer's as
// the keys'; what the chain plays is timed onto a queue per track and sent past the chain at its time.
//
// Tasks: the voices are played on the brain's task and in esp_timer's (the clock's), so a lock keeps the chains' midi
// side to one at a time; the brain's task plays them every millisecond (service()), the planner lays their notes ahead on
// a task of its own on core 0, and the cells loader's task builds them (sound.h lend()).
// Plan: https://claude.ai/artifact/MqCz6FCcKjcT17EAww9Ztj, step 5.
#include <Arduino.h>
#include <esp_heap_caps.h>
#include <esp_timer.h>
#include <freertos/FreeRTOS.h>
#include <freertos/semphr.h>
#include <freertos/task.h>
#include <microcell/brain/brain.h>
#include <microcell/brain/track_cells.h>
#include <microcell/cells/places.h>
#include <microcell/engine/port.h>
#include <microcell/log.h>
#include <microcell/rt/memory.h>

#include <cstdarg>
#include <new>

#include "instruments.h"
#include "slots.h"
#include "sound.h"

namespace fifth::cells::chains {

static constexpr int TRACKS = mc::brain::Sequencer::NUM_TRACKS, LINKS = mc::brain::TRACK_CHAIN;
static constexpr size_t SPARE = 256 * 1024;  // PSRAM left past a built one, for the instruments and the notes
static constexpr double RATE = 48000;        // the frames a chain's notes are timed in, from the device's microseconds
static constexpr double AHEAD = 256;         // frames played ahead of now (the queue sends each at its own)
// A link that plays the track's own steps and Euclidean lanes in cells' Lanes (lib brain/track_cells.h) instead of a
// slot's piece: by the clock, over no key, so fifth's sequencer's notes for the track are its keys and sound no more
static constexpr uint16_t STEPS = mc::brain::TRACK_CHAIN_STEPS;
static constexpr uint32_t STEPS_EVERY_MS = 50;  // how often a track's steps are looked at for a change

namespace detail {
struct Host {
  static uint64_t nowUs() { return static_cast<uint64_t>(esp_timer_get_time()); }
  static uint32_t millis() { return ::millis(); }
  static void log(const char* fmt, ...) {
    char b[160];
    va_list a;
    va_start(a, fmt);
    vsnprintf(b, sizeof b, fmt, a);
    va_end(a);
    mc::logPrintf("%s", b);
  }
  static void toPsram(bool on) { mc::rt::memory::toPsram(on); }
  static bool roomLeft() { return heap_caps_get_free_size(MALLOC_CAP_SPIRAM) >= SPARE; }
  static bool lend(void (*work)()) { return cells::lend(work); }
  static bool busy() { return cells::busy(); }
  static void keep(int, uint16_t) {}  // (no crash is blamed on a processor yet: one that crashes it plays again)
};
}  // namespace detail

using Run = mc::cells::places::Places<TRACKS, detail::Host, LINKS>;

namespace detail {
inline mc::brain::Brain* brain = nullptr;
inline SemaphoreHandle_t lock = nullptr;
inline TaskHandle_t planner = nullptr;
inline mc::engine::Events queues[TRACKS];
inline mc::engine::FrameClock clock;
inline mc::engine::Port* ports = nullptr;
inline std::atomic<bool> running{false};
inline uint32_t stepsHash[TRACKS] = {}, stepsAt = 0;
inline bool byClock[TRACKS * LINKS] = {};  // a link told to play by the clock over no key (its own steps)
// What a track's chain plays sent past it: its notes transposed as the sequencer's are (the note an off lets go the
// one its on struck), none struck while the track is muted
inline uint8_t struck[TRACKS][128] = {};

struct Held {
  Held() { xSemaphoreTake(lock, portMAX_DELAY); }
  ~Held() { xSemaphoreGive(lock); }
};
inline double now() { return static_cast<double>(esp_timer_get_time()) * RATE / 1e6; }

// The track a route and channel's notes are, where its chain plays: the first such
inline int trackOf(uint8_t route, uint8_t channel) {
  for (int t = 0; t < TRACKS; ++t) {
    const auto& tr = brain->sequencer.track(static_cast<uint8_t>(t));
    if (tr.bus == route && tr.midiCh == channel && Run::first(t) >= 0) return t;
  }
  return -1;
}
inline bool before(void*, uint8_t route, const mc::MidiMsg& m) {
  if (!lock) return false;
  Held h;
  const int t = trackOf(route, m.channel());
  return t >= 0 && Run::note(t, m);
}

// The clock's ticks, as it ticks (in esp_timer's task): told at the frame they are at
struct Ticks : mc::ClockListener {
  void onClockStart() override { running = true; }
  void onClockTick(uint32_t tick) override {
    if (!lock || !running) return;
    Held h;
    Run::tick(tick, now(), static_cast<double>(brain->masterClock.usPerTick()) * RATE / 1e6);
  }
  void onClockStop() override { running = false; }
};
inline Ticks ticks;

inline void plan(void*) {
  mc::rt::memory::toPsram(true);
  for (;;) {
    if (Run::step()) continue;
    vTaskDelay(1);
  }
}
}  // namespace detail

// Once, after the brain is wired and before it starts: the processors in PSRAM, the planner's task, the hook into the
// voices and the clock's ticks. False where there is no memory or no task: every track then sends as it is.
inline bool begin(mc::brain::Brain& b) {
  detail::brain = &b;
  for (mc::cells::places::Place& at : Run::places) {
    void* m = heap_caps_aligned_alloc(alignof(mc::cells::Processor), sizeof(mc::cells::Processor), MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (!m) return false;
    at.p = new (m) mc::cells::Processor();
  }
  static void* room = heap_caps_malloc(sizeof(mc::engine::Port) * TRACKS, MALLOC_CAP_8BIT);
  if (!room) return false;
  detail::ports = static_cast<mc::engine::Port*>(room);
  for (int t = 0; t < TRACKS; ++t) new (&detail::ports[t]) mc::engine::Port(detail::queues[t], detail::clock);
  detail::lock = xSemaphoreCreateMutex();
  if (!detail::lock) return false;
  if (xTaskCreatePinnedToCore(detail::plan, "planner", 10 * 1024, nullptr, 2, &detail::planner, 0) != pdPASS) return false;
  Run::running = true;
  b.voices.before(detail::before, nullptr);
  b.masterClock.addListener(&detail::ticks);
  return true;
}

// A link's piece: the track's own steps and Euclidean lanes written into cells' Lanes, or a slot's from the card
inline std::string find(int link, uint16_t slot, std::vector<uint8_t>& code) {
  code.clear();
  if (slot == STEPS) {
    // (its steps the first lane, its Euclidean lanes the ones after: what doesn't fit is said, the rest played)
    std::vector<mc::cells::steps::Sequence> lanes;
    if (!mc::brain::trackLanes(detail::brain->sequencer, static_cast<uint8_t>(link / LINKS), lanes)) mc::logPrintf("chains: track %d holds what cells' lanes can't, played as far as they can", link / LINKS + 1);
    static const std::vector<uint8_t> seed(instruments::LANES, instruments::LANES + sizeof(instruments::LANES));
    mc::cells::steps::Editor e;
    code = e.writeLanes(seed, lanes, lanes[0].swing);
    if (code.empty()) mc::logPrintf("chains: track %d's steps: %s", link / LINKS + 1, e.error().c_str());
    return "Steps";
  }
  std::string name;
  if (!slots::shelves.read(slot, code)) code.clear();
  if (const auto* e = slots::shelves.find(slot)) name = e->name;
  return name;
}

// The slot a link wants: what its control says, where that slot holds a piece
inline uint16_t wanted(int link) { return detail::brain->host.link(static_cast<uint8_t>(link / LINKS), static_cast<uint8_t>(link % LINKS)); }

// Every millisecond, on the brain's task: the links begun and ended as their controls say, what is due played, and what
// has come due sent past the chains on the track's route and channel
inline void service() {
  if (!detail::lock) return;
  // (a track's own steps changed, by a hand, a set or a song: played anew where a link plays them)
  if (const uint32_t ms = ::millis(); ms - detail::stepsAt >= STEPS_EVERY_MS) {
    detail::stepsAt = ms;
    for (int t = 0; t < TRACKS; ++t) {
      bool plays = false;
      for (int k = 0; k < LINKS; ++k) plays = plays || wanted(t * LINKS + k) == STEPS;
      if (!plays) continue;
      const uint32_t h = mc::brain::trackStepsHash(detail::brain->sequencer, static_cast<uint8_t>(t));
      if (h == detail::stepsHash[t]) continue;
      detail::stepsHash[t] = h;
      for (int k = 0; k < LINKS; ++k)
        if (wanted(t * LINKS + k) == STEPS && Run::places[t * LINKS + k].slot == STEPS) Run::places[t * LINKS + k].renew = true;
    }
  }
  Run::service(wanted, [](int link, uint16_t slot, std::vector<uint8_t>& code) { return find(link, slot, code); });
  for (int k = 0; k < TRACKS * LINKS; ++k) {
    const bool own = Run::on(k) && Run::places[k].slot == STEPS;
    if (own == detail::byClock[k] || !Run::on(k)) {
      if (!Run::on(k)) detail::byClock[k] = false;
      continue;
    }
    detail::Held h;
    using P = mc::cells::Processor;
    Run::follow(k, static_cast<uint8_t>(own ? P::Run::Transport : P::Run::Triggered), static_cast<uint8_t>(own ? P::Transpose::Off : P::Transpose::Chord));
    detail::byClock[k] = own;
  }
  const double now = detail::now();
  detail::clock.rendered.store(static_cast<uint32_t>(static_cast<uint64_t>(now)), std::memory_order_release);
  {
    detail::Held h;
    Run::play(detail::ports, detail::running.load(), now + AHEAD);
  }
  const auto due = static_cast<uint32_t>(static_cast<uint64_t>(now));
  for (int t = 0; t < TRACKS; ++t) {
    const auto& tr = detail::brain->sequencer.track(static_cast<uint8_t>(t));
    auto& seq = detail::brain->sequencer;
    for (mc::engine::Event e; detail::queues[t].peek(&e) && !mc::engine::before(due, e.frame);) {
      detail::queues[t].pop(&e);
      mc::MidiMsg m = e.msg;
      m.status = static_cast<uint8_t>((m.status & 0xF0) | ((tr.midiCh - 1) & 0x0F));
      if (m.isNoteOn()) {
        if (seq.isTrackEffectivelyMuted(static_cast<uint8_t>(t))) continue;
        const uint8_t key = m.data1;
        m.data1 = seq.transposer().transform(key, tr.transposeFollow, tr.scaleLock);
        detail::struck[t][key] = static_cast<uint8_t>(m.data1 + 1);
      } else if (m.isNoteOff()) {
        if (!detail::struck[t][m.data1]) continue;  // (one struck while muted)
        const uint8_t key = m.data1;
        m.data1 = static_cast<uint8_t>(detail::struck[t][key] - 1), detail::struck[t][key] = 0;
      }
      detail::brain->voices.past(tr.bus, m);
    }
  }
}

// What a link plays now, its name and why not, for the face and the library
inline const mc::cells::places::Place& at(int track, int link) { return Run::places[track * LINKS + link]; }

}  // namespace fifth::cells::chains
