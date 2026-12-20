// A piece played live (yggi/microcell#63): the planner lays its notes a window ahead on one core, and the renderer plays
// them on the other. Between the two is a queue of cues, written by one side and read by the other, with no lock and no
// allocation.
//
//   core 0: Score::fill(queue, stage.position())   lays each window of 2,048 frames before the renderer reaches it
//   core 1: Stage::render(queue, out, frames)      presses what has arrived, then renders the block
//
// A note is pressed the moment its cue is read, which is up to two windows before it starts. The synth holds it until
// its frame comes. A cue read after its first frame has passed is late: it still sounds, from where the renderer is, and
// the stage counts it. Played this way, a piece sounds exactly as it does with every note pressed before the first
// block, and as cells' own player plays it (tools/cells_vectors checks both on each piece the stage plays).
//
// The stage plays a synth for each voice the piece sounds (render.h: one channel, the left), summed; a voice sent only
// to a MIDI card sounds too, as cells sounds it. MIDI itself is not sent anywhere yet.
//
// Written from yggi/cells src/engine/render.ts (createRenderer: add, the card's master) @ v0.38.0; cells is MIT.
#pragma once

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <map>
#include <memory>
#include <string>
#include <utility>
#include <vector>

#include "drawkey.h"
#include "parser.h"
#include "plan.h"
#include "press.h"
#include "render.h"

namespace mc::cells::live {

constexpr long WINDOW = 2048;  // frames a window (#63)
constexpr int MOST_PARAMS = 3;  // a cue's moving parameters, each an envelope (plan.h EnvParam)

// A note on its way from the planner to the renderer: plain data, copied whole.
struct Cue {
  double at = 0, dur = 0;
  double freq = 0;
  double gains[2] = {1, 1};
  double level = 1;
  uint16_t voice = 0;  // its place in Score::voices()
  bool held = false;
  bool hasEnv = false;
  Adsr env;
  uint8_t params = 0;
  struct Param {
    uint8_t key;  // its place in Score::keys()
    double from, peak;
    Adsr env;
  } param[MOST_PARAMS];
};

// One writer, one reader, no lock: `N` slots, a power of two. The writer's index moves only on its core, the reader's
// only on its own; each publishes its slot with release and reads the other's with acquire.
template <typename T, size_t N>
class Queue {
  static_assert(N >= 2 && (N & (N - 1)) == 0, "a queue's size is a power of two");

 public:
  bool push(const T& v) {
    const size_t w = write_.load(std::memory_order_relaxed);
    if (w - read_.load(std::memory_order_acquire) == N) return false;
    slots_[w & (N - 1)] = v;
    write_.store(w + 1, std::memory_order_release);
    return true;
  }
  bool pop(T* v) {
    const size_t r = read_.load(std::memory_order_relaxed);
    if (r == write_.load(std::memory_order_acquire)) return false;
    *v = slots_[r & (N - 1)];
    read_.store(r + 1, std::memory_order_release);
    return true;
  }
  size_t size() const { return write_.load(std::memory_order_acquire) - read_.load(std::memory_order_acquire); }
  static constexpr size_t capacity() { return N; }

 private:
  T slots_[N];
  alignas(64) std::atomic<size_t> write_{0};
  alignas(64) std::atomic<size_t> read_{0};
};

using Cues = Queue<Cue, 128>;  // two windows of notes, and more; what doesn't fit waits on core 0

// The card's master (render.ts: postgain= on the sound card, else 1; a piece with no card plays on cells' built-in one).
inline double masterOf(const std::vector<Cell>& cells) {
  for (const Cell& c : cells)
    if (c.map == "sample") {
      const Value* g = c.param("postgain");
      return g && g->isNumber ? g->number : 1;
    }
  return render::BUILTIN_POSTGAIN;
}

// Core 0's side: the planner, laying a window ahead of the renderer.
class Score {
 public:
  // The piece (a parsed core, which must outlive the score). False and `error()` where the planner refuses it.
  bool begin(const std::vector<Cell>& cells, double rate = 48000) {
    rate_ = rate;
    next_ = 0;
    pending_.clear();
    voices_.clear();
    keys_.clear();
    laid_ = dropped_ = 0;
    error_.clear();
    if (!planner_.lay(cells)) return error_ = planner_.error(), false;
    voices_ = planner_.heardVoices();
    // (every key a cue can move, known before the first cue: the stage reads this list on the other core)
    for (const std::string& v : voices_)
      for (const Cell& c : cells)
        if (c.name == v)
          for (const auto& [key, pc] : c.paramCells)
            if (std::find(keys_.begin(), keys_.end(), key) == keys_.end()) keys_.push_back(key);
    return true;
  }

