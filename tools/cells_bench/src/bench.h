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
// Pure: the clock is passed in (esp_timer_get_time on a board, std::chrono on the computer).
#pragma once

#include <microcell/cells/bytecode.h>
#include <microcell/cells/parser.h>
#include <microcell/cells/press.h>
#include <microcell/cells/render.h>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <memory>
#include <string>

#include "instruments.h"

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

}  // namespace cells_bench
