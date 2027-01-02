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
#include "resonator.h"
#include "tape.h"

namespace mc::cells::live {

constexpr long WINDOW = 2048;  // frames a window (#63)
constexpr int MOST_PARAMS = 3;  // a cue's moving parameters, each an envelope (plan.h EnvParam)
constexpr int MOST_SENDS = 4;   // the MIDI cards' entries a cue is sent to
constexpr int MOST_CONTROLS = 3;  // the controllers a cue's voice sends with it (cc74=, a processor's locks)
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
  bool lasting = false;  // a note of a line stepped by the keys held: let go where a load takes over (Score::hold)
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
  // the controllers its voice sends with it, each's number and value (0 to 127), where it starts
  uint8_t controls = 0;
  struct Control {
    uint8_t controller, value;
  } control[MOST_CONTROLS];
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
  // A lasting note let go where a load takes over: its voice in `voice`, its pitch in `freq`, its time in `at`.
  bool isRelease = false;
  // A sound tape's speeds (schedule.ts tapeSpeeds): its place in Score::tapes() in `voice`, each mark a time and a speed.
  bool isSpeed = false;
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

constexpr size_t MAX_HELD = 16;  // the most keys a load holds: past it, the lowest (heldnotes.ts MAX_HELD)

// Core 0's side: the planner, laying a window ahead of the renderer.
class Score {
 public:
  // The piece (a parsed core, copied). False and `error()` where the planner refuses it.
  bool begin(const std::vector<Cell>& cells, double rate = 48000) { return start(cells, rate, nullptr); }
  // A processor begun over the keys held now (`hold`'s): the piece laid with them written in, as a host loads it first.
  bool begin(const std::vector<Cell>& cells, const std::vector<int>& keys, const std::vector<int>& velocities, const std::string& into = "in", double rate = 48000) {
    Held h{&keys, &velocities, &into};
    return start(cells, rate, &h);
  }

 private:
  bool still_ = false;  // (begun over no keys)
  struct Held {
    const std::vector<int>* keys;
    const std::vector<int>* velocities;
    const std::string* into;
  };
  bool start(const std::vector<Cell>& cells, double rate, const Held* held) {
    rate_ = rate;
    next_ = 0;
    pending_.clear();
    voices_.clear();
    keys_.clear();
    laid_ = dropped_ = unkeyed_ = 0;
    error_.clear();
    base_ = cells;
    waiting_.reset();
    piece_ = std::make_unique<Piece>();
    piece_->cells = cells;
    keysWaiting_.reset();
    into_ = held ? *held->into : "";
    still_ = held && held->keys->empty();
    if (held && !heldInto(*held->keys, *held->velocities, into_, piece_->cells)) return false;
    if (!layHeld(*piece_, into_)) return error_ = piece_->planner.error(), false;
    voices_ = piece_->planner.heardVoices();
    // (every key a cue can move, known before the first cue: the stage reads this list on the other core; a voice's
    // own and what it takes from the instruments it plays through, instruments.h)
    for (const std::string& v : voices_)
      for (const Cell& c : cells)
        if (c.name == v.substr(0, v.find('*')))
          for (const auto& [key, pc] : instruments::asPlayed(cells, c).paramCells)
            if (std::find(keys_.begin(), keys_.end(), key) == keys_.end()) keys_.push_back(key);
    return true;
  }


 public:
  // The keys a player holds now (decision 128, heldnotes.ts withHeldNotes): the piece begun, its cell `into` written as
  // the chord of them in the order struck (semitones from C4; a rest where none is held) and `<into>Level` as the
  // loudest velocity on MIDI's square law, laid and swapped in at the first window at or after `at` (seconds), as cells'
  // live player loads a text there: its lasting notes then struck, held on where the piece before sounds them and they
  // tie, and the piece before's let go (takeover.ts). A later hold replaces one still waiting. The keys alone are
  // written anew where nothing else of the piece was laid from them, at the takeover; else the piece is laid again here.
  // False and `error()` where the planner refuses the piece so held (the one playing plays on); one refused at the
  // takeover plays on too, `error()` saying why.
  bool hold(const std::vector<int>& keys, const std::vector<int>& velocities, double at, const std::string& into = "in") {
    if (into == into_ && rekeys()) {
      auto next = std::make_unique<std::vector<Cell>>();
      if (!heldInto(keys, velocities, into, *next)) return false;
      keysWaiting_ = std::move(next);
      waiting_.reset();
    } else {
      auto next = std::make_unique<Piece>();
      next->cells = base_;
      if (!heldInto(keys, velocities, into, next->cells)) return false;
      if (!layHeld(*next, into)) return error_ = next->planner.error(), false;
      waiting_ = std::move(next);
      keysWaiting_.reset();
      intoNext_ = into;
    }
    swapAt_ = std::max(next_, static_cast<long>(std::ceil(at * rate_ / WINDOW - 1e-9)));
    return true;
  }

