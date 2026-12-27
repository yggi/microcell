#pragma once
// What cells' step sequencer costs before there is a place for it: the seed Sequencer (src/instruments.h) begun over the
// keys of a chord and planned a window at a time for eight seconds as they pass, the chord changed eight times, its
// notes counted and dropped. Then a step of a full pattern changed as it plays, as a hand on the device would (cells/steps.h, processors.h). On the loader's task, where a part's processor would be planned, beside whatever plays.
#include <esp_heap_caps.h>
#include <microcell/cells/bytecode.h>
#include <microcell/cells/live.h>
#include <microcell/cells/parser.h>
#include <microcell/cells/processor.h>
#include <microcell/cells/steps.h>

#include <atomic>

#include "audio.h"
#include "checks.h"
#include "instruments.h"
#include "processors.h"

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
  score.warm();  // (as a part's is: processor.h prepare)
  r.beginUs = static_cast<uint32_t>(audio::nowUs() - t);
  Count q;
  size_t next = 0;
  const uint64_t t0 = audio::nowUs();
  for (long w = 0; w < WINDOWS && !stop; ++w) {
    while (audio::nowUs() < t0 + static_cast<uint64_t>(w) * r.windowUs) delay(1);
    t = audio::nowUs();
    bool changed = false;
    if (next < sizeof(changes) / sizeof(changes[0]) && changes[next].window == w) {
      const std::vector<int>& keys = changes[next++].keys;
      if (!score.hold(keys, std::vector<int>(keys.size(), 100), static_cast<double>(w * live::WINDOW) / audio::RATE)) return void(snprintf(r.error, sizeof(r.error), "%s", score.error().c_str()));
      changed = true;
    }
    score.fill(q, w * live::WINDOW);
    r.window(static_cast<uint32_t>(audio::nowUs() - t), changed);
    const size_t free = heap_caps_get_free_size(MALLOC_CAP_8BIT);
    if (free < before && before - free > r.bytes) r.bytes = static_cast<uint32_t>(before - free);
  }
  if (!score.unlaid().empty()) snprintf(r.error, sizeof(r.error), "%s", score.unlaid().c_str());
  r.notes = q.notes;
}

// A step changed in a pattern as full as one gets, chords and all, as it plays: the piece built beside it, and put in its
// place with its first notes, as processors.h does
inline void change(checks::Plan& r) {
  using namespace mc::cells;
  const std::vector<uint8_t> code(instruments::SEQUENCER, instruments::SEQUENCER + sizeof(instruments::SEQUENCER));
  steps::Editor editor;
  steps::Sequence s;
  if (!editor.read(code, s)) return void(snprintf(r.error, sizeof(r.error), "steps: %s", editor.error().c_str()));
  s.size = steps::MOST;
  for (int i = 0; i < s.size; ++i) {
    steps::Step& x = s.steps[i];
    x = steps::Step{};
    for (int n : {0, 4, 7, 11}) x.add(n + i % 5);
    x.velocity = .5f + .015f * i, x.gate = i % 4 ? .5f : 1.5f, x.chance = .01f * i, x.repeats = static_cast<uint8_t>(1 + (i % 4 ? i % 3 : 0));
  }
  const std::vector<uint8_t> full = editor.write(code, s);
  uint64_t t = audio::nowUs();
  steps::Sequence now;
  if (full.empty() || !editor.read(full, now)) return void(snprintf(r.error, sizeof(r.error), "steps: %s", editor.error().c_str()));
  now.steps[7].add(12);
  const std::vector<uint8_t> next = editor.write(full, now);
  r.writeUs = static_cast<uint32_t>(audio::nowUs() - t);
  t = audio::nowUs();
  auto p = std::make_unique<Processor>();
  std::string why;
  if (next.empty() || !p->begin(full.data(), full.size())) return void(snprintf(r.error, sizeof(r.error), "32 steps: %s", next.empty() ? editor.error().c_str() : p->error().c_str()));
  const auto put = [](const mc::MidiMsg&, double) {};
  const auto plays = [&](uint32_t tick) { p->tick(tick, tick, 1), p->play(tick + 1, put); };
  p->follow(Processor::Run::Transport, Processor::Transpose::Off);
  plays(0);
  p->take(), p->lay();
  t = audio::nowUs();
  if (!p->prepare(next.data(), next.size(), why)) return void(snprintf(r.error, sizeof(r.error), "32 steps: %s", why.c_str()));
  r.anewUs = static_cast<uint32_t>(audio::nowUs() - t);
  t = audio::nowUs();
  p->adopt();
  plays(1);
  if (!p->take()) return void(snprintf(r.error, sizeof(r.error), "32 steps: nobody asked for its notes"));
  r.swapUs = static_cast<uint32_t>(audio::nowUs() - t);
}
}  // namespace detail

// The whole of it, for loader::lend
inline void run() {
  result = checks::Plan{};
  heap_caps_malloc_extmem_enable(0);  // (in PSRAM, some 200 KB: the instruments leave no more than 16 KB of internal RAM, which others need)
  try {
    detail::plan(result);
    if (!result.error[0] && !stop) detail::change(result);
  } catch (const std::bad_alloc&) {
    snprintf(result.error, sizeof(result.error), "it needs more memory than there is");
  }
  heap_caps_malloc_extmem_enable(CONFIG_SPIRAM_MALLOC_ALWAYSINTERNAL);
  done.store(true, std::memory_order_release);
}

}  // namespace protocell::planning
