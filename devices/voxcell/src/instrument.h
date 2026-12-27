#pragma once
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <cstring>

#include "grains.h"
#include "life.h"
#include "living.h"
#include "perc.h"
#include <microcell/rhythm/tap_rhythm.h>

#include "room.h"

// vox-cell, the instrument: a 24 x 24 field of the coloured Game of Life that is its score. A cell's
// colour is a degree of the scale (its pitch class), its row band a register, its column a place
// in the stereo field, its age how bright it sounds. Each generation the living cells are counted
// into notes (a degree in a band), the heaviest notes get the pad's voices, and each voice glides to
// its note's level, filter and pan; the rule's births ring as grains, the breath's first generation
// thumps. Fingers plant, paint and shape it, and MIDI notes plant seeds. The scheme is Sebastian's
// choice of 2026-12-19 (doc "vox-cell: touch control scheme", approved as proposed). Pure: no clock, no screen, no sound of its own; the device and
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
static constexpr Scale SCALES[] = {
    PENTATONIC_MINOR,
    {"pentatonic major", 5, {0, 2, 4, 7, 9}},
    {"dorian", 7, {0, 2, 3, 5, 7, 9, 10}},
    {"lydian", 7, {0, 2, 4, 6, 7, 9, 11}},
    {"whole tone", 6, {0, 2, 4, 6, 8, 10}},
};
static constexpr int SCALE_COUNT = sizeof(SCALES) / sizeof(SCALES[0]);

// A mood: a rule (masks of neighbour counts) and how it sounds
struct Mood {
  const char* name;
  uint16_t birth, survive;
  float cutoff;       // added to every voice's filter
  float level;        // the pad's level, 0 to 1
  float tau;          // how slowly the voices follow, a factor on the glides
  float decay, wet;   // the reverb
  float grain;        // the births' grains' level, 0 to 1 (0: none)
  grains::Kind kind;  // what they ring like (a pluck in the lower two bands where it is Bell: see births())
  float shimmer;      // the reverb's octave-up feedback
  float pulse;        // the breath's thump at its loudest, 0 to 1
  bool carve;         // a rule that settles into a still maze: a spawn blasts a hole for its glider
};
static constexpr uint16_t B(int a, int b = -1, int c = -1, int d = -1, int e = -1) {
  return static_cast<uint16_t>((a >= 0 ? 1u << a : 0) | (b >= 0 ? 1u << b : 0) | (c >= 0 ? 1u << c : 0) | (d >= 0 ? 1u << d : 0) |
                               (e >= 0 ? 1u << e : 0));
}
static constexpr Mood MOODS[] = {
    // Conway's Life: drones, pulses, melodies; glass grains
    {"garden", B(3), B(2, 3), 0.0f, 1.0f, 1.0f, 0.90f, 0.50f, 0.45f, grains::Kind::Glass, 0.2f, 0.6f, false},
    // HighLife: replicators, longer echoes
    {"tide", B(3, 6), B(2, 3), -0.05f, 0.9f, 1.5f, 0.93f, 0.60f, 0.35f, grains::Kind::Glass, 0.3f, 0.5f, false},
    // a maze: deep held drones, few grains
    {"moss", B(3), B(1, 2, 3, 4, 5), -0.15f, 0.8f, 2.5f, 0.92f, 0.45f, 0.15f, grains::Kind::Bell, 0.1f, 0.7f, true},
    // Seeds: no pad, bells and plucks only
    {"rain", B(2), 0, 0.25f, 0.0f, 0.25f, 0.88f, 0.65f, 0.6f, grains::Kind::Bell, 0.25f, 0.0f, false},
    // Diamoeba: swelling chords
    {"coral", B(3, 5, 6, 7, 8), B(5, 6, 7, 8), 0.05f, 0.85f, 1.8f, 0.91f, 0.55f, 0.3f, grains::Kind::Glass, 0.15f, 0.6f, false},
};
static constexpr int MOOD_COUNT = sizeof(MOODS) / sizeof(MOODS[0]);

// A field kept: its cells (a degree each, 0 dead), its mood, scale, key and rate
struct Scene {
  uint8_t version = 1;
  uint8_t mood = 0, scale = 0, key = 0;
  uint16_t generationMs = 900;
  uint8_t cells[COLS * ROWS] = {};
};

// What a voice is told, once a generation (or at once after a touch)
struct Target {
  int8_t note = -1;     // the note it plays (degree * BANDS + band), -1: none
  float pitch = 0;      // MIDI note
  float level = 0;      // 0 to 1
  float cutoff = 0.4f;  // the pad's filter, 0 to 1
  float pan = 0;        // -1 to 1
  float tau = 0.6f;     // seconds its level glides by
};

// A birth's grain: when (ms into the generation), its pitch, level, pan and kind
struct Grain {
  uint16_t delayMs;
  float pitch, level, pan;
  grains::Kind kind;
};
static constexpr int MAX_GRAINS = 8;  // a generation's: the rest of its births are dropped

// What a generation rang: its grains and the breath's thump (pulse 0: none)
static constexpr int MAX_HITS = 6;  // the scan line's strikes a loop at most
struct Events {
  Grain grain[MAX_GRAINS];
  int grains = 0;
  float pulse = 0, pulsePitch = 0;
  perc::Strike hit[MAX_HITS];  // the scan line's, struck now
  int hits = 0;
};

// What a gesture just did, for the device to say on screen
enum class Did : uint8_t { None, Glider, Brush, Rate, Key, Exhale, Freeze, Thaw, Clear, Drums, Seed, Draw, Move, Check, Cluster, Lock };
// Each one's gesture and its effect, as the screen and the README name them
struct DidName {
  const char *gesture, *effect;
};
inline constexpr DidName DID_NAMES[] = {
    {"", ""},           {"Hold", "Spawn"},        {"Hold", "Paint"},   {"Spread", "Tempo"},
    {"Twist", "Key"},   {"Swipe", "Exhale"},      {"Palm", "Freeze"},  {"Palm", "Thaw"},
    {"Double Swipe", "Clear"}, {"Tap a Rhythm", "Beat"}, {"Tap", "Seed"}, {"Drag", "Draw"},
    {"Two-Finger Drag", "Move"}, {"Tap", "Soundcheck"}, {"Tap a Rhythm", "Cluster"}, {"Tap a Rhythm", "Locked In"},
};
static constexpr int DIDS = sizeof(DID_NAMES) / sizeof(DID_NAMES[0]);

// A finger on the field as the instrument reads it, for the device to draw: where, in which colour,
// whether it holds (a living brush) and how hard, and whether it is part of a hand's gesture
struct Contact {
  int16_t x, y;
  uint8_t colour;  // a degree
  bool holding, gesture;
  float pressure;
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
  static constexpr uint32_t GENERATION_MS = 900;  // the default: six to a breath of 5.4 s
  static constexpr uint32_t MIN_GENERATION_MS = 250, MAX_GENERATION_MS = 4000;  // a pinch's range
  static constexpr int BREATH = 6;                 // generations a breath
  static constexpr int SWEEP = BREATH / 2;         // generations the scan line takes across the field
  static constexpr uint32_t QUICK_MS = 200;        // a touch lifted this soon that hardly moved, of no other gesture: a tap
  static constexpr int TAP_SLOP = 20;              // pixels a tap may move (the GT911 reads a quick tap a little apart)
  static constexpr uint32_t HOLD_MS = 300;         // still this long: a hold
  static constexpr int MOVE_PX = 24;               // two fingers dragged together this far: a move
  static constexpr float MOVE_REACH = 2.3f;        // cells round the hand a move pushes (and what is in their way)
  static constexpr uint32_t FREEZE_MS = 1200;      // four fingers or more held this long freeze the field (a palm)
  static constexpr int PALM = 4;
  static constexpr int SWIPE = 80;                 // pixels three fingers travel to exhale
  // Finger drumming (tap-rhythm): its beat BEAT_MIN_MS to BEAT_MAX_MS; a hit near the beat pulls the generations' phase
  static constexpr uint32_t BEAT_MIN_MS = 150, BEAT_MAX_MS = 1500;
  static constexpr float BEAT_AGREE = 0.12f;
  static constexpr float BEAT_PULL = 0.1f;   // how far each hit pulls the tempo and the phase toward itself
  static constexpr int QUIET_BEATS = 8;      // two bars of four without a hit end it
  static constexpr float DRUM_LEVEL = 0.9f;  // a hit's level: under the pads' peaks, as played (gentle)
  static constexpr float TAP_NOTE = 0.3f;    // a soundcheck's note (a grain at the place's note), its level

  Scale scale = PENTATONIC_MINOR;
  int scaleIndex = 0, moodIndex = 0;
  int root = 38;  // D2: the lowest band's root; each band an octave up
  int key = 0;    // semitones the field is transposed by (a two-finger turn moves it by fifths)
  uint32_t generationMs = GENERATION_MS;
  bool frozen = false;
  int keyVersion = 0;  // changes with the key: the colours are drawn anew

  // A soup, about `percent` of the cells alive in the scale's colours
  void begin(uint32_t seed, uint8_t percent = 18) {
    rng = seed ? seed : 1;
    clearClusters();
    std::memset(life.state, 0, sizeof(life.state));
    for (int i = 0; i < CELLS; ++i)
      if (Life<COLS, ROWS>::next(rng) % 100 < percent) life.state[i] = colourCell(Life<COLS, ROWS>::next(rng) % scale.count);
    std::memset(age, 0, sizeof(age));
    lastGen = 0;
    started = false;
    key = 0, generationMs = GENERATION_MS, frozen = false, exhaling = 0;
    life.birth = MOODS[moodIndex].birth, life.survive = MOODS[moodIndex].survive;
    for (auto& t : targets) t = Target{};
    for (auto& v : since) v = 0;
    score(0, false);
  }

  // Every loop: the fingers down now, the time. True when the targets changed.
  bool update(const Finger* f, int n, uint32_t now) {
    if (!started) started = true, lastGen = now, lastNow = now;
    const uint32_t dt = now - lastNow;
    lastNow = now;
    rest(n > 0, now, dt);
    bool touched = fingers(f, n, now);
    bool changed = touched;
    const uint32_t gen = period();
    if (now - lastGen >= gen) {
      lastGen += gen;
      ++steps;
      if (now - lastGen > 4 * gen) lastGen = now;  // a long stall: no catching up
      if (!frozen) generation(), changed = true;
    }
    if (!frozen) scan(now);
    drums(now, dt);
    sparkle *= 0.97f;  // a stroke's brightness fades over about a second at 50 loops a second
    hurry *= 0.985f;   // and its hurry over about two
    spring(now);
    if (changed) score(now, touched);
    return changed;
  }

