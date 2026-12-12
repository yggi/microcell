#pragma once
#include <Arduino.h>
#include <FastLED.h>
#include <math.h>
#include <microcell/midi.h>
#include <string.h>

#ifndef MATRIX_W
#define MATRIX_W 20 // default geometry; override with -DMATRIX_W / -DMATRIX_H build flags
#endif
#ifndef MATRIX_H
#define MATRIX_H 20
#endif
#ifndef LED_DATA_PIN
#define LED_DATA_PIN 13
#endif
#ifndef MIDI_RX_PIN
#define MIDI_RX_PIN 11
#endif
#ifndef MIDI_TX_PIN
#define MIDI_TX_PIN 12
#endif

// Geometry is a build-time choice (MATRIX_W / MATRIX_H build flags): any WxH matrix down to a
// 1D strip (MATRIX_W=N, MATRIX_H=1). Motion and blob sizes are expressed relative to a
// 20-cell reference axis via SPAN_UNIT, so the look carries across sizes.
static constexpr int MW = MATRIX_W;
static constexpr int MH = MATRIX_H;
static constexpr int NUM_LEDS = MW * MH;
static_assert(MW >= 1 && MH >= 1, "MATRIX_W / MATRIX_H must be >= 1");
static_assert(MW > 1 || MH == 1, "1D strips are MATRIX_W=<leds> MATRIX_H=1 (pitch maps to X)");
static_assert(NUM_LEDS <= 4096, "LED count exceeds the uint16 LUT / RAM budget (~90 B per LED)");

static constexpr bool HAS_X = MW > 1;
static constexpr bool HAS_Y = MH > 1;
static constexpr int MAX_DIM = MW > MH ? MW : MH;
static constexpr float INV_W1 = HAS_X ? 1.0f / (MW - 1) : 0.0f;
static constexpr float INV_H1 = HAS_Y ? 1.0f / (MH - 1) : 0.0f;
static constexpr float SPAN_UNIT = (MAX_DIM > 1 ? (float)(MAX_DIM - 1) : 1.0f) / 19.0f; // 1.0 on a 20-cell axis
static constexpr float BLOB_SCALE = SPAN_UNIT < 0.6f ? 0.6f : (SPAN_UNIT > 3.0f ? 3.0f : SPAN_UNIT);
// Deposit gain keeps brightness/headroom comparable across sizes (fitted on the host harness
// against the 20x20 reference). On a strip every voice lands on one row, hence the low base gain.
// The rest compensates blob coverage: blobs scale with the longest axis (clamped), so on small,
// long or non-square fields they cover relatively more or less of the field than at 20x20.
#ifndef CF_STRIP_GAIN
#define CF_STRIP_GAIN 0.12f
#endif
static const float DEPOSIT_GAIN = HAS_Y
  ? sqrtf(((MW - 1) * (MH - 1) / 361.0f) / (BLOB_SCALE * BLOB_SCALE))
  : CF_STRIP_GAIN * sqrtf(SPAN_UNIT / BLOB_SCALE);
// Laplacian neighbour weights: 4-neighbour on a matrix, 2-neighbour along a strip
static constexpr float LAP_V = HAS_Y ? 0.25f : 0.0f;
static constexpr float LAP_H = HAS_Y ? 0.25f : 0.5f;

static constexpr uint32_t CFG_MAGIC = 0xCF200002u; // Binary-compatible with v2 NVS!

// ===========================================================================
// 1. FAST LUTS & COLOR HELPERS
// ===========================================================================
static constexpr int SIN_LUT_SIZE = 1024;
static constexpr int SIN_LUT_MASK = SIN_LUT_SIZE - 1;
static constexpr float SIN_LUT_SCALE = SIN_LUT_SIZE / 6.283185307f;

struct Color3f { float r, g, b; };

static inline float clampf(float v, float lo, float hi) {
  return v < lo ? lo : (v > hi ? hi : v);
}

static inline float fastSharp(float v, float sharp01) {
  if (v <= 0.0f) return 0.0f;
  float v2 = v * v;
  float v4 = v2 * v2;
  if (sharp01 <= 0.5f) {
    float t = sharp01 * 2.0f;
    return v * (1.0f - t) + v2 * t;
  } else {
    float t = (sharp01 - 0.5f) * 2.0f;
    return v2 * (1.0f - t) + v4 * t;
  }
}

static inline Color3f hslToRgb01(float h, float s, float l) {
  h = fmodf(h, 360.0f);
  if (h < 0.0f) h += 360.0f;
  float c = (1.0f - fabsf(2.0f * l - 1.0f)) * s;
  float x = c * (1.0f - fabsf(fmodf(h / 60.0f, 2.0f) - 1.0f));
  float m = l - c * 0.5f;
  float r = 0, g = 0, b = 0;
  if      (h < 60.0f)  { r = c; g = x; b = 0; }
  else if (h < 120.0f) { r = x; g = c; b = 0; }
  else if (h < 180.0f) { r = 0; g = c; b = x; }
  else if (h < 240.0f) { r = 0; g = x; b = c; }
  else if (h < 300.0f) { r = x; g = 0; b = c; }
  else                 { r = c; g = 0; b = x; }
  return { r + m, g + m, b + m };
}

// ===========================================================================
// 2. GENERALIZED CONTINUOUS MORPH SPACE
// ===========================================================================
struct ParamSpec {
  const char* key;
  float minVal;
  float maxVal;
  float defVal;
};

template <int N_PARAMS, int N_ATTRACTORS>
struct MorphSpace {
  struct Attractor {
    const char* name;
    float x, y;
    float p[N_PARAMS];
  };

  const ParamSpec* specs = nullptr;
  const Attractor* attractors = nullptr;

  float mx = 0.5f, my = 0.5f;
  float tmx = 0.5f, tmy = 0.5f;
  float p[N_PARAMS];
  float tp[N_PARAMS];
  bool orbit = false;
  float orbitPhase = 0.0f;
  float orbitSpeed = 0.25f;

  void init(const ParamSpec* sp, const Attractor* att, float oSpeed) {
    specs = sp; attractors = att; orbitSpeed = oSpeed;
    for (int i = 0; i < N_PARAMS; i++) p[i] = tp[i] = specs[i].defVal;
  }

  void evaluateAt(float x, float y, float* outP) const {
    x = clampf(x, 0.0f, 1.0f);
    y = clampf(y, 0.0f, 1.0f);
    float w[N_ATTRACTORS];
    float totalW = 0.0f;
    for (int j = 0; j < N_ATTRACTORS; j++) {
      float dx = x - attractors[j].x;
      float dy = y - attractors[j].y;
      float d2 = dx * dx + dy * dy + 0.014f;
      w[j] = 1.0f / (d2 * d2);
      totalW += w[j];
    }
    float invW = 1.0f / totalW;
    for (int i = 0; i < N_PARAMS; i++) {
      float acc = 0.0f;
      for (int j = 0; j < N_ATTRACTORS; j++) acc += attractors[j].p[i] * (w[j] * invW);
      outP[i] = acc;
    }
  }

  void setMorphXY(float x, float y) {
    tmx = clampf(x, 0.0f, 1.0f);
    tmy = clampf(y, 0.0f, 1.0f);
    evaluateAt(tmx, tmy, tp);
  }

  void glideToAttractor(int idx) {
    if (idx < 0 || idx >= N_ATTRACTORS) return;
    orbit = false;
    tmx = attractors[idx].x; tmy = attractors[idx].y;
    for (int i = 0; i < N_PARAMS; i++) tp[i] = attractors[idx].p[i];
  }

  void glideTo(float x, float y, const float* vals, bool snap = false) {
    tmx = clampf(x, 0.0f, 1.0f); tmy = clampf(y, 0.0f, 1.0f);
    if (snap) { mx = tmx; my = tmy; }
    for (int i = 0; i < N_PARAMS; i++) {
      tp[i] = vals[i];
      if (snap) p[i] = vals[i];
    }
  }

  void setParam(int idx, float v, bool immediate = true) {
    if (idx < 0 || idx >= N_PARAMS) return;
    v = clampf(v, specs[idx].minVal, specs[idx].maxVal);
    tp[idx] = v;
    if (immediate) p[idx] = v;
  }

  void setParamNorm(int idx, float norm01) {
    if (idx < 0 || idx >= N_PARAMS) return;
    tp[idx] = specs[idx].minVal + clampf(norm01, 0.0f, 1.0f) * (specs[idx].maxVal - specs[idx].minVal);
  }

  void stepGlide(float dt) {
    if (orbit) {
      orbitPhase += dt * orbitSpeed;
      setMorphXY(0.5f + sinf(orbitPhase) * 0.37f, 0.5f + cosf(orbitPhase * 0.71f) * 0.37f);
    }
    float alpha = clampf(dt * 8.5f, 0.0f, 1.0f);
    mx += (tmx - mx) * alpha;
    my += (tmy - my) * alpha;
    for (int i = 0; i < N_PARAMS; i++) {
      float diff = tp[i] - p[i];
      p[i] = (fabsf(diff) > 0.0005f) ? (p[i] + diff * alpha) : tp[i];
    }
  }
};

// ===========================================================================
// 3. PARAMETER INDICES & ATTRACTOR TABLES (FG: 21 params, BG: 14 params)
// ===========================================================================
enum FgIdx {
  FG_WAVE_EXTENT = 0, FG_HARM_AMOUNT, FG_HARM_RATIO, FG_HARMONIC_GLOW, FG_EMIT_Y, FG_SUSTAIN_DRIVE,
  FG_FUSE_DELAY, FG_BURST_SPARKS, FG_XY_JITTER, FG_GRAVITY,
  FG_FLOW_X, FG_FLOW_Y, FG_RADIAL_FLOW, FG_SWIRL, FG_TRIGGER_ORIGIN,
  FG_RIPPLE, FG_DIFFUSION, FG_TURBULENCE, FG_DECAY, FG_HEAT_SHIFT, FG_SYMMETRY,
  FG_PARAM_COUNT
};

static const ParamSpec FG_SPECS[FG_PARAM_COUNT] = {
  {"waveExtent",    0.0f,  1.0f,  0.0f},
  {"harmAmount",    0.0f,  1.0f,  0.0f},
  {"harmRatio",     0.5f,  3.0f,  1.5f},
  {"harmonicGlow",  0.0f,  1.0f,  0.0f},
  {"emitY",         0.0f,  1.0f,  0.5f},
  {"sustainDrive",  0.0f,  1.0f,  0.5f},
  {"fuseDelay",     0.0f,  1.2f,  0.0f},
  {"burstSparks",   0.0f,  1.0f,  0.0f},
  {"xyJitter",      0.0f,  1.0f,  0.0f},
  {"gravity",      -0.6f,  1.0f,  0.0f},
  {"flowX",        -1.0f,  1.0f,  0.0f},
  {"flowY",        -1.0f,  1.0f,  0.0f},
  {"radialFlow",   -1.0f,  1.0f,  0.0f},
  {"swirl",        -1.0f,  1.0f,  0.0f},
  {"triggerOrigin", 0.0f,  1.0f,  0.0f},
  {"ripple",        0.0f,  1.0f,  0.0f},
  {"diffusion",     0.0f,  1.0f,  0.1f},
  {"turbulence",    0.0f,  1.0f,  0.0f},
  {"decay",         0.55f, 0.985f,0.88f},
  {"heatShift",     0.0f,  1.0f,  0.18f},
  {"symmetry",      0.0f,  1.0f,  0.0f}
};

using FgSpace = MorphSpace<FG_PARAM_COUNT, 8>;

