#pragma once
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstring>

#include "bytecode.h"
#include "parser.h"
#include "press.h"
#include "render.h"

// A cells instrument played polyphonically from its bytecode: the device's notes, each pressed on every one of the
// instrument's layers (a key presses one voice in cells, so a layered instrument is pressed layer by layer, each at
// its own octave over the first), mixed by a share per layer, its knobs turned from the device's macros. Lifted from
// vox-cell's engine (devices/voxcell/src/engine.h @ 8c9606e), where it began, for any device that plays a cells voice.
//
// What it keeps cheap on a microcontroller, each learnt on vox-cell's S3:
//   - knobs turned one at a time, the furthest first, at most one each TURN_GAP: a turn relays every note it touches;
//   - each layer's history let go every FORGET_GAP (Synth::forget: what a turn or a laid note keeps grows otherwise);
//   - a layer's tails beyond the held notes and `tails` more choked over 40 ms (a key change moves every note at once,
//     and each tail rings for seconds).
// begin() builds the interpreter's wave tables: seconds on an S3, so on the core that renders, before the sound starts.
// Pure: the device calls render() a block at a time, from one thread.
namespace mc::cells {

template <int LAYERS, int NOTES, int KNOBS, size_t MAX_BLOCK> class Voice {
public:
  static constexpr double TURN_GAP = 0.05, FORGET_GAP = 3;

  // The instrument in `code` (`size` bytes), layers named by `names` (`count` of them, LAYERS at most), at `rate`
  // frames a second. False (with `why`) where it can't be read or a layer doesn't press.
  bool begin(const uint8_t* code, size_t size, const char* const* names, int count, double rate, const char** why = nullptr) {
    ready = false;
    bytecode::Bytecode b;
    Parser parser;
    if (!b.read(code, size) || !parser.parse(b)) {
      if (why) *why = "the voice's bytecode doesn't read";
      return false;
    }
    layers = count < LAYERS ? count : LAYERS;
    for (int l = 0; l < layers; ++l) {
      Press press;
      VoiceSpec spec;
      if (!press.press(parser.cells, names[l], 0, &note[l], &spec) || !layer[l].begin(spec, rate, 1)) {
        if (why) *why = "a layer of the voice doesn't press";
        return false;
      }
      share[l] = 1;
      base[l] = note[l].freq;
    }
    this->rate = rate;
    ready = true;
    return true;
  }
  bool hasVoice() const { return ready; }

  // Knob k: the cell `cell` of layer `l` (a knob the instrument declares), turned toward `value` from the next block
  void knob(int k, int l, const char* cell) {
    if (k < 0 || k >= KNOBS) return;
    knobLayer[k] = l, knobCell[k] = cell, turned[k] = -1, wanted[k] = -1;
    if (k >= knobs) knobs = k + 1;
  }
  void turn(int k, float value) {
    if (k >= 0 && k < knobs) wanted[k] = value;
  }
  // Layer l's share of the mix, from the next block
  void mix(int l, float gain) {
    if (l >= 0 && l < layers) share[l] = gain;
  }

  // Note s (0 to NOTES - 1) pressed at MIDI `pitch`, `level` (cells' level: the device's curve already on it); a note
  // already sounding there is let go first. `staged`: a layer at a time, the first now and each next at the start of
  // the next render() (a layer's press is most of a millisecond on an S3: the three of a note at once were more than a
  // block of 64 frames), a block apart; a staged note not yet whole is made whole before another is pressed.
  void press(int s, float pitch, float level, bool staged = false) {
    if (!ready || s < 0 || s >= NOTES) return;
    while (stage.s >= 0) pressNext();
    release(s);
    for (int l = 0; l < layers; ++l) key[s][l] = 0;
    stage = {s, 440.0 * std::pow(2.0, (pitch - 69.0) / 12.0), level, 0};
    held[s] = true;
    pressNext();
    if (!staged)
      while (stage.s >= 0) pressNext();
  }
  // Whether a staged note is still to be pressed whole
  bool pressing() const { return stage.s >= 0; }
  void release(int s) {
    if (s < 0 || s >= NOTES || !held[s]) return;
    if (stage.s == s) stage.s = -1, presses = presses + 1;  // (staged: what it pressed so far let go, the rest not pressed)
    const uint64_t t0 = clock ? clock() : 0;
    const double at = seconds();
    for (int l = 0; l < layers; ++l)
      if (key[s][l]) layer[l].release(key[s][l], at);
    held[s] = false;
    releases = releases + 1;
    if (clock) releaseUs = releaseUs + static_cast<uint32_t>(clock() - t0);
  }

  // The tables its notes from MIDI `lo` to `hi` read, each layer at its own octave, moved to fast memory (Synth::warm):
  // once it has begun, before a note sounds; bytes moved
  // (a board's build alone: MC_CELLS_FAST; elsewhere nothing to move)
  size_t warm(float lo, float hi, bool (*isFast)(const void*)) {
#if MC_CELLS_FAST
    if (!ready) return 0;
    size_t moved = 0;
    const double loHz = 440.0 * std::pow(2.0, (lo - 69.0) / 12.0), hiHz = 440.0 * std::pow(2.0, (hi - 69.0) / 12.0);
    for (int l = 0; l < layers; ++l) moved += layer[l].warm(loHz * base[l] / base[0], hiHz * base[l] / base[0], isFast);
    return moved;
#else
    (void)lo, (void)hi, (void)isFast;
    return 0;
#endif
  }
  bool holding(int s) const { return s >= 0 && s < NOTES && held[s]; }
  int holding() const {
    int n = 0;
    for (int s = 0; s < NOTES; ++s) n += held[s];
    return n;
  }
  // Each layer's notes past `most` faded out over 40 ms (the oldest tails first)
  void choke(size_t most) {
    for (int l = 0; l < layers; ++l) layer[l].choke(most, 0.04);
  }
  // Every note bent by `semitones`
  void bend(float semitones) {
    for (int l = 0; l < layers; ++l) layer[l].bend(semitones);
  }

  // m frames (MAX_BLOCK at most), mono, written to `out`; then the knobs' turn and the history's forgetting
  MC_CELLS_HOT_CODE void render(float* __restrict out, size_t m) {
    std::memset(out, 0, m * sizeof(float));
    if (!ready) return;
    if (stage.s >= 0) pressNext();
    const uint64_t t0 = clock ? clock() : 0;
    turnKnobs();
    if (clock) turnUs = static_cast<uint32_t>(clock() - t0);
    for (int l = 0; l < layers; ++l) {
      const uint64_t t0 = clock ? clock() : 0;
      layer[l].render(scratch, static_cast<long>(m));
      const float g = share[l];
      for (size_t i = 0; i < m; ++i) out[i] += g * scratch[i];
      if (clock) layerUs[l] = static_cast<uint32_t>(clock() - t0);
    }
    frames += m;
  }
  double seconds() const { return static_cast<double>(frames) / rate; }
  // (each layer timed by the host's clock in microseconds, where it gives one: its last render's, in layerUs; rt/meter.h)
  uint64_t (*clock)() = nullptr;
  uint32_t layerUs[LAYERS] = {};
  uint32_t turnUs = 0;  // the knobs' turn and the history's forgetting, its last render's
  int layerCount() const { return layers; }
  volatile uint32_t presses = 0;  // notes pressed so far
  volatile uint32_t releases = 0;
  volatile uint32_t pressUs = 0, releaseUs = 0;  // their time so far, where the host gives a clock
  mc::cells::render::Synth& synth(int l) { return layer[l]; }

private:
  // The staged note's next layer pressed, at the time it is now
  void pressNext() {
    const uint64_t t0 = clock ? clock() : 0;
    const int l = stage.layer, s = stage.s;
    // (the layer's note as pressed in place: a copy is its name and every track's points, dozens of allocations)
    Pressed& n = note[l];
    n.at = seconds(), n.freq = stage.freq * (base[l] / base[0]);  // (each layer at its own octave over the first)
    n.level = stage.level;
    key[s][l] = layer[l].press(n);
    if (++stage.layer >= layers) stage.s = -1, presses = presses + 1;
    if (clock) pressUs = pressUs + static_cast<uint32_t>(clock() - t0);
  }
  struct Stage {
    int s = -1;  // the note being pressed (-1: none)
    double freq = 0;
    float level = 0;
    int layer = 0;  // its next layer
  } stage;

  void turnKnobs() {
    const double at = seconds();
    if (at - lastTurn >= TURN_GAP) {
      int far = -1;
      for (int k = 0; k < knobs; ++k)
        if (wanted[k] >= 0 && std::fabs(wanted[k] - turned[k]) >= 0.01f &&
            (far < 0 || std::fabs(wanted[k] - turned[k]) > std::fabs(wanted[far] - turned[far])))
          far = k;
      if (far >= 0) {
        layer[knobLayer[far]].knob(knobCell[far], wanted[far], at);
        turned[far] = wanted[far];
        lastTurn = at;
      }
    }
    if (at - lastForget >= FORGET_GAP) {
      for (int l = 0; l < layers; ++l) layer[l].forget();
      lastForget = at;
    }
  }

  bool ready = false;
  int layers = 0, knobs = 0;
  double rate = 48000;
  mc::cells::render::Synth layer[LAYERS];
  Pressed note[LAYERS];
  double base[LAYERS] = {};  // each layer's note as written: its octave over the first's
  float share[LAYERS] = {};
  int key[NOTES][LAYERS] = {};
  bool held[NOTES] = {};
  int knobLayer[KNOBS] = {};
  const char* knobCell[KNOBS] = {};
  float wanted[KNOBS] = {}, turned[KNOBS] = {};
  double lastTurn = -1, lastForget = 0;
  uint64_t frames = 0;
  float scratch[MAX_BLOCK];
};

}  // namespace mc::cells
