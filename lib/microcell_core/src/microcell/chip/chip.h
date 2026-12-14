#pragma once
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstring>

#include "kits.h"
#include "osc.h"

namespace mc::chip {

// ============================================================================
// The chip: four voices, two engines over them and one frame clock.
//
//   chip_melody  plays notes on the first `melodyVoices` voices (poly, mono, chord arp, echo,
//                unison), its sound one set of parameters (MelodyParam), through one resonant
//                filter.
//   chip_rhythm  fires one-shot hits (Hit scripts) on the remaining voices, or borrows a melody
//                voice for the hit's length as a game's sound driver does: the music keeps
//                running underneath and comes back when the hit ends.
//
// Everything that moves is stepped by the frame clock (60 Hz, 50 Hz or one frame a MIDI clock
// pulse, which at 125 BPM is exactly 50 Hz): envelopes in 16 levels, arpeggios, sweeps,
// vibrato. Pitch and filter coefficients are worked out in floats once a chunk (at most 32
// samples, 1 ms); the samples themselves are integers. Pure: no Arduino, no heap, no timers.
// The device calls the event methods and render() from one task.
// ============================================================================

static constexpr uint8_t VOICES = 4;
static constexpr uint16_t CHUNK = 32;

enum MelodyParam : uint8_t {
  MP_PLAY_MODE = 0, MP_WAVE, MP_DUTY, MP_WAVETABLE, MP_MOD, MP_MOD_PITCH,
  MP_ATTACK, MP_DECAY, MP_SUSTAIN, MP_RELEASE,
  MP_ARP, MP_ARP_SPEED, MP_SWEEP, MP_SWEEP_TIME,
  MP_VIB_DEPTH, MP_VIB_DELAY, MP_VIB_RATE, MP_PWM_DEPTH, MP_PWM_RATE,
  MP_FILTER, MP_CUTOFF, MP_RESONANCE,
  MP_GLIDE, MP_BEND_RANGE, MP_BEND_STEPS, MP_VELOCITY, MP_ECHO_DELAY, MP_DETUNE, MP_LEVEL,
  MP_FILTER_ENV, MP_CRUSH,
  MP_COUNT
};

enum RhythmParam : uint8_t {
  RP_KIT = 0, RP_PITCH, RP_DECAY, RP_SNAP, RP_NOISE_COLOR, RP_TONE_NOISE, RP_CRUSH, RP_LEVEL,
  RP_COUNT
};

enum PlayMode : uint8_t { PLAY_POLY = 0, PLAY_MONO, PLAY_CHORD_ARP, PLAY_ECHO, PLAY_UNISON, PLAY_COUNT };
enum FilterMode : uint8_t { FILTER_OFF = 0, FILTER_LED, FILTER_LP, FILTER_BP, FILTER_HP, FILTER_COUNT };
enum FrameClock : uint8_t { CLOCK_60 = 0, CLOCK_50, CLOCK_MIDI };
enum Steal : uint8_t { STEAL_OWN = 0, STEAL_LAST, STEAL_QUIETEST };
enum Output : uint8_t { OUT_LINE = 0, OUT_PIEZO, OUT_PIEZO_BRIDGED };

static constexpr uint8_t ARP_COUNT = 8;
struct ArpShape { uint8_t len; int8_t step[4]; };
static const ArpShape ARPS[ARP_COUNT] = {
  {1, {0}}, {2, {0, 12}}, {2, {0, 7}}, {3, {0, 4, 7}}, {3, {0, 3, 7}}, {3, {0, 5, 7}}, {4, {0, 4, 7, 11}}, {4, {0, 3, 7, 10}},
};

// Defaults, and the range every parameter is clamped to (the device's control table says the same).
struct ParamRange { float lo, hi, def; };
static const ParamRange MELODY_RANGES[MP_COUNT] = {
  {0, PLAY_COUNT - 1, 0}, {0, WAVE_COUNT - 1, 0}, {0.03f, 0.5f, 0.25f}, {0, WAVETABLE_COUNT - 1, 0}, {0, MOD_COUNT - 1, 0}, {-24, 24, 7},
  {0, 30, 0}, {0, 60, 12}, {0, 15, 10}, {0, 60, 6},
  {0, ARP_COUNT - 1, 0}, {1, 6, 2}, {-24, 24, 0}, {1, 60, 6},
  {0, 2, 0}, {0, 60, 15}, {1, 12, 5.5f}, {0, 0.45f, 0}, {0.1f, 8, 1},
  {0, FILTER_COUNT - 1, 0}, {0, 1, 0.75f}, {0, 1, 0.2f},
  {0, 0.5f, 0}, {1, 12, 2}, {0, 1, 0}, {0, 1, 0.5f}, {1, 30, 9}, {0, 50, 12}, {0, 1, 0.8f},
  {-1, 1, 0}, {0, 1, 0},
};
static const ParamRange RHYTHM_RANGES[RP_COUNT] = {
  {0, KIT_COUNT - 1, 0}, {-24, 24, 0}, {-1, 1, 0}, {0, 2, 1}, {-1, 1, 0}, {0, 1, 0.5f}, {0, 1, 0}, {0, 1, 0.9f},
};

inline float clampf(float v, float lo, float hi) { return v < lo ? lo : (v > hi ? hi : v); }
inline float noteHz(float note) { return 440.0f * std::exp2((note - 69.0f) / 12.0f); }
inline uint32_t phaseInc(float hz) {
  hz = clampf(hz, 0.0f, SAMPLE_RATE * 0.49f);
  return static_cast<uint32_t>(static_cast<double>(hz) / SAMPLE_RATE * 4294967296.0);
}
inline uint32_t noiseIncFor(float hz, uint32_t steps) {
  const float clocks = clampf(hz * steps / SAMPLE_RATE, 0.0f, 64.0f);
  return static_cast<uint32_t>(clocks * 65536.0f);
}
// Cutoff 0..1 in octaves from 60 Hz to about 10 kHz.
inline float cutoffHz(float c) { return 60.0f * std::exp2(clampf(c, 0, 1) * 7.4f); }

// A melody note on one voice: its envelope, arp, sweep, vibrato and glide.
struct NoteState {
  bool active = false, gate = false;
  uint8_t note = 60, vel = 100;
  uint8_t stage = 0; // 0 attack, 1 decay, 2 sustain, 3 release
  float env = 0;     // 0..15
  float pitch = 60;  // glides toward `note`
  float sweep = 0;   // semitones, decaying
  float vibPhase = 0, pwmPhase = 0;
  uint16_t frame = 0;
  uint8_t arpPos = 0, arpTimer = 0;
  float detune = 0;      // semitones (unison)
  float levelScale = 1;  // the echo's shadow is quieter
  bool echo = false;     // the shadow voice: thin pulse
  uint32_t stamp = 0;
};

// A hit on one voice, over whatever the melody is doing on it.
struct HitState {
  const Hit* h = nullptr;
  bool active = false;
  uint8_t wave = PULSE;
  float base = 60;
  uint16_t frame = 0, segFrame = 0;
  float env = 0;
  float sweep = 0, sweepK = 1, slide = 0;
  uint8_t arpPos = 0, arpTimer = 0, repsLeft = 0;
  float decayFrames = 1, switchAt = 0;
  float vel = 1;
  float vibPhase = 0;
  uint32_t stamp = 0;
};

struct Voice {
  Osc osc;
  NoteState m;
  HitState h;
  int32_t amp = 0;       // 0..256, this chunk's
  bool rhythmBus = false;
  bool audible() const { return m.active || h.active; }
};

class Chip {
public:
  Chip() { reset(); }