  // The voices' targets, VOICES of them
  const Target* voices() const { return targets; }
  // What rang since the last call (the latest generation's grains, the breath's thump), then cleared
  Events takeEvents() {
    const Events e = events;
    events = Events{};
    return e;
  }

  // MIDI in: a note plants a seed in its colour (the scale's nearest degree) and register (its octave
  // over the root, the lowest and highest bands taking what is beyond), somewhere in that band
  void noteIn(int midiNote, int velocity) {
    if (velocity <= 0) return;
    const int pc = ((midiNote - root - key) % 12 + 12) % 12;
    int best = 0, bestD = 12;
    for (int d = 0; d < scale.count; ++d) {
      const int a = std::abs(pc - scale.steps[d]), dist = a < 12 - a ? a : 12 - a;
      if (dist < bestD) best = d, bestD = dist;
    }
    int band = (midiNote - root) / 12;
    band = band < 0 ? 0 : band >= BANDS ? BANDS - 1 : band;
    const int col = static_cast<int>(Life<COLS, ROWS>::next(rng) % COLS);
    // a row inside the band, so the seed's 3 x 3 stays in it
    const int row = ROWS - 1 - (band * BAND_ROWS + 1 + static_cast<int>(Life<COLS, ROWS>::next(rng) % (BAND_ROWS - 2)));
    plant(col * CELL + CELL / 2, row * CELL + CELL / 2, static_cast<uint8_t>(best));
    wake(lastNow);
    sparkle = std::fmin(1.0f, sparkle + 0.2f + 0.4f * static_cast<float>(velocity) / 127.0f);
    lastColour = static_cast<uint8_t>(best);
    score(lastNow, true);
  }
  // MIDI in: CC 1, the rate: 0 the slowest generation, 127 the fastest (on a log scale; the default near 68)
  void rateIn(int value) { setRate(static_cast<float>(value < 0 ? 0 : value > 127 ? 127 : value) / 127.0f); }
  const Mood& mood() const { return MOODS[moodIndex]; }

  void setMood(int m) {
    moodIndex = (m % MOOD_COUNT + MOOD_COUNT) % MOOD_COUNT;
    life.birth = MOODS[moodIndex].birth, life.survive = MOODS[moodIndex].survive;
    ++moodVersion;
    score(lastNow, true);
  }
  // Another scale: each cell keeps its degree, folded into the new scale's count
  void setScale(int i) {
    scaleIndex = (i % SCALE_COUNT + SCALE_COUNT) % SCALE_COUNT;
    scale = SCALES[scaleIndex];
    for (auto& c : life.state)
      if (c) c = colourCell(c - 1);
    lastColour %= scale.count;
    ++keyVersion;
    retune();
  }
  Scene snapshot() const {
    Scene sc;
    sc.mood = static_cast<uint8_t>(moodIndex), sc.scale = static_cast<uint8_t>(scaleIndex), sc.key = static_cast<uint8_t>(key);
    sc.generationMs = static_cast<uint16_t>(generationMs);
    std::memcpy(sc.cells, life.state, sizeof(sc.cells));
    return sc;
  }
  bool load(const Scene& sc) {
    if (sc.version != 1) return false;
    setScale(sc.scale);
    key = sc.key % 12;
    generationMs = sc.generationMs < MIN_GENERATION_MS ? MIN_GENERATION_MS : sc.generationMs > MAX_GENERATION_MS ? MAX_GENERATION_MS : sc.generationMs;
    clearClusters();
    std::memcpy(life.state, sc.cells, sizeof(sc.cells));
    for (auto& c : life.state)
      if (c) c = colourCell(c - 1);
    std::memset(age, 0, sizeof(age));
    frozen = false, exhaling = 0;
    ++keyVersion;
    setMood(sc.mood);
    retune();
    return true;
  }
  int moodVersion = 0;  // changes with the mood: the engine's reverb follows
  Did did = Did::None;  // the latest gesture's doing
  int didVersion = 0;   // changes with each
  int16_t didX = 0, didY = 0;  // where: the finger's, or the hand's middle
  int16_t didDX = 0, didDY = 0;  // a swipe's way (pixels the hand travelled)
  // A pinch's elastic bend of every pitch (semitones): pulled with the span while two fingers spread or close,
  // springing back (past zero and back) once they lift
  float bend = 0;
  // How much a drag hurries the generations along (0 to 1): fast strokes quicken the pulse, which slows back after
  float hurry = 0;
  // A generation's length now: generationMs, quickened by a drag
  uint32_t period() const { return static_cast<uint32_t>(static_cast<float>(generationMs) / (1.0f + 0.8f * hurry)); }
  void told(Did d) {
    int x = 0, y = 0;
    centroid(x, y);
    told(d, x, y);
  }
  void told(Did d, int x, int y) { did = d, didX = static_cast<int16_t>(x), didY = static_cast<int16_t>(y), ++didVersion; }
  // The latest tap (a seed planted, or a glider launched): where and in which colour, and a count
  int tapVersion = 0, tapX = 0, tapY = 0;
  uint8_t tapColour = 0;
  // The fingers on the field now, five at most; returns how many
  int contacts(Contact* out) const {
    int n = 0;
    for (const auto& t : touches)
      if (t.down) out[n++] = {static_cast<int16_t>(t.x), static_cast<int16_t>(t.y), t.colour, t.holding, gesture, t.pressure};
    return n;
  }
  // Where the breath is, 0 to 1: its first generation (the thump) at 0, its last ending at 1
  float breath(uint32_t now) const {
    float within = static_cast<float>(now - lastGen) / static_cast<float>(period());
    within = within < 0 ? 0 : within > 1 ? 1 : within;
    return (static_cast<float>(steps % BREATH) + within) / BREATH;
  }
  uint32_t steps = 0;  // generations' times passed, frozen or not
  living::Field field;        // the last generation's, counted
  uint8_t bornMask[CELLS] = {};  // its births
  int scanCol = -1;              // the scan line's column
  // One field for melody and percussion. Every place on the field has a sound: its note (the colour of the cells
  // round it, else the scale walked left to right; its row band the register) and its drum (four sounds as vectors
  // blended continuously by where it is: low and round at the bottom, high and bright at the top, tuned to that
  // note). A tap sounds the place (a soundcheck) and changes nothing; a held finger spawns or draws melodic cells;
  // and a tapped rhythm becomes a cluster of rhythm cells that carries it, living under the same rule as the melodic
  // ones, so a rhythm lives on the field as notes do.
  // The rhythm is recovered by tap-rhythm (lib microcell/rhythm/tap_rhythm.h, docs/tap-rhythm.md): every tap is a
  // tap to it, on the channel of its part (taps within PART_PX of each other). A touch is taken as a tap at its
  // landing, and taken back if it lasts past QUICK_MS, moves or turns out a hand's gesture; it sounds when it lifts.
  // Once the taps are evidently a rhythm (START_BITS saved over taps at random) the field's generation follows its
  // beat (two under MIN_GENERATION_MS), and a step the rhythm is surest of (AHEAD) a part plays on time while still
  // played, the player's tap landing just after it (ABSORB_MS) being that hit. Locked in (a part's pattern has come
  // round once since the player took it up) the part drops its cluster where it is played (drop()): a glider of
  // rhythm cells, heading away from the field's middle, held while the player goes on, pulsing with the steps the
  // part plays and following the pattern as the playing varies it (take()). The moment the player stops (a step the
  // rhythm was sure of passes unstruck on its channel: missed()) the cluster keeps the pattern as last heard and plays
  // it by itself from the step missed (let()), so the rhythm goes on without a gap. Rhythm cells are cells of the Game of Life like the melodic ones,
  // on the same grid under the same rule: they live, die and are born, and a cell born of rhythm cells (most of its
  // parents of one cluster) joins that cluster. As a melodic cluster's cells share a note (and a voice), a rhythm
  // cluster's cells share a pattern and the drum sounds of where it was played: on each step the pattern strikes,
  // the cluster sounds that step's drum and note as they were tapped, as loud as the cluster is big, panned and
  // echoing from where its cells are now, and its cells pulse. A cluster whose cells all die is gone, and its rhythm
  // with it. Tapping near a cluster's part again holds the cluster again: it follows the new playing, and plays that
  // once it stops. With evolve (a drum knob) each step plays as likely as it was played, now and then lending some of
  // itself to a neighbour.
  using Rhythm = mc::rhythm::TapRhythm<4>;
  static constexpr float START_BITS = 12.0f;  // the evidence that starts the drums (tap-rhythm's bench: 0.3 % of random taps)
  static constexpr float AHEAD = 0.92f;
  static constexpr uint32_t ABSORB_MS = 80;
  bool drumming = false;
  uint32_t beatMs = 0;
  static constexpr int PARTS = 4, GAPS = 6, LOOP = 32;
  static constexpr int PART_PX = 120;
  static constexpr uint32_t TAKE_GAP_MS = 2000;  // a part quiet this long: its next tap begins a new take
  static constexpr uint8_t LOOP_ON = 115;  // 0.45 of 255: a step that plays when nothing evolves
  Rhythm rhythm;
  struct Part {
    float x = 0, y = 0;
    uint32_t last = 0;  // its latest hit (0: none)
    uint16_t gap[GAPS] = {};
    int gaps = 0;
    float heavy = 0, light = 0;
    bool live = false;             // played by the player now
    uint32_t since = 0;            // when the player took it up: the first tap of this take
    uint32_t spokeAt = 0;          // when it played a step ahead of the player (0: none waiting for its hit)
    int32_t heard = INT32_MIN;     // the rhythm's latest step it sounded while live (a step sounds once)
    int8_t cluster = -1;           // the cluster its pattern became (-1: none)
    // where (and in which colour) each step of the rhythm's loop was last struck
    int16_t px[LOOP] = {}, py[LOOP] = {};
    uint8_t pc[LOOP] = {};
    bool placed[LOOP] = {};
  };
  Part parts[PARTS];
  // A cluster: a rhythm on the field. Its loop of `period` steps on its own grid (step n at timeOf(n)), its beat (steps),
  // its character (how its part was played), each step's weight and where (and in which colour) it was tapped; its
  // cells are those whose tileOf is its index + 1.
  static constexpr int CLUSTERS = 8;
  struct Cluster {
    bool used = false;
    bool held = false;  // its part is being played again: silent until that stops
    int period = 0, beat = 4;
    uint32_t anchor = 0;
    float step = 0, swing = 0;
    int32_t next = 0;
    float heavy = 0, light = 0;
    int16_t cx = 0, cy = 0;  // where it began, a cell
    uint8_t weight[LOOP] = {};
    int16_t sx[LOOP] = {}, sy[LOOP] = {};
    uint8_t colour[LOOP] = {};
    int position(int32_t n) const {
      const int j = static_cast<int>(n % period);
      return j < 0 ? j + period : j;
    }
    uint32_t timeOf(int32_t n) const {
      return anchor + static_cast<uint32_t>(static_cast<int32_t>(std::lround(static_cast<float>(n) * step + ((n & 1) ? swing : 0.0f))));
    }
  };
  Cluster clusters[CLUSTERS];
  uint8_t tileOf[CELLS] = {};      // each cell's rhythm cluster + 1, 0: a melodic cell (or none)
  uint8_t flash[CELLS] = {};       // a rhythm cell's pulse: 255 as its cluster strikes, its beat less; falling over FLASH_MS
  static constexpr uint32_t FLASH_MS = 300;
  int tiles(int k) const {
    int n = 0;
    for (int i = 0; i < CELLS; ++i) n += tileOf[i] == k + 1;
    return n;
  }
  // The drums' knobs (rings::Drum), 0 to 1: level, tone (an octave either way), decay, snap (noise), evolve
  float drumKnob[5] = {0.5f, 0.5f, 0.5f, 0.5f, 0.3f};
  // The melody's level (the field's pads, voice and grains, and its light), 0 to 1 (prefs "melody")
  float melody = 1;
  // The four sounds' weights at (x, y): bilinear, straight across the field (no region is any one's)
  static void cornerWeights(int x, int y, float (&w)[4]) {
    const auto lin = [](float t) { return t < 0 ? 0.0f : t > 1 ? 1.0f : t; };
    const float u = lin(static_cast<float>(x) / SCREEN), v = lin(static_cast<float>(y) / SCREEN);  // v: 1 at the bottom
    w[perc::KICK] = (1 - u) * v, w[perc::SNARE] = u * v, w[perc::HAT] = (1 - u) * (1 - v), w[perc::PERC] = u * (1 - v);
  }
  // The sound weighing most at (x, y): its General MIDI note's
  static int cornerAt(int x, int y) {
    float w[4];
    cornerWeights(x, y, w);
    int best = 0;
    for (int c = 1; c < 4; ++c)
      if (w[c] > w[best]) best = c;
    return best;
  }
  bool percussion = true;        // the scan line strikes (prefs "perc")
  uint32_t fieldVersion = 0;  // grows with each count
  // The rate as 0 (the slowest) to 1 (the fastest), as a fader shows it, and set from one
  float rate() const {
    return std::log(static_cast<float>(MAX_GENERATION_MS) / generationMs) / std::log(static_cast<float>(MAX_GENERATION_MS) / MIN_GENERATION_MS);
  }
  void setRate(float v) {
    v = v < 0 ? 0 : v > 1 ? 1 : v;
    generationMs = static_cast<uint32_t>(MAX_GENERATION_MS * std::pow(static_cast<float>(MIN_GENERATION_MS) / MAX_GENERATION_MS, v) + 0.5f);
  }

