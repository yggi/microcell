// The cells bench (yggi/microcell#62): how many notes of each seed instrument microcell's cells library renders in half
// a core at 48 kHz, on a board doing nothing else. vox-cell's Cells check measures the same on a board that shares its
// PSRAM with an RGB panel and draws on its other core. This is the baseline under that.
//
// Each instrument is read from its bytecode, parsed and pressed as vox-cell's check does it
// (devices/voxcell/src/hardware_test.h, Audio::prepare and measureCells). It is then rendered for a second, once with one
// key held and once with eight, each time on a synth begun anew. A note costs a seventh of the difference between the
// two. The voice's own work (its filters' state, echo, reverb) is what one key costs beyond a note. The fit is the
// number of notes, played as eight-note voices, that half a core holds: 0.5 / (note + voice / 8), vox-cell's formula.
//
// The planner (#63): each example of profile 1 or less read, parsed and laid, then its first 40 s laid a window at a
// time, 2,048 frames at 48 kHz, as core 0 lays them for the renderer. Its share of a core is that time over the 40 s;
// #63 asks at most 20 % for the heaviest.
//
// Live (#63): each piece the renderer plays, played as a board plays it: the planner laying a window ahead on core 0,
// the renderer on core 1 pressing what arrives through the queue (live.h) and rendering blocks of 64 frames, paced to
// the clock as a sound card would take them (at most LEAD frames ahead). Core 1's share is its rendering time over the
// time played; a note whose cue arrives after its first frame has passed is late. #63 asks for none.
//
// Pure: the clock is passed in (esp_timer_get_time on a board, std::chrono on the computer).
#pragma once

#include <microcell/cells/bytecode.h>
#include <microcell/cells/live.h>
#include <microcell/cells/parser.h>
#include <microcell/cells/plan.h>
#include <microcell/cells/press.h>
#include <microcell/cells/render.h>

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <memory>
#include <string>

#include "instruments.h"
#include "pieces.h"