  // Each window the renderer, at frame `position`, will reach before the next one is laid: the window it is in and the
  // one after. Cues the queue has no room for wait here for the next call. Returns the cues pushed.
  template <typename Q>
  size_t fill(Q& q, long position) {
    size_t pushed = flush(q);
    while (pending_.empty() && next_ * WINDOW <= position + WINDOW) {
      const double from = static_cast<double>(next_ * WINDOW) / rate_, to = static_cast<double>((next_ + 1) * WINDOW) / rate_;
      next_++;
      auto notes = planner_.between(from, to);
      // (in the order cells' renderer adds them: by time, then voice, pitch and length)
      std::sort(notes.begin(), notes.end(), [](const plan::Note& a, const plan::Note& b) {
        if (a.at != b.at) return a.at < b.at;
        if (a.voice != b.voice) return a.voice < b.voice;
        if (a.freq != b.freq) return a.freq < b.freq;
        return a.dur < b.dur;
      });
      for (const plan::Note& n : notes) {
        Cue c;
        if (cue(n, &c)) pending_.push_back(c);
      }
      laid_ += notes.size();
      pushed += flush(q);
    }
    return pushed;
  }

  // The voices the stage plays, in cue order.
  const std::vector<std::string>& voices() const { return voices_; }
  // The keys of the cues' moving parameters, fixed once begun.
  const std::vector<std::string>& keys() const { return keys_; }
  // Notes laid so far; notes dropped (a voice not played, more moving parameters than a cue holds).
  size_t laid() const { return laid_; }
  size_t dropped() const { return dropped_; }
  // The first frame no window covers yet.
  long ahead() const { return next_ * WINDOW; }
  const std::string& error() const { return error_; }

 private:
  template <typename Q>
  size_t flush(Q& q) {
    size_t k = 0;
    while (k < pending_.size() && q.push(pending_[k])) k++;
    pending_.erase(pending_.begin(), pending_.begin() + static_cast<long>(k));
    return k;
  }

  bool cue(const plan::Note& n, Cue* c) {
    auto v = std::find(voices_.begin(), voices_.end(), n.voice);
    if (v == voices_.end() || n.params.size() > MOST_PARAMS) return ++dropped_, false;
    c->voice = static_cast<uint16_t>(v - voices_.begin());
    c->at = n.at;
    c->dur = n.dur;
    c->held = n.held;
    c->freq = n.freq;
    c->gains[0] = n.gains[0];
    c->gains[1] = n.gains[1];
    c->level = n.level;
    c->hasEnv = n.hasEnv;
    c->env = {n.env.attack, n.env.decay, n.env.sustain, n.env.release};
    c->params = 0;
    for (const plan::EnvParam& p : n.params) {
      auto k = std::find(keys_.begin(), keys_.end(), p.key);
      if (k == keys_.end()) return ++dropped_, false;
      c->param[c->params++] = {static_cast<uint8_t>(k - keys_.begin()), p.from, p.peak, {p.env.attack, p.env.decay, p.env.sustain, p.env.release}};
    }
    return true;
  }