  void reset() {
    for (uint8_t i = 0; i < MP_COUNT; ++i) mp[i] = MELODY_RANGES[i].def;
    for (uint8_t i = 0; i < RP_COUNT; ++i) rp[i] = RHYTHM_RANGES[i].def;
    for (auto& v : voice) v = Voice();
    tone = motion = punch = length = 0;
    held = 0; bendSemis = 0; stampCounter = 0; frameCount = 0;
    echoHead = echoTail = 0;
    lp = bp = 0; hpState = 0; holdLeft = 0; holdValue = 0; noClockSamples = 0; pendingFrames = 0;
    setFrameClock(CLOCK_60);
    framePos = 0;
  }

  // ---- settings ------------------------------------------------------------------------------
  void setMelodyParam(uint8_t i, float v) {
    if (i >= MP_COUNT) return;
    const float old = mp[i];
    mp[i] = clampf(v, MELODY_RANGES[i].lo, MELODY_RANGES[i].hi);
    if (i == MP_PLAY_MODE && old != mp[i]) allNotesOff();
  }
  float melodyParam(uint8_t i) const { return i < MP_COUNT ? mp[i] : 0; }
  void setRhythmParam(uint8_t i, float v) { if (i < RP_COUNT) rp[i] = clampf(v, RHYTHM_RANGES[i].lo, RHYTHM_RANGES[i].hi); }
  float rhythmParam(uint8_t i) const { return i < RP_COUNT ? rp[i] : 0; }

  // The performance macros: Tone and Motion for the melody, Punch and Length for the rhythm.
  void setTone(float v) { tone = clampf(v, -1, 1); }
  void setMotion(float v) { motion = clampf(v, 0, 1); }
  void setPunch(float v) { punch = clampf(v, -1, 1); }
  void setLength(float v) { length = clampf(v, -1, 1); }
  float toneMacro() const { return tone; }
  float motionMacro() const { return motion; }
  float punchMacro() const { return punch; }
  float lengthMacro() const { return length; }