static const FgSpace::Attractor FG_ATTRACTORS[8] = {
  {"Oscilloscope",  0.14f,0.14f, {1.00f,0.00f,1.50f,0.00f,0.50f,1.00f,0.00f,0.00f,0.00f,0.00f,0.00f, 0.00f,0.00f,0.00f,0.00f,0.04f,0.10f,0.00f,0.800f,0.22f,0.00f}},
  {"Spectrogram",   0.50f,0.12f, {0.00f,0.00f,1.50f,0.00f,0.04f,1.00f,0.00f,0.00f,0.00f,0.00f,0.00f, 0.68f,0.00f,0.00f,0.00f,0.00f,0.04f,0.00f,0.945f,0.05f,0.00f}},
  {"Waterfall Lin", 0.86f,0.14f, {0.00f,0.00f,1.50f,0.35f,0.95f,0.85f,0.00f,0.00f,0.00f,0.00f,0.00f,-0.80f,0.00f,0.00f,0.00f,0.00f,0.12f,0.14f,0.940f,0.14f,0.00f}},
  {"Harmonograph",  0.15f,0.50f, {0.00f,0.92f,1.50f,0.00f,0.50f,0.95f,0.00f,0.00f,0.00f,0.00f,0.00f, 0.00f,0.00f,0.00f,0.00f,0.00f,0.06f,0.00f,0.940f,0.24f,0.00f}},
  {"Circular Halo", 0.85f,0.50f, {0.00f,0.00f,1.50f,0.00f,0.50f,0.75f,0.00f,0.00f,0.00f,0.00f,0.00f, 0.00f,0.80f,0.35f,0.88f,0.00f,0.10f,0.00f,0.930f,0.22f,0.00f}},
  {"Raindrops",     0.14f,0.86f, {0.00f,0.00f,1.50f,0.00f,0.50f,0.00f,0.00f,0.00f,0.84f,0.00f,0.00f, 0.00f,0.00f,0.00f,0.00f,0.92f,0.04f,0.00f,0.855f,0.12f,0.00f}},
  {"Fireworks",     0.50f,0.88f, {0.00f,0.00f,1.50f,0.00f,0.08f,0.00f,0.46f,0.90f,0.76f,0.42f,0.00f, 0.00f,0.28f,0.00f,1.00f,0.00f,0.14f,0.00f,0.905f,0.45f,0.00f}},
  {"Flames",        0.86f,0.86f, {0.06f,0.00f,1.50f,0.48f,0.03f,0.96f,0.00f,0.00f,0.06f,0.00f,0.00f, 0.86f,0.00f,0.00f,0.00f,0.00f,0.36f,0.82f,0.870f,0.68f,0.00f}}
};

enum BgIdx {
  BG_LEVEL = 0, BG_SHARP, BG_GEO_AXIS, BG_RING_WAVE, BG_HAT_SHIMMER, BG_DRIFT,
  BG_DECAY, BG_COLOR_HARM, BG_SAT, BG_FG_MASK,
  BG_GAMMA_PUMP, BG_HUE_KICK, BG_SHOCK_PUSH, BG_SIDECHAIN,
  BG_PARAM_COUNT
};

static const ParamSpec BG_SPECS[BG_PARAM_COUNT] = {
  {"bgLevel",      0.0f,  1.0f,  0.68f},
  {"spatialSharp", 0.0f,  1.0f,  0.25f},
  {"geoAxis",      0.0f,  1.0f,  0.25f},
  {"ringWave",     0.0f,  1.0f,  0.35f},
  {"hatShimmer",   0.0f,  1.0f,  0.55f},
  {"bgDrift",     -1.0f,  1.0f,  0.20f},
  {"bgDecay",      0.55f, 0.97f, 0.86f},
  {"colorHarm",    0.0f,  1.0f,  0.45f},
  {"bgSat",        0.0f,  1.0f,  0.65f},
  {"fgMasking",    0.0f,  1.0f,  0.58f},
  {"fgGammaPump", -0.6f,  0.8f,  0.35f},
  {"fgHueKick",   -1.0f,  1.0f,  0.00f},
  {"fgShockPush",  0.0f,  1.0f,  0.45f},
  {"fgSidechain", -0.5f,  0.5f,  0.16f}
};

using BgSpace = MorphSpace<BG_PARAM_COUNT, 8>;

static const BgSpace::Attractor BG_ATTRACTORS[8] = {
  {"Velvet Breath", 0.14f,0.14f, {0.58f,0.06f,0.10f,0.10f,0.22f,0.25f,0.94f,0.08f,0.55f,0.65f,-0.18f,0.00f,0.12f, 0.14f}},
  {"Horizon Bars",  0.86f,0.14f, {0.66f,0.72f,0.94f,0.12f,0.36f,0.38f,0.91f,0.48f,0.62f,0.72f, 0.16f,0.06f,0.18f, 0.10f}},
  {"Liquid Pulse",  0.14f,0.86f, {0.76f,0.20f,0.12f,0.68f,0.64f,0.15f,0.78f,0.52f,0.76f,0.50f, 0.42f,0.18f,0.78f, 0.28f}},
  {"Strobe Matrix", 0.86f,0.86f, {0.84f,0.96f,0.82f,0.65f,0.92f,0.65f,0.65f,0.95f,0.70f,0.35f, 0.68f,0.45f,0.62f,-0.24f}},
  {"Aurora Drift",  0.50f,0.12f, {0.64f,0.18f,0.68f,0.05f,0.28f,0.58f,0.95f,0.34f,0.68f,0.70f,-0.10f,0.05f,0.10f, 0.12f}},
  {"Heartbeat",     0.14f,0.50f, {0.70f,0.15f,0.04f,0.30f,0.25f,0.10f,0.85f,0.85f,0.72f,0.55f, 0.28f,0.00f,0.52f, 0.24f}},
  {"Shockwave",     0.86f,0.50f, {0.78f,0.86f,0.10f,0.98f,0.55f,0.22f,0.82f,0.55f,0.74f,0.60f, 0.45f,0.15f,0.85f, 0.18f}},
  {"Prism Scatter", 0.50f,0.88f, {0.74f,0.76f,0.48f,0.42f,0.96f,0.50f,0.72f,0.62f,0.82f,0.45f, 0.52f,0.65f,0.48f,-0.12f}}
};

// ===========================================================================
// 4. MULTICHANNEL MUSICAL FEATURE TRACKER (16 MIDI Channels)
// ===========================================================================
enum ChannelRole : uint8_t {
  ROLE_IDLE = 0, ROLE_DRUMS, ROLE_PAD, ROLE_BASS, ROLE_ARP, ROLE_STAB, ROLE_LEAD, ROLE_CHORD
};

static inline const char* roleName(ChannelRole r) {
  switch (r) {
    case ROLE_DRUMS: return "Drums";
    case ROLE_PAD:   return "Pad";
    case ROLE_BASS:  return "Bass";
    case ROLE_ARP:   return "Arp";
    case ROLE_STAB:  return "Stab";
    case ROLE_LEAD:  return "Lead";
    case ROLE_CHORD: return "Chord";
    default:         return "Idle";
  }
}

struct ChannelState {
  float energy = 0.0f;
  float noteRate = 0.0f;
  float avgGate = 0.28f;
  float avgPoly = 1.0f;
  float avgPitch = 60.0f;
  float avgVel = 0.75f;
  float chordSync = 0.0f;
  float pitchMin = 48.0f;
  float pitchMax = 72.0f;
  float lastNoteOnT = -10.0f;
  uint8_t heldCount = 0;

  float x = 0.5f, y = 0.5f;
  float tx = 0.5f, ty = 0.5f;
  float orbitPhase = 0.0f;
  float orbitSpeed = 0.18f;
  float laneYOffset = 0.0f;
  ChannelRole role = ROLE_IDLE;
  bool isDrums = false;
  float p[FG_PARAM_COUNT];
};

// ===========================================================================
// 5. CONFIGURATION, SNAPSHOTS, VOICES & ENTITIES
// ===========================================================================
struct MatrixConfig {
  uint32_t magic = CFG_MAGIC;
  bool serpentine = true;
  uint8_t origin = 0;
  bool verticalAxis = false;
  uint8_t colorOrder = 0;
  uint8_t brightness = 160;
  float baseGamma = 1.5f;
  uint8_t baseOctave = 4;
  uint8_t keyLow = 36;
  uint8_t keyHigh = 96;
  uint8_t percSource = 0;
  uint8_t beatPattern = 0;
  uint8_t bpm = 118;
  uint8_t ledPin = LED_DATA_PIN;
  uint8_t midiRxPin = MIDI_RX_PIN;
  uint8_t midiTxPin = MIDI_TX_PIN;
};

struct DualSnapshot {
  float fgX, fgY, fgP[FG_PARAM_COUNT];
  float bgX, bgY, bgP[BG_PARAM_COUNT];
};

struct CcMapping {
  bool isBg;
  int8_t paramIdx;
  uint8_t cc;
};

struct Voice {
  bool active = false;
  bool held = false;
  bool sustained = false;
  uint8_t note = 60;
  uint8_t channel = 0;
  float vel = 1.0f;
  Color3f rgb = {1, 0, 0};
  float baseX = 10.0f;
  float randX = 0.5f, randY = 0.5f;
  float phaseX = 0.0f, phaseY = 0.0f;
  float bornAt = 0.0f;
};

enum EntityKind : uint8_t { ENT_NONE = 0, ENT_ROCKET, ENT_SPARK, ENT_HARM };

struct Entity {
  EntityKind kind = ENT_NONE;
  float x = 0, y = 0, vx = 0, vy = 0;
  Color3f rgb = {1, 1, 1};
  float age = 0, maxAge = 0.5f;
  uint8_t note = 60;
  uint8_t channel = 0;
  float vel = 1.0f;
  float ampX = 4, ampY = 4, wx = 5, wy = 7.5f, phaseX = 0, phaseY = 0;
};

struct BgRing {
  bool active = false;
  float r = 0, speed = 1.5f, amp = 1.0f, hue = 0.0f;
  bool isSnare = false;
};

// ===========================================================================
// 6. MAIN MULTICHANNEL DUAL-SPACE ENGINE (any WxH, down to a 1D strip)
// ===========================================================================
class ChromaFieldEngine {
public:
  FgSpace fg;
  BgSpace bg;
  MatrixConfig cfg;
  ChannelState ch[16];
  DualSnapshot scenes[6];
  int activeScene = 0;
  CcMapping ccMaps[8] = {
    {false, -1, 1}, {false, -2, 74}, {true, -1, 71}, {true, -2, 72},
    {true, BG_LEVEL, 73}, {true, BG_GAMMA_PUMP, 75}, {true, BG_SHOCK_PUSH, 76}, {false, FG_HARMONIC_GLOW, 77}
  };
  int learningCcSlot = -1;

  bool autoMode = true;
  bool demoArpOn = false;
  bool percBeatOn = false;
  bool testPatternOn = false;
  // Legacy: Program Change 0-5 on any content channel recalls a snapshot (midi.pc_any_channel).
  bool pcAnyChannel = true;

  float kickEnv = 0, snareEnv = 0, hatEnv = 0;
  float effGamma = 1.5f, hueShiftRad = 0.0f;
  uint32_t midiRxCount = 0;

  uint8_t previewRgb[NUM_LEDS * 3];

  void init() {
    for (int i = 0; i < SIN_LUT_SIZE; i++) {
      _sinLut[i] = sinf((float)i * (6.283185307f / SIN_LUT_SIZE));
    }
    fg.init(FG_SPECS, FG_ATTRACTORS, 0.26f);
    bg.init(BG_SPECS, BG_ATTRACTORS, 0.22f);

    for (int c = 0; c < 16; c++) {
      ch[c].isDrums = (c == 9);
      ch[c].orbitPhase = (float)c * 1.13f;
      ch[c].orbitSpeed = 0.14f + (c % 5) * 0.035f;
      const auto& att = FG_ATTRACTORS[c % 8];
      ch[c].x = ch[c].tx = att.x;
      ch[c].y = ch[c].ty = att.y;
      fg.evaluateAt(ch[c].x, ch[c].y, ch[c].p);
    }

    // nx/ny: edge-normalised [-1,1] per axis (linear BG geometry). On a strip the "bars" run
    // along the strip, so ny mirrors nx. Radial distance is aspect-correct (circles stay round
    // on non-square matrices; 1.0 = half the longest axis).
    float halfMax = HAS_X || HAS_Y ? (MAX_DIM - 1) * 0.5f : 1.0f;
    for (int y = 0; y < MH; y++) {
      for (int x = 0; x < MW; x++) {
        int idx = y * MW + x;
        float nx = HAS_X ? (float)x * INV_W1 * 2.0f - 1.0f : 0.0f;
        float ny = HAS_Y ? (float)y * INV_H1 * 2.0f - 1.0f : nx;
        float rx = ((float)x - (MW - 1) * 0.5f) / halfMax;
        float ry = ((float)y - (MH - 1) * 0.5f) / halfMax;
        _nxLut[idx] = nx;
        _nyLut[idx] = ny;
        _radDistLut[idx] = sqrtf(rx * rx + ry * ry);
      }
    }

    initDefaultScenes();
    recallScene(0, true);
    rebuildXyLut();
    ensureGammaLut(cfg.baseGamma);
    clearField();
    startRainbow(BOOT_RAINBOW_SEC);
  }

