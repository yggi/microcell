#pragma once
// An event processor of cells before an instrument: the keys a player holds go in, the notes it makes of them come out,
// in time with a clock (engine/beat.h). A processor is a piece as cells' own are (a step sequencer, an arpeggiator): its
// `in` is the chord held, its MIDI card what it plays. Pure.
//
// Three sides, each one task's:
//   begin(), end()     whoever builds it: long, the planner kept away meanwhile. The player may go on: over an end()
//                      and a begin() it plays what is laid already, then the new piece from the beat it is at
//   take(), lay()      the planner: lays the piece a window at a time, ahead of what is played (live.h Score)
//   everything else    the player: keys, ticks, and play() every millisecond or so
// The player tells the keys and where it is, the planner answers with notes. New keys are heard at the next step, not
// after the windows laid already: each change of them is a take of its own, laid from the window being played, and the
// notes of the take before are dropped when the new one's are there.
//
// How it is handed the keys (follow()), whatever the piece is:
//   which   all of them held; or the latest alone: the piece then runs by key. The first key starts it from its first step,
//           on the clock's next sixteenth where that runs already, the last let go stops it, and the latest held is what it
//           is played from: a sequence transposed, as a mono keyboard would. Or none need be held: it runs with the clock, from
//           its top, over C4 (as it is written), and a key struck transposes it until the next, or until the clock stops.
//   when    a change of keys is taken up: at the next note, at the next bar (four beats), or once the piece's line of notes
//           comes round (a bar, where it has no length of its own). Until then the keys before play on.
//
// The piece is laid at the 120 beats a minute it is written for and its time read as beats: a quarter note is 24 ticks,
// whatever the clock's tempo. A piece whose notes last until its keys change (a transposer) isn't played yet: refused.
#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

#include "../engine/queue.h"
#include "../midi.h"
#include "bytecode.h"
#include "live.h"
#include "parser.h"

namespace mc::cells {

class Processor {
public:
  static constexpr uint32_t RATE = 48000, TICK = RATE / 2 / 24;  // the piece's own frames: a second, and a tick
  static constexpr uint32_t SIXTEENTH = 6, BAR = 96;             // in ticks
  static constexpr int MOST = 16;                                // keys held, and notes sounding, at once

  enum class Keys : uint8_t { Held, Latest, Clock };
  enum class Take : uint8_t { NextNote, NextBar, NextLoop };

  // ---- the builder's

  // The piece read and laid over no keys. False and `error()` where it can't be played.
  bool begin(const uint8_t* code, size_t size) {
    error_.clear();
    bytecode::Bytecode b;
    Parser p;
    auto s = std::make_unique<live::Score>();
    if (!b.read(code, size) || !p.parse(b)) return error_ = "it can't be read", false;
    if (!s->begin(p.cells, {}, {}, "in", RATE)) return error_ = s->error(), false;
    if (!s->rekeys()) return error_ = "its keys can't be changed as it plays", false;
    const double lap = std::round(s->lapSeconds() * 48);  // (120 beats a minute, 24 ticks each)
    loop_.store(lap >= 1 ? static_cast<uint32_t>(lap) : BAR, std::memory_order_release);
    score_ = std::move(s);
    laid_ = planned_;  // (one that was here before took keys up too: their count goes on)
    ready_.store(true, std::memory_order_release);
    pieces_.fetch_add(1, std::memory_order_release);
    return true;
  }
  void end() {
    ready_.store(false, std::memory_order_release);
    score_.reset();
  }
  // Where it is, in ticks since it started, for whoever shows it; -1 while it plays nothing
  int32_t heard() const { return heard_.load(std::memory_order_relaxed); }
  // Whether it can be read, and is a processor; false and why. Cheap beside begin(), which finds the rest.
  static bool check(const uint8_t* code, size_t size, std::string& why) {
    bytecode::Bytecode b;
    Parser p;
    if (!b.read(code, size)) return why = b.error(), false;
    if (!p.parse(b)) return why = p.error(), false;
    for (const Cell& c : p.cells)
      if (c.name == "in") return true;
    return why = "it is no processor: nothing in it takes the keys held", false;
  }
  bool ready() const { return ready_.load(std::memory_order_acquire); }
  // Why it isn't played, empty while it is; the builder's to read, and the planner's
  const std::string& error() const { return error_; }