namespace cells_bench {

constexpr int RATE = 48000;
constexpr int BLOCK = 64;  // frames a render, vox-cell's audio block (1.33 ms)
constexpr int KEYS = 8;
constexpr int GOAL = 24;  // #62: 24 notes of the heaviest instrument in half a core

struct Result {
  const Instrument* in = nullptr;
  bool ok = false;
  std::string why;  // where it can't be played: the library's refusal
  uint32_t setupUs[2] = {0, 0};
  uint32_t us[2] = {0, 0};  // a second of audio with one key, then eight
  float note = 0, voice = 0;  // each a share of a core
  int fit = 0;
};

// The instrument's voice on a synth begun anew, `keys` keys pressed at 0, eight a fourth apart over two octaves, as a
// pad's chord spreads. Null with `why` where it can't.
inline std::unique_ptr<mc::cells::render::Synth> prepare(const Instrument& in, int keys, std::string* why) {
  mc::cells::bytecode::Bytecode b;
  if (!b.read(in.bytecode, in.size)) return *why = b.error(), nullptr;
  mc::cells::Parser parser;
  if (!parser.parse(b)) return *why = parser.error(), nullptr;
  mc::cells::Press press;
  mc::cells::Pressed note;
  mc::cells::VoiceSpec spec;
  if (!press.press(parser.cells, in.voice, 0, &note, &spec)) return *why = press.error(), nullptr;
  auto synth = std::make_unique<mc::cells::render::Synth>();
  if (!synth->begin(spec, RATE, 1)) return *why = "the renderer refused its voice", nullptr;
  for (int key = 0; key < keys; ++key) {
    mc::cells::Pressed n = note;
    n.freq = note.freq * std::pow(2.0, (key * 5 % 24) / 12.0);
    synth->press(n);
  }
  return synth;
}

// One instrument timed: `clock()` is microseconds, `pause()` lets the board's other tasks run between the renders.
template <typename Clock, typename Pause>
Result measure(const Instrument& in, Clock clock, Pause pause) {
  Result r;
  r.in = &in;
  static float buf[BLOCK];
  for (int k = 0; k < 2; ++k) {
    const int64_t t0 = clock();
    auto synth = prepare(in, k ? KEYS : 1, &r.why);
    if (!synth) return r;
    const int64_t t1 = clock();
    for (int b = 0; b < RATE / BLOCK; ++b) synth->render(buf, BLOCK);
    const int64_t t2 = clock();
    r.setupUs[k] = static_cast<uint32_t>(t1 - t0);
    r.us[k] = static_cast<uint32_t>(t2 - t1);
    synth.reset();
    pause();
  }
  const float one = r.us[0] / 1e6f, eight = r.us[1] / 1e6f;  // of a core
  r.note = std::max(0.0f, (eight - one) / (KEYS - 1));
  r.voice = std::max(0.0f, one - r.note);
  r.fit = r.note > 0 ? static_cast<int>(0.5f / (r.note + r.voice / KEYS)) : 0;
  r.ok = true;
  return r;
}

// A result as one line of the table: id, a note's and its voice's share of a core in %, the fit, the setup in ms.
inline int line(char* out, size_t n, const Result& r, const char* memory) {
  if (!r.ok) return std::snprintf(out, n, "%-16s %-8s refused: %s", r.in->id, memory, r.why.c_str());
  return std::snprintf(out, n, "%-16s %-8s note %6.2f%%  voice %6.2f%%  fit %4d  (1 key %6lu us, 8 keys %7lu us, setup %lu ms)", r.in->id, memory,
                       r.note * 100, r.voice * 100, r.fit, static_cast<unsigned long>(r.us[0]), static_cast<unsigned long>(r.us[1]),
                       static_cast<unsigned long>((r.setupUs[0] + r.setupUs[1]) / 1000));
}

// The table's head.
inline const char* HEAD = "instrument       memory   a note and its voice, each a share of one core; notes that fit half a core";

// What a run found: the heaviest instrument played (the fewest notes) and whether it reaches the goal.
struct Summary {
  int played = 0, refused = 0;
  const Result* worst = nullptr;
  void add(const Result& r) {
    if (!r.ok) return void(++refused);
    ++played;
    if (!worst || r.fit < worst->fit) worst = &r;
  }
  int text(char* out, size_t n, const char* memory) const {
    if (!worst) return std::snprintf(out, n, "%s: nothing played (%d refused)", memory, refused);
    return std::snprintf(out, n, "%s: %d notes of %s, the heaviest of %d played (%d refused); goal %d: %s", memory, worst->fit, worst->in->id, played,
                         refused, GOAL, worst->fit >= GOAL ? "PASS" : "FAIL");
  }
};

// ---- the planner

constexpr int WINDOW = 2048;  // frames a window, laid a window ahead (#63)
constexpr double PIECE_SECONDS = 40;
constexpr double PLAN_GOAL = 0.2;  // #63: at most 20 % of core 0 for the heaviest

struct PieceResult {
  const Piece* piece = nullptr;
  bool ok = false;
  std::string why;
  uint32_t layUs = 0, windowsUs = 0, worstWindowUs = 0;
  size_t notes = 0;
  float share = 0;  // of a core
};

template <typename Clock, typename Pause>
PieceResult measurePiece(const Piece& p, Clock clock, Pause pause) {
  PieceResult r;
  r.piece = &p;
  const int64_t t0 = clock();
  mc::cells::bytecode::Bytecode b;
  if (!b.read(p.bytecode, p.size)) return r.why = b.error(), r;
  mc::cells::Parser parser;
  if (!parser.parse(b)) return r.why = parser.error(), r;
  mc::cells::plan::Planner planner;
  if (!planner.lay(parser.cells)) return r.why = planner.error(), r;
  const int64_t t1 = clock();
  r.layUs = static_cast<uint32_t>(t1 - t0);
  const double w = static_cast<double>(WINDOW) / RATE;
  int64_t total = 0;
  int k = 0;
  for (double at = 0; at < PIECE_SECONDS; at += w, k++) {
    const int64_t a = clock();
    r.notes += planner.between(at, std::min(PIECE_SECONDS, at + w)).size();
    const int64_t us = clock() - a;
    total += us;
    r.worstWindowUs = std::max<uint32_t>(r.worstWindowUs, static_cast<uint32_t>(us));
    if (k % 64 == 63) pause();
  }
  r.windowsUs = static_cast<uint32_t>(total);
  r.share = static_cast<float>(total / (PIECE_SECONDS * 1e6));
  r.ok = true;
  return r;
}

inline int pieceLine(char* out, size_t n, const PieceResult& r) {
  if (!r.ok) return std::snprintf(out, n, "%-12s refused: %s", r.piece->id, r.why.c_str());
  return std::snprintf(out, n, "%-12s %6.3f%% of a core  (%4zu notes; laid in %lu us; 40 s of windows %lu us, the worst window %lu us of %lu)", r.piece->id,
                       r.share * 100, r.notes, static_cast<unsigned long>(r.layUs), static_cast<unsigned long>(r.windowsUs),
                       static_cast<unsigned long>(r.worstWindowUs), static_cast<unsigned long>(WINDOW * 1000000L / RATE));
}

inline const char* PIECE_HEAD = "piece        the planner laying 40 s in windows of 2,048 frames, a share of one core";

struct PieceSummary {
  const PieceResult* worst = nullptr;
  int laid = 0, refused = 0;
  void add(const PieceResult& r) {
    if (!r.ok) return void(++refused);
    ++laid;
    if (!worst || r.share > worst->share) worst = &r;
  }
  int text(char* out, size_t n) const {
    if (!worst) return std::snprintf(out, n, "planner: nothing laid (%d refused)", refused);
    return std::snprintf(out, n, "planner: %.3f%% of a core for %s, the heaviest of %d laid (%d refused); goal %.0f%%: %s", worst->share * 100, worst->piece->id, laid,
                         refused, PLAN_GOAL * 100, worst->share <= PLAN_GOAL ? "PASS" : "FAIL");
  }
};

// ---- live

constexpr long LEAD = 256;  // frames the renderer may be ahead of the clock: a sound card's buffer

struct LiveResult {
  const Piece* piece = nullptr;
  bool ok = false;
  std::string why;
  double seconds = 0;
  size_t voices = 0, pressed = 0, late = 0, most = 0, deepest = 0;  // most: notes sounding at once; deepest: cues queued
  uint64_t renderUs = 0, layUs = 0;
  uint32_t worstBlockUs = 0;
  float share = 0, layShare = 0;  // core 1's, core 0's
  bool stereo = false;
  size_t midi = 0;  // MIDI messages sent
};

// One piece played live. Core 0 calls `lay()` until `done()`; core 1 calls `play()`.
class Live {
 public:
  bool begin(const Piece& p, LiveResult* r, bool stereo = false) {
    r->piece = &p;
    r->stereo = stereo;
    if (!b_.read(p.bytecode, p.size)) return r->why = b_.error(), false;
    if (!parser_.parse(b_)) return r->why = parser_.error(), false;
    if (!score_.begin(parser_.cells, RATE)) return r->why = score_.error(), false;
    if (!stage_.begin(parser_.cells, score_.voices(), &score_.keys(), RATE, stereo, &score_.tapes(), &score_.bodies())) return r->why = stage_.error(), false;
    r->voices = score_.voices().size();
    at_.store(0);
    done_.store(false);
    score_.fill(q_, 0);  // (the first two windows, before the first block)
    return true;
  }