  // Full-field rainbow sweep (boot self-test: every LED cycles through every hue), then a
  // crossfade into the live engine output.
  static constexpr float BOOT_RAINBOW_SEC = 3.2f;
  static constexpr uint8_t RAINBOW_LEVEL = 80; // ~30% drive: enough to check every LED, gentle on the supply while Wi-Fi joins
  void startRainbow(float sec) { _rainbowLeft = _rainbowTotal = sec; }
  bool rainbowActive() const { return _rainbowLeft > 0.0f; }

  void initDefaultScenes() {
    float s0fg[FG_PARAM_COUNT] = {
      0.0f, 0.64f, 1.5f, 0.30f, 0.08f, 0.04f, 0.44f, 0.78f, 0.72f, 0.20f,
      0.0f, 0.0f, 0.65f, 0.20f, 1.0f, 0.76f, 0.08f, 0.06f, 0.895f, 0.32f, 0.0f
    };
    setSceneData(0, 0.42f, 0.74f, s0fg, BG_ATTRACTORS[0].x, BG_ATTRACTORS[0].y, BG_ATTRACTORS[0].p);

    float s1fg[FG_PARAM_COUNT] = {
      0.06f, 0.04f, 2.0f, 0.95f, 0.03f, 1.0f, 0.0f, 0.0f, 0.04f, 0.0f,
      0.0f, 0.86f, 0.0f, 0.0f, 0.0f, 0.0f, 0.36f, 0.82f, 0.880f, 0.68f, 0.0f
    };
    float s1bg[BG_PARAM_COUNT];
    memcpy(s1bg, BG_ATTRACTORS[1].p, sizeof(s1bg));
    s1bg[BG_SHOCK_PUSH] = 0.55f; s1bg[BG_GAMMA_PUMP] = 0.32f;
    setSceneData(1, 0.84f, 0.84f, s1fg, 0.86f, 0.24f, s1bg);

    float s2fg[FG_PARAM_COUNT] = {
      0.20f, 0.80f, 1.33f, 0.55f, 0.50f, 0.92f, 0.0f, 0.22f, 0.12f, 0.0f,
      0.0f, 0.0f, 0.68f, 0.76f, 0.15f, 0.28f, 0.12f, 0.16f, 0.935f, 0.28f, 0.75f
    };
    setSceneData(2, 0.56f, 0.46f, s2fg, BG_ATTRACTORS[3].x, BG_ATTRACTORS[3].y, BG_ATTRACTORS[3].p);

    setSceneData(3, FG_ATTRACTORS[0].x, FG_ATTRACTORS[0].y, FG_ATTRACTORS[0].p,
                    BG_ATTRACTORS[2].x, BG_ATTRACTORS[2].y, BG_ATTRACTORS[2].p);
    setSceneData(4, FG_ATTRACTORS[3].x, FG_ATTRACTORS[3].y, FG_ATTRACTORS[3].p,
                    BG_ATTRACTORS[4].x, BG_ATTRACTORS[4].y, BG_ATTRACTORS[4].p);
    setSceneData(5, FG_ATTRACTORS[5].x, FG_ATTRACTORS[5].y, FG_ATTRACTORS[5].p,
                    BG_ATTRACTORS[6].x, BG_ATTRACTORS[6].y, BG_ATTRACTORS[6].p);
  }

  void setSceneData(int idx, float fx, float fy, const float* fp, float bx, float by, const float* bp) {
    scenes[idx].fgX = fx; scenes[idx].fgY = fy; memcpy(scenes[idx].fgP, fp, sizeof(scenes[idx].fgP));
    scenes[idx].bgX = bx; scenes[idx].bgY = by; memcpy(scenes[idx].bgP, bp, sizeof(scenes[idx].bgP));
  }

  void recallScene(int idx, bool snap = false) {
    if (idx < 0 || idx >= 6) return;
    fg.orbit = false; bg.orbit = false;
    fg.glideTo(scenes[idx].fgX, scenes[idx].fgY, scenes[idx].fgP, snap);
    bg.glideTo(scenes[idx].bgX, scenes[idx].bgY, scenes[idx].bgP, snap);
    activeScene = idx;
  }

  void saveScene(int idx) {
    if (idx < 0 || idx >= 6) return;
    setSceneData(idx, fg.tmx, fg.tmy, fg.tp, bg.tmx, bg.tmy, bg.tp);
    activeScene = idx;
  }

  void rebuildXyLut() {
    for (int y = 0; y < MH; y++) {
      for (int x = 0; x < MW; x++) {
        int mx = (cfg.origin == 2 || cfg.origin == 3) ? (MW - 1 - x) : x;
        int my = (cfg.origin == 1 || cfg.origin == 3) ? (MH - 1 - y) : y;
        int ledIdx;
        if (!cfg.verticalAxis) {
          int rx = (cfg.serpentine && (my & 1)) ? (MW - 1 - mx) : mx;
          ledIdx = my * MW + rx;
        } else {
          int cy = (cfg.serpentine && (mx & 1)) ? (MH - 1 - my) : my;
          ledIdx = mx * MH + cy;
        }
        if (ledIdx < 0) ledIdx = 0;
        if (ledIdx >= NUM_LEDS) ledIdx = NUM_LEDS - 1;
        _xyToLed[y * MW + x] = (uint16_t)ledIdx;
      }
    }
  }

  void clearField() {
    memset(_fR, 0, sizeof(_fR)); memset(_fG, 0, sizeof(_fG)); memset(_fB, 0, sizeof(_fB));
    memset(_wH, 0, sizeof(_wH)); memset(_wV, 0, sizeof(_wV));
    memset(_wR, 0, sizeof(_wR)); memset(_wG, 0, sizeof(_wG)); memset(_wB, 0, sizeof(_wB));
    kickEnv = snareEnv = hatEnv = _shockImpulse = 0.0f;
    for (int i = 0; i < MAX_RINGS; i++) _rings[i].active = false;
    for (int i = 0; i < MAX_ENTITIES; i++) _ents[i].kind = ENT_NONE;
  }

  Color3f noteToChromaticRgb(uint8_t note) const {
    int semi = note % 12;
    int oct = (int)(note / 12) - 1;
    float hue = semi * 30.0f;
    float l = clampf(0.50f + (oct - (int)cfg.baseOctave) * 0.115f, 0.11f, 0.91f);
    return hslToRgb01(hue, 1.0f, l);
  }

  float noteToChannelX(uint8_t note, uint8_t chIdx) const {
    if (autoMode && chIdx < 16) {
      const ChannelState& cs = ch[chIdx];
      float lo = cs.pitchMin;
      float hi = cs.pitchMax;
      if (hi - lo < 12.0f) {
        float mid = (lo + hi) * 0.5f;
        lo = mid - 6.0f;
        hi = mid + 6.0f;
      }
      float norm = clampf(((float)note - lo) / (hi - lo), 0.05f, 0.95f);
      return norm * (MW - 1);
    }
    int span = (int)cfg.keyHigh - (int)cfg.keyLow;
    if (span < 12) span = 12;
    float norm = clampf(((float)note - cfg.keyLow) / (float)span, 0.03f, 0.97f);
    return norm * (MW - 1);
  }

  float computePercHue(uint8_t kind) const {
    float chH = bg.p[BG_COLOR_HARM];
    if (chH <= 0.5f) {
      float shift = (chH * 2.0f) * 180.0f;
      float off = (kind == 1) ? 35.0f : ((kind == 2) ? 60.0f : 0.0f);
      return fmodf(_rootHue + shift + off, 360.0f);
    } else {
      float t = (chH - 0.5f) * 2.0f;
      float comp = fmodf(_rootHue + 180.0f, 360.0f);
      float target = (kind == 0) ? 16.0f : ((kind == 1) ? 205.0f : 195.0f);
      float diff = fmodf(target - comp + 540.0f, 360.0f) - 180.0f;
      float res = fmodf(comp + diff * t + 360.0f, 360.0f);
      return res < 0 ? res + 360.0f : res;
    }
  }

  void triggerPercussion(uint8_t kind, float velNorm = 0.92f) {
    if (cfg.percSource == 3) return;
    float v = 0.35f + 0.65f * velNorm;
    if (kind == 0) {
      kickEnv = fminf(1.45f, kickEnv + v * 1.12f);
      _shockImpulse = fminf(1.5f, _shockImpulse + v * bg.p[BG_SHOCK_PUSH]);
      if (bg.p[BG_RING_WAVE] > 0.05f) spawnRing(0.05f, 1.55f + bg.p[BG_SHARP] * 0.9f, v * 1.1f, computePercHue(0), false);
    } else if (kind == 1) {
      snareEnv = fminf(1.45f, snareEnv + v * 1.05f);
      if (bg.p[BG_RING_WAVE] > 0.12f) spawnRing(0.12f, 2.25f + bg.p[BG_SHARP] * 1.0f, v * 0.9f, computePercHue(1), true);
    } else {
      hatEnv = fminf(1.35f, hatEnv + v * 1.05f);
      _hatSeed = _hatSeed * 1664525u + 1013904223u;
    }
  }

  void handleMidi(const mc::MidiMsg& msg) {
    if (msg.isRealtime()) return;
    handleMidi(msg.type(), msg.channel(), msg.data1, msg.data2);
  }

  void handleMidi(uint8_t status, uint8_t channel, uint8_t d1, uint8_t d2) {
    midiRxCount++;
    if (channel < 1) channel = 1;
    if (channel > 16) channel = 16;

    if (status == 0x90 && d2 > 0) {
      noteOn(d1, d2, channel);
    } else if (status == 0x80 || (status == 0x90 && d2 == 0)) {
      noteOff(d1, channel);
    } else if (status == 0xB0) {
      if (d1 == 64) { setSustain(d2 >= 64); return; }
      if (learningCcSlot >= 0 && learningCcSlot < 8) {
        ccMaps[learningCcSlot].cc = d1;
        learningCcSlot = -1;
        return;
      }
      float norm = (float)d2 / 127.0f;
      for (int i = 0; i < 8; i++) {
        if (ccMaps[i].cc != d1) continue;
        if (!ccMaps[i].isBg) {
          if (ccMaps[i].paramIdx == -1) { autoMode = false; fg.setMorphXY(norm, fg.tmy); }
          else if (ccMaps[i].paramIdx == -2) { autoMode = false; fg.setMorphXY(fg.tmx, norm); }
          else fg.setParamNorm(ccMaps[i].paramIdx, norm);
        } else {
          if (ccMaps[i].paramIdx == -1) bg.setMorphXY(norm, bg.tmy);
          else if (ccMaps[i].paramIdx == -2) bg.setMorphXY(bg.tmx, norm);
          else bg.setParamNorm(ccMaps[i].paramIdx, norm);
        }
      }
    } else if (status == 0xC0) {
      if (pcAnyChannel && d1 < 6) { autoMode = false; recallScene(d1, false); }
    } else if (status == 0xD0) {
      _aftertouch = (float)d1 / 127.0f;
    } else if (status == 0xE0) {
      int val14 = (((int)d2 << 7) | (int)d1) - 8192;
      _pitchBend = (float)val14 / 8192.0f;
    }
  }