  // ---- the planner's

  // How many of the piece's frames are laid past the one being played; negative: it is late
  long ahead() const { return score_->ahead() - static_cast<long>(position_.load(std::memory_order_acquire)); }
  bool asked() const { return asks_.size() > 0; }

  // The newest keys taken up, and the window being played laid over them
  bool take() {
    Ask a, next;
    if (!asks_.pop(&a)) return false;
    while (asks_.pop(&next)) a = next;
    std::vector<int> keys(a.keys, a.keys + a.count), velocities(a.velocities, a.velocities + a.count);
    if (!score_->jump(keys, velocities, std::max(static_cast<long>(position_.load(std::memory_order_acquire)), a.from) / live::WINDOW)) error_ = score_->error();
    Out out{*this, a.take};
    lay(out);
    laid_.store(a.take, std::memory_order_release);
    planned_ = a.take;
    return true;
  }
  // The next window laid; false where the notes of the last still wait for room
  bool lay() {
    Out out{*this, planned_};
    return lay(out);
  }

  // ---- the player's

  // How keys are handed on, from now on
  void follow(Keys which, Take when) {
    if (which != keysBy) keysBy = which, alone = which != Keys::Held, changed = true, fresh = false;
    take_ = when;
  }
  void noteOn(uint8_t key, uint8_t velocity) {
    if (byClock()) root = key, rootVelocity = velocity;
    else if (!count) fresh = true;
    drop(key);
    if (count == MOST) drop(keys[0]);
    keys[count] = key, velocities[count++] = velocity;
    changed = true;
  }
  // False for a key it doesn't hold
  bool noteOff(uint8_t key) {
    const bool newest = count && keys[count - 1] == key;
    if (!drop(key)) return false;
    // (run by the latest key, another let go changes nothing; run by the clock, none does)
    if (!byClock() && (newest || !alone)) changed = true;
    return true;
  }
  void letGo() {
    if (count) count = 0, changed = changed || !byClock();
  }
  // Keys are held that it runs for, whatever the clock does
  bool holding() const { return count > 0 && !byClock(); }
  // Its first notes are there: a clock that starts with the keys may start
  bool set() const { return holding() && !changed && piece == pieces_.load(std::memory_order_acquire) && laid_.load(std::memory_order_acquire) == asked_; }

  // A tick of the clock, told a little ahead: its frame, and how many frames the next is after it
  void tick(uint32_t n, double frame, double every) {
    const bool on = running && n == last + 1;
    // (a clock that starts anywhere but at the top, or jumps: laid from there)
    if (!on && (running || n)) changed = urgent = true;
    if (!on) {
      gated = false, origin = 0, sent = static_cast<double>(n) * TICK;
      for (int k = 0; k < sounding; ++k) sounds[k].until = std::min(sounds[k].until, sent);
    }
    running = true, last = n, at = frame, per = every;
    tell();
  }
  bool ticking() const { return running; }

  // The clock stopped, or it is played no more: what sounds let go, and laid again from the top for the next start
  template <typename Put>
  void stop(Put&& put) {
    for (int k = 0; k < sounding; ++k) put(MidiMsg::noteOff(1, sounds[k].key), -1);
    sounding = waiting = 0;
    if (running) running = false, changed = urgent = true;
    gated = false, origin = 0;
    root = MIDDLE_C, rootVelocity = STRUCK;
    position_.store(0, std::memory_order_release);
    sent = 0;
  }