  plan::Planner planner_;
  double rate_ = 48000;
  long next_ = 0;  // the next window to lay
  std::vector<Cue> pending_;
  std::vector<std::string> voices_, keys_;
  size_t laid_ = 0, dropped_ = 0;
  std::string error_;
};

// Core 1's side: a synth for each voice, pressed as cues arrive.
class Stage {
 public:
  // The voices `names` of the piece (a parsed core), each on a synth of its own at `rate`. `keys`: the score's keys of
  // moving parameters, read when a cue is pressed (the score's own, fixed once it has begun). False and `error()` where
  // a voice can't be rendered.
  bool begin(const std::vector<Cell>& cells, const std::vector<std::string>& names, const std::vector<std::string>* keys, double rate = 48000) {
    rate_ = rate;
    keys_ = keys;
    position_ = 0;
    pressed_ = late_ = 0;
    error_.clear();
    synths_.clear();
    const double master = masterOf(cells);
    places_ = drawkey::noisePlaces(cells);
    for (const std::string& name : names) {
      Press press;
      press.places(&places_);
      Pressed note;
      VoiceSpec spec;
      if (!press.press(cells, name, 0, &note, &spec)) return error_ = press.error(), false;
      auto s = std::make_unique<render::Synth>();
      if (!s->begin(spec, rate, master)) return error_ = "&" + name + ": the renderer refused its voice", false;
      synths_.push_back(std::move(s));
    }
    mixed_.assign(static_cast<size_t>(render::BLOCK), 0.f);
    return true;
  }

  // A cue pressed on its voice's synth now.
  void press(const Cue& c) {
    if (c.voice >= synths_.size()) return;
    Pressed p;
    p.at = c.at;
    p.dur = c.dur;
    p.held = c.held;
    p.freq = c.freq;
    p.gains[0] = c.gains[0];
    p.gains[1] = c.gains[1];
    p.level = c.level;
    p.hasEnv = c.hasEnv;
    p.env = c.env;
    for (uint8_t k = 0; k < c.params; k++) {
      Track t;
      t.kind = Track::Env;
      t.from = c.param[k].from;
      t.peak = c.param[k].peak;
      t.env = c.param[k].env;
      p.params.emplace_back((*keys_)[c.param[k].key], std::move(t));
    }
    if (std::ceil(c.at * rate_ - render::NOTE_SLACK) < static_cast<double>(position_)) late_++;
    pressed_++;
    synths_[c.voice]->press(p);
  }

  // The next `frames` frames: every cue that has arrived pressed, then each voice rendered and summed into `out`.
  template <typename Q>
  void render(Q& q, float* out, long frames) {
    Cue c;
    while (q.pop(&c)) press(c);
    for (long f = 0; f < frames; f++) out[f] = 0;
    for (long from = 0; from < frames;) {
      const long n = std::min<long>(frames - from, render::BLOCK);
      for (auto& s : synths_) {
        s->render(mixed_.data(), n);
        for (long f = 0; f < n; f++) out[from + f] += mixed_[static_cast<size_t>(f)];
      }
      from += n;
    }
    position_ += frames;
    // (what a piece playing for hours lets go: once a second of audio)
    if (position_ / static_cast<long>(rate_) != (position_ - frames) / static_cast<long>(rate_))
      for (auto& s : synths_) s->forget();
  }

  long position() const { return position_; }
  size_t pressed() const { return pressed_; }
  size_t late() const { return late_; }
  size_t sounding() const {
    size_t n = 0;
    for (const auto& s : synths_) n += s->sounding();
    return n;
  }
  const std::string& error() const { return error_; }

 private:
  double rate_ = 48000;
  const std::vector<std::string>* keys_ = nullptr;
  long position_ = 0;
  size_t pressed_ = 0, late_ = 0;
  std::vector<std::unique_ptr<render::Synth>> synths_;
  std::map<std::string, std::string> places_;
  std::vector<float> mixed_;
  std::string error_;
};

}  // namespace mc::cells::live