  void classifyChannel(uint8_t c) {
    ChannelState& cs = ch[c];
    if (cs.isDrums) { cs.role = ROLE_DRUMS; return; }
    if (cs.energy < 0.04f && cs.heldCount == 0) { cs.role = ROLE_IDLE; return; }

    float wPad   = clampf((cs.avgGate - 0.35f) * 1.4f, 0.0f, 1.0f) * (0.45f + 0.55f * clampf((cs.avgPoly - 1.0f) * 0.6f, 0.0f, 1.0f));
    float wBass  = clampf((53.0f - cs.avgPitch) / 16.0f, 0.0f, 1.0f) * clampf(1.5f - cs.avgPoly * 0.4f, 0.2f, 1.0f);
    float wArp   = clampf((0.36f - cs.avgGate) * 3.0f, 0.0f, 1.0f) * (1.0f - cs.chordSync * 0.65f) * clampf(cs.noteRate * 0.35f, 0.25f, 1.0f);
    float wStab  = clampf((0.42f - cs.avgGate) * 2.5f, 0.0f, 1.0f) * (0.35f + 0.65f * cs.chordSync) * clampf((cs.avgVel - 0.45f) * 1.8f, 0.15f, 1.0f);
    float wLead  = clampf(1.35f - cs.avgPoly * 0.4f, 0.0f, 1.0f) * clampf((cs.avgPitch - 50.0f) / 22.0f, 0.0f, 1.0f) * clampf(cs.avgGate * 1.4f, 0.15f, 0.9f);
    float wChord = clampf((cs.avgPoly - 1.6f) * 0.55f, 0.0f, 1.0f) * clampf((cs.avgPitch - 54.0f) / 18.0f, 0.0f, 1.0f) * (1.0f - wPad * 0.4f);

    float sum = wPad + wBass + wArp + wStab + wLead + wChord + 0.05f;
    float bx = (wPad * 0.86f + wBass * 0.14f + wArp * 0.16f + wStab * 0.54f + wLead * 0.18f + wChord * 0.84f + 0.05f * 0.50f) / sum;
    float by = (wPad * 0.86f + wBass * 0.18f + wArp * 0.84f + wStab * 0.86f + wLead * 0.48f + wChord * 0.32f + 0.05f * 0.50f) / sum;

    float orbR = 0.075f;
    cs.tx = clampf(bx + fastSin(cs.orbitPhase) * orbR, 0.04f, 0.96f);
    cs.ty = clampf(by + fastCos(cs.orbitPhase * 0.77f) * orbR, 0.04f, 0.96f);

    if (wBass >= wPad && wBass >= wArp && wBass >= wStab && wBass >= wLead && wBass >= wChord) {
      cs.role = ROLE_BASS;  cs.laneYOffset = -0.18f;
    } else if (wPad >= wArp && wPad >= wStab && wPad >= wLead && wPad >= wChord) {
      cs.role = ROLE_PAD;   cs.laneYOffset = -0.06f;
    } else if (wArp >= wStab && wArp >= wLead && wArp >= wChord) {
      cs.role = ROLE_ARP;   cs.laneYOffset = +0.16f;
    } else if (wStab >= wLead && wStab >= wChord) {
      cs.role = ROLE_STAB;  cs.laneYOffset = +0.08f;
    } else if (wChord >= wLead) {
      cs.role = ROLE_CHORD; cs.laneYOffset = +0.05f;
    } else {
      cs.role = ROLE_LEAD;  cs.laneYOffset = +0.12f;
    }
  }

  void noteOn(uint8_t note, uint8_t vel, uint8_t channel = 1) {
    uint8_t chIdx = (channel >= 1 && channel <= 16) ? (channel - 1) : 0;
    float vNorm = fmaxf(0.1f, (float)vel / 127.0f);
    ChannelState& cs = ch[chIdx];

    if (cfg.percSource != 3) {
      if (cs.isDrums || channel == 10) {
        cs.energy = fminf(1.0f, cs.energy + 0.55f);
        cs.role = ROLE_DRUMS;
        if (note == 35 || note == 36) triggerPercussion(0, vNorm);
        else if (note >= 37 && note <= 40) triggerPercussion(1, vNorm);
        else triggerPercussion(2, vNorm);
        return;
      }
      if (cfg.percSource == 0 && note < 48) triggerPercussion(0, vNorm * 0.65f);
      else if (cfg.percSource == 2) triggerPercussion(1, vNorm * 0.45f);
    }

    float dtSinceLast = _simTime - cs.lastNoteOnT;
    cs.lastNoteOnT = _simTime;
    bool isChordHit = (dtSinceLast >= 0.0f && dtSinceLast < 0.045f);
    cs.chordSync = cs.chordSync * 0.80f + (isChordHit ? 1.0f : 0.0f) * 0.20f;
    if (dtSinceLast > 0.03f && dtSinceLast < 3.0f) {
      float instRate = clampf(1.0f / dtSinceLast, 0.2f, 12.0f);
      cs.noteRate = cs.noteRate * 0.78f + instRate * 0.22f;
    }
    bool freshChannel = (cs.energy < 0.08f);
    cs.energy = fminf(1.0f, cs.energy + 0.48f);
    cs.avgVel = cs.avgVel * 0.80f + vNorm * 0.20f;
    cs.avgPitch = freshChannel ? (float)note : (cs.avgPitch * 0.78f + (float)note * 0.22f);

    if (freshChannel) {
      cs.pitchMin = (float)note - 6.0f;
      cs.pitchMax = (float)note + 6.0f;
    } else {
      if ((float)note < cs.pitchMin) cs.pitchMin = (float)note;
      if ((float)note > cs.pitchMax) cs.pitchMax = (float)note;
    }

    _targetRootHue = (float)(note % 12) * 30.0f;
    Color3f rgb = noteToChromaticRgb(note);
    float baseX = noteToChannelX(note, chIdx);
    float rX = 0.08f + rand01() * 0.84f;
    float rY = 0.12f + rand01() * 0.76f;

    int slot = findVoice(note, chIdx);
    if (slot < 0) slot = allocVoiceSlot();
    Voice& v = _voices[slot];
    bool wasActive = v.active;
    v.active = true; v.held = true; v.sustained = false;
    v.note = note; v.channel = chIdx; v.vel = vNorm; v.rgb = rgb;
    v.baseX = baseX; v.randX = rX; v.randY = rY;
    v.phaseX = rand01() * 6.283185f;
    v.phaseY = rand01() * 6.283185f;
    v.bornAt = _simTime;

    if (!wasActive) cs.heldCount++;
    cs.avgPoly = cs.avgPoly * 0.76f + (float)cs.heldCount * 0.24f;

    classifyChannel(chIdx);
    if (autoMode) fg.evaluateAt(cs.x, cs.y, cs.p);

    const float* ep = autoMode ? cs.p : fg.p;
    float jit = ep[FG_XY_JITTER];
    float emitY = clampf(ep[FG_EMIT_Y] + (autoMode ? cs.laneYOffset : 0.0f), 0.02f, 0.98f);
    float targetX = baseX * (1.0f - jit) + rX * (MW - 1) * jit;
    float baseY = (1.0f - emitY) * (MH - 1);
    float targetY = baseY * (1.0f - jit) + rY * (MH - 1) * jit;

    if (ep[FG_FUSE_DELAY] < 0.03f) { _trigX = targetX; _trigY = targetY; }

    if (ep[FG_FUSE_DELAY] >= 0.03f) {
      float sX = baseX * (1.0f - jit * 0.6f) + (0.1f + rand01() * 0.8f) * (MW - 1) * (jit * 0.6f);
      float sY = fminf((float)(MH - 1), baseY);
      float apexY = (0.14f + rand01() * 0.46f) * (MH - 1);
      if (!HAS_Y) {
        // Strip: no vertical launch, so the rocket streaks in from the far end toward its burst point
        sX = (targetX < (MW - 1) * 0.5f) ? (float)(MW - 1) : 0.0f;
        sX = sX * 0.85f + targetX * 0.15f;
      }
      float fuse = ep[FG_FUSE_DELAY] * (0.75f + rand01() * 0.5f);
      Entity* e = allocEntity();
      if (e) {
        e->kind = ENT_ROCKET; e->x = sX; e->y = sY;
        e->vx = (targetX - sX) / fmaxf(0.15f, fuse);
        e->vy = HAS_Y ? (apexY - sY) / fmaxf(0.15f, fuse) - ep[FG_GRAVITY] * 3.0f * fuse * SPAN_UNIT : 0.0f;
        e->age = 0; e->maxAge = fuse; e->note = note; e->channel = chIdx; e->vel = vNorm; e->rgb = rgb;
      }
    } else if (ep[FG_BURST_SPARKS] >= 0.08f) {
      triggerBurst(targetX, targetY, note, chIdx, vNorm, rgb, ep);
    } else {
      float str = (1.05f - ep[FG_SUSTAIN_DRIVE] * 0.45f) * (0.45f + 0.65f * vNorm);
      emitVoiceToField(v, ep, str, true, true);
    }
  }

  void noteOff(uint8_t note, uint8_t channel = 1) {
    uint8_t chIdx = (channel >= 1 && channel <= 16) ? (channel - 1) : 0;
    int slot = findVoice(note, chIdx);
    if (slot < 0) return;

    float gateDur = clampf(_simTime - _voices[slot].bornAt, 0.03f, 3.5f);
    ChannelState& cs = ch[chIdx];
    cs.avgGate = cs.avgGate * 0.72f + gateDur * 0.28f;

    _voices[slot].held = false;
    if (_sustainPedal) {
      _voices[slot].sustained = true;
    } else {
      _voices[slot].active = false;
      if (cs.heldCount > 0) cs.heldCount--;
    }
  }

  void setSustain(bool down) {
    _sustainPedal = down;
    if (!down) {
      for (int i = 0; i < MAX_VOICES; i++) {
        if (_voices[i].active && !_voices[i].held) {
          uint8_t c = _voices[i].channel;
          _voices[i].active = false;
          if (c < 16 && ch[c].heldCount > 0) ch[c].heldCount--;
        }
      }
    }
  }

  inline void writeLedOrdered(CRGB& dst, uint8_t r, uint8_t g, uint8_t b) const {
    switch (cfg.colorOrder) {
      case 1:  dst.r = g; dst.g = r; dst.b = b; break;
      case 2:  dst.r = b; dst.g = r; dst.b = g; break;
      case 3:  dst.r = g; dst.g = b; dst.b = r; break;
      case 4:  dst.r = b; dst.g = g; dst.b = r; break;
      case 5:  dst.r = r; dst.g = b; dst.b = g; break;
      default: dst.r = r; dst.g = g; dst.b = b; break;
    }
  }

  // Orientation test: corner blocks TL red, TR green, BL blue, BR yellow (on a strip: start red,
  // end green), white tick line along the first row, cyan along the first column.
  void renderTestPattern(CRGB* leds) {
    const int cx = MW >= 12 ? 3 : (MW >= 4 ? MW / 4 : 1);
    const int cy = MH >= 12 ? 3 : (MH >= 4 ? MH / 4 : 1);
    for (int y = 0; y < MH; y++) {
      for (int x = 0; x < MW; x++) {
        uint8_t r = 0, g = 0, b = 0;
        if (x < cx && y < cy)                      { r = 255; }
        else if (x >= MW - cx && y < cy)           { g = 255; }
        else if (x < cx && y >= MH - cy)           { b = 255; }
        else if (x >= MW - cx && y >= MH - cy)     { r = 255; g = 220; }
        else if (MH > 4 && y == 1 && x > cx && x < MW - cx - 1) { r = 180; g = 180; b = 180; }
        else if (MW > 4 && x == 1 && y > cy && y < MH - cy - 1) { g = 160; b = 200; }
        else if (((x + y) & 3) == 0)               { r = 12; g = 12; b = 18; }
        int idx = y * MW + x;
        int p3 = idx * 3;
        previewRgb[p3] = r; previewRgb[p3 + 1] = g; previewRgb[p3 + 2] = b;
        writeLedOrdered(leds[_xyToLed[idx]], r, g, b);
      }
    }
  }