  // Every note due before frame `until`: `put(message, frame)`, in order
  template <typename Put>
  void play(double until, Put&& put) {
    if (const uint32_t p = pieces_.load(std::memory_order_acquire); p != piece) piece = p, changed = urgent = true;
    if (changed) takeUp();
    heard_.store(running && played() ? std::max<int32_t>(0, static_cast<int32_t>(last - origin)) : -1, std::memory_order_relaxed);
    // (no key held: nothing more starts, whatever is laid already)
    if (!played()) waiting = 0;
    const uint32_t laid = laid_.load(std::memory_order_acquire);
    // (a take is over once the next is there, or from where that starts)
    if (gated && laid == gateTake && sent >= gate + LATE) gated = false;
    int kept = 0;
    for (int k = 0; k < waiting; ++k)
      if (plays(wait[k], laid)) wait[kept++] = wait[k];
    waiting = kept;
    Note n;
    while (notes_.peek(&n) && static_cast<int32_t>(n.take - laid) <= 0) {
      const bool wanted = played() && plays(n, laid);
      if (waiting == ROOM && wanted) break;
      notes_.pop(&n);
      if (wanted) wait[waiting++] = n;
    }
    taken = laid;
    if (!running) return;
    const double top = place(last);
    const double end = std::min(top + (until - at) / per * TICK, top + TICK);
    for (;;) {
      int off = -1, on = -1;
      for (int k = 0; k < sounding; ++k)
        if (sounds[k].until < end && (off < 0 || sounds[k].until < sounds[off].until)) off = k;
      for (int k = 0; k < waiting; ++k)
        if (wait[k].at < end && (on < 0 || wait[k].at < wait[on].at)) on = k;
      if (off < 0 && on < 0) break;
      const auto frame = [&](double position) { return at + (std::max(position, sent) - top) / TICK * per; };
      if (off >= 0 && (on < 0 || sounds[off].until <= wait[on].at)) {
        put(MidiMsg::noteOff(1, sounds[off].key), frame(sounds[off].until));
        sounds[off] = sounds[--sounding];
        continue;
      }
      const Note x = wait[on];
      wait[on] = wait[--waiting];
      // (before the keys came: over; the first of a take that starts at its place, a little late rather than not at all)
      if (x.at < sent && !(gated && x.take == gateTake && sent - x.at < LATE)) continue;
      for (int k = 0; k < sounding; ++k)
        if (sounds[k].key == x.key || sounding == MOST) {
          put(MidiMsg::noteOff(1, sounds[k].key), frame(x.at));
          sounds[k] = sounds[--sounding];
          break;
        }
      put(MidiMsg::noteOn(1, x.key, x.velocity), frame(x.at));
      sounds[sounding++] = {x.at + x.length, x.key};
    }
    sent = std::max(sent, end);
  }

private:
  struct Ask {
    uint32_t take = 0;
    long from = 0;  // the piece's frame it starts at, or before
    uint8_t count = 0, keys[MOST] = {}, velocities[MOST] = {};
  };
  struct Note {
    uint32_t take = 0;
    double at = 0;
    float length = 0;
    uint8_t key = 0, velocity = 0;
  };
  // What a Score fills: its cues as the notes its card sends
  struct Out {
    Processor& p;
    uint32_t take;
    bool push(const live::Cue& c) {
      if (c.isBend || c.isPoint || c.isLevel || c.isRelease || !c.sends) return true;
      if (c.lasting || c.held) return p.error_ = "a note that lasts until the keys change isn't played yet", true;
      Note n;
      n.take = take, n.at = c.at * RATE, n.length = static_cast<float>(std::max(0.0, c.dur) * RATE);
      n.key = c.send[0].note, n.velocity = c.send[0].velocity;
      return p.notes_.push(n);
    }
  };
  bool lay(Out& out) {
    const long was = score_->ahead();
    score_->fill(out, was - live::WINDOW);
    return score_->ahead() > was;
  }

  // shared
  std::atomic<bool> ready_{false};
  std::atomic<uint32_t> pieces_{0};    // the builder's: how many it has begun
  std::atomic<uint32_t> position_{0};  // the player's: the piece's frame at the last tick
  std::atomic<uint32_t> loop_{BAR};    // the builder's: how many ticks its line of notes takes to come round
  std::atomic<int32_t> heard_{-1};     // the player's: the ticks since the piece's top
  std::atomic<uint32_t> laid_{0};      // the planner's: the newest take whose first window is there
  engine::Queue<Ask, 8> asks_;
  engine::Queue<Note, 64> notes_;

  // the builder's, then the planner's
  std::unique_ptr<live::Score> score_;
  std::string error_;
  uint32_t planned_ = 0;

