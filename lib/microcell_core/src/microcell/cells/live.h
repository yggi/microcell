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
// The stage plays a synth for each voice the piece sounds, summed: the left channel alone, or both where it is begun
// stereo (cells' renderer's two, each voice's notes panned by their gains, its echo and reverb a side each); a voice
// sent only to a MIDI card sounds too, as cells sounds it. A note on a MIDI card's entries (map=midi, decision 019) goes out
// there too, as MIDI messages at their frames: the key nearest its pitch (a kit's member, its drum note), its velocity
// and bend as cells' midi.ts makes them, its off at its end. A piece with no MIDI card sends no MIDI here: where its
// notes go is the host's routing, not the piece's.
//
// Written from yggi/cells src/engine/render.ts (createRenderer: add, the card's master) and midi.ts (noteOf, bendValue,
// velocityOf, router, midiNote) @ v0.38.0; cells is MIT.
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
constexpr int MOST_SENDS = 4;   // the MIDI cards' entries a cue is sent to
constexpr uint16_t NO_VOICE = 0xffff;  // a cue sent to MIDI alone
constexpr uint16_t BEND_CENTRE = 8192;
constexpr int MARKS = 10;  // a cue's marks (a note's bends, points or levels): in the bytes of its parameters

// What a note is as MIDI (cells' midi.ts midiNote), on one entry of a MIDI card: its key (a kit member's drum note),
// how hard it is struck, and the bend for the cents its frequency is off that key on a synth bending 2 semitones.
struct Send {
  uint8_t port = 1, channel = 1, note = 0, velocity = 1;
  uint16_t bend = BEND_CENTRE;
};

// A MIDI message out, at a frame of the stage's: a note on or off, or a pitch bend; `port` the MIDI card's output slot.
struct Message {
  long frame = 0;
  uint8_t port = 1, size = 3;
  uint8_t data[3] = {0, 0, 0};
};

// A frequency as the MIDI key nearest it from A4 (note 69), and the cents above it (midi.ts noteOf; JavaScript's
// Math.round, halves up).
inline int keyOf(double freq, double* cents) {
  const double n = 69 + 12 * std::log2(freq / 440);
  const double key = std::floor(n + 0.5);
  *cents = (n - key) * 100;
  return static_cast<int>(key);
}

// A note's velocity, 1 to 127 (midi.ts velocityOf): the square root of its level at its start times its gain there.
inline uint8_t velocityOf(double level, double gain) {
  const double amp = std::max(0.0, level * std::fabs(gain));
  const double v = std::floor(127 * std::sqrt(std::min(1.0, amp)) + 0.5);
  return static_cast<uint8_t>(std::max(1.0, std::min(127.0, std::isfinite(v) ? v : 1.0)));
}

// Cents of bend as 14 bits on a synth bending 2 semitones each way (midi.ts bendValue).
inline uint16_t bendOf(double cents) {
  if (std::fabs(cents) < 0.5 || !std::isfinite(cents)) return BEND_CENTRE;
  const double v = std::floor(BEND_CENTRE + (cents / 200) * BEND_CENTRE + 0.5);
  return static_cast<uint16_t>(std::max(0.0, std::min(16383.0, v)));
}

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
  };
  // A mark of a note's that moves under it (a bend, a point, a level): its time and its value.
  struct Mark {
    double at, value;
  };
  // (a note's parameters, or a cue of marks' marks: one or the other, in the same bytes)
  union Body {
    Param param[MOST_PARAMS];
    Mark mark[MARKS];
    Body() : param() {}
  } body;
  uint8_t sends = 0;  // its MIDI, an entry each
  Send send[MOST_SENDS];
  // A note's bends (a pitch sum's held terms moving under it) travel as cues of their own just before it, up to MARKS
  // a cue, each its time and its cents, `ramps` saying which it ramps to: a note keeps its size however often it bends.
  bool isBend = false;
  uint8_t marks = 0;    // a cue of marks': how many
  uint16_t ramps = 0;   // a cue of marks': a bit a mark, set where it ramps there
  uint16_t bends = 0;   // a note's: the bends before it
  // Its parameters moved by lines travel the same way, a key's points in cues of their own: its key's place in
  // Score::keys() in `voice`.
  bool isPoint = false;
  uint16_t points = 0;  // a note's: the points before it
  // Its level after its start (a level line stepping under it) the same way.
  bool isLevel = false;
  uint16_t levels = 0;  // a note's: the levels before it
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