  // OTA progress bar over the whole field in logical order (rows top-down; a strip fills left to right).
  void renderProgress(CRGB* leds, uint8_t pct) {
    int lit = (int)((uint32_t)NUM_LEDS * pct / 100u);
    for (int idx = 0; idx < NUM_LEDS; idx++) {
      uint8_t r = 0, g = 0, b = 0;
      if (idx < lit) { g = 150; b = 255; }
      else if ((idx & 3) == 0) { r = 6; g = 6; b = 10; }
      int p3 = idx * 3;
      previewRgb[p3] = r; previewRgb[p3 + 1] = g; previewRgb[p3 + 2] = b;
      writeLedOrdered(leds[_xyToLed[idx]], r, g, b);
    }
  }

  void step(float dt, CRGB* leds) {
    _simTime += dt;
    if (testPatternOn) renderTestPattern(leds);
    else               stepField(dt, leds);
    if (_rainbowLeft > 0.0f) {
      _rainbowLeft -= dt;
      overlayRainbow(leds);
    }
  }

  void stepField(float dt, CRGB* leds) {
    stepBuiltInGenerators(dt);
    bg.stepGlide(dt);

    // 1. Update 16 Channel Trackers & Derive Energy-Weighted Global State
    float totalW = 0.0f;
    float blendX = 0.0f, blendY = 0.0f;
    float blendP[FG_PARAM_COUNT];
    memset(blendP, 0, sizeof(blendP));

    float chAlpha = clampf(dt * 3.8f, 0.0f, 1.0f);
    float energyDec = powf(0.965f, dt * 33.33f);
    float rateDec   = powf(0.985f, dt * 33.33f);

    float maxHoldPerCh[16];
    memset(maxHoldPerCh, 0, sizeof(maxHoldPerCh));
    for (int i = 0; i < MAX_VOICES; i++) {
      if (_voices[i].active) {
        float age = _simTime - _voices[i].bornAt;
        uint8_t c = _voices[i].channel;
        if (c < 16 && age > maxHoldPerCh[c]) maxHoldPerCh[c] = age;
      }
    }

    for (int c = 0; c < 16; c++) {
      ChannelState& cs = ch[c];
      if (cs.heldCount > 0) {
        cs.energy = fminf(1.0f, cs.energy + dt * 0.9f);
        if (maxHoldPerCh[c] > cs.avgGate) {
          cs.avgGate += (fminf(2.5f, maxHoldPerCh[c]) - cs.avgGate) * clampf(dt * 1.8f, 0.0f, 1.0f);
        }
      } else {
        cs.energy *= energyDec;
        cs.noteRate *= rateDec;
      }

      if (cs.pitchMax - cs.pitchMin > 14.0f) {
        cs.pitchMin += dt * 0.35f;
        cs.pitchMax -= dt * 0.35f;
      }

      if (cs.isDrums) continue;

      if (cs.energy > 0.03f) {
        cs.orbitPhase += dt * cs.orbitSpeed;
        classifyChannel(c);
        cs.x += (cs.tx - cs.x) * chAlpha;
        cs.y += (cs.ty - cs.y) * chAlpha;
        if (autoMode) {
          fg.evaluateAt(cs.x, cs.y, cs.p);
          float w = cs.energy;
          totalW += w;
          blendX += cs.x * w;
          blendY += cs.y * w;
          for (int k = 0; k < FG_PARAM_COUNT; k++) blendP[k] += cs.p[k] * w;
        }
      } else {
        cs.role = ROLE_IDLE;
      }
    }

    if (autoMode && totalW > 0.02f) {
      float invW = 1.0f / totalW;
      fg.tmx = blendX * invW;
      fg.tmy = blendY * invW;
      for (int k = 0; k < FG_PARAM_COUNT; k++) fg.tp[k] = blendP[k] * invW;
    }
    fg.stepGlide(dt);

    const float* p = fg.p;
    const float* bp = bg.p;
    float stepScale = dt * 33.33f;

    // 2. Cross-Layer Modulation Bus
    float hDiff = fmodf(_targetRootHue - _rootHue + 540.0f, 360.0f) - 180.0f;
    _rootHue = fmodf(_rootHue + hDiff * fminf(1.0f, dt * 6.0f) + 360.0f, 360.0f);

    float bgDec = powf(bp[BG_DECAY], stepScale);
    kickEnv  *= powf(fmaxf(0.50f, bp[BG_DECAY] - 0.04f), stepScale);
    snareEnv *= bgDec;
    hatEnv   *= powf(fmaxf(0.45f, bp[BG_DECAY] - 0.16f), stepScale);
    _bgDriftPhase += dt * bp[BG_DRIFT] * 2.8f;

    int activeRings = 0;
    for (int i = 0; i < MAX_RINGS; i++) {
      if (!_rings[i].active) continue;
      _rings[i].r += _rings[i].speed * dt;
      _rings[i].amp *= powf(bp[BG_DECAY], stepScale * 0.85f);
      if (_rings[i].r > 1.65f || _rings[i].amp < 0.025f) _rings[i].active = false;
      else activeRings++;
    }

    float beatPulse = fminf(1.4f, kickEnv * 0.85f + snareEnv * 0.55f);
    effGamma = clampf(cfg.baseGamma + bp[BG_GAMMA_PUMP] * beatPulse, 0.85f, 2.7f);
    ensureGammaLut(effGamma);

    hueShiftRad = bp[BG_HUE_KICK] * (snareEnv * 0.95f + kickEnv * 0.45f) * 1.7278f;
    bool hasHueKick = fabsf(hueShiftRad) > 0.015f;
    float hm[9];
    if (hasHueKick) computeHueMat(hueShiftRad, hm);

    float fgGain = fmaxf(0.35f, 1.0f + bp[BG_SIDECHAIN] * beatPulse);
    float shockNow = _shockImpulse;
    _shockImpulse *= powf(0.42f, stepScale);

    // 3. Dynamic Entities
    for (int i = 0; i < MAX_ENTITIES; i++) {
      Entity& e = _ents[i];
      if (e.kind == ENT_NONE) continue;
      e.age += dt;
      const float* ep = (autoMode && e.channel < 16) ? ch[e.channel].p : p;
      if (e.kind == ENT_ROCKET) {
        e.x += e.vx * dt; e.y += e.vy * dt;
        if (HAS_Y) e.vy += ep[FG_GRAVITY] * 5.0f * SPAN_UNIT * dt;
        splat(e.x, e.y, e.rgb, 0.72f * stepScale, 0.95f, ep[FG_RIPPLE] * 0.14f * stepScale);
        if (e.age >= e.maxAge || (MH > 4 && e.y <= 1.0f)) {
          triggerBurst(clampInner(e.x, MW), clampInner(e.y, MH), e.note, e.channel, e.vel, e.rgb, ep);
          e.kind = ENT_NONE;
        }
      } else if (e.kind == ENT_SPARK) {
        e.x += e.vx * dt; e.y += e.vy * dt;
        e.vx *= powf(0.28f, dt);
        e.vy = HAS_Y ? e.vy * powf(0.32f, dt) + ep[FG_GRAVITY] * 14.0f * SPAN_UNIT * dt : 0.0f;
        float lf = fmaxf(0.0f, 1.0f - e.age / e.maxAge);
        splat(e.x, e.y, e.rgb, 0.65f * lf * stepScale, 0.85f, ep[FG_RIPPLE] * 0.25f * lf * stepScale);
        if (e.age >= e.maxAge || e.x < -1 || e.x > MW || e.y < -1 || e.y > MH) {
          if (ep[FG_RIPPLE] > 0.35f && e.x >= 0 && e.x < MW && e.y >= 0 && e.y < MH) {
            splat(e.x, e.y, e.rgb, 0.45f, 0.90f, ep[FG_RIPPLE] * 0.50f);
          }
          e.kind = ENT_NONE;
        }
      } else if (e.kind == ENT_HARM) {
        float lf = fmaxf(0.0f, 1.0f - e.age / e.maxAge);
        traceHarmonograph(e.x, e.y, e.rgb, 0.90f * lf * stepScale, e.age, e.ampX, e.ampY, e.wx, e.wy, e.phaseX, e.phaseY, 0.65f, ep[FG_RIPPLE]);
        if (e.age >= e.maxAge) e.kind = ENT_NONE;
      }
    }

    // 4. Sustained Melodic Voices (Per-Channel Emission + Gate-Length Envelope)
    for (int i = 0; i < MAX_VOICES; i++) {
      if (!_voices[i].active) continue;
      const Voice& v = _voices[i];
      const float* ep = (autoMode && v.channel < 16) ? ch[v.channel].p : p;

      float holdAge = _simTime - v.bornAt;
      float gateBloom = clampf((holdAge - 0.22f) * 1.4f, 0.0f, 1.0f);
      float effSustain = fmaxf(ep[FG_SUSTAIN_DRIVE], gateBloom * 0.68f);
      if (effSustain <= 0.01f) continue;

      float sustainGain = effSustain * (0.32f + ep[FG_TURBULENCE] * 0.24f + _aftertouch * 0.2f) * stepScale;
      float flick = 1.0f - ep[FG_TURBULENCE] * 0.35f * rand01();
      emitVoiceToField(v, ep, sustainGain * (0.4f + 0.6f * v.vel) * flick, true, false);
    }

    // 5. Single-Pass 2D Foreground Field Transport
    float gridCx = (MW - 1) * 0.5f, gridCy = (MH - 1) * 0.5f;
    float originX = gridCx * (1.0f - p[FG_TRIGGER_ORIGIN]) + _trigX * p[FG_TRIGGER_ORIGIN];
    float originY = gridCy * (1.0f - p[FG_TRIGGER_ORIGIN]) + _trigY * p[FG_TRIGGER_ORIGIN];

    // Velocities in cells/frame, scaled so motion crosses the field at the same rate at any size;
    // a collapsed axis (strip) has no motion along it.
    float flowK = 0.85f * SPAN_UNIT * stepScale;
    float linX = HAS_X ? p[FG_FLOW_X] * flowK : 0.0f;
    float linY = HAS_Y ? -p[FG_FLOW_Y] * flowK : 0.0f;
    float radK = (p[FG_RADIAL_FLOW] * 0.80f + shockNow * 0.88f) * SPAN_UNIT * stepScale;
    float swrK = HAS_Y ? (p[FG_SWIRL] + _pitchBend * 0.35f) * 0.80f * SPAN_UNIT * stepScale : 0.0f;
    float diffK = fminf(0.35f, p[FG_DIFFUSION] * 0.22f * stepScale);
    float damp = powf(p[FG_DECAY], stepScale);

    float effRipple = p[FG_RIPPLE];
    if (autoMode) {
      for (int c = 0; c < 16; c++) {
        if (!ch[c].isDrums && ch[c].energy > 0.08f && ch[c].p[FG_RIPPLE] > effRipple) {
          effRipple = ch[c].p[FG_RIPPLE] * 0.75f + effRipple * 0.25f;
        }
      }
    }
    bool waveOn = effRipple > 0.02f;
    float waveC2 = fminf(0.82f, (0.18f + effRipple * 0.42f) * stepScale);
    float waveDamp = powf(0.75f + p[FG_DECAY] * 0.18f, stepScale);
    float waveBleed = powf(0.91f, stepScale);
    float edgeAbsorb = powf(0.78f, stepScale);

    bool hasFlow = fabsf(linX) > 0.004f || fabsf(linY) > 0.004f ||
                   fabsf(radK) > 0.004f || fabsf(swrK) > 0.004f || p[FG_TURBULENCE] > 0.01f;

    float waveMean = 0.0f;
    if (waveOn) {
      for (int i = 0; i < NUM_LEDS; i++) waveMean += _wH[i];
      waveMean *= (1.0f / NUM_LEDS);
    }

    constexpr float invSpan = 1.0f / SPAN_UNIT;
    for (int y = 0; y < MH; y++) {
      int row = y * MW;
      int rowUp = (y > 0 ? y - 1 : 0) * MW;
      int rowDn = (y + 1 < MH ? y + 1 : MH - 1) * MW;
      bool yEdge = HAS_Y && (y == 0 || y == MH - 1);
      float dyO = (float)y - originY;
      float hCool = 1.0f - p[FG_TURBULENCE] * 0.055f * (1.0f - (float)y * INV_H1) * stepScale;
      float d = damp * fmaxf(0.5f, hCool);

      for (int x = 0; x < MW; x++) {
        int idx = row + x;
        int xLt = x > 0 ? x - 1 : 0;
        int xRt = x + 1 < MW ? x + 1 : MW - 1;

        float r, g, b, sx = (float)x, sy = (float)y;
        if (hasFlow) {
          float vx = linX, vy = linY;
          if (fabsf(radK) > 0.004f || fabsf(swrK) > 0.004f) {
            float dxO = (float)x - originX;
            float dist = sqrtf(dxO * dxO + dyO * dyO);
            if (dist > 0.25f) {
              float invD = 1.0f / dist;
              vx += dxO * invD * radK - dyO * invD * swrK;
              vy += dyO * invD * radK + dxO * invD * swrK;
            }
          }
          if (p[FG_TURBULENCE] > 0.01f) {
            float tx = x * invSpan, ty = y * invSpan;
            float cnX = fastSin(tx * 0.44f + _simTime * 2.4f) * fastCos(ty * 0.39f - _simTime * 1.9f);
            float cnY = fastCos(tx * 0.35f - _simTime * 1.7f) * fastSin(ty * 0.48f + _simTime * 2.8f);
            vx -= cnX * p[FG_TURBULENCE] * 0.80f * SPAN_UNIT * stepScale;
            vy -= (cnY * 0.55f + 0.22f) * p[FG_TURBULENCE] * 0.68f * SPAN_UNIT * stepScale;
          }
          if (!HAS_X) vx = 0.0f;
          if (!HAS_Y) vy = 0.0f;
          sx = x - vx; sy = y - vy;
          r = sampleBilinear(_fR, sx, sy);
          g = sampleBilinear(_fG, sx, sy);
          b = sampleBilinear(_fB, sx, sy);
        } else {
          r = _fR[idx]; g = _fG[idx]; b = _fB[idx];
        }

        if (diffK > 0.002f) {
          r += (lap(_fR, idx, rowUp + x, rowDn + x, row + xLt, row + xRt)) * diffK;
          g += (lap(_fG, idx, rowUp + x, rowDn + x, row + xLt, row + xRt)) * diffK;
          b += (lap(_fB, idx, rowUp + x, rowDn + x, row + xLt, row + xRt)) * diffK;
        }
        _nR[idx] = clampf(r * d, 0.0f, 1.8f);
        _nG[idx] = clampf(g * d, 0.0f, 1.8f);
        _nB[idx] = clampf(b * d, 0.0f, 1.8f);

        if (waveOn) {
          float h0 = _wH[idx] - waveMean * 0.12f;
          float lapH = lap(_wH, idx, rowUp + x, rowDn + x, row + xLt, row + xRt);
          bool isBorder = yEdge || (HAS_X && (x == 0 || x == MW - 1));
          float wd = isBorder ? (waveDamp * edgeAbsorb) : waveDamp;
          float nv = (_wV[idx] + lapH * waveC2) * wd;
          float baseH = hasFlow ? (h0 * 0.65f + sampleBilinear(_wH, sx, sy) * 0.35f) : h0;
          _nwV[idx] = clampf(nv, -1.6f, 1.6f);
          _nwH[idx] = clampf((baseH + nv) * (isBorder ? (waveBleed * edgeAbsorb) : waveBleed), -1.6f, 1.6f);
          _nwR[idx] = _wR[idx] + lap(_wR, idx, rowUp + x, rowDn + x, row + xLt, row + xRt) * 0.36f;
          _nwG[idx] = _wG[idx] + lap(_wG, idx, rowUp + x, rowDn + x, row + xLt, row + xRt) * 0.36f;
          _nwB[idx] = _wB[idx] + lap(_wB, idx, rowUp + x, rowDn + x, row + xLt, row + xRt) * 0.36f;
        } else {
          _nwH[idx] = 0.0f; _nwV[idx] = 0.0f;
        }
      }
    }

    memcpy(_fR, _nR, sizeof(_fR)); memcpy(_fG, _nG, sizeof(_fG)); memcpy(_fB, _nB, sizeof(_fB));
    if (waveOn) {
      memcpy(_wH, _nwH, sizeof(_wH)); memcpy(_wV, _nwV, sizeof(_wV));
      memcpy(_wR, _nwR, sizeof(_wR)); memcpy(_wG, _nwG, sizeof(_wG)); memcpy(_wB, _nwB, sizeof(_wB));
    }

    // 6. Composite Percussive Background + Melodic Foreground
    float hs = p[FG_HEAT_SHIFT];
    float symX = fminf(1.0f, p[FG_SYMMETRY] * 2.0f);
    float symY = fmaxf(0.0f, (p[FG_SYMMETRY] - 0.5f) * 2.0f);
    float waveGain = effRipple * 1.05f;

    bool bgActive = bp[BG_LEVEL] > 0.01f && (kickEnv + snareEnv + hatEnv + activeRings) > 0.015f;
    float bgSat = 0.14f + bp[BG_SAT] * 0.86f;
    Color3f kickCol  = hslToRgb01(computePercHue(0), bgSat, 0.44f);
    Color3f snareCol = hslToRgb01(computePercHue(1), bgSat * 0.85f, 0.56f);
    Color3f hatCol   = hslToRgb01(computePercHue(2), bgSat * 0.45f, 0.78f);
    Color3f ringCols[MAX_RINGS];
    for (int ri = 0; ri < MAX_RINGS; ri++) {
      if (_rings[ri].active) ringCols[ri] = hslToRgb01(_rings[ri].hue, bgSat, _rings[ri].isSnare ? 0.56f : 0.48f);
    }
    float ringWidth = 0.30f - bp[BG_SHARP] * 0.22f;
    float invRingW2 = 1.0f / (ringWidth * ringWidth);
    float sharp = bp[BG_SHARP];
    float geoLin = bp[BG_GEO_AXIS], geoRad = 1.0f - geoLin;
    float bgLvl = bp[BG_LEVEL] * 0.56f;
    float fgMask = bp[BG_FG_MASK];

    for (int y = 0; y < MH; y++) {
      int row = y * MW;
      int myRow = (MH - 1 - y) * MW;
      for (int x = 0; x < MW; x++) {
        int idx = row + x;
        float fr = _fR[idx], fgC = _fG[idx], fb = _fB[idx];

        if (waveOn) {
          float wh = fabsf(_wH[idx]) * waveGain;
          if (wh > 0.012f) { fr += _wR[idx] * wh; fgC += _wG[idx] * wh; fb += _wB[idx] * wh; }
        }

        if (symX > 0.01f) {
          int mx = MW - 1 - x;
          int idxMx = row + mx;
          float whMx = waveOn ? fabsf(_wH[idxMx]) * waveGain : 0.0f;
          fr  = fmaxf(fr,  (_fR[idxMx] + _wR[idxMx] * whMx) * symX);
          fgC = fmaxf(fgC, (_fG[idxMx] + _wG[idxMx] * whMx) * symX);
          fb  = fmaxf(fb,  (_fB[idxMx] + _wB[idxMx] * whMx) * symX);
          if (symY > 0.01f) {
            int idxMy = myRow + x, idxMxy = myRow + mx;
            fr  = fmaxf(fr,  fmaxf(_fR[idxMy], _fR[idxMxy]) * symY);
            fgC = fmaxf(fgC, fmaxf(_fG[idxMy], _fG[idxMxy]) * symY);
            fb  = fmaxf(fb,  fmaxf(_fB[idxMy], _fB[idxMxy]) * symY);
          }
        }

        fr *= fgGain; fgC *= fgGain; fb *= fgGain;
        if (hasHueKick && (fr + fgC + fb) > 0.01f) {
          float nr = fr * hm[0] + fgC * hm[1] + fb * hm[2];
          float ng = fr * hm[3] + fgC * hm[4] + fb * hm[5];
          float nb = fr * hm[6] + fgC * hm[7] + fb * hm[8];
          fr = nr > 0 ? nr : 0; fgC = ng > 0 ? ng : 0; fb = nb > 0 ? nb : 0;
        }

        float br = 0, bgC = 0, bb = 0;
        if (bgActive) {
          float dist = _radDistLut[idx];
          float nx = _nxLut[idx], ny = _nyLut[idx];

          float kRad = 0, sRad = 0;
          if (geoRad > 0.01f) {
            float breathe = 0.85f + 0.15f * fastSin(dist * 3.0f - _bgDriftPhase);
            float rawK = fmaxf(0.0f, 1.0f - dist * (0.68f + sharp * 0.25f)) * breathe;
            kRad = fastSharp(rawK, sharp * 0.5f) * kickEnv;
            float rawS = fmaxf(0.0f, 1.0f - fabsf(dist - 0.65f) * (1.2f + sharp * 2.2f));
            sRad = fastSharp(rawS, sharp * 0.7f) * snareEnv;
          }

          float kLin = 0, sLin = 0;
          if (geoLin > 0.01f) {
            float wb = 0.5f + 0.5f * fastSin(ny * 3.6f + nx * 0.8f + _bgDriftPhase);
            float edgeBar = fastSharp(fabsf(ny), sharp * 0.85f);
            kLin = (edgeBar * 0.65f + fastSharp(wb, sharp) * 0.35f) * kickEnv;
            float midSlice = fmaxf(0.0f, 1.0f - fabsf(ny) * (1.25f + sharp * 4.0f));
            float scan = 0.5f + 0.5f * fastSin(nx * (4.0f + sharp * 8.0f) - _bgDriftPhase * 2.2f);
            sLin = midSlice * (1.0f - sharp * 0.45f + sharp * 0.45f * scan) * snareEnv;
          }

          float kVal = (kRad * geoRad + kLin * geoLin) * bgLvl;
          float sVal = (sRad * geoRad + sLin * geoLin) * bgLvl * 0.92f;
          br  = kickCol.r * kVal + snareCol.r * sVal;
          bgC = kickCol.g * kVal + snareCol.g * sVal;
          bb  = kickCol.b * kVal + snareCol.b * sVal;

          if (activeRings > 0 && bp[BG_RING_WAVE] > 0.02f) {
            float rwGain = bp[BG_RING_WAVE] * bgLvl * 1.15f;
            for (int ri = 0; ri < MAX_RINGS; ri++) {
              if (!_rings[ri].active) continue;
              float dd = dist - _rings[ri].r;
              if (fabsf(dd) < ringWidth * 1.8f) {
                float u = dd * dd * invRingW2;
                float band = (1.0f / (1.0f + u + 0.5f * u * u)) * _rings[ri].amp * rwGain;
                br += ringCols[ri].r * band; bgC += ringCols[ri].g * band; bb += ringCols[ri].b * band;
              }
            }
          }

          if (hatEnv > 0.03f && bp[BG_HAT_SHIMMER] > 0.02f) {
            float spark = 0.0f;
            uint32_t h = (((uint32_t)idx * 2654435761u) ^ _hatSeed) >> 24;
            if (sharp > 0.55f) {
              bool isGrid = (((x & 3) == 0 && (y & 3) == 0) || (y == 0 && ((x + (_hatSeed & 3)) & 3) == 0));
              if (isGrid && h > 140) spark = ((float)(h - 140) / 115.0f) * hatEnv * bp[BG_HAT_SHIMMER] * bgLvl * 1.6f;
            } else if (h > 234) {
              spark = ((float)(h - 234) / 21.0f) * hatEnv * bp[BG_HAT_SHIMMER] * bgLvl * 1.35f;
            }
            if (spark > 0.005f) { br += hatCol.r * spark; bgC += hatCol.g * spark; bb += hatCol.b * spark; }
          }
        }

        float fgE = fmaxf(fr, fmaxf(fgC, fb));
        float bgDuck = 1.0f - fgMask * (fgE > 0.75f ? 1.0f : fgE * 1.33f);
        float r = fr + br * bgDuck;
        float g = fgC + bgC * bgDuck;
        float b = fb + bb * bgDuck;

        if (hs > 0.01f) {
          float en = fmaxf(r, fmaxf(g, b));
          if (en > 0.78f) {
            float hot = fminf(1.0f, (en - 0.78f) * 1.1f) * hs;
            r += hot * 0.52f; g += hot * 0.45f; b += hot * 0.30f;
          }
          if (en > 0.015f && en < 0.40f) {
            float tail = (1.0f - en / 0.40f) * hs * 0.24f;
            r *= (1.0f + tail * 0.38f); g *= (1.0f - tail * 0.26f); b *= (1.0f - tail * 0.52f);
          }
        }

        float cr = clampf((r / (1.0f + 0.36f * r)) * 1.34f, 0.0f, 1.0f);
        float cg = clampf((g / (1.0f + 0.36f * g)) * 1.34f, 0.0f, 1.0f);
        float cb = clampf((b / (1.0f + 0.36f * b)) * 1.34f, 0.0f, 1.0f);

        uint8_t r8 = (uint8_t)(cr * 255.0f + 0.5f);
        uint8_t g8 = (uint8_t)(cg * 255.0f + 0.5f);
        uint8_t b8 = (uint8_t)(cb * 255.0f + 0.5f);

        int p3 = idx * 3;
        previewRgb[p3] = r8; previewRgb[p3 + 1] = g8; previewRgb[p3 + 2] = b8;
        writeLedOrdered(leds[_xyToLed[idx]], _gammaLut[r8], _gammaLut[g8], _gammaLut[b8]);
      }
    }
  }

private:
  static constexpr int MAX_VOICES = 24;
  static constexpr int MAX_ENTITIES = 64;
  static constexpr int MAX_RINGS = 6;