  // The piece from window `window` on over these keys, whatever was laid before, and the first laid again if it was: what
  // waited here is dropped, and a caller drops what it was given. For a player that wants new keys heard at once and
  // lets go itself of what sounds (processor.h); a note that lasts isn't struck there, as `hold` would. False and
  // `error()` where the piece so held is refused, or can't take keys in place: it plays on as it was.
  bool jump(const std::vector<int>& keys, const std::vector<int>& velocities, long window) {
    if (!rekeys()) return error_ = "its keys can't be changed in place", false;
    std::vector<Cell> next;
    if (!heldInto(keys, velocities, into_, next) || !writeKeys(std::move(next))) return false;
    waiting_.reset(), keysWaiting_.reset();
    pending_.clear();
    next_ = std::max(0L, window);
    piece_->planner.strike(into_, static_cast<double>(next_ * WINDOW) / rate_);
    return true;
  }

  // What the planner finds out as it first lays a note, found out now, where there is time, and not in the first window
  // that is due: the first notes of the piece laid and dropped, over a key where none is held. Before the first fill().
  void warm() {
    if (!piece_ || next_) return;
    const bool still = still_ && rekeys();
    if (still) jump({60}, {100}, 0);
    for (long w = 0; w < 8; ++w)
      if (!piece_->planner.between(static_cast<double>(w * WINDOW) / rate_, static_cast<double>((w + 1) * WINDOW) / rate_).empty()) break;
    if (still) jump({}, {}, 0);
  }

  // Nothing laid before window `window`: a caller that joins it there
  void skip(long window) { next_ = std::max(next_, window); }

  // (plan.h lapSeconds)
  double lapSeconds() const { return piece_ ? piece_->planner.lapSeconds() : 0; }
  // Are the keys held written anew in place (nothing else of the piece was laid from them).
  bool rekeys() const { return !relays && piece_ && piece_->planner.rekeys(); }
  bool relays = false;  // lay the whole piece again at every hold (what a test holds the keys written anew against)

