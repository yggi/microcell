#pragma once
#include <atomic>
#include <cmath>
#include <cstddef>
#include <cstdint>

#include "engine.h"
#include "port.h"

namespace mc::engine {

// What the audio task runs: up to `SLOTS` engines, each with the queue its port fills, rendered a
// block at a time and mixed to interleaved 16-bit stereo. A message is applied at its frame inside
// the block (the block split there); one due before the block started is applied at its start and
// counted late. Levels and pans may be set from another task. Pure: the device brings the task and
// the codec (devices/fifth/src/audio.h).
template <size_t SLOTS = 4, size_t MAX_BLOCK = 256>
class Stage {
public:
  struct Stats {
    uint32_t blocks = 0;
    uint32_t late = 0;     // messages applied after their frame
    uint32_t clipped = 0;  // samples past full scale
  };

  // The engine in slot `i`, begun at `rate`; false when the slot is past SLOTS. Before the task starts.
  bool add(size_t i, Engine& e, uint32_t rate) {
    if (i >= SLOTS) return false;
    e.begin(rate);
    slots[i].engine = &e;
    return true;
  }

  Events& events(size_t i) { return slots[i < SLOTS ? i : 0].queue; }
  FrameClock& clock() { return frames; }
  const Stats& stats() const { return stats_; }
  void resetStats() { stats_ = Stats{}; }

  // 0..1 each; pan 0 left, .5 centre (each side at .707), 1 right.
  void setLevel(size_t i, float level) {
    if (i < SLOTS) slots[i].level.store(level, std::memory_order_relaxed);
  }
  void setPan(size_t i, float pan) {
    if (i < SLOTS) slots[i].pan.store(pan < 0 ? 0 : pan > 1 ? 1 : pan, std::memory_order_relaxed);
  }
  void setMaster(float g) { master.store(g, std::memory_order_relaxed); }
  // Past KNEE of full scale the mix is bent towards full scale rather than cut there (a peak past it still counts as
  // clipped): for a device whose parts are mixed loud
  void setSoft(bool on) { soft.store(on, std::memory_order_relaxed); }
  static constexpr float KNEE = 0.6f;

  float masterLevel() const { return master.load(std::memory_order_relaxed); }

  // `n` frames (at most MAX_BLOCK) into `out`, left and right interleaved.
  void render(int16_t* out, size_t n) {
    if (n > MAX_BLOCK) n = MAX_BLOCK;
    mix(n);
    const float g = masterLevel() * 32767.0f;
    if (soft.load(std::memory_order_relaxed)) {
      const float m = masterLevel();
      for (size_t k = 0; k < n; ++k) {
        out[2 * k] = sample(bent(mixL[k] * m) * 32767.0f);
        out[2 * k + 1] = sample(bent(mixR[k] * m) * 32767.0f);
      }
      return;
    }
    for (size_t k = 0; k < n; ++k) {
      out[2 * k] = sample(mixL[k] * g);
      out[2 * k + 1] = sample(mixR[k] * g);
    }
  }

  // The same mixed only: left() and right() hold it at full precision, before the master and with nothing clipped,
  // for a device with an output stage of its own (protocell's limiter).
  void mix(size_t n) {
    if (n > MAX_BLOCK) n = MAX_BLOCK;
    const uint32_t start = frames.rendered.load(std::memory_order_relaxed), end = start + static_cast<uint32_t>(n);
    for (size_t k = 0; k < n; ++k) mixL[k] = mixR[k] = 0;
    for (Slot& s : slots) {
      if (!s.engine) continue;
      size_t done = 0;
      bool heard = false;
      Event e;
      while (s.queue.peek(&e) && before(e.frame, end)) {
        size_t at = 0;
        if (before(e.frame, start)) ++stats_.late;
        else at = e.frame - start;
        if (at > done) s.engine->render(tmpL + done, tmpR + done, at - done), heard = heard || !s.engine->silent(), done = at;
        s.queue.pop(&e);
        s.engine->midi(e.msg);
      }
      if (done < n) s.engine->render(tmpL + done, tmpR + done, n - done), heard = heard || !s.engine->silent();
      if (!heard) continue;
      const float level = s.level.load(std::memory_order_relaxed), pan = s.pan.load(std::memory_order_relaxed);
      const float gl = level * std::cos(pan * QUARTER_TURN), gr = level * std::sin(pan * QUARTER_TURN);
      for (size_t k = 0; k < n; ++k) mixL[k] += tmpL[k] * gl, mixR[k] += tmpR[k] * gr;
    }
    ++stats_.blocks;
    frames.rendered.store(end, std::memory_order_release);
  }
  const float* left() const { return mixL; }
  const float* right() const { return mixR; }

private:
  static constexpr float QUARTER_TURN = 1.57079632679f;  // (Arduino defines HALF_PI)

  struct Slot {
    Engine* engine = nullptr;
    Events queue;
    std::atomic<float> level{1.0f};
    std::atomic<float> pan{0.5f};
  };

  Slot slots[SLOTS];
  FrameClock frames;
  std::atomic<float> master{1.0f};
  std::atomic<bool> soft{false};
  Stats stats_;
  float mixL[MAX_BLOCK] = {}, mixR[MAX_BLOCK] = {}, tmpL[MAX_BLOCK] = {}, tmpR[MAX_BLOCK] = {};

  // KNEE and below as it is, above it towards 1 and never past it
  float bent(float v) {
    const float a = std::fabs(v);
    if (a <= KNEE) return v;
    if (a > 1.0f) ++stats_.clipped;
    const float b = KNEE + (1.0f - KNEE) * std::tanh((a - KNEE) / (1.0f - KNEE));
    return v < 0 ? -b : b;
  }
  int16_t sample(float v) {
    if (v > 32767.0f) return ++stats_.clipped, 32767;
    if (v < -32768.0f) return ++stats_.clipped, -32768;
    return static_cast<int16_t>(std::lrintf(v));
  }
};

}  // namespace mc::engine
