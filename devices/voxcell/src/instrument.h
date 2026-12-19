#pragma once
#include <cmath>
#include <cstdint>
#include <cstring>

#include "life.h"

// vox-cell, the instrument: a 24 x 24 field of the coloured Game of Life that is its score. A cell's
// colour is a degree of the scale (its pitch class), its row band a register, its column a place
// in the stereo field, its age how bright it sounds. Each generation the living cells are counted
// into notes (a degree in a band), the heaviest notes get the pad's voices, and each voice glides to
// its note's level, filter and pan. Fingers plant (a tap) and paint (a drag). The scheme is
// Sebastian's choice of 2026-12-19 (doc "vox-cell: touch control scheme", approved as proposed);
// this is its first step. Pure: no clock, no screen, no sound of its own; the device and
// tools/play_session.cpp drive it and read its targets.
namespace voxcell::instrument {

static constexpr int COLS = 24, ROWS = 24, CELLS = COLS * ROWS;
static constexpr int BANDS = 4, BAND_ROWS = ROWS / BANDS;  // four registers of six rows, low at the bottom
static constexpr int MAX_DEGREES = 7;
static constexpr int VOICES = 12;  // the Synth budget's pad

// A scale: its degrees as semitones above the root
struct Scale {
  const char* name;
  uint8_t count;
  uint8_t steps[MAX_DEGREES];
};
static constexpr Scale PENTATONIC_MINOR = {"pentatonic minor", 5, {0, 3, 5, 7, 10}};

// What a voice is told, once a generation (or at once after a touch)
struct Target {
  int8_t note = -1;     // the note it plays (degree * BANDS + band), -1: none
  float pitch = 0;      // MIDI note
  float level = 0;      // 0 to 1
  float cutoff = 0.4f;  // the pad's filter, 0 to 1
  float pan = 0;        // -1 to 1
  float tau = 0.6f;     // seconds its level glides by
};

// One finger as the touch controller reports it, in screen pixels
struct Finger {
  uint8_t id;
  int16_t x, y;
  uint16_t size;
};

template <int SCREEN = 480> class Instrument {
public:
  static constexpr int CELL = SCREEN / COLS;
  static constexpr int NOTES = MAX_DEGREES * BANDS;
  static constexpr uint32_t GENERATION_MS = 900;  // six to a breath of 5.4 s
  static constexpr uint32_t TAP_MS = 300;         // a touch shorter than this that hardly moved is a tap
  static constexpr int TAP_SLOP = 12;             // pixels a tap may move

  Scale scale = PENTATONIC_MINOR;
  int root = 38;  // D2: the lowest band's root; each band an octave up

  // A soup, about `percent` of the cells alive in the scale's colours
  void begin(uint32_t seed, uint8_t percent = 18) {
    rng = seed ? seed : 1;
    std::memset(life.state, 0, sizeof(life.state));
    for (int i = 0; i < CELLS; ++i)
      if (Life<COLS, ROWS>::next(rng) % 100 < percent) life.state[i] = colourCell(Life<COLS, ROWS>::next(rng) % scale.count);
    std::memset(age, 0, sizeof(age));
    lastGen = 0;
    started = false;
    for (auto& t : targets) t = Target{};
    for (auto& v : since) v = 0;
    score(0, false);
  }

  // Every loop: the fingers down now, the time. True when the targets changed.
  bool update(const Finger* f, int n, uint32_t now) {
    if (!started) started = true, lastGen = now;
    bool touched = fingers(f, n, now);
    bool changed = touched;
    if (now - lastGen >= GENERATION_MS) {
      lastGen += GENERATION_MS;
      if (now - lastGen > 4 * GENERATION_MS) lastGen = now;  // a long stall: no catching up
      generation();
      changed = true;
    }
    sparkle *= 0.97f;  // a stroke's brightness fades over about a second at 50 loops a second
    if (changed) score(now, touched);
    return changed;
  }

  // The voices' targets, VOICES of them
  const Target* voices() const { return targets; }

  // A note's MIDI pitch: its degree in its band
  float pitchOf(int note) const {
    const int degree = note / BANDS, band = note % BANDS;
    return static_cast<float>(root + 12 * band + scale.steps[degree % scale.count]);
  }
  // A cell's pitch class (0 to 11), for its colour: the root plus its degree
  int pitchClassOf(uint8_t state) const { return (root + scale.steps[(state - 1) % scale.count]) % 12; }
  static int bandOf(int row) { return (ROWS - 1 - row) / BAND_ROWS; }

  Life<COLS, ROWS> life;
  uint8_t age[CELLS] = {};  // generations alive, to 255
  int generations = 0;
  float sparkle = 0;  // how bright the latest strokes make the pad, 0 to 1

private:
  struct Touch {
    bool down = false;
    uint8_t id = 0;
    uint32_t at = 0;
    int x0 = 0, y0 = 0, x = 0, y = 0, lastCell = -1;
    bool dragging = false;
    uint8_t colour = 0;  // a degree
  };

  uint8_t colourCell(uint32_t degree) const { return static_cast<uint8_t>(1 + degree % scale.count); }

  void generation() {
    uint8_t before[CELLS];
    std::memcpy(before, life.state, sizeof(before));
    life.step();
    for (int i = 0; i < CELLS; ++i)
      age[i] = !life.state[i] ? 0 : (before[i] == life.state[i] && age[i] < 255) ? age[i] + 1 : 0;
    ++generations;
  }

  // The fingers: new ones start a touch, gone ones end it (a tap if short and still), moving ones paint
  bool fingers(const Finger* f, int n, uint32_t now) {
    bool any = false;
    for (auto& t : touches) {
      if (!t.down) continue;
      int k = -1;
      for (int i = 0; i < n; ++i)
        if (f[i].id == t.id) k = i;
      if (k < 0) {  // lifted
        if (!t.dragging && now - t.at < TAP_MS) plant(t.x0, t.y0, t.colour), any = true;
        t.down = false;
        continue;
      }
      const int dx = f[k].x - t.x, dy = f[k].y - t.y;
      if (!t.dragging && (std::abs(f[k].x - t.x0) > TAP_SLOP || std::abs(f[k].y - t.y0) > TAP_SLOP)) t.dragging = true;
      if (t.dragging && (dx || dy)) {
        any |= stroke(t, f[k].x, f[k].y);
        const float speed = std::sqrt(static_cast<float>(dx * dx + dy * dy));  // pixels a loop
        sparkle = std::fmin(1.0f, sparkle + speed / 400.0f);
      }
      t.x = f[k].x, t.y = f[k].y;
    }
    for (int i = 0; i < n; ++i) {
      bool known = false;
      for (auto& t : touches) known |= t.down && t.id == f[i].id;
      if (known) continue;
      for (auto& t : touches)
        if (!t.down) {
          t = Touch{};
          t.down = true, t.id = f[i].id, t.at = now;
          t.x0 = t.x = f[i].x, t.y0 = t.y = f[i].y;
          t.colour = colourNear(t.x, t.y);
          break;
        }
    }
    return any;
  }

  // A touch's colour: the nearest living cell's within two cells, or else the next of the scale, so
  // taps on an empty field bring every note in turn rather than one
  uint8_t colourNear(int x, int y) {
    const int c = cellAt(x, y);
    if (c < 0) return lastColour;
    const int cx = c % COLS, cy = c / COLS;
    for (int r = 0; r <= 2; ++r)
      for (int dy = -r; dy <= r; ++dy)
        for (int dx = -r; dx <= r; ++dx) {
          if (std::abs(dx) != r && std::abs(dy) != r) continue;  // the ring at distance r
          const uint8_t st = life.state[((cy + dy + ROWS) % ROWS) * COLS + (cx + dx + COLS) % COLS];
          if (st) return lastColour = static_cast<uint8_t>((st - 1) % scale.count);
        }
    return lastColour = static_cast<uint8_t>((lastColour + 1) % scale.count);
  }

  static int cellAt(int x, int y) {
    if (x < 0 || y < 0 || x >= COLS * CELL || y >= ROWS * CELL) return -1;
    return (y / CELL) * COLS + x / CELL;
  }

  // A tap: a small random seed, five to seven cells of the 3 x 3 around it
  void plant(int x, int y, uint8_t colour) {
    const int c = cellAt(x, y);
    if (c < 0) return;
    const int cx = c % COLS, cy = c / COLS;
    int cells[9];
    for (int i = 0; i < 9; ++i) cells[i] = i;
    for (int i = 8; i > 0; --i) {
      const int j = static_cast<int>(Life<COLS, ROWS>::next(rng) % (i + 1));
      const int s = cells[i];
      cells[i] = cells[j], cells[j] = s;
    }
    const int count = 5 + static_cast<int>(Life<COLS, ROWS>::next(rng) % 3);
    for (int i = 0; i < count; ++i) set((cx + cells[i] % 3 - 1 + COLS) % COLS, (cy + cells[i] / 3 - 1 + ROWS) % ROWS, colour);
  }

  // A drag: every cell the finger crosses comes alive in its colour
  bool stroke(Touch& t, int x, int y) {
    const int c = cellAt(x, y);
    if (c < 0 || c == t.lastCell) return false;
    t.lastCell = c;
    set(c % COLS, c / COLS, t.colour);
    return true;
  }

  void set(int x, int y, uint8_t colour) {
    const int i = y * COLS + x;
    life.state[i] = colourCell(colour);
    age[i] = 0;
  }

  // The field counted into notes, the heaviest given voices
  void score(uint32_t now, bool touched) {
    float mass[NOTES] = {}, sumX[NOTES] = {}, sumAge[NOTES] = {};
    for (int i = 0; i < CELLS; ++i) {
      const uint8_t s = life.state[i];
      if (!s) continue;
      const int note = ((s - 1) % scale.count) * BANDS + bandOf(i / COLS);
      mass[note] += 1;
      sumX[note] += static_cast<float>(i % COLS);
      sumAge[note] += age[i];
    }
    // the VOICES heaviest notes (ties to the lower note), a minimum of 1 cell
    bool wanted[NOTES] = {};
    for (int v = 0; v < VOICES; ++v) {
      int best = -1;
      for (int nt = 0; nt < NOTES; ++nt)
        if (!wanted[nt] && mass[nt] > 0 && (best < 0 || mass[nt] > mass[best])) best = nt;
      if (best < 0) break;
      wanted[best] = true;
    }
    const float tau = touched ? 0.15f : 0.6f;
    // voices playing a wanted note keep it; the rest fade, and are free once faded
    bool held[NOTES] = {};
    for (int v = 0; v < VOICES; ++v) {
      Target& t = targets[v];
      if (t.note >= 0 && wanted[t.note]) {
        held[t.note] = true;
        aim(t, mass, sumX, sumAge, tau);
        since[v] = 0;
      } else if (t.note >= 0) {
        if (t.level > 0) since[v] = now ? now : 1;
        t.level = 0, t.tau = 0.6f;
        if (since[v] && now - since[v] >= FADED_MS) t.note = -1, since[v] = 0;
      }
    }
    for (int nt = 0; nt < NOTES; ++nt) {
      if (!wanted[nt] || held[nt]) continue;
      for (int v = 0; v < VOICES; ++v)
        if (targets[v].note < 0) {
          targets[v].note = static_cast<int8_t>(nt);
          targets[v].pitch = pitchOf(nt);
          aim(targets[v], mass, sumX, sumAge, tau);
          break;
        }
    }
  }

  void aim(Target& t, const float* mass, const float* sumX, const float* sumAge, float tau) {
    const int nt = t.note;
    const float m = mass[nt];
    t.level = std::fmin(1.0f, std::sqrt(m / 12.0f));  // a dozen cells is a full voice
    const float youth = 1.0f / (1.0f + sumAge[nt] / m / 8.0f);
    t.cutoff = std::fmin(0.85f, 0.3f + 0.3f * youth + 0.25f * sparkle);
    t.pan = 0.8f * ((sumX[nt] / m) / (COLS - 1) * 2.0f - 1.0f);
    t.tau = tau;
  }

  static constexpr uint32_t FADED_MS = 2500;  // a released voice's note is free after this (4 taus)
  Target targets[VOICES];
  uint32_t since[VOICES] = {};
  Touch touches[5];
  uint8_t lastColour = 0;
  uint32_t rng = 1, lastGen = 0;
  bool started = false;
};

}  // namespace voxcell::instrument