// The card's master (render.ts: postgain= on the sound card, else 1, at the card's scale; a piece with no card plays on
// cells' built-in one). A piece's trim (its file's frontmatter, cells #1215) is the host's, multiplied in after.
inline double masterOf(const std::vector<Cell>& cells) {
  for (const Cell& c : cells)
    if (c.map == "sample") {
      const Value* g = c.param("postgain");
      return (g && g->isNumber ? g->number : 1) * render::CARD_SCALE;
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
        if (n.off) continue;  // (a line switched off: laid, not played, as cells' player mutes it)
        Cue c;
        if (!cue(n, &c)) continue;
        // (its marks, MARKS a cue: a held note's ramp is a mark every few ms)
        auto mark = [&](Cue& m, double at, double value, bool ramp) {
          if (m.marks == MARKS) pending_.push_back(m), m.marks = 0, m.ramps = 0;
          m.body.mark[m.marks] = {at, value};
          if (ramp) m.ramps = static_cast<uint16_t>(m.ramps | (1u << m.marks));
          m.marks++;
        };
        Cue bend;
        bend.isBend = true;
        for (const plan::Note::Bend& b : n.bends) mark(bend, b.at, b.cents, b.ramp);
        if (bend.marks) pending_.push_back(bend);
        for (const plan::PointParam& m : n.moves) {
          Cue point;
          point.isPoint = true;
          point.voice = static_cast<uint16_t>(std::find(keys_.begin(), keys_.end(), m.key) - keys_.begin());
          for (const plan::PointParam::Point& x : m.points) mark(point, x.at, x.value, x.ramp);
          if (point.marks) pending_.push_back(point);
        }
        Cue level;
        level.isLevel = true;
        for (const plan::Note::Level& x : n.levels) mark(level, x.at, x.level, x.ramp);
        if (level.marks) pending_.push_back(level);
        pending_.push_back(c);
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
    size_t points = 0;
    for (const plan::PointParam& m : n.moves) {
      if (std::find(keys_.begin(), keys_.end(), m.key) == keys_.end()) return ++dropped_, false;
      points += m.points.size();
    }
    if (n.params.size() > MOST_PARAMS || n.midi.size() > MOST_SENDS || n.bends.size() > 0xffff || n.levels.size() > 0xffff || points > 0xffff) return ++dropped_, false;
    c->voice = v == voices_.end() ? NO_VOICE : static_cast<uint16_t>(v - voices_.begin());
    // its MIDI (midi.ts router, midiNote): a kit's member as its drum note, unbent; else the key nearest its pitch
    c->sends = 0;
    for (const plan::Midi& m : n.midi) {
      Send& d = c->send[c->sends];
      double cents = 0;
      const int key = n.drum >= 0 ? n.drum : n.freq > 0 && std::isfinite(n.freq) ? keyOf(n.freq, &cents) : -1;
      if (key < 0 || key > 127) continue;  // (no key plays it)
      d.port = static_cast<uint8_t>(m.port);
      d.channel = static_cast<uint8_t>(m.channel);
      d.note = static_cast<uint8_t>(key);
      d.velocity = velocityOf(n.level, m.gain);
      d.bend = n.drum >= 0 ? BEND_CENTRE : bendOf(cents);
      c->sends++;
    }
    if (c->voice == NO_VOICE && !c->sends) return ++dropped_, false;
    c->at = n.at;
    c->dur = n.dur;
    c->held = n.held;
    c->freq = n.freq;
    c->gains[0] = n.gains[0];
    c->gains[1] = n.gains[1];
    c->level = n.level;
    c->hasEnv = n.hasEnv;
    c->env = {n.env.attack, n.env.decay, n.env.sustain, n.env.release};
    c->bends = static_cast<uint16_t>(n.bends.size());
    c->points = static_cast<uint16_t>(points);
    c->levels = static_cast<uint16_t>(n.levels.size());
    c->params = 0;
    for (const plan::EnvParam& p : n.params) {
      auto k = std::find(keys_.begin(), keys_.end(), p.key);
      if (k == keys_.end()) return ++dropped_, false;
      c->body.param[c->params++] = {static_cast<uint8_t>(k - keys_.begin()), p.from, p.peak, {p.env.attack, p.env.decay, p.env.sustain, p.env.release}};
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
  // `stereo`: each voice renders both channels (render with `outR`), at about twice the work of the left alone.
  bool begin(const std::vector<Cell>& cells, const std::vector<std::string>& names, const std::vector<std::string>* keys, double rate = 48000, bool stereo = false) {
    rate_ = rate;
    stereo_ = stereo;
    keys_ = keys;
    position_ = 0;
    pressed_ = late_ = 0;
    error_.clear();
    synths_.clear();
    laid_.clear(), owners_.clear(), bends_.clear(), bent_.clear(), pointed_.clear(), leveled_.clear(), ids_ = 0;
    const double master = masterOf(cells);
    places_ = drawkey::noisePlaces(cells);
    for (const std::string& name : names) {
      Press press;
      press.places(&places_);
      press.planned(true);  // (its moving parameters come with each cue)
      Pressed note;
      VoiceSpec spec;
      if (!press.press(cells, name, 0, &note, &spec)) return error_ = press.error(), false;
      auto s = std::make_unique<render::Synth>();
      if (!s->begin(spec, rate, master, stereo)) return error_ = "&" + name + ": the renderer refused its voice", false;
      synths_.push_back(std::move(s));
    }
    mixed_.assign(static_cast<size_t>(render::BLOCK), 0.f);
    mixedR_.assign(static_cast<size_t>(render::BLOCK), 0.f);
    return true;
  }

  // A cue as the queue brings it: a bend kept for the note it comes before, a note pressed.
  void take(const Cue& c) {
    for (uint8_t k = 0; k < c.marks; k++) {
      const Cue::Mark& m = c.body.mark[k];
      const bool ramp = (c.ramps >> k) & 1;
      if (c.isBend) bent_.push_back({m.at, m.value, ramp});
      else if (c.isPoint) pointed_.push_back({c.voice, {m.at, m.value, ramp}});
      else leveled_.push_back({m.at, m.value, ramp});
    }
    if (!c.isBend && !c.isPoint && !c.isLevel) press(c);
  }

  // A cue pressed on its voice's synth now, and its MIDI laid for its frames (its bends taken before it).
  void press(const Cue& c) {
    if (c.sends) lay(c);
    if (c.voice >= synths_.size()) return bent_.clear(), pointed_.clear(), leveled_.clear();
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
    // (its bends, arrived before it)
    const size_t from = bent_.size() >= c.bends ? bent_.size() - c.bends : 0;
    p.bends.assign(bent_.begin() + static_cast<long>(from), bent_.end());
    bent_.clear();
    // (its levels after its start, arrived before it)
    const size_t lfrom = leveled_.size() >= c.levels ? leveled_.size() - c.levels : 0;
    p.levels.assign(leveled_.begin() + static_cast<long>(lfrom), leveled_.end());
    leveled_.clear();
    for (uint8_t k = 0; k < c.params; k++) {
      Track t;
      t.kind = Track::Env;
      t.from = c.body.param[k].from;
      t.peak = c.body.param[k].peak;
      t.env = c.body.param[k].env;
      p.params.emplace_back((*keys_)[c.body.param[k].key], std::move(t));
    }
    // (its parameters moved by lines, their points arrived before it, a key's together)
    const size_t first = pointed_.size() >= c.points ? pointed_.size() - c.points : 0;
    for (size_t k = first; k < pointed_.size(); k++) {
      if (k == first || pointed_[k].first != pointed_[k - 1].first) {
        Track t;
        t.kind = Track::Points;
        p.params.emplace_back((*keys_)[pointed_[k].first], std::move(t));
      }
      p.params.back().second.points.push_back(pointed_[k].second);
    }
    pointed_.clear();
    if (std::ceil(c.at * rate_ - render::NOTE_SLACK) < static_cast<double>(position_)) late_++;
    pressed_++;
    synths_[c.voice]->press(p);
  }

  // The next `frames` frames: every cue that has arrived pressed, then each voice rendered and summed into `out`; the
  // MIDI messages that fall in them handed to `midi(const Message&)`, in order, each with its frame.
  template <typename Q>
  void render(Q& q, float* out, long frames) {
    render(q, out, frames, [](const Message&) {});
  }
  template <typename Q, typename Midi>
  void render(Q& q, float* out, long frames, Midi&& midi) {
    render(q, out, nullptr, frames, midi);
  }
  // The same, both channels: the left to `out`, the right to `outR` (begun stereo; else `outR` is left as it is).
  template <typename Q, typename Midi>
  void render(Q& q, float* out, float* outR, long frames, Midi&& midi) {
    if (!stereo_) outR = nullptr;
    Cue c;
    while (q.pop(&c)) take(c);
    send(position_ + frames, midi);
    for (long f = 0; f < frames; f++) out[f] = 0;
    if (outR)
      for (long f = 0; f < frames; f++) outR[f] = 0;
    for (long from = 0; from < frames;) {
      const long n = std::min<long>(frames - from, render::BLOCK);
      for (auto& s : synths_) {
        s->render(mixed_.data(), outR ? mixedR_.data() : nullptr, n);
        for (long f = 0; f < n; f++) out[from + f] += mixed_[static_cast<size_t>(f)];
        if (outR)
          for (long f = 0; f < n; f++) outR[from + f] += mixedR_[static_cast<size_t>(f)];
      }
      from += n;
    }
    position_ += frames;
    // (what a piece playing for hours lets go: once a second of audio)
    if (position_ / static_cast<long>(rate_) != (position_ - frames) / static_cast<long>(rate_))
      for (auto& s : synths_) s->forget();
  }

  // Every key still held let go now (a note off each), as a host stops: `midi` as render's.
  template <typename Midi>
  void silence(Midi&& midi) {
    for (const Owner& o : owners_) midi(noteOff(position_, o.port, o.channel, o.note));
    owners_.clear();
    laid_.clear();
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
  // ---- MIDI: each note's on and off at their frames; a key struck again while it sounds is let go first, and the
  // earlier note's own off then sends nothing; a bend sent where its channel's last differs
  struct Laid {
    long frame;
    uint8_t kind;  // 0 off, 1 on, 2 a bend (in that order at one frame)
    uint32_t id;
    Send send;
  };
  struct Owner {
    uint8_t port, channel, note;
    uint32_t id;
  };

  void lay(const Cue& c) {
    const long on = std::max(position_, static_cast<long>(std::ceil(c.at * rate_ - render::NOTE_SLACK)));
    for (uint8_t k = 0; k < c.sends; k++) {
      const uint32_t id = ++ids_;
      insert({on, 1, id, c.send[k]});
      // (its bends while it sounds, each a change from the one before, as midi.ts midiNote sends them; a drum unbent)
      if (c.bends && bent_.size() >= c.bends) {
        double cents = 0;
        keyOf(c.freq, &cents);
        const double off = std::fabs(cents) < 0.5 ? 0 : cents;
        const double end = c.at + std::max(0.0, c.dur);
        uint16_t last = bendOf(off);
        for (size_t b = bent_.size() - c.bends; b < bent_.size(); b++) {
          if (bent_[b].at >= end) break;
          const uint16_t v = bendOf(off + bent_[b].cents);
          if (v == last) continue;
          last = v;
          Send bend = c.send[k];
          bend.bend = v;
          insert({std::max(on, static_cast<long>(std::ceil(std::max(c.at, bent_[b].at) * rate_ - render::NOTE_SLACK))), 2, id, bend});
        }
      }
      // (a drone is held until the stage is silenced)
      if (!c.held) insert({std::max(on + 1, static_cast<long>(std::ceil((c.at + std::max(0.0, c.dur)) * rate_ - render::NOTE_SLACK))), 0, id, c.send[k]});
    }
  }
  void insert(const Laid& l) {
    auto it = std::upper_bound(laid_.begin(), laid_.end(), l, [](const Laid& a, const Laid& b) { return a.frame < b.frame || (a.frame == b.frame && a.kind < b.kind); });
    laid_.insert(it, l);
  }
  static Message noteOff(long frame, uint8_t port, uint8_t channel, uint8_t note) {
    Message m;
    m.frame = frame, m.port = port;
    m.data[0] = static_cast<uint8_t>(0x80 | ((channel - 1) & 15)), m.data[1] = note, m.data[2] = 0;
    return m;
  }
  template <typename Midi>
  void send(long until, Midi& midi) {
    size_t k = 0;
    for (; k < laid_.size() && laid_[k].frame < until; k++) {
      const Laid& l = laid_[k];
      const Send& s = l.send;
      auto owner = std::find_if(owners_.begin(), owners_.end(), [&](const Owner& o) { return o.port == s.port && o.channel == s.channel && o.note == s.note; });
      if (l.kind == 0) {
        if (owner != owners_.end() && owner->id == l.id) {
          midi(noteOff(l.frame, s.port, s.channel, s.note));
          owners_.erase(owner);
        }
        continue;
      }
      if (l.kind == 2) {
        // a bend while its note sounds (not once another took its key)
        if (owner != owners_.end() && owner->id == l.id) bendTo(l.frame, s, midi);
        continue;
      }
      if (owner != owners_.end()) {
        midi(noteOff(l.frame, s.port, s.channel, s.note));
        owners_.erase(owner);
      }
      bendTo(l.frame, s, midi);
      Message m;
      m.frame = l.frame, m.port = s.port;
      m.data[0] = static_cast<uint8_t>(0x90 | ((s.channel - 1) & 15)), m.data[1] = s.note, m.data[2] = s.velocity;
      midi(m);
      owners_.push_back({s.port, s.channel, s.note, l.id});
    }
    laid_.erase(laid_.begin(), laid_.begin() + static_cast<long>(k));
  }

  // Its channel's bend moved to the send's, where it isn't there already.
  template <typename Midi>
  void bendTo(long frame, const Send& s, Midi& midi) {
    const int ch = (s.port << 4) | ((s.channel - 1) & 15);
    auto b = std::find_if(bends_.begin(), bends_.end(), [&](const std::pair<int, uint16_t>& x) { return x.first == ch; });
    const uint16_t was = b == bends_.end() ? BEND_CENTRE : b->second;
    if (s.bend == was) return;
    Message m;
    m.frame = frame, m.port = s.port;
    m.data[0] = static_cast<uint8_t>(0xe0 | ((s.channel - 1) & 15)), m.data[1] = s.bend & 0x7f, m.data[2] = (s.bend >> 7) & 0x7f;
    midi(m);
    if (b == bends_.end()) bends_.emplace_back(ch, s.bend);
    else b->second = s.bend;
  }

  std::vector<Laid> laid_;
  std::vector<Owner> owners_;
  std::vector<Pressed::Bend> bent_;  // the bends of the note the queue brings next
  std::vector<std::pair<uint16_t, Track::Point>> pointed_;
  std::vector<Pressed::Level> leveled_;  // the levels of the note the queue brings next  // the points of its moving parameters, by key
  std::vector<std::pair<int, uint16_t>> bends_;
  uint32_t ids_ = 0;

  double rate_ = 48000;
  const std::vector<std::string>* keys_ = nullptr;
  long position_ = 0;
  size_t pressed_ = 0, late_ = 0;
  std::vector<std::unique_ptr<render::Synth>> synths_;
  std::map<std::string, std::string> places_;
  std::vector<float> mixed_, mixedR_;
  bool stereo_ = false;
  std::string error_;
};

}  // namespace mc::cells::live