  // A cell alive in a colour (a degree), as it was drawn: the boot's icon
  void place(int col, int row, uint8_t degree) { set((col % COLS + COLS) % COLS, (row % ROWS + ROWS) % ROWS, degree % scale.count); }
  // A note's MIDI pitch: its degree in its band
  float pitchOf(int note) const {
    const int degree = note / BANDS, band = note % BANDS;
    return static_cast<float>(root + 12 * band + (key + scale.steps[degree % scale.count]) % 12);
  }
  static int bandOf(int row) { return (ROWS - 1 - row) / BAND_ROWS; }

  Life<COLS, ROWS> life;
  uint8_t age[CELLS] = {};  // generations alive, to 255
  int generations = 0;
  float sparkle = 0;  // how bright the latest strokes make the pad, 0 to 1

private:
  struct Touch {
    bool down = false;
    uint8_t id = 0;
    uint32_t at = 0, stillSince = 0;
    int x0 = 0, y0 = 0, x = 0, y = 0, lastCell = -1;
    int hx = 0, hy = 0;     // where it began holding
    bool dragging = false;  // moved past the tap's slop
    bool holding = false;   // held still (its hit taken back): lifted there a glider
    int8_t part = -1;       // the part its landing tapped (-1: none, or taken back: not a tap)
    bool absorbed = false;  // its part played its step just before it landed: that was its hit
    bool partLive = false, clusterHeld = false;  // its part as it was before it landed (given back if no tap)
    uint8_t colour = 0;     // a degree
    uint8_t first = 0;      // its colour when it landed
    uint16_t size0 = 0;
    float pressure = 0;     // 0 to 1, from its contact size
    int colour0() const { return first; }
  };

  uint8_t colourCell(uint32_t degree) const { return static_cast<uint8_t>(1 + degree % scale.count); }

  void generation() {
    uint8_t before[CELLS];
    std::memcpy(before, life.state, sizeof(before));
    life.step();
    inherit(before);
    // the exhale: over one breath, every cell goes; a share of those left each generation
    if (exhaling > 0) {
      for (int i = 0; i < CELLS; ++i)
        if (life.state[i] && Life<COLS, ROWS>::next(rng) % exhaling == 0) life.state[i] = 0;
      --exhaling;
    }
    // at rest: the field dissolves as an exhale does, over REST_BREATHS breaths
    if (restLeft > 0) {
      for (int i = 0; i < CELLS; ++i)
        if (life.state[i] && Life<COLS, ROWS>::next(rng) % restLeft == 0) life.state[i] = 0;
      --restLeft;
    }
    tidy();
    for (int i = 0; i < CELLS; ++i)
      age[i] = !life.state[i] ? 0 : (before[i] == life.state[i] && age[i] < 255) ? age[i] + 1 : 0;
    counted(before);
    births();
    // the breath's first generation: a thump, as loud as the field is busy, silent while it is sparse
    if (generations % BREATH == 0) {
      int alive = 0;
      for (int i = 0; i < CELLS; ++i) alive += life.state[i] ? 1 : 0;
      const float busy = std::fmin(1.0f, std::fmax(0.0f, static_cast<float>(alive - PULSE_FROM) / PULSE_SPAN));
      events.pulse = busy * MOODS[moodIndex].pulse;
      events.pulsePitch = static_cast<float>(root - 12 + key % 12);
    }
    ++generations;
  }

  // The rhythm cells after a generation: a survivor stays in its cluster, a newborn joins the cluster most of its
  // parents are of (melodic parents counting as one more kind; a tie to the melody), the dead let go
  void inherit(const uint8_t* before) {
    static uint8_t was[CELLS];
    std::memcpy(was, tileOf, sizeof(was));
    for (int y = 0; y < ROWS; ++y)
      for (int x = 0; x < COLS; ++x) {
        const int i = y * COLS + x;
        if (!life.state[i]) {
          tileOf[i] = 0;
          continue;
        }
        if (before[i]) continue;  // a survivor
        uint8_t count[CLUSTERS + 1] = {};
        for (int dy = -1; dy <= 1; ++dy)
          for (int dx = -1; dx <= 1; ++dx) {
            const int j = ((y + dy + ROWS) % ROWS) * COLS + (x + dx + COLS) % COLS;
            if ((dx || dy) && before[j]) ++count[was[j]];
          }
        int best = 0;
        for (int k = 1; k <= CLUSTERS; ++k)
          if (count[k] > count[best]) best = k;
        tileOf[i] = static_cast<uint8_t>(best);
      }
  }

  // The generation's field for the living macros (living.h): the living, the born, the dead, the lowest
  // band's living and the living's mean age
  void counted(const uint8_t* before) {
    living::Field f;
    int ages = 0;
    for (int i = 0; i < CELLS; ++i) {
      const bool now = life.state[i] != 0, was = before[i] != 0;
      f.alive += now, f.born += now && !was, f.died += was && !now;
      if (now) ages += age[i], f.low += i / COLS >= ROWS - BAND_ROWS;
    }
    f.meanAge = f.alive ? static_cast<float>(ages) / static_cast<float>(f.alive) : 0;
    field = f;
    ++fieldVersion;
    for (int i = 0; i < CELLS; ++i) bornMask[i] |= life.state[i] && !before[i];  // until the line reaches it
  }

public:
  // The percussion's scan line (perc.h): through the columns once in SWEEP generations (twice a breath),
  // each column it reaches struck where a cell was born since it last passed (above the lowest band: the
  // topmost living one, in the mood's kit for its band) and, four times a sweep, the lowest band
  // thumping while it lives
  int scanColumn() const { return scanCol; }
  void scan(uint32_t now) {
    float within = static_cast<float>(now - lastGen) / static_cast<float>(period());
    within = within < 0 ? 0 : within > 0.999f ? 0.999f : within;
    const int col = static_cast<int>((static_cast<float>(steps % SWEEP) + within) / SWEEP * COLS);
    if (scanCol < 0) scanCol = col;
    for (int guard = 0; scanCol != col && guard < COLS; ++guard) {
      scanCol = (scanCol + 1) % COLS;
      strike(scanCol);
    }
  }
  void strike(int c) {
    const perc::Kit& kit = perc::KITS[moodIndex % 5];
    if (kit.level <= 0 || !percussion) return std::memset(bornMask, 0, sizeof(bornMask)), void();
    const float pan = 0.9f * (static_cast<float>(c) / (COLS - 1) * 2.0f - 1.0f);
    bool struck = false;
    for (int r = 0; r < ROWS - BAND_ROWS; ++r) {
      const int i = r * COLS + c;
      const bool born = bornMask[i];
      bornMask[i] = 0;
      if (struck || !born || !life.state[i] || tileOf[i]) continue;  // (a rhythm cell sounds its cluster's pattern)
      struck = true;
      const int band = bandOf(r);
      const perc::Body body = band == BANDS - 1 ? kit.top : kit.mid;
      const int note = ((life.state[i] - 1) % scale.count) * BANDS + band;
      addHit({static_cast<int16_t>(i), body, pitchOf(note) + 12.0f * perc::SHAPES[static_cast<int>(body)].octave, kit.level, pan});
    }
    if (kit.thump <= 0 || c % (COLS / 4)) return;
    int low = -1;
    for (int r = ROWS - BAND_ROWS; r < ROWS && low < 0; ++r)
      if (life.state[r * COLS + c]) low = r * COLS + c;
    if (low < 0 && field.low <= THUMP_LOW) return;
    const float pitch = low >= 0 ? pitchOf(((life.state[low] - 1) % scale.count) * BANDS + bandOf(low / COLS)) - 12.0f
                                 : static_cast<float>(root - 12 + key % 12);
    addHit({static_cast<int16_t>(low), perc::Body::Thump, pitch < 28 ? pitch + 12 : pitch, kit.level * kit.thump, pan * 0.3f});
  }
  void addHit(const perc::Strike& s) {
    if (events.hits < MAX_HITS) events.hit[events.hits++] = s;
  }

private:

  // The rule's newborn as grains: at most MAX_GRAINS of them (chosen evenly at random), each its note
  // an octave over the pad's, spread over the first two thirds of the generation
  void births() {
    const Mood& md = MOODS[moodIndex];
    if (md.grain <= 0) return;
    int pick[MAX_GRAINS];
    int k = 0, seen = 0;
    for (int b = 0; b < life.births; ++b) {
      const int i = life.born[b];
      if (!life.state[i] || tileOf[i]) continue;  // gone with the exhale, or a tile's place
      ++seen;
      if (k < MAX_GRAINS) pick[k++] = i;
      else {  // a reservoir: each birth as likely as the next
        const uint32_t j = Life<COLS, ROWS>::next(rng) % static_cast<uint32_t>(seen);
        if (j < MAX_GRAINS) pick[j] = i;
      }
    }
    // a few births ring out, a crowd of them each softer
    const float each = md.grain / std::sqrt(static_cast<float>(k > 2 ? k : 2) / 2.0f);
    const uint32_t spread = period() * 2 / 3;
    for (int g = 0; g < k && events.grains < MAX_GRAINS; ++g) {  // (events not yet taken: never past the end)
      const int i = pick[g];
      const int band = bandOf(i / COLS);
      const int note = ((life.state[i] - 1) % scale.count) * BANDS + band;
      Grain& gr = events.grain[events.grains++];
      gr.delayMs = static_cast<uint16_t>(Life<COLS, ROWS>::next(rng) % (spread + 1));
      gr.pitch = pitchOf(note) + 12;
      gr.level = each;
      gr.pan = 0.9f * (static_cast<float>(i % COLS) / (COLS - 1) * 2.0f - 1.0f);
      gr.kind = md.kind == grains::Kind::Bell && band < 2 ? grains::Kind::Pluck : md.kind;
    }
  }

  // The fingers. A finger lifted within QUICK_MS where it landed, of no hand's gesture, is a tap: its place sounded
  // (a soundcheck), a tap to the rhythm from its landing. One alone that moves past TAP_SLOP draws, at once, from
  // where it landed; one that stays HOLD_MS still is a hold: lifted where it is, it spawns a glider. Once a second lands the contact is a gesture of the
  // hand until every finger lifts: two dragged together move what is under them (and push what is in the way),
  // pinched and turned the rate and the key; three or more swipe (the exhale), four held still freeze. Fingers
  // struck together and lifted at once are taps.
  bool fingers(const Finger* f, int n, uint32_t now) {
    bool any = false;
    const int was = downCount();
    // the touches already down: lifted, or moved
    for (auto& t : touches) {
      if (!t.down) continue;
      int k = -1;
      for (int i = 0; i < n; ++i)
        if (f[i].id == t.id) k = i;
      if (k < 0) {  // lifted
        if (!gesture && t.holding && !t.dragging) {  // a hold let go where it was: a glider
          glider(t.x0, t.y0, t.colour);
          told(Did::Glider, t.x0, t.y0);
          any = true;
        }
        if (t.part >= 0 && now - t.at <= QUICK_MS) tapped(t, now);  // a quick tap: its place sounded
        t.down = false;
        continue;
      }
      if (t.part >= 0 && now - t.at > QUICK_MS) unstrike(t);  // too long for a tap
      if (gesture) {
        t.x = f[k].x, t.y = f[k].y;
        continue;
      }
      const int dx = f[k].x - t.x, dy = f[k].y - t.y;
      const bool far = std::abs(f[k].x - t.x0) > TAP_SLOP || std::abs(f[k].y - t.y0) > TAP_SLOP;
      if (!t.holding && !t.dragging && now - t.at >= HOLD_MS) {
        t.holding = true, t.hx = f[k].x, t.hy = f[k].y;
        unstrike(t);
        any = true;
      }
      if (far && !t.dragging) {  // moved: drawing at once, from where it landed (no hold needed), its tap taken back
        unstrike(t);
        t.dragging = true, told(Did::Draw, f[k].x, f[k].y);
        any |= stroke(t, t.x0, t.y0);
      }
      if (t.dragging && (dx || dy)) {
        any |= stroke(t, f[k].x, f[k].y);
        const float speed = std::sqrt(static_cast<float>(dx * dx + dy * dy));  // pixels a loop
        sparkle = std::fmin(1.0f, sparkle + speed / 400.0f);
        hurry = std::fmin(1.0f, hurry + speed / 600.0f);
      }
      t.x = f[k].x, t.y = f[k].y;
    }
    // new fingers: each a tap to the rhythm until it turns out otherwise
    for (int i = 0; i < n; ++i) {
      bool known = false;
      for (auto& t : touches) known |= t.down && t.id == f[i].id;
      if (known) continue;
      for (auto& t : touches)
        if (!t.down) {
          t = Touch{};
          t.down = true, t.id = f[i].id, t.at = t.stillSince = now;
          t.x0 = t.x = f[i].x, t.y0 = t.y = f[i].y;
          t.size0 = f[i].size;
          t.colour = colourNear(t.x, t.y);
          t.first = t.colour;
          land(t, now);
          any = true;
          break;
        }
    }
    const int count = downCount();
    if (count >= 2 && !gesture && !gestureDone) startGesture(count, now);
    if (gesture) any |= handGesture(count, was, now);
    if (count == 0) gesture = gestureDone = false;  // every finger up: the next contact starts afresh
    return any;
  }
  // Every finger down: its hit taken back (the hand's gesture it turned out to be)
  void unstrikeAll() {
    for (auto& t : touches)
      if (t.down) unstrike(t);
  }

  int downCount() const {
    int c = 0;
    for (const auto& t : touches) c += t.down ? 1 : 0;
    return c;
  }

  // A contact size to a pressure: the GT911's size grows as a finger flattens. Its range is a guess
  // until it is read on the board (choose it there): its first size is light, 2.5 times that is full.
  static float pressureOf(const Touch& t, uint16_t size) {
    if (!t.size0) return 0.5f;
    const float k = (static_cast<float>(size) / t.size0 - 1.0f) / 1.5f;
    return k < 0 ? 0 : k > 1 ? 1 : k;
  }