  void setFrameClock(uint8_t c) {
    clock = c <= CLOCK_MIDI ? c : static_cast<uint8_t>(CLOCK_60);
    frameHz = clock == CLOCK_50 ? 50 : 60;
  }
  uint8_t frameClock() const { return clock; }
  void setMelodyVoices(uint8_t n) {
    n = n < 1 ? 1 : (n > VOICES ? VOICES : n);
    if (n < melodyVoices) for (uint8_t i = n; i < VOICES; ++i) voice[i].m = NoteState();
    melodyVoices = n;
  }
  uint8_t melodyVoiceCount() const { return melodyVoices; }
  void setSteal(uint8_t s) { steal = s <= STEAL_QUIETEST ? s : static_cast<uint8_t>(STEAL_LAST); }
  uint8_t stealPolicy() const { return steal; }
  void setVolume(float v) { volume = clampf(v, 0, 1); }
  float masterVolume() const { return volume; }
  // Crush: 1..16 bits (16 is none; 1 is a beeper's three states), and samples held (1 none).
  void setCrush(uint8_t bits, uint8_t hold) { crushBits = bits < 1 ? 1 : (bits > 16 ? 16 : bits); crushHold = hold < 1 ? 1 : (hold > 8 ? 8 : hold); }
  uint8_t crushBitCount() const { return crushBits; }
  uint8_t crushHoldCount() const { return crushHold; }
  void setOutput(uint8_t o) { output = o <= OUT_PIEZO_BRIDGED ? o : static_cast<uint8_t>(OUT_LINE); }
  uint8_t outputMode() const { return output; }

  // ---- events --------------------------------------------------------------------------------
  void noteOn(uint8_t note, uint8_t vel) {
    if (vel == 0) { noteOff(note); return; }
    const uint8_t mode = static_cast<uint8_t>(mp[MP_PLAY_MODE]);
    if (mode == PLAY_POLY) { polyOn(note, vel); return; }
    pushHeld(note);
    lastVel = vel;
    monoUpdate(true);
    if (mode == PLAY_ECHO) queueEcho(note, vel);
  }

  void noteOff(uint8_t note) {
    const uint8_t mode = static_cast<uint8_t>(mp[MP_PLAY_MODE]);
    if (mode == PLAY_POLY) {
      for (uint8_t i = 0; i < melodyVoices; ++i) {
        NoteState& n = voice[i].m;
        if (n.active && n.gate && n.note == note) release(n);
      }
      return;
    }
    removeHeld(note);
    monoUpdate(false);
    if (mode == PLAY_ECHO) queueEcho(note, 0);
  }

  void allNotesOff() {
    held = 0;
    echoHead = echoTail = 0;
    for (uint8_t i = 0; i < VOICES; ++i) if (voice[i].m.active) release(voice[i].m);
  }

  void allSoundOff() {
    allNotesOff();
    for (auto& v : voice) { v.m = NoteState(); v.h = HitState(); }
  }

  // Pitch bend, -8192..8191.
  void bend(int16_t value) { bendRaw = value; }

  void hit(uint8_t note, uint8_t vel) {
    if (vel == 0) return;
    const Hit* def = hitFor(static_cast<uint8_t>(rp[RP_KIT]), note);
    if (!def) return;
    const int vi = hitVoice();
    if (vi < 0) return;
    startHit(voice[vi].h, *def, vel);
  }

  // One MIDI clock pulse (0xF8): a frame, when the frame clock follows MIDI clock.
  void clockPulse() {
    if (clock != CLOCK_MIDI) return;
    noClockSamples = 0;
    if (pendingFrames < 8) ++pendingFrames;
  }

  // ---- render --------------------------------------------------------------------------------
  void render(int16_t* out, size_t n) {
    while (n > 0) {
      runFrames();
      size_t k = n < CHUNK ? n : CHUNK;
      if (clock != CLOCK_MIDI || noClockSamples >= SAMPLE_RATE / 4) {
        if (static_cast<size_t>(framePos) < k) k = framePos > 0 ? static_cast<size_t>(framePos) : 1;
      }
      updateChunk(static_cast<float>(k) / SAMPLE_RATE);
      for (size_t s = 0; s < k; ++s) out[s] = sample();
      out += k;
      n -= k;
      advanceClock(static_cast<int32_t>(k));
    }
  }