  // the player's
  static constexpr int ROOM = 64;
  uint8_t keys[MOST] = {}, velocities[MOST] = {};
  int count = 0;
  static constexpr uint8_t MIDDLE_C = 60, STRUCK = 100;
  Keys keysBy = Keys::Held;
  uint8_t root = MIDDLE_C, rootVelocity = STRUCK;  // run by the clock: the last key struck since it started
  bool alone = false, changed = false, running = false;
  Take take_ = Take::NextNote;
  bool fresh = false, urgent = false;  // the first key since none was held; a change that waits for no bar
  uint32_t origin = 0;                 // the clock's tick the piece's top is at
  // A take that starts at a place of its own, `gate`: the one before it plays up to there
  static constexpr uint32_t NONE = UINT32_MAX;
  static constexpr double LEAD = live::WINDOW, LATE = 2 * live::WINDOW;  // asked for this far ahead; its notes played this late
  bool gated = false;
  double gate = 0;
  uint32_t gateTake = 0, before = NONE;
  uint32_t asked_ = 0, taken = 0, last = 0, piece = 0;
  double at = 0, per = 1, sent = 0;  // the last tick's frame, the frames to the next, and the piece's frame played up to
  Note wait[ROOM];
  int waiting = 0;
  struct Sound {
    double until;
    uint8_t key;
  } sounds[MOST] = {};
  int sounding = 0;

  bool byClock() const { return keysBy == Keys::Clock; }
  bool played() const { return count > 0 || byClock(); }  // there is a key to play it from
  bool drop(uint8_t key) {
    for (int k = 0; k < count; ++k) {
      if (keys[k] != key) continue;
      for (--count; k < count; ++k) keys[k] = keys[k + 1], velocities[k] = velocities[k + 1];
      return true;
    }
    return false;
  }
  // A tick's place in the piece, in its frames; before its top, less than none
  double place(uint32_t n) const { return static_cast<double>(static_cast<int32_t>(n - origin)) * TICK; }
  void tell() { position_.store(static_cast<uint32_t>(std::max(0.0, place(last))), std::memory_order_release); }
  bool plays(const Note& x, uint32_t laid) const {
    if (!gated) return x.take == laid;
    // (a frame either way: a time in seconds may fall a hair before its place)
    return x.take == gateTake ? x.at >= gate - 1 : x.take == before && x.at < gate - 1;
  }
  // The keys as they are now asked for, from where they are to be heard
  void takeUp() {
    double from = -1;
    uint32_t until = before;
    if (running && played()) {
      if (fresh && alone) {
        // (two ticks at least for its first notes to be laid)
        const uint32_t top = (last + 2 + SIXTEENTH - 1) / SIXTEENTH * SIXTEENTH;
        const double by = static_cast<double>(static_cast<int32_t>(top - origin)) * TICK;
        for (int k = 0; k < sounding; ++k) sounds[k].until -= by;
        origin = top, sent -= by;
        tell();
        gated = true, gate = 0, gateTake = asked_ + 1, before = until = NONE;
        fresh = false;
      }
      if (gated && sent < gate) from = gate;
      else if (!urgent && !fresh && take_ != Take::NextNote) {
        const double unit = static_cast<double>(take_ == Take::NextBar ? BAR : loop_.load(std::memory_order_acquire)) * TICK;
        from = std::ceil(sent / unit - 1e-9) * unit;
        if (from - sent > LEAD) return;
        until = taken;
      }
    }
    if (!ask(from)) return;
    changed = urgent = fresh = false;
    gated = from >= 0;
    if (gated) gate = from, gateTake = asked_, before = until;
  }
  bool ask(double from) {
    Ask a;
    a.take = asked_ + 1, a.from = static_cast<long>(from);
    if (byClock()) {
      a.count = 1, a.keys[0] = root, a.velocities[0] = rootVelocity;
      return asks_.push(a) && (++asked_, true);
    }
    const int first = alone && count ? count - 1 : 0;
    a.count = static_cast<uint8_t>(count - first);
    std::copy(keys + first, keys + count, a.keys), std::copy(velocities + first, velocities + count, a.velocities);
    return asks_.push(a) && (++asked_, true);
  }
};

}  // namespace mc::cells