  // Each window the renderer, at frame `position`, will reach before the next one is laid: the window it is in and the
  // one after. Cues the queue has no room for wait here for the next call. Returns the cues pushed.
  template <typename Q>
  size_t fill(Q& q, long position) {
    size_t pushed = flush(q);
    while (pending_.empty() && next_ * WINDOW <= position + WINDOW) {
      const double from = static_cast<double>(next_ * WINDOW) / rate_, to = static_cast<double>((next_ + 1) * WINDOW) / rate_;
      if ((waiting_ || keysWaiting_) && next_ >= swapAt_) takeover(from);
      next_++;
      auto notes = piece_->planner.between(from, to);
      // (in the order cells' renderer adds them: by time, then voice, pitch and length)
      std::sort(notes.begin(), notes.end(), [](const plan::Note& a, const plan::Note& b) {
        if (a.at != b.at) return a.at < b.at;
        if (a.voice != b.voice) return a.voice < b.voice;
        if (a.freq != b.freq) return a.freq < b.freq;
        return a.dur < b.dur;
      });
      // (its marks, MARKS a cue: a held note's ramp is a mark every few ms)
      auto mark = [&](Cue& m, double at, double value, bool ramp) {
        if (m.marks == MARKS) pending_.push_back(m), m.marks = 0, m.ramps = 0;
        m.body.mark[m.marks] = {at, value};
        if (ramp) m.ramps = static_cast<uint16_t>(m.ramps | (1u << m.marks));
        m.marks++;
      };
      // (the sound tapes' speeds over it, sampled a hair past its end, before its notes: schedule.ts windowAt)
      {
        std::vector<Cue> speeds(piece_->planner.tapes().size());
        for (size_t k = 0; k < speeds.size(); k++) speeds[k].isSpeed = true, speeds[k].voice = static_cast<uint16_t>(k);
        piece_->planner.tapeSpeeds(from, to + 1e-9, [&](size_t k, double at, double speed) { mark(speeds[k], at, speed, false); });
        for (const Cue& sp : speeds)
          if (sp.marks) pending_.push_back(sp);
      }
      for (const plan::Note& n : notes) {
        if (n.off) continue;  // (a line switched off: laid, not played, as cells' player mutes it)
        Cue c;
        if (!cue(n, &c)) continue;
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
  // The piece's sound tapes, in the order of their speeds' cues (the stage plays them: Stage::begin).
  const std::vector<TapeSpec>& tapes() const {
    static const std::vector<TapeSpec> none;
    return piece_ ? piece_->planner.tapes() : none;
  }
  // The piece's resonators (the stage plays them: Stage::begin).
  const std::vector<BodySpec>& bodies() const {
    static const std::vector<BodySpec> none;
    return piece_ ? piece_->planner.bodies() : none;
  }
  // The keys of the cues' moving parameters, fixed once begun.
  const std::vector<std::string>& keys() const { return keys_; }
  // Notes laid so far; notes dropped (a voice not played, more moving parameters than a cue holds).
  size_t laid() const { return laid_; }
  size_t dropped() const { return dropped_; }
  // Of those, notes moving a parameter no key was known for when it began (a slip of the score's, never meant).
  size_t unkeyed() const { return unkeyed_; }
  // The first form a window met that the planner doesn't lay (its notes there left out); empty where none.
  const std::string& unlaid() const { return piece_ ? piece_->planner.unlaid() : error_; }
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
    auto v = std::find(voices_.begin(), voices_.end(), n.player());
    size_t points = 0;
    for (const plan::PointParam& m : n.moves) {
      if (std::find(keys_.begin(), keys_.end(), m.key) == keys_.end()) return ++dropped_, ++unkeyed_, false;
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
    c->controls = 0;
    for (const plan::Note::Control& k : n.controls)
      if (c->controls < MOST_CONTROLS && k.controller >= 0 && k.controller < 128)
        c->control[c->controls++] = {static_cast<uint8_t>(k.controller), static_cast<uint8_t>(std::lround(127 * std::min(1.0, std::max(0.0, k.share))))};
    c->at = n.at;
    c->dur = n.dur;
    c->held = n.held;
    c->lasting = n.lasting;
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
      if (k == keys_.end()) return ++dropped_, ++unkeyed_, false;
      c->body.param[c->params++] = {static_cast<uint8_t>(k - keys_.begin()), p.from, p.peak, {p.env.attack, p.env.decay, p.env.sustain, p.env.release}};
    }
    return true;
  }

  // `cells` with the keys written into `into` and `<into>Level` (withHeldNotes): in place of their own, or added.
  bool heldInto(const std::vector<int>& keys, const std::vector<int>& velocities, const std::string& into, std::vector<Cell>& cells) {
    std::vector<int> held;
    for (int k : keys) {
      if (k < 0 || k > 127) return error_ = "a held key is a MIDI key, 0 to 127", false;
      if (std::find(held.begin(), held.end(), k) == held.end()) held.push_back(k);
    }
    if (held.size() > MAX_HELD) {
      std::vector<int> low = held;
      std::sort(low.begin(), low.end());
      low.resize(MAX_HELD);
      held.erase(std::remove_if(held.begin(), held.end(), [&](int k) { return std::find(low.begin(), low.end(), k) == low.end(); }), held.end());
    }
    int loudest = 0;
    for (int v : velocities) loudest = std::max(loudest, std::min(127, std::max(0, v)));
    // (the lines withHeldNotes writes: in place of the cell's own, or added at the end)
    Cell line;
    line.name = into;
    line.blank = false;
    Atom a;
    if (held.empty()) a.kind = Atom::Rest;
    else {
      a.kind = Atom::Chord;
      for (int k : held) a.notes.push_back(k - 60), a.alters.push_back(0), a.pitchedNotes.push_back(false);
    }
    line.braid.push_back(a);
    Cell level;
    level.name = into + "Level";
    level.map = "amp";
    level.blank = false;
    Atom l;
    l.value = std::strtod(toFixed(std::pow(loudest / 127.0, 2), 2).c_str(), nullptr);
    level.braid.push_back(l);
    cells.reserve(cells.size() + 2);  // (3 KB each)
    for (Cell* c : {&line, &level}) {
      auto it = std::find_if(cells.begin(), cells.end(), [&](const Cell& x) { return x.name == c->name; });
      if (it != cells.end()) *it = std::move(*c);
      else cells.push_back(std::move(*c));
    }
    return true;
  }

  // The keys' two cells written over the piece's own, in place: the planner points into these. False where the piece so
  // held is refused, and it is as it was.
  bool writeKeys(std::vector<Cell>&& next) {
    std::vector<std::pair<Cell*, Cell>> before;
    before.reserve(next.size());
    for (Cell& c : next) {
      Cell* const at = cellOf(c.name);
      before.emplace_back(at, std::move(*at));
      *at = std::move(c);
    }
    if (piece_->planner.rekey()) return true;
    error_ = piece_->planner.error();
    for (auto& [at, was] : before) *at = std::move(was);
    piece_->planner.rekey();
    return false;
  }

  // The piece waiting at `T` (seconds) takes over (takeover.ts): the lasting notes under way in the one playing let go,
  // the new one's struck there, a tone both sound that the new one ties held on.
  void takeover(double T) {
    const std::vector<plan::Note> was = piece_->planner.lastingAt(T);
    if (waiting_) piece_ = std::move(waiting_), into_ = intoNext_;
    else {
      writeKeys(std::move(*keysWaiting_));  // (refused: the old ones play on)
      keysWaiting_.reset();
    }
    plan::Planner& planner = piece_->planner;
    // (its lines under `lead` led from the chord the heard piece sounds there: takeover.ts, one output's)
    if (!was.empty()) {
      std::vector<double> notes;
      for (const plan::Note& w : was) notes.push_back(69 + 12 * std::log2(w.freq / 440));
      planner.lead(T, notes);
    }
    std::vector<plan::Note> now = planner.lastingAt(T);
    std::vector<bool> kept(was.size(), false);
    auto same = [](const plan::Note& a, const plan::Note& b) { return a.player() == b.player() && std::fabs(1200 * std::log2(a.freq / b.freq)) < 1; };
    for (plan::Note& n : now) {
      size_t k = 0;
      while (k < was.size() && !(n.ties && !kept[k] && same(was[k], n))) k++;
      if (k < was.size()) {
        kept[k] = true;
        continue;
      }
      // (struck where it takes over, its end where it was: render.ts struckAt)
      n.dur = n.at + n.dur - T;
      n.at = T;
      Cue c;
      if (cue(n, &c)) pending_.push_back(c);
    }
    for (size_t k = 0; k < was.size(); k++) {
      if (kept[k]) continue;
      auto v = std::find(voices_.begin(), voices_.end(), was[k].player());
      Cue go;
      go.isRelease = true;
      go.voice = v == voices_.end() ? NO_VOICE : static_cast<uint16_t>(v - voices_.begin());
      go.freq = was[k].freq;
      go.at = T;
      pending_.push_back(go);
    }
    // (the keys' harmony struck anew there: a figure over it starts again, #1222)
    planner.strike(into_, T);
  }

  struct Piece {
    std::vector<Cell> cells;
    plan::Planner planner;
  };
  static bool layHeld(Piece& p, const std::string& into) { return into.empty() ? p.planner.lay(p.cells) : p.planner.lay(p.cells, into, into + "Level"); }
  Cell* cellOf(const std::string& name) {
    return &*std::find_if(piece_->cells.begin(), piece_->cells.end(), [&](const Cell& c) { return c.name == name; });
  }
  std::vector<Cell> base_;                  // the piece as begun: what a hold writes the keys into
  std::unique_ptr<Piece> piece_, waiting_;  // (each its cells beside the planner that points into them)
  long swapAt_ = 0;
  std::unique_ptr<std::vector<Cell>> keysWaiting_;  // (or the two cells the piece's keys are written anew from)
  std::string into_, intoNext_;  // the cell the piece holds its keys into; the waiting one's
  double rate_ = 48000;
  long next_ = 0;  // the next window to lay
  std::vector<Cue> pending_;
  std::vector<std::string> voices_, keys_;
  size_t laid_ = 0, dropped_ = 0, unkeyed_ = 0;
  std::string error_;
};

// Core 1's side: a synth for each voice, pressed as cues arrive.
class Stage {
 public:
  // The voices `names` of the piece (a parsed core), each on a synth of its own at `rate`. `keys`: the score's keys of
  // moving parameters, read when a cue is pressed (the score's own, fixed once it has begun). False and `error()` where
  // a voice can't be rendered.
  // `stereo`: each voice renders both channels (render with `outR`), at about twice the work of the left alone.
  // `tapes`: the score's sound tapes (Score::tapes()), played here; a piece with one and none given is refused.
  // `bodies`: the score's resonators (Score::bodies()), played here; a piece with one and none given is refused.
  bool begin(const std::vector<Cell>& cells, const std::vector<std::string>& names, const std::vector<std::string>* keys, double rate = 48000, bool stereo = false,
             const std::vector<TapeSpec>* tapes = nullptr, const std::vector<BodySpec>* bodies = nullptr) {
    rate_ = rate;
    tapes_.clear(), records_.clear(), returns_.clear();
    resonators_.clear(), resOf_.clear(), resGains_.clear(), links_.clear(), drives_.clear(), resHeads_.clear();
    stereo_ = stereo;
    keys_ = keys;
    position_ = 0;
    pressed_ = late_ = 0;
    error_.clear();
    synths_.clear();
    laid_.clear(), owners_.clear(), bends_.clear(), bent_.clear(), pointed_.clear(), leveled_.clear(), lasting_.clear(), ids_ = 0;
    const double master = masterOf(cells);
    places_ = drawkey::noisePlaces(cells);
    // (a resonator's voice strikes it: no synth of its own)
    resOf_.assign(names.size(), -1);
    if (bodies)
      for (const BodySpec& b : *bodies) {
        resonators_.push_back(std::make_unique<render::Resonator>(b, rate));
        resGains_.push_back({b.gains[0], b.gains[1]});
        auto v = std::find(names.begin(), names.end(), b.name);
        if (v != names.end()) resOf_[static_cast<size_t>(v - names.begin())] = static_cast<int>(resonators_.size() - 1);
      }
    else
      for (const Cell& c : cells)
        if (c.param("body") && !c.param("body")->isNumber && std::find(names.begin(), names.end(), c.name) != names.end())
          return error_ = "&" + c.name + ": a resonator, and no bodies given to play it", false;
    for (size_t j = 0; j < names.size(); j++) {
      const std::string& name = names[j];
      if (resOf_[j] >= 0) {
        synths_.push_back(nullptr);
        continue;
      }
      // (two voices multiplied, `a*b`, decision 156: the second what the first's notes are multiplied by)
      const size_t star = name.find('*');
      VoiceSpec spec, by;
      if (!specOf(cells, name.substr(0, star), &spec) || (star != std::string::npos && !specOf(cells, name.substr(star + 1), &by))) return false;
      auto s = std::make_unique<render::Synth>();
      if (!s->begin(spec, rate, master, stereo)) return error_ = "&" + name + ": the renderer refused its voice", false;
      if (star != std::string::npos) s->multiply(by);
      synths_.push_back(std::move(s));
    }
    mixed_.assign(static_cast<size_t>(render::BLOCK), 0.f);
    mixedR_.assign(static_cast<size_t>(render::BLOCK), 0.f);
    // the sound tapes: written by the voices that record onto them, read back to the card by their heads
    if (!tapes)
      for (const Cell& c : cells)
        if (const Value* w = c.param("write"))
          for (const Cell& m : cells)
            if (m.name == w->text && !m.braid.empty() && m.braid[0].kind == Atom::Mix) return error_ = "&" + c.name + ": a sound tape, and no tapes given to play it", false;
    records_.resize(names.size());
    if (tapes) {
      render::Noise pink;
      for (const TapeSpec& t : *tapes)
        if (t.hiss > 0) pink = render::noise(1, rate);
      for (const TapeSpec& t : *tapes) {
        tapes_.push_back(std::make_unique<render::SoundTape>(t, rate, render::BLOCK, pink));
        const size_t k = tapes_.size() - 1;
        for (const TapeSpec::Record& r : t.records) {
          auto v = std::find(names.begin(), names.end(), r.voice);
          if (v == names.end()) return error_ = "&" + r.voice + ": records onto &" + t.name + " and isn't played", false;
          records_[static_cast<size_t>(v - names.begin())].push_back({k, r.gain});
        }
        for (const TapeSpec::Return& r : t.returns) {
          size_t h = 0;
          while (h < t.heads.size() && t.heads[h].name != r.head) h++;
          if (h == t.heads.size()) return error_ = "&" + r.head + ": no head of &" + t.name, false;
          returns_.push_back({k, h, {r.gains[0], r.gains[1]}});
        }
      }
    }
    // what drives each resonator (render.ts resonatorWiring): voices' sound, read heads, the resonators coupled to it
    drives_.resize(names.size());
    if (bodies)
      for (size_t r = 0; r < bodies->size(); r++) {
        const BodySpec& b = (*bodies)[r];
        for (const BodySpec::Drive& d : b.drives) {
          auto v = std::find(names.begin(), names.end(), d.voice);
          if (v == names.end() || resOf_[static_cast<size_t>(v - names.begin())] >= 0) return error_ = "&" + d.voice + ": drives &" + b.name + " and isn't played", false;
          drives_[static_cast<size_t>(v - names.begin())].push_back({r, d.gain});
        }
        for (const BodySpec::Head& h : b.heads) {
          size_t t = 0;
          while (t < tapes_.size() && tapes_[t]->name() != h.tape) t++;
          if (t == tapes_.size()) return error_ = "&" + h.head + ": drives &" + b.name + " from a tape not played", false;
          size_t k = 0;
          while (k < tapes_[t]->heads.size() && tapes_[t]->heads[k].name != h.head) k++;
          if (k == tapes_[t]->heads.size()) return error_ = "&" + h.head + ": no head of &" + h.tape, false;
          resHeads_.push_back({t, k, r, h.gain * render::DRIVE});
        }
        for (const BodySpec::Couple& c : b.couples) {
          size_t o = 0;
          while (o < bodies->size() && (*bodies)[o].name != c.to) o++;
          if (o == bodies->size()) return error_ = "&" + b.name + ": coupled to &" + c.to + ", no resonator", false;
          links_.push_back({r, o, c.k});
        }
      }
    // (what a resonator records onto its tapes: its sound to the card, at its gain in the mix written)
    resRecords_.assign(resonators_.size(), {});
    for (size_t j = 0; j < names.size(); j++)
      if (resOf_[j] >= 0) resRecords_[static_cast<size_t>(resOf_[j])] = records_[j];
    for (const auto& d : drives_)
      if (!d.empty()) driven_.assign(resonators_.size() * static_cast<size_t>(render::BLOCK), 0.0);
    master_ = master;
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
    if (c.isSpeed) {
      if (c.voice < tapes_.size())
        for (uint8_t k = 0; k < c.marks; k++) tapes_[c.voice]->speed(c.body.mark[k].at, c.body.mark[k].value);
      return;
    }
    if (c.isRelease) release(c);
    else if (!c.isBend && !c.isPoint && !c.isLevel) press(c);
  }

  // A voice of the piece as its synth plays it.
  bool specOf(const std::vector<Cell>& cells, const std::string& name, VoiceSpec* spec) {
    Press press;
    press.places(&places_);
    press.planned(true);  // (its moving parameters come with each cue)
    Pressed note;
    wave::Points drawn;  // (a wave drawn by hand, with brackets or choices in it)
    for (const Cell& c : cells)
      if (wave::Points p; c.name == name && !c.param("s") && !wave::pointsOf(c, &p) && plan::Planner::waveOf(cells, c, &drawn)) press.drawnAs(&drawn);
    if (!press.press(cells, name, 0, &note, spec)) return error_ = press.error(), false;
    return true;
  }

  // A cue pressed on its voice's synth now, and its MIDI laid for its frames (its bends taken before it).
  void press(const Cue& c) {
    const uint32_t firstId = ids_ + 1;
    if (c.sends) lay(c);
    // (a lasting note, kept to be let go where a load takes over)
    Lasting kept{c.voice, c.freq, 0, firstId, ids_};
    if (c.lasting) lasting_.push_back(kept);
    if (c.voice >= synths_.size()) return bent_.clear(), pointed_.clear(), leveled_.clear();
    if (resOf_[c.voice] >= 0) {
      // (a resonator's note strikes the exciter nearest its pitch, at its middle, whatever its level: render.ts)
      bent_.clear(), pointed_.clear(), leveled_.clear();
      const double frame = std::ceil(c.at * rate_ - render::NOTE_SLACK);
      if (frame < static_cast<double>(position_)) return void(late_++);
      pressed_++;
      render::Resonator& r = *resonators_[static_cast<size_t>(resOf_[c.voice])];
      r.strike(static_cast<long>(frame), r.nearest(c.freq), 0.5);
      return;
    }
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
    const int key = synths_[c.voice]->press(p);
    if (c.lasting) lasting_.back().key = key;
  }

  // A lasting note let go where a load takes over: the first held on its voice within a cent of its pitch, its sound
  // and its MIDI.
  void release(const Cue& c) {
    auto it = std::find_if(lasting_.begin(), lasting_.end(), [&](const Lasting& l) { return l.voice == c.voice && std::fabs(1200 * std::log2(l.freq / c.freq)) < 1; });
    if (it == lasting_.end()) return;
    if (it->key && c.voice < synths_.size() && synths_[c.voice]) synths_[c.voice]->release(it->key, c.at);
    const long off = std::max(position_, static_cast<long>(std::ceil(c.at * rate_ - render::NOTE_SLACK)));
    std::vector<Laid> moved;
    for (auto l = laid_.begin(); l != laid_.end();)
      if (l->kind != 1 && l->id >= it->first && l->id <= it->last && l->frame > off) {
        if (l->kind == 0) moved.push_back(*l), moved.back().frame = off;
        l = laid_.erase(l);  // (its bends past its end go too)
      } else ++l;
    for (const Laid& l : moved) insert(l);
    lasting_.erase(it);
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
      if (!driven_.empty()) std::fill(driven_.begin(), driven_.end(), 0.0);
      for (size_t j = 0; j < synths_.size(); j++) {
        auto& s = synths_[j];
        if (!s) continue;
        if (!drives_[j].empty()) {
          // (what it drives: a resonator hears its sound, both channels as one, as it leaves the voice; excite=)
          double recL[render::BLOCK], recR[render::BLOCK];
          for (long f = 0; f < n; f++) recL[f] = recR[f] = 0;
          s->render(mixed_.data(), outR ? mixedR_.data() : nullptr, n, recL, recR);
          for (long f = 0; f < n; f++) {
            const double m = ((recL[f] + recR[f]) / 2) * render::DRIVE;
            for (const auto& [r, g] : drives_[j]) driven_[r * static_cast<size_t>(render::BLOCK) + static_cast<size_t>(f)] += m * g;
          }
          for (const auto& [k, g] : records_[j])
            for (long f = 0; f < n; f++) tapes_[k]->input[0][static_cast<size_t>(f)] += recL[f] * g, tapes_[k]->input[1][static_cast<size_t>(f)] += recR[f] * g;
        } else if (records_[j].empty()) s->render(mixed_.data(), outR ? mixedR_.data() : nullptr, n);
        else {
          // (what it records onto its tapes, each at its gain in the mix written)
          double recL[render::BLOCK], recR[render::BLOCK];
          for (long f = 0; f < n; f++) recL[f] = recR[f] = 0;
          s->render(mixed_.data(), outR ? mixedR_.data() : nullptr, n, recL, recR);
          for (const auto& [k, g] : records_[j])
            for (long f = 0; f < n; f++) tapes_[k]->input[0][static_cast<size_t>(f)] += recL[f] * g, tapes_[k]->input[1][static_cast<size_t>(f)] += recR[f] * g;
        }
        for (long f = 0; f < n; f++) out[from + f] += mixed_[static_cast<size_t>(f)];
        if (outR)
          for (long f = 0; f < n; f++) outR[from + f] += mixedR_[static_cast<size_t>(f)];
      }
      // the tapes and resonators a frame at a time (render.ts resonatorBlock): each head read, back to the card; each
      // resonator driven, coupled, struck, into the card and the tapes it records onto; then each tape written
      if (!tapes_.empty() || !resonators_.empty())
        for (long f = 0; f < n; f++) {
          const long frame = position_ + from + f;
          for (auto& t : tapes_) t->read(frame);
          for (const Back& r : returns_) {
            const double* o = tapes_[r.tape]->heads[r.head].out;
            const double m = ((o[0] + o[1]) / 2) * master_;
            out[from + f] += static_cast<float>(m * r.gains[0]);
            if (outR) outR[from + f] += static_cast<float>(m * r.gains[1]);
          }
          if (resonators_.empty()) {
            for (auto& t : tapes_) t->write(frame, f);
            continue;
          }
          ext_.assign(resonators_.size(), 0.0);
          if (!driven_.empty())
            for (size_t r = 0; r < resonators_.size(); r++) ext_[r] = driven_[r * static_cast<size_t>(render::BLOCK) + static_cast<size_t>(f)];
          for (const ResHead& h : resHeads_) {
            const double* o = tapes_[h.tape]->heads[h.head].out;
            ext_[h.to] += ((o[0] + o[1]) / 2) * h.gain;
          }
          // (each feels the other's motion a coupling's delay ago, read before either moves this frame)
          for (const Link& c : links_) {
            const double a = resonators_[c.a]->coupled.read(), b = resonators_[c.b]->coupled.read();
            ext_[c.b] += c.k * a;
            ext_[c.a] += c.k * b;
          }
          for (size_t r = 0; r < resonators_.size(); r++) {
            const double y = resonators_[r]->step(frame, ext_[r]);
            const double l = y * resGains_[r][0] * render::VOICE_GAIN, rr = y * resGains_[r][1] * render::VOICE_GAIN;
            for (const auto& [k, g] : resRecords_[r]) tapes_[k]->input[0][static_cast<size_t>(f)] += l * g, tapes_[k]->input[1][static_cast<size_t>(f)] += rr * g;
            out[from + f] += static_cast<float>(l * master_);
            if (outR) outR[from + f] += static_cast<float>(rr * master_);
          }
          for (auto& t : tapes_) t->write(frame, f);
        }
      from += n;
    }
    position_ += frames;
    // (what a piece playing for hours lets go: once a second of audio)
    if (position_ / static_cast<long>(rate_) != (position_ - frames) / static_cast<long>(rate_))
      for (auto& s : synths_)
        if (s) s->forget();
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
    for (const auto& s : synths_)
      if (s) n += s->sounding();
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
  // A lasting note pressed: its voice, pitch, key on its synth (0: none) and its MIDI's ids, first to last.
  struct Lasting {
    uint16_t voice;
    double freq;
    int key;
    uint32_t first, last;
  };
  std::vector<Lasting> lasting_;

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
  // the sound tapes: by each synth, the tapes it records onto and its gain there; each head back to the card
  struct Back {
    size_t tape, head;
    double gains[2];
  };
  std::vector<std::unique_ptr<render::SoundTape>> tapes_;
  // the resonators: each voice's (-1 for a synth's), their gains, what drives them over a block, and their links
  std::vector<std::unique_ptr<render::Resonator>> resonators_;
  std::vector<int> resOf_;
  std::vector<std::array<double, 2>> resGains_;
  std::vector<std::vector<std::pair<size_t, double>>> drives_, resRecords_;
  std::vector<double> driven_, ext_;
  struct Link {
    size_t a, b;
    double k;
  };
  std::vector<Link> links_;
  struct ResHead {
    size_t tape, head, to;
    double gain;
  };
  std::vector<ResHead> resHeads_;
  std::vector<std::vector<std::pair<size_t, double>>> records_;
  std::vector<Back> returns_;
  double master_ = 1;
  std::map<std::string, std::string> places_;
  std::vector<float> mixed_, mixedR_;
  bool stereo_ = false;
  std::string error_;
};

}  // namespace mc::cells::live