  // ---- inspection, for tests and the web UI ---------------------------------------------------
  const Voice& voiceAt(uint8_t i) const { return voice[i < VOICES ? i : 0]; }
  uint32_t frames() const { return frameCount; }
  // The pitch a voice sounds now, in semitones, as the last chunk worked it out.
  float voicePitch(uint8_t i) const { return lastPitch[i < VOICES ? i : 0]; }
  int voiceLevel(uint8_t i) const { return lastLevel[i < VOICES ? i : 0]; }

private:
  float mp[MP_COUNT];
  float rp[RP_COUNT];
  float tone = 0, motion = 0, punch = 0, length = 0;
  Voice voice[VOICES];
  uint8_t melodyVoices = 3, steal = STEAL_LAST, clock = CLOCK_60, output = OUT_LINE;
  uint8_t crushBits = 16, crushHold = 1;
  float volume = 0.7f;
  uint32_t frameHz = 60;
  int32_t framePos = 0;      // samples to the next frame, in 1/frameHz-ths of a sample
  int32_t frameErr = 0;
  uint32_t noClockSamples = 0;
  uint8_t pendingFrames = 0;
  uint32_t frameCount = 0;
  uint32_t stampCounter = 0;
  int16_t bendRaw = 0;
  float bendSemis = 0;
  uint8_t heldNotes[8];
  uint8_t held = 0;
  uint8_t lastVel = 100;
  float lastPitch[VOICES] = {0, 0, 0, 0};
  int lastLevel[VOICES] = {0, 0, 0, 0};

  struct EchoEvent { uint32_t due; uint8_t note, vel; };
  EchoEvent echoQ[16];
  uint8_t echoHead = 0, echoTail = 0;

  // filter, output
  int32_t lp = 0, bp = 0;
  int32_t fCoef = 0, qCoef = 0;
  uint8_t fMode = FILTER_OFF;
  int32_t hpState = 0;
  int32_t rhythmMask = ~0, melodyMask = ~0;
  int32_t ampMel[VOICES] = {0, 0, 0, 0};
  uint8_t holdLeft = 0;
  int16_t holdValue = 0;

  // ---- the frame clock -----------------------------------------------------------------------
  void advanceClock(int32_t k) {
    if (clock == CLOCK_MIDI && noClockSamples < SAMPLE_RATE / 4) {
      noClockSamples += static_cast<uint32_t>(k);
      return;
    }
    framePos -= k;
  }

  void runFrames() {
    if (clock == CLOCK_MIDI && noClockSamples < SAMPLE_RATE / 4) {
      while (pendingFrames) { --pendingFrames; frameTick(); }
      return;
    }
    while (framePos <= 0) {
      frameTick();
      // SAMPLE_RATE / frameHz samples a frame, the remainder spread Bresenham-style.
      framePos += static_cast<int32_t>(SAMPLE_RATE / frameHz);
      frameErr += static_cast<int32_t>(SAMPLE_RATE % frameHz);
      if (frameErr >= static_cast<int32_t>(frameHz)) { frameErr -= frameHz; ++framePos; }
    }
  }

  void frameTick() {
    ++frameCount;
    while (echoHead != echoTail && static_cast<int32_t>(frameCount - echoQ[echoTail].due) >= 0) {
      const EchoEvent e = echoQ[echoTail];
      echoTail = (echoTail + 1) & 15;
      playEcho(e.note, e.vel);
    }
    for (uint8_t i = 0; i < VOICES; ++i) {
      tickNote(voice[i].m);
      tickHit(voice[i].h);
    }
  }

  // ---- melody --------------------------------------------------------------------------------
  void startNote(NoteState& n, uint8_t note, uint8_t vel, bool retrigger) {
    const bool wasGated = n.active && n.gate;
    n.note = note;
    n.vel = vel;
    n.gate = true;
    if (!n.active || !wasGated || mp[MP_GLIDE] <= 0.0f) n.pitch = note;
    if (retrigger || !n.active) {
      n.active = true;
      n.frame = 0;
      n.stage = 0;
      n.env = mp[MP_ATTACK] < 1 ? 15.0f : 0.0f;
      if (mp[MP_ATTACK] < 1) n.stage = 1;
      n.sweep = mp[MP_SWEEP];
      n.arpPos = 0; n.arpTimer = 0;
      n.vibPhase = 0;
      n.stamp = ++stampCounter;
    }
  }

  void release(NoteState& n) {
    if (!n.active) return;
    n.gate = false;
    n.stage = 3;
    if (mp[MP_RELEASE] < 1) { n.active = false; n.env = 0; }
  }