  // Core 0: the windows the renderer will reach next, laid. Its time is counted with `clock`.
  template <typename Clock>
  void lay(Clock clock) {
    const int64_t t = clock();
    score_.fill(q_, at_.load(std::memory_order_acquire));
    layUs_ += static_cast<uint64_t>(clock() - t);
    deepest_ = std::max(deepest_, q_.size());
  }
  bool done() const { return done_.load(std::memory_order_acquire); }

  // Core 1: `seconds` played, a block at a time, each rendered once the clock is within LEAD frames of it; `wait(us)`
  // waits that long.
  template <typename Clock, typename Wait>
  void play(double seconds, Clock clock, Wait wait, LiveResult* r) {
    static float out[BLOCK], outR[BLOCK];
    size_t midi = 0;
    const long frames = static_cast<long>(seconds * RATE);
    const int64_t t0 = clock();
    for (long f = 0; f < frames; f += BLOCK) {
      const int64_t due = t0 + (f - LEAD) * 1000000LL / RATE;
      const int64_t now = clock();
      if (now < due) wait(due - now);
      const int64_t a = clock();
      stage_.render(q_, out, outR, BLOCK, [&](const mc::cells::live::Message&) { midi++; });
      const int64_t us = clock() - a;
      at_.store(stage_.position(), std::memory_order_release);
      r->renderUs += static_cast<uint64_t>(us);
      r->worstBlockUs = std::max<uint32_t>(r->worstBlockUs, static_cast<uint32_t>(us));
      r->most = std::max(r->most, stage_.sounding());
    }
    done_.store(true, std::memory_order_release);
    r->seconds = seconds;
    r->pressed = stage_.pressed();
    r->late = stage_.late();
    r->midi = midi;
    r->share = static_cast<float>(r->renderUs / (seconds * 1e6));
    r->ok = true;
  }