  static int cellOf(int x, int y) { return ((y + ROWS) % ROWS) * COLS + (x + COLS) % COLS; }
  // The rhythm locked: drumming, the parts its taps were on live, the field's generation on its beat
  void startDrums(int x, int y, uint32_t at, uint32_t now) {
    drumming = wasDrumming = true;
    hurry = 0;
    lastHitAt = 0, lastDrumAt = now;
    for (int c = 0; c < PARTS; ++c)
      if (rhythm.model().used >> c & 1u) live(parts[c], now);
    follow(at);
    lastGen = rhythm.timeOf(rhythm.stepAt(at - static_cast<uint32_t>(rhythm.model().step / 2)));  // a generation on its beat
    told(Did::Drums, x, y);
  }
  // Part p played by the player (again): its cluster silent until it stops
  void live(Part& p, uint32_t now) {
    if (!p.live) p.spokeAt = 0;
    if (!p.since) p.since = now ? now : 1;
    p.live = true;
    if (p.cluster >= 0) clusters[p.cluster].held = true;
  }
  // The field's generation: the beat, or two under the shortest generation
  void followBeat() {
    uint32_t g = beatMs < MIN_GENERATION_MS ? 2 * beatMs : beatMs;
    generationMs = g < MIN_GENERATION_MS ? MIN_GENERATION_MS : g > MAX_GENERATION_MS ? MAX_GENERATION_MS : g;
  }
  // The rhythm's grid followed: the beat (and so the generation), and the clusters retimed to it
  void follow(uint32_t now) {
    if (!rhythm.locked()) return;
    const auto& m = rhythm.model();
    const float beat = m.step * static_cast<float>(m.beat);
    beatMs = static_cast<uint32_t>(std::lround(beat));
    beatMs = beatMs < BEAT_MIN_MS ? BEAT_MIN_MS : beatMs > BEAT_MAX_MS ? BEAT_MAX_MS : beatMs;
    followBeat();
    pull(lastGen, now);
    for (auto& cl : clusters) {  // a cluster on (about) the same step moved onto the rhythm's steps, from its next one on
      if (!cl.used || cl.held || std::fabs(cl.step - m.step) > 0.1f * m.step) continue;
      const uint32_t at = cl.timeOf(cl.next);
      const int32_t n = rhythm.stepAt(at - static_cast<uint32_t>(m.step / 2));
      const int32_t d = static_cast<int32_t>(rhythm.timeOf(n) - at);
      if (std::abs(d) > static_cast<int32_t>(m.step / 2)) continue;
      cl.step = m.step, cl.swing = (cl.next & 1) == (n & 1) ? m.swing : cl.swing;
      cl.anchor = at + static_cast<uint32_t>(d) - static_cast<uint32_t>(static_cast<int32_t>(std::lround(static_cast<float>(cl.next) * cl.step + ((cl.next & 1) ? cl.swing : 0.0f))));
    }
  }
  // A finger landing: a tap to the rhythm on its part's channel, until it turns out not to be one (unstrike())
  void land(Touch& t, uint32_t now) {
    Part& p = partOf(t.x0, t.y0, now);
    t.part = static_cast<int8_t>(&p - parts);
    t.partLive = p.live, t.clusterHeld = p.cluster >= 0 && clusters[p.cluster].held;
    if (drumming) live(p, now);  // played again: its cluster follows the playing from now
    rhythm.tap(now, static_cast<uint8_t>(t.part));
    follow(now);
    place(p, t.x0, t.y0, t.colour, now);  // (its step heard now: the part won't play it ahead while it lifts)
    t.absorbed = p.spokeAt && now - p.spokeAt < std::max(ABSORB_MS, static_cast<uint32_t>(rhythm.late()));
    if (t.absorbed) p.spokeAt = 0;  // the hit the part played for it
  }
  // A tap, lifted: its place sounded (unless its part already played it), its part played; once the taps are
  // evidently a rhythm, drumming starts
  void tapped(Touch& t, uint32_t now) {
    lastHitAt = lastDrumAt = now;
    Part& p = parts[t.part];
    if (!drumming && rhythm.locked() && rhythm.model().gain() >= START_BITS) startDrums(t.x0, t.y0, t.at, now);
    tapVersion++, tapX = t.x0, tapY = t.y0, tapColour = t.colour;
    if (!drumming) told(Did::Check, t.x0, t.y0);
    if (!t.absorbed) soundcheck(t.x0, t.y0, t.colour, p.heavy, p.light, 1.0f);
    t.part = -1;
  }
  // A touch's tap taken back from the rhythm: it lasted, moved, or was a hand's gesture
  void unstrike(Touch& t) {
    if (t.part < 0) return;
    rhythm.untap(t.at, static_cast<uint8_t>(t.part));
    Part& p = parts[t.part];
    p.live = t.partLive;
    if (p.cluster >= 0) clusters[p.cluster].held = t.clusterHeld;
    t.part = -1;
  }
  // Where a hit of p at `at` was struck, kept for its step of the rhythm's loop; that step heard
  void place(Part& p, int x, int y, uint8_t colour, uint32_t at) {
    if (!rhythm.locked()) return;
    const int32_t n = rhythm.stepAt(at - static_cast<uint32_t>(rhythm.model().step / 2));
    const int j = rhythm.model().position(n);
    p.px[j] = static_cast<int16_t>(x), p.py[j] = static_cast<int16_t>(y), p.pc[j] = colour, p.placed[j] = true;
    p.heard = n;
  }
  uint32_t lastHitAt = 0, lastDrumAt = 0;
  bool wasDrumming = false;
  // A clock's start (at or before now) moved BEAT_PULL of the way to put a beat at now, never past now: only
  // for a hit near a beat (within BEAT_AGREE of it), so hits between the beats leave the clock be
  void pull(uint32_t& start, uint32_t now) const {
    int32_t off = static_cast<int32_t>((now - start) % beatMs);
    if (off > static_cast<int32_t>(beatMs / 2)) off -= static_cast<int32_t>(beatMs);
    if (std::abs(off) > static_cast<int32_t>(BEAT_AGREE * static_cast<float>(beatMs))) return;
    const int32_t by = static_cast<int32_t>(BEAT_PULL * static_cast<float>(off));
    if (static_cast<int32_t>(now - start) >= by) start += static_cast<uint32_t>(by);
  }
  // A place sounded, `level` of a tap's: its drum, and its note as a short grain
  // (here >= 0: heard from that cell instead, its pan and its room: a rhythm cluster's cells where they are now)
  void soundcheck(int x, int y, uint8_t colour, float heavy, float light, float level, int here = -1) {
    addHit(strikeAt(x, y, colour, heavy, light, level, here));
    const Mood& md = MOODS[moodIndex];
    const int row = std::min(ROWS - 1, std::max(0, y / CELL)), band = bandOf(row);
    if (events.grains >= MAX_GRAINS || md.grain <= 0) return;
    Grain& gr = events.grain[events.grains++];
    gr.delayMs = 0;
    gr.pitch = pitchOf((colour % scale.count) * BANDS + band) + 12;
    gr.level = TAP_NOTE * level;
    gr.pan = 0.5f * (static_cast<float>(here >= 0 ? (here % COLS) * CELL + CELL / 2 : x) / (SCREEN / 2) - 1.0f);
    gr.kind = md.kind == grains::Kind::Bell && band < 2 ? grains::Kind::Pluck : md.kind;
  }
  // The drum at (x, y) in `colour`: the four sounds blended by where, tuned to the place's note, shaped by how its
  // part is played (heavy, light) and by the drums' knobs, `level` of a played hit
  perc::Strike strikeAt(int x, int y, uint8_t colour, float heavy, float light, float level, int here = -1) const {
    // the place's note; the low sound under it, the snare its fifth, the metal high, the mood's body on it
    const int row = std::min(ROWS - 1, std::max(0, y / CELL));
    const float note = pitchOf((colour % scale.count) * BANDS + bandOf(row));
    const int pc = static_cast<int>(std::lround(note));
    const auto within = [](int lo, int p) { return static_cast<float>(lo + ((p - lo) % 12 + 12) % 12); };
    const perc::Body body = perc::KITS[moodIndex % 5].mid;
    const perc::Vector v[4] = {
        {perc::KICK_SHAPE, within(28, pc)},       // E1 to D#2
        {perc::SNARE_SHAPE, within(48, pc + 7)},  // its fifth, an octave and more up
        {perc::HAT_SHAPE, within(84, pc)},
        {perc::SHAPES[static_cast<int>(body)], note + 12.0f * perc::SHAPES[static_cast<int>(body)].octave},
    };
    float w[4];
    cornerWeights(x, y, w);
    perc::Strike s;
    s.finger = true;
    s.cell = static_cast<int16_t>(cellAt(x, y));
    s.shape = perc::blend(v, w, heavy, light, s.pitch);
    s.shape.malletS = perc::SOFT_MALLET_S;
    // the mood's kit: its tails, its darkness, its tuning
    const DrumKit& kit = DRUM_KITS[moodIndex % 5];
    s.pitch += kit.tone;
    for (auto& m : s.shape.mode) m.decayS *= kit.decay;
    s.shape.noiseS *= kit.decay;
    s.shape.dark = clamp01(s.shape.dark + kit.dark);
    // the knobs: tone shifts the pitch, decay stretches every partial and the noise, snap is the noise's share
    s.pitch += 24.0f * (drumKnob[1] - 0.5f);
    const float stretch = std::exp2(2.6f * (drumKnob[2] - 0.5f));
    for (auto& m : s.shape.mode) m.decayS *= stretch;
    s.shape.noiseS *= stretch;
    s.shape.noise *= 2.0f * drumKnob[3];
    s.shape.dark = clamp01(s.shape.dark * (1.6f - 1.2f * drumKnob[3]));
    s.level = level * 2.0f * drumKnob[0] * DRUM_LEVEL * (1.0f + 0.2f * heavy - 0.4f * light);
    if (here >= 0) s.cell = static_cast<int16_t>(here);
    s.pan = 0.5f * (static_cast<float>(here >= 0 ? (here % COLS) * CELL + CELL / 2 : x) / (SCREEN / 2) - 1.0f);
    // the room round it (room.h): its echoes off the living cells, open air ringing longer, walls close damping it
    if (echoes && s.cell >= 0) {
      const room::Room rm = roomAt(s.cell);
      for (auto& m : s.shape.mode) m.decayS *= rm.decay;
      s.shape.noiseS *= rm.decay;
      s.echoes = static_cast<uint8_t>(rm.echoes);
      for (int k = 0; k < rm.echoes; ++k)
        s.echo[k] = {rm.echo[k].delayMs, static_cast<uint8_t>(std::fmin(255.0f, 255.0f * rm.echo[k].gain)),
                     static_cast<int8_t>(std::lround(127.0f * rm.echo[k].pan))};
    }
    // its General MIDI note: by how it is played, else by the sound weighing most there
    static constexpr uint8_t GM[4] = {36, 38, 42, 0};
    s.gm = heavy > 0.5f ? 36 : light > 0.5f ? (s.shape.noiseS > 0.1f ? 46 : 42) : GM[cornerAt(x, y)];
    return s;
  }
public:
  // The room a drum struck at cell `c` hears: the living cells its walls (room.h)
  room::Room roomAt(int c) const {
    return room::hear(static_cast<float>(c % COLS) + 0.5f, static_cast<float>(c / COLS) + 0.5f, COLS, ROWS,
                      [this](int x, int y) { return life.state[y * COLS + x] != 0; });
  }
  bool echoes = true;  // the drums' echoes off the field (prefs/serial "room")

private:
  // Each mood's drum kit over the four sounds' blend: its tails stretched (decay), darkened, tuned (semitones)
  struct DrumKit {
    float decay, dark, tone;
  };
  static constexpr DrumKit DRUM_KITS[5] = {
      {1.0f, 0.1f, 0},     // garden: as the four are
      {1.3f, 0.3f, -2},    // tide: longer, darker, lower
      {0.8f, 0.6f, -5},    // moss: short and muffled, low
      {0.6f, 0.1f, 7},     // rain: short, high
      {1.5f, 0.2f, 0},     // coral: long, swelling
  };
  // Every loop: the parts played (a step surest of struck on time; a stop noticed and the part's pattern made a
  // cluster), the clusters playing on, drumming ended when it went quiet, the rhythm cells' pulses falling
  void drums(uint32_t now, uint32_t dt) {
    const int fall = static_cast<int>(255 * dt / FLASH_MS) + 1;
    for (auto& f : flash) f = f > fall ? static_cast<uint8_t>(f - fall) : 0;
    if (drumming && beatMs && now - lastDrumAt > QUIET_BEATS * beatMs) drumming = false;
    if (!drumming && wasDrumming) endDrums(now);
    if (drumming && rhythm.locked()) {
      const auto& m = rhythm.model();
      for (int c = 0; c < PARTS; ++c) {
        Part& p = parts[c];
        if (!p.live) continue;
        if (p.spokeAt && now - p.spokeAt > ABSORB_MS + static_cast<uint32_t>(rhythm.late())) p.spokeAt = 0;
        // ahead: the step due now, if the rhythm is surest of it here and it is past the latest hit
        const int32_t n = rhythm.stepAt(now - TICK_MS);
        if (rhythm.timeOf(n) <= now && n != p.heard && n > rhythm.stepAt(p.last) - 1 && m.gain() >= START_BITS &&
            rhythm.chance(c, n) >= AHEAD) {
          p.heard = n, p.spokeAt = now ? now : 1;
          sound(p, m.position(n));
        }
        // locked in: once its pattern came round (a loop since the take began) it is a cluster at once, held
        // (it pulses with the playing, silent: the part plays), following the pattern as the playing varies it
        if (p.cluster < 0 && p.since && (m.used >> c & 1u) && now - p.since >= loopMs(m)) {
          if (drop(p, c, rhythm.stepAt(now), true) >= 0) told(Did::Lock, static_cast<int>(p.x), static_cast<int>(p.y));
        } else if (p.cluster >= 0 && clusters[p.cluster].held) {
          take(clusters[p.cluster], p, c);
        }
        const int32_t missed = rhythm.missed(now, c);
        if (missed != INT32_MIN) {  // the player stopped: its cluster plays on by itself from the step missed (sounded late, unless it was)
          const int k = let(p, c, missed);
          if (k >= 0 && p.heard != missed) playStep(k, missed);
          if (k >= 0) clusters[k].next = missed + 1;
        }
      }
    }
    for (int k = 0; k < CLUSTERS; ++k) {
      Cluster& cl = clusters[k];
      if (!cl.used || !cl.period) continue;
      if (static_cast<int32_t>(now - cl.timeOf(cl.next)) > static_cast<int32_t>(2 * cl.period * cl.step)) cl.next += 2 * cl.period;  // a stall
      for (int guard = 0; static_cast<int32_t>(now - cl.timeOf(cl.next)) >= 0 && guard < 2 * LOOP; ++guard) {
        playStep(k, cl.next, !cl.held);  // (held: its cells pulse with the steps the player plays, nothing sounds)
        ++cl.next;
      }
    }
  }
  static constexpr uint32_t TICK_MS = 20;  // about a loop's length: the step due "now" is within it
  // A loop of the rhythm, ms
  static uint32_t loopMs(const typename Rhythm::Model& m) { return static_cast<uint32_t>(m.step * static_cast<float>(m.loop)); }
  // Cluster cl takes part p's (channel c) pattern as the rhythm hears it now: its grid, each step's weight and where
  // (and in which colour) it was struck. False where no step is sure enough to play
  bool take(Cluster& cl, const Part& p, int c) {
    const auto& m = rhythm.model();
    if (!rhythm.locked() || m.loop <= 0) return false;
    const uint32_t at = cl.period ? cl.timeOf(cl.next) : 0;  // (its next step, renumbered on the rhythm's grid as it is now)
    cl.period = std::min(m.loop, static_cast<int>(LOOP)), cl.beat = m.beat > 0 ? m.beat : 4, cl.anchor = m.anchor, cl.step = m.step, cl.swing = m.swing;
    if (at) cl.next = rhythm.stepAt(at - static_cast<uint32_t>(m.step / 2));
    cl.heavy = p.heavy, cl.light = p.light;
    bool any = false;
    for (int j = 0; j < m.loop && j < LOOP; ++j) {
      const float q = m.hit[c][j];
      cl.weight[j] = q < 0.25f ? 0 : static_cast<uint8_t>(std::min(255.0f, 255.0f * q + 0.5f));
      cl.sx[j] = p.placed[j] ? p.px[j] : static_cast<int16_t>(p.x);
      cl.sy[j] = p.placed[j] ? p.py[j] : static_cast<int16_t>(p.y);
      cl.colour[j] = p.placed[j] ? p.pc[j] : lastColour;
      any |= cl.weight[j] != 0;
    }
    return any;
  }
  // Part p (channel c) let go by the player at step `from`: its cluster (made now if it had none) plays on by
  // itself from there, its pattern as the rhythm last heard it. The cluster's index, -1 for none (nothing sure)
  int let(Part& p, int c, int32_t from) {
    p.live = false, p.spokeAt = 0, p.since = 0;
    if (p.cluster < 0) return drop(p, c, from, false);
    Cluster& cl = clusters[p.cluster];
    const int k = p.cluster;
    if (!take(cl, p, c)) return removeCluster(k), -1;
    cl.held = false, cl.next = from;
    told(Did::Cluster, static_cast<int>(p.x), static_cast<int>(p.y));
    return k;
  }
  // Part p (channel c)'s pattern as it is now made a cluster of rhythm cells where it was played, from step `from`:
  // `held` while the player still plays it (it follows them), else playing by itself; its earlier cluster gone. The
  // cluster's index, -1 for none (nothing sure)
  int drop(Part& p, int c, int32_t from, bool held) {
    if (!held) p.live = false, p.spokeAt = 0, p.since = 0;
    if (p.cluster >= 0) removeCluster(p.cluster), p.cluster = -1;
    int k = -1;
    for (int i = 0; i < CLUSTERS && k < 0; ++i)
      if (!clusters[i].used) k = i;
    if (k < 0) {  // none free: the smallest goes
      k = 0;
      for (int i = 1; i < CLUSTERS; ++i)
        if (tiles(i) < tiles(k)) k = i;
      removeCluster(k);
    }
    Cluster& cl = clusters[k];
    cl = Cluster{};
    cl.used = true;
    take(cl, p, c);
    cl.next = from, cl.held = held;
    int strongest = -1;
    for (int j = 0; j < cl.period && j < LOOP; ++j)
      if (cl.weight[j] && (strongest < 0 || cl.weight[j] > cl.weight[strongest])) strongest = j;
    p.cluster = static_cast<int8_t>(k);
    if (strongest < 0) return removeCluster(k), p.cluster = -1, -1;
    // its body: a glider where it was played, heading away from the field's middle, in its strongest step's colour
    const int x = std::min(SCREEN - 1, std::max(0, static_cast<int>(p.x))), y = std::min(SCREEN - 1, std::max(0, static_cast<int>(p.y)));
    cl.cx = static_cast<int16_t>(x / CELL), cl.cy = static_cast<int16_t>(y / CELL);
    glider(x, y, cl.colour[strongest], static_cast<uint8_t>(k + 1));
    for (int i = 0; i < CELLS; ++i)
      if (tileOf[i] == k + 1) flash[i] = 255;
    if (!tiles(k)) return removeCluster(k), p.cluster = -1, -1;
    if (!held) told(Did::Cluster, x, y);
    return k;
  }
  // A cluster gone: its cells with it
  void removeCluster(int k) {
    for (int i = 0; i < CELLS; ++i)
      if (tileOf[i] == k + 1) tileOf[i] = 0, life.state[i] = 0, age[i] = 0;
    for (auto& p : parts)
      if (p.cluster == k) p.cluster = -1;
    clusters[k] = Cluster{};
  }
  // Rhythm cells that went (an exhale, the rest, a spawn's blast, pushed off the field) let go; a cluster with none
  // left gone
  void tidy() {
    bool any[CLUSTERS] = {};
    for (int i = 0; i < CELLS; ++i) {
      if (tileOf[i] && !life.state[i]) tileOf[i] = 0;
      if (tileOf[i]) any[tileOf[i] - 1] = true;
    }
    for (int k = 0; k < CLUSTERS; ++k)
      if (clusters[k].used && !any[k]) removeCluster(k);
  }
  // Drumming over: each part still played left to a cluster from the next step, the rhythm forgotten
  void endDrums(uint32_t now) {
    wasDrumming = drumming = false;
    for (int c = 0; c < PARTS; ++c) {
      Part& p = parts[c];
      if (!p.live) continue;
      if (rhythm.locked() && rhythm.model().used >> c & 1u) {
        let(p, c, rhythm.stepAt(now));
      } else {
        p.live = false;
        if (p.cluster >= 0) clusters[p.cluster].held = false;
      }
    }
    rhythm.reset();
  }
  // Part p's loop step `j` while played: its place sounded on time, ahead of the player
  void sound(Part& p, int j) {
    if (loopLevel <= 0) return;
    const int x = p.placed[j] ? p.px[j] : static_cast<int>(p.x), y = p.placed[j] ? p.py[j] : static_cast<int>(p.y);
    soundcheck(x, y, p.placed[j] ? p.pc[j] : lastColour, p.heavy, p.light, loopLevel);
  }
  // Cluster k's step n: if the pattern strikes it (as surely as it was played, with evolve up), the step's drum and
  // note as tapped, as loud as the cluster is big (a glider's five cells a played hit), heard from its cells' middle,
  // and its cells pulse; on the beat they pulse softly. Births ghost soft hits between a light cluster's steps.
  // Held (out loud false): its cells pulse alone, nothing sounds, nothing evolves.
  void playStep(int k, int32_t n, bool aloud = true) {
    Cluster& cl = clusters[k];
    if (!cl.period || loopLevel <= 0) return;
    const int j = cl.position(n);
    int cells = 0, sx = 0, sy = 0;
    for (int i = 0; i < CELLS; ++i)
      if (tileOf[i] == k + 1) ++cells, sx += i % COLS, sy += i / COLS;
    if (!cells) return;
    const int here = (sy / cells) * COLS + sx / cells;
    const float evolve = drumKnob[4];
    const float pop = clamp01(static_cast<float>(field.alive) / (CELLS * 0.3f));
    const float born = clamp01(static_cast<float>(field.born) / 12.0f);
    const float churn = field.alive ? clamp01(static_cast<float>(field.born + field.died) / static_cast<float>(field.alive)) : 0;
    const float size = std::fmin(1.4f, std::sqrt(static_cast<float>(cells) / 5.0f));
    const float accent = (0.85f + 0.3f * pop) * loopLevel * size;  // a busy field plays a little harder
    const auto roll = [this](float chance) { return static_cast<float>(Life<COLS, ROWS>::next(rng) % 1000) < 1000.0f * chance; };
    const auto pulse = [&](uint8_t to) {
      for (int i = 0; i < CELLS; ++i)
        if (tileOf[i] == k + 1 && flash[i] < to) flash[i] = to;
    };
    if (cl.beat > 0 && j % cl.beat == 0) pulse(BEAT_FLASH);
    if (!aloud) {
      if (cl.weight[j] >= LOOP_ON) pulse(255);
      return;
    }
    if (!cl.weight[j]) {  // a ghost between a light cluster's hits, as the field gives birth
      const float ghost = born * (0.15f + 0.35f * cl.light) * (0.5f + 0.5f * evolve) * (1.0f - cl.heavy);
      if (ghost <= 0 || !roll(ghost)) return;
      int near = -1;
      for (int d = 1; d < cl.period && near < 0; ++d)
        if (cl.weight[(j + cl.period - d) % cl.period]) near = (j + cl.period - d) % cl.period;
      if (near >= 0) soundcheck(cl.sx[near], cl.sy[near], cl.colour[near], cl.heavy, cl.light, 0.3f * accent, here);
      return;
    }
    const float w = cl.weight[j] / 255.0f;
    const float chance = (1.0f - evolve) * (cl.weight[j] >= LOOP_ON ? 1.0f : 0.0f) + evolve * w;
    if (!roll(chance)) return;
    pulse(255);
    soundcheck(cl.sx[j], cl.sy[j], cl.colour[j], cl.heavy, cl.light, (0.7f + 0.3f * w) * accent, here);
    if (evolve > 0 && cl.heavy < 0.5f) {  // evolving: a little of it to a neighbour now and then, the whole slowly fading
      if (roll(0.08f * evolve * (0.5f + churn))) {
        static constexpr int NEAR[4] = {-1, 1, 2, -2};
        const int to = (j + NEAR[Life<COLS, ROWS>::next(rng) % 4] + cl.period) % cl.period;
        cl.weight[to] = static_cast<uint8_t>(std::min(255, cl.weight[to] + cl.weight[j] * 3 / 10));
        cl.sx[to] = cl.sx[j], cl.sy[to] = cl.sy[j], cl.colour[to] = cl.colour[j];
      }
      cl.weight[j] = static_cast<uint8_t>(cl.weight[j] * (1.0f - 0.01f * evolve));
    }
  }
  static constexpr uint8_t BEAT_FLASH = 90;
  // Every cluster gone (a double swipe, the rest)
  void clearClusters() {
    for (int k = 0; k < CLUSTERS; ++k)
      if (clusters[k].used) removeCluster(k);
    for (auto& p : parts) p = Part{};
  }
  // The part a hit at (x, y) joins (the nearest within PART_PX, else a free one, else the one quiet longest, anew),
  // its character updated from its gaps against the beat
  Part& partOf(int x, int y, uint32_t now) {
    Part* best = nullptr;
    float nearest = PART_PX;
    for (auto& p : parts)
      if (p.last) {
        const float d = std::hypot(p.x - x, p.y - y);
        if (d < nearest) nearest = d, best = &p;
      }
    if (!best) {
      for (auto& p : parts)
        if (!best && !p.last && !p.live) best = &p;
      if (!best) {
        for (auto& p : parts)
          if (!p.live && (!best || static_cast<int32_t>(p.last - best->last) < 0)) best = &p;
        if (!best) best = &parts[0];
      }
      if (best->cluster >= 0) clusters[best->cluster].held = false;  // its cluster plays on, its own now
      *best = Part{};
      best->x = static_cast<float>(x), best->y = static_cast<float>(y);
    }
    Part& p = *best;
    if (p.last && now - p.last < 4 * beatMs) {
      for (int i = GAPS - 1; i > 0; --i) p.gap[i] = p.gap[i - 1];
      p.gap[0] = static_cast<uint16_t>(now - p.last);
      p.gaps = p.gaps < GAPS ? p.gaps + 1 : GAPS;
    }
    p.x += 0.3f * (x - p.x), p.y += 0.3f * (y - p.y);
    if (!p.last || now - p.last > TAKE_GAP_MS) p.since = now ? now : 1;  // its take begins
    p.last = now ? now : 1;
    if (p.gaps >= 2 && beatMs) {
      float mean = 0, var = 0;
      for (int i = 0; i < p.gaps; ++i) mean += p.gap[i];
      mean /= p.gaps;
      for (int i = 0; i < p.gaps; ++i) var += (p.gap[i] - mean) * (p.gap[i] - mean);
      const float steady = 1.0f - clamp01(std::sqrt(var / p.gaps) / mean / 0.25f);  // spread under a quarter of the gap
      const float rate = static_cast<float>(beatMs) / mean;                            // hits a beat
      p.heavy = steady * clamp01(1.5f - rate);
      p.light = clamp01((rate - 1.5f) / 1.5f) * (1.0f - 0.5f * steady);
    }
    return p;
  }
  static float clamp01(float v) { return v < 0 ? 0 : v > 1 ? 1 : v; }