  void polyOn(uint8_t note, uint8_t vel) {
    int pick = -1;
    for (uint8_t i = 0; i < melodyVoices; ++i) if (voice[i].m.active && voice[i].m.note == note) { pick = i; break; }
    if (pick < 0) for (uint8_t i = 0; i < melodyVoices; ++i) if (!voice[i].m.active) { pick = i; break; }
    if (pick < 0) {                            // the oldest released, else the oldest
      uint32_t best = UINT32_MAX;
      for (uint8_t i = 0; i < melodyVoices; ++i) if (!voice[i].m.gate && voice[i].m.stamp < best) { best = voice[i].m.stamp; pick = i; }
      if (pick < 0) for (uint8_t i = 0; i < melodyVoices; ++i) if (voice[i].m.stamp < best) { best = voice[i].m.stamp; pick = i; }
    }
    NoteState& n = voice[pick].m;
    n.detune = 0; n.levelScale = 1; n.echo = false;
    startNote(n, note, vel, true);
  }

  void pushHeld(uint8_t note) {
    removeHeld(note);
    if (held == sizeof(heldNotes)) { memmove(heldNotes, heldNotes + 1, held - 1); --held; }
    heldNotes[held++] = note;
  }
  void removeHeld(uint8_t note) {
    for (uint8_t i = 0; i < held; ++i) {
      if (heldNotes[i] == note) { memmove(heldNotes + i, heldNotes + i + 1, held - i - 1); --held; return; }
    }
  }
  uint8_t lowestHeld() const {
    uint8_t lo = 127;
    for (uint8_t i = 0; i < held; ++i) if (heldNotes[i] < lo) lo = heldNotes[i];
    return lo;
  }

  // Mono, chord arp, echo and unison: the held notes decide voice 0 (and 1 for unison).
  void monoUpdate(bool on) {
    const uint8_t mode = static_cast<uint8_t>(mp[MP_PLAY_MODE]);
    NoteState& a = voice[0].m;
    if (held == 0) {
      release(a);
      if (mode == PLAY_UNISON && melodyVoices > 1) release(voice[1].m);
      return;
    }
    const uint8_t note = mode == PLAY_CHORD_ARP ? lowestHeld() : heldNotes[held - 1];
    const bool legato = a.active && a.gate;
    const bool retrigger = mode == PLAY_CHORD_ARP ? !legato : (on && !(legato && mp[MP_GLIDE] > 0));
    const float det = mp[MP_DETUNE] / 100.0f;
    a.levelScale = 1; a.echo = false;
    a.detune = mode == PLAY_UNISON ? -det / 2 : 0;
    startNote(a, note, on ? lastVel : a.vel, retrigger);
    if (mode == PLAY_UNISON && melodyVoices > 1) {
      NoteState& b = voice[1].m;
      b.levelScale = 1; b.echo = false;
      b.detune = det / 2;
      startNote(b, note, on ? lastVel : b.vel, retrigger);
      b.pitch = a.pitch;
    }
  }

  void queueEcho(uint8_t note, uint8_t vel) {
    if (melodyVoices < 2) return;
    const uint8_t next = (echoHead + 1) & 15;
    if (next == echoTail) return;
    echoQ[echoHead] = {frameCount + static_cast<uint32_t>(mp[MP_ECHO_DELAY]), note, vel};
    echoHead = next;
  }

  void playEcho(uint8_t note, uint8_t vel) {
    NoteState& b = voice[1].m;
    if (vel == 0) {
      if (b.active && b.gate && b.note == note) release(b);
      return;
    }
    b.detune = 0; b.levelScale = 0.5f; b.echo = true;
    startNote(b, note, vel, true);
  }

  void tickNote(NoteState& n) {
    if (!n.active) return;
    ++n.frame;
    const float a = mp[MP_ATTACK], d = mp[MP_DECAY], s = mp[MP_SUSTAIN], r = mp[MP_RELEASE];
    switch (n.stage) {
      case 0:
        n.env += 15.0f / (a < 1 ? 1 : a);
        if (n.env >= 15) { n.env = 15; n.stage = 1; }
        break;
      case 1:
        if (d < 1) { n.env = s; n.stage = 2; break; }
        n.env -= (15.0f - s) / d;
        if (n.env <= s) { n.env = s; n.stage = 2; }
        break;
      case 2:
        n.env = s;
        if (s <= 0) n.active = false;
        break;
      default:
        n.env -= 15.0f / (r < 1 ? 1 : r);
        if (n.env <= 0) { n.env = 0; n.active = false; }
        break;
    }
    if (++n.arpTimer >= static_cast<uint8_t>(mp[MP_ARP_SPEED])) { n.arpTimer = 0; ++n.arpPos; }
    n.sweep *= std::exp(-1.0f / mp[MP_SWEEP_TIME]);
    if (std::fabs(n.sweep) < 0.01f) n.sweep = 0;
    n.vibPhase += mp[MP_VIB_RATE] / static_cast<float>(frameHz);
    if (n.vibPhase >= 1) n.vibPhase -= 1;
  }