  float _sinLut[SIN_LUT_SIZE];
  uint8_t _gammaLut[256];
  float _lastGamma = -1.0f;
  uint16_t _xyToLed[NUM_LEDS];
  float _nxLut[NUM_LEDS], _nyLut[NUM_LEDS], _radDistLut[NUM_LEDS];

  float _fR[NUM_LEDS], _fG[NUM_LEDS], _fB[NUM_LEDS];
  float _nR[NUM_LEDS], _nG[NUM_LEDS], _nB[NUM_LEDS];
  float _wH[NUM_LEDS], _wV[NUM_LEDS], _nwH[NUM_LEDS], _nwV[NUM_LEDS];
  float _wR[NUM_LEDS], _wG[NUM_LEDS], _wB[NUM_LEDS];
  float _nwR[NUM_LEDS], _nwG[NUM_LEDS], _nwB[NUM_LEDS];

  Voice _voices[MAX_VOICES];
  Entity _ents[MAX_ENTITIES];
  BgRing _rings[MAX_RINGS];

  float _simTime = 0.0f;
  float _rainbowLeft = 0.0f, _rainbowTotal = 0.0f;
  float _trigX = (MW - 1) * 0.5f, _trigY = (MH - 1) * 0.5f;
  float _rootHue = 0.0f, _targetRootHue = 0.0f;
  float _shockImpulse = 0.0f, _bgDriftPhase = 0.0f;
  float _pitchBend = 0.0f, _aftertouch = 0.0f;
  bool _sustainPedal = false;
  uint32_t _rng = 2463534242u, _hatSeed = 1337u;