  // The hand: what the fingers were when it began, and what they are now
  void startGesture(int count, uint32_t now) {
    gesture = true;
    gestureAt = now;
    gestureCount = count;
    pairFrom(span0, angle0);
    rate0 = generationMs, key0 = key;
    centroid(cx0, cy0);
    swiped = false, froze = false, broken = false, pair = Pair::Open;
  }
  bool handGesture(int count, int was, uint32_t now) {
    bool any = false;
    if (count > gestureCount) {  // more fingers came: the gesture begins again with them
      gestureCount = count, broken = false;
      pairFrom(span0, angle0);
      rate0 = generationMs, key0 = key;
      centroid(cx0, cy0);
      gestureAt = now;
    }
    if (count < was && count < 2) gestureDone = true;  // fingers lifted: no new gesture until all are up
    if (count < gestureCount) broken = true;  // a finger of it lifted: drumming fingers overlapping, no hand's gesture
    if (gestureCount == 2 && count == 2 && !broken) {
      float span, angle;
      pairFrom(span, angle);
      int x, y;
      centroid(x, y);
      float turn = angle - angle0;
      while (turn > 180) turn -= 360;
      while (turn < -180) turn += 360;
      const float stretch = span0 > 20 && span > 20 ? std::fabs(std::log2(span / span0)) : 0.0f;
      const int moved = std::max(std::abs(x - cx0), std::abs(y - cy0));
      if (pair == Pair::Open) {  // which it is: the first of a pinch or turn, a slide, or stillness held
        if (stretch > 0.2f || std::fabs(turn) > 15.0f) pair = Pair::Pinch, unstrikeAll();
        else if (moved > MOVE_PX) {
          pair = Pair::Move, unstrikeAll(), told(Did::Move, cx0, cy0);
          moveCol = std::min(COLS - 1, std::max(0, cx0 / CELL)), moveRow = std::min(ROWS - 1, std::max(0, cy0 / CELL));
        }
      }
      if (pair == Pair::Move) any |= move(x, y);
      if (pair == Pair::Pinch && span0 > 20 && span > 20) {
        // apart is slower (time stretched), together faster
        float ms = rate0 * span / span0;
        ms = ms < MIN_GENERATION_MS ? MIN_GENERATION_MS : ms > MAX_GENERATION_MS ? MAX_GENERATION_MS : ms;
        if (static_cast<uint32_t>(ms) != generationMs) generationMs = static_cast<uint32_t>(ms), told(Did::Rate);
        bendPull = std::fmax(-BEND_MOST, std::fmin(BEND_MOST, BEND_PER_OCTAVE * std::log2(span / span0)));
        // a turn of 30 degrees is a fifth
        const int fifths = static_cast<int>(std::lround(turn / 30.0f));
        const int k = ((key0 + 7 * fifths) % 12 + 12) % 12;
        if (k != key) key = k, ++keyVersion, retune(), any = true, told(Did::Key);
      }
    }
    if (gestureCount >= 3 && count == gestureCount && !broken) {
      int x, y;
      centroid(x, y);
      const int moved = std::abs(x - cx0) + std::abs(y - cy0);
      if (!swiped && moved > SWIPE) {
        swiped = true;
        unstrikeAll();
        didDX = static_cast<int16_t>(x - cx0), didDY = static_cast<int16_t>(y - cy0);
        if (lastSwipeAt && now - lastSwipeAt < DOUBLE_SWIPE_MS) {  // the second swipe soon after: every cell gone
          std::memset(life.state, 0, sizeof(life.state));
          std::memset(age, 0, sizeof(age));
          exhaling = 0, lastSwipeAt = 0, any = true;
          clearClusters();
          told(Did::Clear, cx0, cy0);
        } else {
          exhaling = BREATH, lastSwipeAt = now;
          told(Did::Exhale, cx0, cy0);
        }
      }
      if (count >= PALM && !froze && !swiped && moved < SWIPE / 2 && now - gestureAt >= FREEZE_MS)
        froze = true, frozen = !frozen, any = true, unstrikeAll(), told(frozen ? Did::Freeze : Did::Thaw);
    }
    return any;
  }
  // The first two fingers down: how far apart, and their line's angle in degrees
  void pairFrom(float& span, float& angle) const {
    const Touch* p[2] = {nullptr, nullptr};
    int found = 0;
    for (const auto& t : touches)
      if (t.down && found < 2) p[found++] = &t;
    span = angle = 0;
    if (found < 2) return;
    const float dx = static_cast<float>(p[1]->x - p[0]->x), dy = static_cast<float>(p[1]->y - p[0]->y);
    span = std::sqrt(dx * dx + dy * dy);
    angle = std::atan2(dy, dx) * 57.2957795f;
  }
  void centroid(int& x, int& y) const {
    int sx = 0, sy = 0, c = 0;
    for (const auto& t : touches)
      if (t.down) sx += t.x, sy += t.y, ++c;
    x = c ? sx / c : 0, y = c ? sy / c : 0;
  }

