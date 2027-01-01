#pragma once
// An event processor of cells before an instrument: the keys a player holds go in, the notes it makes of them come out,
// in time with a clock (engine/beat.h). A processor is a piece as cells' own are (a step sequencer, an arpeggiator): its
// `in` is the chord held, its MIDI card what it plays. Pure.
//
// Three sides, each one task's:
//   begin(), end()     whoever builds it: long, the planner kept away meanwhile. The player may go on: over an end()
//                      and a begin() it plays what is laid already, then the new piece from the beat it is at
//   prepare(), adopt() the same in two halves, and nothing missed between them: the next piece built beside the one that
//                      plays, by whoever builds, then put in its place by the planner, which played on meanwhile
//   take(), lay()      the planner: lays the piece a window at a time, ahead of what is played (live.h Score)
//   everything else    the player: keys, ticks, and play() every millisecond or so
// The player tells the keys and where it is, the planner answers with notes. New keys are heard at the next step, not
// after the windows laid already: each change of them is a take of its own, laid from the window being played, and the
// notes of the take before are dropped when the new one's are there.
//
// How it is run and what it is played over are two switches (follow()), whatever the piece is:
//   run        Transport: with the clock, from its top, keys held or not. Gated: the same, heard only while a key is held.
//              Triggered: the first key starts it from its first step, on the clock's next sixteenth where that runs already
//              (a clock that stands is started by it), each further key starts it again, the last let go stops it
//   transpose  Off: over C4, as it is written, whatever is struck. Beat, Bar, Loop: over the key struck last of those still
//              held, C4 where none is, taken up at the next beat, bar (four beats) or once the piece's line of notes comes
//              round (a bar, where it has none of its own); until then the one before plays on. Chord: over all the keys
//              held, at the next note, as an arpeggiator wants them
//   A key that starts it, or opens its gate, is what it is over at once: there is nothing before it to play on.
//
// The rules of both, but for Chord, are the family's: yggi/music-commons contracts/sequencer, version 1.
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
  static constexpr uint32_t SIXTEENTH = 6, BEAT = 24, BAR = 96;             // in ticks
  static constexpr int MOST = 16;                                // keys held, and notes sounding, at once

  enum class Run : uint8_t { Transport, Gated, Triggered };
  enum class Transpose : uint8_t { Off, Beat, Bar, Loop, Chord };

  // ---- the builder's

  // The piece read and laid over no keys. False and `error()` where it can't be played.
  bool begin(const uint8_t* code, size_t size) {
    error_.clear();
    return prepare(code, size, error_) && (adopt(), true);
  }
  // The next piece built, the one here untouched; false and `why` where it can't be played
  bool prepare(const uint8_t* code, size_t size, std::string& why) {
    clear();
    bytecode::Bytecode b;
    Parser p;
    auto s = std::make_unique<live::Score>();
    if (!b.read(code, size) || !p.parse(b)) return why = "it can't be read", false;
    if (!s->begin(p.cells, {}, {}, "in", RATE)) return why = s->error(), false;
    if (!s->rekeys()) return why = "its keys can't be changed as it plays", false;
    s->warm();
    next_ = std::move(s);
    return true;
  }
  // It isn't wanted after all
  void discard() { next_.reset(); }
  // The one that was here before adopt(): giving back its memory, a thousand small pieces, takes as long as a window, so
  // it is the builder's to do, once adopt() has returned
  bool spent() const { return spent_ != nullptr; }
  void clear() { spent_.reset(); }
  // The planner's: it takes the place of the one here, whose notes laid ahead play on until the player has asked for its
  // own. Nothing before those is laid: a piece begun a minute in has a thousand windows behind it.
  void adopt() {
    error_.clear();
    const double lap = std::round(next_->lapSeconds() * 48);  // (120 beats a minute, 24 ticks each)
    loop_.store(lap >= 1 ? static_cast<uint32_t>(lap) : BAR, std::memory_order_release);
    spent_ = std::move(score_);
    score_ = std::move(next_);
    score_->skip(static_cast<long>(position_.load(std::memory_order_acquire)) / live::WINDOW + 2);
    laid_ = planned_;  // (one that was here before took keys up too: their count goes on)
    ready_.store(true, std::memory_order_release);
    pieces_.fetch_add(1, std::memory_order_release);
  }
  void end() {
    ready_.store(false, std::memory_order_release);
    score_.reset(), spent_.reset();
  }
  // Another piece in this one's place once the line of notes comes round, from its own top: asked for with turnNext(), the
  // one here given up once turnsNow(), and the piece begun after turns(true) starts there. This one plays on till then.
  void turnNext(bool wanted) {
    if (wanted) begins_.store(ASKED, std::memory_order_relaxed);
    turning_.store(wanted, std::memory_order_release);
  }
  // It is near, or nothing runs that it would wait for
  bool turnsNow() const {
    const int32_t b = begins_.load(std::memory_order_acquire);
    return b == STANDS || b == 0;
  }
  void turns(bool next) { turned_.store(next, std::memory_order_release); }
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
  // How many frames are to be laid before the piece is given up for one that starts as this comes round; -1: for none such
  long covers() const {
    const int32_t left = left_.load(std::memory_order_acquire);
    return turned_.load(std::memory_order_acquire) && left >= 0 ? static_cast<long>(left) * TICK + live::WINDOW : -1;
  }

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
  void follow(Run run, Transpose over) {
    if (run != run_) {
      const bool was = played();
      run_ = run, changed = true, fresh = false;
      if (!was && played()) urgent = true;  // (nothing played on that it would wait for)
      // (no longer started by its keys: with the clock again, from the clock's own top)
      if (run != Run::Triggered && origin) {
        const double by = static_cast<double>(static_cast<int32_t>(origin)) * TICK;
        for (int k = 0; k < sounding; ++k) sounds[k].until += by;
        origin = 0, sent += by, gated = false, urgent = true;
        if (running) tell();
      }
    }
    if (over != over_) over_ = over, changed = true;
  }
  void noteOn(uint8_t key, uint8_t velocity) {
    // (keys struck as one chord start it once)
    if (run_ != Run::Transport && !count) fresh = true;
    else if (run_ == Run::Triggered && !(running && static_cast<int32_t>(last - origin) < TOGETHER)) fresh = true;
    drop(key);
    if (count == MOST) drop(keys[0]);
    keys[count] = key, velocities[count++] = velocity;
    changed = changed || fresh || over_ != Transpose::Off;
  }
  // A key that changes at a frame of its own, ahead of what is played (another processor's note, in a chain): the take
  // its keys ask for starts there, the one before it playing up to there
  void noteOn(uint8_t key, uint8_t velocity, double frame) {
    noteOn(key, velocity);
    if (changed) cue = frame;
  }
  bool noteOff(uint8_t key, double frame) {
    const bool held = noteOff(key);
    if (changed) cue = frame;
    return held;
  }
  // False for a key it doesn't hold
  bool noteOff(uint8_t key) {
    const bool newest = count && keys[count - 1] == key;
    if (!drop(key)) return false;
    // (transposed by the latest key, another let go changes nothing; and what isn't heard any more needs no other)
    if (over_ == Transpose::Chord || (newest && over_ != Transpose::Off && played())) changed = true;
    return true;
  }
  void letGo() {
    if (count) count = 0, changed = changed || over_ != Transpose::Off;
  }
  // A key struck by hand on the instrument itself, its note just written into the pattern: for `ticks` the pattern leaves
  // that key to the hand
  void leave(uint8_t key, double ticks) {
    if (!running || key > 127) return;
    // (one it had sounding is the hand's now)
    for (int k = 0; k < sounding; ++k)
      if (sounds[k].key == key) sounds[k--] = sounds[--sounding];
    left[key] = place(last) + ticks * TICK;
  }
  // Keys are held that start it, whatever the clock does
  bool holding() const { return count > 0 && run_ == Run::Triggered; }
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
      std::fill(left, left + 128, 0.0);
      turnSet = turnedOver = false;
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
    std::fill(controlled, controlled + 128, 0);
    gated = false, origin = 0, turnSet = turnedOver = false;
    position_.store(0, std::memory_order_release);
    sent = 0;
  }

  // Every note due before frame `until`: `put(message, frame)`, in order
  template <typename Put>
  void play(double until, Put&& put) {
    if (const uint32_t p = pieces_.load(std::memory_order_acquire); p != piece) {
      piece = p, changed = urgent = true;
      if (turned_.exchange(false, std::memory_order_acq_rel)) {
        if (turnSet) turnOver();
        turning_.store(false, std::memory_order_release), turnSet = false;
      }
    }
    findTurn();
    if (changed) takeUp();
    // (until the piece that starts next does, where the one before it is)
    turnedOver = turnedOver && static_cast<int32_t>(last - origin) < 0;
    heard_.store(running && played() ? std::max<int32_t>(0, static_cast<int32_t>(last - (turnedOver ? before_ : origin))) : -1, std::memory_order_relaxed);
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
      if (x.key < 128 && x.at < left[x.key]) continue;
      for (int k = 0; k < sounding; ++k)
        if (sounds[k].key == x.key || sounding == MOST) {
          put(MidiMsg::noteOff(1, sounds[k].key), frame(x.at));
          sounds[k] = sounds[--sounding];
          break;
        }
      // (its voice's controllers first, each where its value differs from the last sent: midicontrols.ts sends on a
      // change, at most a sixteenth apart; here with the note that starts there)
      for (int k = 0; k < x.controls; ++k)
        if (const auto& c = x.control[k]; controlled[c.controller & 0x7F] != c.value + 1) {
          controlled[c.controller & 0x7F] = static_cast<uint8_t>(c.value + 1);
          put(MidiMsg::cc(1, c.controller, c.value), frame(x.at));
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
    uint8_t controls = 0;
    live::Cue::Control control[live::MOST_CONTROLS] = {};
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
      n.controls = c.controls;
      for (int k = 0; k < c.controls; ++k) n.control[k] = c.control[k];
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
  static constexpr int32_t STANDS = -1, ASKED = -2;
  std::atomic<bool> turning_{false}, turned_{false};  // the builder's: another piece is to start as this comes round; the next begun is that
  std::atomic<int32_t> begins_{STANDS}, left_{-1};    // the player's: the ticks until that is to be built, and until it starts
  engine::Queue<Ask, 8> asks_;
  engine::Queue<Note, 64> notes_;

  // the builder's, then the planner's
  std::unique_ptr<live::Score> score_, next_, spent_;  // (the one prepared: the builder's until it is adopted; the one it took the place of: the builder's again)
  std::string error_;
  uint32_t planned_ = 0;

  // the player's
  static constexpr int ROOM = 64;
  uint8_t keys[MOST] = {}, velocities[MOST] = {};
  int count = 0;
  static constexpr uint8_t MIDDLE_C = 60, STRUCK = 100;  // what it is over where no key says
  static constexpr int32_t TOGETHER = 3;                 // ticks: keys struck this close to the start are one chord
  Run run_ = Run::Triggered;
  Transpose over_ = Transpose::Chord;
  bool changed = false, running = false;
  bool fresh = false, urgent = false;  // a key that starts it, or opens its gate; a change that waits for no bar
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
  static constexpr double BUILDS = .4;        // seconds before it starts another piece is begun: laying, building, its first notes
  bool turnSet = false, turnedOver = false;   // the tick the next piece starts at is known; it is here, that tick to come
  uint32_t turnAt = 0, before_ = 0;           // that tick, and where the top of the piece before it is
  double left[128] = {};  // of each key, the piece's frame it is left to the hand until
  uint8_t controlled[128] = {};  // each controller's value last sent plus one; 0: none since the clock stopped
  double cue = -1;        // the frame the keys asked for next change at, where they were told one (the latest)

  bool played() const { return count > 0 || run_ == Run::Transport; }  // it is heard
  bool drop(uint8_t key) {
    for (int k = 0; k < count; ++k) {
      if (keys[k] != key) continue;
      for (--count; k < count; ++k) keys[k] = keys[k + 1], velocities[k] = velocities[k + 1];
      return true;
    }
    return false;
  }
  // Where the next piece is to start: the first time this one comes round that leaves time to build it
  void findTurn() {
    if (!turning_.load(std::memory_order_acquire)) return void(turnSet = false);
    if (!running || (run_ == Run::Triggered && !count)) return turnSet = false, left_.store(-1), begins_.store(STANDS, std::memory_order_release);
    const int32_t early = static_cast<int32_t>(std::ceil(BUILDS * RATE / per));
    if (!turnSet) {
      const int32_t lap = static_cast<int32_t>(loop_.load(std::memory_order_acquire)), from = static_cast<int32_t>(last - origin) + early;
      turnAt = origin + static_cast<uint32_t>((std::max<int32_t>(from, 1) + lap - 1) / lap * lap), turnSet = true;
    }
    const int32_t to = static_cast<int32_t>(turnAt - last);
    left_.store(std::max<int32_t>(0, to), std::memory_order_release);
    begins_.store(std::max<int32_t>(0, to - early), std::memory_order_release);
  }
  // The next piece is here: everything still to play counted from its top, the notes of the one before it up to there
  void turnOver() {
    const uint32_t laid = laid_.load(std::memory_order_acquire);
    const double by = static_cast<double>(static_cast<int32_t>(turnAt - origin)) * TICK;
    int kept = 0;
    const auto keep = [&](Note n) {
      if (!plays(n, laid) || n.at < sent || kept == ROOM) return;
      n.at -= by, n.take = laid, wait[kept++] = n;
    };
    for (int k = 0; k < waiting; ++k) keep(wait[k]);
    for (Note n; notes_.pop(&n);) keep(n);
    waiting = kept;
    for (int k = 0; k < sounding; ++k) sounds[k].until -= by;
    for (double& x : left) x -= by;
    sent -= by, before_ = origin, origin = turnAt, turnedOver = true;
    gated = true, gate = 0, gateTake = asked_ + 1, before = laid;
    tell();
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
      if (fresh && run_ == Run::Triggered) {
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
      else if (cue >= 0) from = std::max(0.0, place(last) + (cue - at) / per * TICK), until = taken;
      else if (!urgent && !fresh && over_ != Transpose::Off && over_ != Transpose::Chord) {
        const uint32_t ticks = over_ == Transpose::Beat ? BEAT : over_ == Transpose::Bar ? BAR : loop_.load(std::memory_order_acquire);
        const double unit = static_cast<double>(ticks) * TICK;
        from = std::ceil(sent / unit - 1e-9) * unit;
        if (from - sent > LEAD) return;
        until = taken;
      }
    }
    if (!ask(from)) return;
    changed = urgent = fresh = false, cue = -1;
    gated = from >= 0;
    if (gated) gate = from, gateTake = asked_, before = until;
  }
  bool ask(double from) {
    Ask a;
    a.take = asked_ + 1, a.from = static_cast<long>(from);
    if (over_ == Transpose::Off || (!count && over_ != Transpose::Chord)) {
      a.count = 1, a.keys[0] = MIDDLE_C, a.velocities[0] = STRUCK;
      return asks_.push(a) && (++asked_, true);
    }
    const int first = over_ != Transpose::Chord && count ? count - 1 : 0;
    a.count = static_cast<uint8_t>(count - first);
    std::copy(keys + first, keys + count, a.keys), std::copy(velocities + first, velocities + count, a.velocities);
    return asks_.push(a) && (++asked_, true);
  }
};

}  // namespace mc::cells