  float _arpAccum = 0.0f, _beatAccum = 0.0f;
  int _arpStep = 0, _beatStep = 0;
  int _lastBass = -1, _lastArp = -1;
  uint8_t _lastPad[3] = {0, 0, 0};

  inline float fastSin(float rad) const { return _sinLut[((int)(rad * SIN_LUT_SCALE)) & SIN_LUT_MASK]; }
  inline float fastCos(float rad) const { return _sinLut[(((int)(rad * SIN_LUT_SCALE)) + (SIN_LUT_SIZE >> 2)) & SIN_LUT_MASK]; }
  inline float rand01() {
    _rng ^= _rng << 13; _rng ^= _rng >> 17; _rng ^= _rng << 5;
    return (float)(_rng & 0xFFFF) * (1.0f / 65536.0f);
  }

  void ensureGammaLut(float g) {
    if (fabsf(g - _lastGamma) < 0.015f) return;
    _lastGamma = g;
    _gammaLut[0] = 0; _gammaLut[1] = 0;
    for (int i = 2; i < 256; i++) {
      _gammaLut[i] = (uint8_t)clampf(powf((float)i / 255.0f, g) * 255.0f + 0.5f, 2.0f, 255.0f);
    }
  }

  void computeHueMat(float rad, float* m) const {
    float c = cosf(rad), s = sinf(rad);
    float k = (1.0f - c) / 3.0f, sq = 0.57735027f * s;
    m[0] = c + k;  m[1] = k - sq; m[2] = k + sq;
    m[3] = k + sq; m[4] = c + k;  m[5] = k - sq;
    m[6] = k - sq; m[7] = k + sq; m[8] = c + k;
  }

  // Discrete Laplacian (neighbour mean minus centre); weights fold to 2 neighbours on a strip.
  static inline float lap(const float* a, int idx, int up, int dn, int lt, int rt) {
    return (a[up] + a[dn]) * LAP_V + (a[lt] + a[rt]) * LAP_H - a[idx];
  }

  // Clamp a coordinate one cell inside the field where there is room, else onto it.
  static inline float clampInner(float v, int n) {
    return n > 2 ? clampf(v, 1.0f, n - 2.0f) : clampf(v, 0.0f, n - 1.0f);
  }

  void overlayRainbow(CRGB* leds) {
    float fadeSec = 0.7f;
    float alpha = _rainbowLeft >= fadeSec ? 1.0f : fmaxf(0.0f, _rainbowLeft / fadeSec);
    uint8_t a8 = (uint8_t)(alpha * 255.0f + 0.5f);
    float t = _rainbowTotal - _rainbowLeft;
    // Diagonal sweep: full spectrum along X, a third along Y, scrolling one full cycle every 1.4 s
    float phase = t * (360.0f / 1.4f);
    for (int y = 0; y < MH; y++) {
      for (int x = 0; x < MW; x++) {
        int idx = y * MW + x;
        float hue = (float)x * INV_W1 * 300.0f + (float)y * INV_H1 * 120.0f - phase;
        hue = fmodf(hue, 360.0f);
        if (hue < 0.0f) hue += 360.0f;
        CRGB c = CHSV((uint8_t)(hue * (256.0f / 360.0f)), 255, RAINBOW_LEVEL);
        int p3 = idx * 3;
        previewRgb[p3]     = lerp8by8(previewRgb[p3],     c.r, a8);
        previewRgb[p3 + 1] = lerp8by8(previewRgb[p3 + 1], c.g, a8);
        previewRgb[p3 + 2] = lerp8by8(previewRgb[p3 + 2], c.b, a8);
        CRGB ordered;
        writeLedOrdered(ordered, c.r, c.g, c.b);
        nblend(leds[_xyToLed[idx]], ordered, a8);
      }
    }
  }

  float sampleBilinear(const float* arr, float x, float y) const {
    if (x < 0.0f || x > (MW - 1) || y < 0.0f || y > (MH - 1)) return 0.0f;
    int x0 = (int)x, y0 = (int)y;
    int x1 = x0 + 1 < MW ? x0 + 1 : x0;
    int y1 = y0 + 1 < MH ? y0 + 1 : y0;
    float fx = x - x0, fy = y - y0;
    int r0 = y0 * MW, r1 = y1 * MW;
    return arr[r0 + x0] * (1.0f - fx) * (1.0f - fy) +
           arr[r0 + x1] * fx * (1.0f - fy) +
           arr[r1 + x0] * (1.0f - fx) * fy +
           arr[r1 + x1] * fx * fy;
  }

  void splat(float cx, float cy, const Color3f& rgb, float strength, float radius, float rippleKick) {
    if (!HAS_X) cx = 0.0f;
    if (!HAS_Y) cy = 0.0f;
    radius *= BLOB_SCALE;
    strength *= DEPOSIT_GAIN;
    rippleKick *= DEPOSIT_GAIN;
    int rCeil = (int)ceilf(radius * 1.45f);
    int ix = (int)roundf(cx), iy = (int)roundf(cy);
    float invDenom = 1.0f / fmaxf(0.25f, radius * radius * 0.62f);
    float fieldShare = rippleKick > 0.45f ? 0.45f : 1.0f;

    for (int dy = -rCeil; dy <= rCeil; dy++) {
      int y = iy + dy;
      if (y < 0 || y >= MH) continue;
      int row = y * MW;
      for (int dx = -rCeil; dx <= rCeil; dx++) {
        int x = ix + dx;
        if (x < 0 || x >= MW) continue;
        float ddx = x - cx, ddy = y - cy;
        float g = expf(-(ddx * ddx + ddy * ddy) * invDenom) * strength;
        if (g < 0.005f) continue;
        int idx = row + x;
        float existing = fmaxf(_fR[idx], fmaxf(_fG[idx], _fB[idx]));
        float headroom = 1.0f / (1.0f + existing * 0.65f);
        float fgAdd = g * fieldShare * headroom;
        _fR[idx] += rgb.r * fgAdd;
        _fG[idx] += rgb.g * fgAdd;
        _fB[idx] += rgb.b * fgAdd;

        if (rippleKick > 0.01f) {
          _wV[idx] = clampf(_wV[idx] + g * rippleKick * 1.15f, -1.4f, 1.4f);
          float blend = fminf(1.0f, g * 0.90f);
          _wR[idx] = _wR[idx] * (1.0f - blend) + rgb.r * blend;
          _wG[idx] = _wG[idx] * (1.0f - blend) + rgb.g * blend;
          _wB[idx] = _wB[idx] * (1.0f - blend) + rgb.b * blend;
        }
      }
    }
  }

  void traceHarmonograph(float cx, float cy, const Color3f& rgb, float strength, float age,
                         float ampX, float ampY, float wx, float wy, float phX, float phY, float damp, float ripple) {
    float env = expf(-age * damp);
    if (env < 0.04f) return;
    constexpr int SUB = 6;
    float perStep = (strength / SUB) * 1.85f;
    float rk = ripple * 0.16f;
    for (int s = 0; s < SUB; s++) {
      float t = age + s * 0.007f;
      splat(cx + fastSin(wx * t + phX) * ampX * env,
            cy + fastSin(wy * t + phY) * ampY * env, rgb, perStep, 0.88f, rk);
    }
  }