  // A move's hand at (x, y): for each cell its middle crossed, what is round where it was (MOVE_REACH) pushed one
  // cell along, and whatever stands in the way pushed ahead of it; pushed past the edge, gone
  bool move(int x, int y) {
    const int col = std::min(COLS - 1, std::max(0, x / CELL)), row = std::min(ROWS - 1, std::max(0, y / CELL));
    bool any = false;
    for (int guard = 0; (col != moveCol || row != moveRow) && guard < COLS + ROWS; ++guard) {
      const int dx = col != moveCol ? (col > moveCol ? 1 : -1) : 0, dy = dx ? 0 : (row > moveRow ? 1 : -1);
      any |= push(moveCol, moveRow, dx, dy);
      moveCol += dx, moveRow += dy;
    }
    if (any) tidy();
    return any;
  }
  bool push(int cx, int cy, int dx, int dy) {
    static bool moving[CELLS];  // (one flag a cell: the move works in place)
    std::memset(moving, 0, sizeof(moving));
    bool any = false;
    const int reach = static_cast<int>(MOVE_REACH);
    for (int y = cy - reach; y <= cy + reach; ++y)
      for (int x = cx - reach; x <= cx + reach; ++x) {
        if (x < 0 || y < 0 || x >= COLS || y >= ROWS) continue;
        const float d2 = static_cast<float>((x - cx) * (x - cx) + (y - cy) * (y - cy));
        const int i = y * COLS + x;
        if (d2 <= MOVE_REACH * MOVE_REACH && life.state[i]) moving[i] = true, any = true;
      }
    if (!any) return false;
    // the cells in order along the way (k = 0 the furthest back): what is in the way of a moving cell moves too, then
    // each goes one cell along from the front back, into a place just left (its look too, so it slides, not fades)
    const auto at = [&](int k) {
      const int a = k / COLS, b = k % COLS;  // a: across the way, b: along it
      const int along = (dx > 0 || dy > 0) ? b : (dx ? COLS : ROWS) - 1 - b;
      return dx ? a * COLS + along : along * COLS + a;
    };
    for (int k = 0; k < CELLS; ++k) {
      const int i = at(k), x = i % COLS + dx, y = i / COLS + dy;
      if (moving[i] && x >= 0 && y >= 0 && x < COLS && y < ROWS && life.state[y * COLS + x]) moving[y * COLS + x] = true;
    }
    for (int k = CELLS - 1; k >= 0; --k) {
      const int i = at(k);
      if (!moving[i]) continue;
      const int x = i % COLS + dx, y = i / COLS + dy;
      if (x >= 0 && y >= 0 && x < COLS && y < ROWS) {  // (else off the field: gone)
        const int j = y * COLS + x;
        life.state[j] = life.state[i], life.glow[j] = life.glow[i], life.hue[j] = life.hue[i], age[j] = age[i];
        tileOf[j] = tileOf[i], flash[j] = flash[i];
      }
      life.state[i] = 0, life.glow[i] = 0, age[i] = 0, tileOf[i] = 0, flash[i] = 0, bornMask[i] = 0;
    }
    return true;
  }