  // The arp offset this note plays now: the held chord in chord-arp mode, else the Arp shape.
  float arpOffset(const NoteState& n) const {
    const uint8_t mode = static_cast<uint8_t>(mp[MP_PLAY_MODE]);
    if (mode == PLAY_CHORD_ARP && held > 1 && !n.echo) {
      uint8_t sorted[8];
      memcpy(sorted, heldNotes, held);
      for (uint8_t i = 1; i < held; ++i) for (uint8_t j = i; j > 0 && sorted[j - 1] > sorted[j]; --j) { const uint8_t t = sorted[j]; sorted[j] = sorted[j - 1]; sorted[j - 1] = t; }
      return static_cast<float>(sorted[n.arpPos % held] - sorted[0]);
    }
    const ArpShape& s = ARPS[static_cast<uint8_t>(mp[MP_ARP]) % ARP_COUNT];
    return s.step[n.arpPos % s.len];
  }

  // ---- rhythm --------------------------------------------------------------------------------
  // A free voice of the rhythm's own; else, by the steal policy, a melody voice borrowed for the
  // hit's length or (own voices only) the rhythm's oldest hit.
  int hitVoice() {
    for (uint8_t i = melodyVoices; i < VOICES; ++i) if (!voice[i].h.active) return i;
    if (steal != STEAL_OWN) return borrowVoice();
    int pick = -1; uint32_t best = UINT32_MAX;
    for (uint8_t i = melodyVoices; i < VOICES; ++i) if (voice[i].h.stamp < best) { best = voice[i].h.stamp; pick = i; }
    return pick;
  }

  int borrowVoice() {
    if (steal == STEAL_QUIETEST) {
      int pick = -1; float best = 1e9f;
      for (uint8_t i = 0; i < melodyVoices; ++i) {
        const Voice& v = voice[i];
        const float loud = v.h.active ? 100.0f + v.h.env : (v.m.active ? v.m.env : -1.0f);
        if (loud < best) { best = loud; pick = i; }
      }
      return pick;
    }
    return melodyVoices - 1;
  }

  void startHit(HitState& s, const Hit& h, uint8_t vel) {
    const float decayMul = std::exp2(2.0f * (rp[RP_DECAY] + length) - 0.5f * punch);
    const float snap = clampf(rp[RP_SNAP] * (1.0f + 0.75f * punch), 0, 4);
    const float toneMul = std::exp2(4.0f * rp[RP_TONE_NOISE] - 2.0f);
    s.h = &h;
    s.active = true;
    s.wave = h.wave;
    s.base = h.note;
    s.frame = 0; s.segFrame = 0;
    s.env = 15;
    s.sweep = h.sweep * snap;
    s.sweepK = std::exp(-1.0f / (h.sweepTime ? h.sweepTime : 1));
    s.slide = 0;
    s.arpPos = 0; s.arpTimer = 0;
    s.repsLeft = h.repeats;
    s.decayFrames = clampf(h.decay * decayMul, 1, 600);
    s.switchAt = h.switchAt ? clampf(h.switchAt * toneMul, 0, 60) : 0;
    s.vel = 0.3f + 0.7f * (vel / 127.0f);
    s.vibPhase = 0;
    s.stamp = ++stampCounter;
    if (h.switchAt && s.switchAt < 0.5f) { s.wave = h.wave2; s.base = h.note2; }
  }

  void tickHit(HitState& s) {
    if (!s.active) return;
    const Hit& h = *s.h;
    ++s.frame; ++s.segFrame;
    if (h.switchAt && s.wave != h.wave2 && s.frame >= s.switchAt) { s.wave = h.wave2; s.base = h.note2; }
    if (h.repeat && s.repsLeft && s.segFrame >= h.repeat) {
      --s.repsLeft; s.segFrame = 0; s.env = 15; s.sweep = h.sweep * clampf(rp[RP_SNAP] * (1.0f + 0.75f * punch), 0, 4);
      return;
    }
    if (s.segFrame > h.hold) {
      s.env -= 15.0f / s.decayFrames;
      if (s.env <= 0) { s.env = 0; s.active = false; return; }
    }
    s.sweep *= s.sweepK;
    s.slide += h.slide * 0.25f;
    if (++s.arpTimer >= (h.arpSpeed ? h.arpSpeed : 1)) {
      s.arpTimer = 0;
      const HitArp& a = HIT_ARPS[h.arp < sizeof(HIT_ARPS) / sizeof(HIT_ARPS[0]) ? h.arp : 0];
      if (s.arpPos + 1 < a.len) ++s.arpPos;
      else if (a.loop) s.arpPos = 0;
    }
    if (h.vibFrames) { s.vibPhase += 1.0f / h.vibFrames; if (s.vibPhase >= 1) s.vibPhase -= 1; }
  }

