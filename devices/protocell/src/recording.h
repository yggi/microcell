#pragma once
// Keys recorded into the steps of one channel's sequence, by the library's rules (cells/step_writer.h). The midi task
// tells the keys as they are struck (strike(), letGo()), with where the pattern is; the loop writes them (service()),
// since a step written is the piece read, changed and built again. What is recorded is controls.h's; which part that
// is, the loop says once its steps can be read. Pure.
#include <microcell/cells/step_writer.h>
#include <microcell/engine/queue.h>
#include <microcell/midi.h>

#include <atomic>
#include <cstdint>
#include <string>

namespace protocell {

class Recorder {
public:
  // What a host, a control change or the console sets, from any task
  std::atomic<uint8_t> channel{0};  // 0: none
  std::atomic<uint8_t> step{1};     // the one written on while the pattern stands
  std::atomic<bool> toggles{false}, clearStep{false}, clearAll{false};

  // ---- the midi task's

  // The part whose keys are written, -1: none. It runs with the clock over C4 meanwhile, and its keys are the
  // instrument's own.
  int part() const { return part_.load(std::memory_order_acquire); }
  // A key struck with the pattern `place` ticks in (-1: it stands): for how many ticks the pattern is to leave it alone
  double strike(uint8_t key, uint8_t velocity, int32_t place) {
    tell({STRUCK, key, velocity, place});
    return mc::cells::steps::Writer::stillToCome(place, every.load(std::memory_order_relaxed));
  }
  void letGo(uint8_t key, int32_t place) { tell({UP, key, 0, place}); }
  void letAllGo() { tell({ALL_UP, 0, 0, -1}); }

  // ---- the loop's

  // Each turn: `partOf(channel)`, -1 where the channel can't be recorded now, and `edit(channel, change)`, which gives
  // the channel's Sequence to `change`, writes it where that says true, and returns why it can't, or nothing. Why
  // recording ended by itself, or nothing.
  template <typename PartOf, typename Edit>
  std::string service(PartOf&& partOf, Edit&& edit) {
    using mc::cells::steps::Sequence;
    const uint8_t ch = channel;
    const int p = ch ? partOf(ch) : -1;
    if (ch != was || p != part()) {
      part_.store(-1, std::memory_order_release);
      Told t;
      while (told.pop(&t)) {}
      writer.rest();
      clearStep = clearAll = false;
      was = ch;
      if (p < 0) return "";
      const std::string why = edit(ch, [&](Sequence& s) { return every = static_cast<float>(writer.every(s)), false; });
      if (!why.empty()) return end(why);
      part_.store(p, std::memory_order_release);
    }
    if (p < 0) return clearStep = clearAll = false, "";
    const bool rest = clearStep.exchange(false), all = clearAll.exchange(false);
    if (!rest && !all && !told.size()) return "";
    const uint8_t at = step;
    writer.chosen = at - 1, writer.toggles = toggles;
    const std::string why = edit(ch, [&](Sequence& s) {
      bool changed = rest || all;
      if (all)
        for (int i = 0; i < s.size; ++i) s.steps[i] = {};
      if (rest) s.steps[std::min(writer.chosen, s.size - 1)] = {};
      Told t;
      while (told.pop(&t)) {
        if (t.what == STRUCK) changed = writer.strike(t.key, t.velocity, t.place, s) || changed;
        else if (t.what == UP) changed = writer.letGo(t.key, t.place, s) || changed;
        else writer.rest();
      }
      every = static_cast<float>(writer.every(s));
      return changed;
    });
    if (!why.empty()) return end(why);
    // (one chosen meanwhile stands)
    uint8_t before = at;
    step.compare_exchange_strong(before, static_cast<uint8_t>(writer.chosen + 1));
    return "";
  }

private:
  enum What : uint8_t { STRUCK, UP, ALL_UP };
  struct Told {
    What what;
    uint8_t key, velocity;
    int32_t place;
  };
  mc::engine::Queue<Told, 64> told;
  std::atomic<int> part_{-1};
  std::atomic<float> every{6};
  mc::cells::steps::Writer writer;
  uint8_t was = 0;

  void tell(const Told& t) { told.push(t); }  // (64 keys in one turn of the loop: more than hands play)
  std::string end(const std::string& why) {
    uint8_t ch = was;
    channel.compare_exchange_strong(ch, 0);
    part_.store(-1, std::memory_order_release);
    return why;
  }
};

// A pad or a pin that sends a control change, as a button: true each time it is pressed past the middle, and again only
// once it was let go
class Press {
public:
  bool operator()(uint8_t v) {
    const bool was = down;
    down = v >= 64 || (down && v >= 32);
    return down && !was;
  }

private:
  bool down = false;
};

}  // namespace protocell
