#pragma once
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <cstring>

#include "grains.h"
#include "life.h"
#include "living.h"
#include "perc.h"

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
  bool carve;         // a rule that settles into a still maze: a hold digs round the finger, a spawn blasts a hole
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
enum class Did : uint8_t { None, Glider, Brush, Rate, Key, Exhale, Freeze, Thaw, Clear, Drums, Seed, Draw, Mute, Unmute };
// Each one's gesture and its effect, as the screen and the README name them
struct DidName {
  const char *gesture, *effect;
};
inline constexpr DidName DID_NAMES[] = {
    {"", ""},           {"Double Tap", "Spawn"},  {"Hold", "Paint"},   {"Spread", "Tempo"},
    {"Twist", "Key"},   {"Swipe", "Exhale"},      {"Palm", "Freeze"},  {"Palm", "Thaw"},
    {"Double Swipe", "Clear"}, {"Tap a Beat", "Drums"}, {"Tap", "Seed"}, {"Drag", "Draw"},
    {"Hold", "Mute"},   {"Hold", "Unmute"},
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
  static constexpr uint32_t TAP_MS = 350;          // a touch shorter than this that hardly moved is a tap
  static constexpr uint32_t DOUBLE_TAP_MS = 450;   // a second tap landing this soon after the first lifted, this near: a glider
  static constexpr int DOUBLE_TAP_SLOP = 64;
  static constexpr int TAP_SLOP = 20;              // pixels a tap may move (the GT911 reads a quick tap a little apart)
  static constexpr uint32_t HOLD_MS = 300;         // still this long: a hold
  static constexpr uint32_t MUTE_MS = 450;         // held this long while drumming: its quadrant muted or unmuted
  static constexpr uint32_t FREEZE_MS = 1200;      // four fingers or more held this long freeze the field (a palm)
  static constexpr int PALM = 4;
  static constexpr int SWIPE = 80;                 // pixels three fingers travel to exhale
  // Finger drumming: three taps whose gaps agree within BEAT_AGREE, BEAT_MIN_MS to BEAT_MAX_MS apart, start it
  static constexpr uint32_t BEAT_MIN_MS = 150, BEAT_MAX_MS = 1500;
  static constexpr float BEAT_AGREE = 0.12f;
  static constexpr float BEAT_PULL = 0.1f;   // how far each hit pulls the tempo and the phase toward itself
  static constexpr int QUIET_BEATS = 8;      // two bars of four without a hit end it
  static constexpr float DRUM_LEVEL = 1.6f;  // a hit's level: over the pads, as played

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
    if (drumming && now - lastDrumAt > QUIET_BEATS * beatMs) drumming = false;
    if (beatMs) loops(now);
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
  // Finger drumming: on once three taps keep a beat, until another gesture or QUIET_BEATS without a hit. While
  // on, every finger landing is a hit and the field's generation is the tapped beat (two of them under
  // MIN_GENERATION_MS). A hit sounds the four corners' drums blended by where it lands (perc::blend), shaped by
  // how its part is played: hits near each other (PART_PX) are a part, heavy when slow and steady, light when
  // fast and varied.
  bool drumming = false;
  uint32_t beatMs = 0;
  static constexpr int PARTS = 4, GAPS = 6;
  static constexpr int PART_PX = 120;
  // A part keeps what the player struck, step by step (four a beat), the last HISTORY steps, and predicts the next:
  // a small ensemble, one predictor for each of PERIODS. Each holds a confidence for every step of its period,
  // raised by a hit there (more when it was predicted: a match) and lowered by a step passed without one, and the
  // ensemble trusts each by how often its predictions matched (its score, sharpened). While the player plays the
  // part it learns; the moment the player stops (a step the ensemble wanted passes a third of a step without a
  // hit; before it trusts a period, the last hit plus the longest gap), the loop plays on from that very step:
  // the best predictor's period, each step the ensemble's confidence there. Playing in it again takes it back
  // and it learns on. With evolve (a drum knob) a loop varies: each step as likely as its
  // weight, now and then lending some of it to a neighbour (more often as the field churns), the whole slowly
  // fading; a heavy part (slow and steady) stays as it was. Births add ghost notes between a light part's hits.
  static constexpr int STEPS = 32, STEPS_A_BEAT = 4, HISTORY = 64;
  static constexpr uint8_t LOOP_ON = 115;  // 0.45 of 255
  static constexpr float PLAYS = 0.5f;     // the ensemble's confidence a step of a loop needs at all
  static constexpr int PERIODS[] = {4, 8, 12, 16, 24, 32};
  static constexpr int PREDICTORS = 6, SLOTS = 96;  // the predictors, and their steps together
  static constexpr int SLOT_AT[PREDICTORS] = {0, 4, 12, 24, 40, 64};
  static constexpr float HIT_RAISE = 0.6f, MATCH_RAISE = 0.8f, MISS_KEEP = 0.7f, SCORE_RATE = 0.2f;
  static constexpr float TRUST = 0.65f;  // a predictor's score from which the ensemble's wants stop the player
  // Sure of a step (a predictor scoring SURE_SCORE, the ensemble SURE there), the part plays it on the step itself,
  // before the player's hit: a hit of the player's within ABSORB of a step after it is that hit (counted, not
  // sounded twice), and when none comes the loop has already begun, in time
  static constexpr float SURE_SCORE = 0.8f, SURE = 0.75f, ABSORB = 0.5f;
  static constexpr uint32_t ABSORB_MS = 80;
  static constexpr int TRUST_HITS = 6;   // and the hits it must have learnt first
  struct Part {
    float x = 0, y = 0;
    uint32_t last = 0;  // its latest hit (0: none)
    uint16_t gap[GAPS] = {};
    int gaps = 0;
    float heavy = 0, light = 0;
    // listening: the steps struck (bit i: `i` steps before the clock's), where and in which colour (by step % HISTORY)
    bool live = false;
    uint64_t seen = 0;
    bool early = false;  // struck ahead of the step it belongs to: counted when the clock reaches it
    uint32_t lastStep = 0;
    int16_t hx[HISTORY] = {}, hy[HISTORY] = {};
    uint8_t hc[HISTORY] = {};
    uint32_t stopAt = 0;  // a missed hit's deadline (0: none)
    uint32_t closedAt = 0;  // the clock's step when its loop took over
    uint32_t spokeAt = 0;   // when it last played a step ahead of the player (0: not this step)
    // the predictors: a confidence and where it was struck for each step of each period, and each one's score
    float conf[SLOTS] = {};
    int16_t px[SLOTS] = {}, py[SLOTS] = {};
    uint8_t pc[SLOTS] = {};
    float score[PREDICTORS] = {0.5f, 0.5f, 0.5f, 0.5f, 0.5f, 0.5f};
    int learnt = 0;  // hits learnt
    // its loop: `period` steps (0: none), step j sounding at clock steps where step % period == j
    int period = 0;
    uint8_t weight[STEPS] = {};
    int16_t sx[STEPS] = {}, sy[STEPS] = {};
    uint8_t colour[STEPS] = {};
    int strength() const {
      int w = 0;
      for (int j = 0; j < period; ++j) w += weight[j];
      return w;
    }
    int quadrant(int half) const { return y < half ? (x >= half ? perc::PERC : perc::HAT) : (x >= half ? perc::SNARE : perc::KICK); }
  };
  Part parts[PARTS];
  bool muted[4] = {};  // by quadrant (perc::Corner): a muted quadrant's loops are silent
  // The drums' knobs (rings::Drum), 0 to 1: level, tone (an octave either way), decay, snap (noise), evolve
  float drumKnob[5] = {0.5f, 0.5f, 0.5f, 0.5f, 0.3f};
  // The loop clock: when its bar began (STEPS steps), the step within it, and the steps since it started
  uint32_t loopAt = 0;                 // (where it began: the third tap)
  uint32_t stepAt = 0, nextStepAt = 0;  // this step's start, and the next one's
  int loopStep = -1;
  uint32_t clock = 0;
  uint32_t stepMs() const { return beatMs / STEPS_A_BEAT ? beatMs / STEPS_A_BEAT : 1; }
  // whether the player plays a part now
  static bool playing(const Part& p, uint32_t) { return p.live; }
  // The corners' weights at (x, y): bilinear, eased so each quadrant is mostly its own corner
  static void cornerWeights(int x, int y, float (&w)[4]) {
    const auto ease = [](float t) {
      t = t < 0 ? 0 : t > 1 ? 1 : t;
      return t * t * (3.0f - 2.0f * t);
    };
    const float u = ease(static_cast<float>(x) / SCREEN), v = ease(static_cast<float>(y) / SCREEN);  // v: 1 at the bottom
    w[perc::KICK] = (1 - u) * v, w[perc::SNARE] = u * v, w[perc::HAT] = (1 - u) * (1 - v), w[perc::PERC] = u * (1 - v);
  }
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
    bool holding = false;   // held still, then perhaps moved: a living brush
    bool muting = false;    // held while drumming: muted (or unmuted) its quadrant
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
    // held fingers keep the cells under them alive (a plus of five in their colour)
    for (auto& t : touches)
      if (t.down && t.holding && !gesture) {
        const int c = cellAt(t.x, t.y);
        if (c < 0) continue;
        static constexpr int PLUS[5][2] = {{0, 0}, {1, 0}, {-1, 0}, {0, 1}, {0, -1}};
        if (MOODS[moodIndex].carve)  // in a maze, the finger digs: the 5 x 5 round it (but its corners) cleared
          for (int dy = -2; dy <= 2; ++dy)
            for (int dx = -2; dx <= 2; ++dx)
              if (std::abs(dx) + std::abs(dy) < 4) life.state[cellOf(c % COLS + dx, c / COLS + dy)] = 0;
        for (auto& d : PLUS) set((c % COLS + d[0] + COLS) % COLS, (c / COLS + d[1] + ROWS) % ROWS, t.colour, false);
      }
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
      if (struck || !born || !life.state[i]) continue;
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
      if (!life.state[i]) continue;  // gone with the exhale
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

  // The fingers. One finger alone taps, drags and holds; once a second lands, the contact is a
  // gesture of the hand until every finger lifts: two pinch (the rate) and turn (the key), three or
  // more swipe (the exhale), five held still freeze.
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
        if (!gesture && !t.dragging && !t.holding && !t.muting && now - t.at < TAP_MS) any |= tap(t, now);
        t.down = false;
        continue;
      }
      if (gesture) {
        t.x = f[k].x, t.y = f[k].y;
        continue;
      }
      const int dx = f[k].x - t.x, dy = f[k].y - t.y;
      const bool far = std::abs(f[k].x - t.x0) > TAP_SLOP || std::abs(f[k].y - t.y0) > TAP_SLOP;
      if (t.muting) {  // a hold that muted: nothing more until it lifts
        t.x = f[k].x, t.y = f[k].y;
        continue;
      }
      if (drumming && far) drumming = false;  // a drag: the field's again
      if (drumming && now - t.at >= MUTE_MS) {  // a hold while drumming: its quadrant muted or unmuted
        t.muting = true;
        toggleMute(t.x0, t.y0);
        any = true;
        continue;
      }
      if (!drumming && !t.holding && !t.dragging && !far && now - t.at >= HOLD_MS) {
        t.holding = true, t.hx = f[k].x, t.hy = f[k].y, told(Did::Brush, f[k].x, f[k].y);
        any |= stroke(t, f[k].x, f[k].y);
      }
      if (!t.holding && !t.dragging && far) t.dragging = true, told(Did::Draw, f[k].x, f[k].y);
      if (t.holding) {
        // a held finger moved up or down steps its colour, a scale step a cell of travel
        const int steps = (t.hy - f[k].y) / CELL;
        const uint8_t c = static_cast<uint8_t>(((t.colour0() + steps) % scale.count + scale.count) % scale.count);
        if (c != t.colour) t.colour = c, any = true;
        const float p = pressureOf(t, f[k].size);
        if (std::fabs(p - t.pressure) > 0.05f) t.pressure = p, any = true;
      }
      if ((t.dragging || t.holding) && (dx || dy)) {
        any |= stroke(t, f[k].x, f[k].y);
        if (t.dragging) {
          const float speed = std::sqrt(static_cast<float>(dx * dx + dy * dy));  // pixels a loop
          sparkle = std::fmin(1.0f, sparkle + speed / 400.0f);
          hurry = std::fmin(1.0f, hurry + speed / 600.0f);
        }
      }
      t.x = f[k].x, t.y = f[k].y;
    }
    // new fingers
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
          if (drumming) drum(t.x0, t.y0, t.colour, now), any = true;
          break;
        }
    }
    const int count = downCount();
    if (count >= 2 && !gesture && !gestureDone && !drumming) startGesture(count, now);
    if (gesture) any |= handGesture(count, was, now);
    if (count == 0) gesture = gestureDone = false;  // every finger up: the next contact starts afresh
    return any;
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

  bool tap(const Touch& t, uint32_t now) {
    if (drumming) return false;  // struck as it landed
    if (rhythm(t.at)) {          // the third of a steady beat: the two before it taken back, the drums
      const uint32_t beat = (t.at - beforeTap[0].at) / 2;
      for (int i = 1; i >= 0; --i) takeBack(beforeTap[i]);
      beforeTap[0] = beforeTap[1] = Before{};
      lastTapAt = 0;
      startDrums(beat, t, now);
      return true;
    }
    remember(t);
    const bool twice = lastTapAt && t.at - lastTapAt < DOUBLE_TAP_MS && std::abs(t.x0 - lastTapX) < DOUBLE_TAP_SLOP &&
                       std::abs(t.y0 - lastTapY) < DOUBLE_TAP_SLOP;
    tapX = t.x0, tapY = t.y0, tapColour = t.colour, ++tapVersion;
    if (twice) {
      glider(t.x0, t.y0, t.colour);
      lastTapAt = 0;
      told(Did::Glider, t.x0, t.y0);
    } else {
      plant(t.x0, t.y0, t.colour);
      lastTapAt = now, lastTapX = t.x0, lastTapY = t.y0;
      told(Did::Seed, t.x0, t.y0);
    }
    return true;
  }

  // What the 5 x 5 round a tap held before it planted there (or launched a glider), the latest two, to take
  // back when the next tap makes them a beat (5 x 5: a seed may have grown a generation or two since)
  struct Before {
    uint32_t at = 0;  // its landing (0: none)
    int cx = 0, cy = 0;
    uint8_t state[25] = {}, age[25] = {};
  };
  Before beforeTap[2];
  void remember(const Touch& t) {
    const int c = cellAt(t.x0, t.y0);
    beforeTap[0] = beforeTap[1];
    Before& b = beforeTap[1];
    b = Before{};
    if (c < 0) return;
    b.at = t.at ? t.at : 1, b.cx = c % COLS, b.cy = c / COLS;
    for (int k = 0; k < 25; ++k) {
      const int i = cellOf(b.cx + k % 5 - 2, b.cy + k / 5 - 2);
      b.state[k] = life.state[i], b.age[k] = age[i];
    }
  }
  void takeBack(const Before& b) {
    if (!b.at) return;
    for (int k = 0; k < 25; ++k) {
      const int i = cellOf(b.cx + k % 5 - 2, b.cy + k / 5 - 2);
      life.state[i] = b.state[k], age[i] = b.age[k];
    }
  }
  static int cellOf(int x, int y) { return ((y + ROWS) % ROWS) * COLS + (x + COLS) % COLS; }
  // Whether a tap landing at `at` is the third of a steady beat with the two before it
  bool rhythm(uint32_t at) const {
    if (!beforeTap[0].at || !beforeTap[1].at) return false;
    const uint32_t a = beforeTap[1].at - beforeTap[0].at, b = at - beforeTap[1].at;
    const auto fits = [](uint32_t g) { return g >= BEAT_MIN_MS && g <= BEAT_MAX_MS; };
    if (!fits(a) || !fits(b)) return false;
    const float d = std::fabs(static_cast<float>(a) - static_cast<float>(b));
    return d <= BEAT_AGREE * static_cast<float>(a > b ? a : b);
  }
  void startDrums(uint32_t beat, const Touch& t, uint32_t now) {
    drumming = true;
    beatMs = beat, hurry = 0;
    followBeat();
    lastGen = t.at;  // the third tap is the generation's first beat
    lastHitAt = 0;
    for (auto& p : parts) p.gaps = 0;
    loopAt = stepAt = t.at, nextStepAt = t.at + stepMs(), loopStep = 0, undo.part = -1;  // the third tap is a bar's first step
    told(Did::Drums, t.x0, t.y0);
    drum(t.x0, t.y0, t.colour, now);
  }
  // The field's generation: the beat, or two under the shortest generation
  void followBeat() {
    uint32_t g = beatMs < MIN_GENERATION_MS ? 2 * beatMs : beatMs;
    generationMs = g < MIN_GENERATION_MS ? MIN_GENERATION_MS : g > MAX_GENERATION_MS ? MAX_GENERATION_MS : g;
  }
  // A finger drum at (x, y): its quadrant's role, softer toward the centre; it pulls the beat toward itself
  void drum(int x, int y, uint8_t colour, uint32_t now) {
    if (lastHitAt) {  // a gap near the beat nudges the tempo
      const float gap = static_cast<float>(now - lastHitAt), beat = static_cast<float>(beatMs);
      if (std::fabs(gap - beat) <= BEAT_AGREE * beat) {
        beatMs = static_cast<uint32_t>(beat + BEAT_PULL * (gap - beat) + 0.5f);
        beatMs = beatMs < BEAT_MIN_MS ? BEAT_MIN_MS : beatMs > BEAT_MAX_MS ? BEAT_MAX_MS : beatMs;
        followBeat();
      }
    }
    if (beatMs) {  // and its phase: the generations' and the loops' start move a tenth of the way to the nearest beat
      pull(lastGen, now);
      pullSteps(now);
      loops(now);  // the clock at its step now, before the hit is counted in it
    }
    lastHitAt = lastDrumAt = now;
    Part& p = partOf(x, y, now);
    undo = {static_cast<int>(&p - parts), p.live, p.lastStep, p.seen, p.early};
    if (!p.live) {  // taken back from its loop: listening on where it stopped if that was a moment ago, else afresh
      const uint32_t since = clock - p.closedAt;
      p.seen = p.period && since < 16 ? p.seen << since : 0;
      p.live = true, p.early = false;
    }
    // the hit's step: this one, or the next when it is past this one's middle
    const uint32_t step = stepMs();
    bool ahead = loopStep >= 0 && static_cast<int32_t>(now - stepAt) > static_cast<int32_t>(step / 2);
    // (a part that knows its pattern takes a hit near a boundary for the step it expects: a late hit is this
    // step's when this one wants a hit and the next doesn't)
    if (ahead && trusted(p) && now - stepAt < step * 9 / 10 && predict(p, clock) > predict(p, clock + 1) + 0.3f) ahead = false;
    const uint32_t k = clock + (ahead ? 1 : 0);
    if (ahead) p.early = true;
    else p.seen |= 1;
    p.lastStep = k, p.stopAt = 0;
    p.hx[k % HISTORY] = static_cast<int16_t>(x), p.hy[k % HISTORY] = static_cast<int16_t>(y), p.hc[k % HISTORY] = colour;
    if (p.spokeAt && !ahead && now - p.spokeAt < std::max(ABSORB_MS, static_cast<uint32_t>(ABSORB * static_cast<float>(step)))) {
      p.spokeAt = 0;  // the hit the part played for it: counted, not sounded again
      return;
    }
    perc::Strike s = strikeAt(x, y, colour, p, 1.0f);
    addHit(s);
  }
  // Part p's step at clock step `at`, struck where it was learnt
  void sound(Part& p, uint32_t at, uint32_t, float level) {
    if (muted[p.quadrant(SCREEN / 2)] || loopLevel <= 0) return;
    level *= loopLevel;
    const int k = best(p), i = SLOT_AT[k] + static_cast<int>(at % static_cast<uint32_t>(PERIODS[k]));
    addHit(strikeAt(p.px[i], p.py[i], p.pc[i], p, level));
  }
  uint32_t lastHitAt = 0, lastDrumAt = 0;
  // The loop clock's phase moved PHASE_PULL of the way to put a beat at now, for a hit within PHASE_WITHIN of a beat:
  // the steps follow where the player feels the beat, so a hit lands near its step's start, not across a boundary
  static constexpr float PHASE_PULL = 0.3f, PHASE_WITHIN = 0.25f;
  void pullSteps(uint32_t now) {
    if (loopStep < 0) return;
    const int32_t step = static_cast<int32_t>(stepMs()), beat = STEPS_A_BEAT * step;
    int32_t off = static_cast<int32_t>(loopStep % STEPS_A_BEAT) * step + static_cast<int32_t>(now - stepAt);  // since this beat
    if (off > beat / 2) off -= beat;
    if (std::abs(off) > static_cast<int32_t>(PHASE_WITHIN * static_cast<float>(beat))) return;
    const int32_t by = static_cast<int32_t>(PHASE_PULL * static_cast<float>(off));
    stepAt += static_cast<uint32_t>(by), nextStepAt += static_cast<uint32_t>(by);
  }
  // A clock's start (at or before now) moved BEAT_PULL of the way to put a beat at now, never past now: only
  // for a hit near a beat (within BEAT_AGREE of it), so hits between the beats leave the clock be
  void pull(uint32_t& start, uint32_t now) const {
    int32_t off = static_cast<int32_t>((now - start) % beatMs);
    if (off > static_cast<int32_t>(beatMs / 2)) off -= static_cast<int32_t>(beatMs);
    if (std::abs(off) > static_cast<int32_t>(BEAT_AGREE * static_cast<float>(beatMs))) return;
    const int32_t by = static_cast<int32_t>(BEAT_PULL * static_cast<float>(off));
    if (static_cast<int32_t>(now - start) >= by) start += static_cast<uint32_t>(by);
  }
  // A drum at (x, y) in `colour` for part p: the four corners blended by where, shaped by how p is played and
  // by the drums' knobs, `level` of a played hit
  perc::Strike strikeAt(int x, int y, uint8_t colour, const Part& p, float level) const {
    // the corners: kick and snare in the key, the metal high, the mood's body in the colour under the finger
    const int tonic = root + key;
    const auto within = [](int lo, int pc) { return static_cast<float>(lo + ((pc - lo) % 12 + 12) % 12); };
    const perc::Body body = perc::KITS[moodIndex % 5].mid;
    const perc::Vector v[4] = {
        {perc::KICK_SHAPE, within(28, tonic)},       // E1 to D#2
        {perc::SNARE_SHAPE, within(48, tonic + 7)},  // its fifth, an octave and more up
        {perc::HAT_SHAPE, within(91, tonic)},
        {perc::SHAPES[static_cast<int>(body)],
         pitchOf((colour % scale.count) * BANDS + 2) + 12.0f * perc::SHAPES[static_cast<int>(body)].octave},
    };
    float w[4];
    cornerWeights(x, y, w);
    perc::Strike s;
    s.finger = true;
    s.cell = static_cast<int16_t>(cellAt(x, y));
    s.shape = perc::blend(v, w, p.heavy, p.light, s.pitch);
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
    s.level = level * 2.0f * drumKnob[0] * DRUM_LEVEL * (1.0f + 0.2f * p.heavy - 0.4f * p.light);
    s.pan = 0.5f * (static_cast<float>(x) / (SCREEN / 2) - 1.0f);
    // its General MIDI note: by how it is played, else by its nearest corner
    static constexpr uint8_t GM[4] = {36, 38, 42, 0};
    s.gm = p.heavy > 0.5f ? 36 : p.light > 0.5f ? (s.shape.noiseS > 0.1f ? 46 : 42) : GM[cornerAt(x, y)];
    return s;
  }
  // Each mood's drum kit over the corners' blend: its tails stretched (decay), darkened, tuned (semitones)
  struct DrumKit {
    float decay, dark, tone;
  };
  static constexpr DrumKit DRUM_KITS[5] = {
      {1.0f, 0.0f, 0},     // garden: as the corners are
      {1.3f, 0.2f, -2},    // tide: longer, a little darker, lower
      {0.8f, 0.6f, -5},    // moss: short and muffled, low
      {0.6f, 0.0f, 7},     // rain: short, bright, high
      {1.5f, 0.1f, 0},     // coral: long, swelling
  };
  // The loop clock: each step it reaches, the parts the player plays listen (and notice a missed hit), the
  // parts left to themselves play their loops
  void loops(uint32_t now) {
    // (each step as long as the beat is when it begins: a nudged tempo moves the next step, never the clock's count)
    // (a stall's steps passed one by one, two bars of them at most)
    if (static_cast<int32_t>(now - nextStepAt) >= static_cast<int32_t>(2 * STEPS * stepMs())) nextStepAt = now;
    for (int guard = 0; static_cast<int32_t>(now - nextStepAt) >= 0 && guard < 2 * STEPS; ++guard) {
      const uint32_t step = stepMs();
      stepAt = nextStepAt, nextStepAt += step;
      loopStep = (loopStep + 1) % STEPS;
      ++clock;
      for (auto& p : parts) tick(p, now, step);
    }
    for (auto& p : parts)  // a missed hit's deadline passed: the player stopped, the loop plays on from this step
      if (p.live && p.stopAt && static_cast<int32_t>(now - p.stopAt) >= 0) {
        p.stopAt = 0;
        const bool spoke = p.spokeAt != 0;
        if (close(p) && !spoke) play(p, now);
      }
  }
  void tick(Part& p, uint32_t now, uint32_t step) {
    if (!p.last) return;
    if (p.live) {
      learn(p, clock - 1, (p.seen & 1u) != 0);  // the step just passed, struck or not
      p.seen = p.seen << 1 | (p.early ? 1u : 0u);
      p.early = false;
      // where its rhythm wants a hit now: where the ensemble predicts one, once it trusts a period; else the
      // last hit plus the longest gap it played lately
      const int gap = longestGap(p);
      const bool trusted = this->trusted(p);
      const bool wanted = trusted ? predict(p, clock) > 0.5f : gap > 0 && clock == p.lastStep + static_cast<uint32_t>(gap);
      if (wanted && !(p.seen & 1) && !p.stopAt) p.stopAt = now + step / 3;
      p.spokeAt = 0;
      if (wanted && trusted && !(p.seen & 1) && p.score[best(p)] >= SURE_SCORE && predict(p, clock) >= SURE) {
        sound(p, clock, now, 1.0f);  // on the step, ahead of the player
        p.spokeAt = now ? now : 1;
      }
      if (gap <= 0 && clock - p.lastStep > static_cast<uint32_t>(STEPS)) p.live = false;  // a lone hit: no loop
      return;
    }
    play(p, now);
  }
  // The longest gap (steps) between the hits of the part's last two bars, once it has three (0: fewer)
  static int longestGap(const Part& p) {
    int hits = 0, longest = 0, prev = -1;
    for (int i = 0; i < STEPS; ++i)
      if (p.seen >> i & 1u) {
        if (prev >= 0 && i - prev > longest) longest = i - prev;
        prev = i, ++hits;
      }
    return hits >= 3 ? longest : 0;
  }
  // The ensemble's confidence of a hit at clock step `at`: each predictor's at its step, trusted by score^4
  static float predict(const Part& p, uint32_t at) {
    float sum = 0, weights = 0;
    for (int k = 0; k < PREDICTORS; ++k) {
      const float w = p.score[k] * p.score[k] * p.score[k] * p.score[k];
      sum += w * p.conf[SLOT_AT[k] + static_cast<int>(at % static_cast<uint32_t>(PERIODS[k]))];
      weights += w;
    }
    return weights > 0 ? sum / weights : 0;
  }
  static bool trusted(const Part& p) { return p.learnt >= TRUST_HITS && p.score[best(p)] >= TRUST; }
  // The predictor scoring best (the shorter on a tie)
  static int best(const Part& p) {
    int b = 0;
    for (int k = 1; k < PREDICTORS; ++k)
      if (p.score[k] > p.score[b] + 0.01f) b = k;
    return b;
  }
  // Step `at` passed, struck or not: each predictor scored on whether it said so, its confidence there moved
  static void learn(Part& p, uint32_t at, bool hit) {
    for (int k = 0; k < PREDICTORS; ++k) {
      const int i = SLOT_AT[k] + static_cast<int>(at % static_cast<uint32_t>(PERIODS[k]));
      const bool said = p.conf[i] > 0.5f;
      if (said || hit) p.score[k] += SCORE_RATE * ((said == hit ? 1.0f : 0.0f) - p.score[k]);
      if (hit) {
        p.conf[i] += (said ? MATCH_RAISE : HIT_RAISE) * (1.0f - p.conf[i]);
        p.px[i] = p.hx[at % HISTORY], p.py[i] = p.hy[at % HISTORY], p.pc[i] = p.hc[at % HISTORY];
      } else {
        p.conf[i] *= MISS_KEEP;
      }
    }
    if (hit) ++p.learnt;
  }
  // The player stopped: the part's loop from what it played; false when there was no pattern to keep
  bool close(Part& p) {
    p.live = false;
    p.closedAt = clock;
    const uint64_t h = p.seen;  // bit i: `i` steps before now (the step whose hit was missed is bit 0, empty)
    int span = 0;
    for (int i = 0; i < HISTORY; ++i)
      if (h >> i & 1u) span = i + 1;
    if (span == 0) return false;
    for (int j = 0; j < STEPS; ++j) p.weight[j] = 0;
    if (p.learnt >= TRUST_HITS && p.score[best(p)] >= TRUST) {  // the ensemble's loop: the best period, its confidences
      const int k = best(p), period = PERIODS[k];
      p.period = period;
      for (int i = 0; i < period; ++i) {
        const uint32_t at = clock + static_cast<uint32_t>(i);
        const int j = static_cast<int>(at % static_cast<uint32_t>(period));
        const float c = predict(p, at);
        if (c < PLAYS) continue;
        p.weight[j] = static_cast<uint8_t>(std::min(255.0f, 255.0f * c + 0.5f));
        int from = SLOT_AT[k] + j;  // where it was struck: the best predictor's, else the surest that knows
        if (p.conf[from] <= 0.05f)
          for (int q = 0; q < PREDICTORS; ++q) {
            const int o = SLOT_AT[q] + static_cast<int>(at % static_cast<uint32_t>(PERIODS[q]));
            if (p.conf[o] > p.conf[from]) from = o;
          }
        p.sx[j] = p.px[from], p.sy[j] = p.py[from], p.colour[j] = p.pc[from];
      }
      return true;
    }
    const int period = std::min(STEPS, (span + STEPS_A_BEAT - 1) / STEPS_A_BEAT * STEPS_A_BEAT);
    p.period = period;
    for (int i = 0; i < period; ++i) {  // the last repeat as played: step (clock - i) is loop step (clock - i) % period
      const uint32_t at = clock - static_cast<uint32_t>(i);
      const int j = static_cast<int>(at % static_cast<uint32_t>(period));
      const bool a = h >> i & 1u, b = h >> (i + period) & 1u;
      if (!a && !b) continue;
      const uint32_t from = a ? at : at - static_cast<uint32_t>(period);
      p.weight[j] = a && b ? 255 : a ? 230 : 140;
      p.sx[j] = p.hx[from % HISTORY], p.sy[j] = p.hy[from % HISTORY], p.colour[j] = p.hc[from % HISTORY];
    }
    return true;
  }
  // A loop's step at the clock: played as learnt, varied by evolve, ghosted by births
  void play(Part& p, uint32_t) {
    if (!p.period || muted[p.quadrant(SCREEN / 2)]) return;
    const int j = static_cast<int>(clock % static_cast<uint32_t>(p.period));
    const float evolve = drumKnob[4];
    const float pop = clamp01(static_cast<float>(field.alive) / (CELLS * 0.3f));
    const float born = clamp01(static_cast<float>(field.born) / 12.0f);
    const float churn = field.alive ? clamp01(static_cast<float>(field.born + field.died) / static_cast<float>(field.alive)) : 0;
    const float accent = 0.85f + 0.3f * pop;  // a busy field plays a little harder
    const auto roll = [this](float chance) { return static_cast<float>(Life<COLS, ROWS>::next(rng) % 1000) < 1000.0f * chance; };
    if (!p.weight[j]) {  // a ghost between a light part's hits, as the field gives birth
      const float ghost = born * (0.15f + 0.35f * p.light) * (0.5f + 0.5f * evolve) * (1.0f - p.heavy);
      if (ghost <= 0 || !roll(ghost)) return;
      int near = -1;
      for (int d = 1; d < p.period && near < 0; ++d)
        if (p.weight[(j + p.period - d) % p.period]) near = (j + p.period - d) % p.period;
      if (near < 0) return;
      addHit(strikeAt(p.sx[near], p.sy[near], p.colour[near], p, 0.3f * accent));
      return;
    }
    const float w = p.weight[j] / 255.0f;
    const float chance = (1.0f - evolve) * (p.weight[j] >= LOOP_ON ? 1.0f : 0.0f) + evolve * w;
    if (!roll(chance)) return;
    addHit(strikeAt(p.sx[j], p.sy[j], p.colour[j], p, (0.7f + 0.3f * w) * accent));
    if (evolve > 0 && p.heavy < 0.5f) {  // evolving: a little of it to a neighbour now and then, the whole slowly fading
      if (roll(0.08f * evolve * (0.5f + churn))) {
        static constexpr int NEAR[4] = {-1, 1, 2, -2};
        const int to = (j + NEAR[Life<COLS, ROWS>::next(rng) % 4] + p.period) % p.period;
        p.weight[to] = static_cast<uint8_t>(std::min(255, p.weight[to] + p.weight[j] * 3 / 10));
        p.sx[to] = p.sx[j], p.sy[to] = p.sy[j], p.colour[to] = p.colour[j];
      }
      p.weight[j] = static_cast<uint8_t>(p.weight[j] * (1.0f - 0.01f * evolve));
    }
  }
  // The hit a hold began with, taken back when the hold mutes (it was no hit of the pattern)
  struct Undo {
    int part = -1;
    bool live = false;
    uint32_t lastStep = 0;
    uint64_t seen = 0;
    bool early = false;
  } undo;
  // A hold while drumming: its quadrant muted, or unmuted
  void toggleMute(int x, int y) {
    if (undo.part >= 0) {
      Part& p = parts[undo.part];
      p.live = undo.live, p.lastStep = undo.lastStep, p.seen = undo.seen, p.early = undo.early, p.stopAt = 0;
      undo.part = -1;
    }
    const int q = cornerAt(x, y);
    muted[q] = !muted[q];
    told(muted[q] ? Did::Mute : Did::Unmute, x, y);
  }
  // Loops exhaled (halved) or cleared with the field
  void exhaleLoops(bool clear) {
    for (auto& p : parts) {
      if (clear) p = Part{};
      else
        for (auto& w : p.weight) w >>= 1;
    }
  }
  // The part a hit at (x, y) joins (the nearest within PART_PX, else the longest quiet one, anew), its
  // character updated from its gaps against the beat
  Part& partOf(int x, int y, uint32_t now) {
    Part* best = nullptr;
    float nearest = PART_PX;
    for (auto& p : parts)
      if (p.last) {
        const float d = std::hypot(p.x - x, p.y - y);
        if (d < nearest) nearest = d, best = &p;
      }
    if (!best) {  // a new part: in place of the weakest loop the player isn't playing
      best = &parts[0];
      for (auto& p : parts)
        if (!p.live && (best->live || p.strength() < best->strength())) best = &p;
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
    swiped = false, froze = false;
  }
  bool handGesture(int count, int was, uint32_t now) {
    bool any = false;
    if (count > gestureCount) {  // more fingers came: the gesture begins again with them
      gestureCount = count;
      pairFrom(span0, angle0);
      rate0 = generationMs, key0 = key;
      centroid(cx0, cy0);
      gestureAt = now;
    }
    if (count < was && count < 2) gestureDone = true;  // fingers lifted: no new gesture until all are up
    if (gestureCount == 2 && count == 2) {
      float span, angle;
      pairFrom(span, angle);
      if (span0 > 20 && span > 20) {
        // apart is slower (time stretched), together faster
        float ms = rate0 * span / span0;
        ms = ms < MIN_GENERATION_MS ? MIN_GENERATION_MS : ms > MAX_GENERATION_MS ? MAX_GENERATION_MS : ms;
        if (static_cast<uint32_t>(ms) != generationMs) generationMs = static_cast<uint32_t>(ms), told(Did::Rate);
        bendPull = std::fmax(-BEND_MOST, std::fmin(BEND_MOST, BEND_PER_OCTAVE * std::log2(span / span0)));
        // a turn of 30 degrees is a fifth
        float turn = angle - angle0;
        while (turn > 180) turn -= 360;
        while (turn < -180) turn += 360;
        const int fifths = static_cast<int>(std::lround(turn / 30.0f));
        const int k = ((key0 + 7 * fifths) % 12 + 12) % 12;
        if (k != key) key = k, ++keyVersion, retune(), any = true, told(Did::Key);
      }
    }
    if (gestureCount >= 3 && count >= 3) {
      int x, y;
      centroid(x, y);
      const int moved = std::abs(x - cx0) + std::abs(y - cy0);
      if (!swiped && moved > SWIPE) {
        swiped = true;
        didDX = static_cast<int16_t>(x - cx0), didDY = static_cast<int16_t>(y - cy0);
        if (lastSwipeAt && now - lastSwipeAt < DOUBLE_SWIPE_MS) {  // the second swipe soon after: every cell gone
          std::memset(life.state, 0, sizeof(life.state));
          std::memset(age, 0, sizeof(age));
          exhaling = 0, lastSwipeAt = 0, any = true;
          exhaleLoops(true);
          told(Did::Clear, cx0, cy0);
        } else {
          exhaling = BREATH, lastSwipeAt = now;
          exhaleLoops(false);
          told(Did::Exhale, cx0, cy0);
        }
      }
      if (count >= PALM && !froze && !swiped && moved < SWIPE / 2 && now - gestureAt >= FREEZE_MS)
        froze = true, frozen = !frozen, any = true, told(frozen ? Did::Freeze : Did::Thaw);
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

  // A double tap: a glider, heading away from the field's centre
  void glider(int x, int y, uint8_t colour) {
    const int c = cellAt(x, y);
    if (c < 0) return;
    const int cx = c % COLS, cy = c / COLS;
    const int sx = cx < COLS / 2 ? -1 : 1, sy = cy < ROWS / 2 ? -1 : 1;  // its heading
    // the glider heading down and right: .#. / ..# / ###; mirrored for the other headings
    static constexpr int CELLS_OF[5][2] = {{0, -1}, {1, 0}, {-1, 1}, {0, 1}, {1, 1}};
    const int hole = MOODS[moodIndex].carve ? 3 : 1;  // a maze's spawn blasts a 7 x 7 hole for it
    for (int dy = -hole; dy <= hole; ++dy)
      for (int dx = -hole; dx <= hole; ++dx) life.state[((cy + dy + ROWS) % ROWS) * COLS + (cx + dx + COLS) % COLS] = 0;
    for (auto& d : CELLS_OF) set((cx + sx * d[0] + COLS) % COLS, (cy + sy * d[1] + ROWS) % ROWS, colour);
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

  void set(int x, int y, uint8_t colour, bool young = true) {
    const int i = y * COLS + x;
    if (young || life.state[i] != colourCell(colour)) age[i] = 0;
    life.state[i] = colourCell(colour);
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
  uint32_t lastTapAt = 0;
  int lastTapX = 0, lastTapY = 0;
  bool gesture = false, gestureDone = false, swiped = false, froze = false;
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

private:
  uint32_t activeAt = 0;
  int restLeft = 0;
  void rest(bool touching, uint32_t now, uint32_t dt) {
    if (touching || !activeAt) return wake(now);
    if (!resting && now - activeAt >= REST_MS) resting = true, restLeft = REST_BREATHS * BREATH, frozen = false, exhaling = 0, drumming = false;
    if (!resting || loopLevel <= 0) return;
    loopLevel = std::max(0.0f, loopLevel - static_cast<float>(dt) / LOOP_FADE_MS);
    if (loopLevel <= 0) exhaleLoops(true);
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
