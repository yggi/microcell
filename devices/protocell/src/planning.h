#pragma once
// What cells' step sequencer costs before there is a place for it: the seed Sequencer (src/instruments.h) begun over the
// keys of a chord and planned a window at a time for eight seconds as they pass, the chord changed eight times, its
// notes counted and dropped. On the loader's task, where a part's processor would be planned, beside whatever plays.
#include <esp_heap_caps.h>
#include <microcell/cells/bytecode.h>
#include <microcell/cells/live.h>
#include <microcell/cells/parser.h>

#include <atomic>

#include "audio.h"
#include "checks.h"
#include "instruments.h"

namespace protocell::planning {

inline checks::Plan result;
inline std::atomic<bool> done{false}, stop{false};

namespace detail {
struct Count {
  uint32_t notes = 0;
  bool push(const mc::cells::live::Cue& c) {
    notes += !c.isBend && !c.isPoint && !c.isLevel && !c.isRelease;
    return true;
  }
};

inline void plan(checks::Plan& r) {
  using namespace mc::cells;
  // (the changes of cells' own vector, processor-sequencer: at which window, and the keys held from there)
  struct Change {
    long window;
    std::vector<int> keys;
  };
  const Change changes[] = {{23, {60, 64, 67, 72}}, {48, {60, 67, 72}}, {70, {}}, {82, {62}}, {94, {62, 65, 69}}, {117, {57}}, {142, {57, 55}}, {164, {}}};
  static constexpr long WINDOWS = 188;  // 8 s
  r.windowUs = static_cast<uint32_t>(live::WINDOW * 1000000ULL / audio::RATE);
  const size_t before = heap_caps_get_free_size(MALLOC_CAP_8BIT);
  uint64_t t = audio::nowUs();
  bytecode::Bytecode code;
  Parser parser;
  live::Score score;
  if (!code.read(instruments::SEQUENCER, sizeof(instruments::SEQUENCER)) || !parser.parse(code)) return void(snprintf(r.error, sizeof(r.error), "it can't be read"));
  if (!score.begin(parser.cells, {60, 64, 67}, {100, 100, 100}, "in", audio::RATE)) return void(snprintf(r.error, sizeof(r.error), "%s", score.error().c_str()));
  r.beginUs = static_cast<uint32_t>(audio::nowUs() - t);
  Count q;
  size_t next = 0;
  const uint64_t t0 = audio::nowUs();
  for (long w = 0; w < WINDOWS && !stop; ++w) {
    while (audio::nowUs() < t0 + static_cast<uint64_t>(w) * r.windowUs) delay(1);
    t = audio::nowUs();
    uint32_t held = 0;
    if (next < sizeof(changes) / sizeof(changes[0]) && changes[next].window == w) {
      const std::vector<int>& keys = changes[next++].keys;
      if (!score.hold(keys, std::vector<int>(keys.size(), 100), static_cast<double>(w * live::WINDOW) / audio::RATE)) return void(snprintf(r.error, sizeof(r.error), "%s", score.error().c_str()));
      held = static_cast<uint32_t>(audio::nowUs() - t);
    }
    score.fill(q, w * live::WINDOW);
    const uint32_t us = static_cast<uint32_t>(audio::nowUs() - t);
    ++r.windows, r.sumUs += us;
    r.worstUs = us > r.worstUs ? us : r.worstUs, r.holdUs = held > r.holdUs ? held : r.holdUs;
    const size_t free = heap_caps_get_free_size(MALLOC_CAP_8BIT);
    if (free < before && before - free > r.bytes) r.bytes = static_cast<uint32_t>(before - free);
  }
  if (!score.unlaid().empty()) snprintf(r.error, sizeof(r.error), "%s", score.unlaid().c_str());
  r.notes = q.notes;
}
}  // namespace detail

// The whole of it, for loader::lend
inline void run() {
  result = checks::Plan{};
  heap_caps_malloc_extmem_enable(0);  // (in PSRAM, some 200 KB: the instruments leave no more than 16 KB of internal RAM, which others need)
  try {
    detail::plan(result);
  } catch (const std::bad_alloc&) {
    snprintf(result.error, sizeof(result.error), "it needs more memory than there is");
  }
  heap_caps_malloc_extmem_enable(CONFIG_SPIRAM_MALLOC_ALWAYSINTERNAL);
  done.store(true, std::memory_order_release);
}

}  // namespace protocell::planning