  // A double tap: a glider, heading away from the field's centre
  // (tag: the cells' rhythm cluster + 1, 0 melodic)
  void glider(int x, int y, uint8_t colour, uint8_t tag = 0) {
    const int c = cellAt(x, y);
    if (c < 0) return;
    const int cx = c % COLS, cy = c / COLS;
    const int sx = cx < COLS / 2 ? -1 : 1, sy = cy < ROWS / 2 ? -1 : 1;  // its heading
    // the glider heading down and right: .#. / ..# / ###; mirrored for the other headings
    static constexpr int CELLS_OF[5][2] = {{0, -1}, {1, 0}, {-1, 1}, {0, 1}, {1, 1}};
    const int hole = MOODS[moodIndex].carve ? 3 : 1;  // a maze's spawn blasts a 7 x 7 hole for it
    for (int dy = -hole; dy <= hole; ++dy)
      for (int dx = -hole; dx <= hole; ++dx) life.state[((cy + dy + ROWS) % ROWS) * COLS + (cx + dx + COLS) % COLS] = 0;
    for (auto& d : CELLS_OF) {
      const int gx = (cx + sx * d[0] + COLS) % COLS, gy = (cy + sy * d[1] + ROWS) % ROWS;
      set(gx, gy, colour);
      tileOf[gy * COLS + gx] = tag;
    }
    tidy();
  }

  // A place's colour: the nearest living cell's within two cells, or else the scale's degree for its column (left
  // to right), so every place on the field has a note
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
    return lastColour = static_cast<uint8_t>(cx * scale.count / COLS);  // an empty place: the scale walked left to right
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

  void set(int x, int y, uint8_t colour, bool young = true) {
    const int i = y * COLS + x;
    tileOf[i] = 0;  // drawn over, a rhythm cell is a melodic one
    if (young || life.state[i] != colourCell(colour)) age[i] = 0;
    life.state[i] = colourCell(colour);
  }

  // The field counted into notes, the heaviest given voices
  void score(uint32_t now, bool touched) {
    float mass[NOTES] = {}, sumX[NOTES] = {}, sumAge[NOTES] = {};
    for (int i = 0; i < CELLS; ++i) {
      const uint8_t s = life.state[i];
      if (!s || tileOf[i]) continue;  // (a rhythm cell sounds its cluster's pattern, not in the pads)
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
    const float tau = (touched ? 0.15f : 0.6f) * MOODS[moodIndex].tau;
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
    const float warm = held(nt);  // a finger holding this note swells it and opens it
    const Mood& md = MOODS[moodIndex];
    t.level = std::fmin(1.0f, std::sqrt(m / 12.0f) + 0.3f * warm) * md.level;  // a dozen cells is a full voice
    const float youth = 1.0f / (1.0f + sumAge[nt] / m / 8.0f);
    t.cutoff = std::fmax(0.1f, std::fmin(0.9f, 0.3f + 0.3f * youth + 0.25f * sparkle + 0.3f * warm + md.cutoff));
    t.pan = 0.8f * ((sumX[nt] / m) / (COLS - 1) * 2.0f - 1.0f);
    t.tau = tau;
  }

  // Every voice's pitch again, for a new key or scale (they glide there: the engine retunes in place)
  void retune() {
    for (auto& t : targets)
      if (t.note >= 0) t.pitch = pitchOf(t.note);
    score(lastNow, true);
  }

  // The pressure of the fingers holding note `nt` (its colour, in its band), the most of them
  float held(int nt) const {
    float p = 0;
    for (const auto& t : touches)
      if (t.down && t.holding && !gesture) {
        const int c = cellAt(t.x, t.y);
        if (c >= 0 && t.colour * BANDS + bandOf(c / COLS) == nt) p = std::fmax(p, 0.25f + 0.75f * t.pressure);
      }
    return p;
  }

  static constexpr int THUMP_LOW = 12;      // the lowest band's living over which every quarter sweep thumps
  static constexpr int PULSE_FROM = 24;     // cells alive below which the breath is silent
  static constexpr float PULSE_SPAN = 140;  // and above which more cells are no louder
  Events events;
  static constexpr uint32_t FADED_MS = 2500;  // a released voice's note is free after this (4 taus)
  Target targets[VOICES];
  uint32_t since[VOICES] = {};
  Touch touches[5];
  uint8_t lastColour = 0;
  bool gesture = false, gestureDone = false, swiped = false, froze = false, broken = false;
  enum class Pair : uint8_t { Open, Move, Pinch } pair = Pair::Open;  // what two fingers turned out to be
  int moveCol = 0, moveRow = 0;  // the cell a move's hand last pushed from
  int gestureCount = 0, cx0 = 0, cy0 = 0, key0 = 0;
  uint32_t gestureAt = 0;
  float span0 = 0, angle0 = 0, rate0 = GENERATION_MS;
  int exhaling = 0;
  uint32_t lastSwipeAt = 0;

public:
  // At rest: nothing touched (nor a note come in) for REST_MS, the device winds down to its idle state. The field
  // dissolves over REST_BREATHS breaths (an exhale, slower; thawed first), the loops fade over LOOP_FADE_MS and are
  // let go. A touch wakes it: what is left of the field stays, the loops left play at full level again.
  static constexpr uint32_t REST_MS = 90000, LOOP_FADE_MS = 12000;
  static constexpr int REST_BREATHS = 3;
  bool resting = false;
  float loopLevel = 1;  // the loops' level, 0 to 1
  void wake(uint32_t now) {
    activeAt = now;
    if (resting) resting = false, restLeft = 0, loopLevel = 1;
  }
  // Whether drums play: drumming, or a cluster playing (not faded out)
  bool drumsPlaying() const {
    if (drumming) return true;
    if (loopLevel <= 0) return false;
    for (const auto& cl : clusters)
      if (cl.used && !cl.held) return true;
    return false;
  }

private:
  uint32_t activeAt = 0;
  int restLeft = 0;
  void rest(bool touching, uint32_t now, uint32_t dt) {
    if (touching || !activeAt) return wake(now);
    if (!resting && now - activeAt >= REST_MS) resting = true, restLeft = REST_BREATHS * BREATH, frozen = false, exhaling = 0, drumming = false;
    if (!resting || loopLevel <= 0) return;
    loopLevel = std::max(0.0f, loopLevel - static_cast<float>(dt) / LOOP_FADE_MS);
    if (loopLevel <= 0) clearClusters();
  }
  static constexpr uint32_t DOUBLE_SWIPE_MS = 1500;  // a second swipe this soon after the first clears the field
  static constexpr float BEND_PER_OCTAVE = 2.0f, BEND_MOST = 3.0f;  // semitones a pinch bends, by its span's doubling
  float bendPull = 0, bendSpeed = 0;
  uint32_t springAt = 0;
  // The bend follows its pull while a pinch holds it, and springs back to rest (a little past) once it lets go
  void spring(uint32_t now) {
    const float dt = springAt ? std::fmin(0.1f, static_cast<float>(now - springAt) / 1000.0f) : 0.0f;
    springAt = now;
    const bool pinching = gesture && gestureCount == 2 && downCount() == 2;
    if (!pinching) bendPull = 0;
    if (pinching) {
      bend += (bendPull - bend) * std::fmin(1.0f, dt * 25.0f), bendSpeed = 0;
      return;
    }
    // (a spring of about 2.5 Hz, damped to settle within a second)
    const float k = 250.0f, c = 9.0f;
    bendSpeed += (-k * bend - c * bendSpeed) * dt;
    bend += bendSpeed * dt;
    if (std::fabs(bend) < 0.002f && std::fabs(bendSpeed) < 0.01f) bend = 0, bendSpeed = 0;
  }
  uint32_t rng = 1, lastGen = 0, lastNow = 0;
  bool started = false;
};

}  // namespace voxcell::instrument