  void emitVoiceToField(const Voice& v, const float* p, float strength, bool isPrimary, bool isAttack) {
    float bendOff = _pitchBend * (MW * 0.15f);
    float laneOff = (autoMode && v.channel < 16) ? ch[v.channel].laneYOffset : 0.0f;
    float emitY = clampf(p[FG_EMIT_Y] + laneOff, 0.02f, 0.98f);
    float baseY = (1.0f - emitY) * (MH - 1);
    float cy = clampf(baseY * (1.0f - p[FG_XY_JITTER]) + v.randY * (MH - 1) * p[FG_XY_JITTER], 0.0f, MH - 1.0f);
    float cx = clampf(v.baseX * (1.0f - p[FG_XY_JITTER]) + v.randX * (MW - 1) * p[FG_XY_JITTER] + bendOff, 0.0f, MW - 1.0f);

    if (p[FG_WAVE_EXTENT] > 0.01f) {
      float halfSpan = fmaxf(1.5f, p[FG_WAVE_EXTENT] * MW * 0.55f);
      int xStart = max(0, (int)floorf(cx - halfSpan));
      int xEnd = min(MW - 1, (int)ceilf(cx + halfSpan));
      float freq = (0.24f + ((float)v.note - 36.0f) * (0.50f / 48.0f) + _pitchBend * 0.08f) / SPAN_UNIT;
      float kickBoost = 1.0f + kickEnv * bg.p[BG_SHOCK_PUSH] * 0.35f;
      float amp = (MH * 0.34f) * p[FG_WAVE_EXTENT] * (0.45f + 0.55f * v.vel + _aftertouch * 0.25f) * kickBoost;
      float speed = 3.8f + (v.note % 12) * 0.38f;

      for (int x = xStart; x <= xEnd; x++) {
        float dist = fabsf(x - cx) / halfSpan;
        float env = p[FG_WAVE_EXTENT] >= 0.96f ? 1.0f : fmaxf(0.0f, fastCos(dist * 1.570796f));
        float ph = fastSin(x * freq - _simTime * speed + v.phaseX);
        if (!HAS_Y) {
          // Strip: no room for a vertical trace, so the wave runs as a travelling brightness pattern
          float crest = 0.5f + 0.5f * ph;
          crest *= crest; crest *= crest; // sharp travelling crests, dark troughs
          float beam = crest * strength * env * CF_STRIP_GAIN * 2.8f; // per LED, no blob coverage
          if (beam < 0.02f) continue;
          _fR[x] += v.rgb.r * beam; _fG[x] += v.rgb.g * beam; _fB[x] += v.rgb.b * beam;
          continue;
        }
        float wy = cy + ph * amp * env;
        int yc = (int)roundf(wy);
        constexpr int beamR = (int)(2.0f * BLOB_SCALE + 0.99f);
        constexpr float beamK = 1.25f / (BLOB_SCALE * BLOB_SCALE); // beam thickness scales with blob size
        for (int dy = -beamR; dy <= beamR; dy++) {
          int yy = yc + dy;
          if (yy < 0 || yy >= MH) continue;
          float d = yy - wy;
          float beam = expf(-d * d * beamK) * strength * env * 1.10f * DEPOSIT_GAIN;
          if (beam < 0.02f) continue;
          int idx = yy * MW + x;
          _fR[idx] += v.rgb.r * beam; _fG[idx] += v.rgb.g * beam; _fB[idx] += v.rgb.b * beam;
        }
      }
    }

    if (p[FG_HARM_AMOUNT] > 0.02f) {
      float wx = 4.2f + ((float)v.note - 36.0f) * (7.5f / 60.0f);
      float ratio = p[FG_HARM_RATIO] + _pitchBend * 0.25f;
      for (int i = 0; i < MAX_VOICES; i++) {
        if (_voices[i].active && _voices[i].channel == v.channel && _voices[i].note != v.note) {
          float ir = powf(2.0f, fabsf((float)_voices[i].note - v.note) / 12.0f);
          ratio = ratio * 0.5f + fminf(3.0f, ir) * 0.5f;
          break;
        }
      }
      float ampX = (MW * 0.34f) * p[FG_HARM_AMOUNT] * (0.5f + 0.5f * v.vel);
      float ampY = (MH * 0.38f) * p[FG_HARM_AMOUNT] * (0.5f + 0.5f * v.vel);
      traceHarmonograph(cx, cy, v.rgb, strength * 1.1f, fmaxf(0.0f, _simTime - v.bornAt),
                        ampX, ampY, wx, wx * fmaxf(0.4f, ratio), v.phaseX, v.phaseY, 0.20f, p[FG_RIPPLE]);
    }

    float ptW = fmaxf(0.0f, 1.0f - fmaxf(p[FG_WAVE_EXTENT], p[FG_HARM_AMOUNT] * 0.85f) * 1.1f);
    if (ptW > 0.01f) {
      float rk = isAttack ? (p[FG_RIPPLE] * 0.95f) : (p[FG_RIPPLE] * 0.10f);
      splat(cx, cy, v.rgb, strength * ptW, 1.02f + p[FG_TURBULENCE] * 0.7f, rk);
    }

    if (isPrimary && p[FG_HARMONIC_GLOW] > 0.01f) {
      static const uint8_t hSemi[5] = {12, 19, 24, 28, 31};
      static const float hW[5] = {0.62f, 0.44f, 0.34f, 0.25f, 0.18f};
      for (int i = 0; i < 5; i++) {
        int hn = (int)v.note + hSemi[i];
        if (hn > 118) continue;
        Color3f hRgb = noteToChromaticRgb((uint8_t)hn);
        float hx = noteToChannelX((uint8_t)hn, v.channel) + bendOff;
        float hbx = clampf(hx * (1.0f - p[FG_XY_JITTER] * 0.5f) + cx * (p[FG_XY_JITTER] * 0.5f), 0.0f, MW - 1.0f);
        splat(hbx, cy, hRgb, strength * p[FG_HARMONIC_GLOW] * hW[i] * 0.85f,
              1.02f + p[FG_TURBULENCE] * 0.5f, isAttack ? (p[FG_RIPPLE] * 0.35f) : 0.0f);
      }
    }
  }

  void triggerBurst(float bx, float by, uint8_t note, uint8_t chIdx, float vel, const Color3f& rgb, const float* p) {
    _trigX = bx; _trigY = by;
    splat(bx, by, rgb, 1.25f * (0.5f + 0.5f * vel), 1.30f, p[FG_RIPPLE] * 1.05f);

    if (p[FG_HARM_AMOUNT] > 0.04f) {
      Entity* hb = allocEntity();
      if (hb) {
        float wx = 5.5f + ((float)note - 36.0f) * (8.0f / 60.0f);
        hb->kind = ENT_HARM; hb->x = bx; hb->y = by; hb->rgb = rgb; hb->vel = vel; hb->channel = chIdx;
        hb->age = 0; hb->maxAge = 0.85f + p[FG_DECAY] * 1.15f;
        hb->ampX = (2.8f * SPAN_UNIT + MW * 0.20f) * p[FG_HARM_AMOUNT] * (0.5f + 0.5f * vel);
        hb->ampY = HAS_Y ? (2.8f * SPAN_UNIT + MH * 0.22f) * p[FG_HARM_AMOUNT] * (0.5f + 0.5f * vel) : 0.0f;
        hb->wx = wx; hb->wy = wx * p[FG_HARM_RATIO];
        hb->phaseX = rand01() * 6.283f; hb->phaseY = rand01() * 6.283f;
      }
    }

    int count = (int)roundf(p[FG_BURST_SPARKS] * 12.0f);
    static const uint8_t hOff[5] = {12, 19, 24, 28, 31};
    for (int i = 0; i < count; i++) {
      Entity* sp = allocEntity();
      if (!sp) break;
      float ang = ((float)i / max(1, count)) * 6.283185f + (rand01() - 0.5f) * 0.35f;
      float spd = (5.0f + rand01() * 7.5f) * (0.55f + 0.55f * vel) * SPAN_UNIT;
      Color3f sRgb = (p[FG_HARMONIC_GLOW] > 0.12f && (i % 3 == 1))
        ? noteToChromaticRgb((uint8_t)min(118, (int)note + hOff[i % 5])) : rgb;
      sp->kind = ENT_SPARK; sp->x = bx; sp->y = by;
      if (HAS_Y) {
        sp->vx = cosf(ang) * spd; sp->vy = sinf(ang) * spd;
      } else {
        // Strip: sparks split both ways along the line at varied speeds
        sp->vx = ((i & 1) ? spd : -spd) * (0.35f + 0.65f * rand01()); sp->vy = 0.0f;
      }
      sp->rgb = sRgb; sp->age = 0; sp->maxAge = 0.50f + rand01() * 0.50f;
      sp->note = note; sp->channel = chIdx; sp->vel = vel;
    }
  }

  void stepBuiltInGenerators(float dt) {
    if (demoArpOn) {
      float stepDur = 15.0f / (float)max((uint8_t)60, cfg.bpm);
      _arpAccum += dt;
      if (_arpAccum >= stepDur) {
        _arpAccum -= stepDur;
        int st = _arpStep++;
        int bar = (st / 16) % 4;

        static const uint8_t arpSeq[16] = {72,76,79,84, 79,76,74,79, 72,76,81,84, 79,74,71,76};
        if (_lastArp >= 0) { noteOff((uint8_t)_lastArp, 3); _lastArp = -1; }
        if ((st & 1) == 0) {
          uint8_t n = arpSeq[(st >> 1) & 15];
          noteOn(n, 98, 3);
          _lastArp = n;
        }

        static const uint8_t bassSeq[4] = {36, 41, 43, 45};
        if ((st % 4) == 0) {
          if (_lastBass >= 0) noteOff((uint8_t)_lastBass, 1);
          uint8_t bn = bassSeq[bar] + (((st / 4) & 1) ? 7 : 0);
          noteOn(bn, 112, 1);
          _lastBass = bn;
        }

        static const uint8_t padChords[4][3] = {
          {60, 64, 67}, {57, 60, 64}, {53, 57, 60}, {55, 59, 62}
        };
        if ((st % 16) == 0) {
          for (int k = 0; k < 3; k++) if (_lastPad[k]) noteOff(_lastPad[k], 2);
          for (int k = 0; k < 3; k++) {
            _lastPad[k] = padChords[bar][k];
            noteOn(_lastPad[k], 82, 2);
          }
        }
      }
    } else {
      if (_lastArp >= 0)  { noteOff((uint8_t)_lastArp, 3);  _lastArp = -1; }
      if (_lastBass >= 0) { noteOff((uint8_t)_lastBass, 1); _lastBass = -1; }
      for (int k = 0; k < 3; k++) if (_lastPad[k]) { noteOff(_lastPad[k], 2); _lastPad[k] = 0; }
    }

    if (percBeatOn) {
      static const uint8_t patK[4][16] = {
        {1,0,0,0,1,0,0,0,1,0,0,0,1,0,0,0},
        {1,0,0,0,0,0,1,0,0,0,1,0,0,0,0,0},
        {1,0,0,0,1,0,0,0,1,0,0,0,1,0,1,0},
        {1,0,0,0,0,0,0,0,0,0,1,0,0,0,0,0}
      };
      static const uint8_t patS[4][16] = {
        {0,0,0,0,1,0,0,0,0,0,0,0,1,0,0,0},
        {0,0,0,0,1,0,0,0,0,0,0,0,1,0,0,1},
        {0,0,0,0,1,0,0,1,0,0,0,0,1,0,0,0},
        {0,0,0,0,0,0,0,0,1,0,0,0,0,0,0,0}
      };
      static const uint8_t patH[4][16] = {
        {0,0,1,0,0,0,1,0,0,0,1,0,0,0,1,1},
        {1,0,1,0,1,0,1,1,1,0,1,0,1,1,1,0},
        {1,0,1,1,1,0,1,0,1,0,1,1,1,0,1,1},
        {0,0,0,1,0,0,1,0,0,0,0,1,0,1,0,0}
      };
      float stepDur = 15.0f / (float)max((uint8_t)60, cfg.bpm);
      _beatAccum += dt;
      if (_beatAccum >= stepDur) {
        _beatAccum -= stepDur;
        uint8_t pat = cfg.beatPattern & 3;
        int st = _beatStep++ & 15;
        if (patK[pat][st]) triggerPercussion(0, 0.94f);
        if (patS[pat][st]) triggerPercussion(1, 0.80f);
        if (patH[pat][st]) triggerPercussion(2, 0.68f);
      }
    }
  }

  int findVoice(uint8_t note, uint8_t chIdx) const {
    for (int i = 0; i < MAX_VOICES; i++) {
      if (_voices[i].active && _voices[i].note == note && _voices[i].channel == chIdx) return i;
    }
    return -1;
  }

  int allocVoiceSlot() const {
    for (int i = 0; i < MAX_VOICES; i++) if (!_voices[i].active) return i;
    int oldest = 0;
    for (int i = 1; i < MAX_VOICES; i++) if (_voices[i].bornAt < _voices[oldest].bornAt) oldest = i;
    return oldest;
  }

  Entity* allocEntity() {
    for (int i = 0; i < MAX_ENTITIES; i++) if (_ents[i].kind == ENT_NONE) return &_ents[i];
    return nullptr;
  }

  void spawnRing(float r, float speed, float amp, float hue, bool isSnare) {
    int slot = 0;
    for (int i = 0; i < MAX_RINGS; i++) {
      if (!_rings[i].active) { slot = i; break; }
      if (_rings[i].r > _rings[slot].r) slot = i;
    }
    _rings[slot] = {true, r, speed, amp, hue, isSnare};
  }
};
