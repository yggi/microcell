#pragma once
// protocell's clock (the library's engine/beat.h): a tempo of its own, or the MIDI clock a computer sends on the music
// port, 24 ticks a beat, each told a few blocks ahead and queued for its exact frame. The midi task runs it (service()),
// and is the only one that touches it; the others set what is wanted and ask for what was measured.
#include <microcell/engine/beat.h>
#include <microcell/engine/port.h>

#include <atomic>
#include <cmath>

#include "audio.h"
#include "controls.h"

namespace protocell::clock {

static constexpr uint32_t HORIZON = 4 * audio::BLOCK;  // how far ahead a tick is told: 5.3 ms, the midi task looking every one
static constexpr double WAITS = audio::BUFFERS * audio::BLOCK;  // what a frame still waits in DMA: a host's beat is played as much earlier

inline std::atomic<uint8_t> source{CLOCK_OWN};
inline std::atomic<float> bpm{120};
inline std::atomic<bool> playing{false};  // wanted, at its own tempo; while it follows a computer, what that does
inline std::atomic<bool> keys{false};  // wanted by keys held on a processor, for as long as they are; at its own tempo alone
inline std::atomic<bool> held{false};  // it waits, at its own tempo, for what is to play being there: then from the top
inline std::atomic<bool> click{false};
inline std::atomic<int32_t> position{-1};  // the ticks since the start, for whoever shows it; -1 while it stands
inline std::atomic<float> measured{0};  // the hardware test's: its own tempo with the click, whatever is set; 0: none

// Since the last look
struct Figures {
  bool running = false;
  uint32_t position = 0;     // ticks since the start
  double tempo = 0;          // 0: no clock heard
  uint32_t ticks = 0;        // told
  int32_t least = INT32_MAX;  // the fewest frames a tick was told ahead
  mc::engine::Beat::Wander wander;  // a computer's
};

namespace detail {
inline mc::engine::Beat beat;
inline mc::engine::FrameTime time;
inline Figures since;
inline Figures given;
inline std::atomic<bool> asked{false};
inline double now() { return time.at(audio::stage.clock().rendered.load(std::memory_order_acquire), audio::nowUs()); }
}  // namespace detail

// Before the midi task starts
inline void begin() {
  detail::beat.begin(audio::RATE, WAITS);
  detail::time.begin(audio::RATE);
}

// A realtime message on the music port. On the midi task.
inline void heard(uint8_t status) {
  mc::engine::Beat& b = detail::beat;
  if (status == 0xF8) b.hostTick(detail::now());
  else if (status == 0xFA) b.hostStart();
  else if (status == 0xFB) b.hostContinue();
  else if (status == 0xFC) b.hostStop();
}

// The frames rendered, as the ticks count them; until when they are told; and whether it runs. On the midi task.
inline int64_t rendered() { return detail::time.rendered(); }
inline double told() { return static_cast<double>(rendered() + HORIZON); }
inline bool running() { return detail::beat.running(); }

// Each turn of the midi task: what was asked for taken up, the ticks due soon told, `sine` playing the click and
// `tick(n, frame, frames to the next)` whoever plays by it
template <typename Tick>
inline void service(mc::engine::Port& sine, Tick&& tick) {
  using namespace detail;
  static float was = 0;
  static double offAt = -1;
  static uint8_t note = 0;
  const double at = now();
  const float test = measured;
  const bool host = test <= 0 && source == CLOCK_USB;
  if (test != was) beat.stop(), was = test;
  beat.follow(host);
  beat.setBpm(test > 0 ? test : bpm.load());
  if (host) playing = beat.running();
  else if (const bool want = test > 0 || ((playing || keys) && !held); want != beat.running()) want ? beat.start(at + 3 * audio::BLOCK) : beat.stop();

  const int64_t rendered = time.rendered();
  const double until = static_cast<double>(rendered + HORIZON);
  const double every = beat.bpm() > 0 ? audio::RATE * 60.0 / (beat.bpm() * mc::engine::Beat::PER_BEAT) : audio::RATE / 48.0;
  beat.take(at, until, [&](uint32_t n, double frame) {
    tick(n, frame, every);
    const int64_t f = std::llround(frame);
    const int32_t ahead = static_cast<int32_t>(f - rendered);
    ++since.ticks, since.least = ahead < since.least ? ahead : since.least;
    if ((test <= 0 && !click) || n % mc::engine::Beat::PER_BEAT) return;
    if (offAt >= 0) sine.put(mc::MidiMsg::noteOff(1, note), static_cast<uint32_t>(f));
    note = n % (4 * mc::engine::Beat::PER_BEAT) ? 84 : 91;
    sine.put(mc::MidiMsg::noteOn(1, note, 60), static_cast<uint32_t>(f));
    offAt = frame + audio::RATE * 0.02;
  });
  // (its end queued when it is near: the queue is read in order, and a note of the sine's own would wait behind it)
  if (offAt >= 0 && offAt < until) sine.put(mc::MidiMsg::noteOff(1, note), static_cast<uint32_t>(std::llround(offAt))), offAt = -1;

  position = beat.running() ? static_cast<int32_t>(beat.ticks() & 0x1FFFFF) : -1;

  if (asked.load(std::memory_order_acquire)) {
    since.running = beat.running(), since.position = beat.ticks(), since.tempo = beat.bpm(), since.wander = beat.takeWander();
    given = since, since = Figures{};
    asked.store(false, std::memory_order_release);
  }
}

// What it did since the last look; from the loop or the test's task, one at a time
inline Figures take() {
  detail::asked.store(true, std::memory_order_release);
  for (int k = 0; k < 100 && detail::asked.load(std::memory_order_acquire); ++k) delay(1);
  return detail::given;
}

}  // namespace protocell::clock