  // ---- the chunk: pitches, levels and the filter, in floats ------------------------------------
  static float tri(float ph) { return ph < 0.5f ? 4 * ph - 1 : 3 - 4 * ph; }
  // A triangle LFO that starts at 0 and rises, so vibrato eases in from the note.
  static float lfo(float ph) { ph += 0.25f; return tri(ph >= 1 ? ph - 1 : ph); }

  void setWave(Osc& o, uint8_t wave, float pitch, uint8_t mod, float modPitch, float duty) {
    if (o.wave != wave) o.wave = wave;
    o.mod = (wave == NOISE || wave == NOISE_SHORT) ? static_cast<uint8_t>(MOD_OFF) : mod;
    const float hz = noteHz(pitch);
    if (wave == NOISE) o.noiseInc = noiseIncFor(hz, NOISE_LONG_STEPS);
    else if (wave == NOISE_SHORT) o.noiseInc = noiseIncFor(hz, NOISE_SHORT_STEPS);
    const float modHz = hz * std::exp2(modPitch / 12.0f);
    if (o.mod == MOD_SYNC) { o.inc = phaseInc(modHz); o.modInc = phaseInc(hz); }
    else { o.inc = phaseInc(hz); o.modInc = o.mod ? phaseInc(modHz) : 0; }
    o.duty = static_cast<uint32_t>(clampf(duty, 0.01f, 0.99f) * 4294967296.0f);
  }

  void updateChunk(float dt) {
    bendSemis = bendRaw / 8192.0f * mp[MP_BEND_RANGE];
    if (mp[MP_BEND_STEPS] >= 0.5f) bendSemis = std::round(bendSemis);
    const float glideK = mp[MP_GLIDE] > 0 ? 1.0f - std::exp(-dt / (mp[MP_GLIDE] * 0.35f)) : 1.0f;
    float duty = mp[MP_DUTY];
    duty = tone >= 0 ? duty + tone * (0.5f - duty) : duty * (1.0f + tone * 0.75f);
    const float vibDepthDelayed = mp[MP_VIB_DEPTH];
    const float pwmDepth = mp[MP_PWM_DEPTH] + motion * 0.25f;
    const uint8_t wave = static_cast<uint8_t>(mp[MP_WAVE]);
    const uint8_t mod = static_cast<uint8_t>(mp[MP_MOD]);
    const float velAmt = mp[MP_VELOCITY];

    float envMax = 0;
    for (uint8_t i = 0; i < VOICES; ++i) {
      Voice& v = voice[i];
      if (v.h.active) {
        const Hit& h = *v.h.h;
        const HitArp& a = HIT_ARPS[h.arp < sizeof(HIT_ARPS) / sizeof(HIT_ARPS[0]) ? h.arp : 0];
        float p = v.h.base + rp[RP_PITCH] + v.h.sweep + v.h.slide + a.step[v.h.arpPos % a.len];
        if (h.vib) p += lfo(v.h.vibPhase) * h.vib / 8.0f;
        if (v.h.wave == NOISE || v.h.wave == NOISE_SHORT) p += rp[RP_NOISE_COLOR] * 24.0f;
        setWave(v.osc, v.h.wave, p, h.mod, h.modPitch, h.duty / 256.0f);
        const int lvl = static_cast<int>(v.h.env);
        v.amp = static_cast<int32_t>(lvl / 15.0f * v.h.vel * rp[RP_LEVEL] * 256.0f);
        v.rhythmBus = true;
        lastPitch[i] = p; lastLevel[i] = lvl;
        continue;
      }
      NoteState& n = v.m;
      v.rhythmBus = false;
      if (!n.active) { v.amp = 0; lastLevel[i] = 0; continue; }
      n.pitch += (n.note - n.pitch) * glideK;
      float p = n.pitch + bendSemis + n.detune + n.sweep + arpOffset(n);
      const float vib = (n.frame >= mp[MP_VIB_DELAY] ? vibDepthDelayed : 0.0f) + motion * 0.6f;
      if (vib > 0) p += lfo(n.vibPhase) * vib;
      n.pwmPhase += mp[MP_PWM_RATE] * dt;
      if (n.pwmPhase >= 1) n.pwmPhase -= 1;
      float d = n.echo && wave == PULSE ? 0.125f : duty + tri(n.pwmPhase) * pwmDepth * 0.5f;
      d = clampf(d, 0.02f, 0.98f);
      v.osc.table = wavetable(static_cast<uint8_t>(mp[MP_WAVETABLE]));
      setWave(v.osc, wave, p, mod, mp[MP_MOD_PITCH], d);
      const int lvl = static_cast<int>(n.env);
      if (n.env > envMax) envMax = n.env;
      const float velMul = 1.0f - velAmt * (1.0f - n.vel / 127.0f);
      v.amp = static_cast<int32_t>(lvl / 15.0f * velMul * n.levelScale * mp[MP_LEVEL] * 256.0f);
      lastPitch[i] = p; lastLevel[i] = lvl;
    }

    // the melody filter: a Chamberlin state-variable, run twice a sample, in Q12
    fMode = static_cast<uint8_t>(mp[MP_FILTER]);
    float fc = fMode == FILTER_LED ? 3300.0f : cutoffHz(mp[MP_CUTOFF] + tone * 0.5f + mp[MP_FILTER_ENV] * envMax / 15.0f);
    fc = clampf(fc, 30.0f, 10000.0f);
    const float res = fMode == FILTER_LED ? 0.0f : mp[MP_RESONANCE];
    fCoef = static_cast<int32_t>(2.0f * std::sin(3.14159265f * fc / (2.0f * SAMPLE_RATE)) * 4096.0f);
    qCoef = static_cast<int32_t>((1.414f - 1.32f * res) * 4096.0f);
    rhythmMask = crushMask(rp[RP_CRUSH]);
    melodyMask = crushMask(mp[MP_CRUSH]);
  }