  // Once core 0 has stopped laying.
  void finish(LiveResult* r) const {
    r->layUs = layUs_;
    r->layShare = static_cast<float>(layUs_ / (r->seconds * 1e6));
    r->deepest = deepest_;
  }

 private:
  mc::cells::bytecode::Bytecode b_;
  mc::cells::Parser parser_;
  mc::cells::live::Score score_;
  mc::cells::live::Stage stage_;
  mc::cells::live::Cues q_;
  std::atomic<long> at_{0};
  std::atomic<bool> done_{false};
  uint64_t layUs_ = 0;
  size_t deepest_ = 0;
};

inline int liveLine(char* out, size_t n, const LiveResult& r) {
  if (!r.ok) return std::snprintf(out, n, "%-12s %-6s refused: %s", r.piece->id, r.stereo ? "stereo" : "mono", r.why.c_str());
  return std::snprintf(out, n, "%-12s %-6s core 1 %6.2f%%  core 0 %6.3f%%  (%zu voices, %4zu notes, %zu late, %zu MIDI messages; %zu sounding at most, %zu cues queued at most; the worst block %lu us of %lu)",
                       r.piece->id, r.stereo ? "stereo" : "mono", r.share * 100, r.layShare * 100, r.voices, r.pressed, r.late, r.midi, r.most, r.deepest, static_cast<unsigned long>(r.worstBlockUs),
                       static_cast<unsigned long>(BLOCK * 1000000L / RATE));
}

inline const char* LIVE_HEAD = "piece        played live, mono then stereo: the planner on core 0 a window ahead, the renderer on core 1 in blocks of 64, paced to the clock";

struct LiveSummary {
  const char* what = "live";
  const LiveResult* worst = nullptr;
  int played = 0, refused = 0;
  size_t late = 0;
  void add(const LiveResult& r) {
    if (!r.ok) return void(++refused);
    ++played;
    late += r.late;
    if (!worst || r.share > worst->share) worst = &r;
  }
  int text(char* out, size_t n) const {
    if (!worst) return std::snprintf(out, n, "%s: nothing played (%d refused)", what, refused);
    return std::snprintf(out, n, "%s: %.2f%% of core 1 for %s, the heaviest of %d played (%d refused); %zu notes late: %s", what, worst->share * 100, worst->piece->id, played,
                         refused, late, late == 0 ? "PASS" : "FAIL");
  }
};

}  // namespace cells_bench