  // Crush 0..1: a voice's 12 bits down to 1 (its sign alone: a beeper).
  static int32_t crushMask(float c) {
    const long bits = 12 - std::lround(clampf(c, 0, 1) * 11.0f);
    return bits >= 12 ? ~0 : ~((1 << (12 - bits)) - 1);
  }

  static int32_t sat(int32_t v, int32_t lim) { return v > lim ? lim : (v < -lim ? -lim : v); }

  // The output's gain: the sum of the voices sits near -20 dBFS (one voice at full level is a quarter of full scale), so
  // it is raised and its peaks bent under full scale rather than clipped. A piezo is driven harder: only its swing
  // makes it loud, and a chip's squares lose little by flattening. Measured with tools/render_demos.cpp.
  static constexpr int32_t LINE_GAIN = 2, PIEZO_GAIN = 8, KNEE = 16384;
  // Linear to the knee (-6 dBFS), then bending toward full scale, never past it.
  static int32_t soft(int32_t x) {
    const int64_t a = x < 0 ? -static_cast<int64_t>(x) : x;
    if (a <= KNEE) return x;
    const int64_t e = a - KNEE, r = 32767 - KNEE;
    const int32_t y = KNEE + static_cast<int32_t>(e * r / (e + r));
    return x < 0 ? -y : y;
  }

  int16_t sample() {
    int32_t mel = 0, rhy = 0;
    for (uint8_t i = 0; i < VOICES; ++i) {
      Voice& v = voice[i];
      if (!v.audible() || v.amp == 0) continue;
      int32_t s = v.osc.next();
      if (v.rhythmBus) {
        s &= rhythmMask;
        rhy += (s * v.amp) >> 8;
      } else {
        s &= melodyMask;
        mel += (s * v.amp) >> 8;
      }
    }
    if (fMode != FILTER_OFF) {
      int32_t hp = 0;
      for (int k = 0; k < 2; ++k) {
        lp = sat(lp + ((fCoef * bp) >> 12), 1 << 18);
        hp = sat(mel - lp - ((qCoef * bp) >> 12), 1 << 18);
        bp = sat(bp + ((fCoef * hp) >> 12), 1 << 18);
      }
      mel = fMode == FILTER_BP ? bp : (fMode == FILTER_HP ? hp : lp);
    }
    int32_t mix = (mel + rhy) * 4;                       // four voices of 12 bits: about 16 bits
    mix = sat(static_cast<int32_t>(mix * volume), 65535);
    if (output == OUT_LINE) {
      mix = soft(mix * LINE_GAIN);
    } else {                                             // a piezo has no bass: high-pass at ~250 Hz, then drive hard
      hpState += ((mix - hpState) * 1608) >> 15;
      mix = soft((mix - hpState) * PIEZO_GAIN);
    }
    if (crushHold > 1) {
      if (holdLeft == 0) { holdValue = static_cast<int16_t>(mix); holdLeft = crushHold; }
      --holdLeft;
      mix = holdValue;
    }
    if (crushBits < 16) {
      if (crushBits == 1) mix = mix > 2048 ? 32767 : (mix < -2048 ? -32767 : 0);
      else mix &= ~((1 << (16 - crushBits)) - 1);
    }
    return static_cast<int16_t>(mix);
  }
};

} // namespace mc::chip
